// SPDX-License-Identifier: MIT
#include <grandleon/game_content/source_project.hpp>
#include <grandleon/client/campaign_session.hpp>
#include <grandleon/client/merchant_journal.hpp>
#include <grandleon/campaign_runtime/shop.hpp>
#include <grandleon/core/random.hpp>
#include <grandleon/storage/byte_window_storage.hpp>
#include <grandleon/storage/memory_storage.hpp>
#include <algorithm>
#include <fstream>
#include <iostream>
#include <iterator>
namespace gc = grandleon::game_content;
namespace cl = grandleon::client;
namespace ca = grandleon::campaign;
namespace pr = grandleon::package_runtime;
namespace pf = grandleon::package_format;
namespace sim = grandleon::simulation;
namespace st = grandleon::storage;
namespace core = grandleon::core;
int failures{};
void check(bool value, const char* message) {
    if (!value) { ++failures; std::cerr << "FAIL " << message << '\n'; }
}
struct Device final : st::SlotStorage {
    Device() : backend(memory) {}
    explicit Device(st::SlotStorage& storage) : backend(storage) {}
    st::MemorySlotStorage memory;
    st::SlotStorage& backend;
    bool fail_next{};
    st::StorageError write(std::string_view slot, const std::vector<std::uint8_t>& bytes) override {
        if (fail_next) { fail_next=false; return st::StorageError::io_failure; }
        return backend.write(slot,bytes);
    }
    st::StorageRead read(std::string_view slot) const override { return backend.read(slot); }
    bool contains(std::string_view slot) const override { return backend.contains(slot); }
    st::StorageError erase(std::string_view slot) override { return backend.erase(slot); }
    std::vector<std::string> slots() const override { return backend.slots(); }
    st::StorageBudget budget() const noexcept override { return backend.budget(); }
};
void begin(cl::CampaignSession& session, bool expected_resume=false) {
    cl::SlotFailure failure; bool refused=false,resumed=false;
    check(session.begin(failure,refused,resumed)==cl::CampaignSessionError::none &&
        !refused && resumed==expected_resume,"campaign begins/resumes normally");
}

bool record(const sim::Encounter& encounter, cl::BattleReport& report, const sim::CommandResult& result) {
    if (!result) {
        std::cerr << "battle command refused: " << sim::error_name(result.error) << '\n';
        return false;
    }
    report.events.insert(report.events.end(), result.events.begin(), result.events.end());
    report.final_snapshot = encounter.snapshot();
    report.outcome = report.final_snapshot.outcome;
    report.canonical_hash = encounter.canonical_hash();
    report.objectives = report.final_snapshot.objectives;
    return true;
}

