// SPDX-License-Identifier: MIT
#include <grandleon/simulation/encounter.hpp>
#include <grandleon/simulation/carried_inventory.hpp>
#include <grandleon/core/currency.hpp>

#include <algorithm>
#include <deque>
#include <limits>
#include <set>
#include <type_traits>
#include <utility>

namespace grandleon::simulation {
namespace {

Side other_side(Side side) noexcept {
    return side == Side::first ? Side::second : Side::first;
}

bool valid_side(Side side) noexcept {
    return side == Side::first || side == Side::second;
}

bool initiative_precedes(const UnitSnapshot& left, const UnitSnapshot& right) noexcept {
    return left.speed > right.speed ||
           (left.speed == right.speed && left.id < right.id);
}

const UnitSnapshot* next_initiative_unit(
    const EncounterSnapshot& snapshot,
    const UnitSnapshot* after = nullptr,
    bool new_round = false,
    UnitId skip = 0
) noexcept {
    const UnitSnapshot* best = nullptr;
    for (const UnitSnapshot& unit : snapshot.units) {
        if (!on_board(unit) || unit.id == skip || (!new_round && unit.has_acted)) {
            continue;
        }
        if (after != nullptr && !initiative_precedes(*after, unit)) continue;
        if (best == nullptr || initiative_precedes(unit, *best)) best = &unit;
    }
    return best;
}

bool in_bounds(
    Position position,
    std::uint16_t width,
    std::uint16_t height
) noexcept {
    return position.x >= 0 && position.y >= 0 &&
           static_cast<std::uint16_t>(position.x) < width &&
           static_cast<std::uint16_t>(position.y) < height;
}

std::uint32_t distance(Position lhs, Position rhs) noexcept {
    const auto dx = static_cast<std::int32_t>(lhs.x) - rhs.x;
    const auto dy = static_cast<std::int32_t>(lhs.y) - rhs.y;
    return static_cast<std::uint32_t>(
        (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy)
    );
}

#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
bool sight_rules_active(const EncounterSnapshot& snapshot) noexcept {
    return snapshot.allied_sight_radius != 0U;
}

std::size_t sight_index(const EncounterSnapshot& snapshot, Position tile) noexcept {
    return static_cast<std::size_t>(tile.y) * snapshot.width + static_cast<std::size_t>(tile.x);
}

bool sight_ray_reaches(const EncounterSnapshot& snapshot, Position from, Position to) noexcept {
    if (snapshot.terrain.empty()) return true;
    const int delta_x = static_cast<int>(to.x) - from.x;
    const int delta_y = static_cast<int>(to.y) - from.y;
    const int dx = delta_x < 0 ? -delta_x : delta_x;
    const int dy = delta_y < 0 ? -delta_y : delta_y;
    const int step_x = delta_x < 0 ? -1 : 1;
    const int step_y = delta_y < 0 ? -1 : 1;
    int crossed_x = 0;
    int crossed_y = 0;
    while (crossed_x < dx || crossed_y < dy) {
        const int next_x = (2 * crossed_x + 1) * dy;
        const int next_y = (2 * crossed_y + 1) * dx;
        if (next_x <= next_y && crossed_x < dx) {
            from.x = static_cast<std::int16_t>(from.x + step_x);
            ++crossed_x;
        }
        if (next_y <= next_x && crossed_y < dy) {
            from.y = static_cast<std::int16_t>(from.y + step_y);
            ++crossed_y;
        }
        if (from == to) return true;
        const auto index = sight_index(snapshot, from);
        if (index < snapshot.terrain.size() && snapshot.terrain[index] == Terrain::heights)
            return false;
    }
    return true;
}

bool provides_allied_sight(const EncounterSnapshot& snapshot, const UnitSnapshot& unit) noexcept {
    return unit.side == Side::first && on_board(unit) &&
        in_bounds(unit.position, snapshot.width, snapshot.height);
}

bool can_see_tile(const EncounterSnapshot& snapshot, Side viewer, Position tile) noexcept {
    if (viewer != Side::first || !sight_rules_active(snapshot)) return true;
    if (!in_bounds(tile, snapshot.width, snapshot.height)) return false;
    if (!snapshot.player_sight.empty()) {
        const auto index = sight_index(snapshot, tile);
        return index < snapshot.player_sight.size() && snapshot.player_sight[index] == SightTile::visible;
    }
    return std::any_of(snapshot.units.begin(), snapshot.units.end(), [&](const auto& ally) {
        return provides_allied_sight(snapshot, ally) &&
            distance(ally.position, tile) <= snapshot.allied_sight_radius &&
            sight_ray_reaches(snapshot, ally.position, tile);
    });
}

bool can_see_unit(const EncounterSnapshot& snapshot, Side viewer, const UnitSnapshot& unit) noexcept {
    return viewer != Side::first || !sight_rules_active(snapshot) || unit.side == viewer ||
        (on_board(unit) && can_see_tile(snapshot, viewer, unit.position));
}
#else
constexpr bool sight_rules_active(const EncounterSnapshot&) noexcept { return false; }
constexpr bool can_see_tile(const EncounterSnapshot&, Side, Position) noexcept { return true; }
constexpr bool can_see_unit(const EncounterSnapshot&, Side, const UnitSnapshot&) noexcept { return true; }
#endif

template <typename Units>
auto* find_unit(Units& units, UnitId id) {
    const auto found = std::lower_bound(
        units.begin(),
        units.end(),
        id,
        [](const auto& unit, UnitId expected) { return unit.id < expected; }
    );
    return found == units.end() || found->id != id ? nullptr : &*found;
}

// `in_the_battle` and `on_board` are declared in the header, beside the struct
// they read and beside `floor_of`, so that `engine/tactics` asks this engine
// who is on the board rather than keeping a copy of the answer.

// Whether an authored number may stand in the damage arithmetic. One function
// for every stat that can, so the two ends of a bound written out eight times
// cannot come to be written eight different ways. See `maximum_stat`.
bool bounded_stat(std::int16_t value) noexcept {
    return value >= 0 && value <= maximum_stat;
}

// What one turn of this character costs it, in points.
//
// Its authored budget, except that a character authored none still gets one
// command before its turn closes. That is not a nicety: the side-wide counter
// `alternating` and `initiative` keep reaches zero after one command whatever
// the budget says, so a character with no points has exactly one command and
// then finishes. Reading the zero literally would give it a turn it can never
// close, and a block that never closes is a board that never ends.
std::uint8_t turn_budget(const UnitSnapshot& unit) noexcept {
    return unit.action_points == 0U ? 1U : unit.action_points;
}

// What this character has left of its own turn, under any turn order.
//
// Three clauses, in the order they can apply: the side-wide count while this
// character is the one holding an activation, none once it has finished, and
// its own budget less what its own turn has spent. Under `alternating` and
// `initiative` the first clause is the answer for the acting character and the
// third gives everybody else their full budget, which is right because any one
// of them may be the next the side picks. Under `side_blocks` nobody ever holds
// an activation, so the third clause is the whole of it, and it has to be:
// several characters can each be part-way through a turn at once and one
// side-wide number cannot describe them.
std::uint8_t points_left(
    const EncounterSnapshot& snapshot,
    const UnitSnapshot& unit
) noexcept {
    if (snapshot.active_unit_id == unit.id) {
        return snapshot.remaining_action_points;
    }
    if (unit.has_acted) return 0U;
    const std::uint8_t budget = turn_budget(unit);
    if (unit.spent_action_points >= budget) return 0U;
    return static_cast<std::uint8_t>(budget - unit.spent_action_points);
}

bool occupied(
    const std::vector<UnitSnapshot>& units,
    Position position
) noexcept {
    return std::any_of(
        units.begin(),
        units.end(),
        [position](const UnitSnapshot& unit) {
            return on_board(unit) && unit.position == position;
        }
    );
}

// Whether somebody standing on `position` stops a character of `mover`'s side
// from walking across it. An opponent does; an ally does not.
//
// The other half of the rule is not here, because it is not about crossing: a
// walk may not *finish* on anybody either way. `movement_field` states both
// together, which is what keeps them one rule.
bool blocks_passage(
    const std::vector<UnitSnapshot>& units,
    Position position,
    Side mover
) noexcept {
    return std::any_of(
        units.begin(),
        units.end(),
        [position, mover](const UnitSnapshot& unit) {
            return on_board(unit) && unit.position == position &&
                   unit.side != mover;
        }
    );
}

// The same question asked by somebody who is allowed to be standing there:
// whether anybody *else* holds the tile. Deployment asks it this way so that
// putting a character down where it already stands is accepted and idle rather
// than refused. Refusing it would be a second rule about what a good
// arrangement is, in the shape §"Its forecast is exact" already rejected for a
// full-health character drinking a tonic.
bool occupied_by_other(
    const std::vector<UnitSnapshot>& units,
    Position position,
    UnitId self
) noexcept {
    return std::any_of(
        units.begin(),
        units.end(),
        [position, self](const UnitSnapshot& unit) {
            return unit.id != self && on_board(unit) &&
                   unit.position == position;
        }
    );
}

// Whether `position` is one of the encounter's deployment tiles. The list is
// kept sorted row-major, so this is a binary search rather than a scan and the
// answer cannot depend on authored order.
bool in_deployment_zone(
    const std::vector<Position>& zone,
    Position position
) noexcept {
    return std::binary_search(
        zone.begin(),
        zone.end(),
        position,
        [](Position lhs, Position rhs) {
            return lhs.y != rhs.y ? lhs.y < rhs.y : lhs.x < rhs.x;
        }
    );
}

bool waits_for_entry_area(const EncounterSnapshot& state, UnitId id) noexcept {
    return std::any_of(state.entry_areas.begin(), state.entry_areas.end(),
        [id](const EntryArea& area) {
            return std::find(area.arrivals.begin(), area.arrivals.end(), id) !=
                   area.arrivals.end();
        });
}

// A scheduled wave can keep a side in the battle. Only the first side opens
// entry areas, so a first-side reserve waiting behind one contributes no way
// to continue once every ally able to open it has fallen or departed.
bool has_living_unit(
    const EncounterSnapshot& state,
    Side side
) noexcept {
    return std::any_of(
        state.units.begin(),
        state.units.end(),
        [&state, side](const UnitSnapshot& unit) {
            return unit.side == side && in_the_battle(unit) &&
                   (side != Side::first || unit.arrived ||
                    !waits_for_entry_area(state, unit.id));
        }
    );
}

// Whether a side has anybody actually standing on the board. Once a wave can
// still be marching, that is a different question from whether it still has
// anybody at all. Only the turn order asks it: a side whose turn it is and who
// has nobody to spend it on hands the turn straight on, rather than leaving a
// client holding a turn it cannot take.
bool has_standing_unit(
    const std::vector<UnitSnapshot>& units,
    Side side
) noexcept {
    return std::any_of(
        units.begin(),
        units.end(),
        [side](const UnitSnapshot& unit) {
            return unit.side == side && on_board(unit);
        }
    );
}

bool within_reach(
    std::uint32_t separation,
    std::uint8_t minimum,
    std::uint8_t maximum
) noexcept {
    return separation >= minimum && separation <= maximum;
}

// A band's ceiling once the striker's own reach bonus is on it, saturating
// rather than wrapping. A bonus that wrapped would hand a player an archer who
// cannot reach the tile in front of her for having been written to shoot
// further, and 255 is already further than any board is wide.
//

// What one weapon strikes with: the power added to the attacker's strength and
// the band the separation has to fall inside. Resolving a command's weapon into
// this keeps every rule below written against one shape, whether the attack
// named a weapon or used the one in hand.
struct StrikeProfile final {
    std::int16_t power{};
    std::uint8_t minimum_reach{1};
    std::uint8_t maximum_reach{1};
    // How often this strike lands, as a percentage. One hundred is certain and
    // consumes no number; see `roll_hit`.
    std::uint8_t accuracy{100};
    // The kind of the weapon this strike is made with, which is not always the
    // kind in hand: a character may strike with any weapon they carry, and the
    // triangle reads the one they chose.
    ContentId weapon_type{};
#ifdef GRANDLEON_WEAPON_CONDITION
    WeaponCondition condition{};
#endif
};

// The bound every hit chance is rolled against. Chances are authored as whole
// percentages and rolled as whole percentages: one number, one meaning, and
// the number a player is shown is the number this divides by.
constexpr std::uint32_t hit_chance_bound = 100U;

// Whether a strike lands, and the only place in the engine that asks.
//
// `core::RandomState::roll_chance` is what makes the consumption order below
// checkable: a chance of one hundred or more returns true without drawing, and
// a chance of zero returns false without drawing. So a certain weapon moves the
// hit stream not at all, and the stream's Nth number belongs to the Nth
// uncertain strike in the whole battle, in the order the rules resolve them.
//
// The order, stated once so a reader can check it against the rules:
//
//   1. An attack command rolls for the attacker's strike.
//   2. Then, and only if a counterattack actually occurs (the target is still
//      standing and the separation is inside its own band), it rolls for the
//      counter. A counter that cannot happen draws nothing.
//   3. An ability command rolls once per unit its area covers and damages, in
//      ascending unit identifier order. A damaging cast harms only the caster's
//      opponents, so an ally in the blast and the caster in its own draw
//      nothing: the roll comes after the sparing, so a number is drawn only
//      where damage was really on the table. A restoring cast draws nothing at
//      all.
bool roll_hit(core::RandomState& random, std::uint8_t chance) noexcept {
    return random.roll_chance(
        core::RandomStream::hit,
        static_cast<std::uint32_t>(chance),
        hit_chance_bound
    );
}

// The bound every drop chance is rolled against, and the same honesty rule the
// hit chance keeps: an author writes a whole percentage and this is the number
// it is divided by.
constexpr std::uint32_t drop_chance_bound = 100U;

// Whether a defeated unit leaves what its type says it leaves, and the only
// place in the engine that asks.
//
// It draws from `core::RandomStream::drop`, which exists precisely so that this
// roll cannot move the hit stream: streams are identified per purpose and a
// stream's Nth number does not depend on how many numbers any other stream
// drew, so a battle fought against droppers rolls exactly the hit numbers the
// same battle fought against non-droppers rolls. `tests/simulation` pins that.
//
// The order, stated once so a reader can check it against the rules:
//
//   1. Exactly one draw per defeated unit whose type authors a drop below a
//      certainty. An absent drop draws nothing and leaves nothing, and an
//      authored hundred draws nothing and always drops, on plain
//      `core::RandomState::roll_chance` semantics, the same ones accuracy and
//      growth keep. A chance of zero is the third case `roll_chance` names, and
//      it is unreachable here on purpose: a drop is authored as a pair or not
//      at all, so "leaves nothing" has exactly one spelling and
//      `create_encounter` refuses the other. So content that authors no drop
//      moves this stream not at all, and the stream's Nth number belongs to the
//      Nth uncertain drop in the whole battle.
//   2. The draw happens at the moment of defeat, immediately after the
//      `unit_defeated` event and before anything else the command does, so the
//      draws fall in the order the defeats resolve.
//   3. Within one attack command that fells twice, the strike's kill is rolled
//      before the counterattack's, because the strike resolves first. A
//      counterattack kill is a defeat like any other and rolls exactly like
//      one.
//   4. Within one ability command that fells several, one roll per felled unit
//      in **ascending unit identifier order**: the order the area loop already
//      walks, and deliberately the same rule the hit stream states for the same
//      loop, so that one order covers both streams and neither can be read off
//      the other's.
//   5. A defeat with no cause would draw nothing, and there is none: every
//      defeat this engine produces names the unit that caused it. Nobody
//      claims a drop nobody made.
bool roll_drop(core::RandomState& random, std::uint8_t chance) noexcept {
    return random.roll_chance(
        core::RandomStream::drop,
        static_cast<std::uint32_t>(chance),
        drop_chance_bound
    );
}

// The chance a strike lands, and the only place in the engine that computes
// one. The attack branch, the counterattack branch, the ability branch and both
// halves of `forecast_attack` all call this, so the number a player is shown
// and the number `roll_hit` divides by cannot be two different numbers.
//
//   chance = clamp(accuracy + skill + luck - evasion - luck, 0, 100)
//              striker  ---^      ^          ^          ^--- struck
//
// Three properties, each deliberate:
//
//   - **It degrades to the authored accuracy.** With the four stats at zero on
//     both units the expression is the accuracy the weapon or cast was authored
//     with, which is already bounded to [0, 100] at every layer. Content
//     written before these stats existed therefore rolls against precisely the
//     number it rolled against before.
//   - **It is integer addition with one clamp**, evaluated wide enough that two
//     int16 stats cannot overflow it. No multiplication, no division, no
//     rounding: three toolchains have to produce the same byte, and a player
//     reading a panel has to be able to do the arithmetic in their head.
//   - **Luck appears twice with opposite signs.** It is the only term that
//     helps whichever side of the exchange its owner is on; skill helps only
//     the striker and evasion only the struck. A luck that only defended would
//     be evasion under a second name.
//
// The fold costs no draw of its own. `roll_hit` takes exactly one number per
// sub-certain strike, and a folded hundred or a folded zero draws nothing, just
// as an authored hundred or an authored zero draws nothing.
std::uint8_t hit_chance_for(
    const UnitSnapshot& striker,
    const UnitSnapshot& struck,
    std::uint8_t accuracy,
    std::int8_t advantage
) noexcept {
    // Held inside nought and a hundred by the clamp below, exactly as every
    // other term is, so a certain weapon striking with the advantage stays
    // certain and one striking into it can never go below never.
    const std::int32_t folded = static_cast<std::int32_t>(accuracy) +
                                advantage +
                                striker.skill + striker.luck -
                                struck.evasion - struck.luck;
    const std::int32_t bounded = std::min<std::int32_t>(
        static_cast<std::int32_t>(hit_chance_bound),
        std::max<std::int32_t>(0, folded)
    );
    return static_cast<std::uint8_t>(bounded);
}

// One blow's arithmetic brought back to the type health is kept in.
//
// Damage is computed wide, in `int32`, because the terms that build it sum past
// `int16`; health is `int16`; so every formula below ends in a narrowing. This
// is that narrowing, written once, with the floor and the ceiling both in it.
//
// The floor of one is the rule every blow has always had: a spear meeting the
// weapon it beats still hurts.
//
// **The ceiling is here because the argument that used to stand in for it
// stopped being true.** `maximum_stat` bounds every stat that reaches this
// arithmetic at half of `int16`'s range precisely so that *two* of them sum to
// 32 766 and the narrowing cannot wrap. The weapon triangle put a third term
// into `attack_damage`, and at that moment the guarantee quietly became false:
// a strength of 16 383 swinging a weapon of power 16 383 with an advantage of
// 999 narrowed to −31 771, the forecast promised it, `apply` delivered it, and
// being hit healed the target by thirty-one thousand. Both halves called the
// same wrapping function, so the promise survived and the rule did not.
//
// Saturating makes the narrowing total instead of conditional on an argument
// about which terms happen to be in the sum today. A term added tomorrow cannot
// reopen it, which is the difference between a bound that is kept and a bound
// that has to be re-proved by whoever adds the next one. The stat bounds stay
// where they are: they are what keep authored numbers sane and refuse absurd
// content at the gate, and this is what keeps the arithmetic honest whatever
// gets past one.
//
// Nothing a shipped board can reach changes value. Saturation differs from the
// old narrowing only where the old one wrapped, and every such case was already
// a blow that healed.
[[nodiscard]] std::int16_t narrowed_damage(std::int32_t raw) noexcept {
    constexpr std::int32_t ceiling =
        static_cast<std::int32_t>(std::numeric_limits<std::int16_t>::max());
    return static_cast<std::int16_t>(
        std::min<std::int32_t>(ceiling, std::max<std::int32_t>(1, raw))
    );
}

// The basic-attack formula, shared by apply() and forecast_attack() so a
// forecast can never promise a number the attack would not deliver.
std::int16_t attack_damage(
    const UnitSnapshot& attacker,
    const UnitSnapshot& target,
    const StrikeProfile& strike,
    std::int16_t advantage
) noexcept {
    // The advantage lands beside the striker's strength and the weapon's own
    // power, before the defender's armour, which is where the schema says it
    // does.
    const auto raw = static_cast<std::int32_t>(attacker.strength) +
                     strike.power + advantage - target.defense;
    return narrowed_damage(raw);
}

// One landed blow, spent against a unit's health and reported.
//
// Every place damage is taken in this file goes through here: the swing, the
// counter it provokes, and each unit a cast covers. The reason is that the
// lower bound of the subtraction is not always zero, and a bound written out
// three times is a bound that can come to be written three different ways.
//
// The bound is `floor_of`, which is the function `forecast_attack` calls when it
// predicts the same blow. That shared call is the whole promise: a forecast that
// said a character would be left standing is a forecast this delivers, because
// there is one floor and both halves ask for it rather than each clamping its
// own answer.
//
// `damage` is reported raw: a blow that overkills says what it struck for and
// the health total is where the clamp shows. Where the floor is what stopped
// the total, an event says so, immediately after the damage event, so that a
// client is told rather than left to subtract two numbers and notice they do
// not add up.
void take_damage(
    UnitSnapshot& struck,
    UnitId by,
    std::int16_t damage,
    CommandResult& result
) {
    const std::int16_t health_before = struck.health;
    const std::int16_t floor = floor_of(struck);
    const std::int32_t unclamped =
        static_cast<std::int32_t>(struck.health) - damage;
    struck.health = static_cast<std::int16_t>(
        std::max<std::int32_t>(floor, unclamped)
    );
    result.events.push_back(
        {
            EventType::unit_damaged,
            struck.id,
            by,
            struck.position,
            damage,
            Outcome::ongoing
        }
    );
    result.events.back().excess_damage = static_cast<std::int16_t>(
        damage - (health_before - struck.health)
    );
    if (floor > 0 && unclamped <= 0) {
        result.events.push_back(
            {
                EventType::unit_endured,
                struck.id,
                by,
                struck.position,
                0,
                Outcome::ongoing
            }
        );
    }
}

// What a damaging cast takes off whoever it covers:
//
//   magical:  max(1, caster magic + power - resistance)
//   physical: max(1, power - defense)
//
// The magical case is shaped exactly like `attack_damage`: the striker's own
// stat, plus the implement's power, minus the defence it is resolved against.
// That is what makes a better mage cast harder. `magic` is folded in here
// and nowhere else, because here is the only place it could ever reach the
// board: nothing wields a magical weapon, so a magic stat this function
// ignored would be a stat that does nothing at all.
//
// The physical case is deliberately **not** symmetric, and the asymmetry is the
// decision rather than an oversight. `strength` already reaches the board, on
// every basic attack a unit makes. A physical ability priced by strength would
// be `strength + power - defense`, which is the swing formula character for
// character: the two would differ only in the number attached to the implement,
// and an ability's authored power would stop meaning "what this does" and start
// meaning "how much better than your sword this is". Every physical ability in
// shipped content would change what it deals without an author touching it.
//
// The honest cost, stated rather than hidden: a knight who grows strength
// swings harder and Power-Strikes exactly as hard as before. If content ever
// shows physical abilities needing to grow, the term to add is `strength`, and
// this is the one function it would be added to.
//
// At a `magic` of zero the magical case is `max(1, power - resistance)`.
std::int16_t ability_damage(
    const UnitSnapshot& caster,
    const AbilityDefinition& ability,
    const UnitSnapshot& affected
) noexcept {
    const bool magical = ability.damage_type == DamageType::magical;
    const std::int32_t offence = magical ? caster.magic : 0;
    const std::int32_t mitigation =
        magical ? affected.resistance : affected.defense;
    const std::int32_t raw = offence + ability.power - mitigation;
    // Two bounded terms rather than three, so this one does still fit by the
    // old argument. It narrows through the same function anyway: a formula that
    // is safe because of what it happens to add today is one term away from not
    // being, and that is exactly how `attack_damage` came to heal what it hit.
    return narrowed_damage(raw);
}


// The other half of what one cast does to one character, and the one place the
// clamp is written. `Encounter::apply` restores through this, so a policy
// pricing a heal and the heal itself cannot come to different answers about
// what a full-health character gains.
std::int16_t ability_restored(
    const AbilityDefinition& ability,
    const UnitSnapshot& affected
) noexcept {
    const std::int32_t missing =
        static_cast<std::int32_t>(affected.maximum_health) - affected.health;
    const std::int32_t given =
        std::min<std::int32_t>(missing, ability.power);
    return static_cast<std::int16_t>(std::max<std::int32_t>(0, given));
}

// The profile a unit defends with: the weapon in hand, which is what
// `create_encounter` already resolved into unit state. A counter is struck with
// what the unit is holding and never searches the rest of what it carries.
// Final Fantasy Tactics' `Counter` says "your equipped weapon", and searching
// would make the gate depend on a choice no player made.
StrikeProfile equipped_strike(const UnitSnapshot& unit) noexcept {
    return {
        unit.power, unit.minimum_reach, unit.maximum_reach, unit.accuracy,
        unit.weapon_type
    };
}

const WeaponDefinition* find_weapon(
    const std::vector<WeaponDefinition>& weapons,
    ContentId id
) noexcept {
    const auto found = std::find_if(
        weapons.begin(),
        weapons.end(),
        [id](const WeaponDefinition& weapon) { return weapon.id == id; }
    );
    return found == weapons.end() ? nullptr : &*found;
}

bool carries_weapon(const UnitSnapshot& unit, ContentId id) noexcept {
    return std::find(unit.weapon_ids.begin(), unit.weapon_ids.end(), id) !=
           unit.weapon_ids.end();
}

#ifdef GRANDLEON_WEAPON_CONDITION
const WeaponCondition* usable_copy(
    const UnitSnapshot& unit, ContentId weapon_id, std::uint64_t copy_id
) noexcept {
    const auto copy = std::find_if(unit.weapon_condition.begin(), unit.weapon_condition.end(),
        [&](const auto& entry) {
            return entry.uses != 0 && (weapon_id == 0 || entry.weapon_id == weapon_id) &&
                   (copy_id == 0 || entry.copy_id == copy_id) && carries_weapon(unit, entry.weapon_id);
        });
    return copy != unit.weapon_condition.end() ? &*copy : nullptr;
}

bool carries_untracked_weapon(const UnitSnapshot& unit, ContentId id) noexcept {
    const auto stack = std::find_if(unit.carried_inventory.begin(), unit.carried_inventory.end(),
        [id](const auto& entry) { return entry.category == core::ContentCategory::weapon && entry.content_id == id; });
    if (stack == unit.carried_inventory.end()) return false;
    const auto tracked = std::count_if(unit.weapon_condition.begin(), unit.weapon_condition.end(),
        [id](const auto& entry) { return entry.weapon_id == id; });
    return tracked < stack->quantity;
}

ContentId usable_untracked_weapon(const UnitSnapshot& unit, ContentId requested) noexcept {
    for (const auto id : unit.weapon_ids) {
        if ((requested == 0 || requested == id) && carries_untracked_weapon(unit, id)) return id;
    }
    return 0;
}

void refresh_worn_weapon(UnitSnapshot& unit, const std::vector<WeaponDefinition>& weapons) noexcept {
    if (unit.weapon_condition.empty()) return;
    const auto* copy = usable_copy(unit, 0, 0);
    const auto* weapon = find_weapon(weapons, copy != nullptr ? copy->weapon_id : usable_untracked_weapon(unit, 0));
    unit.power = weapon != nullptr ? weapon->power : 0;
    unit.minimum_reach = weapon != nullptr ? weapon->minimum_reach : 1;
    unit.maximum_reach = weapon != nullptr ? widened_reach(weapon->maximum_reach, unit.reach_bonus) : 0;
    unit.accuracy = weapon != nullptr ? weapon->accuracy : 0;
    unit.weapon_type = weapon != nullptr ? weapon->weapon_type : 0;
}

void spend_weapon_use(UnitSnapshot& unit, const StrikeProfile& strike) noexcept {
    if (strike.condition.copy_id == 0) return;
    const auto copy = std::find_if(unit.weapon_condition.begin(), unit.weapon_condition.end(),
        [&strike](const auto& entry) { return entry.copy_id == strike.condition.copy_id; });
    --copy->uses;
}
#endif

void refresh_carried_equipment(UnitSnapshot& unit, const std::vector<WeaponDefinition>& weapons) {
    refresh_usable_inventory(unit, weapons);
#ifdef GRANDLEON_WEAPON_CONDITION
    refresh_worn_weapon(unit, weapons);
#endif
}

// Resolves the weapon an attack names into the profile the rules read. A zero
// identity is the weapon in hand, which is exactly what the unit's own power
// and band already describe, so an attack that names nothing resolves to that.
// The two refusals are decided here, ahead of anything about the target, so the
// error names what the player got wrong.
CommandError resolve_strike(
    const UnitSnapshot& unit,
    const std::vector<WeaponDefinition>& weapons,
    ContentId weapon_id,
    StrikeProfile& strike
#ifdef GRANDLEON_WEAPON_CONDITION
    , std::uint64_t weapon_copy_id = 0
#endif
) noexcept {
#ifdef GRANDLEON_WEAPON_CONDITION
    const WeaponCondition* copy = nullptr;
    if (weapon_copy_id == ordinary_weapon_copy) {
        if (weapon_id == 0 || !carries_weapon(unit, weapon_id) || !carries_untracked_weapon(unit, weapon_id))
            return CommandError::unavailable_weapon;
    } else if (!unit.weapon_condition.empty() || weapon_copy_id != 0) {
        const bool use_equipped = weapons.empty() && weapon_id == 0 && weapon_copy_id == 0;
        copy = usable_copy(unit, weapon_id, weapon_copy_id);
        if (copy != nullptr) {
            weapon_id = copy->weapon_id;
        } else {
            if (weapon_copy_id != 0) return CommandError::unavailable_weapon;
            weapon_id = usable_untracked_weapon(unit, weapon_id);
            if (weapon_id == 0) return CommandError::unavailable_weapon;
        }
        if (use_equipped) {
            strike = equipped_strike(unit);
            if (copy != nullptr) strike.condition = *copy;
            return CommandError::none;
        }
    }
#endif
    if (weapon_id == 0) {
        strike = equipped_strike(unit);
        return CommandError::none;
    }
    const WeaponDefinition* weapon = find_weapon(weapons, weapon_id);
    if (weapon == nullptr) return CommandError::unknown_weapon;
    if (!carries_weapon(unit, weapon_id)) {
        return CommandError::unavailable_weapon;
    }
    // The striker's own bonus goes on whichever weapon they drew, not only on
    // the one in their hand: an archer written to shoot further shoots further
    // with every bow she carries.
    strike = {
        weapon->power,
        weapon->minimum_reach,
        widened_reach(weapon->maximum_reach, unit.reach_bonus),
        weapon->accuracy,
        weapon->weapon_type
    };
#ifdef GRANDLEON_WEAPON_CONDITION
    if (copy != nullptr) strike.condition = *copy;
#endif
    return CommandError::none;
}

// A counter requires a surviving defender and an equipped weapon in range.
// Action points are irrelevant. The forecast supplies projected health, and
// apply supplies actual health after the first blow.
bool counters(
    const UnitSnapshot& defender, std::int16_t health_after, std::uint32_t separation,
    [[maybe_unused]] const std::vector<WeaponDefinition>& weapons, StrikeProfile& answer
) noexcept {
    if (health_after <= 0) return false;
#ifdef GRANDLEON_WEAPON_CONDITION
    return resolve_strike(defender, weapons, 0, answer) == CommandError::none &&
        within_reach(separation, answer.minimum_reach, answer.maximum_reach);
#else
    if (!within_reach(separation, defender.minimum_reach, defender.maximum_reach)) return false;
    answer = equipped_strike(defender);
    return true;
#endif
}

// What holding the better weapon is worth in this blow: nothing, the game's
// advantage, or that advantage the other way round.
//
// **One function, called wherever a blow is priced and wherever one is
// forecast**, for the reason `floor_of` is one function: a number shown and a
// number spent that were worked out in two places are two rules, and the day
// they disagree a player is shown a forecast the blow does not deliver.
//
// The edges are directed and never name their own type, so at most one of the
// two lookups can answer: a strike is made with the advantage, or into it, and
// never both. A weapon of no kind, a defender holding nothing, and a game
// stating no advantage all come out as nothing, which is what every battle
// fought before a triangle could be drawn does.
struct Advantage final {
    std::int16_t damage{};
    std::int8_t accuracy{};
};

[[nodiscard]] Advantage advantage_of(
    const std::vector<WeaponTypeDefinition>& types,
    ContentId striking_with,
    ContentId struck_holding
) noexcept {
    if (striking_with == 0 || struck_holding == 0) return {};
    const auto beats = [&types](ContentId one, ContentId other) {
        const auto found = std::find_if(
            types.begin(),
            types.end(),
            [one](const WeaponTypeDefinition& type) { return type.id == one; }
        );
        if (found == types.end()) return static_cast<const WeaponTypeDefinition*>(nullptr);
        const auto& edges = found->strong_against;
        return std::find(edges.begin(), edges.end(), other) != edges.end()
                   ? &*found
                   : static_cast<const WeaponTypeDefinition*>(nullptr);
    };
    if (const WeaponTypeDefinition* up = beats(striking_with, struck_holding)) {
        return {up->damage, static_cast<std::int8_t>(up->accuracy)};
    }
    if (const WeaponTypeDefinition* down = beats(struck_holding, striking_with)) {
        return {
            static_cast<std::int16_t>(-down->damage),
            static_cast<std::int8_t>(-static_cast<int>(down->accuracy))
        };
    }
    return {};
}

// The direction an advantage carried, from what it was worth rather than from
// the edge that produced it. Both terms are signed together by `advantage_of`
// -- it negates the pair when the strike is made *into* the advantage -- so
// either one answers, and an edge authored at nothing correctly leans nowhere.
[[nodiscard]] WeaponLean lean_of(Advantage advantage) noexcept {
    if (advantage.damage > 0 || advantage.accuracy > 0) {
        return WeaponLean::advantage;
    }
    if (advantage.damage < 0 || advantage.accuracy < 0) {
        return WeaponLean::disadvantage;
    }
    return WeaponLean::none;
}

[[nodiscard]] Advantage strike_advantage(
    const EncounterSnapshot& state, const UnitSnapshot& attacker,
    const UnitSnapshot& defender, const StrikeProfile& strike
) noexcept {
    if (state.role_matchups.active()) {
        return {state.role_matchups.modifier(attacker.unit_type_id, defender.unit_type_id), 0};
    }
    return advantage_of(state.weapon_types, strike.weapon_type, defender.weapon_type);
}

const ItemDefinition* find_item(
    const std::vector<ItemDefinition>& items,
    ContentId id
) noexcept {
    const auto found = std::find_if(
        items.begin(),
        items.end(),
        [id](const ItemDefinition& item) { return item.id == id; }
    );
    return found == items.end() ? nullptr : &*found;
}

// Where in a unit's carried list an item sits, or the list's length when it is
// not carried at all. The index is what the count lives at, and the two lists
// are the same length by construction, so one search answers both questions.
std::size_t carried_slot(const UnitSnapshot& unit, ContentId id) noexcept {
    for (std::size_t i = 0; i < unit.item_ids.size(); ++i) {
        if (unit.item_ids[i] == id) return i;
    }
    return unit.item_ids.size();
}

// Resolves the item a use names into the definition the rules read, deciding
// every refusal that belongs to the item itself before anything about the
// target is looked at. That is the same order `resolve_strike` keeps, and for
// the same reason: the error names what the player got wrong. There is no
// zero-means-in-hand case here, because nothing in a pack is in hand.
//
// The four refusals are ordered the way a player asks the questions: does this
// item exist, am I carrying it, have I any left, and is it worth using. That
// puts `unusable_item` last, after the two that say something about this
// character's pack, because "you are not carrying that" is the more actionable
// answer to a use of a keepsake nobody holds.
CommandError resolve_use(
    const UnitSnapshot& unit,
    const std::vector<ItemDefinition>& items,
    ContentId item_id,
    const ItemDefinition*& item,
    std::size_t& slot
) noexcept {
    item = item_id == 0 ? nullptr : find_item(items, item_id);
    if (item == nullptr) return CommandError::unknown_item;
    slot = carried_slot(unit, item_id);
    if (slot == unit.item_ids.size()) return CommandError::unavailable_item;
    if (unit.item_counts[slot] == 0U) return CommandError::depleted_item;
    if (item->kind == ItemKind::none) return CommandError::unusable_item;
    return CommandError::none;
}

// Membership test for an enumerated area shape centred on `centre`.
//
// The rule `Encounter::apply` walks a cast's covered characters with, the one
// `area_tiles` draws a splash from, and the one `forecast_ability` asks before
// it prices anything. Internal again: it was published so `engine/tactics`
// could stop keeping a copy, and `forecast_ability` answers that now.
bool area_covers(
    AreaShape shape,
    std::uint8_t radius,
    Position centre,
    Position candidate
) noexcept {
    const std::uint32_t separation = distance(centre, candidate);
    switch (shape) {
        case AreaShape::single: return separation == 0U;
        case AreaShape::cross: return separation <= 1U;
        case AreaShape::diamond: return separation <= radius;
    }
    return false;
}

const AbilityDefinition* find_ability(
    const std::vector<AbilityDefinition>& abilities,
    ContentId id
) noexcept {
    const auto found = std::find_if(
        abilities.begin(),
        abilities.end(),
        [id](const AbilityDefinition& ability) { return ability.id == id; }
    );
    return found == abilities.end() ? nullptr : &*found;
}

bool owns_ability(const UnitSnapshot& unit, ContentId id) noexcept {
    return std::find(unit.ability_ids.begin(), unit.ability_ids.end(), id) !=
           unit.ability_ids.end();
}

// Whether the cell at `slot` takes a unit carrying `crossings`. An empty
// terrain list is an all-open board: every package written before terrain had
// a meaning, and every caller that has none to give.
bool passable(
    const std::vector<Terrain>& terrain,
    std::size_t slot,
    std::uint8_t crossings
) noexcept {
    if (terrain.empty()) return true;
    if (slot >= terrain.size()) return false;
    return can_enter(terrain[slot], crossings);
}

// What the cell at `slot` charges, before the walker's own crossings are asked.
// An empty list is a board where every step costs one: every package written
// before ground had a price, and every caller that has none to give.
std::uint8_t authored_cost(
    const std::vector<std::uint8_t>& movement_cost,
    std::size_t slot
) noexcept {
    if (slot >= movement_cost.size()) return movement_cost_step;
    return movement_cost[slot];
}

// The working memory one movement search needs, kept so that a caller making
// many of them in a row can make them all out of one allocation each.
//
// **This is a console concern and it is a real one.** `danger_tiles` runs one
// search per character on a side; the sweep below allocates a cost grid and a
// bucket per payable total, so a board of ninety opponents asked for a warning
// spent several hundred trips through the heap on a machine whose campaign ROM
// has already run out of contiguous memory on tens of bytes
// (`platform/client/include/grandleon/client/turn_client.hpp`). Measured on the
// host at 98 characters, the client averaged 276 allocations per button press
// against 60 on the largest board either shipped game has.
//
// It changes no answer. The buffers are cleared to exactly the state a fresh
// search would have found them in, so a field computed through a reused scratch
// and a field computed through a new one are the same field, and the canonical
// hash never sees either.
struct MovementScratch final {
    explicit MovementScratch(const EncounterSnapshot& snapshot, bool limit_to_sight = true)
#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
        : sight(limit_to_sight ? allied_sight(snapshot) : std::vector<std::uint8_t>{}) {}
    bool permits(std::size_t slot) const noexcept {
        return sight.empty() || (slot < sight.size() && sight[slot] != 0U);
    }
    std::vector<std::uint8_t> sight;
#else
    { (void)snapshot; (void)limit_to_sight; }
    constexpr bool permits(std::size_t) const noexcept { return true; }
#endif
    std::vector<std::uint32_t> spent;
    std::vector<std::vector<Position>> buckets;
};

// The movement sweep itself, writing into `scratch.spent`.
//
// Split out of `movement_field` rather than duplicated: this is the single
// definition of movement that `movement_field`'s own comment describes, and the
// public function below is now a thin allocating wrapper over it. Nothing about
// the rule moved.
void fill_movement_field(
    const EncounterSnapshot& snapshot,
    Position origin,
    std::uint8_t allowance,
    std::uint8_t crossings,
    Side mover,
    MovementScratch& scratch,
    bool keep_occupied = false
) {
    const std::size_t cells =
        static_cast<std::size_t>(snapshot.width) * snapshot.height;
    scratch.spent.assign(cells, unreachable_cost);
    if (cells == 0U) return;
    if (!in_bounds(origin, snapshot.width, snapshot.height)) return;
    std::vector<std::uint32_t>& spent = scratch.spent;
    const auto index_of = [&snapshot](Position position) {
        return static_cast<std::size_t>(position.y) * snapshot.width +
               static_cast<std::size_t>(position.x);
    };
    if (!scratch.permits(index_of(origin))) return;
    spent[index_of(origin)] = 0U;

    // One bucket per payable total, swept in ascending order. Every entry costs
    // at least one and the allowance is a byte, so the totals worth reaching
    // are a short, dense, known range. That makes the queue an array of them
    // and the search a sweep, with no ordering structure to get wrong and no
    // comparator whose ties could decide anything.
    //
    // Sweeping totals in order is what makes the first price recorded for a
    // cell its cheapest: nothing found later can undercut a total already
    // passed, because no step is free. A cell reached again more cheaply is
    // reached from a *lower* bucket than the one it is queued in, so it
    // overwrites its entry and the stale one is skipped when its bucket comes
    // round. Neighbours are still visited in the same fixed order everything
    // else in this file uses, though nothing here depends on it: the least a
    // cell can cost is the least it can cost whatever order the board is walked
    // in, so this answer is a fact about the board and not about the traversal.
    //
    // Reused rather than rebuilt: `clear()` on each keeps the storage a
    // previous search grew, which is the whole of what this scratch is for. The
    // outer vector only ever grows, so a caller sweeping characters of
    // different allowances settles at the widest one it has seen.
    const std::size_t wanted = static_cast<std::size_t>(allowance) + 1U;
    std::vector<std::vector<Position>>& buckets = scratch.buckets;
    if (buckets.size() < wanted) buckets.resize(wanted);
    for (std::size_t index = 0; index < wanted; ++index) buckets[index].clear();
    buckets[0].push_back(origin);
    constexpr std::pair<std::int16_t, std::int16_t> steps[] = {
        {0, -1}, {1, 0}, {0, 1}, {-1, 0}
    };
    for (std::uint32_t total = 0; total <= allowance; ++total) {
        std::vector<Position>& bucket = buckets[total];
        for (std::size_t index = 0; index < bucket.size(); ++index) {
            const Position position = bucket[index];
            // Superseded: this cell was reached again for less after it was
            // queued here, and the cheaper arrival has already been walked out
            // of. Nothing is gained by walking out of it twice.
            if (spent[index_of(position)] != total) continue;
            for (const auto& [dx, dy] : steps) {
                const Position next{
                    static_cast<std::int16_t>(position.x + dx),
                    static_cast<std::int16_t>(position.y + dy)
                };
                if (!in_bounds(next, snapshot.width, snapshot.height)) continue;
                const std::size_t slot = index_of(next);
                if (!scratch.permits(slot)) continue;
                // An opponent is a wall. An ally is walked through and priced
                // like any other cell, so a path may cross it. It is struck out
                // of the result below, so no walk may stop on it.
                if (blocks_passage(snapshot.units, next, mover)) continue;
                if (!passable(snapshot.terrain, slot, crossings)) continue;
                const std::uint32_t arrival =
                    total + entry_cost(
                                authored_cost(snapshot.movement_cost, slot),
                                crossings
                            );
                if (arrival > allowance) continue;
                if (arrival >= spent[slot]) continue;
                spent[slot] = arrival;
                buckets[arrival].push_back(next);
            }
        }
    }

    // Nobody finishes a walk on somebody else. An ally's tile was priced above
    // because a path is allowed to cross it; it is struck out here because
    // standing there is a different question, and the answer to that one is the
    // same for both sides. Struck out at the end rather than refused during the
    // sweep so that the cheapest way *past* an ally is still the cheapest way to
    // everything beyond it.
    //
    // Walking the roster rather than the board, because the roster is the
    // shorter list on every board this engine runs and because the tiles held
    // are exactly the tiles it names. `origin` is exempt: the moving character
    // is standing there and has always been in its own result.
    if (keep_occupied) return;
    for (const UnitSnapshot& unit : snapshot.units) {
        if (!on_board(unit)) continue;
        if (unit.position == origin) continue;
        if (!in_bounds(unit.position, snapshot.width, snapshot.height)) {
            continue;
        }
        spent[index_of(unit.position)] = unreachable_cost;
    }
}

}  // namespace

#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
std::vector<std::uint8_t> allied_sight(const EncounterSnapshot& snapshot) {
    if (!sight_rules_active(snapshot)) return {};
    std::vector<std::uint8_t> mask(static_cast<std::size_t>(snapshot.width) * snapshot.height);
    if (!snapshot.player_sight.empty()) {
        const auto count = std::min(mask.size(), snapshot.player_sight.size());
        for (std::size_t index = 0; index < count; ++index)
            mask[index] = snapshot.player_sight[index] == SightTile::visible;
        return mask;
    }
    const int radius = snapshot.allied_sight_radius;
    for (const UnitSnapshot& ally : snapshot.units) {
        if (!provides_allied_sight(snapshot, ally)) continue;
        const int top = std::max(0, ally.position.y - radius);
        const int bottom = std::min(static_cast<int>(snapshot.height) - 1, ally.position.y + radius);
        for (int y = top; y <= bottom; ++y) {
            const int dy = y - ally.position.y;
            const int x_radius = radius - (dy < 0 ? -dy : dy);
            const int left = std::max(0, ally.position.x - x_radius);
            const int right = std::min(static_cast<int>(snapshot.width) - 1, ally.position.x + x_radius);
            for (int x = left; x <= right; ++x) {
                const Position tile{static_cast<std::int16_t>(x), static_cast<std::int16_t>(y)};
                auto& seen = mask[sight_index(snapshot, tile)];
                if (!seen && sight_ray_reaches(snapshot, ally.position, tile)) seen = 1U;
            }
        }
    }
    return mask;
}
#endif

std::vector<std::uint32_t> movement_field(
    const EncounterSnapshot& snapshot,
    Position origin,
    std::uint8_t allowance,
    std::uint8_t crossings,
    Side mover
) {
    MovementScratch scratch(snapshot, mover == Side::first);
    fill_movement_field(
        snapshot, origin, allowance, crossings, mover, scratch
    );
    return std::move(scratch.spent);
}

namespace {

// The nearest tile to `origin` that is free and this character could stand on,
// or `origin` itself when that already is.
//
// Breadth-first over the board in the same fixed neighbour order everything
// else here uses, so "nearest" is nearest by the board's own geometry and a tie
// is broken by that order rather than by anything an author could have typed
// differently. It follows passability, which is the point: a wave authored
// behind a wall comes in behind the wall or not at all, rather than stepping
// through it.
//
// Unbounded in steps, and deliberately blind to price: this is a search for
// somewhere to stand rather than a walk anybody has to make, and a wave marches
// onto the board from off it rather than paying its way across. Nearest is
// nearest in tiles, so a landing does not drift because the ground between two
// candidates happens to be slow. It answers false only for a board with no free
// standable tile within reach of the authored one at all.
bool nearest_standing_tile(
    const std::vector<UnitSnapshot>& units,
    std::uint16_t width,
    std::uint16_t height,
    const std::vector<Terrain>& terrain,
    Position origin,
    std::uint8_t crossings,
    Position& landing
) {
    const auto index_of = [width](Position position) {
        return static_cast<std::size_t>(position.y) * width +
               static_cast<std::size_t>(position.x);
    };
    const auto standable = [&](Position position) {
        return !occupied(units, position) &&
               passable(terrain, index_of(position), crossings);
    };
    if (standable(origin)) {
        landing = origin;
        return true;
    }
    std::vector<std::uint8_t> visited(
        static_cast<std::size_t>(width) * height, 0U
    );
    std::deque<Position> frontier;
    frontier.push_back(origin);
    visited[index_of(origin)] = 1U;
    constexpr std::pair<std::int16_t, std::int16_t> steps[] = {
        {0, -1}, {1, 0}, {0, 1}, {-1, 0}
    };
    while (!frontier.empty()) {
        const Position position = frontier.front();
        frontier.pop_front();
        for (const auto& [dx, dy] : steps) {
            const Position next{
                static_cast<std::int16_t>(position.x + dx),
                static_cast<std::int16_t>(position.y + dy)
            };
            if (!in_bounds(next, width, height)) continue;
            const std::size_t slot = index_of(next);
            if (visited[slot] != 0U) continue;
            visited[slot] = 1U;
            if (!passable(terrain, slot, crossings)) continue;
            if (standable(next)) {
                landing = next;
                return true;
            }
            frontier.push_back(next);
        }
    }
    return false;
}

// A unit falling, and the drop roll that follows it, written once.
//
// The three places a unit can fall are a strike, the counterattack it provoked,
// and a cast's area. All come through here, so they cannot disagree about the
// order of the two events, about who claims the drop, or about when the stream
// is drawn from. `roll_drop` states the consumption order this call site
// realises.
void record_defeat(
    EncounterSnapshot& state,
    UnitSnapshot& fallen,
    UnitId claimant,
    CommandResult& result
) {
    result.events.push_back(
        {
            EventType::unit_defeated,
            fallen.id,
            claimant,
            fallen.position,
            0,
            Outcome::ongoing
        }
    );
    if (state.inventory_mode == InventoryMode::carried && fallen.drop_inventory_on_defeat) {
        const auto drop_stack = [&](const CarriedStack& stack) {
            const auto identity = state.next_ground_item_id++;
            state.ground_items.push_back({identity, fallen.position, stack});
            // Event quantities are signed16; split a large unlimited pack's
            // stack without narrowing or losing copies during settlement.
            std::uint32_t remaining = stack.quantity;
            while (remaining) {
                const auto quantity = static_cast<std::int16_t>(std::min<std::uint32_t>(remaining, 32767U));
                Event dropped;
                dropped.type = EventType::inventory_dropped;
                dropped.unit_id = fallen.id;
                dropped.position = fallen.position;
                dropped.content_id = stack.content_id;
                dropped.content_category = stack.category;
                dropped.ground_item_id = identity;
                dropped.amount = quantity;
                result.events.push_back(dropped);
                remaining -= static_cast<std::uint32_t>(quantity);
            }
        };
        for (const auto& stack : fallen.carried_inventory) {
#ifdef GRANDLEON_WEAPON_CONDITION
            auto remainder = stack;
            if (stack.category == core::ContentCategory::weapon) {
                for (const auto& copy : fallen.weapon_condition) {
                    if (copy.weapon_id != stack.content_id || remainder.quantity == 0) continue;
                    drop_stack({stack.category, stack.content_id, 1});
                    state.ground_items.back().condition = copy;
                    --remainder.quantity;
                }
            }
            if (remainder.quantity != 0) drop_stack(remainder);
#else
            drop_stack(stack);
#endif
        }
        fallen.carried_inventory.clear();
        fallen.weapon_ids.clear();
        fallen.item_ids.clear();
        fallen.item_counts.clear();
#ifdef GRANDLEON_WEAPON_CONDITION
        fallen.weapon_condition.clear();
#endif
    }
    if (state.inventory_mode == InventoryMode::carried) {
        const auto leave = [&](core::ContentCategory category, ContentId content) {
            const auto identity = state.next_ground_item_id++;
            state.ground_items.push_back({identity, fallen.position, {category, content, 1}});
            Event dropped;
            dropped.type = EventType::item_dropped;
            dropped.unit_id = fallen.id;
            dropped.related_unit_id = claimant;
            dropped.position = fallen.position;
            dropped.amount = 1;
            dropped.content_id = content;
            dropped.content_category = category;
            dropped.ground_item_id = identity;
            result.events.push_back(dropped);
        };
        // Stable consumption order: item roll, then weapon roll. Gold is a
        // guaranteed award and draws no random number.
        if (fallen.drop_item_id && roll_drop(state.random, fallen.drop_chance))
            leave(core::ContentCategory::item, fallen.drop_item_id);
        if (fallen.drop_weapon_id && roll_drop(state.random, fallen.drop_weapon_chance))
            leave(core::ContentCategory::weapon, fallen.drop_weapon_id);
    } else if (fallen.drop_item_id != 0 && claimant != 0 &&
               roll_drop(state.random, fallen.drop_chance)) {
        state.drops.push_back({fallen.id, claimant, fallen.drop_item_id});
        result.events.push_back({EventType::item_dropped, fallen.id, claimant,
                                 fallen.position, 1, Outcome::ongoing, fallen.drop_item_id});
    }
    if (fallen.drop_gold && claimant) {
        Event gold;
        gold.type = EventType::gold_gained;
        gold.unit_id = fallen.id;
        gold.related_unit_id = claimant;
        gold.position = fallen.position;
        gold.amount = static_cast<std::int16_t>(fallen.drop_gold);
        gold.content_category = core::ContentCategory::currency;
        gold.content_id = core::gold_currency_id;
        result.events.push_back(gold);
    }
}

void hash_byte(std::uint64_t& hash, std::uint8_t value) noexcept {
    hash ^= value;
    hash *= 1099511628211ULL;
}

template <typename Integer>
void hash_integer(std::uint64_t& hash, Integer value) noexcept {
    using Unsigned = std::make_unsigned_t<Integer>;
    Unsigned bits = static_cast<Unsigned>(value);
    for (std::size_t index = 0; index < sizeof(Integer); ++index) {
        hash_byte(hash, static_cast<std::uint8_t>(bits));
        bits = static_cast<Unsigned>(bits >> 8U);
    }
}

// Which of a character's optional parts `canonical_hash` is about to fold.
//
// There are six parts and eight bits, because two of the six are pairs: a talk
// record and the departure it can end in, an arrival round and whether it has
// come. A bit apiece keeps the encoding injective over every snapshot rather
// than only over the ones content can currently reach. Eight is also
// exactly one byte, so the whole announcement costs one.
//
// Four of the eight are the whole of their part: a flag is one bit, and a bit
// saying the flag is set has already said it. The fold itself argues why the
// announcement is made rather than inferred.
constexpr std::uint8_t present_talk_record = 1U << 0U;
constexpr std::uint8_t present_departed = 1U << 1U;
constexpr std::uint8_t present_arrival_round = 1U << 2U;
constexpr std::uint8_t present_unarrived = 1U << 3U;
constexpr std::uint8_t present_endures = 1U << 4U;
constexpr std::uint8_t present_walk_spent = 1U << 5U;
constexpr std::uint8_t present_points_spent = 1U << 6U;
constexpr std::uint8_t present_reach_bonus = 1U << 7U;

}  // namespace

// Turns every authored recurrence into the characters it actually means, in
// definition order with a wave's arrivals adjacent, and answers false for an
// arrival nothing could honour.
//
// Done here in the rules rather than in a loader on purpose. Expanding in a loader would
// be one rule kept in two places that have to agree, which is the thing
// `engine/simulation/README.md` §conformance exists to forbid.
//
// The first arrival keeps the identifier the content gave it, so an objective,
// a talk or a campaign join that names the placement names the first of the
// wave. Every later arrival is a character the content did not name and takes
// **the lowest identifier the definition does not use**: lowest-unused rather
// than largest-plus-one because authored identities are content hashes and
// adding to the largest of them can wrap, while a scan cannot.
//
// **Those identifiers are handed out in identifier order, not in authored
// order**, and that is the load-bearing half of this function. A lowest-unused
// scan is a running state, so walking the waves in the order somebody happened
// to list them would give `[A, B]` and `[B, A]` different identifiers for the
// same two waves, and therefore different canonical hashes for the same
// content. Walking them by the identity the content gave them, a content hash
// and the order the board is kept in anyway, makes the assignment a fact about
// the waves rather than about the listing. It is what
// makes `engine/simulation/README.md`'s claim that a board is keyed by unit
// identity rather than by source insertion order true of the identifiers as
// well as of the walk, and it is what lets different content paths emit their
// units in whatever order each finds natural without
// the two disagreeing about the battle.
namespace {

// Add one authored delta to one board unit, saturating at both ends.
//
// The floor is `floor` rather than the storage type's minimum, because the
// numbers this lands on have meanings below which they stop being numbers: a
// character with no health is a corpse and a character with no movement cannot
// take a step. The compiler already refuses a delta that would go there, so
// this is the second of two locks on the same door: content that reached a
// console through some other tool still cannot produce a unit the rules have no
// reading for.
template <typename Value>
void add_signed_saturating(
    Value& target,
    std::int16_t delta,
    std::int64_t floor,
    std::int64_t ceiling = static_cast<std::int64_t>(
        std::numeric_limits<Value>::max()
    )
) noexcept {
    const std::int64_t held = static_cast<std::int64_t>(
        std::numeric_limits<Value>::max()
    );
    const std::int64_t stop = ceiling < held ? ceiling : held;
    const std::int64_t total =
        static_cast<std::int64_t>(target) + static_cast<std::int64_t>(delta);
    const std::int64_t landed = total > stop ? stop : total;
    target = static_cast<Value>(landed < floor ? floor : landed);
}

}  // namespace

void apply_stat_offsets(
    UnitDefinition& unit,
    const core::StartingStatOffsets& offsets
) noexcept {
    using SpecificStat = core::StartingStat;
    const auto delta = [&offsets](SpecificStat stat) -> std::int16_t {
        return offsets[static_cast<std::size_t>(stat)];
    };
    // The floors are the ones each stat's own authored field admits, which is
    // the rule the compiler validates against and is repeated here rather than
    // inferred, so the two cannot drift into disagreeing about what a legal
    // character is.
    add_signed_saturating(unit.health, delta(SpecificStat::health), 1);
    add_signed_saturating(
        unit.strength, delta(SpecificStat::strength), 0, maximum_stat
    );
    add_signed_saturating(
        unit.defense, delta(SpecificStat::defense), 0, maximum_stat
    );
    add_signed_saturating(
        unit.resistance, delta(SpecificStat::resistance), 0, maximum_stat
    );
    add_signed_saturating(unit.movement, delta(SpecificStat::movement), 1);
    add_signed_saturating(
        unit.action_points, delta(SpecificStat::action_points), 1
    );
    add_signed_saturating(unit.skill, delta(SpecificStat::skill), 0);
    add_signed_saturating(unit.luck, delta(SpecificStat::luck), 0);
    add_signed_saturating(unit.evasion, delta(SpecificStat::evasion), 0);
    add_signed_saturating(
        unit.magic, delta(SpecificStat::magic), 0, maximum_stat
    );
    // Speed is delta-able although it is not growable. Growth refuses it
    // because a level-up is a roll that would reshuffle turn order inside a
    // battle the player is already standing in; an authored delta draws from no
    // stream, is fixed before the campaign is founded, and is read off the info
    // sheet before anybody commits, so turn order is computed from it once,
    // exactly as it is computed from a class's own authored speed.
    add_signed_saturating(unit.speed, delta(SpecificStat::speed), 1);
}

bool expand_arrivals(
    const std::vector<UnitDefinition>& authored,
    std::vector<UnitDefinition>& expanded
) {
    // How many characters each authored placement means, judged before any
    // identifier is handed out. The assignment below walks the placements in a
    // different order than the emission does, and a rule that refused a board
    // would otherwise refuse it after having already spent identifiers on it.
    std::vector<std::uint16_t> times(authored.size(), 0U);
    for (std::size_t slot = 0; slot < authored.size(); ++slot) {
        const UnitDefinition& unit = authored[slot];
        const bool recurs = unit.arrival_every != 0 || unit.arrival_times != 0;
        if (unit.arrival_round == 0) {
            // A recurrence with no first arrival is a wave with nowhere to
            // start, which is a number an author meant something by and this
            // engine would otherwise drop on the floor.
            if (recurs) return false;
            times[slot] = 1U;
            continue;
        }
        // The first round is the round the battle opens in. See
        // `UnitDefinition::arrival_round`.
        if (unit.arrival_round < 2U) return false;
        times[slot] = 1U;
        if (recurs) {
            if (unit.arrival_every == 0U || unit.arrival_times < 2U ||
                unit.arrival_times > maximum_arrivals) {
                return false;
            }
            times[slot] = unit.arrival_times;
        }
    }

    // The placements that recur, in the order of the identities the content
    // gave them. Ties keep their authored order, which is the only thing left
    // to break them by; a board holding two placements under one identity is
    // refused as `duplicate_unit` a moment later regardless.
    std::vector<std::size_t> recurring;
    for (std::size_t slot = 0; slot < authored.size(); ++slot) {
        if (times[slot] > 1U) recurring.push_back(slot);
    }
    std::stable_sort(
        recurring.begin(), recurring.end(),
        [&](std::size_t lhs, std::size_t rhs) {
            return authored[lhs].id < authored[rhs].id;
        }
    );

    std::set<UnitId> used;
    for (const UnitDefinition& unit : authored) used.insert(unit.id);
    // Each recurring placement's later arrivals, by the slot they belong to.
    std::vector<std::vector<UnitId>> later(authored.size());
    for (const std::size_t slot : recurring) {
        for (std::uint16_t index = 1; index < times[slot]; ++index) {
            UnitId next = 1;
            while (used.find(next) != used.end()) ++next;
            used.insert(next);
            later[slot].push_back(next);
        }
    }

    for (std::size_t slot = 0; slot < authored.size(); ++slot) {
        const UnitDefinition& unit = authored[slot];
        for (std::uint16_t index = 0; index < times[slot]; ++index) {
            UnitDefinition copy = unit;
            // The recurrence is spent: each expanded character states the one
            // round it comes on, so nothing downstream has to expand anything
            // a second time.
            copy.arrival_every = 0U;
            copy.arrival_times = 0U;
            if (unit.arrival_round != 0U) {
                const std::uint64_t round =
                    static_cast<std::uint64_t>(unit.arrival_round) +
                    static_cast<std::uint64_t>(index) * unit.arrival_every;
                // `maximum_arrival_round` rather than the field's own ceiling:
                // the `unit_arrived` event reports the round in progress in an
                // `int16`, and a number a client cannot be told is a number an
                // author is told about here instead.
                if (round > maximum_arrival_round) return false;
                copy.arrival_round = static_cast<std::uint32_t>(round);
                // The ceiling is asked of arrivals rather than of placements,
                // because a wave is the one thing here that turns one authored
                // line into many characters. A board with more placements than
                // a board has cells is refused by the gate that counts cells.
                if (expanded.size() >= maximum_board_cells) return false;
            }
            if (index > 0) copy.id = later[slot][index - 1U];
            expanded.push_back(std::move(copy));
        }
    }
    return true;
}

std::string_view error_name(CreateError error) noexcept {
    switch (error) {
        case CreateError::none: return "none";
        case CreateError::invalid_map: return "invalid_map";
        case CreateError::invalid_unit: return "invalid_unit";
        case CreateError::invalid_inventory: return "invalid_inventory";
        case CreateError::duplicate_unit: return "duplicate_unit";
        case CreateError::occupied_position: return "occupied_position";
        case CreateError::missing_side: return "missing_side";
        case CreateError::invalid_ability: return "invalid_ability";
        case CreateError::invalid_objective: return "invalid_objective";
        case CreateError::invalid_weapon: return "invalid_weapon";
        case CreateError::invalid_item: return "invalid_item";
        case CreateError::invalid_deployment: return "invalid_deployment";
        case CreateError::invalid_arrival: return "invalid_arrival";
        case CreateError::invalid_weapon_type: return "invalid_weapon_type";
        case CreateError::invalid_role_matchups: return "invalid_role_matchups";
        case CreateError::unsupported_sight_rules: return "unsupported_sight_rules";
    }
    return "unknown";
}

std::string_view error_name(CommandError error) noexcept {
    switch (error) {
        case CommandError::none: return "none";
        case CommandError::encounter_complete: return "encounter_complete";
        case CommandError::unknown_unit: return "unknown_unit";
        case CommandError::defeated_unit: return "defeated_unit";
        case CommandError::wrong_side: return "wrong_side";
        case CommandError::invalid_command: return "invalid_command";
        case CommandError::inventory_disabled: return "inventory_disabled";
        case CommandError::inventory_full: return "inventory_full";
        case CommandError::unknown_ground_item: return "unknown_ground_item";
        case CommandError::ground_out_of_reach: return "ground_out_of_reach";
        case CommandError::unavailable_inventory: return "unavailable_inventory";
        case CommandError::invalid_inventory: return "invalid_inventory";
        case CommandError::purchase_wrong_seat: return "purchase_wrong_seat";
        case CommandError::purchase_sold_out: return "purchase_sold_out";
        case CommandError::purchase_insufficient_gold: return "purchase_insufficient_gold";
        case CommandError::checkpoint_failed: return "checkpoint_failed";
        case CommandError::invalid_destination: return "invalid_destination";
        case CommandError::occupied_destination:
            return "occupied_destination";
        case CommandError::unknown_target: return "unknown_target";
        case CommandError::target_defeated: return "target_defeated";
        case CommandError::friendly_target: return "friendly_target";
        case CommandError::target_out_of_range: return "target_out_of_range";
        case CommandError::unknown_ability: return "unknown_ability";
        case CommandError::unavailable_ability: return "unavailable_ability";
        case CommandError::activation_in_progress:
            return "activation_in_progress";
        case CommandError::no_action_points: return "no_action_points";
        case CommandError::unknown_weapon: return "unknown_weapon";
        case CommandError::unavailable_weapon: return "unavailable_weapon";
        case CommandError::unknown_item: return "unknown_item";
        case CommandError::unavailable_item: return "unavailable_item";
        case CommandError::depleted_item: return "depleted_item";
        case CommandError::unusable_item: return "unusable_item";
        case CommandError::wrong_phase: return "wrong_phase";
        case CommandError::undeployable_unit: return "undeployable_unit";
        case CommandError::outside_zone: return "outside_zone";
        case CommandError::not_talkable: return "not_talkable";
        case CommandError::target_departed: return "target_departed";
        case CommandError::target_unarrived: return "target_unarrived";
        case CommandError::unarrived_unit: return "unarrived_unit";
        case CommandError::already_acted: return "already_acted";
        case CommandError::already_moved: return "already_moved";
        case CommandError::departed_unit: return "departed_unit";
    }
    return "unknown";
}

Encounter::Encounter(EncounterSnapshot state) : state_(std::move(state)) {}

#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
std::size_t next_patrol_waypoint(
    const std::vector<Position>& route, Position current, std::size_t waypoint
) noexcept {
    if (waypoint >= route.size()) waypoint = 0;
    for (std::size_t checked = 0; checked < route.size(); ++checked) {
        if (!(route[waypoint] == current)) break;
        if (++waypoint == route.size()) waypoint = 0;
    }
    return waypoint;
}
#endif

#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
bool valid_allied_sight_rules(const EncounterDefinition& definition) noexcept {
    return definition.allied_sight_radius == 0U ||
        (definition.inventory_mode == InventoryMode::legacy && !definition.battle_merchant &&
         definition.deployment_tiles.empty() && definition.hidden_items.empty() &&
         definition.entry_areas.empty() && definition.talk_replies.empty() &&
         std::none_of(definition.units.begin(), definition.units.end(), [](const auto& unit) {
             return !unit.ability_ids.empty() || !unit.item_ids.empty() ||
                 unit.talk_record_id != 0U || unit.arrival_round != 0U;
         }));
}
#endif

Encounter::CreateResult create_encounter(const EncounterDefinition& definition) {
    EncounterSnapshot state;
    if(static_cast<unsigned>(definition.inventory_mode)>1U)
        return {CreateError::invalid_inventory,Encounter(std::move(state))};
#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
    if (!valid_allied_sight_rules(definition))
        return {CreateError::unsupported_sight_rules, Encounter(std::move(state))};
    state.allied_sight_radius = definition.allied_sight_radius;
#endif
    state.inventory_mode=definition.inventory_mode;
    state.width = definition.width;
    state.height = definition.height;
    if (definition.width == 0 || definition.height == 0 ||
        definition.width >
            static_cast<std::uint16_t>(
                std::numeric_limits<std::int16_t>::max()
            ) ||
        definition.height >
            static_cast<std::uint16_t>(
                std::numeric_limits<std::int16_t>::max()
            ) ||
        static_cast<std::uint32_t>(definition.width) * definition.height >
            maximum_board_cells) {
        return {CreateError::invalid_map, Encounter(std::move(state))};
    }
    // Terrain is either absent, meaning an all-open board, or exactly one cell
    // per cell.
    // A partial board would make the rule depend on where a unit happened to
    // stand, so it is refused rather than padded.
    if (!definition.terrain.empty() &&
        definition.terrain.size() !=
            static_cast<std::size_t>(definition.width) * definition.height) {
        return {CreateError::invalid_map, Encounter(std::move(state))};
    }
    for (const Terrain cell : definition.terrain) {
        if (cell != Terrain::open && cell != Terrain::water &&
            cell != Terrain::heights) {
            return {CreateError::invalid_map, Encounter(std::move(state))};
        }
    }
    state.terrain = definition.terrain;
    // The board's price, on exactly the terms its passability is on: absent,
    // meaning a board where every step costs one, or one entry per cell. A
    // partial list is refused rather than padded, for the reason a partial
    // terrain list is.
    //
    // Zero is refused too, and it is the one value that has to be. A cell
    // charging nothing is not cheap ground, it is a walk with no end: a
    // character could cross any number of such cells inside one allowance, and
    // the straight-line refusal `Encounter::reachable` opens with, sound only
    // because no step is free, would start turning down tiles the fill could
    // actually reach. `entry_cost` floors what it is handed for the callers it
    // cannot vet; content this engine is given gets told instead.
    if (!definition.movement_cost.empty() &&
        definition.movement_cost.size() !=
            static_cast<std::size_t>(definition.width) * definition.height) {
        return {CreateError::invalid_map, Encounter(std::move(state))};
    }
    for (const std::uint8_t cell : definition.movement_cost) {
        if (cell < movement_cost_step) {
            return {CreateError::invalid_map, Encounter(std::move(state))};
        }
    }
    state.movement_cost = definition.movement_cost;

    // The deployment region, sorted row-major so that the order an author
    // happened to type the tiles in cannot reach the canonical hash, and
    // checked for duplicates so that "how many tiles are there" has one answer.
    // Terrain is deliberately not consulted: a region tile nobody could stand
    // on is refused by the compiler, where the author is.
    state.deployment_tiles = definition.deployment_tiles;
    std::sort(
        state.deployment_tiles.begin(),
        state.deployment_tiles.end(),
        [](Position lhs, Position rhs) {
            return lhs.y != rhs.y ? lhs.y < rhs.y : lhs.x < rhs.x;
        }
    );
    for (std::size_t index = 0; index < state.deployment_tiles.size(); ++index) {
        const Position tile = state.deployment_tiles[index];
        if (!in_bounds(tile, definition.width, definition.height) ||
            (index > 0 && tile == state.deployment_tiles[index - 1])) {
            return {
                CreateError::invalid_deployment,
                Encounter(std::move(state))
            };
        }
    }
    // Whether the encounter opens in the phase is decided at the very end of
    // this function, after the dice are seeded. See there for why.

    std::set<ContentId> ability_ids;
    for (const AbilityDefinition& ability : definition.abilities) {
        if (ability.id == 0 || !bounded_stat(ability.power) ||
            ability.minimum_reach > ability.maximum_reach ||
            !ability_ids.insert(ability.id).second) {
            return {CreateError::invalid_ability, Encounter(std::move(state))};
        }
    }

    std::set<ContentId> weapon_ids;
    for (const WeaponDefinition& weapon : definition.weapons) {
        if (weapon.id == 0 || !bounded_stat(weapon.power) ||
            weapon.minimum_reach == 0 ||
            weapon.minimum_reach > weapon.maximum_reach ||
            !weapon_ids.insert(weapon.id).second) {
            return {CreateError::invalid_weapon, Encounter(std::move(state))};
        }
    }

    // Which kinds of weapon beat which, judged on the terms every other content
    // list here is judged on.
    //
    // **It is the one list that used to reach a board unexamined.** The package
    // loader vets a kind as it decodes it (`read_weapon_type`) and the compiler
    // refuses a malformed one where the author is, so package loading was
    // covered while a direct call was not. A gate every route passes through belongs here,
    // which is the only place all of them meet.
    //
    // A kind naming itself is the live one. The edges are directed and at most
    // one of `advantage_of`'s two lookups may answer; a kind that beats itself
    // makes both answer, so every mirror match is priced twice and a blade
    // collects a bonus for meeting the thing it is holding.
    //
    // `strong_against` is deliberately *not* resolved against this list. A kind
    // that beats nothing carries no edges and is not carried here at all, so
    // requiring every named kind to appear would refuse every board whose
    // weapons name kinds that simply have no advantage anywhere -- which is
    // every board in both shipped games.
    std::set<ContentId> weapon_type_ids;
    for (const WeaponTypeDefinition& type : definition.weapon_types) {
        // `bounded_stat` because the advantage is a number the damage
        // arithmetic reads, exactly as a strength or a weapon's power is, and
        // it is bounded on the same terms. A negative one is refused here too:
        // an edge that *costs* its holder damage is the table read backwards,
        // and the schema has never offered one.
        if (type.id == 0 || type.accuracy > 100U ||
            !bounded_stat(type.damage) ||
            !weapon_type_ids.insert(type.id).second) {
            return {
                CreateError::invalid_weapon_type, Encounter(std::move(state))
            };
        }
        for (const ContentId beaten : type.strong_against) {
            if (beaten == 0 || beaten == type.id) {
                return {
                    CreateError::invalid_weapon_type,
                    Encounter(std::move(state))
                };
            }
        }
    }
    state.weapon_types = definition.weapon_types;
    if (!definition.role_matchups.valid()) {
        return {CreateError::invalid_role_matchups, Encounter(std::move(state))};
    }
    state.role_matchups = definition.role_matchups;

    std::set<ContentId> item_ids;
    for (const ItemDefinition& item : definition.items) {
        // A restoring item with no power restores nothing, which is an item
        // that exists to be wasted. Rejected here rather than at the point of
        // use, so the content is refused once instead of every battle.
        if (item.id == 0 || !bounded_stat(item.power) ||
            (item.kind != ItemKind::none && item.kind != ItemKind::restore) ||
            (item.kind == ItemKind::restore && item.power == 0) ||
            !item_ids.insert(item.id).second) {
            return {CreateError::invalid_item, Encounter(std::move(state))};
        }
    }
    if (definition.battle_merchant) {
        const auto& merchant = *definition.battle_merchant;
        if (state.inventory_mode != InventoryMode::carried ||
            !core::valid_battle_merchant(merchant, state.width, state.height) ||
            item_ids.find(merchant.item_id) == item_ids.end()) {
            return {CreateError::invalid_inventory, Encounter(std::move(state))};
        }
        if (state.terrain.empty()) {
            state.terrain.resize(static_cast<std::size_t>(state.width) * state.height, Terrain::open);
        }
        const auto tile = static_cast<std::size_t>(merchant.y) * state.width + static_cast<std::size_t>(merchant.x);
        state.terrain[tile] = Terrain::merchant;
        state.battle_merchant = merchant;
    }
    std::set<ContentId> discovery_flags;
    std::set<std::pair<std::int16_t, std::int16_t>> discovery_cells;
    if (definition.hidden_items.size() > core::maximum_hidden_items) {
        return {CreateError::invalid_item, Encounter(std::move(state))};
    }
    for (const auto& hidden : definition.hidden_items) {
        if (definition.inventory_mode != InventoryMode::carried ||
            !in_bounds({hidden.x, hidden.y}, state.width, state.height) ||
            hidden.flag == 0 || !discovery_flags.insert(hidden.flag).second ||
            !discovery_cells.emplace(hidden.x, hidden.y).second ||
            (hidden.weapon ? weapon_ids.count(hidden.item) : item_ids.count(hidden.item)) == 0) {
            return {CreateError::invalid_item, Encounter(std::move(state))};
        }
    }
    state.hidden_items = definition.hidden_items;

    // The waves, turned into the characters they mean, before anything is
    // judged, so that an arrival is validated by exactly the rules a placement
    // is, once, rather than by a second copy of them.
    std::vector<UnitDefinition> units;
    units.reserve(definition.units.size());
    if (!expand_arrivals(definition.units, units)) {
        return {CreateError::invalid_arrival, Encounter(std::move(state))};
    }

    std::set<ContentId> area_ids;
    std::set<UnitId> gated_arrivals;
    if (definition.entry_areas.size() > 32U) {
        return {CreateError::invalid_arrival, Encounter(std::move(state))};
    }
    for (const auto& area : definition.entry_areas) {
        std::set<std::pair<std::int16_t, std::int16_t>> tiles;
        if (area.id == 0 || !area_ids.insert(area.id).second ||
            area.tiles.empty() || area.tiles.size() > 16U || area.arrivals.size() > 32U ||
            (area.dialogue_id == 0 && area.arrivals.empty())) {
            return {CreateError::invalid_arrival, Encounter(std::move(state))};
        }
        for (const auto tile : area.tiles) {
            if (!in_bounds(tile, state.width, state.height) ||
                !tiles.emplace(tile.x, tile.y).second) {
                return {CreateError::invalid_arrival, Encounter(std::move(state))};
            }
        }
        for (const auto id : area.arrivals) {
            const auto unit = std::find_if(units.begin(), units.end(),
                [id](const UnitDefinition& candidate) { return candidate.id == id; });
            if (unit == units.end() || unit->arrival_round != 0 ||
                !gated_arrivals.insert(id).second) {
                return {CreateError::invalid_arrival, Encounter(std::move(state))};
            }
            unit->arrival_round = maximum_arrival_round;
        }
    }
    state.entry_areas = definition.entry_areas;

    std::set<UnitId> ids;
#ifdef GRANDLEON_WEAPON_CONDITION
    std::set<std::uint64_t> copy_ids;
#endif
    bool first = false;
    bool second = false;
    for (UnitDefinition& unit : units) {
#ifdef GRANDLEON_WEAPON_CONDITION
        if (!unit.weapon_condition.empty()) {
            if (definition.inventory_mode != InventoryMode::carried) {
                return {CreateError::invalid_inventory, Encounter(std::move(state))};
            }
            std::size_t authored_copies = 0;
            for (const auto& stack : unit.carried_inventory) {
                if (stack.category != core::ContentCategory::weapon) continue;
                const auto tracked = std::count_if(unit.weapon_condition.begin(), unit.weapon_condition.end(),
                    [&stack](const auto& entry) { return entry.weapon_id == stack.content_id; });
                if (tracked > stack.quantity) {
                    return {CreateError::invalid_inventory, Encounter(std::move(state))};
                }
                authored_copies += static_cast<std::size_t>(tracked);
            }
            if (authored_copies != unit.weapon_condition.size() ||
                std::any_of(unit.weapon_condition.begin(), unit.weapon_condition.end(), [&copy_ids](const auto& entry) {
                    return entry.copy_id == 0 || entry.copy_id == ordinary_weapon_copy ||
                        !copy_ids.insert(entry.copy_id).second;
                })) {
                return {CreateError::invalid_inventory, Encounter(std::move(state))};
            }
        }
#endif
        if (std::any_of(unit.enemy_stat_ranges.begin(), unit.enemy_stat_ranges.end(),
            [](const auto& range) { return range.authored(); })) {
            if (unit.side != Side::second || std::any_of(unit.enemy_stat_ranges.begin(), unit.enemy_stat_ranges.end(),
                [](const auto& range) { return !range.valid(); })) {
                return {CreateError::invalid_unit, Encounter(std::move(state))};
            }
            apply_stat_offsets(unit, core::roll_starting_stats(unit.enemy_stat_ranges,
                definition.starting_stat_seed, unit.id));
        }
        // Every stat that reaches the damage arithmetic is bounded above as
        // well as below. See `maximum_stat`: the sum of two of them is narrowed
        // back to the `int16` health is kept in, so an unbounded pair wraps
        // negative and a blow heals what it hits.
        if (unit.id == 0 || unit.unit_type_id == 0 ||
            !valid_side(unit.side) || unit.health <= 0 ||
            !bounded_stat(unit.strength) || !bounded_stat(unit.power) ||
            !bounded_stat(unit.defense) || !bounded_stat(unit.resistance) ||
            unit.skill < 0 || unit.luck < 0 ||
            unit.evasion < 0 || !bounded_stat(unit.magic) ||
            unit.action_points == 0 || unit.minimum_reach == 0 ||
            unit.minimum_reach > unit.maximum_reach ||
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
            unit.patrol_route.size() > std::numeric_limits<std::uint16_t>::max() ||
#endif
            !in_bounds(unit.position, definition.width, definition.height)) {
            return {CreateError::invalid_unit, Encounter(std::move(state))};
        }
        if(unit.drop_gold>32767U || unit.drop_weapon_chance>100U ||
           ((unit.drop_weapon_id==0)!=(unit.drop_weapon_chance==0)) ||
           (unit.drop_weapon_id && weapon_ids.find(unit.drop_weapon_id)==weapon_ids.end()))
            return {CreateError::invalid_inventory,Encounter(std::move(state))};
        if(definition.inventory_mode==InventoryMode::carried){
            if(unit.carry_capacity>64U || (!unit.states_carry_capacity && unit.carry_capacity) ||
               validate_carried(unit.carried_inventory,unit.states_carry_capacity,unit.carry_capacity)!=InventoryError::none)
                return {CreateError::invalid_inventory,Encounter(std::move(state))};
            for(const auto& stack:unit.carried_inventory){
                if((stack.category==core::ContentCategory::weapon && weapon_ids.find(stack.content_id)==weapon_ids.end()) ||
                   (stack.category==core::ContentCategory::item && item_ids.find(stack.content_id)==item_ids.end()))
                    return {CreateError::invalid_inventory,Encounter(std::move(state))};
            }
            for(const auto weapon:unit.weapon_ids){
                if(std::none_of(unit.carried_inventory.begin(),unit.carried_inventory.end(),[weapon](const auto& stack){
                    return stack.category==core::ContentCategory::weapon && stack.content_id==weapon;
                })) return {CreateError::invalid_inventory,Encounter(std::move(state))};
            }
        } else if(unit.states_carry_capacity || !unit.carried_inventory.empty() || unit.drop_weapon_id || unit.drop_inventory_on_defeat) {
            return {CreateError::invalid_inventory,Encounter(std::move(state))};
        }
        // A unit standing where it could never walk is authored nonsense.
        // Letting it stand there and step out would make the board's one
        // impassable cell a special case forever.
        if (!passable(
                state.terrain,
                static_cast<std::size_t>(unit.position.y) * definition.width +
                    static_cast<std::size_t>(unit.position.x),
                unit.crossings
            )) {
            return {CreateError::invalid_unit, Encounter(std::move(state))};
        }
        for (const ContentId ability : unit.ability_ids) {
            if (ability_ids.find(ability) == ability_ids.end()) {
                return {
                    CreateError::invalid_ability,
                    Encounter(std::move(state))
                };
            }
        }
        for (const ContentId weapon : unit.weapon_ids) {
            if (weapon_ids.find(weapon) == weapon_ids.end()) {
                return {
                    CreateError::invalid_weapon,
                    Encounter(std::move(state))
                };
            }
        }
        // A satchel is a list of slots, so a repeated identity would give one
        // item two counts and make "how many do I have" ambiguous. The counts
        // are either supplied one-for-one or absent, and absent means one of
        // each: what a unit type's authored list says, before a campaign
        // inventory has anything to say about it.
        if (!unit.item_counts.empty() &&
            unit.item_counts.size() != unit.item_ids.size()) {
            return {CreateError::invalid_item, Encounter(std::move(state))};
        }
        std::set<ContentId> carried_items;
        for (const ContentId item : unit.item_ids) {
            if (item_ids.find(item) == item_ids.end() ||
                !carried_items.insert(item).second) {
                return {CreateError::invalid_item, Encounter(std::move(state))};
            }
        }
        for (const std::uint16_t count : unit.item_counts) {
            if (count == 0U) {
                return {CreateError::invalid_item, Encounter(std::move(state))};
            }
        }
        // A drop is authored as a pair or not at all. A chance with nothing to
        // leave is a roll whose outcome was never written down; something to
        // leave with no chance of leaving it is an outcome nothing reaches.
        // Both are refused here rather than half-honoured, so that an author
        // who wrote one field and forgot the other hears about it once instead
        // of wondering why the picket never drops anything.
        //
        // The identity is deliberately not checked against `definition.items`.
        // A drop is recorded and handed to nobody, so the battle never reads
        // what it does; requiring the definition would force every board a
        // dropper can stand on to register an item nothing on it carries.
        if ((unit.drop_item_id == 0) != (unit.drop_chance == 0) ||
            unit.drop_chance > 100U) {
            return {CreateError::invalid_item, Encounter(std::move(state))};
        }
        std::vector<std::uint16_t> counts = unit.item_counts;
        if (counts.empty()) counts.assign(unit.item_ids.size(), 1U);
        if (!ids.insert(unit.id).second) {
            return {CreateError::duplicate_unit, Encounter(std::move(state))};
        }
        // Only the opening arrangement is judged against itself. A character
        // who comes in on the sixth round does not share the board with the
        // characters standing on it at the opening, and where its authored tile
        // is held when its round comes it takes the nearest one it can. So two
        // waves may be authored onto one tile, and a wave may be authored onto
        // a tile somebody starts on.
        if (unit.arrival_round == 0U && occupied(state.units, unit.position)) {
            return {
                CreateError::occupied_position,
                Encounter(std::move(state))
            };
        }
        // The first weapon a unit carries is the weapon in hand. Resolving it
        // here rather than trusting the caller to have flattened it means one
        // definition of "equipped" instead of one per caller; a unit that
        // carries nothing keeps the power and band it was defined with.
        StrikeProfile equipped{
            unit.power, unit.minimum_reach, unit.maximum_reach, unit.accuracy,
            ContentId{}
        };
        if (!unit.weapon_ids.empty()) {
            const WeaponDefinition* in_hand =
                find_weapon(definition.weapons, unit.weapon_ids.front());
            if (in_hand == nullptr) {
                return {
                    CreateError::invalid_weapon,
                    Encounter(std::move(state))
                };
            }
            equipped = {
                in_hand->power,
                in_hand->minimum_reach,
                in_hand->maximum_reach,
                in_hand->accuracy,
                in_hand->weapon_type
            };
        }
        // And then whatever the unit itself adds to what it is holding. Done
        // after the resolution rather than before it, because the band the
        // resolution produces is the one being widened: a bare-handed unit
        // widens the band it was defined with, and an armed one widens its
        // weapon's. This is the number `canonical_hash` folds.
        equipped.maximum_reach =
            widened_reach(equipped.maximum_reach, unit.reach_bonus);
        // A side counts as present only through somebody standing on the board
        // when the battle opens. See `CreateError::missing_side`: a side made
        // entirely of waves is a side that can take no command, and on a board
        // where that is true of either side nothing can ever be accepted, so no
        // round turns and no wave lands.
        if (unit.arrival_round == 0U) {
            first = first || unit.side == Side::first;
            second = second || unit.side == Side::second;
        }
        state.units.push_back(
            {
                unit.id,
                unit.unit_type_id,
                unit.side,
                // Nobody has spent a point of their own turn at the opening of
                // a battle. Stated here rather than beside the two flags below
                // because that is where the field stands. See the struct.
                0U,
                unit.position,
                unit.health,
                unit.health,
                unit.strength,
                equipped.power,
                unit.defense,
                unit.resistance,
                unit.skill,
                unit.luck,
                unit.evasion,
                unit.magic,
                unit.movement,
                unit.action_points,
                unit.speed,
                unit.acts_after_attacking,
                equipped.minimum_reach,
                equipped.maximum_reach,
                unit.ability_ids,
                // Nobody has acted and nobody has walked at the opening of a
                // battle.
                false,
                false,
                unit.weapon_ids,
                unit.crossings,
                equipped.accuracy,
                unit.item_ids,
                std::move(counts),
                unit.drop_item_id,
                unit.drop_chance,
                unit.reach_bonus,
                unit.talk_record_id,
                // Nobody has departed at the opening of a battle. Stated rather
                // than defaulted because the field beside it is authored and
                // this one never is: departure is something the battle does.
                false,
                unit.arrival_round,
                // And nobody with a wave to catch is here yet. A character who
                // authors no arrival is arrived from the opening, which is what
                // every character on every board written before waves says.
                unit.arrival_round == 0U,
                // Whether this character's health has a floor of one. Carried
                // across unchanged, like every other authored fact here: what
                // decides it is a campaign's business and the rules only obey it.
                unit.endures,
                // And the kind of what is in hand, resolved beside the power
                // and the band it came with.
                equipped.weapon_type,
                // Ownership routes local input; it changes no battle rule.
                // Legacy definitions state zero, which is player one for the
                // allied side and nobody for the opposing side.
                static_cast<std::uint8_t>(
                    unit.side == Side::first
                        ? (unit.local_player == 0U ? 1U : unit.local_player)
                        : 0U
                ),
                unit.defeat_ends_battle,
                unit.carried_inventory,
                unit.carry_capacity,
                unit.states_carry_capacity,
                unit.weapon_affinities,
                unit.states_weapon_affinities,
                unit.drop_gold,
                unit.drop_weapon_id,
                unit.drop_weapon_chance,
                unit.drop_inventory_on_defeat
            }
        );
#ifdef GRANDLEON_WEAPON_CONDITION
        state.units.back().weapon_condition = unit.weapon_condition;
        refresh_worn_weapon(state.units.back(), definition.weapons);
#endif
    }
    if (!first || !second) {
        return {CreateError::missing_side, Encounter(std::move(state))};
    }

    std::set<ContentId> objective_ids;
    for (const ObjectiveDefinition& objective : definition.objectives) {
        if (objective.id == 0 || !valid_side(objective.side) ||
            !objective_ids.insert(objective.id).second) {
            return {
                CreateError::invalid_objective,
                Encounter(std::move(state))
            };
        }
        const bool needs_target =
            objective.kind == ObjectiveKind::defeat_target ||
            objective.kind == ObjectiveKind::protect_target ||
            objective.kind == ObjectiveKind::reach_tiles;
        if (needs_target && ids.find(objective.target_unit_id) == ids.end()) {
            return {
                CreateError::invalid_objective,
                Encounter(std::move(state))
            };
        }
        // The count and the kind are one authored fact. A survive objective
        // with no count is a battle that was already over before it opened; a
        // count on a kind that cannot read one is a number nothing will ever
        // consult. Both are refused rather than half-honoured, on the standard
        // a half-authored drop already sets.
        const bool counts = objective.kind == ObjectiveKind::survive_rounds;
        if (counts != (objective.round_count != 0U)) {
            return {
                CreateError::invalid_objective,
                Encounter(std::move(state))
            };
        }
        const bool reaches = objective.kind == ObjectiveKind::reach_tiles;
        if (reaches != !objective.exit_tiles.empty() || objective.exit_tiles.size() > 16U) {
            return {CreateError::invalid_objective, Encounter(std::move(state))};
        }
        if (reaches) {
            const auto target = std::find_if(state.units.begin(), state.units.end(),
                [&objective](const UnitSnapshot& unit) { return unit.id == objective.target_unit_id; });
            if (target == state.units.end() || target->side != objective.side || target->arrival_round != 0U) {
                return {CreateError::invalid_objective, Encounter(std::move(state))};
            }
            std::set<std::pair<std::int16_t, std::int16_t>> exits;
            for (const Position tile : objective.exit_tiles) {
                if (!in_bounds(tile, state.width, state.height) ||
                    !passable(state.terrain, static_cast<std::size_t>(tile.y) * state.width +
                        static_cast<std::size_t>(tile.x), target->crossings) ||
                    !exits.emplace(tile.x, tile.y).second) {
                    return {CreateError::invalid_objective, Encounter(std::move(state))};
                }
            }
        }
        state.objectives.push_back({objective.id, ObjectiveState::pending});
    }

    std::sort(
        state.units.begin(),
        state.units.end(),
        [](const UnitSnapshot& lhs, const UnitSnapshot& rhs) {
            return lhs.id < rhs.id;
        }
    );

    Encounter encounter(std::move(state));
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
    for (auto& unit : units) {
        if (!unit.patrol_route.empty()) {
            encounter.patrol_routes_.emplace_back(unit.id, std::move(unit.patrol_route));
        }
    }
#endif
    encounter.state_.turn_order = definition.turn_order;
    // Whether this battle gives the round count consequence. Under an ordered
    // turn order the count is kept regardless; under alternating order this is
    // what decides whether it is kept at all, and a board that authors neither
    // an objective that reads it nor a character who arrives on one therefore
    // runs exactly the code, folds exactly the bytes and prints exactly the
    // line it did before rounds were counted under that order. See
    // `EncounterSnapshot::round`.
    encounter.counts_rounds_ =
        std::any_of(
            definition.objectives.begin(),
            definition.objectives.end(),
            [](const ObjectiveDefinition& objective) {
                return objective.kind == ObjectiveKind::survive_rounds;
            }
        ) ||
        std::any_of(
            encounter.state_.units.begin(),
            encounter.state_.units.end(),
            [](const UnitSnapshot& unit) { return unit.arrival_round != 0U; }
        );
    encounter.abilities_ = definition.abilities;
    encounter.weapons_ = definition.weapons;
    encounter.items_ = definition.items;
    encounter.objectives_ = definition.objectives;
    encounter.talk_replies_ = definition.talk_replies;
    std::sort(
        encounter.objectives_.begin(),
        encounter.objectives_.end(),
        [](const ObjectiveDefinition& lhs, const ObjectiveDefinition& rhs) {
            return lhs.id < rhs.id;
        }
    );
    std::sort(
        encounter.state_.objectives.begin(),
        encounter.state_.objectives.end(),
        [](const ObjectiveResult& lhs, const ObjectiveResult& rhs) {
            return lhs.id < rhs.id;
        }
    );
    // An ordered encounter names its first actor up front, so the caller never
    // has to guess who the turn belongs to. The exception is a battle that
    // opens in the deployment phase: there is no turn yet, and naming one would
    // be naming an activation nobody may spend. `begin_battle` names it at the
    // moment the phase closes, so an ordered board arranged by a player opens
    // on exactly the actor it would have opened on unarranged.
    if (encounter.state_.turn_order != TurnOrder::alternating &&
        encounter.state_.deployment_tiles.empty()) {
        // No wave can land here: the earliest arrival is the second round and
        // this is the opening of the first, so the events this advance is
        // handed are always none. Naming the sink rather than hiding it, so
        // that a future arrival with nowhere to be reported would not compile.
        CommandResult opening;
        encounter.begin_next_activation(Side::second, opening);
    }
    // The dice are seeded last, once the opening state is whatever it is going
    // to be, so that a derived seed is a function of the whole encounter: the
    // board, the units, the objectives and who acts first.
    //
    // A caller's seed is taken as given. Otherwise the seed is derived from the
    // encounter's own canonical hash, taken here while the random state is
    // still empty, which is the only source of variety a simulation forbidden
    // to read the clock has. Two identical encounters therefore roll identical
    // numbers; making a battle differ between playthroughs is the caller's job
    // and its seed is the field for it.
    encounter.state_.random.seed =
        definition.random_seed != 0
            ? definition.random_seed
            : core::derive_random_seed(encounter.canonical_hash());
    // And *then* the phase opens, which is the order rather than an accident.
    // A derived seed is a function of the board the dice will be rolled on,
    // and no die is rolled while that board is being arranged, so an encounter
    // with a region rolls exactly the numbers the same encounter without one
    // rolls. An encounter that authors none never enters the phase, and
    // every deployment command it is ever given is `wrong_phase`.
    encounter.state_.deploying = !encounter.state_.deployment_tiles.empty();
    return {CreateError::none, std::move(encounter)};
}

// Whether a walk from `origin` can afford `destination`: `movement_field`,
// which is the whole of the movement rule, asked about one cell. Terrain
// decides passage, the ground decides price, and `mover`'s side decides which
// characters are walls and which are squeezed past; no path is returned, so
// this answers what a move may reach rather than how it would get there.
//
// The straight-line refusal ahead of the search is not a second rule. No entry
// costs less than one, so no walk can be cheaper than its own length, and a
// destination further away than the allowance is unaffordable however the board
// is priced.
bool Encounter::reachable(
    Position origin,
    Position destination,
    std::uint8_t allowance,
    std::uint8_t crossings,
    Side mover
) const {
    if (origin == destination) return false;
    if (!in_bounds(destination, state_.width, state_.height)) return false;
    const std::uint32_t straight = distance(origin, destination);
    if (straight > allowance) return false;

    const std::vector<std::uint32_t> spent =
        movement_field(state_, origin, allowance, crossings, mover);
    const std::size_t slot =
        static_cast<std::size_t>(destination.y) * state_.width +
        static_cast<std::size_t>(destination.x);
    return spent[slot] != unreachable_cost;
}

// Objectives are evaluated in ascending identifier order after every accepted
// activation. The first decided objective sets the outcome.
void Encounter::evaluate_objectives(
    const UnitSnapshot& actor,
    CommandResult& result
) {
    Outcome decided = Outcome::ongoing;
    // Required characters are loss conditions, not competing win objectives.
    // Resolve before all ordinary goals, including a simultaneous final kill.
    const auto required = std::find_if(state_.units.begin(), state_.units.end(),
        [](const UnitSnapshot& unit) {
            return unit.defeat_ends_battle && unit.arrived && !unit.departed && unit.health <= 0;
        });
    const bool required_defeat = required != state_.units.end();
    if (required_defeat) {
        decided = required->side == Side::first ? Outcome::second_side_won : Outcome::first_side_won;
        for (std::size_t index = 0; index < objectives_.size(); ++index) {
            if (objectives_[index].side == required->side)
                state_.objectives[index].state = ObjectiveState::failed;
        }
    }
    for (std::size_t index = 0; !required_defeat && index < objectives_.size(); ++index) {
        const ObjectiveDefinition& objective = objectives_[index];
        ObjectiveResult& record = state_.objectives[index];
        if (record.state != ObjectiveState::pending) continue;

        const Side owner = objective.side;
        switch (objective.kind) {
            case ObjectiveKind::defeat_all_opponents:
                if (!has_living_unit(state_, other_side(owner))) {
                    record.state = ObjectiveState::satisfied;
                } else if (!has_living_unit(state_, owner)) {
                    record.state = ObjectiveState::failed;
                }
                break;
            case ObjectiveKind::defeat_target: {
                const UnitSnapshot* target =
                    find_unit(state_.units, objective.target_unit_id);
                if (target != nullptr && target->health <= 0) {
                    record.state = ObjectiveState::satisfied;
                } else if (target != nullptr && target->departed) {
                    // Talked off the board, so nobody can ever defeat them and
                    // this objective is not pending, it is lost. Deliberate,
                    // and the interesting half of the gesture: an author who
                    // writes both a kill objective and a talk mark on one
                    // character has authored a fork whose two routes exclude
                    // each other.
                    record.state = ObjectiveState::failed;
                }
                break;
            }
            case ObjectiveKind::protect_target: {
                const UnitSnapshot* target =
                    find_unit(state_.units, objective.target_unit_id);
                if (target != nullptr && target->health <= 0) {
                    record.state = ObjectiveState::failed;
                }
                // A departed character is left pending on purpose, and this is
                // the careful half. Their health will never reach zero, so the
                // objective's only transition can never fire and protecting
                // them has succeeded for good. Marking it *satisfied* would go
                // further and end the battle on the spot, because every
                // objective here is a win condition and the first one to
                // resolve decides the outcome. Talking to somebody you were
                // asked to protect would win the fight. Never failing is what
                // was earned; winning is not.
                break;
            }
            case ObjectiveKind::survive_rounds:
                // Satisfied the moment the authored round *completes*, which
                // is what `round` counts: a survive-seven objective resolves as
                // the seventh round closes, not at the start of the seventh and
                // not one command after the end of it. That boundary is why
                // `apply` asks the objectives again when a turn advance moved
                // the round.
                if (state_.round >= objective.round_count) {
                    record.state = ObjectiveState::satisfied;
                } else if (!has_living_unit(state_, owner)) {
                    // And failed when there is nobody left to survive,
                    // symmetrically with `defeat_all_opponents` above, and for
                    // a reason beyond the outcome: `campaign_runtime` steers
                    // its graph on objective *results*, so an objective that
                    // could only ever be satisfied or pending would be an edge
                    // an author could not write.
                    record.state = ObjectiveState::failed;
                }
                break;
            case ObjectiveKind::reach_tiles: {
                const UnitSnapshot* target = find_unit(state_.units, objective.target_unit_id);
                if (target == nullptr || target->health <= 0 || target->departed) {
                    record.state = ObjectiveState::failed;
                } else if (actor.id == target->id && std::any_of(result.events.begin(), result.events.end(),
                    [&objective](const Event& event) {
                        return event.type == EventType::unit_moved && event.unit_id == objective.target_unit_id &&
                            std::find(objective.exit_tiles.begin(), objective.exit_tiles.end(), event.position) != objective.exit_tiles.end();
                    })) {
                    record.state = ObjectiveState::satisfied;
                }
                break;
            }
        }

        if (decided != Outcome::ongoing) continue;
        if (record.state == ObjectiveState::satisfied) {
            decided = owner == Side::first ? Outcome::first_side_won
                                           : Outcome::second_side_won;
        } else if (record.state == ObjectiveState::failed) {
            decided = owner == Side::first ? Outcome::second_side_won
                                           : Outcome::first_side_won;
        }
    }

    // Backstop: a side with nothing left standing has lost, whatever its
    // objectives say. Without this an encounter whose objectives cannot be
    // decided by elimination would leave a wiped-out player on a board that
    // never ends.
    if (decided == Outcome::ongoing) {
        const Side first_check = objectives_.empty() ? actor.side : Side::first;
        const Side other = other_side(first_check);
        // An escort can still reach safety after the last opponent falls.
        const auto awaits_escort = [this](Side side) {
            for (std::size_t index = 0; index < objectives_.size(); ++index) {
                if (objectives_[index].side == side && objectives_[index].kind == ObjectiveKind::reach_tiles &&
                    state_.objectives[index].state == ObjectiveState::pending) return true;
            }
            return false;
        };
        if (!has_living_unit(state_, other) && !awaits_escort(first_check)) {
            decided = first_check == Side::first ? Outcome::first_side_won : Outcome::second_side_won;
        } else if (!has_living_unit(state_, first_check) && !awaits_escort(other)) {
            decided = other == Side::first ? Outcome::first_side_won : Outcome::second_side_won;
        }
    }

    if (decided == Outcome::ongoing) return;
    state_.outcome = decided;
    result.events.push_back(
        {
            EventType::encounter_completed,
            actor.id,
            0,
            actor.position,
            0,
            state_.outcome
        }
    );
}

// Stands every character whose round has come on the board.
//
// The tile is the one the content asked for when it is free and this character
// could stand on it, and otherwise the nearest tile that is. See
// `nearest_standing_tile`.
//
// The three answers not taken: refusing at compile time is not available,
// because whether a tile is held in round six is a fact about a battle rather
// than about content; displacing whoever stands there needs a second movement
// rule with a second set of refusals; and skipping the arrival makes a wave
// something a player switches off by standing on a tile. In this engine a
// forecast is a promise and a danger tile is a promise, and a wave an author
// wrote is one too.
//
// A board with no free standable tile left, every passable cell held, makes the
// arrival wait, and it comes in on the first round it can. Waiting
// rather than being dropped because the alternative is a character the content
// authored quietly ceasing to exist, and because the case is self-clearing:
// a board that full is a board on which somebody is about to fall or step
// aside. So the round an arrival is authored for is the earliest it can come,
// not a deadline it can miss.
//
// Nothing here draws from any random stream.
void Encounter::land_arrivals(CommandResult& result, const std::vector<UnitId>* only) {
    const std::uint32_t in_progress = state_.round + 1U;
    for (UnitSnapshot& unit : state_.units) {
        if (unit.arrived || unit.arrival_round > in_progress) continue;
        if (only && std::find(only->begin(), only->end(), unit.id) == only->end()) continue;
        if (!in_the_battle(unit)) continue;
        if (waits_for_entry_area(state_, unit.id)) continue;
        Position landing{};
        // Nowhere to stand at all: still marching, and asked again next round.
        // See above.
        if (!nearest_standing_tile(
                state_.units, state_.width, state_.height, state_.terrain,
                unit.position, unit.crossings, landing
            )) {
            continue;
        }
        unit.position = landing;
        unit.arrived = true;
        // The round in progress, in the `int16` every event reports a number
        // in. `maximum_arrival_round` is what makes this an exact report rather
        // than a hopeful one: no arrival may be authored past it, so the only
        // way `in_progress` could run beyond is a battle that has actually
        // played thirty-two thousand rounds with an arrival still waiting for a
        // free tile. The clamp is the backstop for that and nothing else: a
        // wrapped negative round would be a worse lie than a stuck one.
        result.events.push_back(
            {
                EventType::unit_arrived,
                unit.id,
                0,
                landing,
                static_cast<std::int16_t>(
                    in_progress > maximum_arrival_round ? maximum_arrival_round
                                                        : in_progress
                ),
                Outcome::ongoing
            }
        );
    }
}

// Opens the next activation.
//
// Under `initiative` that means picking the next actor, with ties breaking on
// the lowest unit identifier. Under `side_blocks` it means picking the next
// *side*, leaving the actor unnamed for whoever holds it to choose. Under both,
// a round ends when every living unit has acted.
void Encounter::begin_next_activation(Side previous, CommandResult& result) {
    if (state_.turn_order == TurnOrder::alternating) {
        state_.active_unit_id = 0;
        state_.remaining_action_points = 0;
        // A side with nobody standing hands the turn straight on. On a board
        // with no waves that cannot happen: a side with nobody left has lost
        // and the battle is over by the time this runs, so the loop settles on
        // its first pass. With a wave still marching the side is very much in
        // the battle and has simply nothing to spend this turn on, and leaving
        // a client holding a turn it cannot take would be the deadlock waves
        // would otherwise introduce.
        const std::size_t limit = state_.units.size() * 2U + 2U;
        Side next = other_side(previous);
        for (std::size_t attempt = 0; attempt <= limit; ++attempt) {
            state_.active_side = next;
            // A pass through an alternating turn order is one turn for each
            // side, so the round closes as the turn comes back round to the
            // side that opened the battle. Kept only where the content gives
            // the count consequence (see `EncounterSnapshot::round`), which is
            // why a board that authors neither an objective that reads it nor a
            // wave that arrives on it stands at zero.
            if (counts_rounds_ && next == Side::first) {
                ++state_.round;
                land_arrivals(result);
            }
            if (has_standing_unit(state_.units, next)) return;
            next = other_side(next);
        }
        return;
    }

    // Whose block it is, under `side_blocks`: the first side while anybody on
    // it still has a turn in hand, then the second, then the round turns. The
    // block order is read off `has_acted` alone rather than off who acted last,
    // so which block opens does not depend on the order the turns inside the
    // last one fell. And `has_acted` means *finished*, so a character who has
    // walked and not yet struck still holds the block open.
    const auto block_open = [this](Side side) {
        for (const UnitSnapshot& unit : state_.units) {
            if (unit.side == side && on_board(unit) && !unit.has_acted) {
                return true;
            }
        }
        return false;
    };

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (state_.turn_order == TurnOrder::side_blocks) {
            for (const Side side : {Side::first, Side::second}) {
                if (!block_open(side)) continue;
                // The side, and deliberately not the character. Zero here is
                // what `apply` reads as "nobody has begun a turn yet, so
                // anybody eligible may", which is the whole of free selection:
                // the vocabulary was already there and this order simply stops
                // spending it.
                state_.active_side = side;
                state_.active_unit_id = 0;
                state_.remaining_action_points = 0;
                return;
            }
        } else {
            const UnitSnapshot* best = next_initiative_unit(state_);
            if (best != nullptr) {
                state_.active_unit_id = best->id;
                state_.remaining_action_points = best->action_points;
                state_.active_side = best->side;
                return;
            }
        }
        // Everyone has acted: start a new round and look again. Whatever the
        // new round brings comes in before the second look, so a character who
        // arrives on this round takes its turn on it.
        for (UnitSnapshot& unit : state_.units) {
            unit.has_acted = false;
            unit.has_moved = false;
            unit.spent_action_points = 0U;
        }
        ++state_.round;
        land_arrivals(result);
    }
    // No living unit at all; the outcome check will have ended the encounter.
    state_.active_unit_id = 0;
    state_.remaining_action_points = 0;
}

