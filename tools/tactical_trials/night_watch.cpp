// SPDX-License-Identifier: MIT
#include <grandleon/simulation/encounter.hpp>
#include <grandleon/storage/filesystem_storage.hpp>

#include <algorithm>
#include <bitset>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sim = grandleon::simulation;
namespace storage = grandleon::storage;

namespace {

constexpr int width = 8;
constexpr int height = 6;
constexpr int radius = 2;
constexpr sim::Position wall{3, 2};
constexpr sim::UnitId scout = 1;
constexpr sim::UnitId partner = 2;
constexpr sim::UnitId guard = 3;
using CellMask = std::bitset<width * height>;
constexpr std::size_t mask_bytes = 6;
constexpr std::size_t command_bytes = 2;
constexpr std::size_t wait_code = width * height;
enum class Stage { courtyard, gate };
static_assert(CellMask{}.size() == mask_bytes * 8);

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

std::size_t cell(sim::Position position) {
    return static_cast<std::size_t>(position.y * width + position.x);
}

CellMask current_sight(const sim::EncounterSnapshot& snapshot) {
    const auto visible = sim::allied_sight(snapshot);
    check(visible.size() == width * height, "sight matches the fixture board");
    CellMask result;
    for (std::size_t index = 0; index < visible.size(); ++index) {
        if (visible[index]) result.set(index);
    }
    return result;
}

// A trial checkpoint starts with the exploration mask. Each accepted command
// adds an actor and either a destination cell or the wait sentinel.
std::vector<std::uint8_t> encode_checkpoint(
    const CellMask& explored, const std::vector<sim::Command>& journal
) {
    std::vector<std::uint8_t> bytes(mask_bytes);
    for (std::size_t index = 0; index < explored.size(); ++index) {
        if (explored.test(index)) bytes[index / 8] |= static_cast<std::uint8_t>(1U << (index % 8));
    }
    for (const auto& command : journal) {
        check(command.unit_id >= scout && command.unit_id <= guard, "record a fixture actor");
        check(command.type == sim::CommandType::move || command.type == sim::CommandType::wait ||
              (command.type == sim::CommandType::attack && command.target_id >= scout && command.target_id <= guard),
              "record only fixture moves, waits and named attacks");
        bytes.push_back(static_cast<std::uint8_t>(command.unit_id));
        std::size_t action = wait_code;
        if (command.type == sim::CommandType::move) action = cell(command.destination);
        if (command.type == sim::CommandType::attack) action += command.target_id;
        bytes.push_back(static_cast<std::uint8_t>(action));
    }
    return bytes;
}

struct SavedTrial {
    CellMask explored;
    std::vector<sim::Command> journal;
};

SavedTrial decode_checkpoint(const std::vector<std::uint8_t>& bytes) {
    check(bytes.size() >= mask_bytes && (bytes.size() - mask_bytes) % command_bytes == 0,
          "checkpoint must contain the entire mask and command records");
    SavedTrial saved;
    for (std::size_t index = 0; index < saved.explored.size(); ++index) {
        saved.explored.set(index, (bytes[index / 8] >> (index % 8)) & 1U);
    }
    for (std::size_t index = mask_bytes; index < bytes.size(); index += command_bytes) {
        const auto actor = bytes[index];
        const auto action = bytes[index + 1];
        check(actor >= scout && actor <= guard && action <= wait_code + guard,
              "checkpoint commands must use fixture actors, targets and cells");
        sim::Command command{sim::CommandType::wait, actor};
        if (action < wait_code) {
            command.type = sim::CommandType::move;
            command.destination = {static_cast<std::int16_t>(action % width),
                                   static_cast<std::int16_t>(action / width)};
        } else if (action > wait_code) {
            command.type = sim::CommandType::attack;
            command.target_id = action - wait_code;
        }
        saved.journal.push_back(command);
    }
    return saved;
}

struct PlayerView {
    CellMask current;
    CellMask explored;
    CellMask threat;
    std::vector<sim::UnitId> units;
    std::vector<sim::UnitId> initiative;
    std::optional<sim::Position> objective;
    std::optional<sim::AttackForecast> attack;
};

sim::EncounterSnapshot visible_roster(sim::EncounterSnapshot snapshot, const CellMask& sight) {
    std::erase_if(snapshot.units, [&](const auto& unit) {
        return !sim::on_board(unit) || !sight.test(cell(unit.position));
    });
    return snapshot;
}

PlayerView player_view(const sim::Encounter& encounter, CellMask explored, sim::UnitId attacker) {
    const auto snapshot = encounter.snapshot();
    PlayerView result;
    result.current = current_sight(snapshot);
    result.explored = explored | result.current;
    const auto visible = visible_roster(snapshot, result.current);
    for (const auto& unit : visible.units) {
        result.units.push_back(unit.id);
        if (unit.side == sim::Side::first) continue;
        for (const auto tile : sim::unit_threat_tiles(snapshot, unit.id, encounter.weapons(), encounter.abilities())) {
            if (result.current.test(cell(tile))) result.threat.set(cell(tile));
        }
        if (std::ranges::any_of(encounter.objectives(), [&unit](const auto& objective) {
                return objective.side == sim::Side::first && objective.target_unit_id == unit.id;
            })) {
            result.objective = unit.position;
        }
        if (unit.id == guard) {
            const auto forecast = sim::forecast_attack(snapshot, attacker, guard);
            if (forecast) result.attack = forecast;
        }
    }
    for (const auto unit : sim::upcoming_initiative(visible)) {
        if (unit != 0) result.initiative.push_back(unit);
    }
    return result;
}

sim::EncounterDefinition board(bool coop, Stage stage = Stage::courtyard) {
    sim::EncounterDefinition result;
    result.width = width;
    result.height = height;
    result.allied_sight_radius = radius;
    result.random_seed = 12345;
    result.turn_order = sim::TurnOrder::initiative;
    result.terrain.resize(width * height, sim::Terrain::open);
    result.terrain[cell(wall)] = sim::Terrain::heights;
    sim::UnitDefinition unit;
    unit.id = scout;
    unit.unit_type_id = 10;
    unit.position = stage == Stage::courtyard ? sim::Position{2, 2} : sim::Position{1, 4};
    unit.health = 15;
    unit.strength = 4;
    unit.movement = 3;
    unit.action_points = 2;
    unit.speed = 12;
    unit.maximum_reach = 2;
    result.units.push_back(unit);
    if (coop) {
        unit.id = partner;
        unit.position = {7, 3};
        unit.speed = 8;
        unit.local_player = 2;
        result.units.push_back(unit);
    }
    unit.id = guard;
    unit.side = sim::Side::second;
    unit.position = stage == Stage::courtyard ? sim::Position{4, 2} : sim::Position{4, 4};
    unit.local_player = 0;
    unit.speed = 4;
    result.units.push_back(unit);
    result.objectives.push_back({.id=20, .kind=sim::ObjectiveKind::defeat_target,
        .side=sim::Side::first, .target_unit_id=guard});
    return result;
}

// Only facts a player can currently see leave this fixture host. The caller
// refreshes its roster from the public view after moves into or out of sight.
struct PublicEvent {
    sim::EventType type;
    sim::UnitId unit;
    std::optional<sim::UnitId> attacker;
    sim::Position position;
    std::int16_t hp_lost;
};

struct Reply {
    bool accepted{};
    std::vector<PublicEvent> events;
};

bool visible_unit(const sim::EncounterSnapshot& snapshot, const CellMask& sight, sim::UnitId id) {
    const auto unit = std::ranges::find(snapshot.units, id, &sim::UnitSnapshot::id);
    return unit != snapshot.units.end() && sim::on_board(*unit) && sight.test(cell(unit->position));
}

bool visible_tile(const CellMask& sight, sim::Position position) {
    return position.x >= 0 && position.x < width && position.y >= 0 && position.y < height &&
           sight.test(cell(position));
}

class TrialHost {
public:
    explicit TrialHost(sim::Encounter encounter) : encounter_(std::move(encounter)) {
        explored_ = current_sight(encounter_.snapshot());
    }

