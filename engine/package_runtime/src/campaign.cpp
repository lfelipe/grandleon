// SPDX-License-Identifier: MIT
#include <grandleon/package_runtime/campaign.hpp>
#include <grandleon/package_runtime/inventory.hpp>
#include <grandleon/package_runtime/encounter_loader.hpp>
#include <grandleon/package_runtime/starting_kit.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace grandleon::package_runtime {
namespace {

class Reader final {
public:
    Reader(
        const package_format::LoadedPackage& package,
        const package_format::RecordView& record
    )
        : bytes_(package.byte_data()),
          cursor_(record.payload_offset),
          end_(static_cast<std::size_t>(record.payload_offset) +
               record.payload_size) {}

    bool u8(std::uint8_t& value) {
        if (remaining() < 1) return false;
        value = bytes_[cursor_++];
        return true;
    }

    bool u16(std::uint16_t& value) {
        if (remaining() < 2) return false;
        value = static_cast<std::uint16_t>(
            bytes_[cursor_] |
            (static_cast<std::uint16_t>(bytes_[cursor_ + 1]) << 8U)
        );
        cursor_ += 2;
        return true;
    }

    bool u32(std::uint32_t& value) {
        if (remaining() < 4) return false;
        value = 0;
        for (unsigned shift = 0; shift < 32; shift += 8) {
            value |= static_cast<std::uint32_t>(bytes_[cursor_++]) << shift;
        }
        return true;
    }

    bool u64(std::uint64_t& value) {
        if (remaining() < 8) return false;
        value = 0;
        for (unsigned shift = 0; shift < 64; shift += 8) {
            value |= static_cast<std::uint64_t>(bytes_[cursor_++]) << shift;
        }
        return true;
    }

    bool skip_string() {
        std::uint16_t size = 0;
        if (!u16(size) || remaining() < size) return false;
        cursor_ += size;
        return true;
    }

    // A length-prefixed string, reported as where it is in the package rather
    // than copied out of it: the bytes outlive every definition decoded from
    // them, and a console has no allocator to spare for a name it will print
    // once. An offset rather than a pointer, so that the answer stays right
    // across a copy of the package and across an append to its bytes.
    bool string(std::uint32_t& offset, std::uint16_t& size) {
        std::uint16_t length = 0;
        if (!u16(length) || remaining() < length) return false;
        offset = static_cast<std::uint32_t>(cursor_);
        size = length;
        cursor_ += length;
        return true;
    }

    [[nodiscard]] std::size_t remaining() const noexcept {
        return cursor_ <= end_ ? end_ - cursor_ : 0;
    }

    [[nodiscard]] bool finished() const noexcept {
        return cursor_ == end_;
    }

private:
    const std::uint8_t* bytes_;
    std::size_t cursor_;
    std::size_t end_;
};

// The fewest bytes each repeated thing in a campaign record can occupy, so a
// declared count can be measured against the bytes actually present before any
// container is asked to hold that many. Each is the record's fixed fields with
// every variable part at its shortest: a node with no dialogue, no target and
// no branches; a member whose name is empty; a specificity with no deltas.
//
// They are checked by division rather than multiplication, because the product
// of a hostile count and a stride is not representable everywhere the quotient
// is.
constexpr std::size_t node_minimum_size = 23;
constexpr std::size_t member_minimum_size = 26;
constexpr std::size_t grant_minimum_size = 20;
constexpr std::size_t specificity_minimum_size = 10;

}  // namespace

std::string_view error_name(CampaignError error) noexcept {
    switch (error) {
        case CampaignError::none: return "none";
        case CampaignError::missing_section: return "missing_section";
        case CampaignError::missing_record: return "missing_record";
        case CampaignError::malformed_payload: return "malformed_payload";
        case CampaignError::missing_reference: return "missing_reference";
        case CampaignError::unsupported_flow: return "unsupported_flow";
        case CampaignError::already_complete: return "already_complete";
        case CampaignError::outcome_incomplete: return "outcome_incomplete";
    }
    return "unknown";
}

std::string_view CampaignMember::name_in(
    const package_format::LoadedPackage& package
) const noexcept {
    const std::uint8_t* const bytes = package.byte_data();
    const std::size_t begin = name_offset;
    const std::size_t size = name_size;
    // Bounded again here rather than trusted from the decode. The decode
    // checked these bytes against the package it read them from, and this is
    // the only place that can check them against the package in hand.
    if (bytes == nullptr || size == 0 || begin > package.byte_size() ||
        size > package.byte_size() - begin) {
        return {};
    }
    return std::string_view(
        reinterpret_cast<const char*>(bytes + begin), size
    );
}

std::string_view character_loss_name(CharacterLoss loss) noexcept {
    switch (loss) {
        case CharacterLoss::permanent: return "permanent";
        case CharacterLoss::recoverable: return "recoverable";
    }
    return "unknown";
}

std::string_view local_player_mode_name(LocalPlayerMode mode) noexcept {
    switch (mode) {
        case LocalPlayerMode::one: return "one";
        case LocalPlayerMode::two: return "two";
        case LocalPlayerMode::choice: return "choice";
    }
    return "unknown";
}

