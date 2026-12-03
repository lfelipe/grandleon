// SPDX-License-Identifier: MIT
#include <grandleon/simulation/encounter.hpp>
#include <grandleon/storage/filesystem_storage.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace sim = grandleon::simulation;
namespace st = grandleon::storage;
namespace core = grandleon::core;

namespace {

constexpr sim::UnitId scout = 1;
constexpr sim::UnitId partner = 2;
constexpr sim::UnitId guard = 3;
constexpr sim::ContentId short_blade = 10;
constexpr sim::ContentId guard_blade = 11;
constexpr sim::ContentId tonic = 12;
constexpr sim::ContentId long_blade = 13;
constexpr std::uint8_t primary = 21;
constexpr std::uint8_t backup = 22;
constexpr std::uint8_t guard_copy = 23;
constexpr auto weapon = core::ContentCategory::weapon;
constexpr std::size_t header_bytes = 10;
constexpr std::size_t command_bytes = 7;

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

enum class Layout { ordinary, lethal, missed_counter, refresh_after_item, casualty_drop, mixed };

sim::Encounter open_board(std::uint8_t players, Layout layout = Layout::ordinary) {
    sim::EncounterDefinition definition;
    definition.width = 5;
    definition.height = 4;
    definition.terrain.resize(20, sim::Terrain::open);
    definition.random_seed = 57;
    definition.turn_order = sim::TurnOrder::side_blocks;
    definition.inventory_mode = sim::InventoryMode::carried;
    const bool lethal = layout == Layout::lethal;
    const bool missed_counter = layout == Layout::missed_counter;
    definition.weapons = {{short_blade, 2, 1, 1, static_cast<std::uint8_t>(lethal || missed_counter ? 100 : 0)},
                          {guard_blade, 1, 1, 1, static_cast<std::uint8_t>(missed_counter ? 0 : 100)}};
    sim::UnitDefinition unit;
    unit.id = scout;
    unit.unit_type_id = 1;
    unit.position = {1, 1};
    unit.local_player = 1;
    unit.health = 16;
    unit.strength = 2;
    unit.movement = 2;
    unit.action_points = 6;
    unit.acts_after_attacking = true;
    unit.weapon_ids = {short_blade};
    unit.carried_inventory = {{weapon, short_blade, 2}};
    unit.weapon_condition = {{primary, short_blade, 2}, {backup, short_blade, 3}};
    if (layout == Layout::mixed) {
        definition.weapons.front().weapon_type = 31;
        definition.weapons.push_back({long_blade, 4, 1, 1, 100, 32});
        unit.states_weapon_affinities = true;
        unit.weapon_affinities = {31};
        unit.carried_inventory = {{weapon, short_blade, 3}};
        unit.weapon_condition = {{primary, short_blade, 1}};
    }
    if (layout == Layout::casualty_drop) {
        unit.health = 1;
        unit.drop_inventory_on_defeat = true;
        definition.items.push_back({tonic, sim::ItemKind::restore, 1});
        unit.item_ids = {tonic};
        unit.carried_inventory.push_back({core::ContentCategory::item, tonic, 2});
    }
    if (layout == Layout::refresh_after_item) {
        definition.weapons.push_back({long_blade, 4, 2, 2, 100});
        definition.items.push_back({tonic, sim::ItemKind::restore, 1});
        unit.weapon_ids.push_back(long_blade);
        unit.item_ids.push_back(tonic);
        unit.carried_inventory = {{weapon, short_blade, 1}, {weapon, long_blade, 1},
                                  {core::ContentCategory::item, tonic, 1}};
        unit.weapon_condition = {{primary, short_blade, 1}, {backup, long_blade, 3}};
    }
    definition.units.push_back(unit);

    unit.id = partner;
    unit.position = {0, 1};
    unit.local_player = players;
    unit.weapon_ids.clear();
    unit.item_ids.clear();
    unit.carried_inventory.clear();
    unit.weapon_condition.clear();
    unit.states_weapon_affinities = false;
    unit.weapon_affinities.clear();
    if (layout == Layout::mixed) unit.carried_inventory = {{weapon, long_blade, 1}};
    unit.drop_inventory_on_defeat = layout == Layout::casualty_drop;
    definition.units.push_back(unit);

    unit.id = guard;
    unit.position = {2, 1};
    unit.side = sim::Side::second;
    unit.local_player = 0;
    unit.health = lethal ? 1 : 16;
    unit.drop_inventory_on_defeat = false;
    unit.weapon_ids = {guard_blade};
    unit.carried_inventory = {{weapon, guard_blade, 1}};
    unit.weapon_condition = {{guard_copy, guard_blade, 1}};
    definition.units.push_back(unit);
    auto created = sim::create_encounter(definition);
    check(static_cast<bool>(created), "create the Worn Blade encounter");
    return std::move(created.encounter);
}

sim::Command strike(sim::UnitId actor, std::uint8_t copy = 0) {
    sim::Command command{sim::CommandType::attack, actor};
    command.target_id = guard;
    command.weapon_copy_id = copy;
    return command;
}

sim::AttackForecast forecast(const sim::Encounter& board, sim::UnitId actor, std::uint8_t copy = 0) {
    return sim::forecast_attack(board.snapshot(), actor, guard, board.weapons(), 0, copy);
}

const sim::UnitSnapshot& unit(const sim::EncounterSnapshot& snapshot, sim::UnitId id) {
    const auto entry = std::ranges::find(snapshot.units, id, &sim::UnitSnapshot::id);
    check(entry != snapshot.units.end(), "the fixture unit exists");
    return *entry;
}

std::uint16_t condition(const sim::Encounter& board, sim::UnitId actor, std::uint8_t id) {
    const auto snapshot = board.snapshot();
    const auto& pack = unit(snapshot, actor).weapon_condition;
    const auto copy = std::ranges::find(pack, id, &sim::WeaponCondition::copy_id);
    check(copy != pack.end(), "the selected copy is still in the expected pack");
    return copy->uses;
}

bool event(const sim::CommandResult& result, sim::EventType type, sim::UnitId target) {
    return std::ranges::any_of(result.events,
        [=](const auto& value) { return value.type == type && value.unit_id == target; });
}

void display_opening(const sim::Encounter& board, const sim::AttackForecast& preview) {
    const auto snapshot = board.snapshot();
    for (const auto& copy : unit(snapshot, scout).weapon_condition) {
        std::cout << "Pack | Short blade #" << copy.copy_id << " | Uses " << copy.uses << '\n';
    }
    std::cout << "Forecast | Short blade #" << preview.strike_condition.copy_id << " | Uses "
              << preview.strike_condition.uses << " | Hit " << unsigned(preview.hit_chance)
              << "% | Counter blade #" << preview.counter_condition.copy_id << " | Uses "
              << preview.counter_condition.uses << '\n';
}

// Fixture-only accepted command journal. Each record holds the verb, the actor,
// destination x/y, target, copy identity, and ground identity. Worn Blade
// uses one carried definition for all player weapons and never needs to
// serialize a type selector. Replay validates all commands in the native engine.
using Record = std::array<std::uint8_t, command_bytes>;
Record encode(const sim::Command& command) {
    return {static_cast<std::uint8_t>(command.type), static_cast<std::uint8_t>(command.unit_id),
            static_cast<std::uint8_t>(command.destination.x), static_cast<std::uint8_t>(command.destination.y),
            static_cast<std::uint8_t>(command.target_id), static_cast<std::uint8_t>(command.weapon_copy_id),
            static_cast<std::uint8_t>(command.ground_item_id)};
}

sim::Command decode(std::span<const std::uint8_t, command_bytes> record) {
    const auto type = static_cast<sim::CommandType>(record[0]);
    check(type == sim::CommandType::attack || type == sim::CommandType::drop_carried ||
          type == sim::CommandType::move || type == sim::CommandType::pick_up, "valid fixture command type");
    sim::Command command{type, record[1], {record[2], record[3]}, record[4]};
    command.weapon_copy_id = record[5];
    command.ground_item_id = record[6];
    command.carried_category = weapon;
    command.carried_content_id = short_blade;
    return command;
}

std::vector<std::uint8_t> checkpoint_bytes(std::uint8_t players, const sim::Encounter& board,
                                           const std::vector<Record>& journal) {
    std::vector<std::uint8_t> bytes{1, players};
    const auto hash = board.canonical_hash();
    for (unsigned shift = 0; shift < 64; shift += 8) bytes.push_back(static_cast<std::uint8_t>(hash >> shift));
    for (const auto& record : journal) bytes.insert(bytes.end(), record.begin(), record.end());
    return bytes;
}

std::size_t write_checkpoint(st::SlotStorage& device, std::string_view slot, std::uint8_t players,
                             const sim::Encounter& board, const std::vector<Record>& journal) {
    const auto bytes = checkpoint_bytes(players, board, journal);
    check(device.write(slot, bytes) == st::StorageError::none, "write the durability checkpoint");
    return bytes.size();
}

sim::Encounter reopen(const st::SlotStorage& device, std::string_view slot, std::uint8_t players,
                      Layout layout = Layout::ordinary, std::vector<Record>* restored = nullptr) {
    const auto loaded = device.read(slot);
    const auto& bytes = loaded.bytes;
    check(loaded && bytes.size() >= header_bytes && (bytes.size() - header_bytes) % command_bytes == 0 &&
          bytes[0] == 1 && bytes[1] == players, "load the Worn Blade checkpoint in the correct seat mode");
    std::uint64_t expected_hash{};
    for (unsigned index = 0; index < 8; ++index) expected_hash |= std::uint64_t{bytes[2 + index]} << (8 * index);
    auto board = open_board(players, layout);
    std::vector<Record> journal;
    for (std::size_t offset = header_bytes; offset < bytes.size(); offset += command_bytes) {
        const std::span<const std::uint8_t, command_bytes> record(bytes.data() + offset, command_bytes);
        check(static_cast<bool>(board.apply(decode(record))), "replay an accepted native command");
        if (restored != nullptr) std::ranges::copy(record, journal.emplace_back().begin());
    }
    check(board.canonical_hash() == expected_hash, "replay reconstructed condition, ownership and native board");
    if (restored != nullptr) *restored = std::move(journal);
    return board;
}

void present_condition(const sim::WeaponCondition& copy) {
    std::cout << "{\"id\":" << copy.copy_id << ",\"uses\":" << copy.uses << '}';
}

bool owns(const sim::UnitSnapshot& hero, unsigned seat, unsigned players) {
    return seat > 0 && seat <= players && hero.local_player == seat;
}

void present(const sim::Encounter& battle, unsigned players, unsigned seat, sim::UnitId actor,
             std::uint8_t selected, std::string_view message = {}) {
    const auto snapshot = battle.snapshot();
    const auto& hero = unit(snapshot, actor);
    const auto& defender = unit(snapshot, guard);
    const bool owned = owns(hero, seat, players);
    if (std::ranges::find(hero.weapon_condition, selected, &sim::WeaponCondition::copy_id) ==
        hero.weapon_condition.end()) selected = 0;
    const auto preview = owned ? forecast(battle, actor, selected) : sim::AttackForecast{};
    std::cout << "{\"hash\":\"" << battle.canonical_hash() << "\",\"message\":" << std::quoted(message)
              << ",\"width\":" << snapshot.width << ",\"height\":" << snapshot.height
              << ",\"owned\":" << (owned ? "true" : "false") << ",\"selection\":" << unsigned(selected)
              << ",\"units\":[";
    bool first = true;
    for (const auto& entry : snapshot.units) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"id\":" << entry.id << ",\"x\":" << entry.position.x << ",\"y\":" << entry.position.y
                  << ",\"seat\":" << unsigned(entry.local_player) << ",\"hp\":" << entry.health
                  << ",\"actions\":" << unsigned(sim::action_points_left(snapshot, entry.id)) << '}';
    }
    std::cout << "],\"pack\":[";
    first = true;
    for (const auto& copy : hero.weapon_condition) {
        if (!first) std::cout << ',';
        first = false;
        present_condition(copy);
    }
    std::cout << "],\"guard\":";
    present_condition(defender.weapon_condition.front());
    std::cout << ",\"forecast\":";
    if (owned && preview) {
        std::cout << "{\"strike\":";
        present_condition(preview.strike_condition);
        std::cout << ",\"hit\":" << unsigned(preview.hit_chance) << ",\"counter\":";
        if (preview.counter) {
            std::cout << "{\"blade\":";
            present_condition(preview.counter_condition);
            std::cout << ",\"hit\":" << unsigned(preview.counter_chance)
                      << ",\"damage\":" << preview.counter_damage << '}';
        } else std::cout << "null";
        std::cout << '}';
    } else std::cout << "null";
    std::cout << ",\"moves\":[";
    first = true;
    if (owned) {
        for (const auto step : sim::reachable_tiles(snapshot, actor)) {
            if (!first) std::cout << ',';
            first = false;
            std::cout << '[' << step.x << ',' << step.y << ']';
        }
    }
    std::cout << "],\"ground\":[";
    first = true;
    for (const auto& item : snapshot.ground_items) {
        if (!first) std::cout << ',';
        first = false;
        std::cout << "{\"id\":" << item.id << ",\"x\":" << item.position.x << ",\"y\":" << item.position.y
                  << ",\"pickable\":"
                  << (owned && item.position == hero.position && sim::action_points_left(snapshot, actor) != 0
                      ? "true" : "false") << ",\"blade\":";
        present_condition(item.condition);
        std::cout << '}';
    }
    std::cout << "]}" << std::endl;
}