    PlayerView view(sim::UnitId selected) const { return player_view(encounter_, explored_, selected); }
    std::uint64_t hash() const { return encounter_.canonical_hash(); }
    std::vector<std::uint8_t> checkpoint() const { return encode_checkpoint(explored_, journal_); }

    void open_saved(const std::vector<std::uint8_t>& bytes, bool resume) {
        const auto saved = decode_checkpoint(bytes);
        if (resume) {
            auto replay = *this;
            for (const auto& command : saved.journal) {
                const auto result = command.unit_id == guard ? replay.run_enemy(command)
                    : replay.submit(command.unit_id == partner ? 2 : 1, command);
                check(result.accepted, "checkpoint commands must pass the host's command boundary");
            }
            check((replay.explored_ & ~saved.explored).none(), "checkpoint retains sight from accepted commands");
            *this = std::move(replay);
        }
        explored_ |= saved.explored;
    }

    Reply submit(std::uint8_t seat, const sim::Command& command) {
        return seat == 0 ? Reply{} : apply(seat, command);
    }

    Reply run_enemy(const sim::Command& command) { return apply(0, command); }

    void advance_enemy(Reply& reply) {
        const auto snapshot = encounter_.snapshot();
        if (snapshot.outcome != sim::Outcome::ongoing || snapshot.active_unit_id != guard) return;
        const auto sight = current_sight(snapshot);
        Reply enemy;
        if (!visible_unit(snapshot, sight, guard)) {
            enemy = run_enemy({.type=sim::CommandType::attack, .unit_id=guard, .target_id=scout});
        }
        if (!enemy.accepted) enemy = run_enemy({sim::CommandType::wait, guard});
        check(enemy.accepted, "resolve the active guard's turn");
        reply.events.insert(reply.events.end(), enemy.events.begin(), enemy.events.end());
    }

