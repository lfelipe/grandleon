// SPDX-License-Identifier: MIT
#pragma once

#include <godot_cpp/classes/ref_counted.hpp>
#include <godot_cpp/variant/color.hpp>
#include <godot_cpp/variant/packed_byte_array.hpp>

namespace grandleon::godot_frontend {

class GrandleonSpriteTint final : public ::godot::RefCounted {
    GDCLASS(GrandleonSpriteTint, ::godot::RefCounted)

public:
    [[nodiscard]] static ::godot::PackedByteArray recolour_rgba8(
        const ::godot::PackedByteArray& source, const ::godot::PackedByteArray& mask,
        const ::godot::Color& colour, bool alpha_mask
    );

protected:
    static void _bind_methods();
};

}  // namespace grandleon::godot_frontend
