// SPDX-License-Identifier: MIT
#ifndef GRANDLEON_PS1_TERRAIN_MOTION_H
#define GRANDLEON_PS1_TERRAIN_MOTION_H
#include <stdint.h>
/* A generated 128x32, 4-bit terrain sheet. Source and destination are
 * separate: shifting rows preserves all four tile variants and their CLUT. */
static inline void grandleon_water_rows(uint32_t* target,
    const uint32_t* source, unsigned phase) {
    static const int8_t ripple[8] = {0, 1, 1, 0, 0, -1, -1, 0};
    for (unsigned row = 0; row < 32u; ++row) {
        const unsigned source_row = ((row + phase) & 31u) * 16u;
        const int wave = ripple[(row / 4u + phase) & 7u];
        for (unsigned word = 0; word < 16u; ++word) {
            const uint32_t current = source[source_row + word];
            const unsigned tile = word & ~3u;
            if (wave > 0) {
                const uint32_t adjacent = source[source_row + tile + ((word + 1u) & 3u)];
                target[row * 16u + word] = (current >> 4u) | (adjacent << 28u);
            } else if (wave < 0) {
                const uint32_t adjacent = source[source_row + tile + ((word + 3u) & 3u)];
                target[row * 16u + word] = (current << 4u) | (adjacent >> 28u);
            } else {
                target[row * 16u + word] = current;
            }
        }
    }
}
#endif
