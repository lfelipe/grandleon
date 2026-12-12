// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string_view>

namespace grandleon::view {

enum class CombatVisualStyle : std::uint8_t {
    slash_blade = 0,
    slash_light = 1,
    thrust_polearm = 2,
    heavy_cleave = 3,
    arrow_shot = 4,
    spell_bolt = 5,
    spell_pillar = 6,
    heal_rite = 7,
};

enum class CombatElement : std::uint8_t {
    neutral = 0,
    fire = 1,
    lightning = 2,
    wind = 3,
    holy = 4,
    frost = 5,
};

struct CombatVisualRgb final {
    std::uint8_t r;
    std::uint8_t g;
    std::uint8_t b;
};

[[nodiscard]] constexpr unsigned char combat_vfx_ascii_lower(unsigned char c) noexcept {
    return (c >= static_cast<unsigned char>('A') && c <= static_cast<unsigned char>('Z'))
        ? static_cast<unsigned char>(c + ('a' - 'A'))
        : c;
}

[[nodiscard]] inline bool combat_vfx_contains_ci(
    std::string_view haystack, std::string_view needle
) noexcept {
    if (needle.empty() || needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            const unsigned char a = combat_vfx_ascii_lower(static_cast<unsigned char>(haystack[i + j]));
            const unsigned char b = combat_vfx_ascii_lower(static_cast<unsigned char>(needle[j]));
            if (a != b) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

[[nodiscard]] inline CombatElement classify_combat_element(
    bool is_restore,
    bool is_magical,
    std::uint8_t actor_archetype,
    std::string_view canonical_name = {}
) noexcept {
    if (is_restore) return CombatElement::holy;
    if (!canonical_name.empty()) {
        if (combat_vfx_contains_ci(canonical_name, "ember") ||
            combat_vfx_contains_ci(canonical_name, "cinder") ||
            combat_vfx_contains_ci(canonical_name, "flame") ||
            combat_vfx_contains_ci(canonical_name, "fire") ||
            combat_vfx_contains_ci(canonical_name, "ash")) {
            return CombatElement::fire;
        }
        if (combat_vfx_contains_ci(canonical_name, "storm") ||
            combat_vfx_contains_ci(canonical_name, "thunder") ||
            combat_vfx_contains_ci(canonical_name, "volt") ||
            combat_vfx_contains_ci(canonical_name, "relay")) {
            return CombatElement::lightning;
        }
        if (combat_vfx_contains_ci(canonical_name, "wind") ||
            combat_vfx_contains_ci(canonical_name, "gale") ||
            combat_vfx_contains_ci(canonical_name, "rift")) {
            return CombatElement::wind;
        }
        if (combat_vfx_contains_ci(canonical_name, "frost") ||
            combat_vfx_contains_ci(canonical_name, "ice") ||
            combat_vfx_contains_ci(canonical_name, "snow")) {
            return CombatElement::frost;
        }
        if (combat_vfx_contains_ci(canonical_name, "ward") ||
            combat_vfx_contains_ci(canonical_name, "mend") ||
            combat_vfx_contains_ci(canonical_name, "light") ||
            combat_vfx_contains_ci(canonical_name, "holy") ||
            combat_vfx_contains_ci(canonical_name, "sanct")) {
            return CombatElement::holy;
        }
    }
    if (is_magical) {
        if (actor_archetype == 3U) return CombatElement::lightning;
        if (actor_archetype == 4U) return CombatElement::holy;
    }
    return CombatElement::neutral;
}

[[nodiscard]] inline CombatVisualStyle classify_combat_style(
    bool is_restore,
    bool is_ability,
    bool is_magical,
    bool is_area_ability,
    std::uint8_t min_reach,
    std::uint8_t max_reach,
    std::uint8_t weapon_power,
    std::uint8_t actor_archetype,
    std::string_view canonical_name = {}
) noexcept {
    if (is_restore) return CombatVisualStyle::heal_rite;
    if (is_ability) {
        if (is_magical) {
            return is_area_ability ? CombatVisualStyle::spell_pillar
                                   : CombatVisualStyle::spell_bolt;
        }
        if (min_reach > 1U || max_reach >= 3U ||
            combat_vfx_contains_ci(canonical_name, "volley") ||
            combat_vfx_contains_ci(canonical_name, "arrow") ||
            combat_vfx_contains_ci(canonical_name, "shot")) {
            return CombatVisualStyle::arrow_shot;
        }
        return CombatVisualStyle::heavy_cleave;
    }
    if (is_magical) return CombatVisualStyle::spell_bolt;
    if (min_reach > 1U || actor_archetype == 1U ||
        combat_vfx_contains_ci(canonical_name, "bow") ||
        combat_vfx_contains_ci(canonical_name, "bolt")) {
        return CombatVisualStyle::arrow_shot;
    }
    if ((min_reach == 1U && max_reach >= 2U) ||
        combat_vfx_contains_ci(canonical_name, "spear") ||
        combat_vfx_contains_ci(canonical_name, "lance") ||
        combat_vfx_contains_ci(canonical_name, "glaive") ||
        combat_vfx_contains_ci(canonical_name, "halberd") ||
        combat_vfx_contains_ci(canonical_name, "pike")) {
        return CombatVisualStyle::thrust_polearm;
    }
    if (actor_archetype == 6U ||
        combat_vfx_contains_ci(canonical_name, "knife") ||
        combat_vfx_contains_ci(canonical_name, "dagger") ||
        combat_vfx_contains_ci(canonical_name, "scout")) {
        return CombatVisualStyle::slash_light;
    }
    if (actor_archetype == 7U || weapon_power >= 4U ||
        combat_vfx_contains_ci(canonical_name, "axe") ||
        combat_vfx_contains_ci(canonical_name, "hammer") ||
        combat_vfx_contains_ci(canonical_name, "mace") ||
        combat_vfx_contains_ci(canonical_name, "cleave")) {
        return CombatVisualStyle::heavy_cleave;
    }
    return CombatVisualStyle::slash_blade;
}

[[nodiscard]] inline CombatVisualRgb combat_element_primary_rgb(
    CombatVisualStyle style, CombatElement element
) noexcept {
    switch (element) {
        case CombatElement::fire: return {255, 148, 64};
        case CombatElement::lightning: return {138, 226, 255};
        case CombatElement::wind: return {132, 242, 206};
        case CombatElement::holy: return {148, 250, 186};
        case CombatElement::frost: return {164, 218, 255};
        case CombatElement::neutral:
        default:
            if (style == CombatVisualStyle::spell_bolt ||
                style == CombatVisualStyle::spell_pillar) {
                return {192, 166, 255};
            }
            if (style == CombatVisualStyle::heal_rite) {
                return {148, 250, 186};
            }
            if (style == CombatVisualStyle::heavy_cleave) {
                return {255, 196, 108};
            }
            if (style == CombatVisualStyle::thrust_polearm) {
                return {222, 240, 255};
            }
            return {255, 228, 154};
    }
}

[[nodiscard]] inline CombatVisualRgb combat_element_secondary_rgb(
    CombatVisualStyle style, CombatElement element
) noexcept {
    switch (element) {
        case CombatElement::fire: return {255, 76, 42};
        case CombatElement::lightning: return {236, 250, 255};
        case CombatElement::wind: return {214, 255, 238};
        case CombatElement::holy: return {252, 232, 148};
        case CombatElement::frost: return {224, 244, 255};
        case CombatElement::neutral:
        default:
            if (style == CombatVisualStyle::spell_bolt ||
                style == CombatVisualStyle::spell_pillar) {
                return {124, 222, 255};
            }
            if (style == CombatVisualStyle::heal_rite) {
                return {252, 232, 148};
            }
            return {255, 248, 224};
    }
}

}  // namespace grandleon::view