std::array<UnitId, 3> upcoming_initiative(const EncounterSnapshot& snapshot) noexcept {
    std::array<UnitId, 3> actors{};
    if (snapshot.turn_order != TurnOrder::initiative || snapshot.deploying ||
        snapshot.outcome != Outcome::ongoing || snapshot.collecting_loot ||
        snapshot.active_unit_id == 0) return actors;

    const UnitSnapshot* previous = nullptr;
    const std::uint64_t current_round = static_cast<std::uint64_t>(snapshot.round) + 1U;
    std::uint64_t round = current_round;
    for (UnitId& actor : actors) {
        const bool later_round = round > current_round;
        const UnitSnapshot* next = next_initiative_unit(
            snapshot, previous, later_round, later_round ? 0 : snapshot.active_unit_id);
        if (next == nullptr) {
            ++round;
            const bool arrival_due = std::any_of(
                snapshot.units.begin(), snapshot.units.end(), [round](const UnitSnapshot& unit) {
                    return !unit.arrived && in_the_battle(unit) && unit.arrival_round <= round;
                });
            if (arrival_due) break;
            next = next_initiative_unit(snapshot, nullptr, true);
            if (next == nullptr) break;
        }
        actor = next->id;
        previous = next;
    }
    return actors;
}

void Encounter::enter_areas(const UnitSnapshot& actor, CommandResult& result) {
    if (actor.side != Side::first || state_.entry_areas.empty()) return;
    std::vector<UnitId> released;
    auto area = state_.entry_areas.begin();
    while (area != state_.entry_areas.end()) {
        if (std::find(area->tiles.begin(), area->tiles.end(), actor.position) == area->tiles.end()) {
            ++area;
            continue;
        }
        Event event;
        event.type = EventType::area_entered;
        event.unit_id = actor.id;
        event.position = actor.position;
        event.content_id = area->dialogue_id;
        result.events.push_back(event);
        for (const auto id : area->arrivals) {
            auto* unit = find_unit(state_.units, id);
            if (unit == nullptr) continue;
            unit->arrival_round = std::min(state_.round + 1U, maximum_arrival_round);
            released.push_back(id);
        }
        area = state_.entry_areas.erase(area);
    }
    if (!released.empty()) land_arrivals(result, &released);
}