std::string_view describe_attack(const sim::CommandResult& result, sim::UnitId actor) {
    const bool miss = event(result, sim::EventType::attack_missed, guard);
    if (event(result, sim::EventType::unit_damaged, actor)) {
        return miss ? "Strike missed. The guard's counter hit." : "Strike and counter hit.";
    }
    return miss ? "Strike missed." : "Strike hit.";
}

void session(std::uint8_t players, bool resume, st::FilesystemSlotStorage& device) {
    const auto slot = players == 2 ? "worn-blade-session-coop" : "worn-blade-session-solo";
    std::vector<Record> journal;
    auto board = resume ? reopen(device, slot, players, Layout::ordinary, &journal) : open_board(players);
    if (!resume) write_checkpoint(device, slot, players, board, journal);
    present(board, players, 1, scout, 0);
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream request(line);
        std::string verb, extra;
        request >> verb;
        if (verb == "quit") return;
        unsigned seat{}, actor{}, id{};
        sim::Position destination{};
        if (!(request >> seat >> actor) || seat > 255 || (actor != scout && actor != partner) ||
            (verb == "move" ? !(request >> destination.x >> destination.y) : !(request >> id) || id > 255) ||
            (request >> extra)) {
            std::cout << "{\"error\":\"Invalid Worn Blade request\"}" << std::endl;
            continue;
        }
        const auto selection = static_cast<std::uint8_t>(id);
        const bool selected_copy = verb == "inspect" || verb == "attack" || verb == "drop";
        const auto shown_copy = selected_copy ? selection : std::uint8_t{};
        const auto reply = [&](std::string_view message = {}) {
            present(board, players, seat, actor, shown_copy, message);
        };
        if (!owns(unit(board.snapshot(), actor), seat, players)) {
            reply(seat > 0 && seat <= players ? "This hero belongs to another seat." : "This seat is not playing.");
            continue;
        }
        if (verb == "inspect") {
            reply();
            continue;
        }
        sim::Command command;
        if (verb == "attack") {
            command = strike(actor, selection);
        } else if (verb == "drop" && selection != 0) {
            command = {sim::CommandType::drop_carried, actor};
            command.carried_category = weapon;
            command.carried_content_id = short_blade;
            command.weapon_copy_id = selection;
        } else if (verb == "move") {
            command = {sim::CommandType::move, actor, destination};
        } else if (verb == "pick" && id != 0) {
            command = {sim::CommandType::pick_up, actor};
            command.ground_item_id = id;
        } else {
            reply("That action is unavailable.");
            continue;
        }
        auto candidate = board;
        const auto result = candidate.apply(command);
        if (!result) {
            reply(result.error == sim::CommandError::unavailable_weapon
                ? "This blade cannot strike." : "That action is unavailable.");
            continue;
        }
        journal.push_back(encode(command));
        if (device.write(slot, checkpoint_bytes(players, candidate, journal)) != st::StorageError::none) {
            journal.pop_back();
            reply("Save failed. The battle is unchanged.");
            continue;
        }
        board = std::move(candidate);
        if (verb == "attack") reply(describe_attack(result, actor));
        else if (verb == "drop") reply("Blade placed on the ground.");
        else if (verb == "pick") reply("Blade picked up.");
        else reply();
    }
}

