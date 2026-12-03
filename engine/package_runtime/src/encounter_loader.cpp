// SPDX-License-Identifier: MIT
#include <grandleon/package_runtime/encounter_loader.hpp>
#include <grandleon/package_runtime/dialogue.hpp>
#include <grandleon/package_runtime/inventory.hpp>
#include <grandleon/simulation/carried_inventory.hpp>
#include <grandleon/core/level_growth.hpp>

#include <grandleon/package_runtime/progression.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <set>
#include <type_traits>
#include <utility>
#include <vector>

namespace grandleon::package_runtime {
namespace {

using package_format::LoadedPackage;
using package_format::RecordView;
using package_format::SectionType;
using package_format::SectionView;

// Whether a decoded number may stand in the rules' damage arithmetic.
//
// **This gate and `simulation::create_encounter`'s have to agree**, and they
// agree by both asking `simulation::maximum_stat` rather than by both writing
// out the same literal. A package carrying a stat past the bound is refused
// here, where the refusal names the package, instead of reaching a board and
// wrapping an `int16` so that a blow heals what it hits.
bool bounded_stat(std::int16_t value) noexcept {
    return value >= 0 && value <= simulation::maximum_stat;
}

class Reader final {
public:
    Reader(const LoadedPackage& package, const RecordView& record)
        : bytes_(package.byte_data()),
          cursor_(record.payload_offset),
          end_(static_cast<std::size_t>(record.payload_offset) +
               record.payload_size) {}

    bool u8(std::uint8_t& value) {
        if (remaining() < 1) return false;
        value = bytes_[cursor_++];
        return true;
    }

    bool u16(std::uint16_t& value) {
        if (remaining() < 2) return false;
        value = static_cast<std::uint16_t>(
            bytes_[cursor_] |
            (static_cast<std::uint16_t>(bytes_[cursor_ + 1]) << 8U)
        );
        cursor_ += 2;
        return true;
    }

    bool i16(std::int16_t& value) {
        std::uint16_t bits = 0;
        if (!u16(bits)) return false;
        value = static_cast<std::int16_t>(bits);
        return true;
    }

    bool u32(std::uint32_t& value) {
        if (remaining() < 4) return false;
        value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(bytes_[cursor_++]) << shift;
        }
        return true;
    }

    bool u64(std::uint64_t& value) {
        if (remaining() < 8) return false;
        value = 0;
        for (unsigned shift = 0; shift < 64; shift += 8) {
            value |= static_cast<std::uint64_t>(bytes_[cursor_++]) << shift;
        }
        return true;
    }

    bool skip_string() {
        std::uint16_t size = 0;
        if (!u16(size) || remaining() < size) return false;
        cursor_ += size;
        return true;
    }

    bool skip(std::size_t count) {
        if (remaining() < count) return false;
        cursor_ += count;
        return true;
    }

    bool skip_ids() {
        std::vector<std::uint64_t> ignored;
        return ids(ignored);
    }

    bool ids(std::vector<std::uint64_t>& values) {
        std::uint16_t count = 0;
        if (!u16(count) ||
            static_cast<std::size_t>(count) > remaining() / 8U) {
            return false;
        }
        values.clear();
        values.reserve(count);
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t value = 0;
            if (!u64(value)) return false;
            values.push_back(value);
        }
        return true;
    }

    [[nodiscard]] std::size_t remaining() const noexcept {
        return cursor_ <= end_ ? end_ - cursor_ : 0;
    }

    [[nodiscard]] bool finished() const noexcept {
        return cursor_ == end_;
    }

private:
    const std::uint8_t* bytes_;
    std::size_t cursor_;
    std::size_t end_;
};

// The fewest bytes a placement and a deployment tile can occupy, so a declared
// count is measured against the bytes actually present before any container is
// asked to hold that many. A placement is its fixed fields with no patrol
// route; a tile is its two coordinates.
//
// Checked by division rather than multiplication, because the product of a
// hostile count and a stride is not representable everywhere the quotient is.
constexpr std::size_t placement_minimum_size = 32;
constexpr std::size_t deployment_tile_size = 4;

struct ClassStats final {
    std::int16_t health{};
    std::int16_t strength{};
    std::int16_t defense{};
    std::int16_t resistance{};
    std::uint8_t movement{1};
    std::uint8_t action_points{1};
    std::uint8_t speed{1};
    bool acts_after_attacking{false};
    std::uint8_t crossings{simulation::crossing_none};
    std::int16_t skill{};
    std::int16_t luck{};
    std::int16_t evasion{};
    std::int16_t magic{};
};

void project_enemy_stats(ClassStats& stats, const UnitProgression& profile,
                         std::uint8_t level) {
    const auto project = [level, &profile](auto& stat, GrowableStat key,
                                         std::int32_t maximum) {
        using Value = std::remove_reference_t<decltype(stat)>;
        stat = static_cast<Value>(core::projected_stat_at_level(
            stat, level, profile.chance_of(key), maximum
        ));
    };
    constexpr auto bounded = simulation::maximum_stat;
    constexpr auto wide = std::numeric_limits<std::int16_t>::max();
    constexpr auto byte = std::numeric_limits<std::uint8_t>::max();
    project(stats.health, GrowableStat::health, wide);
    project(stats.strength, GrowableStat::strength, bounded);
    project(stats.defense, GrowableStat::defense, bounded);
    project(stats.resistance, GrowableStat::resistance, bounded);
    project(stats.movement, GrowableStat::movement, byte);
    project(stats.action_points, GrowableStat::action_points, byte);
    project(stats.skill, GrowableStat::skill, wide);
    project(stats.luck, GrowableStat::luck, wide);
    project(stats.evasion, GrowableStat::evasion, wide);
    project(stats.magic, GrowableStat::magic, bounded);
}

// Reach and power of the weapon in hand. A unit with no weapon keeps the
// bare-handed defaults rather than becoming unable to attack.
struct EquippedWeapon final {
    std::uint8_t minimum_reach{1};
    std::uint8_t maximum_reach{1};
    std::int16_t power{};
    std::uint8_t accuracy{100};
};

// A class record ends in two appended tails, each read only when the record has
// not finished. The crossings byte came first: a record that ends before it is
// a class from a package written when every class walked, which is exactly what
// a walker encodes. The four richer stats came after it: a record that ends
// before them is a class from a package written before a blow could be dodged
// or a mage could cast harder, and all four are zero for it. In both cases the
// absent bytes and the zero bytes mean the same thing, which is why neither
// tail needs a version.
bool read_class(
    const LoadedPackage& package,
    const RecordView& record,
    ClassStats& stats
) {
    Reader reader(package, record);
    std::uint8_t after = 0;
    if (!(reader.skip_string() &&
          reader.i16(stats.health) &&
          reader.i16(stats.strength) &&
          reader.i16(stats.defense) &&
          reader.i16(stats.resistance) &&
          reader.u8(stats.movement) &&
          reader.u8(stats.action_points) &&
          reader.u8(stats.speed) &&
          reader.u8(after) &&
          reader.skip_ids())) {
        return false;
    }
    if (!reader.finished() && !reader.u8(stats.crossings)) return false;
    if (!reader.finished() &&
        !(reader.i16(stats.skill) && reader.i16(stats.luck) &&
          reader.i16(stats.evasion) && reader.i16(stats.magic))) {
        return false;
    }
    stats.acts_after_attacking = after == 1U;
    return reader.finished() && stats.health > 0 &&
           bounded_stat(stats.strength) && bounded_stat(stats.defense) &&
           bounded_stat(stats.resistance) && stats.skill >= 0 &&
           stats.luck >= 0 && stats.evasion >= 0 && bounded_stat(stats.magic) &&
           stats.movement > 0 && stats.action_points > 0 && stats.speed > 0 &&
           after <= 1U;
}

