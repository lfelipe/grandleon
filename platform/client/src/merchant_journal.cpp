// SPDX-License-Identifier: MIT
#include <grandleon/client/merchant_journal.hpp>

#include <grandleon/campaign_runtime/shop.hpp>
#include <grandleon/core/currency.hpp>
#include <grandleon/core/random.hpp>

#include <algorithm>
#include <iterator>

namespace grandleon::client {
namespace {

namespace cr = campaign_runtime;
namespace sim = simulation;

constexpr std::uint32_t maximum_battle_actions = 100'000;
constexpr std::size_t encoded_battle_action_size = 74;

bool is_battle_journal(const campaign::RetainedSection& section) noexcept {
    return active_battle_section(section.type);
}

template<class T>
void write_number(std::vector<std::uint8_t>& bytes, T value) {
    const auto bits = static_cast<std::uint64_t>(value);
    for (std::size_t index = 0; index < sizeof(T); ++index) {
        bytes.push_back(static_cast<std::uint8_t>(bits >> (index * 8U)));
    }
}

class BattleReader final {
public:
    explicit BattleReader(const std::vector<std::uint8_t>& bytes) : bytes_(bytes) {}

    template<class T>
    bool read(T& value) {
        if (remaining() < sizeof(T)) return false;
        std::uint64_t bits{};
        for (std::size_t index = 0; index < sizeof(T); ++index) {
            bits |= static_cast<std::uint64_t>(bytes_[cursor_++]) << (index * 8U);
        }
        value = static_cast<T>(bits);
        return true;
    }

    [[nodiscard]] std::size_t remaining() const noexcept { return bytes_.size() - cursor_; }

