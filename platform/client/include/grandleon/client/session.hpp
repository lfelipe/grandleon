// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/client/presenter.hpp>
#include <grandleon/package_format/package.hpp>
#include <grandleon/package_runtime/encounter_loader.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace grandleon::client {

enum class SessionError : std::uint8_t {
    none = 0,
    package_rejected,
    campaign_rejected,
    encounter_rejected,
    flow_stalled,
    checkpoint_rejected,
    checkpoint_failed,
};

[[nodiscard]] std::string_view error_name(SessionError error) noexcept;

// What one battle turned out to be.
//
// Everything in it is read off the finished encounter; nothing is interpreted.
// A caller that only wants to know who won reads `outcome`; a caller that has
// to turn the battle into campaign consequences needs `events` and the final
// snapshot, because a defeat event names who fell and who felled them and that
// pair is the whole of what experience is derived from.
struct BattleReport final {
    simulation::Outcome outcome{simulation::Outcome::ongoing};
    std::uint64_t canonical_hash{};
    simulation::EncounterSnapshot final_snapshot;
    std::vector<simulation::ObjectiveResult> objectives;
    // Every event the battle emitted, in the order it emitted them: the
    // player's commands and the opposing side's alike.
    std::vector<simulation::Event> events;
    // The player left before the battle ended. There is no outcome, and a
    // caller must not pretend there is one.
    bool quit{false};
    // They left for another Stage of the campaign, and this is the campaign
    // node they named. Zero when they simply left, which is every battle played
    // outside a campaign and every campaign whose author did not ask for the
    // Stage picker. Only ever set alongside `quit`: leaving is leaving, and
    // this says where to next rather than instead.
    //
    // The battle loop fills it and reads nothing out of it. A caller that keeps
    // a campaign hands it to `CampaignSession::jump_to_stage`; one that does not
    // ignores it, exactly as it ignores the rest of a quit.
    std::uint64_t jump_to_stage{};
    // Packed row-major explored cells for a battle with allied sight.
    std::vector<std::uint8_t> explored_sight;
};

struct SessionOptions final {
    // Number of local people sharing the player side. This selects authored
    // placement scaling while never changing a unit's rules or stats.
    std::uint8_t local_players{1};
};

struct BattleAction final {
    simulation::Command command;
    std::uint8_t buying_player{};
};

struct BattleCheckpoint final {
    std::uint64_t opening_hash{};
    std::uint64_t current_hash{};
    std::vector<BattleAction> actions;
};

// The persistent campaign owns storage and money. The battle loop owns the
// encounter, including the opponents' accepted commands and retry boundary.
class BattleJournal {
public:
    virtual ~BattleJournal() = default;
    [[nodiscard]] virtual bool read(std::optional<BattleCheckpoint>& checkpoint) const = 0;
    [[nodiscard]] virtual bool write(const BattleCheckpoint& checkpoint) = 0;
    [[nodiscard]] virtual std::optional<BattleMerchantStatus> merchant_status(std::size_t purchases) const = 0;
    [[nodiscard]] virtual simulation::CommandError authorize_purchase(
        const simulation::EncounterSnapshot& snapshot, const BattleAction& action, std::size_t purchases
    ) const = 0;
};

// The durable command path shared by synchronous and frame-driven players.
class JournaledBattle final {
public:
    explicit JournaledBattle(BattleJournal& journal) : journal_(journal) {}

    [[nodiscard]] SessionError open(simulation::Encounter& encounter) { return open(encounter, {}); }

    // Stage observer output until open verifies the complete replay.
    template<class Before, class After>
    [[nodiscard]] SessionError open(simulation::Encounter& encounter, const Before& before, const After& after) {
        const auto observers = std::pair{&before, &after};
        using Observers = decltype(observers);
        return open(encounter, {&observers,
            [](const void* context, const simulation::Encounter& updated, const BattleAction& action) {
                (*static_cast<const Observers*>(context)->first)(updated, action);
            },
            [](const void* context, const simulation::Encounter& updated, const simulation::CommandResult& result) {
                (*static_cast<const Observers*>(context)->second)(updated, result);
            }});
    }
    [[nodiscard]] simulation::CommandResult apply(simulation::Encounter& encounter, const BattleAction& action);
    [[nodiscard]] bool rewind(const simulation::Encounter& opening);
    [[nodiscard]] std::size_t action_count() const noexcept { return checkpoint_.actions.size(); }
    [[nodiscard]] bool restored() const noexcept { return restored_; }
    [[nodiscard]] std::optional<BattleMerchantStatus> merchant_status() const;

private:
    struct ReplayObserver final {
        const void* context{};
        void (*before)(const void*, const simulation::Encounter&, const BattleAction&){};
        void (*after)(const void*, const simulation::Encounter&, const simulation::CommandResult&){};
    };
    [[nodiscard]] SessionError open(simulation::Encounter& encounter, ReplayObserver observer);

    BattleJournal& journal_;
    BattleCheckpoint checkpoint_{};
    std::optional<std::uint64_t> deployment_hash_;
    std::size_t deployment_actions_{};
    std::size_t purchases_{};
    bool ready_{};
    bool restored_{};
};

[[nodiscard]] bool verify_battle_checkpoint(const package_runtime::EncounterLoadResult& board, const BattleJournal& journal);

// Play one already-loaded board to its end through a presenter.
//
// Split out of `run_campaign` so that a session which loads its boards
// differently plays them through exactly the same loop, with the same
// presenter vocabulary and the same opposing-side policy. A persistent
// campaign loads its boards through the roster, leaving the permanently dead
// off. A client that had two battle loops would be a client whose two campaign
// modes could disagree about what a battle is.
[[nodiscard]] SessionError play_battle(
    const package_runtime::EncounterLoadResult& board,
    simulation::Side player_side,
    Presenter& presenter,
    BattleReport& report,
    bool allow_retry = false,
    BattleJournal* journal = nullptr,
    const std::vector<std::uint8_t>& remembered_sight = {}
);

// Present a flow node's whole dialogue sequence, in authored order. A cutscene
// is a story node with several dialogues; the presenter sees one at a time.
// Shared for the same reason the battle loop is: two sessions that entered a
// node differently would otherwise say different amounts about it.
void present_dialogue_sequence(
    const package_format::LoadedPackage& package,
    const std::vector<std::uint64_t>& dialogue_ids,
    Presenter& presenter
);

// Plays a campaign to its terminal node through a presenter.
//
// Everything about rules, campaign flow, and the opposing side lives here, so a
// new client is a new Presenter and nothing else. The player commands one side;
// the other acts for itself through engine/tactics.
[[nodiscard]] SessionError run_campaign(
    const package_format::LoadedPackage& package,
    std::uint64_t campaign_id,
    simulation::Side player_side,
    Presenter& presenter
);

[[nodiscard]] SessionError run_campaign(
    const package_format::LoadedPackage& package,
    std::uint64_t campaign_id,
    simulation::Side player_side,
    Presenter& presenter,
    const SessionOptions& options
);

}  // namespace grandleon::client