void Encounter::discover_hidden_item(UnitSnapshot& actor, CommandResult& result) {
    if (actor.side != Side::first) return;
    const auto hidden = std::find_if(state_.hidden_items.begin(), state_.hidden_items.end(),
        [&actor](const auto& item) {
            return item.x == actor.position.x && item.y == actor.position.y;
        });
    if (hidden == state_.hidden_items.end()) return;
    const CarriedStack stack{
        hidden->weapon ? core::ContentCategory::weapon : core::ContentCategory::item,
        hidden->item, 1
    };
    Event found;
    found.type = EventType::hidden_item_found;
    found.unit_id = actor.id;
    found.position = actor.position;
    found.amount = 1;
    found.content_id = stack.content_id;
    found.content_category = stack.category;
    found.world_flag = hidden->flag;
    const bool packed = add_carried(actor.carried_inventory, stack,
        actor.states_carry_capacity, actor.carry_capacity) == InventoryError::none;
    if (!packed) {
        if (state_.next_ground_item_id == std::numeric_limits<std::uint64_t>::max()) return;
        found.ground_item_id = state_.next_ground_item_id++;
        state_.ground_items.push_back({found.ground_item_id, actor.position, stack});
    }
    state_.hidden_items.erase(hidden);
    result.events.push_back(found);
    if (packed) {
        refresh_carried_equipment(actor, weapons_);
        found.type = EventType::inventory_picked_up;
        found.world_flag = 0;
        result.events.push_back(found);
    }
}