void trial(std::uint8_t players, st::FilesystemSlotStorage& device) {
    auto battle = open_board(players);
    std::vector<Record> journal;
    const auto apply = [&](const sim::Command& command) {
        auto result = battle.apply(command);
        check(static_cast<bool>(result), "the native encounter accepts the fixture command");
        journal.push_back(encode(command));
        return result;
    };
    const auto before = battle.canonical_hash();
    const auto opening = forecast(battle, scout);
    const auto automatic = sim::forecast_attack(battle.snapshot(), scout, guard);
    display_opening(battle, opening);
    check(opening && opening.strike_condition.copy_id == primary && opening.strike_condition.uses == 2 &&
          opening.hit_chance == 0 && opening.counter && opening.counter_condition.copy_id == guard_copy,
          "forecast shows the selected blade and the guard's one-use counter");
    check(automatic && automatic.damage == opening.damage && automatic.hit_chance == opening.hit_chance &&
          automatic.strike_condition.copy_id == primary && automatic.strike_condition.uses == 2 &&
          automatic.counter && automatic.counter_damage == opening.counter_damage &&
          automatic.counter_condition.copy_id == guard_copy && automatic.counter_condition.uses == 1,
          "the public equipped-only forecast reports the same strike, counter and tracked uses");
    check(forecast(battle, scout, backup).strike_condition.uses == 3 && battle.canonical_hash() == before,
          "previewing and backing out cannot spend either copy");
    const auto missed = apply(strike(scout));
    check(event(missed, sim::EventType::attack_missed, guard) && event(missed, sim::EventType::unit_damaged, scout) &&
          condition(battle, scout, primary) == 1 && condition(battle, scout, backup) == 3 &&
          condition(battle, guard, guard_copy) == 0,
          "a real missed strike and a real counter each spend one use");
    check(!forecast(battle, scout).counter, "a guard with only an exhausted blade cannot forecast a counter");
    const auto second = apply(strike(scout, backup));
    check(!event(second, sim::EventType::unit_damaged, scout) &&
          condition(battle, scout, backup) == 2 && condition(battle, scout, primary) == 1,
          "explicitly choosing a second copy of the same type spends only that copy");
    apply(strike(scout, primary));
    check(condition(battle, scout, primary) == 0 && forecast(battle, scout).strike_condition.copy_id == backup,
          "the forecast defaults to the working backup after the primary is exhausted");
    const auto spent = battle.canonical_hash();
    check(forecast(battle, scout, primary).error == sim::CommandError::unavailable_weapon &&
          battle.apply(strike(scout, primary)).error == sim::CommandError::unavailable_weapon &&
          battle.canonical_hash() == spent, "the exhausted copy remains carried and cannot strike");

    sim::Command drop{sim::CommandType::drop_carried, scout};
    drop.carried_category = weapon;
    drop.carried_content_id = short_blade;
    drop.weapon_copy_id = backup;
    const auto dropped = apply(drop);
    const auto ground = std::ranges::find(dropped.events, sim::EventType::inventory_dropped, &sim::Event::type);
    check(ground != dropped.events.end(), "the native ground drop has an identity");
    check(forecast(battle, scout).error == sim::CommandError::unavailable_weapon,
          "the scout still carries the exhausted copy after dropping the backup");
    const auto slot = players == 2 ? "worn-blade-coop" : "worn-blade-solo";
    const st::FilesystemSlotStorage fresh(device.root());
    write_checkpoint(device, slot, players, battle, journal);
    auto on_ground = reopen(fresh, slot, players);
    const auto dropped_snapshot = on_ground.snapshot();
    check(dropped_snapshot.ground_items.size() == 1 &&
          dropped_snapshot.ground_items.front().condition.copy_id == backup &&
          dropped_snapshot.ground_items.front().condition.uses == 2,
          "a ground copy retains its original identity and condition across resume");

    apply({sim::CommandType::move, scout, {1, 0}});
    apply({sim::CommandType::move, partner, {1, 1}});
    sim::Command pick{sim::CommandType::pick_up, partner};
    pick.ground_item_id = ground->ground_item_id;
    apply(pick);
    check(condition(battle, scout, primary) == 0 && condition(battle, partner, backup) == 2,
          "another hero picks up the named backup without resetting its condition");
    check(unit(battle.snapshot(), partner).local_player == players, "the recipient belongs to the intended seat");
    const auto bytes = write_checkpoint(device, slot, players, battle, journal);
    auto resumed = reopen(fresh, slot, players);
    check(resumed.snapshot().ground_items.empty() && condition(resumed, scout, primary) == 0 &&
          condition(resumed, partner, backup) == 2, "the transferred copy and exhausted copy both survive resume");
    check(forecast(resumed, partner).strike_condition.copy_id == backup &&
          static_cast<bool>(resumed.apply(strike(partner))) && condition(resumed, partner, backup) == 1,
          "the new owner can use the same blade after resume");
    std::cout << "WORN_BLADE_PASS players=" << unsigned(players) << " checkpoint_bytes=" << bytes << '\n';
}

