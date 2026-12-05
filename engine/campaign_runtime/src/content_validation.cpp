// SPDX-License-Identifier: MIT
#include <grandleon/campaign_runtime/content_validation.hpp>

#include <grandleon/campaign_runtime/campaign_runtime.hpp>
#include <grandleon/package_runtime/dialogue.hpp>

#include <algorithm>
#include <utility>

namespace grandleon::campaign_runtime {
namespace pr = package_runtime;

CampaignContentCheck check_campaign_content(
    const package_format::LoadedPackage& package, std::uint64_t campaign_id
) {
    CampaignContentCheck result;
    auto fail = [&result](std::string_view error, std::string_view detail) {
        result.error = error;
        result.detail = detail;
        return std::move(result);
    };
    const auto check_dialogue = [&result, &package](std::uint64_t id) {
        result.record_id = id;
        const auto dialogue = pr::load_dialogue(package, id);
        if (!dialogue) {
            result.error = "dialogue_invalid";
            result.detail = pr::error_name(dialogue.error);
            return false;
        }
        result.maximum_dialogue_backdrop = std::max(
            result.maximum_dialogue_backdrop, dialogue.dialogue.backdrop
        );
        return true;
    };
    auto authored = pr::load_campaign(package, campaign_id);
    if (!authored) {
        return fail(authored.error == pr::CampaignError::missing_record
                        ? "campaign_missing" : "campaign_invalid",
                    pr::error_name(authored.error));
    }
    const auto& definition = authored.definition;
    const auto graph = build_campaign_graph(package.game_id, campaign_id, definition);
    if (!graph) {
        return fail("campaign_invalid", graph.graph_error == campaign::GraphError::none
            ? graph_source_error_name(graph.error)
            : campaign::graph_error_name(graph.graph_error));
    }
    const std::uint8_t first = definition.player_mode == pr::LocalPlayerMode::two ? 2 : 1;
    const std::uint8_t last = definition.player_mode == pr::LocalPlayerMode::one ? 1 : 2;
    for (const auto& node : definition.nodes) {
        result.node_id = node.id;
        for (const auto dialogue_id : node.dialogue_ids) {
            if (!check_dialogue(dialogue_id)) return result;
        }
        if (node.kind != pr::CampaignNodeKind::encounter) continue;
        for (std::uint8_t players = first; players <= last; ++players) {
            result.players = players;
            result.record_id = node.encounter_id;
            const auto encounter = pr::load_encounter(package, node.encounter_id, {players});
            if (!encounter) return fail("encounter_invalid", pr::error_name(encounter.error));
            const auto created = simulation::create_encounter(encounter.definition);
            if (!created) return fail("encounter_invalid", simulation::error_name(created.error));
            for (const auto& moment : encounter.moments) {
                if (!check_dialogue(moment.dialogue_id)) return result;
            }
            ++result.player_configurations_checked;
        }
        result.players = 0;
        ++result.encounters_checked;
    }
    result.node_id = 0;
    result.record_id = 0;
    result.definition = std::move(authored.definition);
    return result;
}

}  // namespace grandleon::campaign_runtime
