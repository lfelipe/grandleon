// SPDX-License-Identifier: MIT
// The neutral boundary between a real Grandleon package/simulation and the
// experimental Mipsync renderer. It exports facts, never Mipsync structs: the
// target-side generator may change without teaching the engine about a third-
// party renderer ABI.

#include <grandleon/core/content_identity.hpp>
#include <grandleon/core/random.hpp>
#include <grandleon/package_format/package.hpp>
#include <grandleon/package_runtime/encounter_loader.hpp>
#include <grandleon/package_runtime/campaign.hpp>
#include <grandleon/package_runtime/starting_kit.hpp>
#include <grandleon/package_runtime/inventory.hpp>
#include <grandleon/package_runtime/dialogue.hpp>
#include <grandleon/package_runtime/localization.hpp>
#include <grandleon/package_runtime/manifest.hpp>
#include <grandleon/package_runtime/names.hpp>
#include <grandleon/package_runtime/presentation.hpp>
#include <grandleon/package_runtime/progression.hpp>
#include <grandleon/simulation/encounter.hpp>

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <set>
#include <string>
#include <vector>

namespace core = grandleon::core;
namespace pf = grandleon::package_format;
namespace pr = grandleon::package_runtime;
namespace sim = grandleon::simulation;

namespace {

void write_id(std::ostream& output, std::uint64_t id) {
    // JSON numbers cannot carry every content identity losslessly in common
    // consumers. Decimal strings can, and Python's target generator reads them
    // without a second binary format.
    output << '"' << id << '"';
}

void write_string(std::ostream& output, std::string_view value) {
    output << '"';
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (byte) {
            case '"': output << "\\\""; break;
            case '\\': output << "\\\\"; break;
            case '\n': output << "\\n"; break;
            case '\r': output << "\\r"; break;
            case '\t': output << "\\t"; break;
            default:
                if (byte >= 32U) output << static_cast<char>(byte);
                break;
        }
    }
    output << '"';
}

std::string first_dialogue_text(
    const pf::LoadedPackage& package,
    const pr::CampaignDefinition& campaign,
    std::uint64_t node_id,
    std::string_view language
) {
    for (const pr::CampaignNode& node : campaign.nodes) {
        if (node.id != node_id || node.dialogue_ids.empty()) continue;
        const pr::DialogueLoadResult dialogue = pr::load_dialogue(
            package, node.dialogue_ids.front()
        );
        if (!dialogue || dialogue.dialogue.lines.empty()) return {};
        const std::string_view source = dialogue.dialogue.lines.front().text;
        return std::string(pr::localized_dialogue_line(
            package, language, node.dialogue_ids.front(), 0U, "text", source
        ));
    }
    return {};
}

void write_dialogue_lines(
    std::ostream& output, const pf::LoadedPackage& package,
    const pr::CampaignNode& node, std::string_view language
) {
    output << '[';
    bool first = true;
    for (const auto dialogue_id : node.dialogue_ids) {
        const auto loaded = pr::load_dialogue(package, dialogue_id);
        if (!loaded) continue;
        for (std::size_t index = 0; index < loaded.dialogue.lines.size(); ++index) {
            if (!first) output << ',';
            first = false;
            const auto& line = loaded.dialogue.lines[index];
            output << "{\"speaker\":";
            write_string(output, pr::localized_dialogue_line(
                package, language, dialogue_id, index, "speaker", line.speaker));
            output << ",\"text\":";
            write_string(output, pr::localized_dialogue_line(
                package, language, dialogue_id, index, "text", line.text));
            output << ",\"unit_type_id\":";
            const auto* type = loaded.dialogue.speaker_unit_type(line);
            write_id(output, type ? *type : 0U);
            output << ",\"backdrop\":" << static_cast<unsigned>(loaded.dialogue.backdrop) << '}';
        }
    }
    output << ']';
}

unsigned resolved_presentation_value(std::uint8_t value) {
    return value == 255U ? 0U : static_cast<unsigned>(value);
}

void write_speakers(
    std::ostream& output, const pf::LoadedPackage& package,
    const pr::CampaignDefinition& campaign,
    const std::vector<pr::EncounterMoment>& moments,
    const pr::Presentation& presentation
) {
    std::set<std::uint64_t> types;
    const auto collect = [&](std::uint64_t dialogue_id) {
        const auto loaded = pr::load_dialogue(package, dialogue_id);
        if (loaded) for (const auto type : loaded.dialogue.cast) {
            if (type != 0U) types.insert(type);
        }
    };
    for (const auto& node : campaign.nodes)
        for (const auto id : node.dialogue_ids) collect(id);
    for (const auto& moment : moments) collect(moment.dialogue_id);
    output << '[';
    bool first = true;
    for (const auto type : types) {
        if (!first) output << ',';
        first = false;
        output << "{\"unit_type_id\":";
        write_id(output, type);
        output << ",\"name\":";
        write_string(output, pr::content_name(package, pf::SectionType::unit_types, type));
        output << ",\"style\":" << resolved_presentation_value(presentation.character_style_of_unit_type(type))
               << ",\"archetype\":" << resolved_presentation_value(presentation.archetype_of_unit_type(type))
               << ",\"figure\":" << resolved_presentation_value(presentation.character_figure_of_unit_type(type))
               << ",\"colour\":" << resolved_presentation_value(presentation.colour_of_unit_type(type)) << '}';
    }
    output << ']';
}

std::string campaign_node_name(
    const pf::LoadedPackage& package,
    const pr::CampaignNode& node,
    std::uint64_t campaign_id,
    std::string_view language
) {
    std::string source;
    if (node.kind == pr::CampaignNodeKind::encounter && node.encounter_id != 0U) {
        source = std::string(pr::content_name(
            package, pf::SectionType::encounters, node.encounter_id
        ));
    } else {
        source = node.kind == pr::CampaignNodeKind::terminal
            ? "Campaign ended" : "Story";
    }
    return std::string(pr::localized_campaign_node_name(
        package, language, campaign_id, node.id, source
    ));
}