    void present(std::ostream& out, unsigned seat, sim::UnitId selected, const Reply& reply,
                 bool save_failed = false) const {
        const auto snapshot = encounter_.snapshot();
        const auto actor = std::ranges::find(snapshot.units, selected, &sim::UnitSnapshot::id);
        const bool owned = actor != snapshot.units.end() && actor->side == sim::Side::first &&
            sim::on_board(*actor) && seat != 0 && seat == std::max<std::uint8_t>(1, actor->local_player);
        const auto visible = view(owned ? selected : 0);
        std::string_view outcome = "ongoing";
        if (snapshot.outcome == sim::Outcome::first_side_won) outcome = "victory";
        if (snapshot.outcome == sim::Outcome::second_side_won) outcome = "defeat";
        out << "{\"accepted\":" << (reply.accepted ? "true" : "false")
            << ",\"save_failed\":" << (save_failed ? "true" : "false")
            << ",\"outcome\":\"" << outcome << "\",\"width\":" << width << ",\"height\":" << height
            << ",\"cells\":\"";
        for (std::size_t index = 0; index < visible.current.size(); ++index) {
            if (!visible.explored.test(index)) out << '?';
            else if (visible.current.test(index)) out << (index == cell(wall) ? '#' : '.');
            else out << (index == cell(wall) ? 'w' : ',');
        }
        out << "\",\"units\":[";
        bool first = true;
        for (const auto& entry : snapshot.units) {
            if (std::ranges::find(visible.units, entry.id) == visible.units.end()) continue;
            if (!first) out << ',';
            first = false;
            out << "{\"id\":" << entry.id << ",\"x\":" << entry.position.x << ",\"y\":" << entry.position.y
                << ",\"seat\":" << (entry.side == sim::Side::first ? std::max(1U, unsigned(entry.local_player)) : 0U)
                << ",\"hp\":" << entry.health << ",\"actions\":"
                << unsigned(sim::action_points_left(snapshot, entry.id)) << '}';
        }
        out << "],\"initiative\":[";
        first = true;
        for (const auto id : visible.initiative) {
            if (!first) out << ',';
            first = false;
            out << id;
        }
        out << "],\"threat\":[";
        first = true;
        for (std::size_t index = 0; index < visible.threat.size(); ++index) {
            if (!visible.threat.test(index)) continue;
            if (!first) out << ',';
            first = false;
            out << index;
        }
        out << "],\"objective\":";
        if (visible.objective) out << cell(*visible.objective);
        else out << "null";
        out << ",\"forecast\":";
        if (visible.attack) {
            const auto& attack = *visible.attack;
            out << "{\"target\":" << guard << ",\"hit\":" << unsigned(attack.hit_chance)
                << ",\"damage\":" << attack.damage << ",\"counter\":"
                << (attack.counter ? "true" : "false") << ",\"counter_damage\":" << attack.counter_damage << '}';
        } else out << "null";
        out << ",\"moves\":[";
        first = true;
        if (owned) {
            for (const auto step : sim::reachable_tiles(snapshot, selected)) {
                if (!first) out << ',';
                first = false;
                out << cell(step);
            }
        }
        const bool can_wait = owned && snapshot.outcome == sim::Outcome::ongoing &&
            sim::action_points_left(snapshot, selected) != 0;
        out << "],\"can_wait\":" << (can_wait ? "true" : "false") << ",\"events\":[";
        first = true;
        for (const auto& event : reply.events) {
            if (!first) out << ',';
            first = false;
            out << "{\"kind\":\"" << (event.type == sim::EventType::unit_moved ? "move" : "damage")
                << "\",\"unit\":" << event.unit << ",\"hp_lost\":" << event.hp_lost
                << ",\"x\":" << event.position.x << ",\"y\":" << event.position.y;
            if (event.attacker) out << ",\"attacker\":" << *event.attacker;
            out << '}';
        }
        out << "]}" << std::endl;
    }

private:
    Reply apply(std::uint8_t seat, const sim::Command& command) {
        const auto before = encounter_.snapshot();
        const auto actor = std::ranges::find(before.units, command.unit_id, &sim::UnitSnapshot::id);
        if (actor == before.units.end() || !sim::on_board(*actor) ||
            (seat == 0 ? actor->side != sim::Side::second
                       : actor->side != sim::Side::first || seat != std::max<std::uint8_t>(1, actor->local_player))) {
            return {};
        }
        const auto sight = current_sight(before);
        const auto result = encounter_.apply(command);
        if (!result) return {};
        journal_.push_back(command);
        const auto after = encounter_.snapshot();
        const auto next_sight = current_sight(after);
        explored_ |= next_sight;
        Reply reply{true, {}};
        for (const auto& event : result.events) {
            if (event.type == sim::EventType::unit_moved && visible_tile(next_sight, event.position)) {
                reply.events.push_back({event.type, event.unit_id, {}, event.position, 0});
            } else if (event.type == sim::EventType::unit_damaged &&
                       (visible_unit(before, sight, event.unit_id) || visible_unit(after, next_sight, event.unit_id))) {
                const auto attacker = visible_unit(before, sight, event.related_unit_id) ||
                                      visible_unit(after, next_sight, event.related_unit_id)
                    ? std::optional{event.related_unit_id} : std::nullopt;
                reply.events.push_back({event.type, event.unit_id, attacker, event.position, event.applied_damage()});
            }
        }
        return reply;
    }

