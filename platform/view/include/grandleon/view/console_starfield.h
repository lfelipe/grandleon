/* SPDX-License-Identifier: MIT */
#ifndef GRANDLEON_CONSOLE_STARFIELD_H
#define GRANDLEON_CONSOLE_STARFIELD_H

#include <stdint.h>

/* Match the authored backdrop ID and the Godot story renderer. */
#define GRANDLEON_STAR_FIELD_ID 6u
#define GRANDLEON_STORY_STAR_COUNT 40u

typedef struct grandleon_story_star {
    uint16_t x, y;
    uint8_t red, green, blue, size;
} grandleon_story_star;

static inline grandleon_story_star grandleon_story_star_at(unsigned index) {
    const uint32_t key = (index + 1u) * UINT32_C(0x9e3779b9);
    const uint32_t hash = key ^ (key >> 16);
    const unsigned shade = (hash >> 18) & 3u;
    const grandleon_story_star star = {
        (uint16_t)(8u + (((hash & 511u) * 304u) >> 9)),
        (uint16_t)(4u + ((((hash >> 9) & 511u) * 216u) >> 9)),
        (uint8_t)(70u + shade * 44u), (uint8_t)(105u + shade * 40u),
        (uint8_t)(144u + shade * 33u), (uint8_t)(1u + (shade == 3u)),
    };
    return star;
}

#endif