void Encounter::start_collection_if_available(CommandResult& result) {
    if (state_.inventory_mode != InventoryMode::carried ||
        state_.outcome != Outcome::first_side_won || state_.ground_items.empty()) return;
    if (std::none_of(state_.units.begin(), state_.units.end(), [](const auto& unit) {
            return unit.side == Side::first && on_board(unit);
        })) return;
    state_.collecting_loot = true;
    state_.active_side = Side::first;
    state_.active_unit_id = 0;
    state_.remaining_action_points = 0;
    for (auto& unit : state_.units) {
        unit.has_acted = false;
        unit.has_moved = false;
        unit.spent_action_points = 0;
    }
    result.events.erase(std::remove_if(result.events.begin(), result.events.end(), [](const auto& event) {
        return event.type == EventType::encounter_completed;
    }), result.events.end());
}

CommandResult Encounter::apply(const Command& command) {
    if (command.type == CommandType::undo_move) {
        const auto record = reversible_move_;
        if (record.unit == 0U || record.unit != command.unit_id)
            return {CommandError::invalid_command, {}};
#ifdef GRANDLEON_WEAPON_CONDITION
        if (command.weapon_copy_id != 0U) return {CommandError::invalid_command, {}};
#endif
        auto* unit = find_unit(state_.units, record.unit);
        unit->position = record.origin;
        unit->has_moved = false;
        unit->spent_action_points = record.spent_points;
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
        unit->patrol_waypoint = record.waypoint;
#endif
        state_.active_unit_id = record.previous_actor;
        state_.remaining_action_points = record.remaining_points;
        --state_.activation_count;
        reversible_move_ = {};
        return {};
    }

    ReversibleMove candidate{};
#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
    const auto sight_before = command.type == CommandType::move && sight_rules_active(state_)
        ? state_.player_sight
        : std::vector<SightTile>{};
#endif
    if (command.type == CommandType::move && !state_.collecting_loot) {
        if (const auto* unit = find_unit(state_.units, command.unit_id);
            unit && unit->side == state_.active_side) {
            candidate.unit = unit->id;
            candidate.previous_actor = state_.active_unit_id;
            candidate.origin = unit->position;
            candidate.spent_points = unit->spent_action_points;
            candidate.remaining_points = state_.remaining_action_points;
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
            candidate.waypoint = unit->patrol_waypoint;
#endif
        }
    }
    auto result = apply_command(command);
    if (result) {
#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
        const bool sight_changed = sight_rules_active(state_) && sight_before != state_.player_sight;
#else
        constexpr bool sight_changed = false;
#endif
        reversible_move_ = candidate.unit != 0U && !sight_changed && result.events.size() == 1U &&
            result.events.front().type == EventType::unit_moved ? candidate : ReversibleMove{};
    }
    return result;
}

