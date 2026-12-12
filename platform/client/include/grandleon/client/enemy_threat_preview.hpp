// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <vector>

namespace grandleon::client {

class EnemyThreatPreview final {
public:
    void toggle(simulation::UnitId hovered) {
        if (hovered != 0U) {
            all_ = false;
            all_current_ = false;
            pinned_ = hovered == pinned_ ? 0U : hovered;
            if (pinned_ == 0U) invalidate();
        } else {
            pinned_ = 0U;
            invalidate();
        }
    }

    [[nodiscard]] simulation::UnitId pinned() const { return pinned_; }
    [[nodiscard]] bool showing_all() const { return all_; }

    void toggle_all() {
        pinned_ = 0U;
        all_ = !all_;
        invalidate();
    }

    void clear() {
        pinned_ = 0U;
        all_ = false;
        invalidate();
    }
    [[nodiscard]] const std::vector<simulation::Position>& tiles() const {
        return tiles_;
    }

    void invalidate() {
        target_ = 0U;
        tiles_.clear();
        all_current_ = false;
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
        if (all_) {
            if (all_current_) return false;
            all_current_ = true;
            for (const auto& enemy : snapshot.units) {
                if (enemy.side != simulation::Side::second || !simulation::on_board(enemy) ||
                    !is_visible(enemy.position)) continue;
                const auto reach = simulation::unit_threat_tiles(snapshot, enemy.id, weapons, abilities);
                for (const auto tile : reach) {
                    if (is_visible(tile) && std::find(tiles_.begin(), tiles_.end(), tile) == tiles_.end())
                        tiles_.push_back(tile);
                }
            }
            return true;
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
    bool all_{};
    bool all_current_{};
    std::vector<simulation::Position> tiles_;
};

} // namespace grandleon::client