    sim::Encounter encounter_;
    CellMask explored_;
    std::vector<sim::Command> journal_;
};

void show(std::string_view name, const PlayerView& view) {
    std::cout << name << " current=" << view.current.count() << " explored=" << view.explored.count()
              << " units=" << view.units.size() << " threat=" << view.threat.count()
              << " initiative=" << view.initiative.size() << '\n';
    for (std::int16_t y = 0; y < height; ++y) {
        for (std::int16_t x = 0; x < width; ++x) {
            const auto index = cell({x, y});
            std::cout << (view.current.test(index) ? (sim::Position{x, y} == wall ? '#' : '.')
                          : view.explored.test(index) ? ',' : '?');
        }
        std::cout << '\n';
    }
}

TrialHost start(bool coop, Stage stage = Stage::courtyard) {
    auto result = sim::create_encounter(board(coop, stage));
    check(static_cast<bool>(result), "create the Night Watch encounter");
    return TrialHost(std::move(result.encounter));
}

void session(bool coop, Stage stage, std::string_view mode, storage::FilesystemSlotStorage& saves) {
    const auto slot = stage == Stage::courtyard
        ? (coop ? "night-watch-view-yard-coop" : "night-watch-view-yard-solo")
        : (coop ? "night-watch-view-gate-coop" : "night-watch-view-gate-solo");
    auto host = start(coop, stage);
    if (mode != "new") {
        const auto loaded = saves.read(slot);
        check(static_cast<bool>(loaded), "read the Night Watch trial checkpoint");
        host.open_saved(loaded.bytes, mode == "resume");
    }
    if (mode != "resume") {
        check(saves.write(slot, host.checkpoint()) == storage::StorageError::none, "write the Night Watch trial checkpoint");
    }
    host.present(std::cout, 1, scout, {});
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream request(line);
        std::string verb, extra;
        request >> verb;
        if (verb == "quit") return;
        unsigned seat{};
        sim::Command command;
        bool valid = static_cast<bool>(request >> seat >> command.unit_id);
        if (verb == "move") {
            command.type = sim::CommandType::move;
            valid = valid && static_cast<bool>(request >> command.destination.x >> command.destination.y);
        } else if (verb == "attack") {
            command.type = sim::CommandType::attack;
            valid = valid && static_cast<bool>(request >> command.target_id);
        } else if (verb != "inspect" && verb != "wait") valid = false;
        if (!valid || (request >> extra)) {
            std::cout << "{\"error\":\"Invalid Night Watch request\"}" << std::endl;
            continue;
        }
        if (seat == 0 || seat > (coop ? 2U : 1U)) {
            host.present(std::cout, 0, 0, {});
            continue;
        }
        if (verb == "inspect") {
            host.present(std::cout, seat, command.unit_id, {});
            continue;
        }
        auto next = host;
        auto reply = next.submit(static_cast<std::uint8_t>(seat), command);
        if (reply.accepted) {
            next.advance_enemy(reply);
            if (saves.write(slot, next.checkpoint()) != storage::StorageError::none) {
                host.present(std::cout, seat, command.unit_id, {}, true);
                continue;
            }
            host = std::move(next);
        }
        host.present(std::cout, seat, command.unit_id, reply);
    }
}