CommandResult Encounter::apply_command(const Command& command) {
    CommandResult result;
#ifdef GRANDLEON_WEAPON_CONDITION
    if (command.weapon_copy_id != 0 && command.type != CommandType::attack &&
        !((command.type == CommandType::drop_carried || command.type == CommandType::exchange_carried) &&
          command.carried_category == core::ContentCategory::weapon)) {
        result.error = CommandError::invalid_command;
        return result;
    }
#endif
    if (sight_rules_active(state_) && command.type != CommandType::move &&
        command.type != CommandType::attack && command.type != CommandType::wait) {
        result.error = CommandError::invalid_command;
        return result;
    }
    if (command.type == CommandType::finish_collection) {
        if (!state_.collecting_loot) {
            result.error = CommandError::wrong_phase;
            return result;
        }
        state_.collecting_loot = false;
        Event complete;
        complete.type = EventType::encounter_completed;
        complete.outcome = state_.outcome;
        result.events.push_back(complete);
        return result;
    }
    if (state_.outcome != Outcome::ongoing && !state_.collecting_loot) {
        result.error = CommandError::encounter_complete;
        return result;
    }
    if (state_.collecting_loot && command.type != CommandType::move &&
        command.type != CommandType::pick_up && command.type != CommandType::drop_carried &&
        command.type != CommandType::exchange_carried) {
        result.error = CommandError::wrong_phase;
        return result;
    }
    // The phase gate, before anything about the command's own subject, because
    // "you cannot do that yet" and "you cannot do that any more" are facts
    // about the battle rather than about a character. One refusal, symmetric:
    // an ordinary command while the phase is open and a deployment command once
    // it has closed are the same mistake seen from the two sides.
    const bool deployment_command =
        command.type == CommandType::deploy ||
        command.type == CommandType::begin_battle;
    if (deployment_command != state_.deploying) {
        result.error = CommandError::wrong_phase;
        return result;
    }
    if (command.type == CommandType::begin_battle) {
        state_.deploying = false;
        // The turn the opening deferred. An ordered board names its first actor
        // here instead of in `create_encounter`; an alternating one has nothing
        // to name, because a side's turn is whichever unit its player picks.
        if (state_.turn_order != TurnOrder::alternating) {
            // No wave can land here either: the phase closes into the first
            // round and the earliest arrival is the second.
            begin_next_activation(Side::second, result);
        }
        result.events.push_back(
            {
                EventType::deployment_ended,
                0,
                0,
                {},
                0,
                Outcome::ongoing
            }
        );
        return result;
    }
    if (command.type == CommandType::deploy) {
        UnitSnapshot* placed = find_unit(state_.units, command.unit_id);
        if (placed == nullptr) {
            result.error = CommandError::unknown_unit;
            return result;
        }
        // The same three facts the ordinary gate below asks, asked in the same
        // order and answered with the same three refusals, so that a client is
        // told which mistake it made here too. A wave is the live one: it is
        // not on the board, its `position` is the tile the content asked for
        // rather than a tile it holds, and arranging one would rewrite an
        // authored landing. `undeployable_unit` names one thing, a character
        // the content put outside the region, and would be the wrong answer
        // for any of these.
        if (placed->health <= 0) {
            result.error = CommandError::defeated_unit;
            return result;
        }
        if (placed->departed) {
            result.error = CommandError::departed_unit;
            return result;
        }
        if (!placed->arrived) {
            result.error = CommandError::unarrived_unit;
            return result;
        }
        if (placed->side != state_.active_side) {
            result.error = CommandError::wrong_side;
            return result;
        }
        if (!is_deployable(state_, *placed)) {
            result.error = CommandError::undeployable_unit;
            return result;
        }
        if (!in_bounds(command.destination, state_.width, state_.height)) {
            result.error = CommandError::invalid_destination;
            return result;
        }
        if (!in_deployment_zone(state_.deployment_tiles, command.destination)) {
            result.error = CommandError::outside_zone;
            return result;
        }
        if (occupied_by_other(
                state_.units, command.destination, placed->id
            )) {
            result.error = CommandError::occupied_destination;
            return result;
        }
        placed->position = command.destination;
        result.events.push_back(
            {
                EventType::unit_deployed,
                placed->id,
                0,
                placed->position,
                0,
                Outcome::ongoing
            }
        );
        return result;
    }
    UnitSnapshot* unit = find_unit(state_.units, command.unit_id);
    if (unit == nullptr || !can_see_unit(state_, state_.active_side, *unit)) {
        result.error = CommandError::unknown_unit;
        return result;
    }
    // Who may act is `on_board`, spelled out here in the order a client is
    // owed: three separate facts about the character it named, each with its
    // own refusal, rather than one silent no. Under `initiative` and
    // `side_blocks` the engine picks the actor and picks only from the board,
    // so these answer a caller naming somebody the engine did not; under
    // `alternating` the caller picks every time, and these are the whole of
    // the gate.
    if (unit->health <= 0) {
        result.error = CommandError::defeated_unit;
        return result;
    }
    // Somebody who was talked off the board cannot act: they are not on it.
    // Beside the defeat check rather than folded into it, and in the same order
    // the target checks below take: a departure is not a defeat, and a
    // character who walked away must not be able to walk back, swing, be
    // countered and be buried.
    if (unit->departed) {
        result.error = CommandError::departed_unit;
        return result;
    }
    // Somebody who has not come in yet cannot act either, for the plain reason
    // that they are not standing anywhere to act from.
    if (!unit->arrived) {
        result.error = CommandError::unarrived_unit;
        return result;
    }
    if (unit->side != state_.active_side) {
        result.error = CommandError::wrong_side;
        return result;
    }
    // Somebody who has already had their turn this round cannot have another.
    // Above `activation_in_progress` because it is a fact about the character
    // the command named, and the refusals about the command's own subject are
    // answered in subject order; `activation_in_progress` is a fact about the
    // battle. Inert under alternating order, where nobody is ever marked.
    if (unit->has_acted && !state_.collecting_loot) {
        result.error = CommandError::already_acted;
        return result;
    }
    // Under `alternating` and `initiative` a side commits to one unit per
    // activation: those orders hand out one turn at a time, and a second unit
    // acting inside somebody else's turn would make "two action points" mean
    // "two units".
    //
    // Under `side_blocks` it does mean that, and on purpose. A block is not an
    // activation but the whole side's turn, so turns inside it interleave
    // freely: walk one character, walk a second, come back and strike with the
    // first. Nobody is locked in by having started, so nothing here is claimed
    // and `activation_in_progress` cannot fire. What each character may still
    // do is its own state, counted below and refused by `no_action_points`,
    // `already_moved` and `already_acted`, refusals that name the character
    // the player picked instead of an actor they never chose.
    //
    // This order is deliberate, chosen over the classic model where moving
    // commits you to a unit until you attack or wait. The classic model is
    // what `alternating` is, and the reason it is not this order too is what
    // playing on a cartridge showed: a player who moved a character with a
    // point in hand found every other character refused, with nothing on
    // screen saying that attacking or waiting was the way out.
    if (!state_.collecting_loot && state_.turn_order == TurnOrder::side_blocks) {
        if (unit->spent_action_points >= turn_budget(*unit)) {
            result.error = CommandError::no_action_points;
            return result;
        }
    } else if (!state_.collecting_loot) {
        if (state_.active_unit_id != 0 && state_.active_unit_id != unit->id) {
            result.error = CommandError::activation_in_progress;
            return result;
        }
        if (state_.active_unit_id == unit->id &&
            state_.remaining_action_points == 0) {
            result.error = CommandError::no_action_points;
            return result;
        }
    }

    if (command.type == CommandType::move) {
        // One walk per activation, whatever the points say. Answered before
        // anything about the destination, because this is a fact about the
        // character rather than about the tile it named: the same tile would
        // be refused whichever one it was.
        if (unit->has_moved && !state_.collecting_loot) {
            result.error = CommandError::already_moved;
            return result;
        }
        if (!in_bounds(command.destination, state_.width, state_.height) ||
            !can_see_tile(state_, unit->side, command.destination)) {
            result.error = CommandError::invalid_destination;
            return result;
        }
        // Nobody lands on anybody, whichever side they are on. `movement_field`
        // says the same thing, and it is asked first here so that a tile a
        // character could have squeezed past earns the refusal that names what
        // is wrong with it rather than the one that says the walk was too far.
        if (occupied(state_.units, command.destination)) {
            result.error = CommandError::occupied_destination;
            return result;
        }
        if (!reachable(
                unit->position, command.destination, unit->movement,
                unit->crossings, unit->side
            )) {
            result.error = CommandError::invalid_destination;
            return result;
        }
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
        for (const auto& [id, route] : patrol_routes_) {
            if (id != unit->id) continue;
            auto waypoint = next_patrol_waypoint(route, unit->position, unit->patrol_waypoint);
            if (route[waypoint] == command.destination) {
                waypoint = waypoint + 1U == route.size() ? 0U : waypoint + 1U;
            }
            unit->patrol_waypoint = static_cast<std::uint16_t>(waypoint);
            break;
        }
#endif
        unit->position = command.destination;
        unit->has_moved = true;
        result.events.push_back(
            {
                EventType::unit_moved,
                unit->id,
                0,
                unit->position,
                0,
                Outcome::ongoing
            }
        );
        discover_hidden_item(*unit, result);
        enter_areas(*unit, result);
    } else if (command.type == CommandType::attack) {
        StrikeProfile strike;
        const CommandError weapon_error = resolve_strike(*unit, weapons_, command.weapon_id, strike
#ifdef GRANDLEON_WEAPON_CONDITION
            , command.weapon_copy_id
#endif
        );
        if (weapon_error != CommandError::none) {
            result.error = weapon_error;
            return result;
        }
        UnitSnapshot* target = find_unit(state_.units, command.target_id);
        if (target == nullptr || !can_see_unit(state_, unit->side, *target)) {
            result.error = CommandError::unknown_target;
            return result;
        }
        if (target->health <= 0) {
            result.error = CommandError::target_defeated;
            return result;
        }
        // Somebody who was talked off the board cannot be struck either, and
        // the refusal says which of the two things happened to them. Ahead of
        // the friendly-fire question because it is a fact about the board
        // rather than about the sides.
        if (target->departed) {
            result.error = CommandError::target_departed;
            return result;
        }
        // And nobody can swing at somebody who has not come in yet, for the
        // same reason and with its own name.
        if (!target->arrived) {
            result.error = CommandError::target_unarrived;
            return result;
        }
        if (target->side == unit->side) {
            result.error = CommandError::friendly_target;
            return result;
        }
        const std::uint32_t separation =
            distance(unit->position, target->position);
        if (!within_reach(
                separation, strike.minimum_reach, strike.maximum_reach
            )) {
            result.error = CommandError::target_out_of_range;
            return result;
        }
        // What the pair of weapons is worth before either number is worked
        // out, because both of them read it: the blow this makes and the
        // chance of its landing are the same weapon against the same weapon.
        const Advantage swung = strike_advantage(state_, *unit, *target, strike);
#ifdef GRANDLEON_WEAPON_CONDITION
        spend_weapon_use(*unit, strike);
#endif
        // The one roll this strike gets, taken here: after every refusal, so
        // an attack the engine would not accept never moves the stream, and
        // before any damage, so the roll cannot depend on its own outcome. The
        // chance is the weapon's accuracy with both units folded into it, and a
        // folded hundred draws nothing at all.
        if (!roll_hit(
                state_.random,
                hit_chance_for(
                    *unit, *target, strike.accuracy, swung.accuracy
                )
            )) {
            result.events.push_back(
                {
                    EventType::attack_missed,
                    target->id,
                    unit->id,
                    target->position,
                    0,
                    Outcome::ongoing
                }
            );
        } else {
            const std::int16_t damage =
                attack_damage(*unit, *target, strike, swung.damage);
            take_damage(*target, unit->id, damage, result);
            if (target->health == 0) {
                record_defeat(state_, *target, unit->id, result);
            }
        }
        // The counter, gated on the target still standing, which a missed
        // strike guarantees. A blow that misses is still a blow you were in
        // range of, and Fire Emblem answers it; only a felled defender is
        // silent. Its own roll comes second, always, and only from here: a
        // counter that cannot happen never reaches this line and so never
        // moves the stream.
        StrikeProfile answer;
        if (can_see_unit(state_, target->side, *unit) &&
            counters(*target, target->health, separation, weapons_, answer)) {
            // The counter, resolved inside the same command that provoked it.
            //
            // It is the same arithmetic struck the other way, so it can kill:
            // clamping it short would be a second damage formula, and a
            // forecast promising a survivable exchange that could not fell you
            // is the more useful promise only if it is true.
            //
            // It provokes nothing in return. A counter is a consequence of an
            // attack command, not an attack command itself, so there is one
            // exchange per command and two units cannot annihilate each other
            // over a single press.
            //
            // It costs the defender nothing: no action point, no place in the
            // turn order. Charging for it would make defending yourself spend a
            // turn you have not been offered yet, and would put the turn order
            // at the mercy of who attacked whom.
            //
            // It can miss, on the same terms and against the accuracy of the
            // weapon the defender has in hand, the same weapon the rule
            // already says it answers with, folded the other way round, with
            // the defender now the striker and the attacker now the struck.
            // The same pair the other way round, worked out again rather than
            // negated: the defender answers with whatever is in their hand,
            // which is not always the weapon the attack was made against.
            const Advantage answered = strike_advantage(state_, *target, *unit, answer);
#ifdef GRANDLEON_WEAPON_CONDITION
            spend_weapon_use(*target, answer);
#endif
            if (!roll_hit(
                    state_.random,
                    hit_chance_for(
                        *target, *unit, answer.accuracy, answered.accuracy
                    )
                )) {
                result.events.push_back(
                    {
                        EventType::attack_missed,
                        unit->id,
                        target->id,
                        unit->position,
                        0,
                        Outcome::ongoing
                    }
                );
            } else {
                const std::int16_t back =
                    attack_damage(*target, *unit, answer, answered.damage);
                take_damage(*unit, target->id, back, result);
                if (unit->health == 0) {
                    record_defeat(state_, *unit, target->id, result);
                }
            }
        }
#ifdef GRANDLEON_WEAPON_CONDITION
        // Keep the pairing used for both blows stable until the exchange ends.
        refresh_worn_weapon(*unit, weapons_);
        refresh_worn_weapon(*target, weapons_);
#endif
    } else if (command.type == CommandType::ability) {
        // An ability provokes no counterattack, deliberately. Final Fantasy
        // Tactics' gate is "the unit which attacked you", and an ability is not
        // one unit attacking one unit: an area cast covering four opponents
        // would turn one command into five strikes, and a restoring cast would
        // have a healed ally answering its own medic. Casting is therefore the
        // safe way to spend an activation, which is a trade against a weapon's
        // damage rather than a loophole.
        const AbilityDefinition* ability =
            find_ability(abilities_, command.ability_id);
        if (ability == nullptr) {
            result.error = CommandError::unknown_ability;
            return result;
        }
        if (!owns_ability(*unit, command.ability_id)) {
            result.error = CommandError::unavailable_ability;
            return result;
        }
        if (!in_bounds(command.destination, state_.width, state_.height)) {
            result.error = CommandError::invalid_destination;
            return result;
        }
        if (!within_reach(
                distance(unit->position, command.destination),
                ability->minimum_reach,
                ability->maximum_reach
            )) {
            result.error = CommandError::target_out_of_range;
            return result;
        }

        // Units are already stored in ascending identifier order, so collecting
        // in place makes the affected order independent of definition order.
        const UnitId actor_id = unit->id;
        // A restoring cast can catch the caster, so `affected` can be the very
        // unit `unit` points at. Only health is written below, and the caster's
        // side, magic, skill and luck are read rather than written, so what it
        // casts with cannot change on the way round the loop.
        const UnitSnapshot& caster = *unit;
        for (UnitSnapshot& affected : state_.units) {
            // Nobody the area covers who is not standing in it. A cast names a
            // tile rather than a character, so a departed character earns no
            // refusal here: they are simply not there to be caught, which is
            // the same thing the tile-occupancy rule already says about them.
            if (!on_board(affected)) continue;
            if (!area_covers(
                    ability->area,
                    ability->radius,
                    command.destination,
                    affected.position
                )) {
                continue;
            }
            // **A damaging cast harms the caster's opponents and nobody else.**
            // An ally standing in the blast, and the caster standing in its own,
            // are covered by it and take nothing from it: the cast is aimed at
            // ground, so catching your own line is a thing the shape does rather
            // than a thing the rule does.
            //
            // Here, over the covered characters, rather than as a refusal of the
            // command. A cast names a tile and not a character, so there is no
            // aim to turn down. Refusing every centre whose cover happened to
            // include an ally would take away most of the board on a crowded one
            // and would make a diamond unusable in a line. Spared rather than
            // refused is also what keeps the shape honest: the tile is still
            // covered, `area_tiles` still draws it, and what changed is only who
            // the cover costs anything.
            //
            // It is asked of every shape alike, `AreaShape::single` included and
            // most of all. A one-tile damaging cast aimed next door is the thing
            // hardest to tell from a sword swing, and a sword swing already
            // refuses an ally by name, so the two gestures a player cannot
            // distinguish agree about the one thing they must.
            //
            // Ahead of the roll rather than after it: a cast that cannot harm
            // somebody does not roll to see whether it would have. That keeps
            // the hit stream's Nth number the Nth *uncertain* thing this battle
            // resolved, which is the audit `roll_hit` states and the reason a
            // cast's consumption is checkable at all.
            if (ability->kind != AbilityKind::restore &&
                affected.side == caster.side) {
                continue;
            }
            if (ability->kind == AbilityKind::restore) {
                // Mercy asks no side, and deliberately: a restoring cast mends
                // whoever is standing in it. There is nothing to protect
                // anybody from, so the reason the damaging half asks does not
                // arise, and an author who wants a cast that heals only one
                // side is asking for a shape rather than for a rule.
                const std::int16_t restored =
                    ability_restored(*ability, affected);
                if (restored <= 0) continue;
                affected.health = static_cast<std::int16_t>(
                    affected.health + restored
                );
                result.events.push_back(
                    {
                        EventType::unit_restored,
                        affected.id,
                        actor_id,
                        affected.position,
                        restored,
                        Outcome::ongoing
                    }
                );
                continue;
            }

            // One roll per opponent the area damages, in the ascending
            // identifier order this loop already walks. Only opponents get
            // this far, so an ally in the blast neither misses nor lands: it
            // is not in the exchange at all, and it moves no stream.
            if (!roll_hit(
                    state_.random,
                    hit_chance_for(caster, affected, ability->accuracy, 0)
                )) {
                result.events.push_back(
                    {
                        EventType::attack_missed,
                        affected.id,
                        actor_id,
                        affected.position,
                        0,
                        Outcome::ongoing
                    }
                );
                continue;
            }
            const std::int16_t damage =
                ability_damage(caster, *ability, affected);
            take_damage(affected, actor_id, damage, result);
            if (affected.health == 0) {
                // Ascending unit identifier order comes free: this loop already
                // walks `state_.units`, which is sorted. `roll_drop` states
                // that rule for the drop stream exactly as `roll_hit` states it
                // for the hit stream.
                record_defeat(state_, affected, actor_id, result);
            }
        }
        // `unit` may have been invalidated by the loop above only if the vector
        // reallocated, which it cannot: no element is inserted or removed.
        unit = find_unit(state_.units, actor_id);
        if (unit == nullptr) {
            result.error = CommandError::unknown_unit;
            return result;
        }
    } else if (command.type == CommandType::use_item) {
        // Everything about the item is decided before anything about the
        // target, exactly as a strike resolves its weapon first.
        const ItemDefinition* item = nullptr;
        std::size_t slot = 0;
        const CommandError refusal =
            resolve_use(*unit, items_, command.item_id, item, slot);
        if (refusal != CommandError::none) {
            result.error = refusal;
            return result;
        }
        // An item reaches the hand that holds it. A use that names somebody
        // else is out of range rather than invalid, so the day an item authors
        // a reach band this refusal keeps meaning what it means now.
        if (command.target_id != 0 && command.target_id != unit->id) {
            if (find_unit(state_.units, command.target_id) == nullptr) {
                result.error = CommandError::unknown_target;
                return result;
            }
            result.error = CommandError::target_out_of_range;
            return result;
        }

        // Spent first, and spent whatever it did: a draught drunk at full
        // health is a draught gone, which is the whole reason the forecast
        // shows the number before the player commits. The engine refusing to
        // let a player waste something would be a second rule about what a
        // good move is, and a restoring cast at full health already does not
        // have one.
        if(state_.inventory_mode==InventoryMode::carried &&
           remove_carried(unit->carried_inventory,{core::ContentCategory::item,command.item_id,1})!=InventoryError::none){
            result.error=CommandError::invalid_inventory;return result;
        }
        unit->item_counts[slot] =
            static_cast<std::uint16_t>(unit->item_counts[slot] - 1U);
        result.events.push_back(
            {
                EventType::item_used,
                unit->id,
                unit->id,
                unit->position,
                static_cast<std::int16_t>(unit->item_counts[slot]),
                Outcome::ongoing,
                item->id
            }
        );
        if (item->kind == ItemKind::restore) {
            const std::int16_t missing = static_cast<std::int16_t>(
                unit->maximum_health - unit->health
            );
            const std::int16_t restored = static_cast<std::int16_t>(
                std::min<std::int32_t>(missing, item->power)
            );
            if (restored > 0) {
                unit->health =
                    static_cast<std::int16_t>(unit->health + restored);
                result.events.push_back(
                    {
                        EventType::unit_restored,
                        unit->id,
                        unit->id,
                        unit->position,
                        restored,
                        Outcome::ongoing
                    }
                );
            }
        }
        if (state_.inventory_mode == InventoryMode::carried) refresh_carried_equipment(*unit, weapons_);
    } else if (command.type == CommandType::receive_purchase) {
        if (state_.inventory_mode != InventoryMode::carried) {
            result.error = CommandError::inventory_disabled;
            return result;
        }
        ContentId item_id{};
        if (state_.battle_merchant) {
            const auto& merchant = *state_.battle_merchant;
            if (command.offer_id != merchant.offer_id || command.item_id != 0) {
                result.error = CommandError::invalid_command;
                return result;
            }
            if (unit->side != Side::first) {
                result.error = CommandError::wrong_side;
                return result;
            }
            if (distance(unit->position, {merchant.x, merchant.y}) != 1) {
                result.error = CommandError::target_out_of_range;
                return result;
            }
            item_id = merchant.item_id;
        }
#ifdef GRANDLEON_MARKET_FORD_TRIAL
        else {
            // Historical standalone trial journals supply the item directly.
            item_id = command.item_id;
        }
#endif
        if (item_id == 0) {
            result.error = CommandError::invalid_command;
            return result;
        }
        const auto* item = find_item(items_, item_id);
        if (item == nullptr) {
            result.error = CommandError::unknown_item;
            return result;
        }
        const CarriedStack bought{core::ContentCategory::item, item->id, 1};
        const auto error = add_carried(unit->carried_inventory, bought,
                                      unit->states_carry_capacity, unit->carry_capacity);
        if (error != InventoryError::none) {
            result.error = error == InventoryError::over_capacity
                ? CommandError::inventory_full : CommandError::invalid_inventory;
            return result;
        }
        refresh_carried_equipment(*unit, weapons_);
        result.events.push_back({EventType::inventory_purchased, unit->id, 0, unit->position, 1,
                                 Outcome::ongoing, item_id, core::ContentCategory::item});
    } else if(command.type==CommandType::pick_up || command.type==CommandType::drop_carried ||
              command.type==CommandType::exchange_carried) {
        if(state_.inventory_mode!=InventoryMode::carried){result.error=CommandError::inventory_disabled;return result;}
        CarriedStack incoming;
#ifdef GRANDLEON_WEAPON_CONDITION
        WeaponCondition incoming_condition;
#endif
        if(command.type!=CommandType::drop_carried){
            const auto ground=std::find_if(state_.ground_items.begin(),state_.ground_items.end(),[&](const auto& entry){
                return entry.id==command.ground_item_id;
            });
            if(ground==state_.ground_items.end()){result.error=CommandError::unknown_ground_item;return result;}
            incoming=ground->stack;
#ifdef GRANDLEON_WEAPON_CONDITION
            incoming_condition = ground->condition;
#endif
        }
        const CarriedStack outgoing{command.carried_category,command.carried_content_id,1};
#ifdef GRANDLEON_WEAPON_CONDITION
        if (command.weapon_copy_id == ordinary_weapon_copy &&
            !carries_untracked_weapon(*unit, outgoing.content_id)) {
            result.error = CommandError::unavailable_weapon;
            return result;
        }
        auto outgoing_copy = unit->weapon_condition.end();
        if (command.type != CommandType::pick_up && outgoing.category == core::ContentCategory::weapon &&
            command.weapon_copy_id != ordinary_weapon_copy &&
            (command.weapon_copy_id != 0 || (!unit->weapon_condition.empty() &&
             !carries_untracked_weapon(*unit, outgoing.content_id)))) {
            outgoing_copy = std::find_if(unit->weapon_condition.begin(), unit->weapon_condition.end(),
                [&command, &outgoing](const auto& entry) {
                    return entry.copy_id == command.weapon_copy_id && entry.weapon_id == outgoing.content_id;
                });
            if (outgoing_copy == unit->weapon_condition.end()) {
                result.error = CommandError::unavailable_weapon;
                return result;
            }
        }
#endif
        InventoryError inventory_error;
        if(command.type==CommandType::pick_up) inventory_error=collect_ground_item(*unit,state_.ground_items,command.ground_item_id);
        else if(command.type==CommandType::drop_carried) inventory_error=drop_carried_item(*unit,state_.ground_items,state_.next_ground_item_id,outgoing);
        else inventory_error=exchange_ground_item(*unit,state_.ground_items,command.ground_item_id,state_.next_ground_item_id,outgoing);
        if(inventory_error!=InventoryError::none){
            result.error=inventory_error==InventoryError::over_capacity?CommandError::inventory_full:
                inventory_error==InventoryError::missing_ground_item?CommandError::unknown_ground_item:
                inventory_error==InventoryError::wrong_position?CommandError::ground_out_of_reach:
                inventory_error==InventoryError::unavailable?CommandError::unavailable_inventory:CommandError::invalid_inventory;
            return result;
        }
#ifdef GRANDLEON_WEAPON_CONDITION
        if (outgoing_copy != unit->weapon_condition.end()) {
            state_.ground_items.back().condition = *outgoing_copy;
            unit->weapon_condition.erase(outgoing_copy);
        }
        if (incoming_condition.copy_id != 0) unit->weapon_condition.push_back(incoming_condition);
#endif
        refresh_carried_equipment(*unit, weapons_);
        const auto stack=command.type==CommandType::drop_carried?outgoing:incoming;
        Event event;
        event.type=command.type==CommandType::drop_carried?EventType::inventory_dropped:EventType::inventory_picked_up;
        event.unit_id=unit->id;event.position=unit->position;event.amount=1;event.content_id=stack.content_id;
        event.content_category=stack.category;
        event.ground_item_id=command.type==CommandType::drop_carried?state_.next_ground_item_id-1:command.ground_item_id;
        if(command.type==CommandType::exchange_carried){
            Event dropped=event;
            dropped.type=EventType::inventory_dropped;dropped.content_id=outgoing.content_id;
            dropped.content_category=outgoing.category;dropped.ground_item_id=state_.next_ground_item_id-1;
            result.events.push_back(dropped);
        }
        result.events.push_back(event);
    } else if (command.type == CommandType::talk) {
        // Every refusal first, in the order that names what the player got
        // wrong, and only then the one consequence. Nothing below the last
        // refusal can fail, which is what makes `forecast_talk` a promise
        // rather than an estimate.
        UnitSnapshot* target = find_unit(state_.units, command.target_id);
        if (command.target_id == 0 || target == nullptr) {
            result.error = CommandError::unknown_target;
            return result;
        }
        if (target->health <= 0) {
            result.error = CommandError::target_defeated;
            return result;
        }
        if (target->departed) {
            result.error = CommandError::target_departed;
            return result;
        }
        if (!target->arrived) {
            result.error = CommandError::target_unarrived;
            return result;
        }
        if (target->talk_record_id == 0) {
            result.error = CommandError::not_talkable;
            return result;
        }
        // Adjacency, and nothing authored decides it. A talk is a conversation,
        // standing next to somebody is the genre's answer, and it is the band a
        // bare hand already uses. No number is authored, none is hashed, and
        // every client already knows how to draw the tiles it covers. A talk
        // aimed at the talker is refused here too, at distance zero, which is
        // the rule saying by itself that a conversation takes two.
        if (distance(unit->position, target->position) != talk_reach) {
            result.error = CommandError::target_out_of_range;
            return result;
        }

        const auto reply = std::find_if(talk_replies_.begin(), talk_replies_.end(),
            [target](const TalkReply& entry) { return entry.target == target->id; });
        if (reply != talk_replies_.end() &&
            (std::find(reply->answers.begin(), reply->answers.end(),
                       command.ability_id) == reply->answers.end())) {
            result.error = CommandError::invalid_command;
            return result;
        }
        // Off the board, alive, carrying the health they had. No
        // `unit_defeated` beside this and no health written to zero: see
        // `UnitSnapshot::departed` for why both of those are the whole point.
        target->departed = true;
        result.events.push_back(
            {
                EventType::unit_talked,
                target->id,
                unit->id,
                target->position,
                0,
                Outcome::ongoing,
                target->talk_record_id
            }
        );
        if (reply != talk_replies_.end()) {
            result.events.back().world_flag = reply->flag;
            result.events.back().reply = static_cast<std::uint16_t>(command.ability_id);
        }
    } else if (command.type == CommandType::wait) {
        result.events.push_back(
            {
                EventType::unit_waited,
                unit->id,
                0,
                unit->position,
                0,
                Outcome::ongoing
            }
        );
    } else {
        result.error = CommandError::invalid_command;
        return result;
    }

    ++state_.activation_count;

    if (state_.collecting_loot) {
        unit->has_moved = false;
        return result;
    }

    // Waiting is an explicit "I am done", the deliberate way a player says
    // "nothing more from this one", and it finishes the character outright
    // rather than only closing off its action: a character who waits with a
    // walk still in hand is a character the player has said they are finished
    // with, and leaving it choosable would make the row mean nothing. Striking
    // ends the turn too unless the unit is authored to keep acting afterwards,
    // and spending an item is priced with the strikes rather than with the
    // move: it is the one thing the character does with its turn, so a draught
    // costs what a cast costs. Pricing it below a cast would make drinking free
    // and turn every considered turn into "drink, then act".
    const bool struck = command.type == CommandType::attack ||
                        command.type == CommandType::ability ||
                        command.type == CommandType::use_item ||
                        command.type == CommandType::receive_purchase ||
                        command.type == CommandType::talk;
    const bool closes_the_turn = command.type == CommandType::wait ||
                                 (struck && !unit->acts_after_attacking) ||
                                 unit->health <= 0;

    // Spend the point. Under `side_blocks` the character spends from its own
    // budget, because several characters on the open side may be part-way
    // through their turns at once and one side-wide counter cannot say what any
    // of them has left. Under the other two orders the side holds one
    // activation at a time, so the side-wide counter is the whole of it and
    // begins on the first accepted command. `initiative` has already named the
    // actor, so that claim only ever fires under `alternating`.
    bool finished = false;
    if (state_.turn_order == TurnOrder::side_blocks) {
        const std::uint8_t budget = turn_budget(*unit);
        if (unit->spent_action_points < budget) {
            unit->spent_action_points =
                static_cast<std::uint8_t>(unit->spent_action_points + 1U);
        }
        if (closes_the_turn) unit->spent_action_points = budget;
        finished = unit->spent_action_points >= budget;
    } else {
        if (state_.active_unit_id == 0) {
            state_.active_unit_id = unit->id;
            state_.remaining_action_points = unit->action_points;
        }
        if (state_.remaining_action_points > 0) {
            state_.remaining_action_points =
                static_cast<std::uint8_t>(state_.remaining_action_points - 1U);
        }
        if (closes_the_turn) state_.remaining_action_points = 0U;
        finished = state_.remaining_action_points == 0;
    }

    const UnitSnapshot actor = *unit;
    evaluate_objectives(actor, result);

    if (state_.outcome != Outcome::ongoing) {
        start_collection_if_available(result);
        state_.active_unit_id = 0;
        state_.remaining_action_points = 0;
        // A battle that ends mid-turn ends those turns with it, so the walk
        // allowance and the spent count go back the way they do on every other
        // path. A finished encounter takes no more commands and this changes
        // nothing a rule can read. It is here so that the state a save carries
        // and the hash it is checked against say the same thing about a closed
        // board however it closed.
        //
        // Everybody, not only the character who struck the last blow: under
        // `side_blocks` several characters can be part-way through their turns
        // when the board closes, and a closed board carrying half a dozen
        // half-spent turns would be a closed board that still had state in it.
        // Under the other two orders only the actor can be part-way through
        // one, so clearing them all is clearing exactly what the actor's line
        // cleared before.
        for (UnitSnapshot& resting : state_.units) {
            resting.has_moved = false;
            resting.spent_action_points = 0U;
        }
        return result;
    }
    if (finished) {
        result.events.push_back(
            {
                EventType::activation_ended,
                actor.id,
                0,
                actor.position,
                0,
                Outcome::ongoing
            }
        );
        // has_acted is documented as always false under alternating order,
        // where a round is a turn for each side rather than a pass over the
        // characters, so there is nothing per character to mark.
        if (UnitSnapshot* acted = find_unit(state_.units, actor.id)) {
            if (state_.turn_order != TurnOrder::alternating) {
                acted->has_acted = true;
            }
            // The walk allowance is per turn, so it is given back the moment
            // the turn closes, under every turn order, because every turn
            // order closes turns. Clearing it here, with the spent count beside
            // it, is what keeps a character between turns carrying no turn
            // state at all, which is the whole reason the canonical hash can
            // fold both only when they are set.
            acted->has_moved = false;
            acted->spent_action_points = 0U;
        }
        const std::uint32_t round_before = state_.round;
        begin_next_activation(actor.side, result);
        // The turn advance may have closed a round, and one of the objectives
        // may be about exactly that: `survive_rounds` resolves at a round
        // boundary rather than after a blow, so asking only before the advance
        // would report the win a command late.
        //
        // Asking again costs nothing where nothing is about a round: every
        // other kind reads health and departure, neither of which a turn
        // advance touches, and an objective already decided is skipped. So the
        // second answer is the answer just given, on every board that authors
        // no count. Guarded on the round having moved, which is a fact about
        // the battle rather than about what it authors.
        if (state_.round != round_before && !objectives_.empty()) {
            evaluate_objectives(actor, result);
            if (state_.outcome != Outcome::ongoing) {
                start_collection_if_available(result);
                state_.active_unit_id = 0;
                state_.remaining_action_points = 0;
            }
        }
    }
    return result;
}