void settle_an_authored_merchant_purchase() {
    std::ifstream input(std::string(GRANDLEON_SOURCE_DIR) + "/tests/fixtures/campaign_projects/market_ford.json");
    const std::string json{std::istreambuf_iterator<char>(input), {}};
    const auto parsed = gc::parse_source_project_json(json);
    check(bool(parsed), "the authored Market Ford fixture parses");
    if (!parsed) return;
    const auto compiled = gc::compile(parsed.source);
    check(bool(compiled), "the authored Market Ford fixture compiles");
    if (!compiled) return;
    const auto loaded = pf::load_mock_package(compiled.package, {pf::current_engine_version(), pf::TargetProfile::desktop,
        pf::desktop_campaign_features | pf::feature_battle_merchants});
    check(bool(loaded), "the merchant package loads with rule support");
    if (!loaded) return;
    const auto& package = loaded.package;
    const auto campaign_id = core::stable_content_id_v1("market_ford");
    const auto node_id = core::stable_content_id_v1("market");
    const auto offer = core::stable_content_id_v1("ford_tonic");
    const ca::DefinitionRef gold{package.game_id, core::ContentCategory::currency, core::gold_currency_id};
    const ca::DefinitionRef tonic{package.game_id, core::ContentCategory::item, core::stable_content_id_v1("tonic")};
    const auto stock = grandleon::campaign_runtime::shop_stock_key(package.game_id, campaign_id, node_id, offer);
    for (const std::uint8_t players : {1, 2}) {
        st::VectorByteWindow sram(32U * 1024U);
        const auto budget = st::ByteWindowSlotStorage::budget_for(sram.size(), 4U);
        st::ByteWindowSlotStorage cartridge(sram, budget);
        Device device(cartridge);
        cl::CampaignSessionOptions options;
        options.local_players = players;
        options.slot = players == 1 ? "ford_1p" : "ford_2p";
        const auto other_slot = players == 1 ? "ford_2p" : "ford_1p";
        const std::vector<std::uint8_t> settings{4, 3, 2, 1};
        const std::vector<std::uint8_t> other_campaign(1536U, 0xa5);
        check(device.write("pyrite_settings", settings) == st::StorageError::none &&
              device.write(other_slot, other_campaign) == st::StorageError::none,
              "the cartridge has settings and the other campaign slot before opening Market Ford");
        const cl::PackageBoards boards{package, players};
        cl::CampaignSession session{package, campaign_id, boards, device, options};
        begin(session);
        const auto opening = session.prepare_board();
        auto toll = sim::create_encounter(opening.encounter.encounter.definition);
        check(bool(toll), "prepare the regular campaign's toll battle");
        if (!toll) continue;
        const auto enemy_id = [](const sim::Encounter& board) {
            const auto snapshot = board.snapshot();
            const auto enemy = std::find_if(snapshot.units.begin(), snapshot.units.end(),
                [](const auto& unit) { return unit.side == sim::Side::second; });
            return enemy == snapshot.units.end() ? sim::UnitId{} : enemy->id;
        };
        cl::BattleReport toll_report;
        const sim::Command first_strike{sim::CommandType::attack, opening.encounter.binding.battle_of({1}).value,
                                         {}, enemy_id(toll.encounter)};
        cl::BattleAftermath aftermath;
        const bool funded = record(toll.encounter, toll_report, toll.encounter.apply(first_strike)) &&
            toll_report.outcome == sim::Outcome::first_side_won &&
            session.commit_battle(toll_report, aftermath) == cl::CampaignSessionError::none && session.save() == st::StorageError::none;
        check(funded, "earn the merchant's wallet in an ordinary opening victory");
        if (!funded) continue;
        const auto boundary = device.read(options.slot).bytes;
        const auto before = ca::load_campaign(boundary, {});
        check(before && ca::item_quantity(before.save.state, {}, gold) == 10, "the victory checkpoint holds exactly ten gold");

        const auto board = session.prepare_board();
        auto ford = sim::create_encounter(board.encounter.encounter.definition);
        check(bool(ford), "prepare the real authored merchant battle");
        if (!ford) continue;
        const bool solo = players == 1;
        const auto buyer = board.encounter.binding.battle_of({players}).value;
        const auto other = board.encounter.binding.battle_of({solo ? 2U : 1U}).value;
        cl::BattleReport battle;
        sim::Command buy{sim::CommandType::receive_purchase, buyer};
        buy.offer_id = offer;
        const auto adjacent_x = static_cast<std::int16_t>(solo ? 1 : 3);
        const auto enemy = enemy_id(ford.encounter);
        const cl::BattleAction move_buyer{{sim::CommandType::move, buyer, {adjacent_x, 1}}};
        const auto opening_ford = ford.encounter;
        auto journal = session.make_battle_journal();
        check(bool(journal), "the prepared merchant board supplies a native journal");
        if (!journal) continue;
        cl::JournaledBattle frame(*journal);
        check(frame.apply(ford.encounter, move_buyer).error == sim::CommandError::checkpoint_failed &&
              !frame.rewind(opening_ford) && ford.encounter.canonical_hash() == opening_ford.canonical_hash() &&
              device.read(options.slot).bytes == boundary,
              "an unopened frame controller cannot change the board or campaign slot");
        if (frame.open(ford.encounter) != cl::SessionError::none) {
            check(false, "open the durable board through the frame command path");
            continue;
        }
        const auto move = frame.apply(ford.encounter, move_buyer);
        if (!record(ford.encounter, battle, move)) continue;

        const auto pre_purchase = device.read(options.slot).bytes;
        const auto occupied = pre_purchase.size() + settings.size() + other_campaign.size();
        if (occupied >= budget.maximum_total_bytes) {
            check(false, "the merchant fixture leaves space for the cartridge quota experiment");
            continue;
        }
        const auto free_bytes = budget.maximum_total_bytes - occupied;
        const std::vector<std::uint8_t> filler(free_bytes, 0x3c);
        check(device.write("full_card_fixture", filler) == st::StorageError::none, "fill the remaining SRAM payload");
        const auto full_image = sram.bytes();
        const auto pre_purchase_hash = ford.encounter.canonical_hash();
        check(frame.apply(ford.encounter, {buy, players}).error == sim::CommandError::checkpoint_failed &&
              frame.action_count() == 1U && frame.merchant_status()->remaining == 1U &&
              ford.encounter.canonical_hash() == pre_purchase_hash && sram.bytes() == full_image,
              "a full cartridge refuses the purchase without changing the command, stock or any SRAM bytes");
        check(device.erase("full_card_fixture") == st::StorageError::none, "free the reserved cartridge bytes");

        const bool shopped = record(ford.encounter, battle, frame.apply(ford.encounter, {buy, players}));
        check(shopped, "the intended hero can buy once the cartridge has capacity");
        if (!shopped) continue;
        const auto paid_hash = ford.encounter.canonical_hash();
        const auto paid_bytes = device.read(options.slot).bytes;
        check(session.set_fielded({1U}, false).error == cl::ManagementError::not_managing &&
              device.read(options.slot).bytes == paid_bytes,
              "company management cannot change the saved basis for an active battle journal");
        check(!frame.rewind(ford.encounter) && device.read(options.slot).bytes == paid_bytes,
              "rewind rejects a board that differs from its deployment boundary");
        device.fail_next = true;
        check(!frame.rewind(opening_ford) && frame.action_count() == 2U &&
              frame.merchant_status()->remaining == 0U && device.read(options.slot).bytes == paid_bytes,
              "a refused rewind preserves the accepted actions and the durable purchase");
        check(frame.open(ford.encounter) == cl::SessionError::checkpoint_rejected &&
              frame.apply(ford.encounter, {{sim::CommandType::wait, other}}).error == sim::CommandError::checkpoint_failed &&
              !frame.rewind(opening_ford) && ford.encounter.canonical_hash() == paid_hash && device.read(options.slot).bytes == paid_bytes,
              "a failed reopen disables mutations and leaves the last verified checkpoint intact");

        st::ByteWindowSlotStorage mounted(sram, budget);
        Device recovered_device(mounted);
        options.resume = true;
        cl::CampaignSession recovered{package, campaign_id, boards, recovered_device, options};
        begin(recovered, true);
        const auto recovered_board = recovered.prepare_board();
        ford = sim::create_encounter(recovered_board.encounter.encounter.definition);
        auto recovered_journal = recovered.make_battle_journal();
        check(ford && recovered_journal && recovered.has_battle_checkpoint(), "the remounted slot recognizes its authored checkpoint");
        if (!ford || !recovered_journal) continue;
        cl::JournaledBattle resumed(*recovered_journal);
        battle = {};
        const auto restored = resumed.open(ford.encounter, [](const auto&, const auto&) {},
            [&](const sim::Encounter&, const sim::CommandResult& result) {
                battle.events.insert(battle.events.end(), result.events.begin(), result.events.end());
            });
        check(restored == cl::SessionError::none && resumed.action_count() == 2U &&
              ford.encounter.canonical_hash() == paid_hash && resumed.merchant_status()->remaining == 0U &&
              resumed.merchant_status()->gold == 4U && recovered_device.read(options.slot).bytes == paid_bytes,
              "a frame-driven reload replays the buyer, spent action and sold-out offer without writing");
        if (restored != cl::SessionError::none) continue;
        const auto step = [&](const sim::Command& command) {
            return record(ford.encounter, battle, resumed.apply(ford.encounter, {command}));
        };
        if (!step({sim::CommandType::wait, other}) || !step({sim::CommandType::wait, enemy})) continue;
        if (solo) {
            sim::Command use{sim::CommandType::use_item, buyer};
            use.item_id = tonic.stable_id;
            check(step(use), "the solo buyer can use the purchase in the same battle");
        } else {
            check(step({sim::CommandType::move, buyer, {4, 1}}), "the co-op buyer returns to reach of the raider");
        }
        const auto finisher = solo ? other : buyer;
        check(step({sim::CommandType::attack, finisher, {}, enemy}) &&
                  battle.outcome == sim::Outcome::first_side_won && !battle.final_snapshot.collecting_loot,
              "finish the merchant battle through ordinary commands");

        const auto receipt = std::find_if(battle.events.begin(), battle.events.end(),
            [](const auto& event) { return event.type == sim::EventType::inventory_purchased; });
        check(receipt != battle.events.end(), "the finished battle carries its purchase receipt");
        if (receipt == battle.events.end()) continue;
        auto duplicated = battle;
        duplicated.events.push_back(*receipt);
        const auto finished = recovered_device.read(options.slot).bytes;
        check(recovered.commit_battle(duplicated, aftermath) == cl::CampaignSessionError::progression_rejected &&
                  recovered.save_bytes() == finished && recovered_device.read(options.slot).bytes == finished,
              "an extra receipt cannot overdraw the authored stock at settlement");

        recovered_device.fail_next = true;
        check(recovered.commit_battle(battle, aftermath) == cl::CampaignSessionError::battle_save_failed &&
                  aftermath.save_error == st::StorageError::io_failure && aftermath.encounter_id == 0 &&
                  recovered.save_bytes() == finished && recovered_device.read(options.slot).bytes == finished,
              "a failed settlement leaves the campaign, wallet and durable bytes unchanged");
        check(recovered.commit_battle(battle, aftermath) == cl::CampaignSessionError::none,
              "retry publishes the encounter completion and receipt together");
        const auto settled = recovered_device.read(options.slot).bytes;
        check(recovered.commit_battle(battle, aftermath) == cl::CampaignSessionError::board_rejected &&
                  recovered_device.read(options.slot).bytes == settled && !recovered.has_battle_checkpoint(),
              "settlement clears the journal and the same battle cannot charge twice");
        check(!resumed.rewind(opening_ford) && recovered_device.read(options.slot).bytes == settled,
              "a stale frame controller cannot replace a settled campaign slot");
        check(recovered_device.read("pyrite_settings").bytes == settings && recovered_device.read(other_slot).bytes == other_campaign,
              "checkpointing and settlement preserve the unrelated cartridge slots");
        cl::CampaignSession reopened{package, campaign_id, boards, recovered_device, options};
        begin(reopened, true);
        check(reopened.standing().kind == pr::CampaignNodeKind::terminal, "a fresh session sees the durable terminal state");
        const auto saved = ca::load_campaign(settled, {});
        std::int64_t count{};
        check(saved && grandleon::campaign_runtime::shop_purchase_count(saved.save.state, stock, count) && count == 1 &&
                  ca::item_quantity(saved.save.state, {}, gold) == 4, "six gold moved once and one stock unit was sold");
        check(saved && ca::item_quantity(saved.save.state, {players}, tonic) == (solo ? 0U : 1U) &&
                  ca::item_quantity(saved.save.state, {solo ? 2U : 1U}, tonic) == 0,
              "the finished battle records the buyer's one potion exactly once, including its later use");
    }
}

