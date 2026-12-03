// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/campaign/outcome.hpp>
#include <grandleon/campaign/save.hpp>
#include <grandleon/client/session.hpp>
#include <grandleon/storage/slot_storage.hpp>

namespace grandleon::client {

inline constexpr std::uint32_t battle_merchant_journal_section = 0x4d424a31U;
inline constexpr std::uint32_t allied_sight_journal_section = 0x4e574a31U;
#ifdef GRANDLEON_WEAPON_CONDITION
inline constexpr std::uint32_t worn_blade_journal_section = 0x57424c31U;
#endif

[[nodiscard]] constexpr bool active_battle_section(std::uint32_t type) noexcept {
#ifdef GRANDLEON_WEAPON_CONDITION
    if (type == worn_blade_journal_section) return true;
#endif
    return type == battle_merchant_journal_section || type == allied_sight_journal_section;
}

struct MerchantMembers final {
    const void* context{};
    campaign::PersistentEntityId (*for_unit)(const void*, simulation::UnitId){};
};

struct BattleSlotWriter final {
    void* context{};
    storage::StorageError (*write)(void*, const std::vector<std::uint8_t>&){};
};

[[nodiscard]] inline bool has_active_battle_journal(const campaign::CampaignSave& save) noexcept {
    for (const auto& section : save.retained) {
        if (active_battle_section(section.type)) return true;
    }
    return false;
}
void remove_active_battle_journal(campaign::CampaignSave& save);

// Completed exploration is independent of the active replay journal.
[[nodiscard]] bool valid_battle_exploration(const campaign::CampaignSave& save, std::uint64_t fingerprint);
[[nodiscard]] bool read_battle_exploration(
    const campaign::CampaignSave& save, std::uint64_t fingerprint, std::uint64_t encounter,
    std::uint16_t width, std::uint16_t height, std::vector<std::uint8_t>& explored
);
[[nodiscard]] bool store_battle_exploration(
    campaign::CampaignSave& save, std::uint64_t fingerprint, std::uint64_t encounter,
    std::uint16_t width, std::uint16_t height, const std::vector<std::uint8_t>& explored
);

// Append the wallet debit and stock count before applying the inventory events.
[[nodiscard]] bool append_merchant_charges(
    const campaign::CampaignState& state, const core::BattleMerchant* offer, MerchantMembers members,
    const std::vector<simulation::Event>& events, std::vector<campaign::CampaignOutcomeOperation>& operations
);

// A prepared board owns this handle. Invalidate its generation on leaving or
// replacing the board. Company management stays closed while the journal is active.
class CampaignBattleJournal final : public BattleJournal {
public:
    CampaignBattleJournal(
        campaign::CampaignSave& live, campaign::SavePackageRequirement package, std::optional<core::BattleMerchant> offer,
        std::uint64_t package_fingerprint, std::uint8_t local_players,
        MerchantMembers members, BattleSlotWriter writer, const std::uint64_t& generation
#ifdef GRANDLEON_WEAPON_CONDITION
        , bool tracks_weapon_copies = false
#endif
    );

    [[nodiscard]] bool read(std::optional<BattleCheckpoint>& checkpoint) const override;
    [[nodiscard]] bool write(const BattleCheckpoint& checkpoint) override;
    [[nodiscard]] std::optional<BattleMerchantStatus> merchant_status(std::size_t purchases) const override;
    [[nodiscard]] simulation::CommandError authorize_purchase(
        const simulation::EncounterSnapshot& snapshot, const BattleAction& action, std::size_t purchases
    ) const override;

private:
    [[nodiscard]] bool current() const noexcept;
    [[nodiscard]] campaign::CampaignSave base_save() const;

    campaign::CampaignSave& live_;
    campaign::SavePackageRequirement package_;
    campaign::DefinitionRef node_;
    std::optional<core::BattleMerchant> offer_;
    std::uint32_t section_{};
    MerchantMembers members_;
    BattleSlotWriter writer_;
    const std::uint64_t& generation_;
    std::uint64_t prepared_generation_{};
    std::uint64_t base_fingerprint_{};
    std::uint64_t package_fingerprint_{};
    std::uint8_t local_players_{};
    bool appendable_{};
};

}  // namespace grandleon::client