// Checks run in apply()'s order so the reported refusal is the one the real
// command would earn. tests/simulation lock the two together case by case.
AttackForecast forecast_attack(
    const EncounterSnapshot& snapshot,
    UnitId attacker_id,
    UnitId target_id
) noexcept {
    return forecast_attack(snapshot, attacker_id, target_id, {}, 0);
}

AttackForecast forecast_attack(
    const EncounterSnapshot& snapshot,
    UnitId attacker_id,
    UnitId target_id,
    const std::vector<WeaponDefinition>& weapons,
    ContentId weapon_id
#ifdef GRANDLEON_WEAPON_CONDITION
    , std::uint64_t weapon_copy_id
#endif
) noexcept {
    AttackForecast forecast;
    if (snapshot.outcome != Outcome::ongoing) {
        forecast.error = CommandError::encounter_complete;
        return forecast;
    }
    // The phase, in the same position `apply` takes it and for the same
    // reason. There is no strike to price before the battle has begun, and a
    // number shown here would be a promise nothing was going to deliver.
    if (snapshot.deploying) {
        forecast.error = CommandError::wrong_phase;
        return forecast;
    }
    const UnitSnapshot* attacker = find_unit(snapshot.units, attacker_id);
    if (attacker == nullptr || !can_see_unit(snapshot, snapshot.active_side, *attacker)) {
        forecast.error = CommandError::unknown_unit;
        return forecast;
    }
    if (attacker->health <= 0) {
        forecast.error = CommandError::defeated_unit;
        return forecast;
    }
    // The rest of `apply`'s actor gate, in `apply`'s order. Somebody who is not
    // on the board cannot swing, so pricing a blow for them would be pricing a
    // command the engine is about to refuse, and the promise this whole query
    // makes is that it does not do that.
    if (attacker->departed) {
        forecast.error = CommandError::departed_unit;
        return forecast;
    }
    if (!attacker->arrived) {
        forecast.error = CommandError::unarrived_unit;
        return forecast;
    }
    if (attacker->side != snapshot.active_side) {
        forecast.error = CommandError::wrong_side;
        return forecast;
    }
    if (attacker->has_acted) {
        forecast.error = CommandError::already_acted;
        return forecast;
    }
    // Both refusals as `apply` asks them, and both order-agnostic without
    // needing to be told the order: a snapshot taken under `side_blocks`
    // carries no named actor, so the first can never fire, and `points_left`
    // reads the character's own count there and the side-wide one under the
    // orders that keep one.
    if (snapshot.active_unit_id != 0 &&
        snapshot.active_unit_id != attacker->id) {
        forecast.error = CommandError::activation_in_progress;
        return forecast;
    }
    if (points_left(snapshot, *attacker) == 0) {
        forecast.error = CommandError::no_action_points;
        return forecast;
    }
    StrikeProfile strike;
    const CommandError weapon_error = resolve_strike(*attacker, weapons, weapon_id, strike
#ifdef GRANDLEON_WEAPON_CONDITION
        , weapon_copy_id
#endif
    );
    if (weapon_error != CommandError::none) {
        forecast.error = weapon_error;
        return forecast;
    }
    const UnitSnapshot* target = find_unit(snapshot.units, target_id);
    if (target == nullptr || !can_see_unit(snapshot, attacker->side, *target)) {
        forecast.error = CommandError::unknown_target;
        return forecast;
    }
    if (target->health <= 0) {
        forecast.error = CommandError::target_defeated;
        return forecast;
    }
    // In apply's order: a character who has walked away, and a character who
    // has not come in yet, cannot be aimed at, so the forecast says which
    // rather than pricing a blow nothing would land. A departed character keeps
    // the health it had and is marked arrived, so it falls through every other
    // test here and lands in the pricing unless this asks.
    if (target->departed) {
        forecast.error = CommandError::target_departed;
        return forecast;
    }
    if (!target->arrived) {
        forecast.error = CommandError::target_unarrived;
        return forecast;
    }
    if (target->side == attacker->side) {
        forecast.error = CommandError::friendly_target;
        return forecast;
    }
    const std::uint32_t separation =
        distance(attacker->position, target->position);
    if (!within_reach(
            separation, strike.minimum_reach, strike.maximum_reach
        )) {
        forecast.error = CommandError::target_out_of_range;
        return forecast;
    }
    // The chance, and then the numbers behind it. `hit_chance` is the weapon's
    // accuracy with both units folded into it, not scaled, not averaged
    // against a second roll, not rounded to something friendlier, because it
    // is the very number `Encounter::apply` hands to `roll_chance`, computed by
    // the very same function. Reporting the weapon's authored accuracy here
    // while apply rolled the folded number would be the two-roll dishonesty
    // this repository refused, reached by a different road. A surface that
    // draws this draws the rule.
    const Advantage swung = strike_advantage(snapshot, *attacker, *target, strike);
    forecast.hit_chance =
        hit_chance_for(*attacker, *target, strike.accuracy, swung.accuracy);
    forecast.damage = attack_damage(*attacker, *target, strike, swung.damage);
    forecast.lean = lean_of(swung);
    if (snapshot.role_matchups.active()) forecast.role_damage = swung.damage;
    // The floor is asked for here rather than assumed to be zero, and it is
    // asked of the same function `take_damage` asks. A character who cannot be
    // reduced below one health is forecast as ending at one and not as lethal,
    // which is exactly what applying the same strike in the same state will do.
    // Clamping in apply alone would show a player a killing blow and then leave
    // the character standing, which is the promise this whole query is for.
    forecast.target_health_after = static_cast<std::int16_t>(
        std::max<std::int32_t>(floor_of(*target), target->health - forecast.damage)
    );
    forecast.lethal = forecast.target_health_after == 0;
#ifdef GRANDLEON_WEAPON_CONDITION
    forecast.strike_condition = strike.condition;
#endif

    // The half a player is buying, not just the half they are selling. apply()
    // resolves the counter inside the same command, so a forecast that stopped
    // at the outgoing damage would be promising less than the command does,
    // and the promise is the whole reason this query exists.
    //
    // It is derived here exactly as apply() derives it: the same gate, with the
    // same formula struck the other way. What the miss adds is one word in the
    // gate. apply() asks the target's health *after* the strike, and a strike
    // that can miss leaves the target standing whenever it misses, so a
    // sub-certain lethal blow is still answered, on the rolls where it fails.
    // A *certain* lethal strike forecasts no counter, exactly as before, which
    // is the arithmetic saying what the rule says.
    forecast.attacker_health_after = attacker->health;
    const std::int16_t survivor_health =
        forecast.hit_chance >= hit_chance_bound
            ? forecast.target_health_after
            : target->health;
    StrikeProfile answer;
    if (can_see_unit(snapshot, target->side, *attacker) &&
        counters(*target, survivor_health, separation, weapons, answer)) {
        forecast.counter = true;
#ifdef GRANDLEON_WEAPON_CONDITION
        forecast.counter_condition = answer.condition;
#endif
        // The same pair the other way round, worked out again rather than
        // negated, exactly as `apply` works it out: the defender answers with
        // whatever is in their hand, which is not always the weapon the attack
        // was made with.
        const Advantage answered = strike_advantage(snapshot, *target, *attacker, answer);
        forecast.counter_chance =
            hit_chance_for(
                *target, *attacker, answer.accuracy, answered.accuracy
            );
        forecast.counter_damage =
            attack_damage(*target, *attacker, answer, answered.damage);
        forecast.counter_lean = lean_of(answered);
        if (snapshot.role_matchups.active()) forecast.counter_role_damage = answered.damage;
        forecast.attacker_health_after = static_cast<std::int16_t>(
            std::max<std::int32_t>(
                floor_of(*attacker), attacker->health - forecast.counter_damage
            )
        );
        forecast.counter_lethal = forecast.attacker_health_after == 0;
    }
    return forecast;
}

// apply()'s refusals in apply()'s order, and then what the cast really does to
// the one character asked about.
//
// The gate is the ability branch's own, up to and including the ability the
// caster does not know and the tile it may not reach. What follows is not a
// gate: a cast names ground, so a character the area misses is described rather
// than refused, and an ally under a damaging blast is covered and spared. Both
// are facts a client has to be able to draw.
AbilityForecast forecast_ability(
    const EncounterSnapshot& snapshot,
    UnitId caster_id,
    ContentId ability_id,
    Position centre,
    UnitId affected_id,
    const std::vector<AbilityDefinition>& abilities
) noexcept {
    AbilityForecast forecast;
    if (sight_rules_active(snapshot)) {
        forecast.error = CommandError::invalid_command;
        return forecast;
    }
    if (snapshot.outcome != Outcome::ongoing) {
        forecast.error = CommandError::encounter_complete;
        return forecast;
    }
    if (snapshot.deploying) {
        forecast.error = CommandError::wrong_phase;
        return forecast;
    }
    const UnitSnapshot* caster = find_unit(snapshot.units, caster_id);
    if (caster == nullptr) {
        forecast.error = CommandError::unknown_unit;
        return forecast;
    }
    if (caster->health <= 0) {
        forecast.error = CommandError::defeated_unit;
        return forecast;
    }
    if (caster->departed) {
        forecast.error = CommandError::departed_unit;
        return forecast;
    }
    if (!caster->arrived) {
        forecast.error = CommandError::unarrived_unit;
        return forecast;
    }
    if (caster->side != snapshot.active_side) {
        forecast.error = CommandError::wrong_side;
        return forecast;
    }
    if (caster->has_acted) {
        forecast.error = CommandError::already_acted;
        return forecast;
    }
    if (snapshot.active_unit_id != 0 && snapshot.active_unit_id != caster->id) {
        forecast.error = CommandError::activation_in_progress;
        return forecast;
    }
    if (points_left(snapshot, *caster) == 0) {
        forecast.error = CommandError::no_action_points;
        return forecast;
    }
    const AbilityDefinition* ability = find_ability(abilities, ability_id);
    if (ability == nullptr) {
        forecast.error = CommandError::unknown_ability;
        return forecast;
    }
    if (!owns_ability(*caster, ability_id)) {
        forecast.error = CommandError::unavailable_ability;
        return forecast;
    }
    if (!in_bounds(centre, snapshot.width, snapshot.height)) {
        forecast.error = CommandError::invalid_destination;
        return forecast;
    }
    if (!within_reach(
            distance(caster->position, centre),
            ability->minimum_reach,
            ability->maximum_reach
        )) {
        forecast.error = CommandError::target_out_of_range;
        return forecast;
    }

    forecast.kind = ability->kind;
    const UnitSnapshot* affected = find_unit(snapshot.units, affected_id);
    // Somebody this encounter does not carry, or somebody who is not standing
    // on the board, is not caught by anything: the cast lands, and it lands on
    // a character who is not there. `on_board` is the same predicate `apply`
    // sweeps the area with.
    if (affected == nullptr || !on_board(*affected)) return forecast;
    // The health this character ends on, said before anything is worked out
    // about the cast, so that somebody the area misses is reported as ending on
    // the health they have rather than on nothing. A client may draw the number
    // either way round, which it can only do if it is always the truth.
    forecast.target_health_after = affected->health;
    if (!area_covers(
            ability->area, ability->radius, centre, affected->position
        )) {
        return forecast;
    }
    forecast.covered = true;

    if (ability->kind == AbilityKind::restore) {
        // Mercy asks no side, so nothing is spared and nothing rolls.
        forecast.restored = ability_restored(*ability, *affected);
        forecast.target_health_after = static_cast<std::int16_t>(
            affected->health + forecast.restored
        );
        return forecast;
    }

    // A damaging cast takes nothing off the caster's own side. Reported rather
    // than hidden: the tile is still covered and a client still draws it, and
    // what changed is only who the cover costs anything.
    if (affected->side == caster->side) {
        forecast.spared = true;
        return forecast;
    }

    forecast.hit_chance =
        hit_chance_for(*caster, *affected, ability->accuracy, 0);
    forecast.damage = ability_damage(*caster, *ability, *affected);
    // The floor is asked of the same function `take_damage` clamps with, so a
    // character who cannot be reduced below one health is forecast as ending at
    // one and not as lethal, which is what applying the same cast will do.
    forecast.target_health_after = static_cast<std::int16_t>(
        std::max<std::int32_t>(
            floor_of(*affected), affected->health - forecast.damage
        )
    );
    forecast.lethal = forecast.target_health_after == 0;
    return forecast;
}