void write_moments(
    std::ostream& output,
    const std::vector<pr::EncounterMoment>& moments
) {
    output << '[';
    for (std::size_t index = 0; index < moments.size(); ++index) {
        if (index != 0U) output << ',';
        const pr::EncounterMoment& moment = moments[index];
        output << "{\"id\":";
        write_id(output, moment.id);
        output << ",\"trigger\":" << static_cast<unsigned>(moment.trigger)
               << ",\"placement_id\":";
        write_id(output, moment.placement_id);
        output << ",\"dialogue_id\":";
        write_id(output, moment.dialogue_id);
        output << '}';
    }
    output << ']';
}

void write_localized_moments(
    std::ostream& output,
    const pf::LoadedPackage& package,
    const std::vector<pr::EncounterMoment>& moments,
    std::string_view language
) {
    output << '[';
    for (std::size_t index = 0; index < moments.size(); ++index) {
        if (index != 0U) output << ',';
        const pr::EncounterMoment& moment = moments[index];
        const pr::DialogueLoadResult loaded = pr::load_dialogue(
            package, moment.dialogue_id
        );
        output << "{\"dialogue_id\":";
        write_id(output, moment.dialogue_id);
        output << ",\"lines\":[";
        if (loaded) {
            for (std::size_t line_index = 0;
                 line_index < loaded.dialogue.lines.size(); ++line_index) {
                if (line_index != 0U) output << ',';
                const pr::DialogueLine& line =
                    loaded.dialogue.lines[line_index];
                output << "{\"speaker\":";
                write_string(output, pr::localized_dialogue_line(
                    package, language, moment.dialogue_id, line_index,
                    "speaker", line.speaker
                ));
                output << ",\"text\":";
                write_string(output, pr::localized_dialogue_line(
                    package, language, moment.dialogue_id, line_index,
                    "text", line.text
                ));
                output << ",\"unit_type_id\":";
                const auto* type = loaded.dialogue.speaker_unit_type(line);
                write_id(output, type ? *type : 0U);
                output << ",\"backdrop\":" << static_cast<unsigned>(loaded.dialogue.backdrop) << '}';
            }
        }
        output << "]}";
    }
    output << ']';
}

template<class Values> void write_numbers(std::ostream&, const Values&);

