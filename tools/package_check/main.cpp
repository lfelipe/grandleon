// SPDX-License-Identifier: MIT
#include <grandleon/campaign_runtime/content_validation.hpp>
#include <grandleon/core/content_identity.hpp>
#include <grandleon/package_format/package.hpp>
#include <grandleon/package_runtime/presentation.hpp>

#include <cstdint>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string_view>
#include <vector>

namespace cr = grandleon::campaign_runtime;
namespace pf = grandleon::package_format;
namespace pr = grandleon::package_runtime;

namespace {

bool check_campaigns(const pf::LoadedPackage& package, std::string_view selected) {
    const auto presentation = pr::load_presentation(package);
    if (!presentation) {
        std::cerr << "invalid presentation: " << pr::error_name(presentation.error) << '\n';
        return false;
    }
    const auto* campaigns = package.find(pf::SectionType::campaigns);
    if (!campaigns || campaigns->records.empty()) {
        std::cerr << "invalid campaign content: no campaigns\n";
        return false;
    }
    std::size_t encounters = 0;
    std::size_t configurations = 0;
    const auto selected_id = grandleon::core::stable_content_id_v1(selected);
    for (const auto& record : campaigns->records) {
        if (!selected.empty() && record.stable_id != selected_id) continue;
        const auto checked = cr::check_campaign_content(package, record.stable_id);
        if (!checked) {
            std::cerr << "invalid campaign " << record.stable_id;
            if (checked.node_id) std::cerr << " node=" << checked.node_id;
            if (checked.record_id) std::cerr << " record=" << checked.record_id;
            if (checked.players) std::cerr << " players=" << static_cast<int>(checked.players);
            std::cerr << ": " << checked.error << " (" << checked.detail << ")\n";
            return false;
        }
        if (!selected.empty()) {
            std::cout << "valid campaign content: campaign=" << selected
                      << " id=" << record.stable_id
                      << " entry=" << checked.definition.entry_node_id
                      << " player-mode=" << pr::local_player_mode_name(checked.definition.player_mode)
                      << " battles=" << checked.encounters_checked
                      << " player-configurations=" << checked.player_configurations_checked << '\n';
            return true;
        }
        encounters += checked.encounters_checked;
        configurations += checked.player_configurations_checked;
    }
    if (!selected.empty()) {
        std::cerr << "invalid campaign content: no campaign named " << selected << '\n';
        return false;
    }
    std::cout << "valid campaign content: campaigns=" << campaigns->records.size()
              << " battles=" << encounters << " player-configurations=" << configurations << '\n';
    return true;
}

}  // namespace

int main(int argc, char** argv) {
    const std::string_view option = argc > 1 ? argv[1] : "";
    constexpr std::string_view selection_prefix = "--campaign=";
    const bool selects_campaign = option.rfind(selection_prefix, 0) == 0;
    const bool deep = argc == 3 && (option == "--campaign" ||
        (selects_campaign && option.size() > selection_prefix.size()));
    if ((!deep && argc != 2) ||
        (argc == 2 && (option == "--campaign" || selects_campaign))) {
        std::cerr << "usage: grandleon_package_check [--campaign[=<key>]] <package.gpk>\n";
        return 64;
    }

    const char* path = argv[deep ? 2 : 1];
    std::ifstream input(path, std::ios::binary);
    if (!input) {
        std::cerr << "cannot open package: " << path << '\n';
        return 66;
    }
    const std::vector<std::uint8_t> bytes{
        std::istreambuf_iterator<char>(input),
        std::istreambuf_iterator<char>()
    };
    // A desktop runtime's own options, and deliberately not a stricter set.
    //
    // Keep the envelope check available on its own for existing SDK callers.
    grandleon::package_format::LoadOptions options;
    options.engine_version = pf::current_engine_version();
    options.target = pf::TargetProfile::desktop;
    if (deep) {
        options.supported_features = pf::desktop_campaign_features |
            pf::feature_battle_merchants | pf::feature_allied_sight;
#ifdef GRANDLEON_WEAPON_CONDITION
        options.supported_features |= pf::feature_weapon_condition;
#endif
    }
    const auto result =
        grandleon::package_format::load_mock_package(bytes, options);
    if (!result) {
        std::cerr << "invalid package: "
                  << grandleon::package_format::error_name(result.error)
                  << '\n';
        return 65;
    }
    const auto selected = selects_campaign ? option.substr(selection_prefix.size()) : std::string_view{};
    if (deep && !check_campaigns(result.package, selected)) return 65;
    std::cout << "valid package: sections=" << result.package.sections.size()
              << " revision=" << result.package.content_revision << '\n';
    return 0;
}