void lethal_trial() {
    auto battle = open_board(1, Layout::lethal);
    const auto preview = forecast(battle, scout);
    check(preview && preview.lethal && !preview.counter, "a certainly lethal strike forecasts no counter");
    const auto killed = battle.apply(strike(scout));
    check(killed && event(killed, sim::EventType::unit_defeated, guard) &&
          condition(battle, scout, primary) == 1 && condition(battle, guard, guard_copy) == 1,
          "a defender who cannot execute the counter retains its weapon use");
}

void counter_miss_trial() {
    auto battle = open_board(1, Layout::missed_counter);
    const auto preview = forecast(battle, scout);
    check(preview && preview.counter && preview.counter_chance == 0, "the counter will miss");
    const auto result = battle.apply(strike(scout));
    check(result && event(result, sim::EventType::unit_damaged, guard) &&
          event(result, sim::EventType::attack_missed, scout) && condition(battle, guard, guard_copy) == 0,
          "a missed counter still spends the defender's weapon use");
}

void refresh_after_item_trial() {
    auto battle = open_board(1, Layout::refresh_after_item);
    check(static_cast<bool>(battle.apply(strike(scout))), "exhaust the adjacent weapon");
    check(unit(battle.snapshot(), scout).minimum_reach == 2, "equip the two-tile backup");
    sim::Command use{sim::CommandType::use_item, scout};
    use.item_id = tonic;
    check(static_cast<bool>(battle.apply(use)), "use an item after exhausting the primary weapon");
    check(unit(battle.snapshot(), scout).minimum_reach == 2 &&
          forecast(battle, scout).error == sim::CommandError::target_out_of_range &&
          condition(battle, scout, backup) == 3, "refreshing inventory preserves the working backup");
}