void write_campaign(
    std::ostream& output,
    const pf::LoadedPackage& package,
    const pr::CampaignDefinition& campaign,
    std::uint64_t campaign_id,
    std::uint64_t current_encounter_id,
    const sim::EncounterDefinition& encounter,
    std::string_view language
) {
    output << "{\"id\":";
    write_id(output, campaign_id);
    output << ",\"show_end_statistics\":" << pr::show_end_statistics(package);
    output << ",\"allow_battle_retry\":" << pr::allow_battle_retry(package);
    output << ",\"inventory_mode\":" << static_cast<unsigned>(campaign.inventory_mode);
    output << ",\"uses_starting_stats\":" << (package.find(pf::SectionType::starting_stat_ranges) != nullptr ||
        package.find(pf::SectionType::character_starts, campaign_id) != nullptr);
    output << ",\"grants\":[";
    for (std::size_t row = 0; row < campaign.grants.size(); ++row) {
        const auto& grant = campaign.grants[row];
        if (row != 0U) output << ',';
        output << "{\"item_id\":";
        write_id(output, grant.item_id);
        output << ",\"weapon_id\":";
        write_id(output, grant.weapon_id);
        output << ",\"node_id\":";
        write_id(output, grant.join_node_id);
        output << ",\"quantity\":" << grant.quantity << '}';
    }
    output << ']';
    output << ",\"entry_node_id\":";
    write_id(output, campaign.entry_node_id);
    output << ",\"player_mode\":"
           << static_cast<unsigned>(campaign.player_mode);
    output << ",\"permanent_loss\":" << (campaign.character_loss == pr::CharacterLoss::permanent ? 1 : 0);
    output << ",\"company_endures\":" << (campaign.invulnerable_for_testing ? 1 : 0);
    output << ",\"current_node_id\":";
    std::uint64_t current_node_id = 0U;
    for (const pr::CampaignNode& node : campaign.nodes) {
        if (node.kind == pr::CampaignNodeKind::encounter &&
            node.encounter_id == current_encounter_id) {
            current_node_id = node.id;
            break;
        }
    }
    write_id(output, current_node_id);
    output << ",\"objective\":";
    if (!encounter.objectives.empty()) {
        const std::uint64_t objective_id = encounter.objectives.front().id;
        const std::string_view source = pr::content_name(
            package, pf::SectionType::objectives,
            objective_id
        );
        write_string(output, pr::localized_objective_name(
            package, language, objective_id, source
        ));
    } else {
        write_string(output, {});
    }
    output << ",\"shop_parties\":[";
    bool first_party = true;
    for (const auto& node : campaign.nodes) {
        if (node.kind != pr::CampaignNodeKind::encounter) continue;
        const auto board = pr::load_encounter(package, node.encounter_id, {2U});
        if (!board) throw std::runtime_error("Cannot resolve shop army ownership");
        if (!first_party) output << ',';
        first_party = false;
        output << "{\"node_id\":"; write_id(output, node.id);
        output << ",\"members\":[";
        bool first_member = true;
        for (const auto& placement : board.placements) for (const auto& unit : board.definition.units) {
            if (unit.id != placement.unit_id || unit.side != sim::Side::first) continue;
            if (!first_member) output << ',';
            first_member = false;
            output << "{\"source_id\":"; write_id(output, placement.source_key_id);
            output << ",\"player\":" << static_cast<unsigned>(unit.local_player) << '}';
        }
        output << "]}";
    }
    output << ']';
    output << ",\"members\":[";
    for (std::size_t member_index = 0;
         member_index < campaign.members.size(); ++member_index) {
        if (member_index != 0U) output << ',';
        const pr::CampaignMember& member = campaign.members[member_index];
        output << "{\"persistent_id\":" << member_index + 1U
               << ",\"source_id\":";
        write_id(output, member.id);
        output << ",\"unit_type_id\":";
        write_id(output, member.unit_type_id);
        output << ",\"join_node_id\":";
        write_id(output, member.join_node_id);
        output << ",\"name\":";
        write_string(output, member.name_in(package));
        output << ",\"player_nameable\":" << (member.player_nameable ? 1 : 0);
        output << ",\"starting_level\":" << static_cast<unsigned>(member.start.level)
               << ",\"fixed_starting_stats\":" << member.start.fixed_stats;
        core::RoleStartingStats starting_stats;
        (void)pr::load_role_starting_stats(package, member.unit_type_id, starting_stats);
        if (starting_stats.authored()) {
            output << ",\"starting_ranges\":[";
            for (std::size_t index = 0; index < starting_stats.ranges.size(); ++index) {
                if (index != 0) output << ',';
                const auto& range = starting_stats.ranges[index];
                output << '[' << range.low << ',' << range.high << ']';
            }
            output << ']';
        }
        output << ",\"weapon_affinities\":"; write_numbers(output, member.rules.weapon_affinities);
        output << ",\"starting_weapons\":"; write_numbers(output, member.rules.starting_weapons);
        output << ",\"states_weapon_affinities\":" << (member.rules.states_weapon_affinities ? 1 : 0);
        output << ",\"states_starting_weapons\":" << (member.rules.states_starting_weapons ? 1 : 0);
#ifdef GRANDLEON_WEAPON_CONDITION
        if (!member.rules.starting_weapon_copies.empty()) {
            output << ",\"starting_weapon_copies\":[";
            bool first_copy = true;
            for (const auto& copy : member.rules.starting_weapon_copies) {
                if (!first_copy) output << ',';
                first_copy = false;
                output << '[';
                write_id(output, copy.copy_id);
                output << ',';
                write_id(output, copy.weapon_id);
                output << ',' << copy.uses << ']';
            }
            output << ']';
        }
#endif
        output << ",\"defeat_policy\":" << static_cast<unsigned>(member.rules.defeat_policy);
        const auto kit = pr::load_unit_starting_items(package, member.unit_type_id);
        output << ",\"starting_items\":"; write_numbers(output, kit.items);
        const auto role_weapons = pr::load_unit_starting_weapons(package, member.unit_type_id);
        output << ",\"recruited_weapons\":";
        write_numbers(output, member.rules.states_starting_weapons
            ? member.rules.starting_weapons : role_weapons.weapons);
        const auto role_inventory = pr::unit_inventory_rules(package, member.unit_type_id);
        output << ",\"shop_carry_capacity\":" << (member.rules.states_carry_capacity ? member.rules.carry_capacity : role_inventory.carry_capacity)
               << ",\"shop_states_capacity\":" << (member.rules.states_carry_capacity || role_inventory.states_carry_capacity);
        output << ",\"carry_capacity\":" << member.rules.carry_capacity
               << ",\"states_carry_capacity\":" << member.rules.states_carry_capacity;
        for (const auto& specificity : campaign.specificities) {
            if (specificity.member_id != member.id) continue;
            output << ",\"stat_deltas\":[";
            for (std::size_t stat = 0; stat < specificity.stat_deltas.size(); ++stat) {
                if (stat != 0) output << ',';
                output << specificity.stat_deltas[stat];
            }
            output << "],\"reach_bonus\":" << static_cast<unsigned>(specificity.reach_bonus);
            break;
        }
        output << '}';
    }
    output << "],\"nodes\":[";
    for (std::size_t node_index = 0;
         node_index < campaign.nodes.size(); ++node_index) {
        if (node_index != 0) output << ',';
        const pr::CampaignNode& node = campaign.nodes[node_index];
        output << "{\"id\":";
        write_id(output, node.id);
        output << ",\"kind\":" << static_cast<unsigned>(node.kind)
               << ",\"encounter_id\":";
        write_id(output, node.encounter_id);
        output << ",\"name\":";
        write_string(output, campaign_node_name(
            package, node, campaign_id, language
        ));
        output << ",\"dialogue\":";
        write_string(output, first_dialogue_text(
            package, campaign, node.id, language
        ));
        output << ",\"dialogue_lines\":";
        write_dialogue_lines(output, package, node, language);
        output << ",\"has_fallback\":"
               << (node.has_unconditional_target ? 1 : 0)
               << ",\"fallback\":";
        write_id(output, node.unconditional_target_id);
        output << ",\"shop_offers\":[";
        for (std::size_t row = 0; row < node.shop_offers.size(); ++row) {
            if (row) output << ',';
            const auto& offer = node.shop_offers[row];
            output << "{\"id\":"; write_id(output, offer.id);
            output << ",\"category\":" << static_cast<unsigned>(offer.category)
                   << ",\"content_id\":"; write_id(output, offer.content_id);
            output << ",\"price\":" << offer.price << ",\"stock\":" << offer.stock << '}';
        }
        output << "],\"branches\":[";
        for (std::size_t branch_index = 0;
             branch_index < node.branches.size(); ++branch_index) {
            if (branch_index != 0) output << ',';
            const pr::CampaignBranch& branch = node.branches[branch_index];
            output << "{\"target\":";
            write_id(output, branch.target_id);
            output << ",\"priority\":" << branch.priority
                   << ",\"combinator\":"
                   << static_cast<unsigned>(branch.combinator)
                   << ",\"predicates\":[";
            for (std::size_t predicate_index = 0;
                 predicate_index < branch.predicates.size(); ++predicate_index) {
                if (predicate_index != 0) output << ',';
                const pr::CampaignPredicate& predicate =
                    branch.predicates[predicate_index];
                output << "{\"kind\":" << static_cast<unsigned>(predicate.kind)
                       << ",\"subject\":";
                write_id(output, predicate.subject);
                output << ",\"result\":"
                       << static_cast<unsigned>(predicate.result)
                       << ",\"value_type\":"
                       << static_cast<unsigned>(predicate.value_type)
                       << ",\"value\":" << predicate.value << '}';
            }
            output << "]}";
        }
        output << "]}";
    }
    output << "]}";
}