void settle_sight_and_exploration_together() {
    std::ifstream input(std::string(GRANDLEON_SOURCE_DIR) + "/tests/fixtures/campaign_projects/night_watch.json");
    const std::string json{std::istreambuf_iterator<char>(input), {}};
    const auto source = gc::parse_source_project_json(json);
    const auto compiled = gc::compile(source.source);
    const auto loaded = pf::load_mock_package(compiled.package,
        {pf::current_engine_version(), pf::TargetProfile::desktop, pf::feature_allied_sight});
    check(bool(source) && bool(compiled) && bool(loaded), "the authored sight campaign loads");
    if (!loaded) return;
    const auto& package = loaded.package;
    const auto campaign_id = core::stable_content_id_v1("night_watch");
    Device device;
    cl::PackageBoards boards{package, 1U};
    cl::CampaignSessionOptions options;
    options.slot = "watch";
    cl::CampaignSession session{package, campaign_id, boards, device, options};
    begin(session);
    const auto prepared = session.prepare_board();
    auto created = sim::create_encounter(prepared.encounter.encounter.definition);
    auto journal = session.make_battle_journal();
    check(prepared.error == cl::CampaignSessionError::none && created && journal,
          "the prepared sight board owns a durable command journal");
    if (!created || !journal) return;
    cl::JournaledBattle durable(*journal);
    if (durable.open(created.encounter) != cl::SessionError::none) {
        check(false, "the sight journal opens");
        return;
    }
    const auto opening = created.encounter.snapshot();
    const auto scout = opening.active_unit_id;
    const auto guard = std::find_if(opening.units.begin(), opening.units.end(),
        [](const auto& unit) { return unit.side == sim::Side::second; })->id;
    cl::BattleReport report;
    report.explored_sight.resize(6U);
    const auto remember = [&](const auto& snapshot) {
        const auto mask = sim::allied_sight(snapshot);
        for (std::size_t slot = 0; slot < mask.size(); ++slot)
            if (mask[slot]) report.explored_sight[slot / 8U] |= static_cast<std::uint8_t>(1U << (slot % 8U));
    };
    const auto act = [&](const sim::Command& command) {
        if (!record(created.encounter, report, durable.apply(created.encounter, {command}))) return false;
        remember(report.final_snapshot);
        return true;
    };
    remember(opening);
    if (!act({sim::CommandType::move, scout, {3, 1}})) {
        check(false, "the scout reveals the guard before settlement");
        return;
    }
    for (int round = 0; round < 4 && report.outcome == sim::Outcome::ongoing; ++round) {
        if (!act({sim::CommandType::attack, scout, {}, guard})) break;
        if (report.outcome == sim::Outcome::ongoing && !act({sim::CommandType::wait, guard})) break;
    }
    check(report.outcome == sim::Outcome::first_side_won, "a normal fight produces the completed exploration");
    if (report.outcome != sim::Outcome::first_side_won) return;

    const auto finished = device.read(options.slot).bytes;
    const auto fingerprint = core::fnv1a64_bytes(package.byte_data(), package.byte_size());
    const auto encounter = core::stable_content_id_v1("night_watch/courtyard");
    auto finished_save = ca::load_campaign(finished, {});
    std::vector<std::uint8_t> learned;
    check(finished_save && cl::read_battle_exploration(finished_save.save, fingerprint, encounter, 8, 6, learned) &&
              learned.empty(), "the active journal does not publish completed exploration");

    cl::BattleAftermath aftermath;
    device.fail_next = true;
    check(session.commit_battle(report, aftermath) == cl::CampaignSessionError::battle_save_failed &&
              session.save_bytes() == finished && device.read(options.slot).bytes == finished &&
              session.has_battle_checkpoint(), "a failed settlement preserves the active replay byte-for-byte");
    options.resume = true;
    cl::CampaignSession recovery{package, campaign_id, boards, device, options};
    begin(recovery, true);
    check(recovery.validate_restored_battle(), "a cold load can still replay the settled battle awaiting publication");
    check(session.commit_battle(report, aftermath) == cl::CampaignSessionError::none &&
              !session.has_battle_checkpoint(), "retrying settlement removes the active journal");
    const auto published = ca::load_campaign(device.read(options.slot).bytes, {});
    check(published && cl::read_battle_exploration(published.save, fingerprint, encounter, 8, 6, learned) &&
              learned == report.explored_sight &&
              !cl::read_battle_exploration(published.save, fingerprint, encounter, 6, 8, learned),
          "the same successful write stores six explored bytes and their exact board dimensions");
    if (published) {
        auto corrupted = published.save;
        const auto archive = std::find_if(corrupted.retained.begin(), corrupted.retained.end(),
            [](const auto& entry) { return entry.type == 0x45585031U; });
        if (archive != corrupted.retained.end() && !archive->bytes.empty()) {
            archive->bytes.front() ^= 1U;
            const auto bytes = ca::save_campaign(corrupted);
            check(device.write(options.slot, bytes) == st::StorageError::none,
                  "the test can store an archive from a different package");
            cl::CampaignSession incompatible{package, campaign_id, boards, device, options};
            cl::SlotFailure failure;
            bool refused = false;
            bool resumed = false;
            check(incompatible.begin(failure, refused, resumed) == cl::CampaignSessionError::resume_refused &&
                      refused && !resumed && failure.save == ca::SaveError::invalid_section &&
                      device.read(options.slot).bytes == bytes,
                  "an incompatible exploration archive refuses resume without replacing the slot");
        }
    }

    if (!finished_save) return;
    const auto active = std::find_if(finished_save.save.retained.begin(), finished_save.save.retained.end(),
        [](const auto& entry) { return entry.type == cl::allied_sight_journal_section; });
    if (active == finished_save.save.retained.end()) return;
    auto conflicting = *active;
    conflicting.type = cl::battle_merchant_journal_section;
    finished_save.save.retained.push_back(std::move(conflicting));
    check(device.write(options.slot, ca::save_campaign(finished_save.save)) == st::StorageError::none,
          "the test can persist a deliberately conflicting active journal");
    cl::CampaignSession malformed{package, campaign_id, boards, device, options};
    begin(malformed, true);
    check(!malformed.validate_restored_battle(), "a sight encounter refuses conflicting active journal types");
}