void casualty_drop_trial(std::uint8_t players, st::FilesystemSlotStorage& device) {
    auto battle = open_board(players, Layout::casualty_drop);
    std::vector<Record> journal;
    const auto apply = [&](const sim::Command& command) {
        auto result = battle.apply(command);
        check(static_cast<bool>(result), "the native encounter accepts the casualty command");
        journal.push_back(encode(command));
        return result;
    };
    const auto exchange = apply(strike(scout, primary));
    check(event(exchange, sim::EventType::attack_missed, guard) &&
          event(exchange, sim::EventType::unit_defeated, scout), "the defender's counter defeats the scout");
    const auto fallen = battle.snapshot();
    check(unit(fallen, scout).health == 0 && unit(fallen, scout).carried_inventory.empty() &&
          unit(fallen, scout).weapon_condition.empty(), "the fallen unit gives up both inventory and copy identities");
    check(fallen.ground_items.size() == 3, "the two tracked blades and ordinary tonic stack get separate ground identities");
    const auto slot = players == 2 ? "worn-blade-casualty-coop" : "worn-blade-casualty-solo";
    const st::FilesystemSlotStorage fresh(device.root());
    write_checkpoint(device, slot, players, battle, journal);
    battle = reopen(fresh, slot, players, Layout::casualty_drop);
    const auto ground = battle.snapshot().ground_items;
    check(ground[0].condition.copy_id == primary && ground[0].condition.uses == 1 &&
          ground[1].condition.copy_id == backup && ground[1].condition.uses == 3 &&
          ground[0].stack.quantity == 1 && ground[1].stack.quantity == 1 &&
          ground[2].condition.copy_id == 0 && ground[2].stack.content_id == tonic &&
          ground[2].stack.quantity == 2, "the ground checkpoint preserves both conditions and the ordinary stack");
    check(ground[0].id != ground[1].id && ground[0].id != ground[2].id && ground[1].id != ground[2].id,
          "each of the drops has its own pickup identity");
    for (const auto& item : ground) {
        check(std::ranges::any_of(exchange.events, [&](const auto& entry) {
            return entry.type == sim::EventType::inventory_dropped && entry.ground_item_id == item.id &&
                   entry.amount == static_cast<std::int16_t>(item.stack.quantity);
        }), "the drop event names its ground entry and quantity");
    }
    apply({sim::CommandType::move, partner, {1, 1}});
    for (const auto& item : ground) {
        sim::Command pick{sim::CommandType::pick_up, partner};
        pick.ground_item_id = item.id;
        for (std::uint16_t remaining = item.stack.quantity; remaining > 0; --remaining) apply(pick);
    }
    const auto bytes = write_checkpoint(device, slot, players, battle, journal);
    auto resumed = reopen(fresh, slot, players, Layout::casualty_drop);
    const auto recovered = resumed.snapshot();
    const auto& pack = unit(recovered, partner).carried_inventory;
    check(recovered.ground_items.empty() && condition(resumed, partner, primary) == 1 &&
          condition(resumed, partner, backup) == 3, "both blades remain distinct in the recipient's resumed pack");
    check(std::ranges::any_of(pack, [](const auto& entry) {
        return entry.category == core::ContentCategory::item && entry.content_id == tonic && entry.quantity == 2;
    }), "the ordinary tonic stack resumes with its full quantity");
    check(forecast(resumed, partner, backup).strike_condition.uses == 3 && resumed.apply(strike(partner, backup)) &&
          condition(resumed, partner, backup) == 2 && condition(resumed, partner, primary) == 1,
          "the new owner can select and spend only the intended blade");
    std::cout << "WORN_BLADE_CASUALTY_PASS players=" << unsigned(players) << " checkpoint_bytes=" << bytes << '\n';
}

