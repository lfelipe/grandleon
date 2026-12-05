// SPDX-License-Identifier: MIT
#pragma once

#include <cstddef>
#include <cstdint>

namespace grandleon::core {

inline constexpr std::size_t maximum_weapon_copies = 1024;

struct WeaponCondition final {
    std::uint64_t copy_id{};
    std::uint64_t weapon_id{};
    std::uint16_t uses{};
};

}  // namespace grandleon::core
