// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>

namespace grandleon::core {

// One finite, gold-priced item offer made from a fixed tile during battle.
struct BattleMerchant final {
    std::uint64_t offer_id{};
    std::uint64_t item_id{};
    std::int16_t x{};
    std::int16_t y{};
    std::uint16_t price{};
    std::uint16_t stock{};
};

[[nodiscard]] constexpr bool valid_battle_merchant(
    const BattleMerchant& merchant, std::uint16_t width, std::uint16_t height
) noexcept {
    return merchant.offer_id != 0 && merchant.item_id != 0 && merchant.price > 0 &&
        merchant.price <= 32767 && merchant.stock > 0 && merchant.x >= 0 &&
        merchant.y >= 0 && merchant.x < width && merchant.y < height;
}

}  // namespace grandleon::core