void write_localizations(
    std::ostream& output,
    const pf::LoadedPackage& package,
    const pr::CampaignDefinition& campaign,
    std::uint64_t campaign_id,
    const sim::EncounterDefinition& encounter,
    const sim::EncounterSnapshot& snapshot,
    const std::vector<pr::EncounterMoment>& moments
) {
    std::vector<std::string_view> languages = pr::available_languages(package);
    if (languages.empty()) {
        languages.push_back(pr::source_language(package));
    }
    output << '[';
    for (std::size_t language_index = 0;
         language_index < languages.size(); ++language_index) {
        if (language_index != 0U) output << ',';
        const std::string_view language = languages[language_index];
        const std::string_view source_title = pr::project_title(package);
        output << "{\"code\":";
        write_string(output, language);
        output << ",\"project_title\":";
        write_string(output, pr::localized_project_title(
            package, language, source_title
        ));
        output << ",\"objective\":";
        if (!encounter.objectives.empty()) {
            const std::uint64_t objective_id = encounter.objectives.front().id;
            const std::string_view source = pr::content_name(
                package, pf::SectionType::objectives, objective_id
            );
            write_string(output, pr::localized_objective_name(
                package, language, objective_id, source
            ));
        } else {
            write_string(output, {});
        }
        output << ",\"equipment\":[";
        bool first_equipment = true;
        for (const auto category : {core::ContentCategory::weapon, core::ContentCategory::item}) {
            const auto section_type = category == core::ContentCategory::weapon ? pf::SectionType::weapons : pf::SectionType::items;
            const auto* section = package.find(section_type);
            if (!section) continue;
            for (const auto& record : section->records) {
                if (!first_equipment) output << ',';
                first_equipment = false;
                output << "{\"category\":" << static_cast<unsigned>(category) << ",\"id\":";
                write_id(output, record.stable_id);
                output << ",\"name\":";
                const auto source = pr::content_name(package, section_type, record.stable_id);
                write_string(output, pr::localized_content_name(package, language, section_type, record.stable_id, source));
                output << '}';
            }
        }
        output << "],\"ability_names\":[";
        for (std::size_t index = 0; index < encounter.abilities.size(); ++index) {
            if (index != 0) output << ',';
            const auto id = encounter.abilities[index].id;
            const auto section = pf::SectionType::abilities;
            output << "{\"id\":";
            write_id(output, id);
            output << ",\"name\":";
            const auto source = pr::content_name(package, section, id);
            write_string(output, pr::localized_content_name(package, language, section, id, source));
            output << '}';
        }
        output << "],\"members\":[";
        for (std::size_t member_index = 0;
             member_index < campaign.members.size(); ++member_index) {
            if (member_index != 0U) output << ',';
            const pr::CampaignMember& member = campaign.members[member_index];
            const std::string_view source = member.name_in(package);
            output << "{\"persistent_id\":" << member_index + 1U
                   << ",\"name\":";
            write_string(output, pr::localized_campaign_member_name(
                package, language, campaign_id, member.id, source
            ));
            output << '}';
        }
        output << "],\"nodes\":[";
        for (std::size_t node_index = 0;
             node_index < campaign.nodes.size(); ++node_index) {
            if (node_index != 0U) output << ',';
            const pr::CampaignNode& node = campaign.nodes[node_index];
            output << "{\"id\":";
            write_id(output, node.id);
            output << ",\"name\":";
            write_string(output, campaign_node_name(
                package, node, campaign_id, language
            ));
            output << ",\"dialogue\":";
            write_string(output, first_dialogue_text(
                package, campaign, node.id, language
            ));
            output << ",\"dialogue_lines\":";
            write_dialogue_lines(output, package, node, language);
            output << '}';
        }
        output << "],\"moments\":";
        write_localized_moments(output, package, moments, language);
        const auto localized_name = [&](const auto& unit) {
            const auto placement_name = pr::content_name(package, pf::SectionType::placement_names, unit.id);
            if (!placement_name.empty()) {
                return pr::localized_placement_name(package, language, unit.id, placement_name);
            }
            const auto type_name = pr::content_name(package, pf::SectionType::unit_types, unit.unit_type_id);
            return pr::localized_content_name(package, language, pf::SectionType::unit_types, unit.unit_type_id, type_name);
        };
        // Close combat and the inspector also use these names on side-based maps.
        output << ",\"initiative_names\":[";
        for (std::size_t index = 0; index < snapshot.units.size(); ++index) {
            if (index != 0U) output << ',';
            const auto& unit = snapshot.units[index];
            output << "{\"unit\":";
            write_id(output, unit.id);
            output << ",\"name\":";
            write_string(output, localized_name(unit));
            output << '}';
        }
        output << ']';
        output << ",\"conversations\":[";
        bool first_conversation = true;
        for (const auto& reply : encounter.talk_replies) {
            const auto offer = pr::localized_map_conversation(package, reply.target, language);
            const auto unit = std::find_if(encounter.units.begin(), encounter.units.end(),
                [&](const auto& candidate) { return candidate.id == reply.target; });
            if (offer.questions.empty() || unit == encounter.units.end()) continue;
            if (!first_conversation) output << ',';
            first_conversation = false;
            output << "{\"unit\":";
            write_id(output, reply.target);
            output << ",\"flag\":";
            write_id(output, offer.result_flag);
            output << ",\"key\":";
            write_string(output, offer.key);
            output << ",\"speaker\":";
            write_string(output, localized_name(*unit));
            output << ",\"questions\":[";
            for (std::size_t page = 0; page < offer.questions.size(); ++page) {
                if (page != 0U) output << ',';
                const auto& question = offer.questions[page];
                output << "{\"id\":" << question.id << ",\"text\":";
                write_string(output, question.text);
                output << ",\"answers\":[";
                for (std::size_t row = 0; row < question.answers.size(); ++row) {
                    if (row != 0U) output << ',';
                    const auto& answer = question.answers[row];
                    output << "{\"next\":" << answer.next << ",\"result\":" << answer.result
                           << ",\"text\":";
                    write_string(output, answer.text);
                    output << '}';
                }
                output << "]}";
            }
            output << "]}";
        }
        output << ']';
        output << '}';
    }
    output << ']';
}

template <typename Values>
void write_numbers(std::ostream& output, const Values& values) {
    output << '[';
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned long long>(values[index]);
    }
    output << ']';
}

void write_ids(std::ostream& output, const std::vector<sim::ContentId>& values) {
    output << '[';
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) output << ',';
        write_id(output, values[index]);
    }
    output << ']';
}

void write_positions(
    std::ostream& output,
    const std::vector<sim::Position>& values
) {
    output << '[';
    for (std::size_t index = 0; index < values.size(); ++index) {
        if (index != 0) output << ',';
        output << "[" << values[index].x << ',' << values[index].y << ']';
    }
    output << ']';
}

