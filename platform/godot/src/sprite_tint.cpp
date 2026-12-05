// SPDX-License-Identifier: MIT
#include <grandleon/godot/sprite_tint.hpp>

#include <godot_cpp/core/class_db.hpp>
#include <godot_cpp/core/math.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace grandleon::godot_frontend {
namespace {

namespace gd = ::godot;

double luminance(const gd::Color& colour) {
    return colour.r * 0.2126 + colour.g * 0.7152 + colour.b * 0.0722;
}

gd::Color rgb(const std::uint8_t* pixel) {
    return gd::Color(pixel[0] / 255.0F, pixel[1] / 255.0F, pixel[2] / 255.0F);
}

std::uint8_t tinted_channel(double source, double tint, double weight) {
    return static_cast<std::uint8_t>(std::round(gd::Math::lerp(source, tint, weight) * 255.0));
}

}  // namespace

gd::PackedByteArray GrandleonSpriteTint::recolour_rgba8(
    const gd::PackedByteArray& source, const gd::PackedByteArray& mask,
    const gd::Color& colour, bool alpha_mask
) {
    if (source.is_empty() || source.size() % 4 != 0 || source.size() != mask.size() ||
        !(colour.r >= 0.0F && colour.r <= 1.0F && colour.g >= 0.0F && colour.g <= 1.0F &&
          colour.b >= 0.0F && colour.b <= 1.0F)) {
        return {};
    }
    gd::PackedByteArray result = source;
    std::uint8_t* pixels = result.ptrw();
    const std::uint8_t* weights = mask.ptr();
    const double team_luminance = luminance(colour);
    const double dark_range = std::max(team_luminance, 0.0001);
    const double light_range = std::max(1.0 - team_luminance, 0.0001);
    const gd::Color black(0.0F, 0.0F, 0.0F);
    const gd::Color white(1.0F, 1.0F, 1.0F);
    const auto size = result.size();
    for (std::int64_t offset = 0; offset < size; offset += 4) {
        const double weight = alpha_mask ? weights[offset + 3] / 255.0 : luminance(rgb(weights + offset));
        if (weight <= 0.0) continue;
        const gd::Color original = rgb(pixels + offset);
        const double brightness = luminance(original);
        const gd::Color tinted = brightness <= team_luminance
            ? black.lerp(colour, static_cast<float>(brightness / dark_range))
            : colour.lerp(white, static_cast<float>((brightness - team_luminance) / light_range));
        pixels[offset] = tinted_channel(original.r, tinted.r, weight);
        pixels[offset + 1] = tinted_channel(original.g, tinted.g, weight);
        pixels[offset + 2] = tinted_channel(original.b, tinted.b, weight);
    }
    return result;
}

void GrandleonSpriteTint::_bind_methods() {
    gd::ClassDB::bind_static_method(
        get_class_static(), gd::D_METHOD("recolour_rgba8", "source", "mask", "colour", "alpha_mask"),
        &GrandleonSpriteTint::recolour_rgba8
    );
}

}  // namespace grandleon::godot_frontend
