// SPDX-License-Identifier: MIT
#include <grandleon/campaign/save.hpp>
#include <grandleon/campaign_runtime/shop.hpp>
#include <grandleon/simulation/encounter.hpp>
#include <grandleon/storage/filesystem_storage.hpp>

#include <algorithm>
#include <array>
#include <barrier>
#include <cstdlib>
#include <exception>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

namespace ca = grandleon::campaign;
namespace core = grandleon::core;
namespace cr = grandleon::campaign_runtime;
namespace sim = grandleon::simulation;
namespace st = grandleon::storage;

namespace {

constexpr core::PackageId package{1};
constexpr std::uint32_t journal_section = 4242;
constexpr std::size_t journal_header_size = 2 + sizeof(std::uint64_t);
constexpr std::uint64_t campaign_id = 1;
constexpr std::uint64_t node_id = 2;
constexpr sim::Position merchant{2, 1};
constexpr ca::DefinitionRef gold{package, core::ContentCategory::currency, core::gold_currency_id};
constexpr ca::DefinitionRef potion{package, core::ContentCategory::item, 3};
constexpr ca::DefinitionRef ration{package, core::ContentCategory::item, 4};
constexpr ca::DefinitionRef infantry{package, core::ContentCategory::unit_type, 5};
constexpr ca::DefinitionRef ford{package, core::ContentCategory::encounter, 6};
constexpr grandleon::package_runtime::ShopOffer offer{7, potion.category, potion.stable_id, 6, 1};

void check(bool condition, std::string_view message) {
    if (!condition) throw std::runtime_error(std::string(message));
}

struct Request {
    std::uint8_t seat{};
    std::uint8_t buyer{};
    std::uint8_t id{};

