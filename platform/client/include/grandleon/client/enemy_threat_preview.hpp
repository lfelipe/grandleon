// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <vector>

namespace grandleon::client {

class EnemyThreatPreview final {
public:
    void toggle(simulation::UnitId hovered) {
        pinned_ = hovered == pinned_ ? 0U : hovered;
    }

    [[nodiscard]] simulation::UnitId pinned() const { return pinned_; }
    [[nodiscard]] const std::vector<simulation::Position>& tiles() const {
        return tiles_;
    }

    void invalidate() {
        target_ = 0U;
        tiles_.clear();
    }

    template <typename IsVisible>
    bool refresh(
        const simulation::EncounterSnapshot& snapshot,
        simulation::UnitId hovered,
        const std::vector<simulation::WeaponDefinition>& weapons,
        const std::vector<simulation::AbilityDefinition>& abilities,
        IsVisible is_visible
    ) {
        auto target = hovered;
        if (pinned_ != 0U) {
            const auto unit = std::find_if(snapshot.units.begin(), snapshot.units.end(),
                [this](const auto& candidate) { return candidate.id == pinned_; });
            if (unit == snapshot.units.end() || unit->side != simulation::Side::second ||
                !simulation::on_board(*unit)) {
                pinned_ = 0U;
            } else if (is_visible(unit->position)) {
                target = pinned_;
            }
        }
        if (target == target_) return false;
        target_ = target;
        if (target == 0U) tiles_.clear();
        else tiles_ = simulation::unit_threat_tiles(snapshot, target, weapons, abilities);
        return true;
    }

private:
    simulation::UnitId pinned_{};
    simulation::UnitId target_{};
    std::vector<simulation::Position> tiles_;
};

} // namespace grandleon::client