void trial(bool coop, storage::FilesystemSlotStorage& saves) {
    auto rule_free_board = board(coop);
    rule_free_board.allied_sight_radius = 0;
    auto raw = sim::create_encounter(rule_free_board);
    check(static_cast<bool>(raw), "create the disposable native encounter");
    const sim::Position guard_position{4, 2};
    const auto opening = raw.encounter.snapshot();
    const auto initiative = sim::upcoming_initiative(opening);
    check(static_cast<bool>(sim::forecast_attack(opening, scout, guard)), "native range reaches behind the wall");
    check(std::ranges::find(initiative, guard) != initiative.end(),
          "the guard is in the authoritative initiative queue");
    const sim::Command hidden_attack{.type=sim::CommandType::attack, .unit_id=scout, .target_id=guard};
    check(static_cast<bool>(raw.encounter.apply(hidden_attack)), "an unrestricted encounter can strike across the wall");

    auto host = start(coop);
    const auto opening_hash = host.hash();
    const auto opening_checkpoint = host.checkpoint();
    const auto hidden = host.view(scout);
    check(hidden.current.test(cell(wall)) && !hidden.current.test(cell(guard_position)), "the wall blocks the guard");
    check(!hidden.attack && !hidden.objective && hidden.threat.none() &&
          std::ranges::find(hidden.units, guard) == hidden.units.end() &&
          std::ranges::find(hidden.initiative, guard) == hidden.initiative.end(), "concealed guard leaves no player markers");
    auto denser_board = board(coop);
    auto unseen = denser_board.units.back();
    unseen.id = 4;
    unseen.position = {0, 5};
    unseen.speed = 10;
    denser_board.units.push_back(unseen);
    unseen.id = 5;
    unseen.position = {1, 5};
    unseen.speed = 9;
    denser_board.units.push_back(unseen);
    auto denser = sim::create_encounter(denser_board);
    check(static_cast<bool>(denser), "create the concealed roster comparison");
    TrialHost more_enemies(std::move(denser.encounter));
    std::ostringstream ordinary_payload, denser_payload;
    host.present(ordinary_payload, 1, scout, {});
    more_enemies.present(denser_payload, 1, scout, {});
    check(host.hash() != more_enemies.hash() && ordinary_payload.str() == denser_payload.str(),
          "extra hidden opponents cannot shorten the visible initiative preview or change public fields");
    auto missing_attack = hidden_attack;
    missing_attack.target_id = 90;
    for (const auto& request : {host.submit(1, hidden_attack), host.submit(1, missing_attack),
                              host.submit(2, hidden_attack), host.submit(0, {sim::CommandType::wait, guard}),
                              host.submit(1, {sim::CommandType::move, scout, guard_position}),
                              host.submit(1, {sim::CommandType::move, scout, {4, 3}})}) {
        check(!request.accepted && request.events.empty(), "concealed and invalid requests share one refusal");
    }
    check(host.hash() == opening_hash && host.checkpoint() == opening_checkpoint,
          "refused commands preserve native state and accepted journal");

    check(host.submit(1, {sim::CommandType::move, scout, {3, 1}}).accepted, "the scout moves around the wall");
    const auto seen = host.view(scout);
    check(seen.objective == guard_position && seen.attack && seen.threat.any() &&
          std::ranges::find(seen.initiative, guard) != seen.initiative.end(), "the scout can inspect visible threats");
    if (coop) {
        const auto other = host.view(partner);
        check(other.current == seen.current && other.threat == seen.threat && other.units == seen.units &&
              other.objective == seen.objective, "both seats see the scout's discovery");
    }
    const auto strike = host.submit(1, hidden_attack);
    check(strike.accepted && std::ranges::any_of(strike.events, [](const auto& event) {
        return event.type == sim::EventType::unit_damaged && event.unit == guard && event.attacker == scout && event.hp_lost > 0;
    }), "a visible target accepts the same attack and reports native damage");
    if (coop) check(host.submit(2, {sim::CommandType::wait, partner}).accepted, "finish the second seat's turn");
    check(host.run_enemy({sim::CommandType::wait, guard}).accepted, "finish the guard's turn");
    check(host.submit(1, {sim::CommandType::move, scout, {2, 2}}).accepted, "the scout retreats");
    const auto retreated = host.view(scout);
    check(!retreated.current.test(cell(guard_position)) && retreated.explored.test(cell(guard_position)) &&
          !retreated.objective && !retreated.attack && retreated.threat.none(), "retreat leaves remembered terrain only");

    const auto slot = coop ? "night-watch-coop" : "night-watch-solo";
    check(saves.write(slot, host.checkpoint()) == storage::StorageError::none,
          "save the exploration mask and accepted commands together");
    const storage::FilesystemSlotStorage fresh_reader(saves.root());
    const auto loaded = fresh_reader.read(slot);
    check(static_cast<bool>(loaded), "reopen the checkpoint from storage");
    auto reopened = start(coop);
    auto edited = loaded.bytes;
    edited.at(mask_bytes + 1) = static_cast<std::uint8_t>(wait_code + guard);
    bool rejected = false;
    try {
        reopened.open_saved(edited, true);
    } catch (const std::runtime_error&) {
        rejected = true;
    }
    check(rejected && reopened.hash() == opening_hash && reopened.checkpoint() == opening_checkpoint,
          "an edited journal cannot replay a hidden attack or overwrite the live trial");
    reopened.open_saved(loaded.bytes, true);
    check(reopened.checkpoint() == loaded.bytes && host.hash() == reopened.hash(),
          "the checkpoint reconstructs the exploration and native battle state");
    const auto restored = reopened.view(scout);
    check(restored.current == retreated.current && restored.explored == retreated.explored &&
          restored.units == retreated.units && restored.initiative == retreated.initiative && !restored.objective,
          "resume restores the view without revealing the guard");
    show(coop ? "COOP RETREAT" : "SOLO RETREAT", restored);
    auto gate = start(coop, Stage::gate);
    check(!gate.view(scout).explored.test(cell(guard_position)), "a separate stage starts with separate explored terrain");
    check(gate.submit(1, {sim::CommandType::move, scout, {3, 4}}).accepted, "explore the gate board");
    const auto gate_slot = coop ? "night-watch-gate-coop" : "night-watch-gate-solo";
    check(saves.write(gate_slot, gate.checkpoint()) == storage::StorageError::none, "save the gate stage independently");
    const storage::FilesystemSlotStorage return_reader(saves.root());
    const auto gate_save = return_reader.read(gate_slot);
    const auto courtyard_save = return_reader.read(slot);
    check(gate_save && courtyard_save, "both stage checkpoints survive reopening storage");
    auto revisited = start(coop);
    revisited.open_saved(courtyard_save.bytes, false);
    const auto revisit = revisited.view(scout);
    check(revisited.hash() == opening_hash && revisited.checkpoint().size() == mask_bytes &&
          revisit.explored == retreated.explored && !revisit.objective && !revisit.attack,
          "stage re-entry resets battle progress and remembers only its explored terrain");
    auto gate_resume = start(coop, Stage::gate);
    gate_resume.open_saved(gate_save.bytes, true);
    check(gate_resume.hash() == gate.hash() && gate_resume.view(scout).explored == gate.view(scout).explored &&
          !gate_resume.view(scout).explored.test(cell(guard_position)), "resuming the other stage preserves its independent mask");
    if (coop) {
        check(reopened.submit(1, {sim::CommandType::wait, scout}).accepted, "finish the scout's turn");
        check(reopened.submit(2, {sim::CommandType::move, partner, {5, 3}}).accepted, "move the second seat");
        const auto shared = reopened.view(scout);
        check(shared.current.test(cell(guard_position)) && shared.objective == guard_position,
              "the second seat can reveal the guard for the first seat");
    }
    const auto guard_turn = [&] {
        auto test = start(coop);
        check(test.submit(1, {sim::CommandType::wait, scout}).accepted, "give the first turn to the guard");
        if (coop) check(test.submit(2, {sim::CommandType::wait, partner}).accepted, "give the other turn to the guard");
        return test;
    };
    auto attack_host = guard_turn();
    const auto surprise = attack_host.run_enemy({.type=sim::CommandType::attack, .unit_id=guard, .target_id=scout});
    check(surprise.accepted && std::ranges::any_of(surprise.events, [](const auto& event) {
        return event.type == sim::EventType::unit_damaged && event.unit == scout && !event.attacker && event.hp_lost > 0;
    }) && std::ranges::none_of(surprise.events, [](const auto& event) { return event.unit == guard || event.attacker == guard; }),
          "a hidden attack reports allied damage without the enemy's identity");
    auto move_host = guard_turn();
    std::ostringstream before_move, after_move;
    move_host.present(before_move, 1, scout, {});
    const auto before_move_hash = move_host.hash();
    const auto unseen_move = move_host.run_enemy({sim::CommandType::move, guard, {4, 1}});
    move_host.present(after_move, 1, scout, {});
    check(unseen_move.accepted && unseen_move.events.empty() && !move_host.view(scout).objective,
          "a move entirely outside sight publishes no event or objective");
    check(move_host.hash() != before_move_hash && before_move.str() == after_move.str(),
          "an unseen move changes native state without changing any public field");
    std::cout << "NIGHT_WATCH_PASS players=" << (coop ? 2 : 1) << " mask_bytes=" << mask_bytes
              << " checkpoint_bytes=" << loaded.bytes.size() << '\n';
}

} // namespace