    bool operator==(const Request&) const = default;
};

struct Move {
    std::uint8_t seat{};
    std::uint8_t hero{};
    sim::Position destination{};
};

enum class JournalEntry : std::uint8_t { move = 1, purchase = 2 };

enum class Result {
    accepted, duplicate, wrong_seat, unavailable, out_of_reach, full, sold_out, no_gold, save_failed,
    invalid_move,
};
enum class Layout : std::uint8_t { regular, full_pack, out_of_reach };

std::string_view describe(Result result) {
    switch (result) {
        case Result::accepted: return "Confirm purchase";
        case Result::duplicate: return "Purchase already confirmed";
        case Result::wrong_seat: return "This hero belongs to another player";
        case Result::unavailable: return "The buyer cannot act";
        case Result::out_of_reach: return "Move adjacent to the merchant";
        case Result::full: return "The buyer's pack is full";
        case Result::sold_out: return "Sold out";
        case Result::no_gold: return "Not enough gold";
        case Result::save_failed: return "Save failed. Gold, stock and action are unchanged";
        case Result::invalid_move: return "That move is unavailable";
    }
    throw std::logic_error("unexpected purchase result");
}

sim::Encounter create_board(unsigned players, Layout layout) {
    sim::EncounterDefinition board;
    board.width = 5;
    board.height = 3;
    board.random_seed = 1;
    board.terrain.resize(15, sim::Terrain::open);
    board.turn_order = sim::TurnOrder::side_blocks;
    board.inventory_mode = sim::InventoryMode::carried;
    board.items = {{potion.stable_id, sim::ItemKind::restore, 5},
                   {ration.stable_id, sim::ItemKind::restore, 1}};
    sim::UnitDefinition unit;
    unit.id = 1;
    unit.unit_type_id = infantry.stable_id;
    unit.position = layout == Layout::out_of_reach ? sim::Position{0, 1} : sim::Position{1, 1};
    unit.health = 12;
    unit.strength = 2;
    unit.movement = 2;
    unit.action_points = 2;
    unit.acts_after_attacking = true;
    unit.states_carry_capacity = true;
    unit.carry_capacity = 1;
    unit.local_player = 1;
    if (layout == Layout::full_pack) unit.carried_inventory = {{ration.category, ration.stable_id, 1}};
    board.units.push_back(unit);
    unit.carried_inventory.clear();
    if (players == 2) {
        unit.id = 2;
        unit.position = layout == Layout::out_of_reach ? sim::Position{4, 1} : sim::Position{3, 1};
        unit.local_player = 2;
        board.units.push_back(unit);
    }
    unit.id = 3;
    unit.position = {4, 2};
    unit.side = sim::Side::second;
    unit.local_player = 0;
    board.units.push_back(unit);
    auto created = sim::create_encounter(board);
    check(static_cast<bool>(created), "create the native board");
    return std::move(created.encounter);
}

void record_board_hash(ca::CampaignSave& save, const sim::Encounter& battle) {
    auto& journal = save.retained.front().bytes;
    const auto hash = battle.canonical_hash();
    for (std::size_t byte = 0; byte < sizeof(hash); ++byte) {
        journal[2 + byte] = static_cast<std::uint8_t>(hash >> (8 * byte));
    }
}

ca::CampaignSave starting_save(std::uint8_t players, Layout layout, const sim::Encounter& battle) {
    ca::CampaignState state;
    std::vector<ca::CampaignOutcomeOperation> operations{
        ca::recruit_unit({1}, infantry), ca::add_item({}, gold, 10),
    };
    if (layout == Layout::full_pack) operations.push_back(ca::add_item({1}, ration, 1));
    if (players == 2) operations.push_back(ca::recruit_unit({2}, infantry));
    check(static_cast<bool>(ca::apply_outcome(state, ca::make_outcome_batch({ford, 0, 0}, std::move(operations)))),
          "create the campaign wallet and roster");
    auto save = ca::make_campaign_save(std::move(state), {{package, 1}});
    save.carried_inventory = true;
    auto& journal = save.retained.emplace_back();
    journal.type = journal_section;
    journal.schema_major = 2;
    journal.bytes.resize(journal_header_size);
    journal.bytes[0] = players;
    journal.bytes[1] = static_cast<std::uint8_t>(layout);
    record_board_hash(save, battle);
    return save;
}

bool owns_hero(unsigned players, std::uint8_t seat, std::uint8_t hero) {
    return seat != 0 && seat <= players && hero == seat;
}

bool apply_move(sim::Encounter& battle, ca::CampaignSave& save, unsigned players, Move move) {
    if (!owns_hero(players, move.seat, move.hero) || move.destination == merchant ||
        !battle.apply({sim::CommandType::move, move.hero, move.destination})) return false;
    auto& journal = save.retained.front().bytes;
    journal.insert(journal.end(), {static_cast<std::uint8_t>(JournalEntry::move), move.seat, move.hero,
        static_cast<std::uint8_t>(move.destination.x), static_cast<std::uint8_t>(move.destination.y)});
    record_board_hash(save, battle);
    return true;
}

bool receive(sim::Encounter& battle, Request request) {
    sim::Command command{sim::CommandType::receive_purchase, request.buyer};
    command.item_id = potion.stable_id;
    return static_cast<bool>(battle.apply(command));
}

std::int64_t stock(const ca::CampaignState& state) {
    std::int64_t count{};
    check(cr::shop_purchase_count(state, cr::shop_stock_key(package, campaign_id, node_id, offer.id), count) &&
          count <= offer.stock, "load the shared stock count");
    return offer.stock - count;
}

struct Quote {
    Result result{};
    cr::ShopPurchase purchase;
};

Quote quote(const sim::Encounter& battle, const ca::CampaignState& state, unsigned players, Request request) {
    const auto snapshot = battle.snapshot();
    const auto actor = std::ranges::find(snapshot.units, request.buyer, &sim::UnitSnapshot::id);
    if (request.id == 0 || !owns_hero(players, request.seat, request.buyer) ||
        actor == snapshot.units.end() || actor->local_player != request.seat) return {Result::wrong_seat, {}};
    if (!sim::on_board(*actor) || snapshot.deploying || snapshot.collecting_loot ||
        snapshot.outcome != sim::Outcome::ongoing || actor->side != snapshot.active_side ||
        sim::action_points_left(snapshot, actor->id) == 0) return {Result::unavailable, {}};
    if (std::abs(actor->position.x - merchant.x) + std::abs(actor->position.y - merchant.y) != 1) {
        return {Result::out_of_reach, {}};
    }
    auto purchase = cr::prepare_shop_purchase(state, package, campaign_id, node_id, offer,
        {request.buyer}, actor->states_carry_capacity, actor->carry_capacity);
    switch (purchase.error) {
        case cr::ShopError::none: return {Result::accepted, std::move(purchase)};
        case cr::ShopError::sold_out: return {Result::sold_out, {}};
        case cr::ShopError::insufficient_gold: return {Result::no_gold, {}};
        case cr::ShopError::inventory_full: return {Result::full, {}};
        default: throw std::runtime_error("invalid authored merchant offer or campaign state");
    }
}

void apply_purchase(sim::Encounter& battle, ca::CampaignSave& save, Request request, cr::ShopPurchase purchase) {
    check(receive(battle, request), "deliver the potion through the native action gate");
    const auto batch = ca::make_outcome_batch(
        {ford, battle.canonical_hash(), request.id}, std::move(purchase.operations));
    check(static_cast<bool>(ca::apply_outcome(save.state, batch)), "stage gold, pack and stock together");
    auto& journal = save.retained.front().bytes;
    journal.insert(journal.end(), {static_cast<std::uint8_t>(JournalEntry::purchase),
        request.seat, request.buyer, request.id});
    record_board_hash(save, battle);
}

bool replay_journal(std::span<const std::uint8_t> journal, sim::Encounter& battle,
                    ca::CampaignSave& save, unsigned players, Request& receipt) {
    while (!journal.empty()) {
        switch (static_cast<JournalEntry>(journal[0])) {
            case JournalEntry::move:
                if (journal.size() < 5 ||
                    !apply_move(battle, save, players, {journal[1], journal[2], {journal[3], journal[4]}})) return false;
                journal = journal.subspan(5);
                break;
            case JournalEntry::purchase: {
                if (journal.size() < 4 || receipt.id != 0) return false;
                receipt = {journal[1], journal[2], journal[3]};
                auto priced = quote(battle, save.state, players, receipt);
                if (priced.result != Result::accepted) return false;
                apply_purchase(battle, save, receipt, std::move(priced.purchase));
                journal = journal.subspan(4);
                break;
            }
            default: return false;
        }
    }
    return true;
}

class Host {
public:
    explicit Host(std::uint8_t players, Layout layout = Layout::regular)
        : players_(players), layout_(layout), battle_(create_board(players, layout)),
          save_(starting_save(players, layout, battle_)) {}

