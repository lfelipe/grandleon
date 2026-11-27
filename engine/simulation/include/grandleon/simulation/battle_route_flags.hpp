// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/simulation/encounter.hpp>

namespace grandleon::simulation {

enum class BattleRouteFlagKind : std::uint8_t { boolean = 1, integer = 2 };

struct BattleRouteFlag final {
    ContentId id;
    BattleRouteFlagKind kind;
    std::int64_t value;
};

// Both saved and one-sitting campaigns read the same authored event identities.
template <typename Emit>
void visit_battle_route_flags(const Event& event, Emit emit) {
    if (event.type == EventType::hidden_item_found && event.world_flag != 0) {
        emit(BattleRouteFlag{event.world_flag, BattleRouteFlagKind::boolean, 1});
    }
    if (event.type == EventType::unit_talked && event.content_id != 0) {
        emit(BattleRouteFlag{event.content_id, BattleRouteFlagKind::boolean, 1});
        if (event.world_flag != 0) {
            emit(BattleRouteFlag{event.world_flag, BattleRouteFlagKind::integer, event.reply});
        }
    }
}

}  // namespace grandleon::simulation