bool read_file(const char* path, std::vector<std::uint8_t>& bytes) {
    std::ifstream input(path, std::ios::binary);
    if (!input) return false;
    bytes.assign(
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    );
    return static_cast<bool>(input) || input.eof();
}

}  // namespace

int main(int argc, char** argv) {
    if (argc != 5) {
        std::cerr << "usage: grandleon_ps1_mipsync_scene_export "
                     "<game.gpk> <encounter-key> <1|2> <scene.json>\n";
        return 64;
    }

    const int local_players = std::string(argv[3]) == "2" ? 2 :
        std::string(argv[3]) == "1" ? 1 : 0;
    if (local_players == 0) {
        std::cerr << "local players must be 1 or 2\n";
        return 64;
    }

    std::vector<std::uint8_t> bytes;
    if (!read_file(argv[1], bytes)) {
        std::cerr << "cannot open package: " << argv[1] << '\n';
        return 66;
    }

    pf::LoadOptions options;
    options.engine_version = pf::current_engine_version();
    options.target = pf::TargetProfile::desktop;
    options.supported_features = pf::feature_hidden_items | pf::feature_map_conversations |
        pf::feature_entry_areas | pf::feature_battle_merchants | pf::feature_allied_sight |
        pf::feature_weapon_condition;
    options.maximum_units_per_encounter = 48;
    options.maximum_records_per_section = 20'000;
    const pf::LoadResult package = pf::load_mock_package(bytes, options);
    if (!package) {
        std::cerr << "package rejected: " << pf::error_name(package.error) << '\n';
        return 65;
    }

    const std::string encounter_key = argv[2];
    const std::size_t slash = encounter_key.find('/');
    const std::string campaign_key = encounter_key.substr(0, slash);
    const std::uint64_t campaign_id = core::stable_content_id_v1(campaign_key);
    const pr::CampaignLoadResult campaign = pr::load_campaign(package.package, campaign_id);
    if (!campaign) {
        std::cerr << "campaign rejected: " << pr::error_name(campaign.error) << '\n';
        return 65;
    }
    if (pr::select_local_player_count(campaign.definition.player_mode,
            static_cast<std::uint8_t>(local_players)) == 0) {
        std::cerr << "campaign player mode is "
                  << pr::local_player_mode_name(campaign.definition.player_mode)
                  << " and does not support " << local_players << " local players\n";
        return 65;
    }
    const std::uint64_t encounter_id = core::stable_content_id_v1(encounter_key);
    pr::EncounterLoadResult loaded = pr::load_encounter(
        package.package, encounter_id,
        {static_cast<std::uint8_t>(local_players)}
    );
    if (!loaded) {
        std::cerr << "encounter rejected: " << pr::error_name(loaded.error) << '\n';
        return 65;
    }
    sim::Encounter::CreateResult created = sim::create_encounter(loaded.definition);
    if (!created) {
        std::cerr << "simulation rejected: " << sim::error_name(created.error) << '\n';
        return 65;
    }
    const pr::PresentationLoadResult shown = pr::load_presentation(package.package);
    if (!shown) {
        std::cerr << "presentation rejected: " << pr::error_name(shown.error) << '\n';
        return 65;
    }
    // Include shared equipment definitions even when no opening unit holds
    // them. A later grant or a transfer before battle can put them in play.
    auto equipment = loaded.definition;
    for (std::size_t index = 0; index < loaded.placements.size(); ++index) {
        for (const auto& member : campaign.definition.members) {
            if (member.id != loaded.placements[index].source_key_id || !member.rules.states_starting_weapons) continue;
            auto& ids = equipment.units[index].weapon_ids;
            for (const auto id : member.rules.starting_weapons)
                if (std::find(ids.begin(), ids.end(), id) == ids.end()) ids.push_back(id);
        }
    }
    if (!((campaign.definition.inventory_mode == sim::InventoryMode::carried ||
           !campaign.definition.grants.empty())
            ? pr::resolve_equipment_library(package.package, equipment)
            : pr::resolve_carried_equipment(package.package, equipment))) {
        std::cerr << "personal equipment rejected\n";
        return 65;
    }
    loaded.definition.weapons = std::move(equipment.weapons);
    loaded.definition.weapon_types = std::move(equipment.weapon_types);
    loaded.definition.items = std::move(equipment.items);
    const sim::EncounterSnapshot snapshot = created.encounter.snapshot();
    std::ofstream output(argv[4], std::ios::binary | std::ios::trunc);
    if (!output) {
        std::cerr << "cannot create scene manifest: " << argv[4] << '\n';
        return 73;
    }

    output << "{\n"
           << "  \"schema\": \"grandleon.mipsync.scene.v2\",\n"
           << "  \"renderer\": \"mipsync\",\n"
           << "  \"game_id\": \"";
    static constexpr char hex[] = "0123456789abcdef";
    for (const std::uint8_t byte : package.package.game_id) {
        output << hex[byte >> 4U] << hex[byte & 15U];
    }
    output << "\",\n  \"content_revision\": "
           << package.package.content_revision
           << ",\n  \"project_title\": \"";
    for (const char byte : pr::project_title(package.package)) {
        if (byte == '\\' || byte == '"') output << '\\';
        output << byte;
    }
    output << "\",\n"
           << "  \"local_players\": " << local_players << ",\n"
           << "  \"encounter_id\": ";
    write_id(output, encounter_id);
    output << ",\n  \"map_id\": ";
    write_id(output, loaded.map_id);
    output << ",\n  \"canonical_hash\": ";
    write_id(output, created.encounter.canonical_hash());
    if ((package.package.required_features & pf::feature_allied_sight) != 0U) {
        output << ",\n  \"sight_package_fingerprint\": ";
        write_id(output, core::fnv1a64_bytes(bytes.data(), bytes.size()));
    }
    if (package.package.find(pf::SectionType::weapon_condition, campaign_id) != nullptr) {
        output << ",\n  \"weapon_condition_fingerprint\": ";
        write_id(output, core::fnv1a64_bytes(bytes.data(), bytes.size()));
    }
    output << ",\n  \"width\": " << snapshot.width
           << ",\n  \"height\": " << snapshot.height
           << ",\n  \"theme\": " << static_cast<unsigned>(shown.presentation.theme)
           << ",\n  \"surroundings\": {\"mode\": "
           << static_cast<unsigned>(loaded.surroundings.mode)
           << ", \"colour\": " << loaded.surroundings.colour
           << ", \"depth\": " << static_cast<unsigned>(loaded.surroundings.depth)
           << ", \"terrain\": [";
    for (std::size_t index = 0; index < loaded.surroundings.terrain.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned>(
            shown.presentation.kind_of_terrain(loaded.surroundings.terrain[index])
        );
    }
    output << "]},\n  \"visual_visibility\": {\"reveal_radius\": "
           << static_cast<unsigned>(loaded.visual_visibility.reveal_radius)
           << ", \"hidden_cells\": [";
    for (std::size_t index = 0;
         index < loaded.visual_visibility.hidden_cells.size(); ++index) {
        if (index != 0) output << ',';
        output << loaded.visual_visibility.hidden_cells[index];
    }
    output << "]},\n  \"battle_closeups\": " << shown.presentation.battle_closeups
           << ",\n  \"title_screen\": {\"emblem\": "
           << static_cast<unsigned>(shown.presentation.title_screen.emblem)
           << ", \"typography\": "
           << static_cast<unsigned>(shown.presentation.title_screen.typography)
           << ", \"palette\": "
           << static_cast<unsigned>(shown.presentation.title_screen.palette)
           << ", \"backdrop\": "
           << static_cast<unsigned>(shown.presentation.title_screen.backdrop)
           << ", \"title_music\": "
           << static_cast<unsigned>(shown.presentation.title_screen.title_music)
           << ", \"subtitle\": ";
    write_string(output, shown.presentation.title_screen.subtitle);
    output << ", \"credit_line\": ";
    write_string(output, shown.presentation.title_screen.credit_line);
    output << "},\n  \"campaign\": ";
    write_campaign(
        output, package.package, campaign.definition, campaign_id,
        encounter_id, loaded.definition,
        pr::source_language(package.package)
    );
    output << ",\n  \"languages\": ";
    write_localizations(
        output, package.package, campaign.definition, campaign_id,
        loaded.definition, snapshot, loaded.moments
    );
    output << ",\n  \"moments\": ";
    write_moments(output, loaded.moments);
    output << ",\n  \"speakers\": ";
    write_speakers(output, package.package, campaign.definition, loaded.moments,
                   shown.presentation);
    output << ",\n  \"terrain\": [";
    for (std::size_t index = 0; index < loaded.terrain.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned>(
            shown.presentation.kind_of_terrain(loaded.terrain[index])
        );
    }
    output << "],\n  \"terrain_ids\": [";
    for (std::size_t index = 0; index < loaded.terrain.size(); ++index) {
        if (index != 0) output << ',';
        output << '"' << loaded.terrain[index] << '"';
    }
    output << "],\n  \"passability\": [";
    // The simulation reserves the stall tile when it opens the encounter.
    // Stage data must carry the authored terrain so that rule runs once.
    for (std::size_t index = 0; index < loaded.definition.terrain.size(); ++index) {
        if (index != 0) output << ',';
        output << static_cast<unsigned>(loaded.definition.terrain[index]);
    }
    output << "],\n  \"units\": [\n";
    for (std::size_t index = 0; index < snapshot.units.size(); ++index) {
        const sim::UnitSnapshot& unit = snapshot.units[index];
        output << "    {\"id\": ";
        write_id(output, unit.id);
        output << ", \"unit_type_id\": ";
        write_id(output, unit.unit_type_id);
        output << ", \"side\": " << static_cast<unsigned>(unit.side)
               << ", \"x\": " << unit.position.x
               << ", \"y\": " << unit.position.y
               << ", \"health\": " << unit.health
               << ", \"maximum_health\": " << unit.maximum_health
               << ", \"colour\": " << resolved_presentation_value(
                      shown.presentation.colour_of_unit_type(unit.unit_type_id))
               << ", \"archetype\": " << resolved_presentation_value(
                      shown.presentation.archetype_of_unit_type(unit.unit_type_id))
               << ", \"style\": " << resolved_presentation_value(
                      shown.presentation.character_style_of_unit_type(unit.unit_type_id))
               << ", \"figure\": " << resolved_presentation_value(
                      shown.presentation.character_figure_of_unit_type(unit.unit_type_id))
               << '}';
        if (index + 1 != snapshot.units.size()) output << ',';
        output << '\n';
    }
    output << "  ],\n  \"simulation\": {\n"
           << "    \"turn_order\": "
           << static_cast<unsigned>(loaded.definition.turn_order)
           << ",\n    \"random_seed\": ";
    write_id(output, loaded.definition.random_seed);
    output << ",\n    \"inventory_mode\": " << static_cast<unsigned>(loaded.definition.inventory_mode);
    if (loaded.definition.allied_sight_radius != 0U) {
        output << ",\n    \"allied_sight\": {\"radius\":"
               << static_cast<unsigned>(loaded.definition.allied_sight_radius)
               << '}';
    }
    if (const auto& merchant = loaded.definition.battle_merchant) {
        output << ",\n    \"battle_merchant\": {\"offer\":";
        write_id(output, merchant->offer_id);
        output << ",\"item\":";
        write_id(output, merchant->item_id);
        output << ",\"x\":" << merchant->x << ",\"y\":" << merchant->y
               << ",\"price\":" << merchant->price << ",\"stock\":" << merchant->stock
               << ",\"package_fingerprint\":";
        write_id(output, core::fnv1a64_bytes(bytes.data(), bytes.size()));
        output << '}';
    }
    output << ",\n    \"hidden_items\": [";
    bool first_discovery = true;
    for (const auto& discovery : loaded.definition.hidden_items) {
        if (!first_discovery) output << ',';
        first_discovery = false;
        output << "{\"flag\":";
        write_id(output, discovery.flag);
        output << ",\"item\":";
        write_id(output, discovery.item);
        output << ",\"x\":" << discovery.x << ",\"y\":" << discovery.y
               << ",\"weapon\":" << (discovery.weapon ? "true" : "false")
               << ",\"glint\":" << (discovery.glint ? "true" : "false") << '}';
    }
    output << ']';
    output << ",\n    \"entry_areas\": [";
    for (std::size_t index = 0; index < loaded.definition.entry_areas.size(); ++index) {
        if (index != 0U) output << ',';
        const auto& area = loaded.definition.entry_areas[index];
        output << "{\"id\":";
        write_id(output, area.id);
        output << ",\"dialogue_id\":";
        write_id(output, area.dialogue_id);
        output << ",\"tiles\":";
        write_positions(output, area.tiles);
        output << ",\"arrivals\":[";
        for (std::size_t unit = 0; unit < area.arrivals.size(); ++unit) {
            if (unit != 0) output << ',';
            write_id(output, area.arrivals[unit]);
        }
        output << "]}";
    }
    output << ']';
    output << ",\n    \"talk_replies\": [";
    for (std::size_t index = 0; index < loaded.definition.talk_replies.size(); ++index) {
        if (index != 0U) output << ',';
        const auto& reply = loaded.definition.talk_replies[index];
        output << "{\"target\":";
        write_id(output, reply.target);
        output << ",\"flag\":";
        write_id(output, reply.flag);
        output << ",\"answers\":";
        write_numbers(output, reply.answers);
        output << '}';
    }
    output << ']';
    output << ",\n    \"movement_cost\": ";
    write_numbers(output, loaded.definition.movement_cost);
    output << ",\n    \"deployment_tiles\": ";
    write_positions(output, loaded.definition.deployment_tiles);
    output << ",\n    \"deployment_capacity\": " << loaded.deployment_capacity;
    output << ",\n    \"starting_stat_seed\": ";
    write_id(output, loaded.definition.starting_stat_seed);
    output << ",\n    \"progression\": [";
    std::set<std::uint64_t> progression_types;
    for (const auto& unit : loaded.definition.units) {
        progression_types.insert(unit.unit_type_id);
    }
    for (const auto& member : campaign.definition.members) {
        if (member.start.level > 1) progression_types.insert(member.unit_type_id);
        core::RoleStartingStats starting_stats;
        if (!pr::load_role_starting_stats(package.package, member.unit_type_id, starting_stats)) {
            std::cerr << "invalid starting stats: " << member.unit_type_id << '\n';
            return 65;
        }
    }
    bool first_profile = true;
    for (const auto type : progression_types) {
        const auto profile = pr::load_unit_progression(package.package, type);
        if (!profile) {
            std::cerr << "invalid unit progression: " << type << '\n';
            return 65;
        }
        const auto& rules = profile.progression;
        if (rules.experience_award == 0 && rules.healing_experience == 0 &&
            !rules.grows() && rules.experience_per_level == pr::default_experience_per_level) continue;
        if (!first_profile) output << ',';
        first_profile = false;
        output << "{\"type\":";
        write_id(output, type);
        output << ",\"experience_award\":" << rules.experience_award
               << ",\"experience_per_level\":" << rules.experience_per_level
               << ",\"healing_experience\":" << rules.healing_experience
               << ",\"growth\":";
        write_numbers(output, rules.growth);
        output << '}';
    }
    output << ']';
    output << ",\n    \"units\": [\n";
    for (std::size_t index = 0; index < loaded.definition.units.size(); ++index) {
        const sim::UnitDefinition& unit = loaded.definition.units[index];
        output << "      {\"id\":";
        write_id(output, unit.id);
        output << ",\"unit_type_id\":";
        write_id(output, unit.unit_type_id);
        if (std::any_of(unit.enemy_stat_ranges.begin(), unit.enemy_stat_ranges.end(),
            [](const auto& range) { return range.authored(); })) {
            output << ",\"enemy_stat_ranges\":[";
            for (std::size_t stat = 0; stat < unit.enemy_stat_ranges.size(); ++stat) {
                if (stat != 0U) output << ',';
                const auto& range = unit.enemy_stat_ranges[stat];
                output << '[' << range.low << ',' << range.high << ']';
            }
            output << ']';
        }
        output << ",\"source_id\":";
        write_id(output, loaded.placements[index].source_key_id);
        output << ",\"side\":" << static_cast<unsigned>(unit.side)
               << ",\"position\":[" << unit.position.x << ',' << unit.position.y << ']'
               << ",\"health\":" << unit.health
               << ",\"strength\":" << unit.strength
               << ",\"power\":" << unit.power
               << ",\"defense\":" << unit.defense
               << ",\"resistance\":" << unit.resistance
               << ",\"skill\":" << unit.skill
               << ",\"luck\":" << unit.luck
               << ",\"evasion\":" << unit.evasion
               << ",\"magic\":" << unit.magic
               << ",\"movement\":" << static_cast<unsigned>(unit.movement)
               << ",\"action_points\":" << static_cast<unsigned>(unit.action_points)
               << ",\"speed\":" << static_cast<unsigned>(unit.speed)
               << ",\"acts_after_attacking\":" << (unit.acts_after_attacking ? 1 : 0)
               << ",\"minimum_reach\":" << static_cast<unsigned>(unit.minimum_reach)
               << ",\"maximum_reach\":" << static_cast<unsigned>(unit.maximum_reach)
               << ",\"ability_ids\":";
        write_ids(output, unit.ability_ids);
        output << ",\"weapon_ids\":";
        write_ids(output, unit.weapon_ids);
        output << ",\"crossings\":" << static_cast<unsigned>(unit.crossings)
               << ",\"accuracy\":" << static_cast<unsigned>(unit.accuracy)
               << ",\"item_ids\":";
        write_ids(output, unit.item_ids);
        output << ",\"item_counts\":";
        write_numbers(output, unit.item_counts);
        output << ",\"carry_capacity\":" << unit.carry_capacity
               << ",\"states_carry_capacity\":" << unit.states_carry_capacity
               << ",\"states_weapon_affinities\":" << unit.states_weapon_affinities
               << ",\"weapon_affinities\":";
        write_ids(output, unit.weapon_affinities);
        output << ",\"drop_inventory_on_defeat\":" << unit.drop_inventory_on_defeat
               << ",\"drop_gold\":" << unit.drop_gold
               << ",\"drop_weapon_chance\":" << static_cast<unsigned>(unit.drop_weapon_chance)
               << ",\"drop_weapon_id\":";
        write_id(output, unit.drop_weapon_id);
        output << ",\"carried_inventory\":[";
        for (std::size_t stack_index = 0; stack_index < unit.carried_inventory.size(); ++stack_index) {
            if (stack_index) output << ',';
            const auto& stack = unit.carried_inventory[stack_index];
            output << '[' << static_cast<unsigned>(stack.category) << ',';
            write_id(output, stack.content_id);
            output << ',' << stack.quantity << ']';
        }
        output << ']';
        output << ",\"drop_item_id\":";
        write_id(output, unit.drop_item_id);
        output << ",\"drop_chance\":" << static_cast<unsigned>(unit.drop_chance)
               << ",\"reach_bonus\":" << static_cast<unsigned>(unit.reach_bonus)
               << ",\"talk_record_id\":";
        write_id(output, unit.talk_record_id);
        output << ",\"arrival_round\":" << unit.arrival_round
               << ",\"arrival_every\":" << unit.arrival_every
               << ",\"arrival_times\":" << unit.arrival_times
               << ",\"endures\":" << (unit.endures ? 1 : 0)
               << ",\"local_player\":" << static_cast<unsigned>(unit.local_player)
               << '}';
        if (index + 1 != loaded.definition.units.size()) output << ',';
        output << '\n';
    }
    output << "    ],\n    \"abilities\": [";
    for (std::size_t index = 0; index < loaded.definition.abilities.size(); ++index) {
        const sim::AbilityDefinition& ability = loaded.definition.abilities[index];
        if (index != 0) output << ',';
        output << "{\"id\":";
        write_id(output, ability.id);
        output << ",\"kind\":" << static_cast<unsigned>(ability.kind)
               << ",\"damage_type\":" << static_cast<unsigned>(ability.damage_type)
               << ",\"area\":" << static_cast<unsigned>(ability.area)
               << ",\"power\":" << ability.power
               << ",\"minimum_reach\":" << static_cast<unsigned>(ability.minimum_reach)
               << ",\"maximum_reach\":" << static_cast<unsigned>(ability.maximum_reach)
               << ",\"radius\":" << static_cast<unsigned>(ability.radius)
               << ",\"accuracy\":" << static_cast<unsigned>(ability.accuracy) << '}';
    }
    output << "],\n    \"objectives\": [";
    for (std::size_t index = 0; index < loaded.definition.objectives.size(); ++index) {
        const sim::ObjectiveDefinition& objective = loaded.definition.objectives[index];
        if (index != 0) output << ',';
        output << "{\"id\":";
        write_id(output, objective.id);
        output << ",\"kind\":" << static_cast<unsigned>(objective.kind)
               << ",\"side\":" << static_cast<unsigned>(objective.side)
               << ",\"target_unit_id\":";
        write_id(output, objective.target_unit_id);
        output << ",\"round_count\":" << objective.round_count;
        if (!objective.exit_tiles.empty()) {
            output << ",\"exit_tiles\":[";
            for (std::size_t tile = 0; tile < objective.exit_tiles.size(); ++tile) {
                if (tile != 0) output << ',';
                output << '[' << objective.exit_tiles[tile].x << ',' << objective.exit_tiles[tile].y << ']';
            }
            output << ']';
        }
        output << '}';
    }
    output << "],\n    \"weapons\": [";
    for (std::size_t index = 0; index < loaded.definition.weapons.size(); ++index) {
        const sim::WeaponDefinition& weapon = loaded.definition.weapons[index];
        if (index != 0) output << ',';
        output << "{\"id\":";
        write_id(output, weapon.id);
        output << ",\"power\":" << weapon.power
               << ",\"minimum_reach\":" << static_cast<unsigned>(weapon.minimum_reach)
               << ",\"maximum_reach\":" << static_cast<unsigned>(weapon.maximum_reach)
               << ",\"accuracy\":" << static_cast<unsigned>(weapon.accuracy)
               << ",\"weapon_type\":";
        write_id(output, weapon.weapon_type);
        output << '}';
    }
    output << "],\n    \"weapon_types\": [";
    for (std::size_t index = 0; index < loaded.definition.weapon_types.size(); ++index) {
        const sim::WeaponTypeDefinition& type = loaded.definition.weapon_types[index];
        if (index != 0) output << ',';
        output << "{\"id\":";
        write_id(output, type.id);
        output << ",\"strong_against\":";
        write_ids(output, type.strong_against);
        output << ",\"damage\":" << type.damage
               << ",\"accuracy\":" << static_cast<unsigned>(type.accuracy) << '}';
    }
    output << ']';
    if (loaded.definition.role_matchups.active()) {
        output << ",\n    \"role_matchups\": {\"damage\":" << loaded.definition.role_matchups.damage
               << ",\"pairs\":[";
        bool comma = false;
        for (const auto& pair : loaded.definition.role_matchups.pairs) {
            if (comma) output << ',';
            comma = true;
            output << '[';
            write_id(output, pair.strong);
            output << ',';
            write_id(output, pair.weak);
            output << ']';
        }
        output << "]}";
    }
    output << ",\n    \"items\": [";
    for (std::size_t index = 0; index < loaded.definition.items.size(); ++index) {
        const sim::ItemDefinition& item = loaded.definition.items[index];
        if (index != 0) output << ',';
        output << "{\"id\":";
        write_id(output, item.id);
        output << ",\"kind\":" << static_cast<unsigned>(item.kind)
               << ",\"power\":" << item.power << '}';
    }
    output << "],\n    \"behaviors\": [";
    for (std::size_t index = 0; index < loaded.behaviors.size(); ++index) {
        const pr::UnitBehaviorBinding& binding = loaded.behaviors[index];
        if (index != 0) output << ',';
        output << "{\"unit_id\":";
        write_id(output, binding.unit_id);
        output << ",\"behavior\":" << static_cast<unsigned>(binding.behavior)
               << ",\"patrol\":";
        write_positions(output, binding.patrol);
        output << '}';
    }
    output << "]\n  }\n}\n";
    if (!output) {
        std::cerr << "failed writing scene manifest: " << argv[4] << '\n';
        return 74;
    }

    std::cout << "GRANDLEON_PS1_RENDERER=MIPSYNC manifest=" << argv[4]
              << " map=" << snapshot.width << 'x' << snapshot.height
              << " units=" << snapshot.units.size()
              << " local_players=" << local_players << '\n';
    return 0;
}