    void browse(Request request) const {
        std::lock_guard guard(mutex_);
        std::cout << "Market Ford | Player " << unsigned(request.seat) << " / Hero " << unsigned(request.buyer)
                  << " | Gold " << ca::item_quantity(save_.state, {}, gold)
                  << " | Potion " << offer.price << " gold | Stock " << stock(save_.state)
                  << " | " << describe(quote(battle_, save_.state, players_, request).result) << '\n';
    }

    void present(Request request, std::string_view status = {}) const {
        std::lock_guard guard(mutex_);
        const auto snapshot = battle_.snapshot();
        const Result available = quote(battle_, save_.state, players_, request).result;
        const auto message = status.empty() ? describe(available) : status;
        std::cout << "{\"wallet\":" << ca::item_quantity(save_.state, {}, gold)
                  << ",\"price\":" << offer.price << ",\"stock\":" << stock(save_.state)
                  << ",\"can_buy\":" << (available == Result::accepted ? "true" : "false")
                  << ",\"message\":" << std::quoted(message)
                  << ",\"battle_hash\":\"" << battle_.canonical_hash() << "\""
                  << ",\"board\":{\"width\":" << snapshot.width << ",\"height\":" << snapshot.height
                  << ",\"merchant_x\":" << merchant.x << ",\"merchant_y\":" << merchant.y << "},\"heroes\":[";
        for (std::uint8_t seat = 1; seat <= players_; ++seat) {
            const auto hero = std::ranges::find(snapshot.units, seat, &sim::UnitSnapshot::id);
            if (seat > 1) std::cout << ',';
            std::cout << "{\"seat\":" << unsigned(seat) << ",\"id\":" << hero->id
                      << ",\"x\":" << hero->position.x << ",\"y\":" << hero->position.y
                      << ",\"actions\":" << unsigned(sim::action_points_left(snapshot, hero->id))
                      << ",\"potions\":" << ca::item_quantity(save_.state, {seat}, potion) << ",\"moves\":[";
            bool first = true;
            for (const auto tile : sim::reachable_tiles(snapshot, hero->id)) {
                if (tile == merchant) continue;
                if (!first) std::cout << ',';
                first = false;
                std::cout << '[' << tile.x << ',' << tile.y << ']';
            }
            std::cout << "]}";
        }
        std::cout << "]}" << std::endl;
    }