// Reads the unit type's class, the weapons it carries, the items it carries,
// and its abilities in one pass. Every carried weapon is kept: the package
// length-prefixes the list, and a loader that took only the first of it would
// throw the rest away. The item list is kept for the same reason: the package
// carries it, and decoding it into a local nobody reads would leave a character
// holding a potion that nothing could drink.
bool read_unit_type(
    const LoadedPackage& package,
    const RecordView& record,
    std::uint64_t& class_id,
    std::vector<std::uint64_t>& weapons,
    std::vector<std::uint64_t>& items,
    std::vector<std::uint64_t>& abilities,
    std::uint64_t& drop_item_id,
    std::uint8_t& drop_chance
) {
    Reader reader(package, record);
    std::uint64_t faction_id = 0;
    if (!(reader.skip_string() &&
          reader.u64(class_id) &&
          reader.u64(faction_id) &&
          reader.ids(weapons) &&
          reader.ids(items) &&
          reader.ids(abilities))) {
        return false;
    }
    // Everything after the ability list is the growth block, appended when
    // characters learned to grow, and then the drop, appended when a defeated
    // character started leaving things behind. A record that ends here is a
    // unit type from a package written before either, and it means exactly what
    // the defaults mean: worth nothing to defeat, growing nothing, and leaving
    // nothing.
    //
    // The growth numbers are skipped rather than kept (nothing on a board
    // reads them, and `progression.hpp` decodes the same bytes for the
    // campaign layer), but the drop is a battle rule and is read here.
    //
    // Two growth lengths are accepted, because the block's chance list grew a
    // tail of its own when the stat line did, so the record's total length has
    // to be discriminated on both tails at once. Anything else is a record
    // claiming to carry a block and not carrying one.
    if (!reader.finished()) {
        const std::size_t left = reader.remaining();
        const bool shorter_line =
            left == unit_type_progression_size_before_richer_line ||
            left == unit_type_progression_size_before_richer_line +
                        unit_type_drop_size;
        if (!reader.skip(
                shorter_line ? unit_type_progression_size_before_richer_line
                             : unit_type_progression_size
            )) {
            return false;
        }
        if (!reader.finished() &&
            !(reader.u64(drop_item_id) && reader.u8(drop_chance))) {
            return false;
        }
    }
    // The pair is authored together or not at all (the compiler refuses the
    // halves), so a package carrying one of them is a package this build does
    // not understand rather than a unit type that half-drops. The chance is a
    // whole percentage for the same reason a weapon's accuracy is.
    // Faction is optional presentation metadata. A zero ID lets the player
    // draw the unit with its side's default colour.
    return reader.finished() && drop_chance <= 100U &&
           (drop_item_id == 0) == (drop_chance == 0);
}

// One weapon record, decoded into the definition the rules read. This is data
// selection with no arithmetic, so it can be reproduced elsewhere without
// duplicating a rule.
bool read_weapon(
    const LoadedPackage& package,
    std::uint64_t weapon_id,
    simulation::WeaponDefinition& weapon
) {
    const RecordView* record = package.find(SectionType::weapons, weapon_id);
    if (record == nullptr) return false;
    Reader reader(package, *record);
    weapon.id = weapon_id;
    if (!reader.skip_string() || !reader.u64(weapon.weapon_type) ||
        !reader.i16(weapon.power) ||
        !reader.u8(weapon.minimum_reach) || !reader.u8(weapon.maximum_reach)) {
        return false;
    }
    // Accuracy is the last byte a weapon record carries, and a record that
    // ends before it is a weapon from a package written when every attack
    // landed. That is exactly what a hundred encodes, so the absent byte and
    // the hundred byte mean the same thing and neither needs a version.
    if (!reader.finished() && !reader.u8(weapon.accuracy)) return false;
    return reader.finished() && bounded_stat(weapon.power) &&
           weapon.minimum_reach > 0 &&
           weapon.minimum_reach <= weapon.maximum_reach &&
           weapon.accuracy <= 100U;
}

// One item record, decoded into the definition the rules read. Data selection
// with no arithmetic, exactly as a weapon record is.
bool read_item(
    const LoadedPackage& package,
    std::uint64_t item_id,
    simulation::ItemDefinition& item
) {
    const RecordView* record = package.find(SectionType::items, item_id);
    if (record == nullptr) return false;
    Reader reader(package, *record);
    std::uint64_t type_id = 0;
    std::uint16_t stack_limit = 0;
    item.id = item_id;
    if (!reader.skip_string() || !reader.u64(type_id) ||
        !reader.u16(stack_limit)) {
        return false;
    }
    // The effect is the tail, and a record that ends before it is an item from
    // a package written when nothing could be spent. That is exactly what
    // `ItemKind::none` encodes, so the absent bytes and the zero byte mean the
    // same thing and neither needs a version. The kind is read as a byte and
    // then checked, rather than cast and trusted: an unknown kind is a package
    // this build does not understand, not an item that does nothing.
    if (!reader.finished()) {
        std::uint8_t kind = 0;
        if (!reader.u8(kind) || !reader.i16(item.power)) return false;
        if (kind != static_cast<std::uint8_t>(simulation::ItemKind::none) &&
            kind != static_cast<std::uint8_t>(simulation::ItemKind::restore)) {
            return false;
        }
        item.kind = static_cast<simulation::ItemKind>(kind);
    }
    const bool restores = item.kind == simulation::ItemKind::restore;
    return reader.finished() && stack_limit > 0 && bounded_stat(item.power) &&
           (restores ? item.power > 0 : item.power == 0);
}

// Decodes every item a unit carries into the encounter's registry, adding each
// identity once however many units carry it. There is no equivalent of the
// weapon in hand: a pack has no first entry the rules read.
bool read_carried_items(
    const LoadedPackage& package,
    const std::vector<std::uint64_t>& carried,
    std::vector<simulation::ItemDefinition>& registry,
    std::set<std::uint64_t>& registered
) {
    for (const std::uint64_t item_id : carried) {
        if (registered.find(item_id) != registered.end()) continue;
        simulation::ItemDefinition item;
        if (!read_item(package, item_id, item)) return false;
        registry.push_back(item);
        registered.insert(item_id);
    }
    return true;
}

// Decodes every weapon a unit carries into the encounter's registry, adding
// each identity once however many units carry it, and reports the reach and
// power of the first, the one in hand.
// One weapon-type record: the kinds this kind beats, and what beating them is
// worth. Data selection with no arithmetic, like `read_weapon` beside it.
//
// The tail is absent from every type that beats nothing, which is every weapon
// type in every package written before a triangle could be drawn, so a record
// that ends after its name is a kind with no advantage anywhere and decodes
// exactly as it always did.
bool read_weapon_type(
    const LoadedPackage& package,
    std::uint64_t type_id,
    simulation::WeaponTypeDefinition& type
) {
    const RecordView* record = package.find(SectionType::weapon_types, type_id);
    if (record == nullptr) return false;
    Reader reader(package, *record);
    type.id = type_id;
    if (!reader.skip_string()) return false;
    if (reader.finished()) return true;
    std::uint16_t beaten = 0;
    if (!reader.u16(beaten) || beaten == 0U) return false;
    type.strong_against.reserve(beaten);
    for (std::uint16_t index = 0; index < beaten; ++index) {
        std::uint64_t other = 0;
        // A kind that beats itself would be read once in each direction and
        // price every mirror match twice. Both analyzers and the compiler
        // refuse one; a package carrying one anyway is malformed.
        if (!reader.u64(other) || other == 0U || other == type_id) return false;
        type.strong_against.push_back(other);
    }
    return reader.i16(type.damage) && reader.u8(type.accuracy) &&
           reader.finished() && type.accuracy <= 100U;
}

bool read_carried_weapons(
    const LoadedPackage& package,
    const std::vector<std::uint64_t>& carried,
    std::vector<simulation::WeaponDefinition>& registry,
    std::set<std::uint64_t>& registered,
    EquippedWeapon& equipped
) {
    for (const std::uint64_t weapon_id : carried) {
        if (registered.find(weapon_id) == registered.end()) {
            simulation::WeaponDefinition weapon;
            if (!read_weapon(package, weapon_id, weapon)) return false;
            registry.push_back(weapon);
            registered.insert(weapon_id);
        }
    }
    if (carried.empty()) return true;
    const auto found = std::find_if(
        registry.begin(),
        registry.end(),
        [&carried](const simulation::WeaponDefinition& weapon) {
            return weapon.id == carried.front();
        }
    );
    if (found == registry.end()) return false;
    equipped.power = found->power;
    equipped.minimum_reach = found->minimum_reach;
    equipped.maximum_reach = found->maximum_reach;
    equipped.accuracy = found->accuracy;
    return true;
}

