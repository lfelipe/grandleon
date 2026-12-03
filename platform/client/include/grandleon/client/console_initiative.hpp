// SPDX-License-Identifier: MIT
#pragma once

#include <grandleon/simulation/encounter.hpp>
#include <grandleon/view/console_text.h>

#include <algorithm>
#include <array>
#include <string_view>

namespace grandleon::client {

// A single row at 320 pixels, using either console's Latin-1 font.
using ConsoleInitiativeLine = std::array<char, 41>;

inline std::size_t decode_console_prefix(std::string_view text, char* out, std::size_t limit) {
    std::size_t written = 0;
    while (!text.empty() && written < limit) {
        char sequence[5]{};
        std::copy_n(text.data(), std::min(text.size(), sizeof(sequence) - 1), sequence);
        const char* cursor = sequence;
        const auto glyph = static_cast<unsigned char>(grandleon_text_next(&cursor));
        if (cursor == sequence) break;
        text.remove_prefix(static_cast<std::size_t>(cursor - sequence));
        out[written++] = static_cast<char>(glyph < ' ' ? ' ' : glyph);
    }
    return written;
}

// The caller supplies names for visible units only. Keep the scheduler's
// first three results, even when visibility removes someone from the row.
template <typename VisibleName>
ConsoleInitiativeLine console_initiative(
    const simulation::EncounterSnapshot& snapshot,
    std::string_view heading,
    VisibleName visible_name
) {
    std::array<std::string_view, 3> names{};
    std::size_t count = 0;
    for (const auto id : simulation::upcoming_initiative(snapshot)) {
        if (id == 0) break;
        const auto unit = std::find_if(snapshot.units.begin(), snapshot.units.end(),
            [id](const auto& candidate) { return candidate.id == id; });
        if (unit == snapshot.units.end() || !simulation::on_board(*unit)) continue;
        const std::string_view name = visible_name(*unit);
        if (!name.empty()) names[count++] = name;
    }
    ConsoleInitiativeLine line{};
    if (count == 0) return line;

    std::size_t used = decode_console_prefix(heading, line.data(), 12);
    line[used++] = ':';
    line[used++] = ' ';
    constexpr std::string_view separator = " > ";
    const std::size_t remaining = line.size() - 1 - used - separator.size() * (count - 1);
    std::array<ConsoleInitiativeLine, 3> glyphs{};
    std::array<std::size_t, 3> lengths{};
    for (std::size_t index = 0; index < count; ++index) {
        // Leave one extra glyph to distinguish a fit from a clipped name.
        lengths[index] = decode_console_prefix(names[index], glyphs[index].data(), line.size());
    }
    // Spend the characters unused by short names on the longer ones.
    auto widths = lengths;
    for (std::size_t total = lengths[0] + lengths[1] + lengths[2]; total > remaining; --total) {
        --*std::max_element(widths.begin(), widths.end());
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (index != 0) {
            std::copy(separator.begin(), separator.end(), line.data() + used);
            used += separator.size();
        }
        const std::size_t width = widths[index];
        if (width < lengths[index]) {
            std::copy_n(glyphs[index].data(), width - 3, line.data() + used);
            line[used + width - 3] = '.';
            line[used + width - 2] = '.';
            line[used + width - 1] = '.';
        } else {
            std::copy_n(glyphs[index].data(), width, line.data() + used);
        }
        used += width;
    }
    return line;
}

} // namespace grandleon::client