void mixed_affinity_trial() {
    auto battle = open_board(2, Layout::mixed);
    sim::Command drop{sim::CommandType::drop_carried, partner};
    drop.carried_category = weapon;
    drop.carried_content_id = long_blade;
    check(battle.apply(drop) && battle.apply({sim::CommandType::move, partner, {0, 0}}) &&
          battle.apply({sim::CommandType::move, scout, {0, 1}}), "prepare an ordinary blade outside the scout's affinity");
    const auto ground = battle.snapshot().ground_items;
    check(ground.size() == 1, "the company put one ordinary blade on the ground");
    sim::Command pick{sim::CommandType::pick_up, scout};
    pick.ground_item_id = ground.front().id;
    check(static_cast<bool>(battle.apply(pick)), "the scout can carry the ordinary blade without equipping it");
    check(sim::forecast_attack(battle.snapshot(), scout, guard, battle.weapons(), long_blade).error ==
          sim::CommandError::unavailable_weapon, "the ordinary blade remains outside the scout's affinity");
    drop.unit_id = scout;
    check(battle.apply(drop) && condition(battle, scout, primary) == 1,
          "dropping an ordinary blade outside the scout's affinity preserves the tracked copy");
}

void mixed_trial(std::uint8_t players, st::FilesystemSlotStorage& device) {
    auto battle = open_board(players, Layout::mixed);
    std::vector<Record> journal;
    const auto apply = [&](const sim::Command& command) {
        check(static_cast<bool>(battle.apply(command)), "the native encounter accepts the mixed-inventory command");
        journal.push_back(encode(command));
    };
    check(forecast(battle, scout).strike_condition.copy_id == primary, "automatic selection prefers the working tracked copy");
    apply(strike(scout));
    const auto ordinary = forecast(battle, scout);
    check(ordinary && ordinary.strike_condition.copy_id == 0 && condition(battle, scout, primary) == 0,
          "exhaustion leaves the ordinary copies usable");
    const auto cached_ordinary = sim::forecast_attack(battle.snapshot(), scout, guard);
    check(cached_ordinary && cached_ordinary.damage == ordinary.damage &&
          cached_ordinary.strike_condition.copy_id == 0 && !cached_ordinary.counter,
          "the public equipped-only forecast follows the ordinary fallback and exhausted counter");
    const auto before = battle.canonical_hash();
    check(battle.apply(strike(scout, primary)).error == sim::CommandError::unavailable_weapon &&
          battle.canonical_hash() == before, "explicit selection of an exhausted copy never swaps it silently");
    apply(strike(scout));
    sim::Command drop{sim::CommandType::drop_carried, scout};
    drop.carried_category = weapon;
    drop.carried_content_id = short_blade;
    apply(drop);
    check(forecast(battle, scout) && condition(battle, scout, primary) == 0, "dropping one ordinary copy preserves the other and the exhausted copy");
    apply(drop);
    check(forecast(battle, scout).error == sim::CommandError::unavailable_weapon,
          "after both ordinary copies are dropped, the exhausted copy still cannot strike");
    const auto slot = players == 2 ? "worn-blade-mixed-coop" : "worn-blade-mixed-solo";
    const st::FilesystemSlotStorage fresh(device.root());
    const auto bytes = write_checkpoint(device, slot, players, battle, journal);
    const auto resumed = reopen(fresh, slot, players, Layout::mixed);
    const auto ground = resumed.snapshot().ground_items;
    check(ground.size() == 2 && std::ranges::all_of(ground, [](const auto& item) {
        return item.stack.content_id == short_blade && item.condition.copy_id == 0;
    }) && condition(resumed, scout, primary) == 0 &&
          forecast(resumed, scout).error == sim::CommandError::unavailable_weapon,
          "resume preserves the two ordinary drops and exhausted tracked copy");
    std::cout << "WORN_BLADE_MIXED_PASS players=" << unsigned(players) << " checkpoint_bytes=" << bytes << '\n';
}

} // namespace

