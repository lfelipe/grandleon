// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/package_runtime/campaign.hpp>

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace grandleon::campaign_runtime {

struct CampaignContentCheck final {
    package_runtime::CampaignDefinition definition;
    std::string_view error;
    std::string_view detail;
    std::uint64_t node_id{};
    std::uint64_t record_id{};
    std::uint8_t players{};
    std::size_t encounters_checked{};
    std::size_t player_configurations_checked{};
    std::uint8_t maximum_dialogue_backdrop{};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error.empty();
    }
};

// Decode the authored graph and dialogue, and build every battle under
// each player count offered by the campaign, including optional branches.
[[nodiscard]] CampaignContentCheck check_campaign_content(
    const package_format::LoadedPackage& package, std::uint64_t campaign_id
);

}  // namespace grandleon::campaign_runtime
