// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/campaign/outcome.hpp>
#include <grandleon/core/currency.hpp>
#include <grandleon/package_runtime/campaign.hpp>
#include <grandleon/simulation/encounter.hpp>
#include <algorithm>

namespace grandleon::campaign_runtime {

#ifdef GRANDLEON_WEAPON_CONDITION
// The ordinary inventory transactions already account for quantities. The
// final packs also capture condition changes on misses and counterattacks.
template<class OwnerOf>
[[nodiscard]] inline bool append_weapon_copy_consequences(
    std::vector<campaign::CampaignOutcomeOperation>& operations,
    const campaign::CampaignState& state,
    const core::PackageId& package,
    const simulation::EncounterSnapshot& board,
    OwnerOf owner_of
) {
    if (state.weapon_copies.empty()) return true;
    std::vector<campaign::PersistentEntityId> participants;
    std::vector<campaign::InventoryWeaponCopy> worn;
    for (const auto& unit : board.units) {
        const auto owner = owner_of(unit.id);
        if (!owner.value) continue;
        participants.push_back(owner);
        for (const auto& copy : unit.weapon_condition) {
            worn.push_back({copy.copy_id, owner,
                {package, core::ContentCategory::weapon, copy.weapon_id}, copy.uses});
        }
    }
    std::sort(participants.begin(), participants.end());
    const auto took_part = [&](campaign::PersistentEntityId owner) {
        return owner.value && std::binary_search(participants.begin(), participants.end(), owner);
    };
    const auto less_id = [](const auto& copy, auto id) { return copy.id < id; };
    std::sort(worn.begin(), worn.end(), [](const auto& a, const auto& b) { return a.id < b.id; });
    const auto& opening = state.weapon_copies;
    std::uint64_t previous{};
    for (const auto& copy : worn) {
        const auto original = std::lower_bound(opening.begin(), opening.end(), copy.id, less_id);
        if (copy.id <= previous || original == opening.end() || original->id != copy.id ||
            !(original->weapon == copy.weapon) || copy.uses > original->uses || !took_part(original->owner))
            return false;
        previous = copy.id;
    }
    for (const auto& copy : opening) {
        if (!took_part(copy.owner)) continue;
        const auto final = std::lower_bound(worn.begin(), worn.end(), copy.id, less_id);
        if (final == worn.end() || final->id != copy.id)
            operations.push_back(campaign::remove_weapon_copy(copy.id));
        else if (!(copy == *final))
            operations.push_back(campaign::set_weapon_copy(*final));
    }
    return true;
}
#endif

inline void append_item_grants(
    std::vector<campaign::CampaignOutcomeOperation>& operations,
    const core::PackageId& package,
    const std::vector<package_runtime::CampaignItemGrant>& grants,
    std::uint64_t node_id
) {
    for (const auto& grant : grants) {
        if (grant.join_node_id != node_id || grant.quantity == 0U) continue;
        const bool weapon = grant.grants_a_weapon();
        const auto id = weapon ? grant.weapon_id : grant.item_id;
        if (id == 0U) continue;
        operations.push_back(campaign::add_item({}, {package,
            weapon ? core::ContentCategory::weapon : core::ContentCategory::item, id},
            grant.quantity));
    }
}

// A compact console client may retain only these events rather than a full
// combat journal. Ownership still uses exactly the same settlement rules.
[[nodiscard]] inline bool inventory_consequence_event(simulation::EventType type) noexcept {
    return type == simulation::EventType::item_used ||
        type == simulation::EventType::item_dropped ||
        type == simulation::EventType::inventory_picked_up ||
        type == simulation::EventType::inventory_purchased ||
        type == simulation::EventType::inventory_dropped ||
        type == simulation::EventType::gold_gained;
}

template<class OwnerOf>
inline void append_inventory_consequences(
    std::vector<campaign::CampaignOutcomeOperation>& operations,
    const core::PackageId& package,
    const std::vector<simulation::Event>& events,
    simulation::InventoryMode inventory_mode,
    OwnerOf claimed_by_a_member
) {
    const auto item_ref =
        [&package](simulation::ContentId item) -> campaign::DefinitionRef {
        return {package, core::ContentCategory::item, item};
    };
    for (const auto& event : events) {
        if (event.type != simulation::EventType::gold_gained || event.amount <= 0 ||
            event.content_id != core::gold_currency_id ||
            event.content_category != core::ContentCategory::currency ||
            claimed_by_a_member(event.related_unit_id).value == 0U) continue;
        operations.push_back(campaign::add_item({},
            {package, core::ContentCategory::currency, core::gold_currency_id},
            static_cast<std::uint32_t>(event.amount)));
    }
    if (inventory_mode == simulation::InventoryMode::carried) {
        // Keep the battle's transaction order: a full-bag exchange releases
        // the chosen copy before taking the replacement. Nothing here awards
        // equipment to the shared store or to a distant ally.
        for (const simulation::Event& event : events) {
            const bool used = event.type == simulation::EventType::item_used;
            const bool acquired = event.type == simulation::EventType::inventory_picked_up ||
                event.type == simulation::EventType::inventory_purchased;
            const bool dropped = event.type == simulation::EventType::inventory_dropped;
            if (!used && !acquired && !dropped) continue;
            const auto owner = claimed_by_a_member(event.unit_id);
            if (owner.value == 0U || event.content_id == 0U) continue;
            if (!used && event.amount <= 0) continue;
            const auto category = used ? core::ContentCategory::item : event.content_category;
            if (category != core::ContentCategory::item &&
                category != core::ContentCategory::weapon) continue;
            const campaign::DefinitionRef equipment{package, category, event.content_id};
            operations.push_back(acquired
                ? campaign::add_item(owner, equipment, static_cast<std::uint32_t>(event.amount))
                : campaign::consume_item(owner, equipment, used ? 1U : static_cast<std::uint32_t>(event.amount)));
        }
    } else {
    // What fell, first, so a batch that both gains and spends one identity is
    // never refused for an ordering.
    for (const simulation::Event& event : events) {
        if (event.type != simulation::EventType::item_dropped) continue;
        if (event.content_id == 0U) continue;
        if (claimed_by_a_member(event.related_unit_id).value == 0U) continue;
        operations.push_back(
            campaign::add_item({}, item_ref(event.content_id), 1U)
        );
    }
    // Then what was spent, out of the kit of whoever spent it. Exactly one per
    // event, in the order the battle recorded them.
    for (const simulation::Event& event : events) {
        if (event.type != simulation::EventType::item_used) continue;
        if (event.content_id == 0U) continue;
        const campaign::PersistentEntityId spender =
            claimed_by_a_member(event.unit_id);
        if (spender.value == 0U) continue;
        operations.push_back(
            campaign::consume_item(spender, item_ref(event.content_id), 1U)
        );
    }
    }

}

}  // namespace grandleon::campaign_runtime
