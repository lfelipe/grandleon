// SPDX-License-Identifier: MIT
#include <grandleon/client/campaign_session.hpp>
#include <grandleon/package_runtime/inventory.hpp>
#include <grandleon/package_runtime/manifest.hpp>
#include <grandleon/campaign_runtime/shop.hpp>
#include <grandleon/campaign_runtime/character_rules.hpp>
#include <grandleon/campaign_runtime/statistics.hpp>
#include <grandleon/campaign_runtime/inventory_consequences.hpp>
#include <grandleon/client/member_name_tokens.hpp>
#include <grandleon/client/merchant_journal.hpp>
#include <grandleon/core/random.hpp>

#include <grandleon/client/session.hpp>
#include <grandleon/package_runtime/campaign.hpp>
#include <grandleon/package_runtime/names.hpp>

#include <algorithm>
#include <utility>

namespace grandleon::client {
namespace {

namespace cr = campaign_runtime;
namespace pr = package_runtime;
namespace sim = simulation;

campaign::ObjectiveOutcome outcome_of(sim::ObjectiveState state) noexcept {
    return state == sim::ObjectiveState::failed
               ? campaign::ObjectiveOutcome::failed
               : campaign::ObjectiveOutcome::satisfied;
}

// What the save says it needs, and what is actually mounted. The same package,
// stated twice, because the two are different questions and the load path
// compares them: one is what the bytes believed, the other is what is here.
campaign::SavePackageRequirement requirement_of(
    const package_format::LoadedPackage& package
) {
    campaign::SavePackageRequirement requirement;
    requirement.package = package.game_id;
    requirement.content_revision = package.content_revision;
    return requirement;
}

MerchantMembers merchant_members(const campaign::BattleBinding& binding) {
    return {&binding, [](const void* context, sim::UnitId unit) {
        return static_cast<const campaign::BattleBinding*>(context)->persistent_of({unit});
    }};
}

// A jump, said to the front end on both channels it has.
//
// `stage_jumped` carries what the campaign made of it, and is the only place a
// *refused* jump can be reported: nothing else happens afterwards, so a front
// end that was not told would drop the player back on a screen with no
// explanation for why the battle they were in has gone.
//
// `campaign_saved` carries the slot, on the same channel every other commit
// reports it. A jump writes the campaign the moment it commits, and a write
// that failed has to reach the same toast a failed write after a battle
// reaches. A tester who believes a jump was kept and finds it was not has lost
// exactly the work this aid exists to save them.
void narrate_jump(
    CampaignNarrator& narrator,
    const StageJump& jump,
    std::string_view slot
) {
    narrator.stage_jumped(jump);
    if (jump.saved || jump.save != storage::StorageError::none) {
        narrator.campaign_saved(slot, jump.save);
    }
}

campaign::MountedContent mounted_content(
    const package_format::LoadedPackage& package
) {
    campaign::MountedContent mounted;
    campaign::MountedPackage present;
    present.package = package.game_id;
    present.content_revision = package.content_revision;
    mounted.mount(present);
    return mounted;
}

// In place and in the portable source format's one whitespace character.
// Besides avoiding a second allocation, this keeps the campaign path within
// the subset of libstdc++ supplied by the pinned PlayStation toolchain, which
// has pointer-length construction/assignment but not the hosted string search
// helpers.
void trim_player_name(std::string& value) {
    std::size_t first = 0U;
    while (first < value.size() && value[first] == ' ') ++first;
    std::size_t last = value.size();
    while (last > first && value[last - 1U] == ' ') --last;
    const std::size_t kept = last - first;
    const std::string trimmed{value.data() + first, kept};
    value.assign(trimmed.data(), trimmed.size());
}

}  // namespace

std::string substitute_campaign_member_names(
    std::string_view authored_text,
    const std::vector<RosterEntry>& roster
) {
    return substitute_member_name_tokens(
        authored_text,
        [&roster](std::string_view key) -> std::string_view {
            const std::uint64_t source_key = core::stable_content_id_v1(key);
            const auto found = std::find_if(
                roster.begin(), roster.end(),
                [source_key](const RosterEntry& candidate) {
                    return candidate.placement_source_key == source_key;
                }
            );
            return found != roster.end() ? std::string_view(found->name)
                                         : std::string_view{};
        }
    );
}

std::string_view campaign_session_error_name(
    CampaignSessionError error
) noexcept {
    switch (error) {
        case CampaignSessionError::none: return "none";
        case CampaignSessionError::incompatible_inventory_save:
            return "incompatible_inventory_save";
        case CampaignSessionError::graph_rejected: return "graph_rejected";
        case CampaignSessionError::board_rejected: return "board_rejected";
        case CampaignSessionError::invalid_slot: return "invalid_slot";
        case CampaignSessionError::roster_rejected: return "roster_rejected";
        case CampaignSessionError::progression_rejected:
            return "progression_rejected";
        case CampaignSessionError::flow_stalled: return "flow_stalled";
        case CampaignSessionError::story_save_failed: return "story_save_failed";
        case CampaignSessionError::resume_refused: return "resume_refused";
        case CampaignSessionError::stage_save_failed: return "stage_save_failed";
        case CampaignSessionError::battle_save_failed: return "battle_save_failed";
    }
    return "unknown";
}

std::string_view management_error_name(ManagementError error) noexcept {
    switch (error) {
        case ManagementError::none: return "none";
        case ManagementError::not_managing: return "not_managing";
        case ManagementError::unknown_member: return "unknown_member";
        case ManagementError::fixed_name: return "fixed_name";
        case ManagementError::invalid_name: return "invalid_name";
        case ManagementError::disallowed_weapon: return "disallowed_weapon";
        case ManagementError::inventory_full: return "inventory_full";
        case ManagementError::non_transferable_currency: return "non_transferable_currency";
        case ManagementError::shared_supplies_disabled: return "shared_supplies_disabled";
        case ManagementError::unknown_offer: return "unknown_offer";
        case ManagementError::sold_out: return "sold_out";
        case ManagementError::insufficient_gold: return "insufficient_gold";
        case ManagementError::invalid_stock: return "invalid_stock";
        case ManagementError::purchase_save_failed: return "purchase_save_failed";
        case ManagementError::invalid_player: return "invalid_player";
        case ManagementError::not_owner: return "not_owner";
        case ManagementError::save_failed: return "save_failed";
    }
    return "unknown";
}

pr::EncounterLoadResult PackageBoards::board(std::uint64_t encounter_id) const {
    return pr::load_encounter(*package_, encounter_id, {local_players_});
}

// ---------------------------------------------------------------------------
// The session
// ---------------------------------------------------------------------------

CampaignSession::CampaignSession(
    const package_format::LoadedPackage& package,
    std::uint64_t campaign_id,
    const CampaignBoards& boards,
    storage::SlotStorage& device,
    const CampaignSessionOptions& options
)
    : package_{&package},
      campaign_id_{campaign_id},
      boards_{&boards},
      device_{&device},
      options_{options} {}

CampaignSessionError CampaignSession::begin(
    SlotFailure& failure,
    bool& refused,
    bool& resumed
) {
    refused = false;
    resumed = false;
    loaded_ = false;
    prepared_ready_ = false;
    ++prepared_generation_;
    if (!storage::is_valid_slot_name(options_.slot)) {
        return CampaignSessionError::invalid_slot;
    }

    // The authored flow, twice: as a graph the persistent layer evaluates, and
    // as the decoded definition that says which encounter a node is fought at.
    // Two questions, two structures, and neither answers the other's.
    const cr::CampaignGraphLoad flow =
        cr::load_campaign_graph(*package_, campaign_id_);
    if (!flow) return CampaignSessionError::graph_rejected;
    pr::CampaignLoadResult authored = pr::load_campaign(*package_, campaign_id_);
    if (!authored) return CampaignSessionError::graph_rejected;
    graph_ = flow.source.graph;
    authored_ = std::move(authored.definition);
    const auto seed = options_.starting_stat_seed;
    options_.starting_stat_seed = core::saved_starting_seed(
        seed != 0 ? seed : core::derive_random_seed(campaign_id_));

    // The company the author wrote, in the order they wrote it. The persistent
    // ids are one-based and follow that order: founding members first, then
    // each node's recruits in flow order. So the same content founds the same
    // company every time, and a save written by one run is read by the next.
    members_.clear();
    assignments_.clear();
    // What the author wrote about individual characters, read once out of the
    // campaign record and handed to every board this session prepares. It is
    // content, not state, and never changes during a campaign, so it is
    // computed here beside the company rather than on each board.
    specificities_ = cr::member_specificities(authored_);
    for (const pr::CampaignMember& authored : authored_.members) {
        AuthoredMember member;
        member.entry.member = campaign::PersistentEntityId{
            static_cast<std::uint64_t>(members_.size() + 1U)
        };
        member.entry.placement_source_key = authored.id;
        member.entry.name = authored.name_in(*package_);
        member.entry.authored_name = member.entry.name;
        member.entry.player_nameable = authored.player_nameable;
        member.entry.unit_type = campaign::DefinitionRef{
            package_->game_id,
            core::ContentCategory::unit_type,
            authored.unit_type_id
        };
        member.entry.availability = campaign::Availability::unrecruited;
        member.join_node_id = authored.join_node_id;
        member.start = authored.start;
        if (!pr::load_role_starting_stats(*package_, authored.unit_type_id, member.starting_stats)) {
            return CampaignSessionError::roster_rejected;
        }
        if (member.start.level > 1) {
            const auto progression = pr::load_unit_progression(*package_, authored.unit_type_id);
            if (!progression) return CampaignSessionError::roster_rejected;
            member.starting_progression = progression.progression;
        }
        member.entry.defeat_policy = cr::member_defeat_policy(authored_, authored.id);
        // Everybody is assigned, including those who have not joined yet: a
        // board that places a future recruit leaves them off, because the
        // campaign does not hold them, rather than fielding a stranger.
        assignments_.push_back({authored.id, member.entry.member});
        members_.push_back(std::move(member));
    }

    // The live session, which is what a failed load must leave standing.
    live_ = campaign::make_campaign_save(
        campaign::CampaignState{}, {requirement_of(*package_)}
    );
    live_.carried_inventory = authored_.inventory_mode == sim::InventoryMode::carried;
    {
        std::vector<campaign::CampaignOutcomeOperation> founding =
            recruitment_at(0U);
        // A campaign that authors nobody to start with is refused by name. The
        // company a player commands is content, and a client that made one up
        // would be answering a question only the author can answer. Asked
        // before the store is stocked, so that a starting store can never
        // answer the roster's question for it.
        if (founding.empty()) return CampaignSessionError::roster_rejected;
        // And what the company owns before it has fought anything, in the same
        // batch and after the members, because the store's stock is a
        // consequence of the founding rather than a separate event and a
        // campaign founded twice must derive the same batch either time.
        const std::vector<campaign::CampaignOutcomeOperation> stock =
            grants_at(0U);
        founding.insert(founding.end(), stock.begin(), stock.end());
        if (package_->find(package_format::SectionType::starting_stat_ranges) ||
            package_->find(package_format::SectionType::character_starts, campaign_id_)) {
            founding.push_back(campaign::set_world_flag(cr::starting_seed_key(package_->game_id),
                {campaign::WorldValueType::integer, static_cast<std::int64_t>(options_.starting_stat_seed)}));
        }
        const campaign::CampaignOutcomeBatch batch = campaign::make_outcome_batch(
            {campaign::DefinitionRef{
                 package_->game_id,
                 core::ContentCategory::campaign,
                 campaign_id_
             },
             0U,
             0U},
            founding
        );
        if (!campaign::apply_outcome(live_.state, batch)) {
            return CampaignSessionError::roster_rejected;
        }
        if (campaign::begin_campaign(live_.state, graph_) !=
            campaign::ProgressionError::none) {
            return CampaignSessionError::roster_rejected;
        }
    }
    if (options_.resume) {
        failure = SlotFailure{};
        failure.slot = options_.slot;
        const storage::StorageRead read = device_->read(options_.slot);
        if (!read) {
            failure.storage = read.error;
            refused = true;
        } else {
            // A candidate rather than a swap. `load_campaign_migrated_into`
            // would already have replaced the live campaign by the time the
            // check below ran, and a save that is a perfectly good campaign of
            // somebody else's is exactly the case that check exists for: the
            // bytes are valid, the state is valid, and resuming it would stand
            // the player on a node this flow does not contain.
            const campaign::MigratedLoad restored =
                campaign::load_campaign_migrated(
                    read.bytes,
                    campaign::SaveLoadOptions{},
                    campaign::standard_save_migrations(),
                    mounted_content(*package_)
                );
            if (!restored) {
                failure.migration = restored.migration.error;
                failure.save = restored.load.error;
                failure.state =
                    restored.load.state_error != campaign::StateError::none
                        ? restored.load.state_error
                        : restored.migration.state_error;
                refused = true;
            } else if (restored.save.carried_inventory != live_.carried_inventory ||
                       (live_.carried_inventory && std::any_of(restored.save.state.store.begin(),
                            restored.save.state.store.end(), [](const auto& stack) {
                                return stack.item.category != core::ContentCategory::currency;
                            }))) {
                // Do not continue as a fresh game: the next checkpoint would
                // overwrite a valid save using different ownership rules.
                refused = true;
                return CampaignSessionError::incompatible_inventory_save;
            } else if (!(restored.save.state.progress.active &&
                         restored.save.state.progress.campaign ==
                             graph_.campaign)) {
                failure.wrong_campaign = true;
                refused = true;
            } else {
                bool names_allowed = true;
                for (const campaign::PlayerName& name :
                     restored.save.state.player_names) {
                    const auto member = std::find_if(
                        members_.begin(), members_.end(),
                        [&name](const AuthoredMember& authored_member) {
                            return authored_member.entry.member == name.member;
                        }
                    );
                    if (member == members_.end()) {
                        failure.state =
                            campaign::StateError::orphaned_player_name;
                        names_allowed = false;
                        break;
                    }
                    if (!member->entry.player_nameable) {
                        failure.state =
                            campaign::StateError::unauthorized_player_name;
                        names_allowed = false;
                        break;
                    }
                }
                const bool has_sight = (package_->required_features & package_format::feature_allied_sight) != 0U;
#ifdef GRANDLEON_WEAPON_CONDITION
                if (!cr::valid_saved_weapon_copies(restored.save.state, package_->game_id, authored_.members)) {
                    failure.state = campaign::StateError::invalid_weapon_copy;
                    refused = true;
                } else
#endif
                if (has_sight && !valid_battle_exploration(restored.save,
                        core::fnv1a64_bytes(package_->byte_data(), package_->byte_size()))) {
                    failure.save = campaign::SaveError::invalid_section;
                    refused = true;
                } else if (!names_allowed) {
                    refused = true;
                } else {
                    live_ = restored.save;
                    resumed = true;
                }
            }
        }
    }
    if (refused && failure.storage != storage::StorageError::not_found) {
        return CampaignSessionError::resume_refused;
    }
    loaded_ = true;
    return CampaignSessionError::none;
}

std::vector<RosterEntry> CampaignSession::roster() const {
    return roster_now();
}

std::vector<campaign::InventoryStack> CampaignSession::store() const {
    return live_.state.store;
}

std::size_t CampaignSession::completed_encounters() const {
    const auto& history = live_.state.progress.history;
    if (history.empty()) return 0U;
    // The final history entry is the current node. Its battle is still ahead.
    return static_cast<std::size_t>(std::count_if(history.begin(), history.end() - 1,
        [this](const campaign::ProgressionEntry& entry) {
            const auto* node = node_at(entry.node);
            return node != nullptr && node->kind == pr::CampaignNodeKind::encounter;
        }));
}

sim::CampaignStatistics CampaignSession::statistics() const {
    return cr::campaign_statistics(live_.state);
}

bool CampaignSession::defeated() const noexcept {
    return cr::defeated_without_route(live_.state);
}

bool CampaignSession::finished_in_defeat() const noexcept {
    return cr::last_battle_was_lost(live_.state, [this](std::uint64_t id) {
        const auto* node = node_by_id(id);
        return node != nullptr && node->kind == pr::CampaignNodeKind::encounter;
    });
}

std::vector<RosterEntry> CampaignSession::roster_now() const {
    std::vector<RosterEntry> entries;
    for (const AuthoredMember& member : members_) {
        const campaign::PersistentUnit* const unit =
            campaign::find_unit(live_.state, member.entry.member);
        if (unit == nullptr) continue;
        RosterEntry entry = member.entry;
        entry.availability = unit->availability;
        entry.progression = unit->progression;
        entry.carried = unit->carried;
        entry.local_player = cr::shop_member_player(live_.state, entry.placement_source_key, options_.local_players, shop_parties_);
        const auto role = pr::unit_inventory_rules(*package_, unit->definition.stable_id);
        entry.carry_capacity = role.carry_capacity;
        entry.states_carry_capacity = role.states_carry_capacity;
        for (const auto& authored : authored_.members) {
            if (authored.id == entry.placement_source_key && authored.rules.states_carry_capacity) {
                entry.carry_capacity = authored.rules.carry_capacity;
                entry.states_carry_capacity = true;
            }
        }
        if (const campaign::PlayerName* chosen =
                campaign::find_player_name(live_.state, entry.member)) {
            entry.name = chosen->value;
            entry.has_player_name = true;
        }
        entries.push_back(std::move(entry));
    }
    return entries;
}

std::vector<campaign::CampaignOutcomeOperation> CampaignSession::recruitment_at(
    std::uint64_t node_id
) const {
    std::vector<campaign::CampaignOutcomeOperation> operations;
    const auto saved_seed = cr::starting_seed(live_.state, package_->game_id);
    const auto seed = saved_seed == 0 ? options_.starting_stat_seed : saved_seed;
    bool seed_pending = saved_seed == 0 && node_id != 0 &&
        (package_->find(package_format::SectionType::starting_stat_ranges) != nullptr ||
         package_->find(package_format::SectionType::character_starts) != nullptr);
    for (const AuthoredMember& member : members_) {
        if (member.join_node_id != node_id ||
            campaign::find_unit(live_.state, member.entry.member) != nullptr) continue;
        if (seed_pending) {
            operations.push_back(campaign::set_world_flag(cr::starting_seed_key(package_->game_id),
                {campaign::WorldValueType::integer, static_cast<std::int64_t>(seed)}));
            seed_pending = false;
        }
        operations.push_back(
            campaign::recruit_unit(member.entry.member, member.entry.unit_type)
        );
        operations.push_back(campaign::set_availability(
            member.entry.member, campaign::Availability::available
        ));
        cr::append_character_start(operations, member.entry.unit_type, member.entry.member,
            member.start, member.starting_stats, member.starting_progression, seed);
        // And what their unit type says they arrive with, in the same batch, so
        // a member is stocked exactly when they join and never again. A unit
        // type the package cannot read is left unstocked rather than guessed
        // at: `begin` refuses a founding it could not build, and a node that
        // recruits a type this package does not carry has a bigger problem than
        // an empty satchel.
        const pr::MemberRules* rules = nullptr;
        for (const auto& authored : authored_.members) {
            if (authored.unit_type_id == member.entry.unit_type.stable_id &&
                authored.id == member.entry.placement_source_key) rules = &authored.rules;
        }
        const cr::StartingKit kit = cr::starting_kit(
            *package_, member.entry.member, member.entry.unit_type.stable_id, rules, authored_.inventory_mode
        );
        operations.insert(
            operations.end(), kit.operations.begin(), kit.operations.end()
        );
    }
    return operations;
}

std::vector<campaign::CampaignOutcomeOperation> CampaignSession::grants_at(
    std::uint64_t node_id
) const {
    return cr::node_item_grants(package_->game_id, authored_, node_id);
}

std::vector<RosterEntry> CampaignSession::recruited_at(
    std::uint64_t node_id
) const {
    std::vector<RosterEntry> joined;
    for (const AuthoredMember& member : members_) {
        if (member.join_node_id != node_id) continue;
        const campaign::PersistentUnit* const unit =
            campaign::find_unit(live_.state, member.entry.member);
        if (unit == nullptr) continue;
        RosterEntry entry = member.entry;
        entry.availability = unit->availability;
        entry.progression = unit->progression;
        if (const campaign::PlayerName* chosen =
                campaign::find_player_name(live_.state, entry.member)) {
            entry.name = chosen->value;
            entry.has_player_name = true;
        }
        joined.push_back(std::move(entry));
    }
    return joined;
}

const pr::CampaignNode* CampaignSession::node_at(
    const campaign::DefinitionRef& where
) const noexcept {
    const pr::CampaignNode* found = nullptr;
    for (const pr::CampaignNode& candidate : authored_.nodes) {
        if (cr::campaign_node_ref(package_->game_id, candidate.id) == where) {
            found = &candidate;
        }
    }
    return found;
}

const pr::CampaignNode* CampaignSession::node_by_id(
    std::uint64_t node_id
) const noexcept {
    for (const pr::CampaignNode& candidate : authored_.nodes) {
        if (candidate.id == node_id) return &candidate;
    }
    return nullptr;
}

CampaignSession::Standing CampaignSession::standing() const {
    Standing where;
    if (!loaded_ || !live_.state.progress.active) {
        where.error = CampaignSessionError::flow_stalled;
        return where;
    }
    where.node = live_.state.progress.active_node;
    const pr::CampaignNode* const node = node_at(where.node);
    if (node == nullptr) {
        where.error = CampaignSessionError::flow_stalled;
        return where;
    }
    if (defeated()) {
        where.kind = pr::CampaignNodeKind::terminal;
        return where;
    }
    where.kind = node->kind;
    where.dialogue_ids = node->dialogue_ids;
    if (node->kind == pr::CampaignNodeKind::encounter) {
        where.encounter_id = cr::encounter_of_node(authored_, where.node);
    }
    return where;
}

CampaignSessionError CampaignSession::advance_story(
    std::vector<RosterEntry>& joined
) {
    joined.clear();
    const Standing where = standing();
    if (where.error != CampaignSessionError::none) return where.error;
    const pr::CampaignNode* const node = node_at(where.node);
    if (node == nullptr) return CampaignSessionError::flow_stalled;
    // A story node fights nothing, so the only consequence it can carry is one
    // the author wrote onto it. It is still completed through the graph rather
    // than stepped past, because the history a save resumes from is the history
    // the graph wrote, and a recruitment rides in that same batch so that it
    // commits when the node commits and not otherwise. So does a grant, for
    // exactly the same reason: what the abbot gives the company is a
    // consequence of passing the abbey and nothing else.
    std::vector<campaign::CampaignOutcomeOperation> consequences =
        recruitment_at(node->id);
    const std::vector<campaign::CampaignOutcomeOperation> given =
        grants_at(node->id);
    consequences.insert(consequences.end(), given.begin(), given.end());
    const campaign::NodeCompletion moved = campaign::complete_node(
        live_.state,
        graph_,
        campaign::make_outcome_batch(
            {where.node,
             0U,
             static_cast<std::uint64_t>(live_.state.progress.history.size())},
            consequences
        )
    );
    if (!moved || !(moved.advanced || moved.already_advanced)) {
        return CampaignSessionError::progression_rejected;
    }
    joined = recruited_at(node->id);
    return CampaignSessionError::none;
}

CampaignSessionError CampaignSession::advance_story_and_save(
    std::vector<RosterEntry>& joined
) {
    auto previous = live_.state;
    const auto advanced = advance_story(joined);
    if (advanced != CampaignSessionError::none) {
        live_.state = std::move(previous);
        return advanced;
    }
    const auto bytes = save_bytes();
    if (!bytes.empty() &&
        device_->write(options_.slot, bytes) == storage::StorageError::none) {
        return CampaignSessionError::none;
    }
    live_.state = std::move(previous);
    joined.clear();
    return CampaignSessionError::story_save_failed;
}

CampaignSession::PreparedBoard CampaignSession::prepare_board() {
    PreparedBoard prepared;
    const Standing where = standing();
    if (where.error != CampaignSessionError::none) {
        prepared.error = where.error;
        return prepared;
    }
    prepared_ready_ = false;
    ++prepared_generation_;
    // Which completion this is within the campaign. `OutcomeSource`'s third
    // field is what separates fighting the same node twice, to the same end,
    // from fighting it once. A cycle in a campaign graph makes that ordinary
    // rather than exotic. The progression history is the counter to use because
    // it is the one the campaign already keeps and the one a save carries, so a
    // resumed campaign counts on from where it stopped rather than starting
    // again at nought and colliding with itself.
    prepared_sequence_ =
        static_cast<std::uint64_t>(live_.state.progress.history.size());
    prepared_node_ = where.node;
    prepared_node_id_ = 0U;
    if (const pr::CampaignNode* const node = node_at(where.node)) {
        prepared_node_id_ = node->id;
    }
    prepared_encounter_ = where.encounter_id;

    // The board, with what the author wrote about the characters attached to
    // it. Attached here rather than inside `CampaignBoards::board`, because a
    // board provider knows a package and this session knows which campaign is
    // being played. The join reads the table off the board precisely so that a
    // front end which built its board from uncompiled content can attach its
    // own and go through this same pass.
    pr::EncounterLoadResult loaded = boards_->board(where.encounter_id);
    loaded.member_specificities = specificities_;
    loaded.member_rules = cr::member_rules(authored_);
    // And whether this campaign has declared that its company cannot be felled.
    // Attached here for the reason the specificities are attached here: the join
    // takes a board rather than a package, precisely so that a front end holding
    // content that was never compiled goes through the same pass, and this
    // session is the thing that knows which campaign is being played.
    loaded.company_endures = authored_.invulnerable_for_testing;
    loaded.company_permanent_loss = authored_.character_loss == pr::CharacterLoss::permanent;
    cr::CampaignEncounter board =
        cr::join_campaign_roster(std::move(loaded), live_.state, assignments_, package_);
    if (!board) {
        prepared.error = CampaignSessionError::board_rejected;
        prepared.roster_error = board.error;
        return prepared;
    }

    prepared.board.node = where.node;
    prepared.board.encounter_id = where.encounter_id;
    prepared.board.excluded = board.excluded;
    prepared.board.roster = roster_now();
    prepared.board.store = live_.state.store;
    prepared.board.binding = board.binding;
    prepared.board.character_loss = authored_.character_loss;
    // And the Stages, so a menu that opens in the middle of this battle has
    // them without reaching back through the seam. Empty on every campaign
    // whose author did not ask for the picker, which is what makes the row
    // absent rather than each client having to know not to draw it.
    prepared.board.stages = stages();
    prepared_binding_ = board.binding;
    prepared_unit_types_ =
        cr::board_unit_types(board.encounter.definition);
    prepared_merchant_ = board.encounter.definition.battle_merchant;
    prepared_sight_.reset();
    if (board.encounter.definition.allied_sight_radius != 0U) {
        const auto& definition = board.encounter.definition;
        std::vector<std::uint8_t> remembered;
        if (options_.player_side != sim::Side::first ||
            !read_battle_exploration(live_, core::fnv1a64_bytes(package_->byte_data(), package_->byte_size()),
                                     prepared_encounter_, definition.width, definition.height, remembered)) {
            prepared.error = CampaignSessionError::board_rejected;
            return prepared;
        }
        prepared_sight_ = std::move(remembered);
    }
    prepared_ready_ = true;
    // The board goes to whoever is going to fight it. The session keeps the
    // binding and the unit-type table above, which is all a commit reads of it,
    // rather than a second whole encounter.
    prepared.encounter = std::move(board);
    return prepared;
}

// ---------------------------------------------------------------------------
// The Stage picker
// ---------------------------------------------------------------------------

std::vector<CampaignStage> CampaignSession::stages() const {
    std::vector<CampaignStage> listed;
    // The gate, and the only place it is asked. A build that did not ask for the
    // picker has no Stages to offer, which is what leaves every front end with
    // nothing to draw and nothing to decide.
    //
    // It is a build define rather than a setting in the project, and the
    // difference is the point. This is an aid for an image somebody makes to
    // debug with: the Nintendo 64's autopilot ROMs are selected the same way,
    // by `GRANDLEON_N64_AUTOPILOT`, and for the same reason. A project cannot
    // carry it, so it cannot be left switched on in a game somebody shares, and
    // no shipped package's bytes move for the sake of a testing aid.
    //
    // A jump moves the campaign and nothing else, so a Stage reached this way
    // has not recorded the objectives, set the flags or gained the characters
    // the ordinary route would have. That makes a jumped-into battle able to be
    // unwinnable and a flow able to reach a Stage it cannot leave, which is
    // tolerable in a debug image and is why it cannot reach any other kind.
    if (!options_.stage_picker || !live_.state.progress.active) {
        return listed;
    }

    // The order the flow reaches them in, walked breadth first from the entry
    // node, and it is derived rather than read because there is nothing to
    // read. A compiled campaign's nodes arrive sorted by identity, which is a
    // hash and therefore an order no person would recognise; the record carries
    // no ordinal, and adding one would change the bytes of every package ever
    // written for the sake of a testing aid.
    //
    // So the graph is asked instead, and its answer is better than the array
    // order would have been: this is the order a player *meets* the Stages,
    // with a branch listed where the branch happens. Deterministic, because
    // each node's edges are taken in exactly the order `select_transition`
    // considers them — conditional edges by ascending priority, then the single
    // unconditional fallback — and `validate_graph` refuses a repeated
    // priority, so there is never a tie to break. A campaign with no branches
    // at all comes out in the order it was written, which is Tarnholt's and
    // most games'.
    //
    // The walk is linear scans over a list of nodes, and the management stage
    // asks for it once per keystroke. That is deliberate rather than overlooked:
    // the whole of it is skipped by the return above for every build that was
    // not asked for the picker, so what pays for it is an image somebody makes to
    // debug with, and what it costs there is a graph of a few dozen nodes beside
    // a roster copy that screen was already making per keystroke.
    //
    // `queued` is both the queue and the record of what has been reached, which
    // is what makes a recombining flow list each Stage once and a cycle
    // terminate.
    std::vector<std::uint64_t> queued{authored_.entry_node_id};
    for (std::size_t at = 0; at < queued.size(); ++at) {
        const pr::CampaignNode* const node = node_by_id(queued[at]);
        if (node == nullptr) continue;
        std::vector<const pr::CampaignBranch*> ordered;
        ordered.reserve(node->branches.size());
        for (const pr::CampaignBranch& branch : node->branches) {
            ordered.push_back(&branch);
        }
        std::stable_sort(
            ordered.begin(), ordered.end(),
            [](const pr::CampaignBranch* lhs, const pr::CampaignBranch* rhs) {
                return lhs->priority < rhs->priority;
            }
        );
        const auto reach = [&queued](std::uint64_t target) {
            if (std::find(queued.begin(), queued.end(), target) != queued.end()) {
                return;
            }
            queued.push_back(target);
        };
        for (const pr::CampaignBranch* branch : ordered) reach(branch->target_id);
        if (node->has_unconditional_target) {
            reach(node->unconditional_target_id);
        }
    }

    for (const std::uint64_t node_id : queued) {
        const pr::CampaignNode* const found = node_by_id(node_id);
        // A Stage is a board somebody fights. Jumping to a story node would be
        // asking to watch a cutscene rather than to be anywhere, and the
        // campaign walks past one of its own accord the moment it stands there.
        if (found == nullptr ||
            found->kind != pr::CampaignNodeKind::encounter) {
            continue;
        }
        const pr::CampaignNode& node = *found;
        CampaignStage stage;
        stage.node_id = node.id;
        stage.encounter_id = node.encounter_id;
        // Through the campaign runtime's own derivation rather than a
        // reference assembled here, so a Stage's identity is the identity every
        // other part of this session compares against.
        stage.node = cr::campaign_node_ref(package_->game_id, node.id);
        const std::string_view name = pr::content_name(
            *package_, package_format::SectionType::encounters, node.encounter_id
        );
        stage.name.assign(name.begin(), name.end());
        // Where this campaign has been, out of the route it keeps. Not a count
        // and not a guess: the same record a save carries, so a resumed
        // campaign marks exactly the Stages the one that wrote it had stood on.
        for (const campaign::ProgressionEntry& step :
             live_.state.progress.history) {
            if (step.node == stage.node) {
                stage.reached = true;
                break;
            }
        }
        stage.standing = live_.state.progress.active_node == stage.node;
        listed.push_back(std::move(stage));
    }
    return listed;
}

StageJump CampaignSession::jump_to_stage(std::uint64_t node_id) {
    StageJump jump;
    if (!loaded_ || !live_.state.progress.active) {
        jump.error = CampaignSessionError::progression_rejected;
        return jump;
    }
    // Asked of the published list rather than of the graph, so that the one
    // gate above holds here too: a campaign whose author did not ask for the
    // picker offers no Stages, and therefore no Stage can be jumped to however
    // a front end came by a number.
    const std::vector<CampaignStage> listed = stages();
    const auto found = std::find_if(
        listed.begin(), listed.end(),
        [node_id](const CampaignStage& stage) { return stage.node_id == node_id; }
    );
    if (found == listed.end()) {
        jump.error = CampaignSessionError::progression_rejected;
        return jump;
    }
    jump.target = found->node;

    // Identified the way a management batch is, and for the same reasons: the
    // node the campaign is leaving as its content reference, a zero battle hash
    // because no battle produced this, and the count of committed outcomes so
    // that the second jump is a second move rather than a retry of the first.
    // Nothing here keeps a counter; that count is already campaign state and
    // already saved.
    //
    // It can never collide with a management batch at the same node and count,
    // because a management gesture always carries operations and this carries
    // none. That is the whole of the difference, and it is the honest one: a
    // jump records that the campaign moved and nothing else happened.
    const campaign::OutcomeSource source{
        live_.state.progress.active_node,
        0U,
        static_cast<std::uint64_t>(live_.state.applied_outcomes.size())
    };
    const campaign::CampaignOutcomeBatch batch =
        campaign::make_outcome_batch(source, {});
    auto previous = live_.state;
    jump.completion = campaign::jump_to_node(
        live_.state, graph_, batch, found->node
    );
    if (!jump.completion) {
        jump.error = CampaignSessionError::progression_rejected;
        return jump;
    }
    // The board the session was holding was the one at the node it has just
    // left. Dropping it here is what stops a commit arriving afterwards and
    // being charged to a Stage the player is no longer standing on.
    auto previous_sections = live_.retained;
    remove_active_battle_journal(live_);
    jump.save = save();
    jump.saved = jump.save == storage::StorageError::none;
    if (jump.saved) {
        prepared_ready_ = false;
        ++prepared_generation_;
    } else {
        live_.state = std::move(previous);
        live_.retained = std::move(previous_sections);
        jump.completion.advanced = false;
        jump.error = CampaignSessionError::stage_save_failed;
    }
    return jump;
}

bool CampaignSession::has_battle_checkpoint() const noexcept {
    return has_active_battle_journal(live_);
}

bool CampaignSession::has_battle_checkpoint(const std::vector<std::uint8_t>& bytes) {
    const auto envelope = campaign::decode_save_envelope(bytes, {});
    return envelope && std::any_of(envelope.decoded.sections.begin(), envelope.decoded.sections.end(),
        [](const auto& section) { return active_battle_section(section.type); });
}

bool CampaignSession::validate_restored_battle() {
    if (!has_battle_checkpoint()) return true;
    const auto prepared = prepare_board();
    if (prepared.error != CampaignSessionError::none) return false;
    const auto journal = make_battle_journal();
    return journal && verify_battle_checkpoint(prepared.encounter.encounter, *journal);
}

std::unique_ptr<BattleJournal> CampaignSession::make_battle_journal() {
    if (!prepared_ready_ || !uses_battle_journal()) return {};
    const BattleSlotWriter writer{this, [](void* context, const std::vector<std::uint8_t>& bytes) {
        auto& session = *static_cast<CampaignSession*>(context);
        return session.device_->write(session.options_.slot, bytes);
    }};
    const auto package_fingerprint = core::fnv1a64_bytes(package_->byte_data(), package_->byte_size());
    return std::make_unique<CampaignBattleJournal>(live_, requirement_of(*package_), prepared_merchant_,
        package_fingerprint, options_.local_players, merchant_members(prepared_binding_), writer, prepared_generation_
#ifdef GRANDLEON_WEAPON_CONDITION
        , tracks_weapon_copies()
#endif
    );
}

SessionError CampaignSession::play_prepared_battle(
    const pr::EncounterLoadResult& board, Presenter& presenter, BattleReport& report
) {
    if (!prepared_ready_) return SessionError::encounter_rejected;
    const bool retry = pr::allow_battle_retry(*package_);
    if (!uses_battle_journal()) {
        if (has_battle_checkpoint()) return SessionError::checkpoint_rejected;
        return play_battle(board, options_.player_side, presenter, report, retry);
    }
    auto journal = make_battle_journal();
    if (prepared_sight_) return play_battle(board, options_.player_side, presenter, report, retry,
                                            journal.get(), *prepared_sight_);
    return play_battle(board, options_.player_side, presenter, report, retry, journal.get());
}

CampaignSessionError CampaignSession::commit_battle(
    const BattleReport& battle,
    BattleAftermath& aftermath
) {
    aftermath = BattleAftermath{};
    if (!prepared_ready_ || battle.final_snapshot.collecting_loot)
        return CampaignSessionError::board_rejected;

    // What the battle did, as campaign consequences. The deaths are read off
    // the board through the binding; everything else is the campaign runtime's.
    const campaign::OutcomeSource source{
        campaign::DefinitionRef{
            package_->game_id,
            core::ContentCategory::encounter,
            prepared_encounter_
        },
        battle.canonical_hash,
        prepared_sequence_
    };
    const cr::BattleProgression progression = cr::derive_battle_progression(
        *package_, live_.state, prepared_unit_types_, prepared_binding_,
        battle.events, source, authored_.inventory_mode
    );
    if (!progression) return CampaignSessionError::progression_rejected;

    // What the characters did, first. A spend comes out of the spender's own
    // kit, and `apply_outcome` refuses every operation against a permanently
    // dead member. A character who drinks their last draught and then falls has
    // to be charged for it while they are still alive, or the batch refuses
    // itself. It is also the true sequence: the draught was drunk before the
    // blow landed.
    std::vector<campaign::CampaignOutcomeOperation> operations;
    const auto* merchant = prepared_merchant_ ? &*prepared_merchant_ : nullptr;
    if (!append_merchant_charges(live_.state, merchant, merchant_members(prepared_binding_), battle.events, operations))
        return CampaignSessionError::progression_rejected;
    // Acquisitions and later uses, drops or transfers run in battle order.
    operations.insert(operations.end(), progression.operations.begin(), progression.operations.end());
#ifdef GRANDLEON_WEAPON_CONDITION
    if (!cr::append_weapon_copy_consequences(operations, live_.state, package_->game_id, battle.final_snapshot,
        [&](sim::UnitId unit) { return prepared_binding_.persistent_of({unit}); })) {
        return CampaignSessionError::progression_rejected;
    }
#endif

    // Then who did not get up.
    //
    // Who *fell* is read off the board either way, because it happened either
    // way: a character at zero health left the battlefield when they reached it,
    // and no rule this campaign might have chosen changes that. What the rule
    // changes is only what is written down about it afterwards.
    //
    // Under the permanent rule that is a death: their kit returns to the store,
    // whatever is left of it after the spends above. That is
    // `record_permanent_death`'s own rule and not this file's.
    //
    // Under the recoverable rule it is no operation at all. Nothing needs
    // undoing, because a battle never wrote anything about them into the
    // campaign in the first place: health is battle-local and a member's record
    // holds their availability, their progression and their satchel, none of
    // which a fall touched. So they are simply still available, still carrying
    // what the battle left them with, and still on the next board. That the
    // softer rule is spelled by *omitting* an operation rather than by adding a
    // reviving one is the reason this option costs a byte and not a migration.

    std::vector<campaign::PersistentEntityId> fallen;
    for (const sim::UnitSnapshot& unit : battle.final_snapshot.units) {
        // Alive, and deliberately not `sim::on_board`. This asks who *fell*,
        // not who was standing at the bell: a character talked off the board
        // walked away with the health it had, and a wave the battle ended
        // before never arrived. Neither is a death, and recording either as one
        // is exactly the confusion the departure and arrival bits exist to
        // prevent. Health is the whole of the question here.
        if (unit.health > 0) continue;
        const campaign::PersistentEntityId member =
            prepared_binding_.persistent_of(campaign::BattleEntityId{unit.id});
        if (member.value == 0U) continue;
        fallen.push_back(member);
        const auto entry = std::find_if(members_.begin(), members_.end(),
            [member](const AuthoredMember& candidate) { return candidate.entry.member == member; });
        const bool permanent = entry != members_.end() &&
            entry->entry.defeat_policy == pr::DefeatPolicy::permanent;
        if (permanent) {
            operations.push_back(campaign::record_permanent_death(member,
                authored_.inventory_mode == sim::InventoryMode::carried
                    ? campaign::DeathInventory::require_empty
                    : campaign::DeathInventory::return_to_supplies));
        }
    }
    for (const sim::ObjectiveResult& objective : battle.objectives) {
        if (objective.state == sim::ObjectiveState::pending) continue;
        operations.push_back(campaign::record_objective(
            campaign::DefinitionRef{
                package_->game_id,
                core::ContentCategory::objective,
                objective.id
            },
            outcome_of(objective.state)
        ));
    }

    // Whoever this node was written to bring in joins in the battle's own
    // batch: one commit, one atomic set of consequences, and a recruit that
    // survives a save for exactly the same reason a death does.
    const std::vector<campaign::CampaignOutcomeOperation> joining =
        recruitment_at(prepared_node_id_);
    operations.insert(operations.end(), joining.begin(), joining.end());

    // And whatever winning this board was written to be worth, last, so that
    // adding it moved no operation that was already there. A reward is a grant
    // like any other: it goes into the store, and a node a route returns to
    // pays it again because its batch's sequence has moved.
    const std::vector<campaign::CampaignOutcomeOperation> given =
        grants_at(prepared_node_id_);
    operations.insert(operations.end(), given.begin(), given.end());

    const bool record_statistics = pr::show_end_statistics(*package_);
    if (record_statistics) {
        cr::append_battle_statistics(operations, live_.state, battle.final_snapshot, battle.events);
    } else {
        cr::append_defeat_marker(operations, live_.state, battle.outcome);
    }
    const auto batch = campaign::make_outcome_batch(source, std::move(operations));
    campaign::NodeCompletion completion;
    if (uses_battle_journal()) {
        auto candidate = live_;
        remove_active_battle_journal(candidate);
        if (prepared_sight_ && !store_battle_exploration(candidate,
                core::fnv1a64_bytes(package_->byte_data(), package_->byte_size()), prepared_encounter_,
                battle.final_snapshot.width, battle.final_snapshot.height, battle.explored_sight)) {
            return CampaignSessionError::board_rejected;
        }
        completion = campaign::complete_node(candidate.state, graph_, batch);
        if (!completion && !(completion.error == campaign::ProgressionError::blocked &&
                            battle.outcome == sim::Outcome::second_side_won)) {
            return CampaignSessionError::progression_rejected;
        }
        candidate.packages = {requirement_of(*package_)};
        const auto bytes = campaign::save_campaign(candidate);
        aftermath.save_error = bytes.empty() ? storage::StorageError::too_large : device_->write(options_.slot, bytes);
        if (aftermath.save_error != storage::StorageError::none) return CampaignSessionError::battle_save_failed;
        live_ = std::move(candidate);
    } else {
        completion = campaign::complete_node(live_.state, graph_, batch);
    }
    aftermath.node = prepared_node_;
    aftermath.encounter_id = prepared_encounter_;
    aftermath.outcome = battle.outcome;
    aftermath.canonical_hash = battle.canonical_hash;
    aftermath.progression = progression;
    aftermath.fallen = std::move(fallen);
    aftermath.character_loss = authored_.character_loss;
    aftermath.recruited =
        completion ? recruited_at(prepared_node_id_) : std::vector<RosterEntry>{};
    aftermath.roster = roster_now();
    aftermath.store = live_.state.store;
    aftermath.binding = prepared_binding_;
    aftermath.completion = completion;
    // What was kept of the board stays where it is rather than being given
    // back: `prepared_ready_` is what says a commit may read it, and the next
    // `prepare_board` overwrites both in place. On the allocator this exists
    // for, a free followed by an allocation of the same size is a worse trade
    // than reusing the capacity.
    prepared_ready_ = false;
    ++prepared_generation_;

    if (completion.error == campaign::ProgressionError::blocked &&
        battle.outcome == sim::Outcome::second_side_won) return CampaignSessionError::none;
    if (!completion) return CampaignSessionError::progression_rejected;
    if (!completion.advanced && !completion.already_advanced) {
        return CampaignSessionError::progression_rejected;
    }
    return CampaignSessionError::none;
}

// ---------------------------------------------------------------------------
// The company, between battles
// ---------------------------------------------------------------------------

void CampaignSession::ensure_shop_parties() {
    if (shop_parties_ready_) return;
    shop_parties_ready_ = true;
    if (options_.local_players <= 1U || std::none_of(authored_.nodes.begin(), authored_.nodes.end(),
        [](const auto& node) { return !node.shop_offers.empty(); })) return;
    for (const auto& node : authored_.nodes) {
        if (node.kind != pr::CampaignNodeKind::encounter) continue;
        const auto loaded = boards_->board(node.encounter_id);
        if (!loaded) continue;
        cr::ShopParty party; party.node_id = node.id;
        for (const auto& placement : loaded.placements) {
            for (const auto& unit : loaded.definition.units) {
                if (unit.id == placement.unit_id && unit.side == sim::Side::first)
                    party.members.push_back({placement.source_key_id, unit.local_player});
            }
        }
        shop_parties_.push_back(std::move(party));
    }
}

CompanyManagement CampaignSession::management() {
    CompanyManagement company;
    ensure_shop_parties();
    company.local_players = options_.local_players;
    company.inventory_mode = authored_.inventory_mode;
    const Standing where = standing();
    if (where.error != CampaignSessionError::none) {
        company.error = where.error;
        return company;
    }
    company.node = where.node;
    company.encounter_id = where.encounter_id;
    company.roster = roster_now();
    company.store = live_.state.store;
    company.has_shared_supplies = authored_.inventory_mode == sim::InventoryMode::legacy &&
        (!authored_.grants.empty() || std::any_of(company.store.begin(), company.store.end(),
            [](const auto& stack) { return stack.item.category != core::ContentCategory::currency; }));
    company.gold = campaign::item_quantity(live_.state, {},
        {package_->game_id, core::ContentCategory::currency, core::gold_currency_id});
    if (!prepared_ready_) {
        if (const auto* node = node_at(where.node)) {
            for (const auto& offer : node->shop_offers) {
                std::int64_t bought{};
                const bool valid = cr::shop_purchase_count(live_.state,
                    cr::shop_stock_key(package_->game_id, campaign_id_, node->id, offer.id), bought);
                const auto remaining = valid && bought < offer.stock
                    ? static_cast<std::uint32_t>(offer.stock - bought) : 0U;
                company.shop_offers.push_back({offer, remaining, offer.stock != 0U});
            }
        }
    }
    // The same list the board carries, on the screen a refused board sends the
    // player back to. Empty on every campaign whose author did not ask for the
    // picker, which is the one gate.
    company.stages = stages();

    // Which members the next board has somewhere to stand. A property of the
    // board rather than of the campaign, so it is decoded once per node and
    // read for every gesture after that.
    if (where.encounter_id == 0U) {
        placeable_encounter_ = 0U;
        placeable_.clear();
        placeable_capacity_ = 0U;
        placeable_has_deployment_options_ = false;
        return company;
    }
    if (placeable_encounter_ != where.encounter_id) {
        const pr::EncounterLoadResult board = boards_->board(where.encounter_id);
        placeable_ = cr::members_a_board_places(
            board, assignments_
        );
        placeable_capacity_ = board.deployment_capacity;
        placeable_has_deployment_options_ = board.deployment_zone_id != 0U;
        placeable_encounter_ = where.encounter_id;
    }
    company.placeable = placeable_;
    company.capacity = placeable_capacity_;
    company.has_deployment_options = placeable_has_deployment_options_;
    // Who would actually go, re-read on every gesture rather than cached with
    // the board: the placements are a property of the board and do not move,
    // and who is deployable is a property of the campaign and moves with every
    // bench.
    company.fielded = cr::members_a_board_fields(
        boards_->board(where.encounter_id), live_.state, assignments_
    );
    return company;
}

ManagementCommit CampaignSession::commit_management(
    std::vector<campaign::CampaignOutcomeOperation> operations
) {
    ManagementCommit result;
    if (!loaded_ || !live_.state.progress.active || has_battle_checkpoint() ||
        (prepared_ready_ && (prepared_merchant_ || prepared_sight_))) {
        result.error = ManagementError::not_managing;
        return result;
    }
    // Where the company is standing, what produced the batch, and how much this
    // campaign has already done. The node reference rather than an encounter
    // reference is what keeps a management batch and the battle fought at that
    // node from ever sharing an identity; the zero hash is honest because no
    // battle produced this; and the count of committed outcomes is what makes
    // the second identical gesture a second move rather than a retry of the
    // first. That count is already campaign state, already saved, and already
    // monotone, so nothing here keeps a counter of its own.
    const campaign::OutcomeSource source{
        live_.state.progress.active_node,
        0U,
        static_cast<std::uint64_t>(live_.state.applied_outcomes.size())
    };
    result.batch = campaign::make_outcome_batch(source, std::move(operations));
    auto previous = live_.state;
    result.application = campaign::apply_outcome(live_.state, result.batch);
    if (!result.application) return result;
    // Committed, so written. Management happens between battles, which is when
    // saves happen, and a screen that showed a moved draught the slot did not
    // hold would be showing a player something that will not be there tomorrow.
    result.save = save();
    result.saved = result.save == storage::StorageError::none;
    if (!result.saved) {
        live_.state = std::move(previous);
        result.error = ManagementError::save_failed;
    }
    return result;
}

ManagementCommit CampaignSession::buy_shop_offer(
    campaign::PersistentEntityId member, std::uint64_t offer_id, std::uint8_t player
) {
    ManagementCommit result;
    if (!loaded_ || !live_.state.progress.active || prepared_ready_ || has_battle_checkpoint() ||
        authored_.inventory_mode != sim::InventoryMode::carried) {
        result.error = ManagementError::not_managing;
        return result;
    }
    if (player < 1U || player > options_.local_players) {
        result.error = ManagementError::invalid_player;
        return result;
    }
    ensure_shop_parties();
    const auto* node = node_at(live_.state.progress.active_node);
    if (!node || node->kind != pr::CampaignNodeKind::encounter) {
        result.error = ManagementError::not_managing;
        return result;
    }
    const auto offer = std::find_if(node->shop_offers.begin(), node->shop_offers.end(),
        [offer_id](const auto& value) { return value.id == offer_id; });
    if (offer == node->shop_offers.end()) {
        result.error = ManagementError::unknown_offer;
        return result;
    }
    const auto roster = roster_now();
    const auto owner = std::find_if(roster.begin(), roster.end(),
        [member](const auto& value) { return value.member == member; });
    if (owner == roster.end()) {
        result.error = ManagementError::unknown_member;
        return result;
    }
    if (owner->local_player != player) {
        result.error = ManagementError::not_owner;
        return result;
    }
    auto purchase = cr::prepare_shop_purchase(live_.state, package_->game_id,
        campaign_id_, node->id, *offer, member,
        owner->states_carry_capacity, owner->carry_capacity);
    switch (purchase.error) {
        case cr::ShopError::none: break;
        case cr::ShopError::invalid_offer: result.error = ManagementError::unknown_offer; break;
        case cr::ShopError::invalid_member: result.error = ManagementError::unknown_member; break;
        case cr::ShopError::invalid_stock: result.error = ManagementError::invalid_stock; break;
        case cr::ShopError::sold_out: result.error = ManagementError::sold_out; break;
        case cr::ShopError::insufficient_gold: result.error = ManagementError::insufficient_gold; break;
        case cr::ShopError::inventory_full: result.error = ManagementError::inventory_full; break;
    }
    if (result.error != ManagementError::none) return result;
    const campaign::OutcomeSource source{live_.state.progress.active_node, 0U,
        static_cast<std::uint64_t>(live_.state.applied_outcomes.size())};
    result.batch = campaign::make_outcome_batch(source, std::move(purchase.operations));
    auto candidate = live_;
    result.application = campaign::apply_outcome(candidate.state, result.batch);
    if (!result.application) return result;
    candidate.packages = {requirement_of(*package_)};
    const auto bytes = campaign::save_campaign(candidate);
    result.save = bytes.empty() ? storage::StorageError::too_large : device_->write(options_.slot, bytes);
    if (result.save != storage::StorageError::none) {
        result.error = ManagementError::purchase_save_failed;
        return result;
    }
    live_ = std::move(candidate);
    result.saved = true;
    return result;
}

ManagementCommit CampaignSession::give_item(
    campaign::PersistentEntityId member,
    const campaign::DefinitionRef& item
) {
    if(item.category==core::ContentCategory::currency){
        ManagementCommit refused;refused.error=ManagementError::non_transferable_currency;return refused;
    }
    if (authored_.inventory_mode == sim::InventoryMode::carried) {
        ManagementCommit refused;
        refused.error = ManagementError::shared_supplies_disabled;
        return refused;
    }
    if (item.category == core::ContentCategory::weapon && authored_.inventory_mode==simulation::InventoryMode::legacy) {
        const auto found = std::find_if(members_.begin(), members_.end(),
            [member](const AuthoredMember& candidate) { return candidate.entry.member == member; });
        if (found != members_.end()) {
            for (const auto& authored : authored_.members) {
                if (authored.id != found->entry.placement_source_key || !authored.rules.states_weapon_affinities) continue;
                sim::WeaponDefinition weapon;
                if (item.package_id != package_->game_id || !pr::load_weapon_definition(*package_, item.stable_id, weapon) ||
                    std::find(authored.rules.weapon_affinities.begin(), authored.rules.weapon_affinities.end(), weapon.weapon_type) == authored.rules.weapon_affinities.end()) {
                    ManagementCommit refused;
                    refused.error = ManagementError::disallowed_weapon;
                    return refused;
                }
            }
        }
    }
    // Out of the store before into the hands. The batch is atomic either way,
    // since `apply_outcome` validates a complete candidate before it swaps. All
    // the order decides is which name the player is shown, and "the store has
    // none of those" is the one they need.
    return commit_management(
        {campaign::consume_item(campaign::PersistentEntityId{}, item, 1U),
         campaign::add_item(member, item, 1U)}
    );
}

ManagementCommit CampaignSession::take_item(
    campaign::PersistentEntityId member,
    const campaign::DefinitionRef& item
) {
    if (authored_.inventory_mode == sim::InventoryMode::carried) {
        ManagementCommit refused;
        refused.error = ManagementError::shared_supplies_disabled;
        return refused;
    }
    return commit_management(
        {campaign::consume_item(member, item, 1U),
         campaign::add_item(campaign::PersistentEntityId{}, item, 1U)}
    );
}

ManagementCommit CampaignSession::set_fielded(
    campaign::PersistentEntityId member,
    bool fielded
) {
    return commit_management({campaign::set_availability(
        member,
        fielded ? campaign::Availability::available
                : campaign::Availability::retired
    )});
}

ManagementCommit CampaignSession::set_player_name(
    campaign::PersistentEntityId member,
    std::string_view requested_name
) {
    std::string name{requested_name.data(), requested_name.size()};
    ManagementCommit result;
    if (!loaded_ || !live_.state.progress.active || has_battle_checkpoint() ||
        (prepared_ready_ && (prepared_merchant_ || prepared_sight_))) {
        result.error = ManagementError::not_managing;
        return result;
    }
    const auto authored = std::find_if(
        members_.begin(), members_.end(),
        [member](const AuthoredMember& candidate) {
            return candidate.entry.member == member;
        }
    );
    if (authored == members_.end() ||
        campaign::find_unit(live_.state, member) == nullptr) {
        result.error = ManagementError::unknown_member;
        return result;
    }
    if (!authored->entry.player_nameable) {
        result.error = ManagementError::fixed_name;
        return result;
    }
    trim_player_name(name);
    const bool use_authored_default = name == authored->entry.authored_name;
    if (!use_authored_default && !campaign::player_name_is_valid(name)) {
        result.error = ManagementError::invalid_name;
        return result;
    }
    campaign::CampaignState candidate = live_.state;
    auto position = std::lower_bound(
        candidate.player_names.begin(), candidate.player_names.end(), member,
        [](const campaign::PlayerName& current,
           campaign::PersistentEntityId value) {
            return current.member < value;
        }
    );
    if (use_authored_default) {
        if (position != candidate.player_names.end() &&
            position->member == member) {
            candidate.player_names.erase(position);
        }
    } else if (position != candidate.player_names.end() &&
               position->member == member) {
        position->value.assign(name.data(), name.size());
    } else {
        candidate.player_names.insert(
            position,
            campaign::PlayerName{
                member, std::string{name.data(), name.size()}
            }
        );
    }
    if (campaign::validate(candidate) != campaign::StateError::none) {
        result.error = ManagementError::invalid_name;
        return result;
    }
    auto previous = std::move(live_.state);
    live_.state = std::move(candidate);
    result.save = save();
    result.saved = result.save == storage::StorageError::none;
    if (!result.saved) {
        live_.state = std::move(previous);
        result.error = ManagementError::save_failed;
    }
    return result;
}

std::vector<std::uint8_t> CampaignSession::save_bytes() {
    if (!loaded_) return {};
    live_.packages = {requirement_of(*package_)};
    return campaign::save_campaign(live_);
}

storage::StorageError CampaignSession::save() {
    const auto bytes = save_bytes();
    if (bytes.empty()) return storage::StorageError::io_failure;
    return device_->write(options_.slot, bytes);
}

// ---------------------------------------------------------------------------
// The terminal's driver
// ---------------------------------------------------------------------------

CampaignSessionError run_persistent_campaign(
    const package_format::LoadedPackage& package,
    std::uint64_t campaign_id,
    Presenter& presenter,
    CampaignNarrator& narrator,
    storage::SlotStorage& device,
    const CampaignSessionOptions& options
) {
    const PackageBoards boards{package, options.local_players};
    CampaignSession session{package, campaign_id, boards, device, options};

    SlotFailure failure;
    bool refused = false;
    bool resumed = false;
    const CampaignSessionError begun = session.begin(failure, refused, resumed);
    if (refused && (begun == CampaignSessionError::none ||
                    begun == CampaignSessionError::resume_refused)) {
        narrator.slot_refused(failure);
    }
    if (begun != CampaignSessionError::none) return begun;

    narrator.campaign_begun(
        session.roster(), session.store(), options.slot, resumed
    );

    // The bound is on the *graph*, not on the sitting: it catches a flow that
    // neither ends nor moves and would otherwise spin with nobody touching a
    // button. So the two places below that move the campaign because a player
    // asked for a Stage give the count back before going round again. A jump is
    // a press, and a press is not a stall; a tester who takes two hundred of
    // them should not be told their campaign's flow has stopped working.
    for (int guard = 0; guard < 256; ++guard) {
        const CampaignSession::Standing where = session.standing();
        if (where.error != CampaignSessionError::none) return where.error;

        const bool resuming_battle = session.has_battle_checkpoint();
        if (resuming_battle && where.kind != pr::CampaignNodeKind::encounter) {
            return CampaignSessionError::resume_refused;
        }
        if (!resuming_battle) present_dialogue_sequence(package, where.dialogue_ids, presenter);

        if (where.kind == pr::CampaignNodeKind::terminal) {
            if (pr::show_end_statistics(package)) presenter.campaign_ended(session.statistics());
            else if (session.finished_in_defeat()) presenter.campaign_defeated();
            else presenter.campaign_ended();
            return CampaignSessionError::none;
        }
        if (where.kind == pr::CampaignNodeKind::story) {
            std::vector<RosterEntry> joined;
            const CampaignSessionError moved = session.advance_story(joined);
            if (moved != CampaignSessionError::none) return moved;
            if (!joined.empty()) narrator.members_joined(joined);
            continue;
        }

        // The company, before the board. The stage stands here and nowhere
        // else, which is what makes it reached after a battle, after a story
        // node, on a resume and before the first board without four rules
        // saying so. Every gesture inside it commits and saves itself, so
        // leaving in the middle of it loses nothing.
        //
        // The board is inside the same loop because a board the roster refuses
        // sends the player back to the company. `prepare_board` publishes
        // nothing when it refuses and commits nothing either way, so a company
        // that benched everybody, or benched the character an objective names,
        // is told the roster's own word for it and given the chance to field
        // somebody again.
        CampaignSession::PreparedBoard prepared;
        bool published = false;
        bool jumped = false;
        if (resuming_battle) {
            prepared = session.prepare_board();
            if (prepared.error != CampaignSessionError::none) return prepared.error;
            published = true;
        }
        for (int attempts = 0; attempts < 64 && !published && !jumped; ++attempts) {
            bool proceeding = false;
            bool leaving = false;
            for (int gestures = 0; gestures < 4096 && !proceeding; ++gestures) {
                CompanyManagement company = session.management();
                if (company.error != CampaignSessionError::none) {
                    return company.error;
                }
                company.refused = prepared.roster_error;
                if (gestures == 0) narrator.management_opened(company);
                const ManagementIntent intent =
                    narrator.next_management_intent(company);
                switch (intent.verb) {
                    case ManagementVerb::none:
                        continue;
                    case ManagementVerb::quit:
                        leaving = true;
                        proceeding = true;
                        continue;
                    case ManagementVerb::proceed:
                        proceeding = true;
                        continue;
                    case ManagementVerb::jump: {
                        // The campaign moves, so this stage is over whatever it
                        // said about the company. Both flags are set: the inner
                        // loop stops asking about a company that is about to be
                        // standing somewhere else, and the outer one stops
                        // trying to publish the board it could not publish.
                        const auto jump = session.jump_to_stage(intent.stage);
                        narrate_jump(narrator, jump, options.slot);
                        jumped = static_cast<bool>(jump);
                        proceeding = jumped;
                        continue;
                    }
                    case ManagementVerb::buy:
                        narrator.management_committed(session.buy_shop_offer(intent.member, intent.shop_offer, intent.shop_player));
                        continue;
                    case ManagementVerb::give:
                        narrator.management_committed(
                            session.give_item(intent.member, intent.item)
                        );
                        continue;
                    case ManagementVerb::take:
                        narrator.management_committed(
                            session.take_item(intent.member, intent.item)
                        );
                        continue;
                    case ManagementVerb::field:
                        narrator.management_committed(
                            session.set_fielded(intent.member, true)
                        );
                        continue;
                    case ManagementVerb::bench:
                        narrator.management_committed(
                            session.set_fielded(intent.member, false)
                        );
                        continue;
                    case ManagementVerb::rename:
                        narrator.management_committed(
                            session.set_player_name(intent.member, intent.name)
                        );
                        continue;
                }
            }
            if (leaving) return CampaignSessionError::none;
            // A jump left this node, so there is no board here to publish and
            // no company here to manage. The outer loop stands the player
            // wherever they went.
            if (jumped) break;

            prepared = session.prepare_board();
            published = prepared.error == CampaignSessionError::none;
            // Only a roster refusal is a company the player can change. A board
            // the package could not decode is not, and is reported rather than
            // asked about again.
            if (!published &&
                (prepared.error != CampaignSessionError::board_rejected ||
                 prepared.roster_error == cr::RosterError::none)) {
                return prepared.error;
            }
        }
        if (jumped) {
            --guard;
            continue;
        }
        if (!published) return prepared.error;
        if (options.checkpoint_before_battle && !resuming_battle) {
            narrator.campaign_saved(options.slot, session.save());
        }
        narrator.board_prepared(prepared.board);
        presenter.battle_route(
            prepared.board.node.stable_id,
            prepared.board.encounter_id,
            prepared.encounter.encounter.map_id
        );

        BattleReport battle;
        const auto played = session.play_prepared_battle(prepared.encounter.encounter, presenter, battle);
        if (played == SessionError::checkpoint_rejected) return CampaignSessionError::resume_refused;
        if (played == SessionError::checkpoint_failed) return CampaignSessionError::battle_save_failed;
        if (played != SessionError::none) return CampaignSessionError::board_rejected;
        // A player who left for another Stage left this battle too, so the
        // paragraph below applies to them in full: this fight committed
        // nothing. What is different is that they said where they were going,
        // and the campaign goes there before the loop comes round again.
        //
        // A refusal is narrated and not fatal. The campaign stands where it
        // stood, which is the Stage whose battle was just abandoned, and the
        // player is handed their company back rather than the session ending
        // under an error nobody asked for.
        if (battle.jump_to_stage != 0U) {
            narrate_jump(
                narrator, session.jump_to_stage(battle.jump_to_stage),
                options.slot
            );
            --guard;
            continue;
        }
        // An unfinished fight is not an outcome. The slot still holds the
        // campaign as it stood after the last battle, which is the honest
        // meaning of leaving in the middle of one.
        if (battle.quit || battle.outcome == sim::Outcome::ongoing) {
            return CampaignSessionError::none;
        }

        BattleAftermath aftermath;
        const CampaignSessionError committed =
            session.commit_battle(battle, aftermath);
        if (committed == CampaignSessionError::battle_save_failed) {
            narrator.campaign_saved(options.slot, aftermath.save_error);
            return committed;
        }
        if (committed == CampaignSessionError::board_rejected) return committed;
        // The aftermath is narrated and the campaign is saved whether or not
        // the campaign moved. A node the graph has no route out of still buried
        // somebody and still taught somebody something, and losing that because
        // the author wrote no losing branch would be the client disagreeing
        // with the rules about what happened.
        if (committed != CampaignSessionError::progression_rejected ||
            aftermath.encounter_id != 0U) {
            narrator.battle_aftermath(aftermath);
            if (!aftermath.recruited.empty()) {
                narrator.members_joined(aftermath.recruited);
            }
            const auto& definition = prepared.encounter.encounter.definition;
            const auto saved = (definition.battle_merchant || definition.allied_sight_radius != 0U)
                ? aftermath.save_error : session.save();
            narrator.campaign_saved(options.slot, saved);
        }
        if (committed != CampaignSessionError::none) return committed;
    }
    return CampaignSessionError::flow_stalled;
}

}  // namespace grandleon::client