// The same discipline as `forecast_attack`, in apply()'s order again, and a
// shorter promise: nothing here rolls, so the number shown is the number
// delivered rather than the number delivered on the rolls that land.
ItemForecast forecast_item(
    const EncounterSnapshot& snapshot,
    UnitId unit_id,
    UnitId target_id,
    const std::vector<ItemDefinition>& items,
    ContentId item_id
) noexcept {
    ItemForecast forecast;
    if (sight_rules_active(snapshot)) {
        forecast.error = CommandError::invalid_command;
        return forecast;
    }
    if (snapshot.outcome != Outcome::ongoing) {
        forecast.error = CommandError::encounter_complete;
        return forecast;
    }
    // The phase, exactly as the attack forecast takes it: nothing is spent
    // before the battle begins, so there is nothing to price.
    if (snapshot.deploying) {
        forecast.error = CommandError::wrong_phase;
        return forecast;
    }
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    if (unit == nullptr) {
        forecast.error = CommandError::unknown_unit;
        return forecast;
    }
    if (unit->health <= 0) {
        forecast.error = CommandError::defeated_unit;
        return forecast;
    }
    // The rest of `apply`'s actor gate, in `apply`'s order. Nobody off the
    // board drinks anything, so there is no draught to price for them.
    if (unit->departed) {
        forecast.error = CommandError::departed_unit;
        return forecast;
    }
    if (!unit->arrived) {
        forecast.error = CommandError::unarrived_unit;
        return forecast;
    }
    if (unit->side != snapshot.active_side) {
        forecast.error = CommandError::wrong_side;
        return forecast;
    }
    if (unit->has_acted) {
        forecast.error = CommandError::already_acted;
        return forecast;
    }
    if (snapshot.active_unit_id != 0 && snapshot.active_unit_id != unit->id) {
        forecast.error = CommandError::activation_in_progress;
        return forecast;
    }
    if (points_left(snapshot, *unit) == 0) {
        forecast.error = CommandError::no_action_points;
        return forecast;
    }
    const ItemDefinition* item = nullptr;
    std::size_t slot = 0;
    const CommandError refusal = resolve_use(*unit, items, item_id, item, slot);
    if (refusal != CommandError::none) {
        forecast.error = refusal;
        return forecast;
    }
    if (target_id != 0 && target_id != unit->id) {
        forecast.error = find_unit(snapshot.units, target_id) == nullptr
                             ? CommandError::unknown_target
                             : CommandError::target_out_of_range;
        return forecast;
    }
    forecast.kind = item->kind;
    forecast.remaining_after =
        static_cast<std::uint16_t>(unit->item_counts[slot] - 1U);
    forecast.target_health_after = unit->health;
    if (item->kind == ItemKind::restore) {
        const std::int16_t missing =
            static_cast<std::int16_t>(unit->maximum_health - unit->health);
        forecast.restored = static_cast<std::int16_t>(
            std::min<std::int32_t>(missing, item->power)
        );
        forecast.target_health_after =
            static_cast<std::int16_t>(unit->health + forecast.restored);
    }
    return forecast;
}

// apply()'s refusals in apply()'s order, and then the shortest promise in the
// engine: a talk that gets past them delivers one departure and nothing else.
// There is no number to roll, no clamp to apply and no second half to resolve,
// so `error == none` *is* the forecast. See `TalkForecast`.
TalkForecast forecast_talk(
    const EncounterSnapshot& snapshot,
    UnitId unit_id,
    UnitId target_id
) noexcept {
    TalkForecast forecast;
    if (sight_rules_active(snapshot)) {
        forecast.error = CommandError::invalid_command;
        return forecast;
    }
    if (snapshot.outcome != Outcome::ongoing) {
        forecast.error = CommandError::encounter_complete;
        return forecast;
    }
    if (snapshot.deploying) {
        forecast.error = CommandError::wrong_phase;
        return forecast;
    }
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    if (unit == nullptr) {
        forecast.error = CommandError::unknown_unit;
        return forecast;
    }
    if (unit->health <= 0) {
        forecast.error = CommandError::defeated_unit;
        return forecast;
    }
    // The rest of `apply`'s actor gate, in `apply`'s order. A conversation
    // takes two people standing a tile apart, so somebody off the board starts
    // none, and this query's whole promise is that what it accepts, `apply`
    // accepts.
    if (unit->departed) {
        forecast.error = CommandError::departed_unit;
        return forecast;
    }
    if (!unit->arrived) {
        forecast.error = CommandError::unarrived_unit;
        return forecast;
    }
    if (unit->side != snapshot.active_side) {
        forecast.error = CommandError::wrong_side;
        return forecast;
    }
    if (unit->has_acted) {
        forecast.error = CommandError::already_acted;
        return forecast;
    }
    if (snapshot.active_unit_id != 0 && snapshot.active_unit_id != unit->id) {
        forecast.error = CommandError::activation_in_progress;
        return forecast;
    }
    if (points_left(snapshot, *unit) == 0) {
        forecast.error = CommandError::no_action_points;
        return forecast;
    }
    const UnitSnapshot* target = find_unit(snapshot.units, target_id);
    if (target_id == 0 || target == nullptr) {
        forecast.error = CommandError::unknown_target;
        return forecast;
    }
    if (target->health <= 0) {
        forecast.error = CommandError::target_defeated;
        return forecast;
    }
    if (target->departed) {
        forecast.error = CommandError::target_departed;
        return forecast;
    }
    if (!target->arrived) {
        forecast.error = CommandError::target_unarrived;
        return forecast;
    }
    if (target->talk_record_id == 0) {
        forecast.error = CommandError::not_talkable;
        return forecast;
    }
    if (distance(unit->position, target->position) != talk_reach) {
        forecast.error = CommandError::target_out_of_range;
        return forecast;
    }
    forecast.departing_id = target->id;
    forecast.record_id = target->talk_record_id;
    return forecast;
}

std::uint8_t action_points_left(
    const EncounterSnapshot& snapshot,
    UnitId unit_id
) noexcept {
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    if (unit == nullptr) return 0U;
    return points_left(snapshot, *unit);
}

static const UnitSnapshot* walking_unit(const EncounterSnapshot& snapshot, UnitId unit_id) {
    // Deployment has its own query. During collection the first side can
    // walk again regardless of action flags or remaining activation points.
    if (snapshot.deploying || (snapshot.outcome != Outcome::ongoing && !snapshot.collecting_loot))
        return nullptr;
    const auto* unit = find_unit(snapshot.units, unit_id);
    if (!unit || !on_board(*unit) || !can_see_unit(snapshot, snapshot.active_side, *unit)) return nullptr;
    if (snapshot.collecting_loot) return unit->side == Side::first ? unit : nullptr;
    return !unit->has_moved && !unit->has_acted && points_left(snapshot, *unit) ? unit : nullptr;
}

std::vector<Position> reachable_tiles(
    const EncounterSnapshot& snapshot,
    UnitId unit_id
) {
    std::vector<Position> tiles;
    const auto* unit = walking_unit(snapshot, unit_id);
    if (!unit) return tiles;

    const std::vector<std::uint32_t> spent = movement_field(
        snapshot, unit->position, unit->movement, unit->crossings, unit->side
    );
    for (std::uint16_t y = 0; y < snapshot.height; ++y) {
        for (std::uint16_t x = 0; x < snapshot.width; ++x) {
            const Position tile{
                static_cast<std::int16_t>(x),
                static_cast<std::int16_t>(y)
            };
            if (tile == unit->position) continue;
            const std::size_t slot =
                static_cast<std::size_t>(y) * snapshot.width + x;
            if (spent[slot] != unreachable_cost) tiles.push_back(tile);
        }
    }
    return tiles;
}

MovementRoute movement_route(
    const EncounterSnapshot& snapshot, UnitId unit_id, Position destination
) {
    const auto* unit = walking_unit(snapshot, unit_id);
    if (!unit || !in_bounds(destination, snapshot.width, snapshot.height) ||
        occupied(snapshot.units, destination)) return {};

    MovementScratch scratch(snapshot, unit->side == Side::first);
    fill_movement_field(snapshot, unit->position, unit->movement, unit->crossings,
                        unit->side, scratch, true);
    const auto index_of = [&snapshot](Position tile) {
        return static_cast<std::size_t>(tile.y) * snapshot.width +
            static_cast<std::size_t>(tile.x);
    };
    auto tile = destination;
    auto total = scratch.spent[index_of(tile)];
    if (total == unreachable_cost) return {};
    MovementRoute route;
    route.cost = static_cast<std::uint8_t>(total);
    constexpr int dx[] = {0, 1, 0, -1};
    constexpr int dy[] = {-1, 0, 1, 0};
    while (total != 0) {
        route.tiles.push_back(tile);
        total -= entry_cost(authored_cost(snapshot.movement_cost, index_of(tile)), unit->crossings);
        bool found = false;
        for (unsigned i = 0; i < 4; ++i) {
            const Position previous{static_cast<std::int16_t>(tile.x + dx[i]),
                                    static_cast<std::int16_t>(tile.y + dy[i])};
            if (!in_bounds(previous, snapshot.width, snapshot.height) ||
                scratch.spent[index_of(previous)] != total) continue;
            tile = previous;
            found = true;
            break;
        }
        if (!found) return {};
    }
    std::reverse(route.tiles.begin(), route.tiles.end());
    return route;
}

bool is_deployable(
    const EncounterSnapshot& snapshot,
    const UnitSnapshot& unit
) noexcept {
    // `on_board` rather than `health > 0`, and the arrival half of it is the
    // load-bearing one: a wave's `position` is the tile the content asked for
    // and not a tile it holds, so arranging one would rewrite an authored
    // landing. And since occupancy is `on_board` too, the tile it was authored
    // on stays offered to everybody else, so accepting one would put two
    // characters on one square.
    return snapshot.deploying && on_board(unit) &&
           unit.side == Side::first &&
           in_deployment_zone(snapshot.deployment_tiles, unit.position);
}

std::vector<Position> deployable_tiles(
    const EncounterSnapshot& snapshot,
    UnitId unit_id
) {
    std::vector<Position> tiles;
    if (!snapshot.deploying) return tiles;
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    if (unit == nullptr || !is_deployable(snapshot, *unit) ||
        unit->side != snapshot.active_side) {
        return tiles;
    }
    // The region is already sorted row-major, so walking it in order gives the
    // row-major result every other tile query in this engine gives without a
    // second sort. The only thing left to judge is who is standing where, asked
    // the way `apply` asks it, so the tile this character is already on is
    // offered back to it.
    for (const Position tile : snapshot.deployment_tiles) {
        if (occupied_by_other(snapshot.units, tile, unit->id)) continue;
        tiles.push_back(tile);
    }
    return tiles;
}

namespace {

// Marks every in-bounds tile whose separation from any marked stance falls
// inside one band. Factored out so a unit's own band, a carried weapon's band,
// and an ability's reach are all swept by the same code.
void mark_threatened_band(
    const EncounterSnapshot& snapshot,
    const std::vector<std::uint32_t>& stances,
    std::uint8_t minimum_reach,
    std::uint8_t maximum_reach,
    std::vector<std::uint8_t>& threatened
) {
    for (std::uint16_t y = 0; y < snapshot.height; ++y) {
        for (std::uint16_t x = 0; x < snapshot.width; ++x) {
            const std::size_t slot =
                static_cast<std::size_t>(y) * snapshot.width + x;
            if (stances[slot] == unreachable_cost) continue;
            const Position stance{
                static_cast<std::int16_t>(x),
                static_cast<std::int16_t>(y)
            };
            const auto maximum = static_cast<std::int32_t>(maximum_reach);
            for (std::int32_t dy = -maximum; dy <= maximum; ++dy) {
                const std::int32_t band = maximum - (dy < 0 ? -dy : dy);
                for (std::int32_t dx = -band; dx <= band; ++dx) {
                    const Position struck{
                        static_cast<std::int16_t>(stance.x + dx),
                        static_cast<std::int16_t>(stance.y + dy)
                    };
                    if (!in_bounds(struck, snapshot.width, snapshot.height)) {
                        continue;
                    }
                    if (!within_reach(
                            distance(stance, struck),
                            minimum_reach,
                            maximum_reach
                        )) {
                        continue;
                    }
                    threatened[
                        static_cast<std::size_t>(struck.y) * snapshot.width +
                        static_cast<std::size_t>(struck.x)
                    ] = 1U;
                }
            }
        }
    }
}

// How far past its aim tile an enumerated area reaches. The union of areas
// centred anywhere in a reach band is itself a band widened by this on both
// sides, which is why an area needs no separate sweep.
std::uint8_t area_spill(AreaShape shape, std::uint8_t radius) noexcept {
    switch (shape) {
        case AreaShape::single: return 0U;
        case AreaShape::cross: return 1U;
        case AreaShape::diamond: return radius;
    }
    return 0U;
}

// The points a unit will have when it next acts, before the turn comes back
// round to the side being warned: what it has left when it is part-way through
// its turn, none when it has already finished this round, and its whole budget
// otherwise. Under alternating order no unit is ever marked as having acted, so
// every living unit answers with its full budget, which is right: any one of
// them may be the unit its side picks.
//
// `points_left` is the same question `apply` and the forecasts ask, so a danger
// overlay drawn from this and a command the engine accepts cannot disagree
// about what a half-spent character can still do.
std::uint8_t coming_action_points(
    const EncounterSnapshot& snapshot,
    const UnitSnapshot& unit
) noexcept {
    return points_left(snapshot, unit);
}

// How far a unit may walk before it strikes: its movement allowance, once,
// and only if it has a point to spare from the strike. One point means it may
// move or strike but not both, so a striker never leaves its tile. A character
// who has already walked this turn cannot be anywhere but where it stands,
// however many points are left.
//
// One walk per turn is the rule, so three points threaten exactly what two do,
// and the warning says so rather than multiplying the allowance by every point
// past the first as it would if every point could buy another walk.
std::uint8_t stance_allowance(
    const UnitSnapshot& unit,
    std::uint8_t points
) noexcept {
    if (points <= 1U || unit.has_moved) return 0U;
    return unit.movement;
}

// One character's whole contribution to a warning: where it could be standing,
// and what each thing it carries covers from there.
//
// Individual, side-wide and narrowed warnings all use the same sweep.
void sweep_threat(
    const EncounterSnapshot& snapshot,
    const UnitSnapshot& unit,
    std::uint8_t allowance,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities,
    MovementScratch& scratch,
    std::vector<std::uint8_t>& threatened
) {
    fill_movement_field(
        snapshot, unit.position, allowance, unit.crossings, unit.side, scratch
    );
    const std::vector<std::uint32_t>& stances = scratch.spent;
    // Bare-handed, or carrying only identities this caller cannot resolve, the
    // unit still threatens the band it snapshots with.
    bool any_weapon = false;
    for (const ContentId id : unit.weapon_ids) {
        const WeaponDefinition* weapon = find_weapon(weapons, id);
        if (weapon == nullptr) continue;
        any_weapon = true;
        // Widened by the unit's own bonus, exactly as the strike this tile is a
        // warning about would be. A danger overlay that drew the authored band
        // would understate the archer it is warning about.
        mark_threatened_band(
            snapshot, stances, weapon->minimum_reach,
            widened_reach(weapon->maximum_reach, unit.reach_bonus), threatened
        );
    }
    if (!any_weapon) {
        mark_threatened_band(
            snapshot, stances, unit.minimum_reach, unit.maximum_reach,
            threatened
        );
    }
    for (const ContentId id : unit.ability_ids) {
        const AbilityDefinition* ability = find_ability(abilities, id);
        if (ability == nullptr) continue;
        // Restoring is not a danger, whatever it can reach.
        if (ability->kind != AbilityKind::damage) continue;
        const std::uint8_t spill = area_spill(ability->area, ability->radius);
        const auto minimum = static_cast<std::uint8_t>(
            ability->minimum_reach > spill ? ability->minimum_reach - spill : 0U
        );
        const auto maximum = static_cast<std::uint8_t>(std::min<int>(
            255, static_cast<int>(ability->maximum_reach) + spill
        ));
        mark_threatened_band(snapshot, stances, minimum, maximum, threatened);
    }
}

// The widest band any of a character's own strikes or damaging casts covers.
//
// A ceiling rather than an answer: it is what the sweep below would mark at
// most, and it is used only to decide whether a character can be skipped
// without sweeping at all. Overstating it costs a sweep that finds nothing;
// understating it would drop a warning, so every term errs upward.
[[nodiscard]] std::uint8_t widest_threat(
    const UnitSnapshot& unit,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities
) noexcept {
    std::uint8_t widest = 0U;
    bool any_weapon = false;
    for (const ContentId id : unit.weapon_ids) {
        const WeaponDefinition* weapon = find_weapon(weapons, id);
        if (weapon == nullptr) continue;
        any_weapon = true;
        widest = std::max(
            widest, widened_reach(weapon->maximum_reach, unit.reach_bonus)
        );
    }
    if (!any_weapon) widest = std::max(widest, unit.maximum_reach);
    for (const ContentId id : unit.ability_ids) {
        const AbilityDefinition* ability = find_ability(abilities, id);
        if (ability == nullptr) continue;
        if (ability->kind != AbilityKind::damage) continue;
        const std::uint8_t spill = area_spill(ability->area, ability->radius);
        widest = std::max(widest, static_cast<std::uint8_t>(std::min<int>(
            255, static_cast<int>(ability->maximum_reach) + spill
        )));
    }
    return widest;
}

// Whether this character could threaten any tile of `among`, decided without
// searching the board.
//
// **The bound is exact and it is why this is sound.** No cell costs less than
// one to enter, so a stance this character can afford is at most its allowance
// away in a straight line; a strike from that stance reaches at most its widest
// band further. So a tile further than allowance plus band from where the
// character stands cannot be threatened, whatever the ground does. A character
// with nothing within that of `among` is skipped whole: no movement search, no
// band sweep.
//
// It answers true where it is unsure, which is the only direction it may be
// wrong in: a needless sweep costs time, and a skipped one would lose a warning
// the board has promised.
[[nodiscard]] bool could_reach_any(
    const UnitSnapshot& unit,
    std::uint8_t allowance,
    std::uint8_t widest,
    const std::vector<Position>& among
) noexcept {
    const std::uint32_t span =
        static_cast<std::uint32_t>(allowance) + static_cast<std::uint32_t>(widest);
    for (const Position tile : among) {
        if (distance(unit.position, tile) <= span) return true;
    }
    return false;
}

std::vector<Position> collect_threatened(
    const EncounterSnapshot& snapshot,
    const std::vector<std::uint8_t>& threatened,
    const MovementScratch& scratch
) {
    std::vector<Position> tiles;
    for (std::uint16_t y = 0; y < snapshot.height; ++y) {
        for (std::uint16_t x = 0; x < snapshot.width; ++x) {
            const std::size_t slot =
                static_cast<std::size_t>(y) * snapshot.width + x;
            if (threatened[slot] != 0U && scratch.permits(slot)) {
                tiles.push_back(
                    {
                        static_cast<std::int16_t>(x),
                        static_cast<std::int16_t>(y)
                    }
                );
            }
        }
    }
    return tiles;
}

}  // namespace

std::vector<Position> danger_tiles(
    const EncounterSnapshot& snapshot,
    Side side
) {
    if (snapshot.width == 0 || snapshot.height == 0) return {};
    const std::size_t cells =
        static_cast<std::size_t>(snapshot.width) * snapshot.height;
    std::vector<std::uint8_t> threatened(cells, 0U);
    // One scratch for every character on the side rather than one each. On a
    // crowded board this is the difference between a warning that costs a few
    // hundred trips through the heap and one that costs a few.
    MovementScratch scratch(snapshot);

    for (const UnitSnapshot& unit : snapshot.units) {
        // `on_board` rather than a health test, because a warning is about
        // tiles and only somebody standing on one threatens anything: a
        // character talked off the board shades nothing, and neither does a
        // wave that has not come in: it stands nowhere, so it reaches nowhere.
        // The overlay is a promise about the board as it is, and drawing the
        // tiles a wave *will* threaten would be a promise about a board that
        // does not exist yet and whose occupancy decides where the wave lands.
        if (unit.side != side || !on_board(unit)) continue;
        const std::uint8_t points = coming_action_points(snapshot, unit);
        if (points == 0U) continue;
        // Everywhere the unit could be standing when it strikes: its own tile,
        // which `movement_field` prices at nothing, plus every tile it can
        // afford to walk to and still have a point left to strike
        // with. The same field a walk is judged against, so the warning and the
        // walk cannot come to different answers about what the ground costs.
        fill_movement_field(
            snapshot, unit.position, stance_allowance(unit, points),
            unit.crossings, unit.side, scratch
        );
        const std::vector<std::uint32_t>& stances = scratch.spent;
        mark_threatened_band(
            snapshot, stances, unit.minimum_reach, unit.maximum_reach,
            threatened
        );
    }
    return collect_threatened(snapshot, threatened, scratch);
}

std::vector<Position> danger_tiles(
    const EncounterSnapshot& snapshot,
    Side side,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities
) {
    if (snapshot.width == 0 || snapshot.height == 0) return {};
    const std::size_t cells =
        static_cast<std::size_t>(snapshot.width) * snapshot.height;
    std::vector<std::uint8_t> threatened(cells, 0U);
    // One scratch for every character on the side rather than one each. On a
    // crowded board this is the difference between a warning that costs a few
    // hundred trips through the heap and one that costs a few.
    MovementScratch scratch(snapshot);

    for (const UnitSnapshot& unit : snapshot.units) {
        // `on_board` rather than a health test, because a warning is about
        // tiles and only somebody standing on one threatens anything: a
        // character talked off the board shades nothing, and neither does a
        // wave that has not come in: it stands nowhere, so it reaches nowhere.
        // The overlay is a promise about the board as it is, and drawing the
        // tiles a wave *will* threaten would be a promise about a board that
        // does not exist yet and whose occupancy decides where the wave lands.
        if (unit.side != side || !on_board(unit)) continue;
        const std::uint8_t points = coming_action_points(snapshot, unit);
        if (points == 0U) continue;
        sweep_threat(
            snapshot, unit, stance_allowance(unit, points), weapons, abilities,
            scratch, threatened
        );
    }
    return collect_threatened(snapshot, threatened, scratch);
}

std::vector<Position> unit_threat_tiles(
    const EncounterSnapshot& snapshot,
    UnitId unit_id,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities
) {
    if (snapshot.width == 0 || snapshot.height == 0 ||
        snapshot.outcome != Outcome::ongoing) return {};
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    if (unit == nullptr || !on_board(*unit) || !can_see_unit(snapshot, Side::first, *unit)) return {};
    const std::uint8_t points = coming_action_points(snapshot, *unit);
    if (points == 0U) return {};

    std::vector<std::uint8_t> threatened(
        static_cast<std::size_t>(snapshot.width) * snapshot.height, 0U
    );
    MovementScratch scratch(snapshot);
    sweep_threat(snapshot, *unit, stance_allowance(*unit, points), weapons, abilities,
                 scratch, threatened);
    return collect_threatened(snapshot, threatened, scratch);
}

// The same warning, asked only about the tiles a caller has in hand.
//
// **The caller that needs this is the board being played.** A client lights the
// tiles a character may walk to and shades the ones that would be dangerous to
// stand on, which is the reach set and nothing else: a couple of dozen tiles.
// Asked for the whole zone it computed a warning about every cell of the board,
// from every character on the other side, and then threw all but those two
// dozen away. On a board of ninety opponents that is ninety movement searches
// to answer a question about twenty tiles.
//
// The answer is identical to the full sweep narrowed to `among`, and it is
// reached by not doing the work rather than by doing less of it: a character
// whose allowance and widest band together cannot span the gap to the nearest
// tile of `among` is skipped before its movement search, because no ground can
// make a walk shorter than a straight line. Everything else is swept exactly as
// before.
//
// `among` is a caller's own set and needs no order; the result is row-major
// like every other tile list this engine returns.
std::vector<Position> danger_tiles(
    const EncounterSnapshot& snapshot,
    Side side,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities,
    const std::vector<Position>& among
) {
    if (snapshot.width == 0 || snapshot.height == 0) return {};
    if (among.empty()) return {};
    const std::size_t cells =
        static_cast<std::size_t>(snapshot.width) * snapshot.height;
    std::vector<std::uint8_t> wanted(cells, 0U);
    for (const Position tile : among) {
        if (!in_bounds(tile, snapshot.width, snapshot.height)) continue;
        wanted[static_cast<std::size_t>(tile.y) * snapshot.width +
               static_cast<std::size_t>(tile.x)] = 1U;
    }
    std::vector<std::uint8_t> threatened(cells, 0U);
    MovementScratch scratch(snapshot);

    for (const UnitSnapshot& unit : snapshot.units) {
        if (unit.side != side || !on_board(unit)) continue;
        const std::uint8_t points = coming_action_points(snapshot, unit);
        if (points == 0U) continue;
        const std::uint8_t allowance = stance_allowance(unit, points);
        const std::uint8_t widest = widest_threat(unit, weapons, abilities);
        if (!could_reach_any(unit, allowance, widest, among)) continue;
        sweep_threat(
            snapshot, unit, allowance, weapons, abilities, scratch, threatened
        );
    }

    // Kept to what was asked about. The sweep marks a board-sized grid because
    // that is the shape a band is swept into; this is where it becomes the
    // caller's question.
    for (std::size_t slot = 0; slot < cells; ++slot) {
        if (wanted[slot] == 0U) threatened[slot] = 0U;
    }
    return collect_threatened(snapshot, threatened, scratch);
}