    Result buy(Request request, st::SlotStorage& device, std::string_view slot) {
        std::lock_guard guard(mutex_);
        if (receipt_.id != 0 && receipt_ == request) return Result::duplicate;
        auto priced = quote(battle_, save_.state, players_, request);
        if (priced.result != Result::accepted) return priced.result;
        auto next_battle = battle_;
        auto next_save = save_;
        apply_purchase(next_battle, next_save, request, std::move(priced.purchase));
        if (!publish(std::move(next_battle), std::move(next_save), device, slot)) return Result::save_failed;
        receipt_ = request;
        return Result::accepted;
    }

    Result move(Move move, st::SlotStorage& device, std::string_view slot) {
        std::lock_guard guard(mutex_);
        if (!owns_hero(players_, move.seat, move.hero)) return Result::wrong_seat;
        auto next_battle = battle_;
        auto next_save = save_;
        if (!apply_move(next_battle, next_save, players_, move)) return Result::invalid_move;
        return publish(std::move(next_battle), std::move(next_save), device, slot)
            ? Result::accepted : Result::save_failed;
    }

    void checkpoint(st::SlotStorage& device, std::string_view slot) const {
        std::lock_guard guard(mutex_);
        const auto bytes = ca::save_campaign(save_);
        check(!bytes.empty() && device.write(slot, bytes) == st::StorageError::none, "write the starting checkpoint");
    }

    bool reopen(const st::SlotStorage& device, std::string_view slot) {
        std::lock_guard guard(mutex_);
        const auto read = device.read(slot);
        if (!read) return false;
        const auto loaded = ca::load_campaign(read.bytes, {});
        if (!loaded || loaded.save.packages != save_.packages) return false;
        const auto& retained = loaded.save.retained;
        if (retained.size() != 1 || retained.front().type != journal_section ||
            retained.front().schema_minor != 0) return false;
        const auto& journal = retained.front().bytes;
        if (journal.size() < 2 || journal[0] != players_ ||
            journal[1] != static_cast<std::uint8_t>(layout_)) return false;
        auto next_battle = create_board(players_, layout_);
        auto next_save = starting_save(players_, layout_, next_battle);
        Request request{};
        if (retained.front().schema_major == 1) {
            // The earlier sandbox saved at most one purchase from the opening board.
            if (journal.size() == 5) {
                const std::array entry{static_cast<std::uint8_t>(JournalEntry::purchase),
                    journal[2], journal[3], journal[4]};
                if (!replay_journal(entry, next_battle, next_save, players_, request)) return false;
            } else if (journal.size() != 2) return false;
            auto legacy_save = next_save;
            legacy_save.retained.front().schema_major = 1;
            legacy_save.retained.front().bytes = journal;
            if (legacy_save != loaded.save) return false;
        } else {
            if (retained.front().schema_major != 2 || journal.size() < journal_header_size ||
                !replay_journal(std::span(journal).subspan(journal_header_size), next_battle, next_save, players_, request) ||
                next_save != loaded.save) return false;
        }
        battle_ = std::move(next_battle);
        save_ = std::move(next_save);
        receipt_ = request;
        return true;
    }

    std::uint64_t hash() const {
        std::lock_guard guard(mutex_);
        return battle_.canonical_hash();
    }
    Request receipt() const {
        std::lock_guard guard(mutex_);
        return receipt_;
    }