int main(int argc, char** argv) {
    const bool session_flag = argc > 1 && std::string_view(argv[1]) == "--session";
    const bool interactive = session_flag && argc == 6 &&
        (std::string_view(argv[3]) == "1" || std::string_view(argv[3]) == "2") &&
        (std::string_view(argv[4]) == "new" || std::string_view(argv[4]) == "resume" || std::string_view(argv[4]) == "revisit") &&
        (std::string_view(argv[5]) == "courtyard" || std::string_view(argv[5]) == "gate");
    if (!interactive && (argc != 2 || session_flag)) {
        std::cerr << "Usage: night-watch-trial SCRATCH_SAVE_DIRECTORY\n"
                     "       night-watch-trial --session SCRATCH_SAVE_DIRECTORY 1|2 new|resume|revisit courtyard|gate\n";
        return 2;
    }
    try {
        storage::FilesystemSlotStorage saves(argv[interactive ? 2 : 1]);
        if (interactive) {
            session(argv[3][0] == '2', std::string_view(argv[5]) == "courtyard" ? Stage::courtyard : Stage::gate,
                    argv[4], saves);
            return 0;
        }
        trial(false, saves);
        trial(true, saves);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "NIGHT_WATCH_FAIL " << error.what() << '\n';
        return 1;
    }
}
