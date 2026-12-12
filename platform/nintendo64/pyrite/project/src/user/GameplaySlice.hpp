// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/client/battle_sight.hpp>
#include <grandleon/simulation/encounter.hpp>

#include <cstddef>
#include <cstdint>
#include <array>
#include <optional>
#include <vector>

namespace grandleon::nintendo64::pyrite {

// The smallest useful input boundary for the Pyrite migration.  It owns a real
// portable Encounter and translates board gestures into the same commands the
// shipping presenters send.  Rendering can be replaced without restating a
// movement or turn rule here.
class GameplaySlice final {
public:
    using CommandApplier = simulation::CommandResult (*)(
        simulation::Encounter&, const simulation::Command&, std::uint8_t player
    );

    enum class Action : std::uint8_t {
        left,
        right,
        up,
        down,
        confirm,
        cancel,
        wait,
    };

    struct Transition final {
        bool attempted{};
        bool accepted{};
        bool sight_changed{};
        simulation::Command command{};
        simulation::CommandError error{simulation::CommandError::none};
        simulation::Position from{};
        simulation::Position to{};
        std::vector<simulation::Event> events;
        std::uint64_t before_hash{};
        std::uint64_t after_hash{};
    };

    [[nodiscard]] bool open(
        const simulation::EncounterDefinition& definition,
        std::uint8_t local_players = 1U,
        const std::vector<std::uint64_t>* authored_terrain = nullptr,
        std::vector<std::uint8_t> remembered = {}
    );
    void set_command_applier(CommandApplier applier) noexcept { command_applier_ = applier; }
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    using HistoryObserver = void (*)(const simulation::EncounterSnapshot&, const std::vector<simulation::Event>&);
    void set_history_observer(HistoryObserver observer) noexcept { history_observer_ = observer; }
#endif
    void resume_from_checkpoint(std::size_t accepted_commands);
    void observe_checkpoint_sight(const simulation::Encounter& encounter);
    [[nodiscard]] const client::BattleSight* sight() const noexcept {
        return sight_enabled_ ? &sight_ : nullptr;
    }
    [[nodiscard]] const std::vector<simulation::Event>& settlement_events() const noexcept {
        return sight_enabled_ ? settlement_events_ : transition_.events;
    }

    // Handles one edge-triggered controller gesture. Selection is local input
    // state; accepted move/wait gestures go through Encounter::apply.
    [[nodiscard]] bool input(Action action, std::uint8_t player = 0U);
    [[nodiscard]] bool can_control(
        const simulation::UnitSnapshot& unit, std::uint8_t player
    ) const;

    // Opposing policy produces ordinary commands, then enters through this
    // same rule boundary. Exposed only for the deterministic migration replay.
    [[nodiscard]] bool apply(
        const simulation::Command& command,
        std::uint8_t player = 0U
    );

    [[nodiscard]] const simulation::EncounterSnapshot& snapshot() const {
        return snapshot_;
    }
    [[nodiscard]] simulation::Encounter& encounter() { return *encounter_; }
    [[nodiscard]] const simulation::Encounter& encounter() const {
        return *encounter_;
    }
    [[nodiscard]] simulation::Position cursor(std::uint8_t player = 0U) const {
        return players_[player < local_players_ ? player : 0U].cursor;
    }
    void focus(simulation::Position target, std::uint8_t player) {
        if (player < local_players_ && target.x >= 0 && target.y >= 0 &&
            target.x < snapshot_.width && target.y < snapshot_.height) {
            players_[player].cursor = target;
            active_player_ = player;
        }
    }
    [[nodiscard]] simulation::UnitId selected(std::uint8_t player = 0U) const {
        return players_[player < local_players_ ? player : 0U].selected;
    }
    [[nodiscard]] std::uint8_t active_player() const { return active_player_; }
    [[nodiscard]] std::uint8_t local_players() const { return local_players_; }
    [[nodiscard]] const Transition& transition() const { return transition_; }
    [[nodiscard]] std::uint64_t opening_hash() const { return opening_hash_; }
    [[nodiscard]] std::size_t accepted_commands() const {
        return accepted_commands_;
    }

private:
    struct LocalInput final {
        simulation::Position cursor{};
        simulation::UnitId selected{};
    };

    [[nodiscard]] const simulation::UnitSnapshot* unit_at(
        simulation::Position position
    ) const;
    [[nodiscard]] const simulation::UnitSnapshot* unit(
        simulation::UnitId id
    ) const;

    std::optional<simulation::Encounter> encounter_;
    CommandApplier command_applier_{};
#ifdef GRANDLEON_PYRITE_HISTORY_TRIAL
    HistoryObserver history_observer_{};
#endif
    simulation::EncounterSnapshot snapshot_{};
    client::BattleSight sight_{{}};
    bool sight_enabled_{};
    const std::vector<std::uint64_t>* authored_terrain_{};
    std::vector<simulation::Event> settlement_events_;
    void refresh_snapshot();
    void sanitise_local_inputs();

    std::array<LocalInput, 2> players_{};
    std::uint8_t local_players_{1U};
    std::uint8_t active_player_{};
    Transition transition_{};
    std::uint64_t opening_hash_{};
    std::size_t accepted_commands_{};
};

}  // namespace grandleon::nintendo64::pyrite
