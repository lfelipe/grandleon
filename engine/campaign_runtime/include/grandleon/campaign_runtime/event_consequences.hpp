// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/campaign/outcome.hpp>
#include <grandleon/simulation/battle_route_flags.hpp>

namespace grandleon::campaign_runtime {

[[nodiscard]] inline bool route_consequence_event(simulation::EventType type) noexcept {
    return type == simulation::EventType::hidden_item_found ||
        type == simulation::EventType::unit_talked;
}

inline void append_event_consequences(
    std::vector<campaign::CampaignOutcomeOperation>& operations,
    const core::PackageId& package,
    const std::vector<simulation::Event>& events
) {
    // Routes read the authored identities of battlefield events. Those flags
    // belong to the campaign even when the actor is a temporary ally.
    for (const simulation::Event& event : events) {
        simulation::visit_battle_route_flags(event, [&](const auto& flag) {
            operations.push_back(campaign::set_world_flag(
                {package, core::ContentCategory::world_flag, flag.id},
                {flag.kind == simulation::BattleRouteFlagKind::boolean
                     ? campaign::WorldValueType::boolean : campaign::WorldValueType::integer,
                 flag.value}
            ));
        });
    }
}

}  // namespace grandleon::campaign_runtime