// The identities of a map's cells. Appended after them, in this order: what
// each cell asks of whoever stands in it and what it charges them.
//
// Both tails are optional and the reader tells them apart by what is left over:
// nothing, one byte per cell, or two. An absent passability list is an all-open
// board, which is what a package written before terrain had a meaning has
// always played as; an absent cost list is a board where every step costs one,
// which is what a package written before ground had a price has always played
// as. Neither is guessed at from the other.
bool read_map(
    const LoadedPackage& package,
    const RecordView& record,
    std::uint16_t& width,
    std::uint16_t& height,
    std::vector<std::uint64_t>& terrain,
    std::vector<simulation::Terrain>& passability,
    std::vector<std::uint8_t>& movement_cost
) {
    Reader reader(package, record);
    std::uint32_t terrain_count = 0;
    if (!reader.skip_string() || !reader.u16(width) || !reader.u16(height) ||
        !reader.u32(terrain_count) || width == 0 || height == 0 ||
        terrain_count !=
            static_cast<std::uint32_t>(width) *
                static_cast<std::uint32_t>(height) ||
        static_cast<std::size_t>(terrain_count) > reader.remaining() / 8U) {
        return false;
    }
    terrain.reserve(terrain_count);
    for (std::uint32_t index = 0; index < terrain_count; ++index) {
        std::uint64_t cell = 0;
        if (!reader.u64(cell)) return false;
        terrain.push_back(cell);
    }
    if (!reader.finished()) {
        const std::size_t tail = reader.remaining();
        if (tail != terrain_count && tail != 2U * terrain_count) return false;
        passability.reserve(terrain_count);
        for (std::uint32_t index = 0; index < terrain_count; ++index) {
            std::uint8_t asks = 0;
            if (!reader.u8(asks)) return false;
            switch (asks) {
                case 0U:
                    passability.push_back(simulation::Terrain::open);
                    break;
                case 1U:
                    passability.push_back(simulation::Terrain::water);
                    break;
                case 2U:
                    passability.push_back(simulation::Terrain::heights);
                    break;
                default:
                    // A cell asking something this engine does not know is a
                    // refusal, not a guess: guessing "open" would quietly
                    // publish a board whose rules are not the authored ones.
                    return false;
            }
        }
        if (tail == 2U * terrain_count) {
            movement_cost.reserve(terrain_count);
            for (std::uint32_t index = 0; index < terrain_count; ++index) {
                std::uint8_t charges = 0;
                if (!reader.u8(charges)) return false;
                // A cell charging nothing is refused on the same standard: it
                // is not free ground, it is a walk with no end, and guessing a
                // step for it would publish a board whose rules are not the
                // authored ones. The engine refuses one too; this refuses it
                // where the package is named.
                if (charges == 0U) return false;
                movement_cost.push_back(charges);
            }
        }
    }
    return reader.finished();
}

// Decodes an objective record. Targets are named by the placement's own source
// key identity, which the encounter section carries alongside each instance id.
bool read_objective(
    const LoadedPackage& package,
    std::uint64_t objective_id,
    simulation::ObjectiveDefinition& objective,
    std::uint64_t& target_source_key,
    EncounterLoadError& error
) {
    const RecordView* record =
        package.find(SectionType::objectives, objective_id);
    if (record == nullptr) {
        error = EncounterLoadError::missing_reference;
        return false;
    }
    Reader reader(package, *record);
    std::uint8_t kind = 0;
    std::uint8_t side = 0;
    if (!reader.skip_string() || !reader.u8(kind) || !reader.u8(side) ||
        !reader.u64(target_source_key)) {
        error = EncounterLoadError::malformed_payload;
        return false;
    }
    objective.id = objective_id;
    switch (kind) {
        case 1U:
            objective.kind = simulation::ObjectiveKind::defeat_all_opponents;
            break;
        case 2U:
            objective.kind = simulation::ObjectiveKind::defeat_target;
            break;
        case 3U:
            objective.kind = simulation::ObjectiveKind::protect_target;
            break;
        case 4U: {
            // The count, a tail written only for this kind. Every other kind's
            // record ends where it always ended, so `finished()` below is the
            // check it always was for them. This kind could not have been
            // written by any package that came before, so nothing old reaches
            // here.
            objective.kind = simulation::ObjectiveKind::survive_rounds;
            std::uint16_t rounds = 0;
            if (!reader.u16(rounds) || rounds == 0) {
                error = EncounterLoadError::malformed_payload;
                return false;
            }
            objective.round_count = rounds;
            break;
        }
        case 5U: {
            objective.kind = simulation::ObjectiveKind::reach_tiles;
            std::uint8_t count = 0;
            if (!reader.u8(count) || count == 0 || count > 16U) {
                error = EncounterLoadError::malformed_payload;
                return false;
            }
            for (std::uint8_t index = 0; index < count; ++index) {
                simulation::Position tile;
                if (!reader.i16(tile.x) || !reader.i16(tile.y) || tile.x < 0 || tile.y < 0) {
                    error = EncounterLoadError::malformed_payload;
                    return false;
                }
                objective.exit_tiles.push_back(tile);
            }
            break;
        }
        default:
            error = EncounterLoadError::unsupported_objective;
            return false;
    }
    if (!reader.finished()) {
        error = EncounterLoadError::malformed_payload;
        return false;
    }
    if (side != 1U && side != 2U) {
        error = EncounterLoadError::malformed_payload;
        return false;
    }
    objective.side = side == 1U ? simulation::Side::first
                                : simulation::Side::second;
    return true;
}

// Decodes the ability registry once per encounter load.
bool read_abilities(
    const LoadedPackage& package,
    std::vector<simulation::AbilityDefinition>& abilities
) {
    const auto* section = package.find(SectionType::abilities);
    if (section == nullptr) return true;
    for (const RecordView& record : section->records) {
        Reader reader(package, record);
        simulation::AbilityDefinition ability;
        std::uint8_t kind = 0;
        std::uint8_t damage_type = 0;
        std::uint8_t area = 0;
        if (!reader.skip_string() || !reader.u8(kind) ||
            !reader.u8(damage_type) || !reader.u8(area) ||
            !reader.i16(ability.power) || !reader.u8(ability.minimum_reach) ||
            !reader.u8(ability.maximum_reach) || !reader.u8(ability.radius)) {
            return false;
        }
        // Appended for the reason a weapon's is: a record that ends here is a
        // cast that always lands.
        if (!reader.finished() && !reader.u8(ability.accuracy)) return false;
        if (!reader.finished()) return false;
        if (kind != 1U && kind != 2U) return false;
        if (area < 1U || area > 3U) return false;
        if (ability.accuracy > 100U) return false;
        if (!bounded_stat(ability.power)) return false;
        ability.id = record.stable_id;
        ability.kind = kind == 2U ? simulation::AbilityKind::restore
                                  : simulation::AbilityKind::damage;
        ability.damage_type = damage_type == 2U
                                  ? simulation::DamageType::magical
                                  : simulation::DamageType::physical;
        ability.area = area == 3U   ? simulation::AreaShape::diamond
                       : area == 2U ? simulation::AreaShape::cross
                                    : simulation::AreaShape::single;
        abilities.push_back(ability);
    }
    return true;
}

}  // namespace

std::string_view error_name(EncounterLoadError error) noexcept {
    switch (error) {
        case EncounterLoadError::none: return "none";
        case EncounterLoadError::missing_section: return "missing_section";
        case EncounterLoadError::missing_record: return "missing_record";
        case EncounterLoadError::malformed_payload: return "malformed_payload";
        case EncounterLoadError::missing_reference: return "missing_reference";
        case EncounterLoadError::unsupported_objective:
            return "unsupported_objective";
        case EncounterLoadError::exceeds_target_budget:
            return "exceeds_target_budget";
    }
    return "unknown";
}

