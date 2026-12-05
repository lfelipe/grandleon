// SPDX-License-Identifier: MIT
#include "GameplaySlice.hpp"

#include <algorithm>
#include <utility>

namespace grandleon::nintendo64::pyrite {

namespace sim = grandleon::simulation;

bool GameplaySlice::open(
    const sim::EncounterDefinition& definition,
    std::uint8_t local_players,
    const std::vector<std::uint64_t>* authored_terrain,
    std::vector<std::uint8_t> remembered
) {
    auto created = sim::create_encounter(definition);
    if (!created) return false;
    encounter_.emplace(std::move(created.encounter));
    sight_enabled_ = definition.allied_sight_radius != 0U;
    sight_ = client::BattleSight(std::move(remembered));
    authored_terrain_ = authored_terrain;
    refresh_snapshot();
    const sim::UnitSnapshot* initial = nullptr;
    for (const auto& authored : definition.units) {
        const auto* candidate = unit(authored.id);
        if (!candidate || candidate->side != sim::Side::first || !sim::on_board(*candidate)) continue;
        if (!initial) initial = candidate;
        if (candidate->local_player == 1U) {
            initial = candidate;
            break;
        }
    }
    if (initial == nullptr) {
        encounter_.reset();
        snapshot_ = {};
        return false;
    }
    local_players_ = local_players > 1U ? 2U : 1U;
    active_player_ = 0U;
    players_ = {};
    players_[0].cursor = initial->position;
    for (std::uint8_t player = 1U; player < local_players_; ++player) {
        players_[player].cursor = initial->position;
        for (const sim::UnitSnapshot& candidate : snapshot_.units) {
            if (sim::on_board(candidate) &&
                candidate.side == sim::Side::first &&
                candidate.local_player == player + 1U) {
                players_[player].cursor = candidate.position;
                break;
            }
        }
    }
    transition_ = {};
    opening_hash_ = encounter_->canonical_hash();
    accepted_commands_ = 0;
    return true;
}

void GameplaySlice::resume_from_checkpoint(std::size_t accepted_commands) {
    refresh_snapshot();
    transition_ = {};
    accepted_commands_ = accepted_commands;
    for (std::uint8_t player = 0; player < local_players_; ++player) {
        const sim::UnitSnapshot* focus = nullptr;
        for (const auto& unit : snapshot_.units) {
            if (unit.local_player != player + 1U || unit.side != sim::Side::first || !sim::on_board(unit)) continue;
            if (focus == nullptr || (!unit.has_acted && focus->has_acted)) focus = &unit;
            if (unit.id == snapshot_.active_unit_id) {
                focus = &unit;
                break;
            }
        }
        if (focus != nullptr) players_[player].cursor = focus->position;
    }
    sanitise_local_inputs();
}

void GameplaySlice::observe_checkpoint_sight(const sim::Encounter& encounter) {
    if (sight_enabled_) sight_.observe(encounter.snapshot());
}

void GameplaySlice::refresh_snapshot() {
    auto state = encounter_->snapshot();
    if (sight_enabled_) {
        static const std::vector<std::uint64_t> empty;
        sight_.observe(state);
        snapshot_ = sight_.project(state, encounter_->objectives(), authored_terrain_ ? *authored_terrain_ : empty);
    } else {
        snapshot_ = std::move(state);
    }
}

const sim::UnitSnapshot* GameplaySlice::unit_at(sim::Position position) const {
    for (const sim::UnitSnapshot& candidate : snapshot_.units) {
        if (sim::on_board(candidate) && candidate.position == position) {
            return &candidate;
        }
    }
    return nullptr;
}

const sim::UnitSnapshot* GameplaySlice::unit(sim::UnitId id) const {
    for (const sim::UnitSnapshot& candidate : snapshot_.units) {
        if (candidate.id == id) return &candidate;
    }
    return nullptr;
}

bool GameplaySlice::can_control(const sim::UnitSnapshot& unit, std::uint8_t player) const {
    if (!sim::on_board(unit) || unit.side != sim::Side::first ||
        unit.local_player != player + 1U) return false;
    if (snapshot_.collecting_loot) return true;
    return snapshot_.outcome == sim::Outcome::ongoing &&
        unit.side == snapshot_.active_side && !unit.has_acted &&
        (snapshot_.active_unit_id == 0U || snapshot_.active_unit_id == unit.id);
}

bool GameplaySlice::input(Action action, std::uint8_t player) {
    if (player >= local_players_) return false;
    active_player_ = player;
    LocalInput& input = players_[player];
    transition_ = {};
    switch (action) {
        case Action::left:
            if (input.cursor.x > 0) --input.cursor.x;
            return true;
        case Action::right:
            if (input.cursor.x + 1 < static_cast<std::int16_t>(snapshot_.width)) {
                ++input.cursor.x;
            }
            return true;
        case Action::up:
            if (input.cursor.y > 0) --input.cursor.y;
            return true;
        case Action::down:
            if (input.cursor.y + 1 < static_cast<std::int16_t>(snapshot_.height)) {
                ++input.cursor.y;
            }
            return true;
        case Action::cancel:
            input.selected = 0;
            return true;
        case Action::confirm:
            if (input.selected == 0) {
                const sim::UnitSnapshot* candidate = unit_at(input.cursor);
                if (candidate == nullptr || !can_control(*candidate, player)) {
                    return false;
                }
                input.selected = candidate->id;
                return true;
            }
            if (const sim::UnitSnapshot* actor = unit(input.selected);
                actor != nullptr && actor->position != input.cursor) {
                return apply({
                    sim::CommandType::move, input.selected, input.cursor,
                    0, 0, 0, 0,
                }, player);
            }
            return false;
        case Action::wait:
            if (input.selected == 0) return false;
            return apply({
                sim::CommandType::wait, input.selected, {}, 0, 0, 0, 0,
            }, player);
    }
    return false;
}

void GameplaySlice::sanitise_local_inputs() {
    for (std::uint8_t player = 0U; player < local_players_; ++player) {
        LocalInput& input = players_[player];
        const sim::UnitSnapshot* selected = unit(input.selected);
        if (selected == nullptr || !can_control(*selected, player)) {
            input.selected = 0U;
        }
        input.cursor.x = std::clamp<std::int16_t>(
            input.cursor.x, 0, static_cast<std::int16_t>(snapshot_.width - 1U)
        );
        input.cursor.y = std::clamp<std::int16_t>(
            input.cursor.y, 0, static_cast<std::int16_t>(snapshot_.height - 1U)
        );
    }
}

bool GameplaySlice::apply(const sim::Command& command, std::uint8_t player) {
    transition_ = {};
    settlement_events_.clear();
    transition_.attempted = true;
    transition_.command = command;
    transition_.before_hash = encounter_->canonical_hash();
    if (const sim::UnitSnapshot* actor = unit(command.unit_id)) {
        transition_.from = actor->position;
        transition_.to = actor->position;
    }
    sim::CommandResult result = command_applier_
        ? command_applier_(*encounter_, command, player) : encounter_->apply(command);
    transition_.error = result.error;
    transition_.accepted = static_cast<bool>(result);
    if (!result) return false;
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    if (history_observer_) history_observer_(snapshot_, result.events);
#endif
    if (sight_enabled_) {
        auto before = std::move(snapshot_);
        refresh_snapshot();
        transition_.sight_changed = before.player_sight != snapshot_.player_sight;
        transition_.events = client::BattleSight::events(result, before, snapshot_).events;
        settlement_events_ = std::move(result.events);
    } else {
        transition_.events = std::move(result.events);
        refresh_snapshot();
    }
    if (const sim::UnitSnapshot* actor = unit(command.unit_id)) {
        transition_.to = actor->position;
    }
    transition_.after_hash = encounter_->canonical_hash();
    ++accepted_commands_;
    if (player < local_players_ && command.type != sim::CommandType::pick_up &&
        command.type != sim::CommandType::drop_carried && command.type != sim::CommandType::exchange_carried)
        players_[player].selected = 0U;
    sanitise_local_inputs();
    return true;
}

}  // namespace grandleon::nintendo64::pyrite