    void verify(Request expected, bool walked = false) const {
        std::lock_guard guard(mutex_);
        const bool sold = expected.id != 0;
        check(receipt_ == expected && stock(save_.state) == (sold ? 0 : 1) &&
              ca::item_quantity(save_.state, {}, gold) == (sold ? 4U : 10U), "wallet and stock agree with the receipt");
        const auto snapshot = battle_.snapshot();
        for (std::uint8_t seat = 1; seat <= players_; ++seat) {
            const bool bought = sold && seat == expected.buyer;
            const auto actions = 2U - static_cast<unsigned>(bought) - static_cast<unsigned>(walked);
            const auto unit = std::ranges::find(snapshot.units, seat, &sim::UnitSnapshot::id);
            const auto held = std::ranges::find(unit->carried_inventory, potion.stable_id, &sim::CarriedStack::content_id);
            check(ca::item_quantity(save_.state, {seat}, potion) == (bought ? 1U : 0U) &&
                  (held != unit->carried_inventory.end()) == bought &&
                  sim::action_points_left(snapshot, seat) == actions,
                  "the correct buyer paid one native action and carries the saved item");
            if (actions > 0) {
                sim::Command use{sim::CommandType::use_item, seat};
                use.item_id = potion.stable_id;
                auto preview = battle_;
                check(static_cast<bool>(preview.apply(use)) == bought, "only the buyer can use the potion in the live encounter");
            }
        }
    }

private:
    bool publish(sim::Encounter next_battle, ca::CampaignSave next_save,
                 st::SlotStorage& device, std::string_view slot) {
        const auto bytes = ca::save_campaign(next_save);
        if (bytes.empty() || device.write(slot, bytes) != st::StorageError::none) return false;
        battle_ = std::move(next_battle);
        save_ = std::move(next_save);
        return true;
    }