int main(int argc, char** argv) {
    const bool session_flag = argc > 1 && std::string_view(argv[1]) == "--session";
    const bool interactive = session_flag && argc == 5 &&
        (std::string_view(argv[3]) == "1" || std::string_view(argv[3]) == "2") &&
        (std::string_view(argv[4]) == "new" || std::string_view(argv[4]) == "resume");
    if (!interactive && (argc != 2 || session_flag)) {
        std::cerr << "Usage: worn-blade-trial SCRATCH_SAVE_DIRECTORY\n"
                     "       worn-blade-trial --session SCRATCH_SAVE_DIRECTORY 1|2 new|resume\n";
        return 2;
    }
    try {
        st::FilesystemSlotStorage saves(argv[interactive ? 2 : 1]);
        if (interactive) {
            session(static_cast<std::uint8_t>(argv[3][0] - '0'), std::string_view(argv[4]) == "resume", saves);
            return 0;
        }
        trial(1, saves);
        trial(2, saves);
        lethal_trial();
        counter_miss_trial();
        refresh_after_item_trial();
        casualty_drop_trial(1, saves);
        casualty_drop_trial(2, saves);
        mixed_trial(1, saves);
        mixed_trial(2, saves);
        mixed_affinity_trial();
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "WORN_BLADE_FAIL " << error.what() << '\n';
        return 1;
    }
}