#ifdef GRANDLEON_WEAPON_CONDITION
void settle_worn_blades_across_battles() {
    std::ifstream input(std::string(GRANDLEON_SOURCE_DIR) + "/tests/fixtures/campaign_projects/worn_blade.json");
    const std::string json{std::istreambuf_iterator<char>(input), {}};
    const auto source = gc::parse_source_project_json(json);
    const auto compiled = gc::compile(source.source);
    check(bool(source) && bool(compiled), "authored Worn Blade package compiles");
    if (!source || !compiled) return;
    const auto loaded = pf::load_mock_package(compiled.package,
        {pf::current_engine_version(), pf::TargetProfile::desktop, pf::feature_weapon_condition, 44});
    check(bool(loaded), "the portable Worn Blade package loads with explicit support");
    check(!pf::load_mock_package(compiled.package,
        {pf::current_engine_version(), pf::TargetProfile::desktop, 0, 44}),
        "a player without wear support refuses the package");
    if (!loaded) return;
    const auto& package = loaded.package;
    const auto campaign_id = core::stable_content_id_v1("worn_blade");
    const auto worn = core::stable_content_id_v1("worn_knife");
    const auto backup = core::stable_content_id_v1("backup_knife");
    const auto spare = core::stable_content_id_v1("spare_knife");
    const auto knife = core::stable_content_id_v1("knife");
    const ca::DefinitionRef definition{package.game_id, core::ContentCategory::weapon, knife};
    Device device;
    cl::PackageBoards boards{package, 2U};
    cl::CampaignSessionOptions options;
    options.slot = "wear";
    options.local_players = 2;
    cl::CampaignSession session{package, campaign_id, boards, device, options};
    begin(session);
    const auto initial = session.prepare_board();
    if (initial.error != cl::CampaignSessionError::none) {
        check(false, "prepare the first Worn Blade encounter");
        return;
    }
    auto created = sim::create_encounter(initial.encounter.encounter.definition);
    auto journal = session.make_battle_journal();
    check(bool(created) && journal, "prepare a real carried battle and journal");
    if (!created || !journal) return;
    cl::JournaledBattle durable(*journal);
    if (durable.open(created.encounter) != cl::SessionError::none) {
        check(false, "the Worn Blade journal opens");
        return;
    }
    const auto opening = created.encounter.snapshot();
    const auto seat = [](const sim::EncounterSnapshot& snapshot, unsigned player) {
        return std::find_if(snapshot.units.begin(), snapshot.units.end(),
            [player](const auto& unit) { return unit.local_player == player; })->id;
    };
    const auto enemy = [](const sim::EncounterSnapshot& snapshot) {
        return std::find_if(snapshot.units.begin(), snapshot.units.end(),
            [](const auto& unit) { return unit.side == sim::Side::second; })->id;
    };
    const auto scout = seat(opening, 1);
    const auto patrol = seat(opening, 2);
    const auto guard = enemy(opening);
    const auto persisted = ca::load_campaign(device.read(options.slot).bytes, {});
    check(persisted && persisted.save.state.weapon_copies.size() == 3 &&
        ca::item_quantity(persisted.save.state, {1}, definition) == 4,
        "recruitment adds three tracked knives alongside the ordinary copy");
    const auto ordinary = sim::forecast_attack(opening, scout, guard, created.encounter.weapons(),
        knife, sim::ordinary_weapon_copy);
    check(ordinary && ordinary.strike_condition.copy_id == 0, "forecast can choose the ordinary copy explicitly");

    cl::BattleReport report;
    const auto apply = [&](const sim::Command& command) {
        return record(created.encounter, report, durable.apply(created.encounter, {command}));
    };
    sim::Command drop{sim::CommandType::drop_carried, scout};
    drop.carried_category = core::ContentCategory::weapon;
    drop.carried_content_id = knife;
    drop.weapon_copy_id = backup;
    if (!apply(drop)) { check(false, "drop the named backup"); return; }
    const auto pile = report.final_snapshot.ground_items.back().id;
    drop.weapon_copy_id = spare;
    if (!apply(drop)) { check(false, "leave a different knife behind"); return; }
    sim::Command strike{sim::CommandType::attack, scout, {}, guard};
    strike.weapon_id = knife;
    strike.weapon_copy_id = worn;
    if (!apply(strike)) { check(false, "strike with the worn copy"); return; }
    if (!apply({sim::CommandType::move, scout, {1, 0}}) ||
        !apply({sim::CommandType::move, patrol, {1, 1}})) {
        check(false, "move both seats in the collection phase");
        return;
    }
    sim::Command pickup{sim::CommandType::pick_up, patrol};
    pickup.ground_item_id = pile;
    if (!apply(pickup)) { check(false, "player two collects the exact backup"); return; }

    const auto checkpoint = device.read(options.slot).bytes;
    options.resume = true;
    cl::CampaignSession recovered{package, campaign_id, boards, device, options};
    begin(recovered, true);
    check(recovered.validate_restored_battle() && device.read(options.slot).bytes == checkpoint,
        "cold campaign resume verifies the exact command replay without rewriting it");
    const auto resumed = recovered.prepare_board();
    auto replayed = sim::create_encounter(resumed.encounter.encounter.definition);
    auto recovered_journal = recovered.make_battle_journal();
    if (!replayed || !recovered_journal) { check(false, "prepare the saved fight"); return; }
    cl::JournaledBattle resumed_battle(*recovered_journal);
    cl::BattleReport from_disk;
    const auto reopened = resumed_battle.open(replayed.encounter, [](const auto&, const auto&) {},
        [&](const sim::Encounter& after, const sim::CommandResult& result) { (void)record(after, from_disk, result); });
    check(reopened == cl::SessionError::none && replayed.encounter.canonical_hash() == created.encounter.canonical_hash(),
        "replay preserves high-bit copy identities, wear and ownership");
    if (reopened != cl::SessionError::none) return;
    if (!record(replayed.encounter, from_disk,
        resumed_battle.apply(replayed.encounter, {{sim::CommandType::finish_collection}}))) {
        check(false, "finish collection with an unclaimed copy");
        return;
    }
    const auto finished = device.read(options.slot).bytes;
    cl::BattleAftermath aftermath;
    device.fail_next = true;
    check(recovered.commit_battle(from_disk, aftermath) == cl::CampaignSessionError::battle_save_failed &&
        device.read(options.slot).bytes == finished && recovered.has_battle_checkpoint(),
        "a refused settlement preserves the current journal and its base save");
    check(recovered.commit_battle(from_disk, aftermath) == cl::CampaignSessionError::none &&
        !recovered.has_battle_checkpoint(), "publish settlement and clear the active journal together");
    const auto published = ca::load_campaign(device.read(options.slot).bytes, {});
    if (!published) { check(false, "decode the settled pack"); return; }
    const auto& state = published.save.state;
    auto expected = std::vector<ca::InventoryWeaponCopy>{{worn, {1}, definition, 0}, {backup, {2}, definition, 3}};
    std::sort(expected.begin(), expected.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    check(state.weapon_copies == expected && ca::item_quantity(state, {1}, definition) == 2 &&
        ca::item_quantity(state, {2}, definition) == 1,
        "settlement keeps the worn and transferred copies and abandons the uncollected one");

    cl::CampaignSession gate{package, campaign_id, boards, device, options};
    begin(gate, true);
    const auto next = gate.prepare_board();
    check(next.board.encounter_id == core::stable_content_id_v1("worn_blade/gate"), "cold-open the next authored board");
    auto next_created = sim::create_encounter(next.encounter.encounter.definition);
    auto next_journal = gate.make_battle_journal();
    if (!next_created || !next_journal) { check(false, "the next battle loads its matching packs"); return; }
    cl::JournaledBattle next_battle(*next_journal);
    const auto gate_open = next_created.encounter.snapshot();
    strike.unit_id = seat(gate_open, 2);
    strike.target_id = enemy(gate_open);
    strike.weapon_copy_id = backup;
    check(next_battle.open(next_created.encounter) == cl::SessionError::none &&
        next_battle.apply(next_created.encounter, {strike}),
        "player two can attack with the transferred knife in the next battle");
    const auto won = next_created.encounter.snapshot();
    const auto member = std::find_if(won.units.begin(), won.units.end(),
        [&](const auto& unit) { return unit.id == strike.unit_id; });
    check(member != won.units.end() && member->weapon_condition.size() == 1 &&
        member->weapon_condition.front().copy_id == backup && member->weapon_condition.front().uses == 2,
        "player two spends exactly one use of the same copy");
    const auto second_checkpoint = device.read(options.slot).bytes;
    cl::CampaignSession cold_gate{package, campaign_id, boards, device, options};
    begin(cold_gate, true);
    const auto gate_restored = cold_gate.prepare_board();
    auto gate_replay = sim::create_encounter(gate_restored.encounter.encounter.definition);
    auto gate_journal = cold_gate.make_battle_journal();
    if (!gate_replay || !gate_journal) { check(false, "prepare the second-battle checkpoint"); return; }
    cl::JournaledBattle reopened_gate(*gate_journal);
    check(reopened_gate.open(gate_replay.encounter) == cl::SessionError::none &&
        gate_replay.encounter.canonical_hash() == next_created.encounter.canonical_hash() &&
        device.read(options.slot).bytes == second_checkpoint,
        "the accepted second-battle strike replays exactly after another cold open");
}
#endif

int main() {
#ifdef GRANDLEON_WEAPON_CONDITION
    settle_worn_blades_across_battles();
#endif
    settle_an_authored_merchant_purchase();
    settle_sight_and_exploration_together();
    std::ifstream input(std::string(GRANDLEON_SOURCE_DIR)+"/tests/fixtures/campaign_projects/shop_campaign.json");
    const std::string json{std::istreambuf_iterator<char>(input),{}};
    auto parsed=gc::parse_source_project_json(json);
    check(bool(parsed),"authored shop source parses"); if(!parsed)return 1;
    auto& source=parsed.source;
    const auto engine=core::engine_version();
    const pf::Version version{engine.major,engine.minor,engine.patch};source.required_engine={version,version};
    auto compiled=gc::compile(source);check(bool(compiled),"shop compiles");if(!compiled)return 1;
    auto loaded=pf::load_mock_package(compiled.package,{version,pf::TargetProfile::desktop,0,256,100000});
    check(bool(loaded),"required shop package loads");if(!loaded)return 1;
    auto& package=loaded.package;
    const auto campaign_id=source.campaigns.front().id;
    const auto decoded=pr::load_campaign(package,campaign_id);
    check(bool(decoded),"shop metadata decodes");if(!decoded)return 1;
    const auto tonic_id=core::stable_content_id_v1("shop_tonic");
    const auto focus_id=core::stable_content_id_v1("shop_focus");
    const ca::DefinitionRef tonic{package.game_id,core::ContentCategory::item,core::stable_content_id_v1("tonic")};
    const ca::DefinitionRef focus{package.game_id,core::ContentCategory::weapon,core::stable_content_id_v1("apprentice_focus")};
    for (unsigned players : {1U,2U}) {
        Device device;cl::PackageBoards boards{package,static_cast<std::uint8_t>(players)};
        cl::CampaignSessionOptions options;options.slot="shop";options.local_players=static_cast<std::uint8_t>(players);
        cl::CampaignSession session{package,campaign_id,boards,device,options};begin(session);
        check(session.management().shop_offers.empty(),"no shop does not add an intermission");
        const auto untouched=session.save_bytes();
        check(session.buy_shop_offer({1},tonic_id).error==cl::ManagementError::unknown_offer &&
            session.save_bytes()==untouched,"offer from another node cannot be bought early");
        auto board=session.prepare_board();check(board.error==cl::CampaignSessionError::none,"real first battle prepares");
        auto battle=sim::create_encounter(board.encounter.encounter.definition);check(bool(battle),"real battle creates");if(!battle)return 1;
        const auto actor=board.encounter.binding.battle_of({1}).value;
        sim::UnitId target{};for(const auto& unit:battle.encounter.snapshot().units)if(unit.side==sim::Side::second)target=unit.id;
        sim::Command attack;attack.type=sim::CommandType::attack;attack.unit_id=actor;attack.target_id=target;
        const auto hit=battle.encounter.apply(attack);check(bool(hit),"ordinary final attack accepted");
        const auto snapshot=battle.encounter.snapshot();check(snapshot.outcome==sim::Outcome::first_side_won && !snapshot.collecting_loot,"gold-only enemy victory completes normally");
        cl::BattleReport report;report.outcome=snapshot.outcome;report.canonical_hash=battle.encounter.canonical_hash();report.final_snapshot=snapshot;report.objectives=snapshot.objectives;report.events=hit.events;
        cl::BattleAftermath aftermath;check(session.commit_battle(report,aftermath)==cl::CampaignSessionError::none,"real battle gold settles");
        check(session.save() == st::StorageError::none, "write the earned-gold checkpoint before shopping");
        auto company=session.management();check(company.gold==11 && company.shop_offers.size()==2,"next battle has earned gold and authored shop");
        check(!cl::company_can_start_directly(company),"authored shop is the only new preparation stop");
        check(session.buy_shop_offer({1},focus_id,3).error==cl::ManagementError::invalid_player,
              "an absent third shopper cannot spend the shared wallet");
        if (players == 2U) {
            check(company.roster[0].local_player == 1U && company.roster[1].local_player == 2U,
                  "preparation preserves authored army ownership");
            check(session.buy_shop_offer({2},tonic_id,1).error==cl::ManagementError::not_owner &&
                  session.buy_shop_offer({1},tonic_id,2).error==cl::ManagementError::not_owner,
                  "neither shopper may purchase for the other army");
        } else check(session.buy_shop_offer({2},tonic_id,2).error==cl::ManagementError::invalid_player,
                     "solo play does not accept a second shopper");
        const auto before=session.save_bytes();const auto disk_before=device.read("shop").bytes;
        device.fail_next=true;
        auto failed=session.buy_shop_offer({1},focus_id);
        check(failed.error==cl::ManagementError::purchase_save_failed && !failed.saved && session.save_bytes()==before && device.read("shop").bytes==disk_before,"failed save preserves wallet, stock, owner and exact disk bytes");
        check(bool(session.buy_shop_offer({1},focus_id)),"hero can own incompatible weapon from shop");
        check(session.management().gold==8,"one purchase pays exact authored price");
        const auto full=session.save_bytes();
        check(session.buy_shop_offer({1},tonic_id).error==cl::ManagementError::inventory_full && session.save_bytes()==full,"full bag refuses without spending gold or stock");
        check(session.buy_shop_offer({999},tonic_id).error==cl::ManagementError::unknown_member,"unknown buyer refused");
        check(bool(session.buy_shop_offer({2},tonic_id,static_cast<std::uint8_t>(players))) && bool(session.buy_shop_offer({2},tonic_id,static_cast<std::uint8_t>(players))),"two finite copies go directly to chosen second hero");
        check(session.management().gold==4 && session.management().shop_offers.front().remaining==0,"wallet and finite stock update together");
        const auto sold=session.save_bytes();
        check(session.buy_shop_offer({2},tonic_id,static_cast<std::uint8_t>(players)).error==cl::ManagementError::sold_out && session.save_bytes()==sold,"sold-out offer cannot spend again");
        options.resume=true;cl::CampaignSession resumed{package,campaign_id,boards,device,options};begin(resumed,true);
        check(resumed.management().gold==4 && resumed.management().shop_offers.front().remaining==0,"resume does not refill shop or refund gold");
        const auto saved=ca::load_campaign(resumed.save_bytes(), {});
        check(bool(saved),"purchased save decodes");
        check(ca::item_quantity(saved.save.state,{1},focus)==1 && ca::item_quantity(saved.save.state,{2},tonic)==2,"both recipients keep actual purchased copies after reload");
        const pr::ShopOffer expensive{focus_id,core::ContentCategory::weapon,focus.stable_id,5,0};
        const auto prepare = [&](const ca::CampaignState& state, const pr::ShopOffer& offer,
                                 bool stated=false, std::uint16_t capacity=0) {
            return grandleon::campaign_runtime::prepare_shop_purchase(state,package.game_id,
                campaign_id,saved.save.state.progress.active_node.stable_id,offer,{1},stated,capacity);
        };
        check(prepare(saved.save.state,expensive).error==grandleon::campaign_runtime::ShopError::insufficient_gold,
              "an unaffordable price cannot borrow or underflow gold");
        auto cheap=expensive;cheap.price=1;
        check(prepare(saved.save.state,cheap,true,0).error==grandleon::campaign_runtime::ShopError::inventory_full,
              "explicit zero capacity cannot accept a purchase");
        auto deceased=saved.save.state;
        for(auto& unit:deceased.units)if(unit.id==ca::PersistentEntityId{1})unit.availability=ca::Availability::dead;
        check(prepare(deceased,cheap).error==grandleon::campaign_runtime::ShopError::invalid_member,
              "dead characters cannot receive purchased equipment");
        auto unlimited=saved.save.state;
        for(auto& unit:unlimited.units)if(unit.id==ca::PersistentEntityId{1})
            for(auto& stack:unit.carried)if(stack.item==focus)stack.quantity=65535U;
        check(prepare(unlimited,cheap).error==grandleon::campaign_runtime::ShopError::inventory_full,
              "omitted capacity cannot overflow a battle stack into an unplayable kit");
        auto next=resumed.prepare_board();check(next.error==cl::CampaignSessionError::none,"purchased inventory starts next battle");
        const auto hero=next.encounter.binding.battle_of({1}).value;
        const auto& units = next.encounter.encounter.definition.units;
        const auto buyer = std::find_if(units.begin(), units.end(),
            [hero](const auto& unit) { return unit.id == hero; });
        check(buyer != units.end() && buyer->weapon_ids == std::vector<sim::ContentId>{
            core::stable_content_id_v1("traveller_blade")
        }, "a buyer inheriting class affinities can equip only the blade after acquiring a focus");
        check(resumed.buy_shop_offer({1},focus_id).error==cl::ManagementError::not_managing,"no shopping once battle is prepared");

        const auto stock_key = grandleon::campaign_runtime::shop_stock_key(
            package.game_id, campaign_id, saved.save.state.progress.active_node.stable_id, tonic_id);
        const auto finish_branch = [&](cl::CampaignSession& branch, Device& slot,
                                       const cl::CampaignSession::PreparedBoard& prepared, bool purchased) {
            if (prepared.error != cl::CampaignSessionError::none) {
                check(false, "the next battle prepares even when nobody shops");
                return;
            }
            auto encounter = sim::create_encounter(prepared.encounter.encounter.definition);
            check(bool(encounter), "create the next encounter from the resumed campaign");
            if (!encounter) return;
            cl::BattleReport result;
            if (purchased) {
                sim::Command drink{sim::CommandType::use_item, prepared.encounter.binding.battle_of({2}).value};
                drink.item_id = tonic.stable_id;
                const auto used = encounter.encounter.apply(drink);
                check(bool(used), "the buyer can actually use a purchased tonic in the next battle");
                result.events = used.events;
            }
            sim::Command finish{sim::CommandType::attack, prepared.encounter.binding.battle_of({1}).value};
            for (const auto& unit : encounter.encounter.snapshot().units) {
                if (unit.side == sim::Side::second) finish.target_id = unit.id;
            }
            const auto final_hit = encounter.encounter.apply(finish);
            result.events.insert(result.events.end(), final_hit.events.begin(), final_hit.events.end());
            result.final_snapshot = encounter.encounter.snapshot();
            result.outcome = result.final_snapshot.outcome;
            result.canonical_hash = encounter.encounter.canonical_hash();
            result.objectives = result.final_snapshot.objectives;
            check(final_hit && result.outcome == sim::Outcome::first_side_won &&
                  !result.final_snapshot.collecting_loot, "win the next battle through ordinary commands");
            cl::BattleAftermath final_aftermath;
            check(branch.commit_battle(result, final_aftermath) == cl::CampaignSessionError::none &&
                  branch.save() == st::StorageError::none, "settle and checkpoint the next victory");

            Device reopened_device;
            check(reopened_device.write(options.slot, slot.read(options.slot).bytes) == st::StorageError::none,
                  "copy the persisted victory to a fresh storage instance");
            cl::CampaignSession reopened{package, campaign_id, boards, reopened_device, options};
            begin(reopened, true);
            check(reopened.standing().kind == pr::CampaignNodeKind::terminal, "both branches complete the campaign");
            const auto final_save = ca::load_campaign(reopened.save_bytes(), {});
            check(bool(final_save), "decode the completed campaign");
            if (!final_save) return;
            const auto& state = final_save.save.state;
            const ca::DefinitionRef gold{package.game_id, core::ContentCategory::currency, core::gold_currency_id};
            std::int64_t bought{};
            check(grandleon::campaign_runtime::shop_purchase_count(state, stock_key, bought) &&
                  bought == (purchased ? 2 : 0), "battle settlement preserves the exact shop stock count");
            check(ca::item_quantity(state, {}, gold) == (purchased ? 15U : 22U),
                  "the final wallet includes both battle rewards and charges each purchase once");
            check(ca::item_quantity(state, {1}, focus) == (purchased ? 1U : 0U) &&
                  ca::item_quantity(state, {2}, tonic) == (purchased ? 1U : 0U),
                  "the final packs preserve purchase ownership and record the potion spent in combat");
        };

        finish_branch(resumed, device, next, true);
        Device skipped_slot;
        check(skipped_slot.write(options.slot, disk_before) == st::StorageError::none,
              "branch the same earned-gold checkpoint without purchases");
        cl::CampaignSession skipped{package, campaign_id, boards, skipped_slot, options};
        begin(skipped, true);
        const auto skipped_board = skipped.prepare_board();
        finish_branch(skipped, skipped_slot, skipped_board, false);
    }
    return failures?1:0;
}