    std::uint8_t players_;
    Layout layout_;
    sim::Encounter battle_;
    ca::CampaignSave save_;
    Request receipt_;
    mutable std::mutex mutex_;
};

void trial(std::uint8_t players, st::FilesystemSlotStorage& device) {
    constexpr Request first{1, 1, 11};
    constexpr Request second{2, 2, 12};
    const bool coop = players == 2;
    const auto slot = coop ? "market-ford-coop" : "market-ford-solo";
    Host host(players);
    host.checkpoint(device, slot);
    const auto before = device.read(slot).bytes;
    const auto original_hash = host.hash();
    host.browse(first); // Browse and Back perform no transaction.
    check(host.hash() == original_hash && device.read(slot).bytes == before, "cancelling leaves all state unchanged");
    Host packed(players, Layout::full_pack);
    const auto packed_hash = packed.hash();
    packed.browse(first);
    check(packed.buy(first, device, slot) == Result::full && packed.hash() == packed_hash &&
          device.read(slot).bytes == before,
          "a full pack cannot consume stock, an action or gold");
    packed.verify({});
    Host distant(players, Layout::out_of_reach);
    const auto distant_hash = distant.hash();
    distant.browse(first);
    check(distant.buy(first, device, slot) == Result::out_of_reach && distant.hash() == distant_hash &&
          device.read(slot).bytes == before, "a nonadjacent unit cannot spend an action on a purchase");
    distant.verify({});
    check(host.buy({2, 1, 13}, device, slot) == Result::wrong_seat, "only the owning controller can buy");

    st::FilesystemSlotStorage bounded(device.root(), {before.size(), 1U << 20U, 4});
    check(host.buy(first, bounded, slot) == Result::save_failed &&
          host.hash() == original_hash && device.read(slot).bytes == before,
          "a checkpoint that cannot fit leaves the previous board and disk intact");
    host.verify({});
    const st::FilesystemSlotStorage fresh(device.root());
    Host prior(players);
    check(prior.reopen(fresh, slot), "reopen the pre-purchase checkpoint after a failed write");
    prior.verify({});
    check(prior.hash() == original_hash, "a fresh resume sees the board from before the refused write");

    if (coop) {
        std::barrier start(3);
        std::array<Result, 2> results{};
        std::array<std::exception_ptr, 2> errors{};
        const auto buy_together = [&](Request request, std::size_t index) {
            start.arrive_and_wait();
            try {
                results[index] = host.buy(request, device, slot);
            } catch (...) {
                errors[index] = std::current_exception();
            }
        };
        std::jthread one(buy_together, first, 0);
        std::jthread two(buy_together, second, 1);
        start.arrive_and_wait();
        one.join();
        two.join();
        for (const auto& error : errors) if (error) std::rethrow_exception(error);
        check(std::ranges::count(results, Result::accepted) == 1 &&
              std::ranges::count(results, Result::sold_out) == 1, "two valid simultaneous buyers share the last potion");
    } else {
        check(host.buy(first, device, slot) == Result::accepted, "the retry buys the potion");
    }
    const auto accepted = host.receipt();
    host.verify(accepted);
    Host resumed(players);
    check(resumed.reopen(fresh, slot), "reopen the combined checkpoint after settlement");
    resumed.verify(accepted);
    const auto settled = device.read(slot).bytes;
    check(resumed.hash() == host.hash() && resumed.buy(accepted, device, slot) == Result::duplicate &&
          device.read(slot).bytes == settled, "resume reconstructs the board and a lost acknowledgment cannot charge twice");
    if (coop) {
        Host solo(1);
        check(!solo.reopen(fresh, slot), "a co-op checkpoint cannot be loaded into a solo trial");
        auto changed = ca::load_campaign(settled, {});
        check(static_cast<bool>(changed), "decode the settled save for the mismatch test");
        const auto other = accepted == first ? second : first;
        auto& journal = changed.save.retained.front().bytes;
        journal[journal_header_size + 1] = other.seat;
        journal[journal_header_size + 2] = other.buyer;
        journal[journal_header_size + 3] = other.id;
        const auto changed_bytes = ca::save_campaign(changed.save);
        check(!changed_bytes.empty() && device.write("market-ford-mismatch", changed_bytes) == st::StorageError::none,
              "write a structurally valid save with the wrong buyer on its receipt");
        check(!resumed.reopen(fresh, "market-ford-mismatch") && resumed.hash() == host.hash(),
              "reject the inconsistent receipt before replacing the live state");
        resumed.verify(accepted);
    }
    std::cout << "MARKET_FORD_PASS players=" << unsigned(players) << " buyer=" << unsigned(accepted.buyer)
              << " initial_bytes=" << before.size() << " checkpoint_bytes=" << settled.size() << '\n';
}

void approach_trial(std::uint8_t players, st::FilesystemSlotStorage& device) {
    constexpr auto first = Request{1, 1, 21};
    constexpr auto approach = Move{1, 1, {1, 1}};
    const auto buyer = players == 2 ? Request{2, 2, 22} : first;
    const auto slot = players == 2 ? "market-ford-approach-coop" : "market-ford-approach-solo";
    Host host(players, Layout::out_of_reach);
    host.checkpoint(device, slot);
    const auto initial = device.read(slot).bytes;
    const auto initial_hash = host.hash();
    check(host.buy(buyer, device, slot) == Result::out_of_reach &&
          host.move({2, 1, approach.destination}, device, slot) == Result::wrong_seat &&
          host.move({1, 1, {4, 0}}, device, slot) == Result::invalid_move &&
          host.hash() == initial_hash && device.read(slot).bytes == initial,
          "invalid purchases and movement cannot change the opening checkpoint");
    st::FilesystemSlotStorage bounded(device.root(), {initial.size(), 1U << 20U, 4});
    check(host.move(approach, bounded, slot) == Result::save_failed &&
          host.hash() == initial_hash && device.read(slot).bytes == initial,
          "an unsuccessful movement write preserves position and the move allowance");
    check(host.move(approach, device, slot) == Result::accepted && host.hash() != initial_hash,
          "the distant hero enters merchant range using an ordinary move");
    if (players == 2) {
        check(host.move({2, 2, {3, 1}}, device, slot) == Result::accepted,
              "the co-op buyer approaches the merchant as well");
    }
    const auto walked = device.read(slot).bytes;
    const auto walked_hash = host.hash();
    const st::FilesystemSlotStorage fresh(device.root());
    Host resumed(players, Layout::out_of_reach);
    check(resumed.reopen(fresh, slot) && resumed.hash() == walked_hash &&
          resumed.move(approach, device, slot) == Result::invalid_move && device.read(slot).bytes == walked,
          "fresh resume restores the move history and refuses a second walk");
    st::FilesystemSlotStorage walk_only(device.root(), {walked.size(), 1U << 20U, 4});
    check(resumed.buy(buyer, walk_only, slot) == Result::save_failed &&
          resumed.hash() == walked_hash && device.read(slot).bytes == walked,
          "a refused purchase keeps the buyer's earlier moves");
    check(resumed.buy(buyer, device, slot) == Result::accepted, "buy the last potion after resuming movement");
    resumed.verify(buyer, true);
    Host settled(players, Layout::out_of_reach);
    check(settled.reopen(fresh, slot) && settled.hash() == resumed.hash(), "resume walks followed by the purchase");
    settled.verify(buyer, true);
    const auto checkpoint = device.read(slot).bytes;

    auto changed = ca::load_campaign(checkpoint, {});
    check(static_cast<bool>(changed), "decode the walked checkpoint for the mismatch test");
    changed.save.retained.front().bytes[journal_header_size + 4] = 0;
    const auto wrong_route = ca::save_campaign(changed.save);
    check(!wrong_route.empty() && device.write("market-ford-wrong-route", wrong_route) == st::StorageError::none &&
          !settled.reopen(fresh, "market-ford-wrong-route") && settled.hash() == resumed.hash(),
          "reject a changed route without replacing the live purchase");
    std::cout << "MARKET_FORD_APPROACH_PASS players=" << unsigned(players)
              << " walked_bytes=" << walked.size() << " checkpoint_bytes=" << checkpoint.size() << '\n';
}

void session(std::uint8_t players, bool resume, st::FilesystemSlotStorage& device) {
    const auto slot = players == 2 ? "market-ford-coop" : "market-ford-solo";
    Host host(players);
    if (resume) check(host.reopen(device, slot), "could not reopen the Market Ford checkpoint");
    else host.checkpoint(device, slot);
    host.present({1, 1, 1});
    std::string line;
    while (std::getline(std::cin, line)) {
        std::istringstream command(line);
        std::string verb, extra;
        unsigned seat{}, buyer{}, id{};
        command >> verb;
        if (verb == "quit") break;
        if (verb == "move") {
            sim::Position destination;
            if (!(command >> seat >> buyer >> destination.x >> destination.y) ||
                (command >> extra) || seat > 255 || buyer > 255) {
                std::cout << "{\"error\":\"Invalid Market Ford move\"}" << std::endl;
                continue;
            }
            const Request actor{static_cast<std::uint8_t>(seat), static_cast<std::uint8_t>(buyer), 1};
            const auto result = host.move({actor.seat, actor.buyer, destination}, device, slot);
            const auto message = result == Result::save_failed ? std::string_view("Save failed. Position is unchanged")
                : result == Result::accepted ? std::string_view{} : describe(result);
            host.present(actor, message);
            continue;
        }
        if (!(command >> seat >> buyer >> id) || (command >> extra) || seat > 255 || buyer > 255 || id > 255) {
            std::cout << "{\"error\":\"Invalid Market Ford request\"}" << std::endl;
            continue;
        }
        const Request request{
            static_cast<std::uint8_t>(seat), static_cast<std::uint8_t>(buyer), static_cast<std::uint8_t>(id)
        };
        if (verb == "inspect") host.present(request);
        else if (verb == "buy") {
            const auto result = host.buy(request, device, slot);
            host.present(request, result == Result::accepted ? std::string_view("Purchase complete") : describe(result));
        }
        else if (verb == "buy_refused_write") {
            const auto previous = device.read(slot);
            check(static_cast<bool>(previous), "read the trial checkpoint before simulating the full slot");
            st::FilesystemSlotStorage bounded(device.root(), {previous.bytes.size(), 1U << 20U, 4});
            host.present(request, describe(host.buy(request, bounded, slot)));
        } else std::cout << "{\"error\":\"Unknown Market Ford request\"}" << std::endl;
    }
}

} // namespace

int main(int argc, char** argv) {
    const bool session_flag = argc > 1 && std::string_view(argv[1]) == "--session";
    const bool interactive = session_flag && argc == 5 &&
        (std::string_view(argv[3]) == "1" || std::string_view(argv[3]) == "2") &&
        (std::string_view(argv[4]) == "new" || std::string_view(argv[4]) == "resume");
    if (!interactive && (argc != 2 || session_flag)) {
        std::cerr << "Usage: market-ford-trial SCRATCH_SAVE_DIRECTORY\n"
                     "       market-ford-trial --session SCRATCH_SAVE_DIRECTORY 1|2 new|resume\n";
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
        approach_trial(1, saves);
        approach_trial(2, saves);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "MARKET_FORD_FAIL " << error.what() << '\n';
        return 1;
    }
}
