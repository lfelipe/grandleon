// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace grandleon::client {

// Owns only what the player has seen. The encounter and the campaign report
// retain their private snapshots and events for policy, replay and settlement.
class BattleSight final {
public:
    explicit BattleSight(std::vector<std::uint8_t> remembered) : explored_(std::move(remembered)) {}

    void observe(const simulation::EncounterSnapshot& snapshot) {
        current_ = simulation::allied_sight(snapshot);
        explored_.resize((current_.size() + 7U) / 8U);
        for (std::size_t slot = 0; slot < current_.size(); ++slot)
            if (current_[slot]) explored_[slot / 8U] |= static_cast<std::uint8_t>(1U << (slot % 8U));
    }

    [[nodiscard]] const std::vector<std::uint8_t>& explored() const noexcept { return explored_; }

    [[nodiscard]] simulation::EncounterSnapshot project(const simulation::EncounterSnapshot& snapshot,
                         const std::vector<simulation::ObjectiveDefinition>& objectives,
                         const std::vector<std::uint64_t>& authored_terrain) const {
        auto view = snapshot;
        view.player_sight.resize(current_.size(), simulation::SightTile::unseen);
        view.player_terrain.resize(current_.size());
        for (std::size_t slot = 0; slot < current_.size(); ++slot) {
            if (current_[slot]) view.player_sight[slot] = simulation::SightTile::visible;
            else if ((explored_[slot / 8U] & (1U << (slot % 8U))) != 0U)
                view.player_sight[slot] = simulation::SightTile::remembered;
            else {
                if (slot < view.terrain.size()) view.terrain[slot] = simulation::Terrain::open;
                if (slot < view.movement_cost.size()) view.movement_cost[slot] = 1U;
            }
            if (slot < authored_terrain.size() && view.player_sight[slot] != simulation::SightTile::unseen)
                view.player_terrain[slot] = authored_terrain[slot];
        }
        view.units.erase(std::remove_if(view.units.begin(), view.units.end(),
            [&](const auto& unit) { return !visible(snapshot, unit); }), view.units.end());
#ifndef GRANDLEON_SIMULATION_WITHOUT_PATROLS
        for (auto& unit : view.units) unit.patrol_waypoint = 0U;
#endif
        if (!contains(view, view.active_unit_id)) {
            view.active_unit_id = 0U;
            view.remaining_action_points = 0U;
        }
        view.objectives.erase(std::remove_if(view.objectives.begin(), view.objectives.end(),
            [&](const auto& objective) {
                const auto definition = std::find_if(objectives.begin(), objectives.end(),
                    [&](const auto& authored) { return authored.id == objective.id; });
                return definition == objectives.end() || !allows(view, *definition);
            }), view.objectives.end());
        view.round = 0U;
        view.activation_count = 0U;
        view.random = {};
        view.drops.clear();
        view.ground_items.clear();
        view.next_ground_item_id = 1U;
        return view;
    }

    [[nodiscard]] static bool allows(const simulation::EncounterSnapshot& view,
                                     const simulation::ObjectiveDefinition& objective) {
        return (objective.target_unit_id == 0U || contains(view, objective.target_unit_id)) &&
            std::all_of(objective.exit_tiles.begin(), objective.exit_tiles.end(), [&](const auto tile) {
                return view.player_sight[index(view, tile)] != simulation::SightTile::unseen;
            });
    }

    [[nodiscard]] static simulation::CommandResult events(const simulation::CommandResult& result,
                const simulation::EncounterSnapshot& before, const simulation::EncounterSnapshot& after) {
        simulation::CommandResult exposed{result.error, {}};
        for (auto event : result.events) {
            const bool was_visible = contains(before, event.unit_id);
            const bool now_visible = contains(after, event.unit_id);
            const bool source_visible = contains(before, event.related_unit_id) ||
                contains(after, event.related_unit_id);
            switch (event.type) {
                case simulation::EventType::unit_moved:
                    if (!now_visible) continue;
                    break;
                case simulation::EventType::unit_damaged:
                    if (!was_visible && !now_visible) continue;
                    if (!source_visible) {
                        event.amount = event.applied_damage();
                        event.excess_damage = 0;
                    }
                    break;
                case simulation::EventType::attack_missed:
                    if ((!was_visible && !now_visible) || !source_visible) continue;
                    break;
                case simulation::EventType::unit_defeated:
                case simulation::EventType::unit_endured:
                case simulation::EventType::unit_waited:
                    if (!was_visible && !now_visible) continue;
                    break;
                case simulation::EventType::encounter_completed:
                    break;
                default:
                    continue;
            }
            if (!source_visible) event.related_unit_id = 0U;
            exposed.events.push_back(event);
        }
        return exposed;
    }

private:
    static std::size_t index(const simulation::EncounterSnapshot& snapshot, simulation::Position tile) {
        return static_cast<std::size_t>(tile.y) * snapshot.width + static_cast<std::size_t>(tile.x);
    }

    static bool contains(const simulation::EncounterSnapshot& view, simulation::UnitId id) {
        return id != 0U && std::any_of(view.units.begin(), view.units.end(),
            [&](const auto& unit) { return unit.id == id; });
    }

    bool visible(const simulation::EncounterSnapshot& snapshot, const simulation::UnitSnapshot& unit) const {
        return simulation::on_board(unit) && current_[index(snapshot, unit.position)] != 0U;
    }

    std::vector<std::uint8_t> explored_;
    std::vector<std::uint8_t> current_;
};

}  // namespace grandleon::client
