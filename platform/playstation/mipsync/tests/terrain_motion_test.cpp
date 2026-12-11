// SPDX-License-Identifier: MIT
#include "terrain_motion.h"
#include <algorithm>
#include <array>
#include <iostream>
#include <cstdint>

int main() {
    std::array<std::uint32_t, 512> source{};
    for (unsigned i = 0; i < source.size(); ++i)
        source[i] = 0x9e3779b9u * (i + 1u);
    const auto unchanged = source;
    std::array<std::uint32_t, 514> guarded{};
    for (unsigned phase = 0; phase < 1024; ++phase) {
        std::array<std::uint32_t, 512> expected{};
        constexpr int ripple[] = {0, 1, 1, 0, 0, -1, -1, 0};
        for (unsigned y = 0; y < 32; ++y) {
            for (unsigned x = 0; x < 128; ++x) {
                const unsigned sx = (x & ~31U) +
                    ((x + ripple[(y / 4U + phase) & 7U]) & 31U);
                const auto pixel = (source[((y + phase) & 31U) * 16U + sx / 8U]
                    >> ((sx % 8U) * 4U)) & 15U;
                expected[y * 16U + x / 8U] |= pixel << ((x % 8U) * 4U);
            }
        }
        guarded.front() = 0x13579bdfu;
        guarded.back() = 0x2468ace0u;
        grandleon_water_rows(guarded.data() + 1, source.data(), phase);
        if (!std::equal(expected.begin(), expected.end(), guarded.begin() + 1) ||
            guarded.front() != 0x13579bdfu || guarded.back() != 0x2468ace0u ||
            source != unchanged) {
            std::cerr << "Water row wrapping, bounds or source changed at phase "
                      << phase << '\n';
            return 1;
        }
    }
}