CampaignLoadResult load_campaign(
    const package_format::LoadedPackage& package,
    std::uint64_t campaign_id
) {
    auto fail = [](CampaignError error) {
        CampaignLoadResult result;
        result.error = error;
        return result;
    };
    if (package.find(package_format::SectionType::campaigns) == nullptr) {
        return fail(CampaignError::missing_section);
    }
    const auto* record =
        package.find(package_format::SectionType::campaigns, campaign_id);
    if (record == nullptr) return fail(CampaignError::missing_record);

    if (!validate_inventory_sections(package)) return fail(CampaignError::malformed_payload);
#ifdef GRANDLEON_WEAPON_CONDITION
    const auto* condition = package.find(package_format::SectionType::weapon_condition);
    if ((condition != nullptr) != ((package.required_features & package_format::feature_weapon_condition) != 0))
        return fail(CampaignError::malformed_payload);
    if (condition != nullptr) {
        if (condition->flags != package_format::section_flag_required || condition->records.empty())
            return fail(CampaignError::malformed_payload);
        for (const auto& entry : condition->records) {
            if (!package.find(package_format::SectionType::campaigns, entry.stable_id) ||
                inventory_mode(package, package_format::SectionType::campaign_inventory, entry.stable_id)
                    != simulation::InventoryMode::carried)
                return fail(CampaignError::malformed_payload);
        }
    }
#endif
    if (const auto* shops = package.find(package_format::SectionType::campaign_shops)) {
        if (shops->flags != package_format::section_flag_required || shops->records.empty())
            return fail(CampaignError::malformed_payload);
        if (!package.find(package_format::SectionType::currencies, core::gold_currency_id))
            return fail(CampaignError::missing_reference);
        for (const auto& entry : shops->records) {
            if (!package.find(package_format::SectionType::campaigns, entry.stable_id) ||
                inventory_mode(package, package_format::SectionType::campaign_inventory, entry.stable_id) != simulation::InventoryMode::carried)
                return fail(CampaignError::malformed_payload);
        }
    }
    // Every rule record must belong to an existing campaign, even if this
    // caller selected a different one. Optional flags would let older engines
    // silently ignore gameplay rules, so only the required encoding is valid.
    if (const auto* rules = package.find(package_format::SectionType::member_rules)) {
        if (rules->flags != package_format::section_flag_required || rules->records.empty())
            return fail(CampaignError::malformed_payload);
        for (const auto& entry : rules->records) {
            if (package.find(package_format::SectionType::campaigns, entry.stable_id) == nullptr)
                return fail(CampaignError::missing_reference);
        }
    }
    CampaignLoadResult result;
    result.definition.inventory_mode = inventory_mode(package,package_format::SectionType::campaign_inventory,campaign_id);
    const package_format::SectionView* player_modes =
        package.find(package_format::SectionType::campaign_players);
    if (player_modes != nullptr) {
        const auto* mode_record = package.find(
            package_format::SectionType::campaign_players, campaign_id
        );
        if (mode_record == nullptr) {
            return fail(CampaignError::malformed_payload);
        }
        Reader mode_reader(package, *mode_record);
        std::uint8_t encoded_mode = 0;
        if (!mode_reader.u8(encoded_mode) || !mode_reader.finished() ||
            encoded_mode < static_cast<std::uint8_t>(LocalPlayerMode::one) ||
            encoded_mode > static_cast<std::uint8_t>(LocalPlayerMode::choice)) {
            return fail(CampaignError::malformed_payload);
        }
        result.definition.player_mode =
            static_cast<LocalPlayerMode>(encoded_mode);
    }

    Reader reader(package, *record);
    std::uint16_t node_count = 0;
    if (!reader.skip_string() ||
        !reader.u64(result.definition.entry_node_id) ||
        !reader.u16(node_count) || node_count == 0 ||
        static_cast<std::size_t>(node_count) >
            reader.remaining() / node_minimum_size) {
        return fail(CampaignError::malformed_payload);
    }
    result.definition.nodes.reserve(node_count);
    std::set<std::uint64_t> node_ids;
    for (std::uint16_t index = 0; index < node_count; ++index) {
        CampaignNode node;
        std::uint8_t encoded_kind = 0;
        std::uint16_t target_count = 0;
        std::uint16_t dialogue_count = 0;
        if (!reader.u64(node.id) || !reader.u8(encoded_kind) ||
            !reader.u64(node.encounter_id) || !reader.u16(dialogue_count) ||
            node.id == 0 || !node_ids.insert(node.id).second) {
            return fail(CampaignError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < dialogue_count; ++index) {
            std::uint64_t dialogue_id = 0;
            if (!reader.u64(dialogue_id)) {
                return fail(CampaignError::malformed_payload);
            }
            node.dialogue_ids.push_back(dialogue_id);
        }
        if (!reader.u16(target_count)) {
            return fail(CampaignError::malformed_payload);
        }
        if (encoded_kind == 1U || encoded_kind == 3U) {
            node.kind = encoded_kind == 1U ? CampaignNodeKind::encounter
                                           : CampaignNodeKind::story;
            if (node.kind == CampaignNodeKind::encounter) {
                if (node.encounter_id == 0 ||
                    package.find(
                        package_format::SectionType::encounters,
                        node.encounter_id
                    ) == nullptr) {
                    return fail(CampaignError::missing_reference);
                }
            } else if (node.encounter_id != 0) {
                return fail(CampaignError::unsupported_flow);
            }
            // At most one unconditional transition. More than one would make
            // the taken edge depend on authoring order.
            if (target_count > 1U) return fail(CampaignError::unsupported_flow);
            if (target_count == 1U) {
                if (!reader.u64(node.unconditional_target_id)) {
                    return fail(CampaignError::malformed_payload);
                }
                node.has_unconditional_target = true;
            }
        } else if (encoded_kind == 2U) {
            node.kind = CampaignNodeKind::terminal;
            if (node.encounter_id != 0 || target_count != 0) {
                return fail(CampaignError::unsupported_flow);
            }
        } else {
            return fail(CampaignError::unsupported_flow);
        }

        std::uint16_t branch_count = 0;
        if (!reader.u16(branch_count)) {
            return fail(CampaignError::malformed_payload);
        }
        if (node.kind == CampaignNodeKind::terminal && branch_count != 0U) {
            return fail(CampaignError::unsupported_flow);
        }
        for (std::uint16_t branch_index = 0; branch_index < branch_count;
             ++branch_index) {
            CampaignBranch branch;
            std::uint8_t encoded_combinator = 0;
            std::uint16_t predicate_count = 0;
            if (!reader.u64(branch.target_id) || !reader.u16(branch.priority) ||
                !reader.u8(encoded_combinator) ||
                !reader.u16(predicate_count)) {
                return fail(CampaignError::malformed_payload);
            }
            if (encoded_combinator < 1U || encoded_combinator > 3U ||
                predicate_count == 0U) {
                return fail(CampaignError::unsupported_flow);
            }
            // `not` negates exactly one predicate, which is what the source
            // schema allows; anything else would be ambiguous.
            if (encoded_combinator == 3U && predicate_count != 1U) {
                return fail(CampaignError::unsupported_flow);
            }
            branch.combinator =
                encoded_combinator == 2U   ? ConditionCombinator::any
                : encoded_combinator == 3U ? ConditionCombinator::none
                                           : ConditionCombinator::all;
            for (std::uint16_t index = 0; index < predicate_count; ++index) {
                CampaignPredicate predicate;
                std::uint8_t encoded_kind = 0;
                if (!reader.u64(predicate.subject) ||
                    !reader.u8(encoded_kind)) {
                    return fail(CampaignError::malformed_payload);
                }
                // Three is a world flag, four is an inventory count in the
                // shared store, and each brings its own tail. One and two are
                // an objective's two results, exactly as they always were, and
                // they bring nothing, so a package that asks only about
                // objectives is read by byte-identical code paths.
                if (encoded_kind == 3U) {
                    std::uint8_t value_type = 0;
                    std::uint64_t raw = 0;
                    if (!reader.u8(value_type) || !reader.u64(raw)) {
                        return fail(CampaignError::malformed_payload);
                    }
                    // The world-value vocabulary is boolean and integer. A
                    // third type is a package this runtime cannot evaluate,
                    // and saying so beats guessing.
                    if (value_type != 1U && value_type != 2U) {
                        return fail(CampaignError::unsupported_flow);
                    }
                    predicate.kind = CampaignPredicateKind::world_flag_equals;
                    predicate.value_type = value_type;
                    predicate.value = static_cast<std::int64_t>(raw);
                    branch.predicates.push_back(predicate);
                    continue;
                }
                if (encoded_kind == 4U) {
                    std::uint32_t quantity = 0;
                    if (!reader.u32(quantity)) {
                        return fail(CampaignError::malformed_payload);
                    }
                    if (predicate.subject == 0U || quantity == 0U) {
                        return fail(CampaignError::unsupported_flow);
                    }
                    predicate.kind = CampaignPredicateKind::inventory_at_least;
                    predicate.value = static_cast<std::int64_t>(quantity);
                    branch.predicates.push_back(predicate);
                    continue;
                }
                if (encoded_kind != 1U && encoded_kind != 2U) {
                    return fail(CampaignError::unsupported_flow);
                }
                predicate.kind = CampaignPredicateKind::objective_result;
                predicate.result = encoded_kind == 1U
                                       ? ObjectiveOutcome::satisfied
                                       : ObjectiveOutcome::failed;
                branch.predicates.push_back(predicate);
            }
            node.branches.push_back(std::move(branch));
        }
        if (node.kind != CampaignNodeKind::terminal &&
            !node.has_unconditional_target && node.branches.empty()) {
            return fail(CampaignError::unsupported_flow);
        }
        std::stable_sort(
            node.branches.begin(),
            node.branches.end(),
            [](const CampaignBranch& lhs, const CampaignBranch& rhs) {
                return lhs.priority < rhs.priority;
            }
        );
        result.definition.nodes.push_back(node);
    }
    // The company, if the package carries one. A campaign compiled before
    // rosters were authorable ends at its last node and decodes exactly as it
    // always did; whoever needs a company refuses that campaign by its own
    // name rather than inventing one here.
    if (reader.remaining() != 0U) {
        std::uint16_t member_count = 0;
        if (!reader.u16(member_count) ||
            static_cast<std::size_t>(member_count) >
                reader.remaining() / member_minimum_size) {
            return fail(CampaignError::malformed_payload);
        }
        result.definition.members.reserve(member_count);
        std::set<std::uint64_t> member_ids;
        for (std::uint16_t index = 0; index < member_count; ++index) {
            CampaignMember member;
            if (!reader.u64(member.id) ||
                !reader.string(member.name_offset, member.name_size) ||
                !reader.u64(member.unit_type_id) ||
                !reader.u64(member.join_node_id) || member.id == 0U ||
                member.unit_type_id == 0U ||
                !member_ids.insert(member.id).second) {
                return fail(CampaignError::malformed_payload);
            }
            result.definition.members.push_back(member);
        }
        // What the campaign puts in its store by authoring, if the package
        // carries any. A campaign compiled before grants were authorable ends
        // at its last member and decodes exactly as it always did, and so does
        // one that grants nothing.
        if (reader.remaining() != 0U) {
            std::uint16_t grant_count = 0;
            if (!reader.u16(grant_count) ||
                static_cast<std::size_t>(grant_count) >
                    reader.remaining() / grant_minimum_size) {
                return fail(CampaignError::malformed_payload);
            }
            result.definition.grants.reserve(grant_count);
            for (std::uint16_t index = 0; index < grant_count; ++index) {
                CampaignItemGrant grant;
                if (!reader.u64(grant.join_node_id) ||
                    !reader.u64(grant.item_id) ||
                    !reader.u32(grant.quantity) || grant.item_id == 0U ||
                    grant.quantity == 0U) {
                    return fail(CampaignError::malformed_payload);
                }
                result.definition.grants.push_back(grant);
            }
            // What the author wrote about individual members beyond their unit
            // types, if the package carries any. A campaign compiled before
            // specificities were authorable ends at its last grant and decodes
            // exactly as it always did, and so does one in which nobody is
            // written to be anything but their class.
            //
            // Nested inside the grants tail rather than beside it, because
            // these are positional tails and "the bytes ran out" is how each
            // one says it is absent. A campaign that authors a specificity and
            // no grants therefore writes a grant count of zero to hold this
            // tail's place, which the loop above reads as no grants: the same
            // campaign it would have decoded either way.
            if (reader.remaining() != 0U) {
                std::uint16_t specificity_count = 0;
                if (!reader.u16(specificity_count) ||
                    static_cast<std::size_t>(specificity_count) >
                        reader.remaining() / specificity_minimum_size) {
                    return fail(CampaignError::malformed_payload);
                }
                result.definition.specificities.reserve(specificity_count);
                for (std::uint16_t index = 0; index < specificity_count;
                     ++index) {
                    MemberSpecificity specificity;
                    std::uint8_t delta_count = 0;
                    if (!reader.u64(specificity.member_id) ||
                        !reader.u8(delta_count) ||
                        specificity.member_id == 0U ||
                        delta_count > specific_stat_count) {
                        return fail(CampaignError::malformed_payload);
                    }
                    for (std::uint8_t entry = 0; entry < delta_count; ++entry) {
                        std::uint8_t stat = 0;
                        std::uint16_t delta = 0;
                        // An unknown selector is refused rather than skipped. A
                        // package naming a stat this engine does not have was
                        // written by a newer compiler, and reading it as "the
                        // deltas I recognised and a shrug" would be a board
                        // that silently differs from the one the author built.
                        //
                        // A written zero is refused for the reason the compiler
                        // refuses one: it is an author saying nothing with a
                        // number, and omitting is how nothing is said. That
                        // every written delta is therefore non-zero is what
                        // makes the duplicate check below a comparison against
                        // zero rather than a second array of flags.
                        if (!reader.u8(stat) || !reader.u16(delta) ||
                            stat >= specific_stat_count || delta == 0U ||
                            specificity.stat_deltas[stat] != 0) {
                            return fail(CampaignError::malformed_payload);
                        }
                        specificity.stat_deltas[stat] =
                            static_cast<std::int16_t>(delta);
                    }
                    if (!reader.u8(specificity.reach_bonus) ||
                        specificity.empty()) {
                        return fail(CampaignError::malformed_payload);
                    }
                    result.definition.specificities.push_back(specificity);
                }
                // And what this campaign does when somebody falls, if the
                // package says anything about it. A campaign compiled before a
                // project could state a rule ends at its last specificity and
                // decodes exactly as it always did: as a campaign whose
                // characters are lost permanently, which is the only thing every
                // campaign before this ever meant.
                //
                // Nested inside the specificity tail rather than beside it, for
                // the reason that tail is nested inside the grants tail: these
                // are positional and "the bytes ran out" is how each one says it
                // is absent. A project that states a rule and authors no
                // specificities therefore writes a specificity count of zero to
                // hold this tail's place, exactly as one that authors a
                // specificity and no grants writes a grant count of zero.
                //
                // Both bytes are refused rather than shrugged at when they say
                // something this engine does not know. A package written by a
                // newer compiler that states a rule this one has never heard of
                // would otherwise be played under a rule its author did not
                // choose, and getting that wrong costs a player a character.
                if (reader.remaining() != 0U) {
                    std::uint8_t loss = 0;
                    std::uint8_t testing = 0;
                    if (!reader.u8(loss) || !reader.u8(testing) ||
                        (loss !=
                             static_cast<std::uint8_t>(CharacterLoss::permanent) &&
                         loss !=
                             static_cast<std::uint8_t>(CharacterLoss::recoverable)) ||
                        testing > 1U) {
                        return fail(CampaignError::malformed_payload);
                    }
                    result.definition.character_loss =
                        static_cast<CharacterLoss>(loss);
                    result.definition.invulnerable_for_testing = testing != 0U;
                    // And the weapons the company is handed, if the package
                    // carries any. A campaign compiled before a weapon could
                    // be handed over ends at its loss rule and decodes exactly
                    // as it always did, as a campaign handed none.
                    //
                    // Nested inside the loss tail for the reason that tail is
                    // nested inside the specificities: these are positional
                    // and "the bytes ran out" is how each says it is absent. A
                    // campaign that hands over a weapon and states no loss
                    // rule therefore writes the rule it already meant to hold
                    // this tail's place, exactly as one that authors a
                    // specificity and no grants writes a grant count of zero.
                    //
                    // The records join the store's own table rather than
                    // sitting apart: a grant is a grant, and which of the two
                    // tables it was written in is a fact about the bytes and
                    // not about the campaign.
                    if (reader.remaining() != 0U) {
                        std::uint16_t weapon_grant_count = 0;
                        if (!reader.u16(weapon_grant_count) ||
                            static_cast<std::size_t>(weapon_grant_count) >
                                reader.remaining() / grant_minimum_size) {
                            return fail(CampaignError::malformed_payload);
                        }
                        for (std::uint16_t index = 0;
                             index < weapon_grant_count; ++index) {
                            CampaignItemGrant grant;
                            if (!reader.u64(grant.join_node_id) ||
                                !reader.u64(grant.weapon_id) ||
                                !reader.u32(grant.quantity) ||
                                grant.weapon_id == 0U || grant.quantity == 0U) {
                                return fail(CampaignError::malformed_payload);
                            }
                            result.definition.grants.push_back(grant);
                        }
                    }
                }
            }
        }
    }
    if (!reader.finished()) return fail(CampaignError::malformed_payload);

    // Optional sparse permission to replace an authored default name. The
    // campaign record above remains the source of every actual name; absence
    // of this section, or of this campaign's record, therefore means every
    // name is fixed exactly as it was in packages compiled before the option
    // existed. Decode without another container so both console runtimes pay
    // no allocation for the join.
    if (const auto* nameable_record = package.find(
            package_format::SectionType::player_nameable_members,
            campaign_id
        )) {
        Reader nameable_reader(package, *nameable_record);
        std::uint16_t count = 0;
        if (!nameable_reader.u16(count) || count == 0U ||
            static_cast<std::size_t>(count) >
                nameable_reader.remaining() / sizeof(std::uint64_t)) {
            return fail(CampaignError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t member_id = 0;
            if (!nameable_reader.u64(member_id)) {
                return fail(CampaignError::malformed_payload);
            }
            const auto found = std::find_if(
                result.definition.members.begin(),
                result.definition.members.end(),
                [member_id](const CampaignMember& member) {
                    return member.id == member_id;
                }
            );
            if (found == result.definition.members.end() ||
                found->player_nameable) {
                return fail(CampaignError::malformed_payload);
            }
            found->player_nameable = true;
        }
        if (!nameable_reader.finished()) {
            return fail(CampaignError::malformed_payload);
        }
    }

    if (const auto* record = package.find(package_format::SectionType::character_starts, campaign_id)) {
        Reader starts(package, *record);
        std::uint16_t count = 0;
        if (!starts.u16(count) || count == 0 || starts.remaining() != static_cast<std::size_t>(count) * 10U) {
            return fail(CampaignError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t id = 0;
            std::uint8_t level = 0, fixed = 0;
            if (!starts.u64(id) || !starts.u8(level) || level == 0 || level > core::maximum_starting_level ||
                !starts.u8(fixed) || fixed > 1U || (level == 1U && fixed == 0)) return fail(CampaignError::malformed_payload);
            const auto member = std::find_if(result.definition.members.begin(), result.definition.members.end(),
                [id](const CampaignMember& entry) { return entry.id == id; });
            if (member == result.definition.members.end() || member->start.authored()) return fail(CampaignError::malformed_payload);
            member->start = {level, fixed != 0};
        }
    }
    if (const auto* record = package.find(package_format::SectionType::member_rules, campaign_id)) {
        Reader rules_reader(package, *record);
        std::uint16_t count = 0;
        if (!rules_reader.u16(count) || count == 0U ||
            static_cast<std::size_t>(count) > rules_reader.remaining() / 9U) {
            return fail(CampaignError::malformed_payload);
        }
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t id = 0;
            std::uint8_t flags = 0;
            if (!rules_reader.u64(id) || !rules_reader.u8(flags) || flags == 0U || (flags & ~15U) != 0U)
                return fail(CampaignError::malformed_payload);
            const auto found = std::find_if(result.definition.members.begin(), result.definition.members.end(),
                [id](const CampaignMember& member) { return member.id == id; });
            if (found == result.definition.members.end() || found->rules.member_id != 0U)
                return fail(CampaignError::malformed_payload);
            MemberRules& rules = found->rules;
            rules.member_id = id;
            const auto read_ids = [&](std::vector<std::uint64_t>& ids, package_format::SectionType category) {
                std::uint16_t size = 0;
                if (!rules_reader.u16(size) || static_cast<std::size_t>(size) > rules_reader.remaining() / 8U) return false;
                ids.reserve(size);
                for (std::uint16_t entry = 0; entry < size; ++entry) {
                    std::uint64_t value = 0;
                    if (!rules_reader.u64(value) || value == 0U ||
                        package.find(category, value) == nullptr ||
                        std::find(ids.begin(), ids.end(), value) != ids.end()) return false;
                    ids.push_back(value);
                }
                return true;
            };
            rules.states_weapon_affinities = (flags & 1U) != 0U;
            rules.states_starting_weapons = (flags & 2U) != 0U;
            if (rules.states_weapon_affinities && !read_ids(rules.weapon_affinities, package_format::SectionType::weapon_types))
                return fail(CampaignError::malformed_payload);
            if (rules.states_starting_weapons && !read_ids(rules.starting_weapons, package_format::SectionType::weapons))
                return fail(CampaignError::malformed_payload);
            if ((flags & 4U) != 0U) {
                std::uint8_t policy = 0;
                if (!rules_reader.u8(policy) || policy < 1U || policy > 3U)
                    return fail(CampaignError::malformed_payload);
                rules.defeat_policy = static_cast<DefeatPolicy>(policy);
            }
            rules.states_carry_capacity = (flags & 8U) != 0;
            if(rules.states_carry_capacity &&
               (!rules_reader.u16(rules.carry_capacity) || rules.carry_capacity>64U ||
                result.definition.inventory_mode!=simulation::InventoryMode::carried))
                return fail(CampaignError::malformed_payload);
        }
        if (!rules_reader.finished()) return fail(CampaignError::malformed_payload);
        for (const auto& member : result.definition.members) {
            const auto& rules = member.rules;
            if (rules.member_id == 0U) continue;
            const auto inherited = load_unit_starting_weapons(package, member.unit_type_id);
            if (!inherited) return fail(CampaignError::missing_reference);
            const auto& kit = rules.states_starting_weapons ? rules.starting_weapons : inherited.weapons;
            for (const auto id : kit) {
                simulation::WeaponDefinition weapon;
                if (!load_weapon_definition(package, id, weapon) ||
                    (weapon.weapon_type != 0U && package.find(package_format::SectionType::weapon_types, weapon.weapon_type) == nullptr))
                    return fail(CampaignError::missing_reference);
                if (rules.states_weapon_affinities && std::find(rules.weapon_affinities.begin(), rules.weapon_affinities.end(), weapon.weapon_type) == rules.weapon_affinities.end())
                    return fail(CampaignError::malformed_payload);
            }
        }
    }

#ifdef GRANDLEON_WEAPON_CONDITION
    if (const auto* encoded = package.find(package_format::SectionType::weapon_condition, campaign_id)) {
        Reader copies(package, *encoded);
        std::uint16_t count{};
        if (!copies.u16(count) || count == 0 || count > core::maximum_weapon_copies ||
            copies.remaining() != 26U * count) return fail(CampaignError::malformed_payload);
        std::set<std::uint64_t> ids;
        for (std::uint16_t i = 0; i < count; ++i) {
            std::uint64_t owner{};
            core::WeaponCondition copy;
            if (!copies.u64(owner) || !copies.u64(copy.copy_id) || copy.copy_id == 0 ||
                copy.copy_id == UINT64_MAX || !ids.insert(copy.copy_id).second ||
                !copies.u64(copy.weapon_id) || !copies.u16(copy.uses) ||
                !package.find(package_format::SectionType::weapons, copy.weapon_id))
                return fail(CampaignError::malformed_payload);
            const auto member = std::find_if(result.definition.members.begin(), result.definition.members.end(),
                [owner](const auto& value) { return value.id == owner; });
            if (member == result.definition.members.end()) return fail(CampaignError::missing_reference);
            member->rules.member_id = owner;
            member->rules.starting_weapon_copies.push_back(copy);
        }
    }
#endif
    const auto find_node = [&result](std::uint64_t id) {
        return std::find_if(
            result.definition.nodes.begin(),
            result.definition.nodes.end(),
            [id](const CampaignNode& node) { return node.id == id; }
        );
    };
    if (find_node(result.definition.entry_node_id) ==
        result.definition.nodes.end()) {
        return fail(CampaignError::missing_reference);
    }
    for (const CampaignNode& node : result.definition.nodes) {
        if (node.has_unconditional_target &&
            find_node(node.unconditional_target_id) ==
                result.definition.nodes.end()) {
            return fail(CampaignError::missing_reference);
        }
        for (const CampaignBranch& branch : node.branches) {
            if (find_node(branch.target_id) == result.definition.nodes.end()) {
                return fail(CampaignError::missing_reference);
            }
        }
    }
    for (const CampaignMember& member : result.definition.members) {
        if (member.join_node_id != 0U &&
            find_node(member.join_node_id) == result.definition.nodes.end()) {
            return fail(CampaignError::missing_reference);
        }
    }
    if (result.definition.inventory_mode == simulation::InventoryMode::carried &&
        !result.definition.grants.empty()) return fail(CampaignError::malformed_payload);
    for (const auto& node : result.definition.nodes) {
        if (node.kind == CampaignNodeKind::encounter &&
            inventory_mode(package, package_format::SectionType::encounter_inventory, node.encounter_id) !=
                result.definition.inventory_mode) return fail(CampaignError::malformed_payload);
    }
    if (result.definition.inventory_mode == simulation::InventoryMode::legacy) {
        for (const auto& member : result.definition.members) {
            const auto role = unit_inventory_rules(package, member.unit_type_id);
            if (role.states_carry_capacity || role.drop_weapon_id) return fail(CampaignError::malformed_payload);
        }
    }
    for (const CampaignItemGrant& grant : result.definition.grants) {
        if (grant.join_node_id != 0U &&
            find_node(grant.join_node_id) == result.definition.nodes.end()) {
            return fail(CampaignError::missing_reference);
        }
    }
    if (const auto* shops = package.find(package_format::SectionType::campaign_shops, campaign_id)) {
        Reader shop_reader(package, *shops);
        std::uint16_t count{};
        if (!shop_reader.u16(count) || !count || count > result.definition.nodes.size())
            return fail(CampaignError::malformed_payload);
        std::set<std::uint64_t> nodes;
        for (std::uint16_t index = 0; index < count; ++index) {
            std::uint64_t node_id{};
            std::uint16_t offer_count{};
            if (!shop_reader.u64(node_id) || !nodes.insert(node_id).second ||
                !shop_reader.u16(offer_count) || !offer_count || offer_count > 32U)
                return fail(CampaignError::malformed_payload);
            auto node = std::find_if(result.definition.nodes.begin(), result.definition.nodes.end(),
                [node_id](const auto& value) { return value.id == node_id; });
            if (node == result.definition.nodes.end() || node->kind != CampaignNodeKind::encounter)
                return fail(CampaignError::malformed_payload);
            std::set<std::uint64_t> ids;
            if (const auto* merchant = package.find(package_format::SectionType::battle_merchants, node->encounter_id)) {
                Reader merchant_reader(package, *merchant);
                std::uint64_t merchant_offer_id{};
                if (!merchant_reader.u64(merchant_offer_id) || merchant_offer_id == 0) {
                    return fail(CampaignError::malformed_payload);
                }
                ids.insert(merchant_offer_id);
            }
            for (std::uint16_t row = 0; row < offer_count; ++row) {
                ShopOffer offer;
                std::uint32_t category{};
                if (!shop_reader.u64(offer.id) || !offer.id || !ids.insert(offer.id).second ||
                    !shop_reader.u32(category) || !shop_reader.u64(offer.content_id) ||
                    !shop_reader.u16(offer.price) || !offer.price || offer.price > 32767U ||
                    !shop_reader.u16(offer.stock)) return fail(CampaignError::malformed_payload);
                offer.category = static_cast<core::ContentCategory>(category);
                const auto section = offer.category == core::ContentCategory::weapon ? package_format::SectionType::weapons :
                    package_format::SectionType::items;
                if ((offer.category != core::ContentCategory::weapon && offer.category != core::ContentCategory::item) ||
                    !package.find(section, offer.content_id)) return fail(CampaignError::missing_reference);
                node->shop_offers.push_back(offer);
            }
        }
        if (shop_reader.remaining()) return fail(CampaignError::malformed_payload);
    }
    if (player_modes == nullptr) {
        // Before campaigns stated launch policy, the console launchers used
        // authored Player 2 ownership as the signal that a campaign could be
        // shared. Preserve that answer for old packages, but only for the
        // encounters this campaign can actually reach: another campaign in
        // the same package may make a different choice.
        for (const CampaignNode& node : result.definition.nodes) {
            if (node.kind == CampaignNodeKind::encounter &&
                package.find(
                    package_format::SectionType::placement_players,
                    node.encounter_id
                ) != nullptr) {
                result.definition.player_mode = LocalPlayerMode::choice;
                break;
            }
        }
    }
    std::sort(
        result.definition.nodes.begin(),
        result.definition.nodes.end(),
        [](const CampaignNode& lhs, const CampaignNode& rhs) {
            return lhs.id < rhs.id;
        }
    );
    return result;
}

CampaignCursor::CampaignCursor(CampaignDefinition definition)
    : definition_(std::move(definition)) {
    const auto found = std::lower_bound(
        definition_.nodes.begin(),
        definition_.nodes.end(),
        definition_.entry_node_id,
        [](const CampaignNode& node, std::uint64_t id) {
            return node.id < id;
        }
    );
    // load_campaign guarantees the entry node exists, but this constructor is
    // public API over any definition. A missing entry must not leave the
    // cursor indexing past the node list, so it degrades to an immediately
    // complete synthetic terminal instead.
    if (found == definition_.nodes.end() ||
        found->id != definition_.entry_node_id) {
        definition_.nodes.push_back(
            {definition_.entry_node_id, CampaignNodeKind::terminal,
             0, {}, 0, false, {}, {}}
        );
        current_index_ = definition_.nodes.size() - 1;
        return;
    }
    current_index_ =
        static_cast<std::size_t>(found - definition_.nodes.begin());
}

const CampaignNode& CampaignCursor::current() const noexcept {
    return definition_.nodes[current_index_];
}

bool CampaignCursor::complete() const noexcept {
    return current().kind == CampaignNodeKind::terminal;
}

namespace {

bool holds(
    const CampaignPredicate& predicate,
    const std::vector<simulation::ObjectiveResult>& objectives,
    const std::vector<simulation::BattleRouteFlag>& flags
) noexcept {
    if (predicate.kind == CampaignPredicateKind::world_flag_equals) {
        const auto flag = std::find_if(flags.begin(), flags.end(),
            [&predicate](const auto& value) { return value.id == predicate.subject; });
        const auto kind = static_cast<simulation::BattleRouteFlagKind>(predicate.value_type);
        if (flag == flags.end()) {
            return kind == simulation::BattleRouteFlagKind::boolean && predicate.value == 0;
        }
        return flag->kind == kind && flag->value == predicate.value;
    }
    if (predicate.kind != CampaignPredicateKind::objective_result) {
        return false;
    }
    for (const simulation::ObjectiveResult& objective : objectives) {
        if (objective.id != predicate.subject) continue;
        return predicate.result == ObjectiveOutcome::satisfied
                   ? objective.state == simulation::ObjectiveState::satisfied
                   : objective.state == simulation::ObjectiveState::failed;
    }
    // An objective the encounter never reported cannot have reached a result.
    return false;
}

bool matches(
    const CampaignBranch& branch,
    const std::vector<simulation::ObjectiveResult>& objectives,
    const std::vector<simulation::BattleRouteFlag>& flags
) noexcept {
    if (branch.predicates.empty()) return false;
    switch (branch.combinator) {
        case ConditionCombinator::all:
            for (const CampaignPredicate& predicate : branch.predicates) {
                if (!holds(predicate, objectives, flags)) return false;
            }
            return true;
        case ConditionCombinator::any:
            for (const CampaignPredicate& predicate : branch.predicates) {
                if (holds(predicate, objectives, flags)) return true;
            }
            return false;
        case ConditionCombinator::none:
            return !holds(branch.predicates.front(), objectives, flags);
    }
    return false;
}

}  // namespace

CampaignError CampaignCursor::advance_story() noexcept {
    if (complete()) return CampaignError::already_complete;
    if (current().kind != CampaignNodeKind::story) {
        return CampaignError::unsupported_flow;
    }
    return advance_after(
        simulation::Outcome::first_side_won,
        {}
    );
}

CampaignError CampaignCursor::advance_after(
    simulation::Outcome outcome
) noexcept {
    return advance_after(outcome, {});
}

CampaignError CampaignCursor::advance_after(
    simulation::Outcome outcome,
    const std::vector<simulation::ObjectiveResult>& objectives,
    const std::vector<simulation::Event>& events
) {
    if (complete()) return CampaignError::already_complete;
    if (outcome == simulation::Outcome::ongoing) return CampaignError::outcome_incomplete;
    for (const auto& event : events) {
        simulation::visit_battle_route_flags(event, [&](const auto& flag) {
            const auto previous = std::find_if(route_flags_.begin(), route_flags_.end(),
                [&flag](const auto& value) { return value.id == flag.id; });
            if (previous == route_flags_.end()) route_flags_.push_back(flag);
            else *previous = flag;
        });
    }
    return advance_after(outcome, objectives);
}

CampaignError CampaignCursor::advance_after(
    simulation::Outcome outcome,
    const std::vector<simulation::ObjectiveResult>& objectives
) noexcept {
    if (complete()) return CampaignError::already_complete;
    if (outcome == simulation::Outcome::ongoing) {
        return CampaignError::outcome_incomplete;
    }
    const CampaignNode& node = current();
    std::uint64_t target = 0;
    bool decided = false;
    // Branches are already ordered by ascending priority value.
    for (const CampaignBranch& branch : node.branches) {
        if (matches(branch, objectives, route_flags_)) {
            target = branch.target_id;
            decided = true;
            break;
        }
    }
    if (!decided) {
        if (!node.has_unconditional_target) {
            return CampaignError::unsupported_flow;
        }
        target = node.unconditional_target_id;
    }
    const auto found = std::lower_bound(
        definition_.nodes.begin(),
        definition_.nodes.end(),
        target,
        [](const CampaignNode& candidate, std::uint64_t id) {
            return candidate.id < id;
        }
    );
    // The same reason the constructor checks its entry node: `load_campaign`
    // resolves every branch target and every unconditional target against the
    // node list, but this is public API over any definition, and a target the
    // list does not hold must not leave the cursor indexing past it. Refused
    // by name and the cursor left where it stood, because a definition naming
    // a node it does not have is a definition to say no to rather than a
    // campaign to keep walking.
    if (found == definition_.nodes.end() || found->id != target) {
        return CampaignError::missing_reference;
    }
    current_index_ =
        static_cast<std::size_t>(found - definition_.nodes.begin());
    return CampaignError::none;
}

}  // namespace grandleon::package_runtime