EncounterLoadResult load_encounter(
    const LoadedPackage& package,
    std::uint64_t encounter_id,
    const EncounterLoadOptions& options
) {
    auto fail = [](EncounterLoadError error) {
        EncounterLoadResult result;
        result.error = error;
        return result;
    };
    if (package.find(SectionType::encounters) == nullptr ||
        package.find(SectionType::maps) == nullptr ||
        package.find(SectionType::objectives) == nullptr ||
        package.find(SectionType::unit_types) == nullptr ||
        package.find(SectionType::classes) == nullptr) {
        return fail(EncounterLoadError::missing_section);
    }
    const RecordView* encounter =
        package.find(SectionType::encounters, encounter_id);
    if (encounter == nullptr) {
        return fail(EncounterLoadError::missing_record);
    }

    if(!validate_inventory_sections(package)) return fail(EncounterLoadError::malformed_payload);
    const auto* merchants = package.find(SectionType::battle_merchants);
    if ((merchants != nullptr) != ((package.required_features & package_format::feature_battle_merchants) != 0) ||
        (merchants != nullptr && (merchants->flags != package_format::section_flag_required ||
            merchants->records.empty() || std::any_of(merchants->records.begin(), merchants->records.end(),
                [&](const auto& record) { return package.find(SectionType::encounters, record.stable_id) == nullptr; })))) {
        return fail(EncounterLoadError::malformed_payload);
    }
    const auto* sight = package.find(SectionType::allied_sight);
    if ((sight != nullptr) != ((package.required_features & package_format::feature_allied_sight) != 0) ||
        (sight != nullptr && (sight->flags != package_format::section_flag_required || sight->records.empty() ||
            std::any_of(sight->records.begin(), sight->records.end(), [&](const auto& record) {
                Reader radius_reader(package, record);
                std::uint8_t radius{};
                return package.find(SectionType::encounters, record.stable_id) == nullptr ||
                    !radius_reader.u8(radius) || radius == 0U || !radius_reader.finished();
            })))) {
        return fail(EncounterLoadError::malformed_payload);
    }
    const auto carrying = inventory_mode(package,SectionType::encounter_inventory,encounter_id);
    Reader reader(package, *encounter);
    std::uint64_t map_id = 0;
    std::uint8_t encoded_order = 0;
    std::uint16_t objective_count = 0;
    if (!reader.skip_string() || !reader.u64(map_id) ||
        !reader.u8(encoded_order) || !reader.u16(objective_count) ||
        objective_count == 0 || encoded_order < 1U || encoded_order > 3U) {
        return fail(EncounterLoadError::malformed_payload);
    }
    // Objective targets are resolved after placements are read, because a
    // target names a placement source key rather than an instance.
    std::vector<simulation::ObjectiveDefinition> objectives;
    std::vector<std::uint64_t> objective_targets;
    for (std::uint16_t index = 0; index < objective_count; ++index) {
        std::uint64_t objective_id = 0;
        if (!reader.u64(objective_id)) {
            return fail(EncounterLoadError::malformed_payload);
        }
        EncounterLoadError error = EncounterLoadError::none;
        simulation::ObjectiveDefinition objective;
        std::uint64_t target_source_key = 0;
        if (!read_objective(
                package, objective_id, objective, target_source_key, error
            )) {
            return fail(error);
        }
        objectives.push_back(objective);
        objective_targets.push_back(target_source_key);
    }
    const RecordView* map = package.find(SectionType::maps, map_id);
    if (map == nullptr) {
        return fail(EncounterLoadError::missing_reference);
    }
    EncounterLoadResult result;
    result.map_id = map_id;
    if (!read_map(package, *map, result.definition.width,
                  result.definition.height, result.terrain,
                  result.definition.terrain,
                  result.definition.movement_cost)) {
        return fail(EncounterLoadError::malformed_payload);
    }
    if (const RecordView* outside =
            package.find(SectionType::map_surroundings, map_id)) {
        Reader outside_reader(package, *outside);
        std::uint8_t mode = 0;
        std::uint8_t depth = 0;
        std::uint8_t red = 0;
        std::uint8_t green = 0;
        std::uint8_t blue = 0;
        std::uint32_t count = 0;
        if (!outside_reader.u8(mode) || !outside_reader.u8(depth) ||
            !outside_reader.u8(red) || !outside_reader.u8(green) ||
            !outside_reader.u8(blue) || !outside_reader.u32(count) ||
            mode < 1U || mode > 5U ||
            static_cast<std::size_t>(count) >
                outside_reader.remaining() / 8U) {
            return fail(EncounterLoadError::malformed_payload);
        }
        const std::uint64_t outer_width =
            static_cast<std::uint64_t>(result.definition.width) + 2U * depth;
        const std::uint64_t outer_height =
            static_cast<std::uint64_t>(result.definition.height) + 2U * depth;
        const std::uint64_t expected =
            outer_width * outer_height -
            static_cast<std::uint64_t>(result.definition.width) *
                result.definition.height;
        const bool shape_is_valid =
            mode == 1U ? (depth == 0U && count == 0U)
            : mode == 2U ? (depth >= 1U && depth <= 8U && count == 0U)
            : mode == 3U || mode == 4U || mode == 5U
                ? (depth >= 1U && depth <= 8U && count == expected)
                : false;
        if (!shape_is_valid) {
            return fail(EncounterLoadError::malformed_payload);
        }
        result.surroundings.mode =
            static_cast<MapSurroundingMode>(mode);
        result.surroundings.depth = depth;
        result.surroundings.colour =
            (static_cast<std::uint32_t>(red) << 16U) |
            (static_cast<std::uint32_t>(green) << 8U) |
            static_cast<std::uint32_t>(blue);
        result.surroundings.terrain.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            std::uint64_t terrain_id = 0;
            if (!outside_reader.u64(terrain_id) || terrain_id == 0) {
                return fail(EncounterLoadError::malformed_payload);
            }
            result.surroundings.terrain.push_back(terrain_id);
        }
        if (!outside_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    if (const RecordView* visibility =
            package.find(SectionType::map_visual_visibility, map_id)) {
        Reader visibility_reader(package, *visibility);
        std::uint8_t radius = 0;
        std::uint32_t count = 0;
        if (!visibility_reader.u8(radius) ||
            !visibility_reader.u32(count) || radius > 8U || count == 0U ||
            static_cast<std::size_t>(count) >
                visibility_reader.remaining() / 4U) {
            return fail(EncounterLoadError::malformed_payload);
        }
        const std::uint64_t cell_count =
            static_cast<std::uint64_t>(result.definition.width) *
            result.definition.height;
        std::set<std::uint32_t> seen;
        result.visual_visibility.reveal_radius = radius;
        result.visual_visibility.hidden_cells.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            std::uint32_t cell = 0;
            if (!visibility_reader.u32(cell) || cell >= cell_count ||
                !seen.insert(cell).second) {
                return fail(EncounterLoadError::malformed_payload);
            }
            result.visual_visibility.hidden_cells.push_back(cell);
        }
        if (!visibility_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    if (!read_abilities(package, result.definition.abilities)) {
        return fail(EncounterLoadError::malformed_payload);
    }
    result.definition.starting_stat_seed = encounter_id;
    if (const auto* record = package.find(SectionType::role_matchups, package_format::role_matchups_record_id)) {
        Reader values(package, *record);
        std::uint16_t damage = 0, count = 0;
        auto& matchups = result.definition.role_matchups;
        if (!values.u16(damage) || damage == 0 || damage > core::RoleMatchups::maximum_damage ||
            !values.u16(count) || count == 0 || count > core::RoleMatchups::maximum_pairs) {
            return fail(EncounterLoadError::malformed_payload);
        }
        matchups.damage = static_cast<std::int16_t>(damage);
        matchups.pairs.resize(count);
        for (auto& pair : matchups.pairs) {
            if (!values.u64(pair.strong) || !values.u64(pair.weak) ||
                !package.find(SectionType::unit_types, pair.strong) ||
                !package.find(SectionType::unit_types, pair.weak)) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        if (!values.finished() || !matchups.valid()) return fail(EncounterLoadError::malformed_payload);
    }
    core::EnemyLevels default_enemy_levels;
    std::map<std::uint64_t, core::EnemyLevels> enemy_levels;
    if (const auto* levels = package.find(SectionType::enemy_levels, encounter_id)) {
        Reader values(package, *levels);
        std::uint16_t count = 0;
        if (!values.u8(default_enemy_levels.level) ||
            !values.u8(default_enemy_levels.two_player_level) ||
            !default_enemy_levels.valid() || !values.u16(count) ||
            (count == 0 && !default_enemy_levels.specified()) ||
            count > values.remaining() / 10U) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t placement_id = 0;
            core::EnemyLevels override_levels;
            if (!values.u64(placement_id) || placement_id == 0 ||
                !values.u8(override_levels.level) ||
                !values.u8(override_levels.two_player_level) ||
                !override_levels.valid() || !override_levels.specified() ||
                !enemy_levels.emplace(placement_id, override_levels).second) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        if (!values.finished()) return fail(EncounterLoadError::malformed_payload);
    }
    // Sparse placement minima live outside the encounter record so an
    // unscaled encounter retains its historical bytes. The section is
    // required when present: silently ignoring it would field the co-op extras
    // in a one-player battle.
    std::map<std::uint64_t, std::uint8_t> minimum_players;
    if (const RecordView* scaling =
            package.find(SectionType::placement_scaling, encounter_id)) {
        Reader scaling_reader(package, *scaling);
        std::uint16_t scaling_count = 0;
        if (!scaling_reader.u16(scaling_count) || scaling_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < scaling_count; ++index) {
            std::uint64_t placement_id = 0;
            std::uint8_t minimum = 0;
            if (!scaling_reader.u64(placement_id) ||
                !scaling_reader.u8(minimum) || placement_id == 0 ||
                minimum != 2U ||
                !minimum_players.emplace(placement_id, minimum).second) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        if (!scaling_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    // Sparse ownership is the co-op counterpart to sparse scaling. Only
    // player-two allies are recorded; player one is the historical default.
    // Unconditional ownership becomes one complete army in solo by
    // normalising to player one below. A scaled player-two placement is the
    // other supported shape: it is filtered out of solo instead.
    std::map<std::uint64_t, std::uint8_t> placement_players;
    if (const RecordView* ownership =
            package.find(SectionType::placement_players, encounter_id)) {
        Reader ownership_reader(package, *ownership);
        std::uint16_t ownership_count = 0;
        if (!ownership_reader.u16(ownership_count) || ownership_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < ownership_count; ++index) {
            std::uint64_t placement_id = 0;
            std::uint8_t player = 0;
            if (!ownership_reader.u64(placement_id) ||
                !ownership_reader.u8(player) || placement_id == 0 ||
                player != 2U ||
                !placement_players.emplace(placement_id, player).second) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        if (!ownership_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    // A placement may keep its identity and use a different opening coordinate
    // when the second army is present. This sparse required section is applied
    // before scaling, so even a co-op-only ally has exactly one authored
    // placement rather than a duplicate roster identity.
    std::map<std::uint64_t, simulation::Position> two_player_positions;
    if (const RecordView* positions = package.find(
            SectionType::placement_two_player_positions, encounter_id
        )) {
        Reader position_reader(package, *positions);
        std::uint16_t position_count = 0;
        if (!position_reader.u16(position_count) || position_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < position_count; ++index) {
            std::uint64_t placement_id = 0;
            std::int16_t x = 0;
            std::int16_t y = 0;
            if (!position_reader.u64(placement_id) ||
                !position_reader.i16(x) || !position_reader.i16(y) ||
                placement_id == 0 ||
                !two_player_positions.emplace(
                    placement_id, simulation::Position{x, y}
                ).second) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        if (!position_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    const std::uint8_t local_players =
        options.local_players == 0 ? 1U : options.local_players;
    std::map<std::uint64_t, std::uint64_t> placement_instances;
    std::set<std::uint64_t> scaled_placements_seen;
    std::set<std::uint64_t> owned_placements_seen;
    std::set<std::uint64_t> two_player_positions_seen;
    std::set<std::uint64_t> excluded_placements;

    std::uint16_t placement_count = 0;
    if (!reader.u16(placement_count) || placement_count == 0 ||
        static_cast<std::size_t>(placement_count) >
            reader.remaining() / placement_minimum_size) {
        return fail(EncounterLoadError::malformed_payload);
    }
    result.definition.units.reserve(placement_count);
    std::set<std::uint64_t> placement_ids;
    std::set<std::uint64_t> registered_weapons;
    std::set<std::uint64_t> registered_items;
    for (std::uint16_t index = 0; index < placement_count; ++index) {
        std::uint64_t instance_id = 0;
        std::uint64_t source_key_id = 0;
        std::uint64_t unit_type_id = 0;
        std::uint8_t encoded_side = 0;
        std::int16_t x = 0;
        std::int16_t y = 0;
        std::uint8_t encoded_behavior = 0;
        std::uint16_t patrol_count = 0;
        if (!reader.u64(instance_id) || !reader.u64(source_key_id) ||
            !reader.u64(unit_type_id) ||
            !reader.u8(encoded_side) || !reader.i16(x) || !reader.i16(y) ||
            !reader.u8(encoded_behavior) || !reader.u16(patrol_count) ||
            instance_id == 0 || !placement_ids.insert(instance_id).second ||
            (encoded_side != 1U && encoded_side != 2U) ||
            encoded_behavior < 1U || encoded_behavior > 3U) {
            return fail(EncounterLoadError::malformed_payload);
        }
        UnitBehaviorBinding binding;
        binding.unit_id = instance_id;
        binding.behavior = encoded_behavior == 3U ? tactics::Behavior::pursue
                           : encoded_behavior == 2U ? tactics::Behavior::patrol
                                                    : tactics::Behavior::hold;
        for (std::uint16_t point = 0; point < patrol_count; ++point) {
            std::int16_t px = 0;
            std::int16_t py = 0;
            if (!reader.i16(px) || !reader.i16(py)) {
                return fail(EncounterLoadError::malformed_payload);
            }
            binding.patrol.push_back({px, py});
        }
        const auto two_position = two_player_positions.find(instance_id);
        if (two_position != two_player_positions.end()) {
            two_player_positions_seen.insert(instance_id);
            if (local_players > 1U) {
                x = two_position->second.x;
                y = two_position->second.y;
            }
        }
        const RecordView* unit_type =
            package.find(SectionType::unit_types, unit_type_id);
        if (unit_type == nullptr) {
            return fail(EncounterLoadError::missing_reference);
        }
        std::uint64_t class_id = 0;
        std::vector<std::uint64_t> weapons;
        std::vector<std::uint64_t> items;
        std::vector<std::uint64_t> abilities;
        std::uint64_t drop_item_id = 0;
        std::uint8_t drop_chance = 0;
        if (!read_unit_type(
                package, *unit_type, class_id, weapons, items, abilities,
                drop_item_id, drop_chance
            )) {
            return fail(EncounterLoadError::malformed_payload);
        }
        EquippedWeapon weapon;
        if (!read_carried_weapons(
                package, weapons, result.definition.weapons,
                registered_weapons, weapon
            )) {
            return fail(EncounterLoadError::malformed_payload);
        }
        if (!read_carried_items(
                package, items, result.definition.items, registered_items
            )) {
            return fail(EncounterLoadError::malformed_payload);
        }
        const RecordView* unit_class =
            package.find(SectionType::classes, class_id);
        if (unit_class == nullptr) {
            return fail(EncounterLoadError::missing_reference);
        }
        ClassStats stats;
        if (!read_class(package, *unit_class, stats)) {
            return fail(EncounterLoadError::malformed_payload);
        }
        const auto level_override = enemy_levels.find(instance_id);
        core::EnemyLevels placement_levels;
        if (level_override != enemy_levels.end()) {
            if (encoded_side != 2U) return fail(EncounterLoadError::malformed_payload);
            placement_levels = level_override->second;
            enemy_levels.erase(level_override);
        }
        core::RoleStartingStats starting_stats{};
        if (encoded_side == 2U) {
            const auto level = core::effective_enemy_level(
                default_enemy_levels, placement_levels, local_players > 1U
            );
            if (level > 1U) {
                const auto progression = load_unit_progression(package, unit_type_id);
                if (!progression) return fail(EncounterLoadError::malformed_payload);
                project_enemy_stats(stats, progression.progression, level);
                if (!load_role_starting_stats(package, unit_type_id, starting_stats)) {
                    return fail(EncounterLoadError::malformed_payload);
                }
            }
        }
        const auto scaling = minimum_players.find(instance_id);
        const bool scaled = scaling != minimum_players.end();
        const auto ownership = placement_players.find(instance_id);
        if (scaled) {
            scaled_placements_seen.insert(instance_id);
            const bool conditional_opponent = encoded_side == 2U;
            const bool conditional_player_two =
                encoded_side == 1U && ownership != placement_players.end() &&
                ownership->second == 2U;
            if (!conditional_opponent && !conditional_player_two) {
                return fail(EncounterLoadError::malformed_payload);
            }
            if (local_players < scaling->second) {
                if (ownership != placement_players.end()) {
                    owned_placements_seen.insert(instance_id);
                }
                excluded_placements.insert(instance_id);
                continue;
            }
        }
        if (ownership != placement_players.end()) {
            owned_placements_seen.insert(instance_id);
            if (encoded_side != 1U) {
                return fail(EncounterLoadError::malformed_payload);
            }
        }
        result.behaviors.push_back(std::move(binding));
        placement_instances.emplace(source_key_id, instance_id);
        result.placements.push_back({instance_id, source_key_id});
        result.definition.units.push_back(
            {
                instance_id,
                unit_type_id,
                encoded_side == 1U
                    ? simulation::Side::first
                    : simulation::Side::second,
                {x, y},
                stats.health,
                stats.strength,
                weapon.power,
                stats.defense,
                stats.resistance,
                stats.skill,
                stats.luck,
                stats.evasion,
                stats.magic,
                stats.movement,
                stats.action_points,
                stats.speed,
                stats.acts_after_attacking,
                weapon.minimum_reach,
                weapon.maximum_reach,
                abilities,
                weapons,
                stats.crossings,
                weapon.accuracy,
                // One of each, which is what a unit type's authored list says.
                // The counts are left to `create_encounter` to fill in, so
                // there is one place that decides what an unstated count means.
                items,
                {},
                // What this character's type leaves behind, and how often. The
                // identity is carried through unresolved: the board never reads
                // what the thing does, so it is not registered among the items
                // the encounter defines.
                drop_item_id,
                drop_chance
            }
        );
        auto& loaded_unit = result.definition.units.back();
        if (result.behaviors.back().behavior == tactics::Behavior::patrol) {
            loaded_unit.patrol_route = result.behaviors.back().patrol;
        }
        if (starting_stats.vary_enemies) loaded_unit.enemy_stat_ranges = starting_stats.ranges;
        const auto inventory = unit_inventory_rules(package,unit_type_id);
        loaded_unit.drop_gold = inventory.drop_gold;
        loaded_unit.drop_weapon_id = inventory.drop_weapon_id;
        loaded_unit.drop_weapon_chance = inventory.drop_weapon_chance;
        if(carrying==simulation::InventoryMode::carried){
            loaded_unit.carry_capacity=inventory.carry_capacity;
            loaded_unit.states_carry_capacity=inventory.states_carry_capacity;
            loaded_unit.weapon_affinities=inventory.weapon_affinities;
            loaded_unit.states_weapon_affinities=inventory.states_weapon_affinities;
            for(const auto id:weapons){
                if(simulation::add_carried(loaded_unit.carried_inventory,
                    {core::ContentCategory::weapon,id,1},false,0)!=simulation::InventoryError::none)
                    return fail(EncounterLoadError::malformed_payload);
            }
            for(const auto id:items){
                if(simulation::add_carried(loaded_unit.carried_inventory,
                    {core::ContentCategory::item,id,1},false,0)!=simulation::InventoryError::none)
                    return fail(EncounterLoadError::malformed_payload);
            }
            EquippedWeapon unused;
            if(loaded_unit.drop_weapon_id && !read_carried_weapons(package,{loaded_unit.drop_weapon_id},
                result.definition.weapons,registered_weapons,unused))
                return fail(EncounterLoadError::malformed_payload);
            if(loaded_unit.drop_item_id && !read_carried_items(package,{loaded_unit.drop_item_id},
                result.definition.items,registered_items))
                return fail(EncounterLoadError::malformed_payload);
        }
        result.definition.units.back().local_player =
            encoded_side == 1U
                ? (local_players > 1U && ownership != placement_players.end()
                       ? ownership->second
                       : 1U)
                : 0U;
    }
    if (!enemy_levels.empty() ||
        scaled_placements_seen.size() != minimum_players.size()) {
        return fail(EncounterLoadError::missing_reference);
    }
    if (owned_placements_seen.size() != placement_players.size()) {
        return fail(EncounterLoadError::missing_reference);
    }
    if (two_player_positions_seen.size() != two_player_positions.size()) {
        return fail(EncounterLoadError::missing_reference);
    }
    for (std::size_t index = 0; index < objectives.size(); ++index) {
        const bool needs_target =
            objectives[index].kind ==
                simulation::ObjectiveKind::defeat_target ||
            objectives[index].kind ==
                simulation::ObjectiveKind::protect_target ||
            objectives[index].kind == simulation::ObjectiveKind::reach_tiles;
        if (!needs_target) continue;
        const auto found = placement_instances.find(objective_targets[index]);
        if (found == placement_instances.end()) {
            return fail(EncounterLoadError::missing_reference);
        }
        objectives[index].target_unit_id = found->second;
    }
    result.definition.objectives = std::move(objectives);
    result.definition.inventory_mode=carrying;
    if (const auto* hidden = package.find(SectionType::hidden_items, encounter_id)) {
        Reader hidden_reader(package, *hidden);
        std::uint16_t count = 0;
        if (!hidden_reader.u16(count) || count == 0 || count > core::maximum_hidden_items) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < count; ++index) {
            core::HiddenItem discovery;
            std::uint8_t weapon = 0;
            std::uint8_t glint = 0;
            if (!hidden_reader.u64(discovery.flag) || !hidden_reader.u64(discovery.item) ||
                !hidden_reader.i16(discovery.x) || !hidden_reader.i16(discovery.y) ||
                !hidden_reader.u8(weapon) || !hidden_reader.u8(glint) || weapon > 1 || glint > 1) {
                return fail(EncounterLoadError::malformed_payload);
            }
            discovery.weapon = weapon != 0;
            discovery.glint = glint != 0;
            EquippedWeapon unused;
            const bool registered = discovery.weapon
                ? read_carried_weapons(package, {discovery.item}, result.definition.weapons, registered_weapons, unused)
                : read_carried_items(package, {discovery.item}, result.definition.items, registered_items);
            if (!registered) return fail(EncounterLoadError::missing_reference);
            result.definition.hidden_items.push_back(discovery);
        }
        if (!hidden_reader.finished()) return fail(EncounterLoadError::malformed_payload);
    }
    if (const auto* entry_areas = package.find(SectionType::entry_areas, encounter_id)) {
        Reader reader(package, *entry_areas);
        std::uint16_t count = 0;
        if (!reader.u16(count) || count == 0 || count > 32U) return fail(EncounterLoadError::malformed_payload);
        for (std::uint16_t index = 0; index < count; ++index) {
            simulation::EntryArea area;
            std::uint8_t tiles = 0;
            std::uint16_t arrivals = 0;
            if (!reader.u64(area.id) || !reader.u64(area.dialogue_id) || !reader.u8(tiles) ||
                area.id == 0 || tiles == 0 || tiles > 16U) return fail(EncounterLoadError::malformed_payload);
            if (area.dialogue_id != 0 && package.find(SectionType::dialogue, area.dialogue_id) == nullptr) {
                return fail(EncounterLoadError::missing_reference);
            }
            for (std::uint8_t tile = 0; tile < tiles; ++tile) {
                simulation::Position cell;
                if (!reader.i16(cell.x) || !reader.i16(cell.y)) return fail(EncounterLoadError::malformed_payload);
                area.tiles.push_back(cell);
            }
            if (!reader.u16(arrivals) || arrivals > 32U || (arrivals == 0 && area.dialogue_id == 0)) {
                return fail(EncounterLoadError::malformed_payload);
            }
            for (std::uint16_t arrival = 0; arrival < arrivals; ++arrival) {
                std::uint64_t id = 0;
                if (!reader.u64(id) || id == 0) return fail(EncounterLoadError::malformed_payload);
                if (excluded_placements.count(id) != 0) continue;
                if (std::none_of(result.definition.units.begin(), result.definition.units.end(),
                    [id](const simulation::UnitDefinition& unit) { return unit.id == id; })) {
                    return fail(EncounterLoadError::missing_reference);
                }
                area.arrivals.push_back(id);
            }
            if (area.dialogue_id != 0) {
                result.moments.push_back({area.id, MomentTrigger::area_entered, 0, area.dialogue_id});
            }
            if (area.dialogue_id != 0 || !area.arrivals.empty()) {
                result.definition.entry_areas.push_back(std::move(area));
            }
        }
        if (!reader.finished()) return fail(EncounterLoadError::malformed_payload);
    }
    result.definition.turn_order =
        encoded_order == 3U ? simulation::TurnOrder::initiative
        : encoded_order == 2U ? simulation::TurnOrder::side_blocks
                              : simulation::TurnOrder::alternating;

    // Who can be talked to on this board, out of the talks section rather than
    // out of this record. A package where nobody is talkable has no such
    // section, so the lookup simply finds nothing and every unit keeps the zero
    // it was decoded with: the same board, decoded by the same code, as before
    // the gesture existed.
    if (const RecordView* talks = package.find(SectionType::talks, encounter_id)) {
        Reader talk_reader(package, *talks);
        std::uint16_t talk_count = 0;
        if (!talk_reader.u16(talk_count) || talk_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < talk_count; ++index) {
            std::uint64_t placement_id = 0;
            std::uint64_t flag_id = 0;
            if (!talk_reader.u64(placement_id) || !talk_reader.u64(flag_id) ||
                placement_id == 0 || flag_id == 0) {
                return fail(EncounterLoadError::malformed_payload);
            }
            // A mark naming a placement this board does not field is a package
            // that disagrees with itself, and saying so beats placing a
            // character nobody can talk to on a board that says they can.
            const auto found = std::find_if(
                result.definition.units.begin(),
                result.definition.units.end(),
                [placement_id](const simulation::UnitDefinition& unit) {
                    return unit.id == placement_id;
                }
            );
            if (found == result.definition.units.end()) {
                if (excluded_placements.count(placement_id) != 0) continue;
                return fail(EncounterLoadError::missing_reference);
            }
            found->talk_record_id = flag_id;
        }
        if (!talk_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }
    for (const auto& unit : result.definition.units) {
        if (package.find(SectionType::map_conversations, unit.id) == nullptr) continue;
        const auto offer = load_map_conversation(package, unit.id);
        if (offer.questions.empty() || unit.talk_record_id == 0 ||
            offer.result_flag == unit.talk_record_id) {
            return fail(EncounterLoadError::malformed_payload);
        }
        simulation::TalkReply reply;
        reply.target = unit.id;
        reply.flag = offer.result_flag;
        for (const auto& question : offer.questions) {
            for (const auto& answer : question.answers) {
                if (answer.next == 0) reply.answers.push_back(answer.result);
            }
        }
        result.definition.talk_replies.push_back(std::move(reply));
    }

    // What is said while this battle is on, out of the moments section. Optional
    // where talks and arrivals are required: a runtime that cannot read this
    // plays the same battle in silence, so a package holding none simply has no
    // such section and every encounter keeps the empty list it decoded with.
    const SectionView* moment_section = package.find(SectionType::moments);
    if (const RecordView* moments = package.find(SectionType::moments, encounter_id)) {
        Reader moment_reader(package, *moments);
        const bool carries_minimum_players =
            moment_section != nullptr && moment_section->schema_minor >= 1U;
        std::uint16_t moment_count = 0;
        if (!moment_reader.u16(moment_count) || moment_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < moment_count; ++index) {
            std::uint64_t moment_id = 0;
            std::uint8_t trigger = 0;
            std::uint64_t placement_id = 0;
            std::uint64_t dialogue_id = 0;
            std::uint8_t minimum = 1;
            if (!moment_reader.u64(moment_id) || !moment_reader.u8(trigger) ||
                !moment_reader.u64(placement_id) ||
                !moment_reader.u64(dialogue_id) ||
                (carries_minimum_players && !moment_reader.u8(minimum)) ||
                minimum < 1U || minimum > 2U || moment_id == 0 ||
                dialogue_id == 0) {
                return fail(EncounterLoadError::malformed_payload);
            }
            if (trigger < static_cast<std::uint8_t>(MomentTrigger::stage_opens) ||
                trigger > static_cast<std::uint8_t>(MomentTrigger::character_falls)) {
                return fail(EncounterLoadError::malformed_payload);
            }
            const auto kind = static_cast<MomentTrigger>(trigger);
            if (local_players < minimum) continue;
            // A moment about somebody has to be about somebody this board
            // fields, on the terms a talk mark is held to: naming a placement
            // the board does not have is a package disagreeing with itself, and
            // saying so beats staying silent at the moment the words were due.
            if (kind == MomentTrigger::stage_opens) {
                if (placement_id != 0) {
                    return fail(EncounterLoadError::malformed_payload);
                }
            } else {
                if (placement_id == 0) {
                    return fail(EncounterLoadError::malformed_payload);
                }
                const auto stands = std::find_if(
                    result.definition.units.begin(),
                    result.definition.units.end(),
                    [placement_id](const simulation::UnitDefinition& unit) {
                        return unit.id == placement_id;
                    }
                );
                if (stands == result.definition.units.end()) {
                    if (excluded_placements.count(placement_id) != 0) {
                        continue;
                    }
                    return fail(EncounterLoadError::missing_reference);
                }
            }
            result.moments.push_back(
                EncounterMoment{moment_id, kind, placement_id, dialogue_id}
            );
        }
        if (!moment_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }

    // When a placement comes in, out of the arrivals section rather than out of
    // this record, for the reason the talks section is read this way. A package
    // no encounter of which authors a wave has no such section, so the lookup
    // finds nothing and every character keeps the zeroes it was decoded with:
    // the same board, decoded by the same code, as before waves existed.
    if (const RecordView* arrivals =
            package.find(SectionType::arrivals, encounter_id)) {
        Reader arrival_reader(package, *arrivals);
        std::uint16_t arrival_count = 0;
        if (!arrival_reader.u16(arrival_count) || arrival_count == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < arrival_count; ++index) {
            std::uint64_t placement_id = 0;
            std::uint16_t round = 0;
            std::uint16_t every = 0;
            std::uint16_t times = 0;
            if (!arrival_reader.u64(placement_id) ||
                !arrival_reader.u16(round) || !arrival_reader.u16(every) ||
                !arrival_reader.u16(times) || placement_id == 0 || round < 2U ||
                (every == 0U) != (times == 0U)) {
                return fail(EncounterLoadError::malformed_payload);
            }
            const auto found = std::find_if(
                result.definition.units.begin(),
                result.definition.units.end(),
                [placement_id](const simulation::UnitDefinition& unit) {
                    return unit.id == placement_id;
                }
            );
            if (found == result.definition.units.end()) {
                if (excluded_placements.count(placement_id) != 0) continue;
                return fail(EncounterLoadError::missing_reference);
            }
            found->arrival_round = round;
            found->arrival_every = every;
            found->arrival_times = times;
        }
        if (!arrival_reader.finished()) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }

    // The deployment region, a tail. A record that ends here is an encounter
    // from a package written before troops could be arranged, or one that
    // authors no region: the same bytes and the same meaning, which is what
    // makes such a board play exactly as it played.
    if (!reader.finished()) {
        std::uint64_t zone_id = 0;
        std::uint16_t tile_count = 0;
        if (!reader.u64(zone_id) || !reader.u16(tile_count) || zone_id == 0 ||
            static_cast<std::size_t>(tile_count) >
                reader.remaining() / deployment_tile_size) {
            return fail(EncounterLoadError::malformed_payload);
        }
        result.definition.deployment_tiles.reserve(tile_count);
        for (std::uint16_t index = 0; index < tile_count; ++index) {
            std::int16_t x = 0;
            std::int16_t y = 0;
            if (!reader.i16(x) || !reader.i16(y)) {
                return fail(EncounterLoadError::malformed_payload);
            }
            result.definition.deployment_tiles.push_back({x, y});
        }
        // How many of a company may take this field, a further tail inside the
        // deployment's own. A record that ends with the tiles is an encounter
        // with a region and no cap: every encounter written before caps
        // existed, and every one that authors none. The two are the same
        // bytes and the same meaning.
        if (!reader.finished()) {
            std::uint16_t capacity = 0;
            if (!reader.u16(capacity) || capacity == 0) {
                return fail(EncounterLoadError::malformed_payload);
            }
            result.deployment_capacity = capacity;
        }
        // A deployment states at least one of the two things it can state. No
        // tiles and no capacity is a tail that says nothing, and it was
        // malformed before this capacity existed for exactly the same reason.
        if (tile_count == 0 && result.deployment_capacity == 0) {
            return fail(EncounterLoadError::malformed_payload);
        }
        result.deployment_zone_id = zone_id;
    }

    if (!reader.finished()) {
        return fail(EncounterLoadError::malformed_payload);
    }

    if (const auto* record = package.find(SectionType::battle_merchants, encounter_id)) {
        Reader merchant_reader(package, *record);
        core::BattleMerchant merchant;
        if (carrying != simulation::InventoryMode::carried || !merchant_reader.u64(merchant.offer_id) ||
            !merchant_reader.u64(merchant.item_id) || !merchant_reader.i16(merchant.x) ||
            !merchant_reader.i16(merchant.y) || !merchant_reader.u16(merchant.price) ||
            !merchant_reader.u16(merchant.stock) || !merchant_reader.finished() ||
            !core::valid_battle_merchant(merchant, result.definition.width, result.definition.height)) {
            return fail(EncounterLoadError::malformed_payload);
        }
        const simulation::Position position{merchant.x, merchant.y};
        if (std::any_of(result.definition.units.begin(), result.definition.units.end(),
                        [&](const auto& unit) { return unit.position == position; }) ||
            std::find(result.definition.deployment_tiles.begin(), result.definition.deployment_tiles.end(), position) !=
                result.definition.deployment_tiles.end()) {
            return fail(EncounterLoadError::malformed_payload);
        }
        if (!read_carried_items(package, {merchant.item_id}, result.definition.items, registered_items)) {
            return fail(EncounterLoadError::missing_reference);
        }
        result.definition.battle_merchant = merchant;
    }
    if (const auto* record = package.find(SectionType::allied_sight, encounter_id)) {
        Reader radius_reader(package, *record);
        if (!radius_reader.u8(result.definition.allied_sight_radius) ||
            result.deployment_capacity != 0U || !simulation::valid_allied_sight_rules(result.definition)) {
            return fail(EncounterLoadError::malformed_payload);
        }
    }

    // The kinds of every weapon this board can produce, and what one kind
    // beating another is worth. Read last, because the set of kinds is not
    // known until every carried weapon has been: a board resolves the kinds
    // that are actually on it and nothing else, which is the same economy the
    // weapon and item registries above are built on.
    //
    // A board on which no weapon names a kind loads no kinds at all and is the
    // board it always was.
    std::set<std::uint64_t> kinds;
    for (const simulation::WeaponDefinition& weapon :
         result.definition.weapons) {
        if (weapon.weapon_type != 0U) kinds.insert(weapon.weapon_type);
    }
    for (const std::uint64_t kind : kinds) {
        simulation::WeaponTypeDefinition type;
        if (!read_weapon_type(package, kind, type)) {
            return fail(EncounterLoadError::malformed_payload);
        }
        // A kind that beats nothing is not carried: the table is consulted by
        // identity on every blow, and a row that can never answer is a row
        // every blow walks past.
        if (!type.strong_against.empty()) {
            result.definition.weapon_types.push_back(type);
        }
    }

    // And what playing this board will cost the machine that opened the
    // package, which is the last thing asked and the only one that is about the
    // target rather than about the bytes.
    //
    // **Counted after the waves are expanded, not before.** A board of ten
    // placements can be a board of two hundred characters, because a recurrence
    // turns one authored line into as many as `maximum_arrivals` of them, and a
    // budget that counted the authored lines would wave through exactly the
    // content it exists to refuse. `simulation::expand_arrivals` is the rules'
    // own answer to "who does this board actually field", asked here rather
    // than restated, so the number this is held to is the number
    // `create_encounter` is about to build.
    if (package.maximum_units_per_encounter != 0U) {
        std::vector<simulation::UnitDefinition> fielded;
        if (!simulation::expand_arrivals(result.definition.units, fielded)) {
            // A malformed wave. `create_encounter` refuses it by name a moment
            // later, and the budget has nothing to say about a board that is
            // not going to open; leaving it to the rules keeps one refusal for
            // one fact.
            return result;
        }
        if (fielded.size() > package.maximum_units_per_encounter) {
            return fail(EncounterLoadError::exceeds_target_budget);
        }
    }
    return result;
}

bool load_weapon_definition(
    const LoadedPackage& package, std::uint64_t weapon_id,
    simulation::WeaponDefinition& weapon
) { return read_weapon(package, weapon_id, weapon); }

bool resolve_equipment_library(
    const LoadedPackage& package, simulation::EncounterDefinition& definition
) {
    std::vector<std::uint64_t> weapon_ids, item_ids;
    if (const auto* section = package.find(SectionType::weapons)) {
        for (const auto& record : section->records) weapon_ids.push_back(record.stable_id);
    }
    if (const auto* section = package.find(SectionType::items)) {
        for (const auto& record : section->records) item_ids.push_back(record.stable_id);
    }
    std::set<std::uint64_t> weapons, items;
    for (const auto& weapon : definition.weapons) weapons.insert(weapon.id);
    for (const auto& item : definition.items) items.insert(item.id);
    EquippedWeapon equipped;
    if (!read_carried_weapons(package, weapon_ids, definition.weapons, weapons, equipped) ||
        !read_carried_items(package, item_ids, definition.items, items)) return false;
    return resolve_carried_equipment(package, definition);
}

bool resolve_carried_equipment(
    const LoadedPackage& package, simulation::EncounterDefinition& definition
) {
    std::set<std::uint64_t> weapons, items, kinds;
    for (const auto& weapon : definition.weapons) weapons.insert(weapon.id);
    for (const auto& item : definition.items) items.insert(item.id);
    for (const auto& kind : definition.weapon_types) kinds.insert(kind.id);
    for (const auto& unit : definition.units) {
        EquippedWeapon equipped;
        if (!read_carried_weapons(package, unit.weapon_ids, definition.weapons, weapons, equipped) ||
            !read_carried_items(package, unit.item_ids, definition.items, items)) return false;
    }
    for (const auto& weapon : definition.weapons) {
        if (weapon.weapon_type == 0U || !kinds.insert(weapon.weapon_type).second) continue;
        simulation::WeaponTypeDefinition type;
        if (!read_weapon_type(package, weapon.weapon_type, type)) return false;
        if (!type.strong_against.empty()) definition.weapon_types.push_back(std::move(type));
    }
    return true;
}

}  // namespace grandleon::package_runtime