    bool read_bytes(std::size_t size, std::vector<std::uint8_t>& value) {
        if (size > remaining()) return false;
        const auto start = bytes_.begin() + static_cast<std::ptrdiff_t>(cursor_);
        value.assign(start, start + static_cast<std::ptrdiff_t>(size));
        cursor_ += size;
        return true;
    }

private:
    const std::vector<std::uint8_t>& bytes_;
    std::size_t cursor_{};
};

void write_battle_action(std::vector<std::uint8_t>& bytes, const BattleAction& action,
                         [[maybe_unused]] bool tracked_weapons) {
    const auto& command = action.command;
    write_number(bytes, static_cast<std::uint8_t>(command.type));
    write_number(bytes, action.buying_player);
    write_number(bytes, command.destination.x);
    write_number(bytes, command.destination.y);
    write_number(bytes, command.unit_id);
    write_number(bytes, command.target_id);
    write_number(bytes, command.ability_id);
    write_number(bytes, command.weapon_id);
    write_number(bytes, command.item_id);
    write_number(bytes, command.ground_item_id);
    write_number(bytes, static_cast<std::uint32_t>(command.carried_category));
    write_number(bytes, command.carried_content_id);
    write_number(bytes, command.offer_id);
#ifdef GRANDLEON_WEAPON_CONDITION
    if (tracked_weapons) write_number(bytes, command.weapon_copy_id);
#endif
}

bool read_battle_action(BattleReader& reader, BattleAction& action, [[maybe_unused]] bool tracked_weapons) {
    auto& command = action.command;
    std::uint8_t type{};
    std::uint32_t category{};
    if (!reader.read(type) || type > static_cast<std::uint8_t>(sim::CommandType::receive_purchase) ||
        !reader.read(action.buying_player) || !reader.read(command.destination.x) || !reader.read(command.destination.y) ||
        !reader.read(command.unit_id) || !reader.read(command.target_id) || !reader.read(command.ability_id) ||
        !reader.read(command.weapon_id) || !reader.read(command.item_id) || !reader.read(command.ground_item_id) ||
        !reader.read(category) || !reader.read(command.carried_content_id) || !reader.read(command.offer_id)) return false;
#ifdef GRANDLEON_WEAPON_CONDITION
    if (tracked_weapons && !reader.read(command.weapon_copy_id)) return false;
#endif
    command.type = static_cast<sim::CommandType>(type);
    command.carried_category = static_cast<core::ContentCategory>(category);
    if (command.carried_category != core::ContentCategory::item && command.carried_category != core::ContentCategory::weapon) return false;
    if (command.type == sim::CommandType::receive_purchase) return action.buying_player == 1 || action.buying_player == 2;
    return action.buying_player == 0 && command.offer_id == 0;
}

struct MerchantBalance final {
    campaign::DefinitionRef gold;
    campaign::DefinitionRef stock;
    std::uint32_t funds{};
    std::int64_t sold{};
};

std::optional<MerchantBalance> merchant_balance(const campaign::CampaignState& state, const core::BattleMerchant& offer) {
    const auto& identity = state.progress.campaign;
    const campaign::DefinitionRef gold{identity.package_id, core::ContentCategory::currency, core::gold_currency_id};
    const auto stock = cr::shop_stock_key(identity.package_id, identity.stable_id, state.progress.active_node.stable_id, offer.offer_id);
    std::int64_t sold{};
    if (!cr::shop_purchase_count(state, stock, sold) || sold > offer.stock) return std::nullopt;
    return MerchantBalance{gold, stock, campaign::item_quantity(state, {}, gold), sold};
}

}  // namespace

void remove_active_battle_journal(campaign::CampaignSave& save) {
    save.retained.erase(std::remove_if(save.retained.begin(), save.retained.end(), is_battle_journal), save.retained.end());
}

#ifndef GRANDLEON_SIMULATION_WITHOUT_ALLIED_SIGHT
namespace {

constexpr std::uint32_t battle_exploration_section = 0x45585031U;

struct ExplorationRecord final {
    std::uint64_t encounter{};
    std::uint16_t width{};
    std::uint16_t height{};
    std::vector<std::uint8_t> explored;
};

bool exploration_bits_valid(const ExplorationRecord& record) {
    const auto cells = static_cast<std::size_t>(record.width) * record.height;
    return cells != 0U && cells <= sim::maximum_board_cells &&
        record.explored.size() == (cells + 7U) / 8U &&
        (cells % 8U == 0U || (record.explored.back() >> (cells % 8U)) == 0U);
}

bool is_exploration_section(const campaign::RetainedSection& section) {
    return section.type == battle_exploration_section;
}

bool load_exploration(const campaign::CampaignSave& save, std::uint64_t fingerprint,
                      std::vector<ExplorationRecord>& records) {
    const auto end = save.retained.end();
    const auto entry = std::find_if(save.retained.begin(), end, is_exploration_section);
    if (entry == end) return true;
    if (entry->schema_major != 1U || entry->schema_minor != 0U || entry->flags != 0U ||
        std::any_of(std::next(entry), end, is_exploration_section)) return false;
    BattleReader reader(entry->bytes);
    std::uint64_t package{};
    std::uint32_t count{};
    if (!reader.read(package) || package != fingerprint || !reader.read(count) ||
        count == 0U || count > reader.remaining() / 13U) return false;
    std::uint64_t previous{};
    for (std::uint32_t index = 0; index < count; ++index) {
        ExplorationRecord record;
        if (!reader.read(record.encounter) || record.encounter <= previous ||
            !reader.read(record.width) || !reader.read(record.height)) return false;
        const auto cells = static_cast<std::size_t>(record.width) * record.height;
        if (cells > sim::maximum_board_cells || !reader.read_bytes((cells + 7U) / 8U, record.explored) ||
            !exploration_bits_valid(record)) return false;
        previous = record.encounter;
        records.push_back(std::move(record));
    }
    return reader.remaining() == 0U;
}

}  // namespace

bool valid_battle_exploration(const campaign::CampaignSave& save, std::uint64_t fingerprint) {
    std::vector<ExplorationRecord> records;
    return load_exploration(save, fingerprint, records);
}

bool read_battle_exploration(
    const campaign::CampaignSave& save, std::uint64_t fingerprint, std::uint64_t encounter,
    std::uint16_t width, std::uint16_t height, std::vector<std::uint8_t>& explored
) {
    std::vector<ExplorationRecord> records;
    if (!load_exploration(save, fingerprint, records)) return false;
    const auto found = std::find_if(records.begin(), records.end(),
        [&](const auto& record) { return record.encounter == encounter; });
    if (found == records.end()) {
        explored.clear();
        return true;
    }
    if (found->width != width || found->height != height) return false;
    explored = std::move(found->explored);
    return true;
}

bool store_battle_exploration(
    campaign::CampaignSave& save, std::uint64_t fingerprint, std::uint64_t encounter,
    std::uint16_t width, std::uint16_t height, const std::vector<std::uint8_t>& explored
) {
    ExplorationRecord updated{encounter, width, height, explored};
    if (encounter == 0U || !exploration_bits_valid(updated)) return false;
    std::vector<ExplorationRecord> records;
    if (!load_exploration(save, fingerprint, records)) return false;
    const auto found = std::lower_bound(records.begin(), records.end(), encounter,
        [](const auto& record, const auto id) { return record.encounter < id; });
    if (found == records.end() || found->encounter != encounter) {
        records.insert(found, std::move(updated));
    } else {
        if (found->width != width || found->height != height) return false;
        for (std::size_t index = 0; index < explored.size(); ++index) found->explored[index] |= explored[index];
    }
    auto section = std::find_if(save.retained.begin(), save.retained.end(), is_exploration_section);
    if (section == save.retained.end())
        section = save.retained.insert(section, {battle_exploration_section, 1U, 0U, 0U, {}});
    auto& bytes = section->bytes;
    bytes.clear();
    write_number(bytes, fingerprint);
    write_number(bytes, static_cast<std::uint32_t>(records.size()));
    for (const auto& record : records) {
        write_number(bytes, record.encounter);
        write_number(bytes, record.width);
        write_number(bytes, record.height);
        bytes.insert(bytes.end(), record.explored.begin(), record.explored.end());
    }
    return true;
}
#endif

bool append_merchant_charges(
    const campaign::CampaignState& state, const core::BattleMerchant* offer, MerchantMembers members,
    const std::vector<sim::Event>& events, std::vector<campaign::CampaignOutcomeOperation>& operations
) {
    std::size_t purchases{};
    for (const auto& event : events) {
        if (event.type != sim::EventType::inventory_purchased) continue;
        if (!offer || event.amount != 1 || event.content_id != offer->item_id ||
            event.content_category != core::ContentCategory::item || !members.for_unit ||
            members.for_unit(members.context, event.unit_id).value == 0U) return false;
        ++purchases;
    }
    if (purchases == 0U) return true;
    const auto ledger = merchant_balance(state, *offer);
    if (!ledger || purchases > static_cast<std::size_t>(offer->stock - ledger->sold)) return false;
    const auto spent = static_cast<std::uint64_t>(purchases) * offer->price;
    if (spent > ledger->funds) return false;
    operations.push_back(campaign::consume_item({}, ledger->gold, static_cast<std::uint32_t>(spent)));
    operations.push_back(campaign::set_world_flag(ledger->stock,
        {campaign::WorldValueType::integer, ledger->sold + static_cast<std::int64_t>(purchases)}));
    return true;
}

CampaignBattleJournal::CampaignBattleJournal(
    campaign::CampaignSave& live, campaign::SavePackageRequirement package, std::optional<core::BattleMerchant> offer,
    std::uint64_t package_fingerprint, std::uint8_t local_players,
    MerchantMembers members, BattleSlotWriter writer, const std::uint64_t& generation
#ifdef GRANDLEON_WEAPON_CONDITION
    , bool tracks_weapon_copies
#endif
) : live_(live), package_(package), node_(live.state.progress.active_node), offer_(offer),
    section_(offer ? battle_merchant_journal_section : allied_sight_journal_section),
    members_(members), writer_(writer), generation_(generation), prepared_generation_(generation),
    package_fingerprint_(package_fingerprint), local_players_(local_players) {
#ifdef GRANDLEON_WEAPON_CONDITION
    if (tracks_weapon_copies || !live_.state.weapon_copies.empty()) section_ = worn_blade_journal_section;
#endif
    const auto bytes = campaign::save_campaign(base_save());
    const auto envelope = campaign::decode_save_envelope(bytes, {});
    appendable_ = envelope && envelope.decoded.sections.size() < campaign::SaveLimits{}.maximum_sections;
    base_fingerprint_ = core::fnv1a64_bytes(bytes.data(), bytes.size());
}

bool CampaignBattleJournal::current() const noexcept {
    return prepared_generation_ == generation_ && live_.state.progress.active_node == node_;
}

campaign::CampaignSave CampaignBattleJournal::base_save() const {
    campaign::CampaignSave base;
    base.header = live_.header;
    base.packages = {package_};
    base.state = live_.state;
    base.carried_inventory = live_.carried_inventory;
    for (const auto& section : live_.retained) {
        if (!is_battle_journal(section)) base.retained.push_back(section);
    }
    return base;
}

bool CampaignBattleJournal::read(std::optional<BattleCheckpoint>& checkpoint) const {
    if (!current()) return false;
    const auto& sections = live_.retained;
    const auto stored = std::find_if(sections.begin(), sections.end(), is_battle_journal);
    if (stored == sections.end()) {
        checkpoint.reset();
        return true;
    }
    if (stored->type != section_ || std::any_of(std::next(stored), sections.end(), is_battle_journal))
        return false;

    BattleCheckpoint decoded;
    BattleReader reader(stored->bytes);
    std::uint64_t node{}, package{}, base{};
    std::uint8_t players{};
    std::uint32_t count{};
#ifdef GRANDLEON_WEAPON_CONDITION
    const bool tracked_weapons = section_ == worn_blade_journal_section;
#else
    constexpr bool tracked_weapons = false;
#endif
    const auto action_bytes = encoded_battle_action_size + (tracked_weapons ? sizeof(std::uint64_t) : 0);
    if (stored->schema_major != 1 || stored->schema_minor != 0 || stored->flags != 0 ||
        !reader.read(node) || node != node_.stable_id ||
        !reader.read(package) || package != package_fingerprint_ ||
        !reader.read(base) || base != base_fingerprint_ ||
        !reader.read(players) || players != local_players_ ||
        !reader.read(decoded.opening_hash) || !reader.read(decoded.current_hash) ||
        !reader.read(count) || count > maximum_battle_actions ||
        reader.remaining() != count * action_bytes) return false;
    decoded.actions.resize(count);
    for (auto& action : decoded.actions) {
        if (!read_battle_action(reader, action, tracked_weapons)) return false;
    }
    checkpoint = std::move(decoded);
    return true;
}

bool CampaignBattleJournal::write(const BattleCheckpoint& checkpoint) {
    if (!current() || !appendable_ || !writer_.write || checkpoint.actions.size() > maximum_battle_actions) return false;
    auto candidate = base_save();
    auto& bytes = candidate.retained.emplace_back(
        campaign::RetainedSection{section_, 1, 0, 0, {}}).bytes;
    write_number(bytes, node_.stable_id);
    write_number(bytes, package_fingerprint_);
    write_number(bytes, base_fingerprint_);
    write_number(bytes, local_players_);
    write_number(bytes, checkpoint.opening_hash);
    write_number(bytes, checkpoint.current_hash);
    write_number(bytes, static_cast<std::uint32_t>(checkpoint.actions.size()));
#ifdef GRANDLEON_WEAPON_CONDITION
    const bool tracked_weapons = section_ == worn_blade_journal_section;
#else
    constexpr bool tracked_weapons = false;
#endif
    for (const auto& action : checkpoint.actions) {
#ifdef GRANDLEON_WEAPON_CONDITION
        if (!tracked_weapons && action.command.weapon_copy_id != 0) return false;
#endif
        write_battle_action(bytes, action, tracked_weapons);
    }
    std::sort(candidate.retained.begin(), candidate.retained.end(),
        [](const auto& left, const auto& right) { return left.type < right.type; });
    const auto encoded = campaign::save_campaign(candidate);
    if (encoded.empty() || encoded.size() > campaign::SaveLimits{}.maximum_bytes ||
        writer_.write(writer_.context, encoded) != storage::StorageError::none) return false;
    live_.packages = std::move(candidate.packages);
    live_.retained = std::move(candidate.retained);
    return true;
}

sim::CommandError CampaignBattleJournal::authorize_purchase(
    const sim::EncounterSnapshot& snapshot, const BattleAction& action, std::size_t purchases
) const {
    const auto& command = action.command;
    if (!offer_ || command.offer_id != offer_->offer_id || command.item_id != 0) return sim::CommandError::invalid_command;
    const auto buyer = std::find_if(snapshot.units.begin(), snapshot.units.end(),
        [&command](const auto& unit) { return unit.id == command.unit_id; });
    if (action.buying_player == 0 || action.buying_player > local_players_ ||
        buyer == snapshot.units.end() || buyer->side != sim::Side::first || buyer->local_player != action.buying_player ||
        !members_.for_unit || members_.for_unit(members_.context, command.unit_id).value == 0U) {
        return sim::CommandError::purchase_wrong_seat;
    }
    const auto status = merchant_status(purchases);
    if (!status) return sim::CommandError::invalid_command;
    if (status->remaining == 0) return sim::CommandError::purchase_sold_out;
    if (status->gold < offer_->price) return sim::CommandError::purchase_insufficient_gold;
    return sim::CommandError::none;
}

std::optional<BattleMerchantStatus> CampaignBattleJournal::merchant_status(std::size_t purchases) const {
    if (!current() || !offer_) return std::nullopt;
    const auto ledger = merchant_balance(live_.state, *offer_);
    if (!ledger || purchases > static_cast<std::size_t>(offer_->stock - ledger->sold)) return std::nullopt;
    const auto spent = static_cast<std::uint64_t>(purchases) * offer_->price;
    if (spent > ledger->funds) return std::nullopt;
    return BattleMerchantStatus{*offer_, static_cast<std::uint32_t>(ledger->funds - spent),
        static_cast<std::uint16_t>(offer_->stock - ledger->sold - static_cast<std::int64_t>(purchases))};
}

}  // namespace grandleon::client