namespace {

// Everything that refuses a gesture before it has been aimed at anything,
// asked in `Encounter::apply`'s own order so a character the board would turn
// down lights no tile at all. `forecast_strike` asks exactly these questions
// and in exactly this sequence; they are gathered here because all four
// gestures share them, and because sharing them is what makes "lit exactly when
// accepted" one sentence rather than four.
//
// The finished-battle gate is `apply`'s very first refusal and is honoured here
// even though `reachable_tiles` does not restate it. That is not a divergence
// worth smoothing over: a move on a completed board really is refused, so the
// stricter answer is the true one, and a client is not aiming on a board that
// has ended anyway.
[[nodiscard]] const UnitSnapshot* aiming_unit(
    const EncounterSnapshot& snapshot,
    UnitId unit_id
) noexcept {
    if (snapshot.width == 0 || snapshot.height == 0) return nullptr;
    if (snapshot.outcome != Outcome::ongoing && !snapshot.collecting_loot) return nullptr;
    // Every gesture below is an ordinary command, and an ordinary command while
    // the board is being arranged is refused for its phase.
    if (snapshot.deploying) return nullptr;
    const UnitSnapshot* unit = find_unit(snapshot.units, unit_id);
    // `on_board` rather than a health test, for the reason it is stated once:
    // somebody who has walked out of the conversation, and somebody whose wave
    // has not landed, are each refused by name before anything they aimed at is
    // looked at.
    if (unit == nullptr || !on_board(*unit)) return nullptr;
    if (unit->side != snapshot.active_side) return nullptr;
    if (unit->has_acted) return nullptr;
    if (snapshot.active_unit_id != 0 && snapshot.active_unit_id != unit->id) {
        return nullptr;
    }
    if (points_left(snapshot, *unit) == 0) return nullptr;
    return unit;
}

// Sweeps the band around one stance, row-major within it, handing every
// in-bounds tile inside `[minimum, maximum]` to a predicate that says whether
// the gesture would be accepted there.
//
// Row-major within the band is row-major over the board, because the band is a
// contiguous run of rows and each row is swept left to right, so no second
// sort is needed to give the order every other tile query gives.
template <typename Accepts>
[[nodiscard]] std::vector<Position> band_around(
    const EncounterSnapshot& snapshot,
    Position stance,
    std::uint8_t minimum,
    std::uint8_t maximum,
    Accepts accepts
) {
    std::vector<Position> tiles;
    const auto span = static_cast<std::int32_t>(maximum);
    for (std::int32_t dy = -span; dy <= span; ++dy) {
        const std::int32_t width = span - (dy < 0 ? -dy : dy);
        for (std::int32_t dx = -width; dx <= width; ++dx) {
            const Position tile{
                static_cast<std::int16_t>(stance.x + dx),
                static_cast<std::int16_t>(stance.y + dy)
            };
            if (!in_bounds(tile, snapshot.width, snapshot.height)) continue;
            if (!within_reach(distance(stance, tile), minimum, maximum)) {
                continue;
            }
            if (!accepts(tile)) continue;
            tiles.push_back(tile);
        }
    }
    return tiles;
}

// Whoever is standing on a tile and can still be aimed at, or nothing. The same
// occupancy question `commit_aim` on every console asks of the board, answered
// here so no client has to.
[[nodiscard]] const UnitSnapshot* occupant_of(
    const EncounterSnapshot& snapshot,
    Position tile
) noexcept {
    for (const UnitSnapshot& unit : snapshot.units) {
        if (on_board(unit) && unit.position == tile) return &unit;
    }
    return nullptr;
}

}  // namespace

bool gesture_available(
    const EncounterSnapshot& snapshot,
    UnitId unit_id,
    const AimedGesture& gesture,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities
) noexcept {
    if (sight_rules_active(snapshot) && gesture.kind != Gesture::walk && gesture.kind != Gesture::strike)
        return false;
    const UnitSnapshot* unit = aiming_unit(snapshot, unit_id);
    if (unit == nullptr) return false;
    if (snapshot.collecting_loot && gesture.kind != Gesture::walk) return false;
    switch (gesture.kind) {
        case Gesture::walk:
            // One walk per activation, whatever the points say. `apply`
            // answers it before anything about the destination, which is
            // exactly what makes it a fact about the gesture rather than about
            // the board.
            return !unit->has_moved;
        case Gesture::strike: {
            StrikeProfile strike;
            return resolve_strike(*unit, weapons, gesture.weapon_id, strike
#ifdef GRANDLEON_WEAPON_CONDITION
                , gesture.weapon_copy_id
#endif
            ) ==
                   CommandError::none;
        }
        case Gesture::cast:
            return find_ability(abilities, gesture.ability_id) != nullptr &&
                   owns_ability(*unit, gesture.ability_id);
        case Gesture::talk:
            // Nothing about a talk is refused before its target is looked at.
            // A board with nobody to talk to still permits the gesture; who is
            // standing next to you is the aim, and `aimable_tiles` answers it.
            return true;
    }
    return false;
}

std::vector<Position> aimable_tiles(
    const EncounterSnapshot& snapshot,
    UnitId unit_id,
    const AimedGesture& gesture,
    const std::vector<WeaponDefinition>& weapons,
    const std::vector<AbilityDefinition>& abilities
) {
    // Structural rather than restated: a gesture the character cannot make
    // lights nothing, and this is the one line that says so.
    if (!gesture_available(snapshot, unit_id, gesture, weapons, abilities)) {
        return {};
    }
    const UnitSnapshot* unit = aiming_unit(snapshot, unit_id);
    if (unit == nullptr) return {};

    switch (gesture.kind) {
        case Gesture::walk:
            // The whole of the walk rule, including the second refusal this
            // query has no business restating: a character who has already
            // walked reaches nowhere, and `reachable_tiles` is where that is
            // written down.
            return reachable_tiles(snapshot, unit_id);
        case Gesture::strike: {
            StrikeProfile strike;
            if (resolve_strike(*unit, weapons, gesture.weapon_id, strike
#ifdef GRANDLEON_WEAPON_CONDITION
                    , gesture.weapon_copy_id
#endif
                ) !=
                CommandError::none) {
                return {};
            }
            return band_around(
                snapshot, unit->position, strike.minimum_reach,
                strike.maximum_reach,
                [&](Position tile) {
                    if (!can_see_tile(snapshot, unit->side, tile)) return false;
                    const UnitSnapshot* target = occupant_of(snapshot, tile);
                    // Only an opponent, and only one still standing. A strike
                    // names a character rather than a tile, so empty ground is
                    // not aimable however close it is, which is exactly the
                    // `unknown_target` a confirm there already earns.
                    return target != nullptr && target->health > 0 &&
                           target->side != unit->side;
                }
            );
        }
        case Gesture::cast: {
            const AbilityDefinition* ability =
                find_ability(abilities, gesture.ability_id);
            if (ability == nullptr) return {};
            if (!owns_ability(*unit, gesture.ability_id)) return {};
            // Every in-bounds tile in the band, occupied or not: a cast names
            // ground, and casting at empty ground is accepted. A client that
            // lit only the occupied tiles would be hiding the restoring cast
            // aimed to catch two allies and the blast aimed to spare one.
            return band_around(
                snapshot, unit->position, ability->minimum_reach,
                ability->maximum_reach, [](Position) { return true; }
            );
        }
        case Gesture::talk:
            return band_around(
                snapshot, unit->position,
                static_cast<std::uint8_t>(talk_reach),
                static_cast<std::uint8_t>(talk_reach),
                [&](Position tile) {
                    const UnitSnapshot* target = occupant_of(snapshot, tile);
                    // Whoever has something to say, on either side, because
                    // the talk rule asks nothing about sides. `on_board` has
                    // already turned away the fallen and the departed.
                    return target != nullptr && target->talk_record_id != 0;
                }
            );
    }
    return {};
}

std::vector<Position> area_tiles(
    const EncounterSnapshot& snapshot,
    ContentId ability_id,
    Position centre,
    const std::vector<AbilityDefinition>& abilities
) {
    if (sight_rules_active(snapshot)) return {};
    const AbilityDefinition* ability = find_ability(abilities, ability_id);
    if (ability == nullptr) return {};
    if (ability->area == AreaShape::single) return {};
    const std::uint8_t spill = area_spill(ability->area, ability->radius);
    // The spill is how far the shape reaches, so sweeping a band of that width
    // and asking `covered_by` at each tile visits every covered tile and
    // nothing beyond it. `covered_by` is the membership test `apply` uses, so a
    // drawn splash and a caught character cannot disagree.
    std::vector<Position> tiles;
    const auto span = static_cast<std::int32_t>(spill);
    for (std::int32_t dy = -span; dy <= span; ++dy) {
        for (std::int32_t dx = -span; dx <= span; ++dx) {
            const Position tile{
                static_cast<std::int16_t>(centre.x + dx),
                static_cast<std::int16_t>(centre.y + dy)
            };
            if (!in_bounds(tile, snapshot.width, snapshot.height)) continue;
            if (!area_covers(ability->area, ability->radius, centre, tile)) {
                continue;
            }
            tiles.push_back(tile);
        }
    }
    return tiles;
}

EncounterSnapshot Encounter::snapshot() const {
    auto result = state_;
    result.undo_move_unit = reversible_move_.unit;
    return result;
}

std::uint64_t Encounter::canonical_hash() const noexcept {
    return simulation::canonical_hash(state_);
}

std::uint64_t canonical_hash(const EncounterSnapshot& state) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    hash_integer(hash, state.width);
    hash_integer(hash, state.height);
    hash_integer(hash, static_cast<std::uint8_t>(state.active_side));
    hash_integer(hash, state.active_unit_id);
    hash_integer(hash, state.remaining_action_points);
    hash_integer(hash, state.round);
    hash_integer(hash, state.activation_count);
    hash_integer(hash, static_cast<std::uint8_t>(state.outcome));
    hash_integer(hash, static_cast<std::uint32_t>(state.units.size()));
    for (const UnitSnapshot& unit : state.units) {
        hash_integer(hash, unit.id);
        hash_integer(hash, unit.unit_type_id);
        hash_integer(hash, static_cast<std::uint8_t>(unit.side));
        hash_integer(hash, unit.position.x);
        hash_integer(hash, unit.position.y);
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
        if (unit.patrol_waypoint != 0U) {
            hash_integer(hash, std::uint32_t{0x50415452U}); // PATR
            hash_integer(hash, unit.patrol_waypoint);
        }
#endif
        hash_integer(hash, unit.health);
        hash_integer(hash, unit.maximum_health);
        hash_integer(hash, unit.strength);
        hash_integer(hash, unit.power);
        hash_integer(hash, unit.defense);
        hash_integer(hash, unit.resistance);
        hash_integer(hash, unit.movement);
        hash_integer(hash, unit.action_points);
        hash_integer(hash, unit.speed);
        hash_integer(hash, static_cast<std::uint8_t>(unit.acts_after_attacking ? 1U : 0U));
        hash_integer(hash, static_cast<std::uint8_t>(unit.has_acted ? 1U : 0U));
        hash_integer(hash, unit.minimum_reach);
        hash_integer(hash, unit.maximum_reach);
        hash_integer(hash, static_cast<std::uint32_t>(unit.ability_ids.size()));
        for (const ContentId ability : unit.ability_ids) {
            hash_integer(hash, ability);
        }
        // Carried weapons are canonical state: two units holding the same
        // weapon but carrying different ones can strike different tiles.
        hash_integer(hash, static_cast<std::uint32_t>(unit.weapon_ids.size()));
        for (const ContentId weapon : unit.weapon_ids) {
            hash_integer(hash, weapon);
        }
        // What a unit may cross is canonical state: two otherwise identical
        // units, one of which flies, do not have the same moves.
        hash_integer(hash, unit.crossings);
        // And how often what it holds lands, for the same reason: two
        // otherwise identical units, one holding a weapon that misses one
        // swing in ten, are not in the same battle. This is the accuracy of
        // the weapon in hand; the accuracies of the rest of what the unit
        // carries reach the hash through the strikes they roll.
        hash_integer(hash, unit.accuracy);
        // The four stats that decide whether a blow lands and what a cast is
        // worth in this unit's hands. Canonical for the same reason accuracy
        // is: two units differing only in how often they are hit are not in
        // the same battle, even though nothing on the board looks different.
        // Appended here, after everything that came before, so the reason a
        // hash moved is always the last thing added rather than a reshuffle.
        hash_integer(hash, unit.skill);
        hash_integer(hash, unit.luck);
        hash_integer(hash, unit.evasion);
        hash_integer(hash, unit.magic);
        // What the unit still carries in its pack, appended for the same
        // reason and in the same place: last. The counts matter as much as the
        // identities: two units carrying the same draught, one of which has
        // already drunk it, are not in the same battle. So a use moves the
        // hash exactly like a wound does, and a replay that drinks the same
        // draught at the same moment arrives at the same satchel.
        hash_integer(hash, static_cast<std::uint32_t>(unit.item_ids.size()));
        for (std::size_t i = 0; i < unit.item_ids.size(); ++i) {
            hash_integer(hash, unit.item_ids[i]);
            hash_integer(hash, unit.item_counts[i]);
        }
        // What this unit would leave behind, appended last for the same
        // reason everything before it was: two otherwise identical units, one
        // of which can leave a tonic, are not in the same battle: the one that
        // can draws from the drop stream when it falls and the one that cannot
        // does not.
        hash_integer(hash, unit.drop_item_id);
        hash_integer(hash, unit.drop_chance);
        // A character's six optional parts, announced by one byte before any of
        // them is folded.
        //
        // Each is absent from almost every board: nobody talks, nobody
        // arrives, nobody endures, and between turns nobody has walked or
        // spent a point of a turn. Folding all six unconditionally would spend
        // bytes stating six things no content is saying. Folding them behind
        // bare guards spends nothing, and states nothing either: bytes with
        // nothing ahead of them to say which part they came from are not an
        // encoding. `endures`, `has_moved`, one point spent of a turn and one
        // tile of bonus reach each fold a single one at a single offset, so
        // four different boards become one battle. And because
        // `derive_random_seed` takes this number, it is one battle with one
        // sequence of hits and misses. **A hash that cannot tell two battles
        // apart is not identifying a battle, which is the one job it has.**
        //
        // So the byte below says which parts are present and the parts follow
        // it. The mask fixes the width of everything after it, so two
        // characters differing in any of the six write different bytes, and it
        // is folded whether or not anything is present, which is the whole of
        // its value. A mask behind a guard of its own would be this same defect
        // one level up, with the absence of the mask now the thing the stream
        // does not say. The price is one byte per character on every board
        // there is, and therefore one move of every hash this repository pins.
        // `core::hash_random_state` pays the same price for the same reason,
        // folding a count ahead of a sparse list of stream positions.
        std::uint8_t present = 0U;
        // Who can be talked to, and who already has been. Two otherwise
        // identical battles, one of which has had the captain talked off the
        // board, are not the same battle, and a mid-battle save must resume
        // with him still gone.
        if (unit.talk_record_id != 0) present |= present_talk_record;
        if (unit.departed) present |= present_departed;
        // When this character comes in, and whether it has. Two otherwise
        // identical battles, one of which still has a wave marching, are not
        // the same battle: one of them is over and the other is not. A
        // mid-battle save must resume with the wave still coming.
        if (unit.arrival_round != 0U) present |= present_arrival_round;
        if (!unit.arrived) present |= present_unarrived;
        // Whether this character can be felled at all, which is canonical for a
        // stronger reason than most: two otherwise identical battles, one of
        // which nobody can be lost in, are not the same battle: the objectives
        // that end by elimination cannot end the same way, and no sequence of
        // commands makes the two agree.
        if (unit.endures) present |= present_endures;
        // Whether it has already spent this turn's one walk. Two otherwise
        // identical boards, one of whose acting characters has already walked,
        // are not the same battle: one can still be repositioned and the other
        // cannot. A save taken mid-turn must resume with the walk spent.
        if (unit.has_moved) present |= present_walk_spent;
        // How much of its budget this character's turn has spent. Non-zero only
        // under `side_blocks`, and only for somebody part-way through a turn;
        // where it is non-zero it decides what that character may still do, so
        // a save has to carry it.
        if (unit.spent_action_points != 0U) present |= present_points_spent;
        // And what this character adds to the reach of whatever it holds.
        //
        // The bonus is already inside `maximum_reach` above, for the weapon in
        // hand, and it would be tempting to let that stand for it. That is the
        // standard the accuracies of the weapons *not* in hand are held to, and
        // it is a real standard rather than a saving. It fails here on one
        // case, and one is enough: `widened_reach` saturates, so a character
        // whose in-hand band already reaches 250 snapshots the same 255 with a
        // bonus of ten as with a bonus of twenty, while a second carried weapon
        // resolves a band ten tiles apart between them. Two battles telling
        // themselves apart by a strike one may make and the other may not are
        // two battles, so the number is folded rather than inferred from a
        // field that cannot always carry it.
        if (unit.reach_bonus != 0U) present |= present_reach_bonus;
        hash_byte(hash, present);
        // And then the four parts a single bit cannot carry.
        if ((present & present_talk_record) != 0U) {
            hash_integer(hash, unit.talk_record_id);
        }
        if ((present & present_arrival_round) != 0U) {
            hash_integer(hash, unit.arrival_round);
        }
        if ((present & present_points_spent) != 0U) {
            hash_integer(hash, unit.spent_action_points);
        }
        if ((present & present_reach_bonus) != 0U) {
            hash_integer(hash, unit.reach_bonus);
        }
    }
    hash_integer(hash, static_cast<std::uint32_t>(state.objectives.size()));
    for (const ObjectiveResult& objective : state.objectives) {
        hash_integer(hash, objective.id);
        hash_integer(hash, static_cast<std::uint8_t>(objective.state));
    }
    // The board itself, for the same reason: the same units on the same tiles
    // with a river between them are not the same encounter. An all-open board
    // hashes its empty list, so a package that says nothing about terrain
    // still hashes to one definite value.
    hash_integer(hash, static_cast<std::uint32_t>(state.terrain.size()));
    for (const Terrain cell : state.terrain) {
        hash_integer(hash, static_cast<std::uint8_t>(cell));
    }
    // And what the ground charges, for the same reason once more: the same
    // units on the same tiles with a marsh between them are not the same
    // encounter, and no sequence of commands makes the two agree.
    //
    // Behind the guard the fields above `state.terrain` keep, and here the
    // guard is a statement rather than a saving. **A board that charges one for
    // every cell is a board with no price on it**, and it folds nothing, so a
    // board painted entirely in fast ground hashes exactly what the identical
    // board with no cost list at all hashes. The two are the same battle in
    // every answer this engine can give about them, so they are one hash.
    const bool priced = std::any_of(
        state.movement_cost.begin(),
        state.movement_cost.end(),
        [](std::uint8_t cell) { return cell != movement_cost_step; }
    );
    if (priced) {
        hash_integer(
            hash, static_cast<std::uint32_t>(state.movement_cost.size())
        );
        for (const std::uint8_t cell : state.movement_cost) {
            hash_integer(hash, cell);
        }
    }
    // What has fallen, in the order it fell. It is state a rule produced from a
    // roll, so it belongs in the hash as much as a health total does: two
    // battles that rolled differently over the same commands are two different
    // battles, and a mid-battle save that resumes must resume with what has
    // already dropped still dropped.
    hash_integer(hash, static_cast<std::uint32_t>(state.drops.size()));
    for (const DropRecord& drop : state.drops) {
        hash_integer(hash, drop.unit_id);
        hash_integer(hash, drop.claimant_id);
        hash_integer(hash, drop.item_id);
    }
    // The dice, because they were the newest field and appending keeps every
    // earlier field at the offset it already had. A stream nothing has drawn
    // from contributes nothing, so naming a new purpose in
    // `core::RandomStream` moves no hash here; only a seed or an actual draw
    // does.
    hash = core::hash_random_state(hash, state.random);
    // And the deployment phase, behind a guard that is the whole point of
    // it: **the region is hashed while it is a rule, and not afterwards.**
    //
    // While the phase is open it is very much state. A battle waiting to be
    // arranged and the same battle already arranged are two different things,
    // a save taken in the first resumes in the first, and the region decides
    // which commands the first will accept, so the marker and the tiles are
    // both here.
    //
    // The moment `begin_battle` is accepted the region can no longer influence
    // anything: no rule reads it, no command consults it, and the board is
    // whatever the player left. From there this function stops before the
    // block, and an arranged board hashes exactly as the identically-arranged
    // board an author could have written by hand. That equality is deliberate
    // and it is worth more than the distinction it gives up: it makes the
    // compatibility claim total rather than partial. A zoneless encounter's
    // hash is computed from bytes this code cannot reach; a zoned encounter
    // whose player takes the line the content authored produces the very same
    // battle, the very same derived seed, and therefore the very same rolls.
    // Nothing downstream of a region (a golden, a growth roll, a drop) moves
    // because a region was added and nobody moved.
    //
    // Who is arrangeable is not hashed, because it is not stored: it is read
    // off the region and the positions, both of which are already here.
    if (state.deploying) {
        hash_integer(
            hash, static_cast<std::uint32_t>(state.deployment_tiles.size())
        );
        for (const Position tile : state.deployment_tiles) {
            hash_integer(hash, tile.x);
            hash_integer(hash, tile.y);
        }
    }
    // And who acts next, appended last and behind a guard of its own.
    //
    // The guard is safe where it sits rather than by announcement, which is
    // what separates it from a character's optional parts above: this is the
    // very last thing folded, so an absent byte here cannot be read as the
    // start of anything, and the deployment block above it is the same.
    //
    // **This one is the rule every advance reads**, which makes it the field
    // with the least excuse for being left out and the easiest to leave out:
    // nothing about a board's opening arrangement looks different for it. Two
    // boards laid out identically, one under `side_blocks` and one under
    // `alternating`, hand the turn to different characters and accept opposite
    // commands from the very first activation, and no sequence of commands
    // makes them agree. Unfolded they would share an opening hash and, since
    // the seed is derived from it, their dice. `initiative` would be
    // told apart incidentally, by naming its first actor into `active_unit_id`;
    // `side_blocks` names none, so nothing would tell it apart at all. A hash
    // that cannot tell two battles apart is not identifying a battle, which is
    // the one job it has.
    //
    // `alternating` is the default every board that never mentions an order
    // has, and such a board folds nothing here; the other two fold their own
    // value, so all three are distinct.
    if (state.turn_order != TurnOrder::alternating) {
        hash_integer(hash, static_cast<std::uint8_t>(state.turn_order));
    }
    // Sparse terminal extension: no bytes for older boards. The marker and
    // count separate this list from every preceding optional tail.
    std::uint32_t required_count = 0;
    for (const UnitSnapshot& unit : state.units) {
        if (unit.defeat_ends_battle) ++required_count;
    }
    if (required_count != 0U) {
        hash_integer(hash, std::uint32_t{0x52455155U});
        hash_integer(hash, required_count);
        for (const UnitSnapshot& unit : state.units) {
            if (unit.defeat_ends_battle) hash_integer(hash, unit.id);
        }
    }
    const bool inventory_extension = state.inventory_mode != InventoryMode::legacy ||
        state.collecting_loot || !state.ground_items.empty() || state.next_ground_item_id != 1U ||
        std::any_of(state.units.begin(), state.units.end(), [](const auto& unit) {
            return !unit.carried_inventory.empty() || unit.states_carry_capacity || unit.carry_capacity ||
                unit.states_weapon_affinities || !unit.weapon_affinities.empty() || unit.drop_gold ||
                unit.drop_weapon_id || unit.drop_weapon_chance || unit.drop_inventory_on_defeat;
        });
    if(inventory_extension){
        hash_integer(hash,std::uint32_t{0x494E5654U});
        hash_integer(hash,static_cast<std::uint8_t>(state.inventory_mode));
        hash_integer(hash,static_cast<std::uint8_t>(state.collecting_loot));
        hash_integer(hash,static_cast<std::uint32_t>(state.units.size()));
        for(const auto& unit:state.units){
            hash_integer(hash,unit.id);
            hash_integer(hash,static_cast<std::uint8_t>(unit.states_carry_capacity));hash_integer(hash,unit.carry_capacity);
            hash_integer(hash,static_cast<std::uint8_t>(unit.states_weapon_affinities));
            hash_integer(hash,static_cast<std::uint32_t>(unit.weapon_affinities.size()));
            for(const auto type:unit.weapon_affinities) hash_integer(hash,type);
            hash_integer(hash,unit.drop_gold);hash_integer(hash,unit.drop_weapon_id);hash_integer(hash,unit.drop_weapon_chance);
            hash_integer(hash,static_cast<std::uint8_t>(unit.drop_inventory_on_defeat));
            hash_integer(hash,static_cast<std::uint32_t>(unit.carried_inventory.size()));
            for(const auto& stack:unit.carried_inventory){
                hash_integer(hash,static_cast<std::uint32_t>(stack.category));
                hash_integer(hash,stack.content_id);hash_integer(hash,stack.quantity);
            }
        }
        hash_integer(hash,state.next_ground_item_id);
        hash_integer(hash,static_cast<std::uint32_t>(state.ground_items.size()));
        for(const auto& ground:state.ground_items){
            hash_integer(hash,ground.id);hash_integer(hash,ground.position.x);hash_integer(hash,ground.position.y);
            hash_integer(hash,static_cast<std::uint32_t>(ground.stack.category));
            hash_integer(hash,ground.stack.content_id);hash_integer(hash,ground.stack.quantity);
        }
    }
#ifdef GRANDLEON_WEAPON_CONDITION
    const auto held = std::count_if(state.units.begin(), state.units.end(),
        [](const auto& unit) { return !unit.weapon_condition.empty(); });
    const auto on_ground = std::count_if(state.ground_items.begin(), state.ground_items.end(),
        [](const auto& pile) { return pile.condition.copy_id != 0; });
    if (held != 0 || on_ground != 0) {
        hash_integer(hash, std::uint32_t{0x57454152U});
        const auto hash_copy = [&](const WeaponCondition& copy) {
            hash_integer(hash, copy.copy_id);
            hash_integer(hash, copy.weapon_id);
            hash_integer(hash, copy.uses);
        };
        hash_integer(hash, static_cast<std::uint32_t>(held));
        for (const auto& unit : state.units) {
            if (unit.weapon_condition.empty()) continue;
            hash_integer(hash, unit.id);
            hash_integer(hash, static_cast<std::uint32_t>(unit.weapon_condition.size()));
            for (const auto& copy : unit.weapon_condition) hash_copy(copy);
        }
        hash_integer(hash, static_cast<std::uint32_t>(on_ground));
        for (const auto& pile : state.ground_items) {
            if (pile.condition.copy_id == 0) continue;
            hash_integer(hash, pile.id);
            hash_copy(pile.condition);
        }
    }
#endif
    if (!state.hidden_items.empty()) {
        hash_integer(hash, std::uint32_t{0x4849444eU});
        hash_integer(hash, static_cast<std::uint32_t>(state.hidden_items.size()));
        for (const auto& hidden : state.hidden_items) {
            hash_integer(hash, hidden.flag);
            hash_integer(hash, hidden.item);
            hash_integer(hash, hidden.x);
            hash_integer(hash, hidden.y);
            hash_integer(hash, static_cast<std::uint8_t>(hidden.weapon));
        }
    }
    if (!state.entry_areas.empty()) {
        hash_integer(hash, std::uint32_t{0x41524541U});
        hash_integer(hash, static_cast<std::uint32_t>(state.entry_areas.size()));
        for (const auto& area : state.entry_areas) {
            hash_integer(hash, area.id);
            hash_integer(hash, area.dialogue_id);
            hash_integer(hash, static_cast<std::uint32_t>(area.tiles.size()));
            for (const auto tile : area.tiles) {
                hash_integer(hash, tile.x);
                hash_integer(hash, tile.y);
            }
            hash_integer(hash, static_cast<std::uint32_t>(area.arrivals.size()));
            for (const auto id : area.arrivals) hash_integer(hash, id);
        }
    }
    if (state.battle_merchant) {
        const auto& merchant = *state.battle_merchant;
        hash_integer(hash, std::uint32_t{0x53484f50U});
        hash_integer(hash, merchant.offer_id);
        hash_integer(hash, merchant.item_id);
        hash_integer(hash, merchant.x);
        hash_integer(hash, merchant.y);
        hash_integer(hash, merchant.price);
        hash_integer(hash, merchant.stock);
    }
#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
    if (state.allied_sight_radius != 0U) {
        hash_integer(hash, std::uint32_t{0x53494748U}); // SIGH
        hash_integer(hash, state.allied_sight_radius);
    }
#endif
    return hash;
}

}  // namespace grandleon::simulation
