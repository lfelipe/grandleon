// SPDX-License-Identifier: MIT
#include <grandleon/client/session.hpp>

namespace grandleon::client {
namespace {

namespace pr = package_runtime;
namespace sim = simulation;

sim::CommandResult apply_battle_action(sim::Encounter& encounter, const BattleAction& action,
                                      const BattleJournal& journal, std::size_t purchases) {
    if (action.command.type == sim::CommandType::receive_purchase) {
        const auto error = journal.authorize_purchase(encounter.snapshot(), action, purchases);
        if (error != sim::CommandError::none) return {error, {}};
    }
    return encounter.apply(action.command);
}

template<class Before, class Observe>
bool replay_battle_actions(sim::Encounter& encounter, const BattleCheckpoint& checkpoint,
                           const BattleJournal& journal, std::size_t& purchases, Before before, Observe observe) {
    if (checkpoint.opening_hash != encounter.canonical_hash()) return false;
    for (const auto& action : checkpoint.actions) {
        before(action);
        const auto result = apply_battle_action(encounter, action, journal, purchases);
        if (!result) return false;
        if (action.command.type == sim::CommandType::receive_purchase) ++purchases;
        observe(action, result);
    }
    return encounter.canonical_hash() == checkpoint.current_hash;
}

}  // namespace

bool verify_battle_checkpoint(const pr::EncounterLoadResult& board, const BattleJournal& journal) {
    auto created = sim::create_encounter(board.definition);
    std::optional<BattleCheckpoint> checkpoint;
    std::size_t purchases{};
    return created && journal.read(checkpoint) && checkpoint &&
        replay_battle_actions(created.encounter, *checkpoint, journal, purchases,
            [](const BattleAction&) {}, [](const BattleAction&, const sim::CommandResult&) {});
}

SessionError JournaledBattle::open(sim::Encounter& encounter, ReplayObserver observer) {
    ready_ = false;
    restored_ = false;
    std::optional<BattleCheckpoint> restored;
    if (!journal_.read(restored)) return SessionError::checkpoint_rejected;
    deployment_hash_.reset();
    deployment_actions_ = 0U;
    const auto opening_hash = encounter.canonical_hash();
    if (!encounter.snapshot().deploying) deployment_hash_ = opening_hash;
    if (!restored) {
        BattleCheckpoint checkpoint{opening_hash, opening_hash, {}};
        if (!journal_.write(checkpoint)) return SessionError::checkpoint_failed;
        checkpoint_ = std::move(checkpoint);
        purchases_ = 0;
        ready_ = true;
        return SessionError::none;
    }

    auto candidate = encounter;
    std::size_t purchases{};
    std::size_t accepted_actions{};
    if (!replay_battle_actions(candidate, *restored, journal_, purchases,
            [&](const BattleAction& action) { if (observer.before) observer.before(observer.context, candidate, action); },
            [&](const BattleAction& action, const sim::CommandResult& result) {
                ++accepted_actions;
                if (action.command.type == sim::CommandType::begin_battle) {
                    deployment_hash_ = candidate.canonical_hash();
                    deployment_actions_ = accepted_actions;
                }
                if (observer.after) observer.after(observer.context, candidate, result);
            })) return SessionError::checkpoint_rejected;
    encounter = std::move(candidate);
    checkpoint_ = std::move(*restored);
    purchases_ = purchases;
    ready_ = true;
    restored_ = true;
    return SessionError::none;
}

sim::CommandResult JournaledBattle::apply(sim::Encounter& encounter, const BattleAction& action) {
    if (!ready_) return {sim::CommandError::checkpoint_failed, {}};
    auto candidate = encounter;
    auto result = apply_battle_action(candidate, action, journal_, purchases_);
    if (!result) return result;
    const auto previous_hash = checkpoint_.current_hash;
    checkpoint_.actions.push_back(action);
    checkpoint_.current_hash = candidate.canonical_hash();
    if (!journal_.write(checkpoint_)) {
        checkpoint_.actions.pop_back();
        checkpoint_.current_hash = previous_hash;
        return {sim::CommandError::checkpoint_failed, {}};
    }
    encounter = std::move(candidate);
    if (action.command.type == sim::CommandType::begin_battle) {
        deployment_hash_ = checkpoint_.current_hash;
        deployment_actions_ = checkpoint_.actions.size();
    }
    if (action.command.type == sim::CommandType::receive_purchase) ++purchases_;
    return result;
}

bool JournaledBattle::rewind(const sim::Encounter& opening) {
    if (!ready_ || !deployment_hash_ || opening.canonical_hash() != *deployment_hash_) return false;
    const auto begin = checkpoint_.actions.begin();
    const BattleCheckpoint checkpoint{checkpoint_.opening_hash, *deployment_hash_,
        {begin, begin + static_cast<std::ptrdiff_t>(deployment_actions_)}};
    if (!journal_.write(checkpoint)) return false;
    checkpoint_.actions.resize(deployment_actions_);
    checkpoint_.current_hash = checkpoint.current_hash;
    purchases_ = 0U;
    return true;
}

std::optional<BattleMerchantStatus> JournaledBattle::merchant_status() const {
    return ready_ ? journal_.merchant_status(purchases_) : std::nullopt;
}

}  // namespace grandleon::client
