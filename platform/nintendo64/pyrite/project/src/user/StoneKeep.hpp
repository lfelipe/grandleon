// SPDX-License-Identifier: MIT
#pragma once
#include <libdragon.h>
#include <t3d/t3d.h>
#include <array>
#include <cstdint>
#include <vector>

namespace grandleon::nintendo64::pyrite {
class StoneKeep final {
public:
    bool build(std::int16_t centre_x, std::int16_t centre_z,
               std::int16_t wall_floor, std::int16_t gate_floor);
    void prepare_commands();
    void clear();
    bool active() const { return active_; }
    void draw(std::uint8_t roof_alpha) const;
    void animate(std::uint32_t tick, bool enabled, std::int16_t roof_lift = 0);
    void set_materials(sprite_t* wood, sprite_t* detail) { wood_ = wood; detail_ = detail; }
private:
    void draw_geometry(bool upper, unsigned material) const;
    void release_commands();
    static constexpr unsigned material_count = 4;
    std::array<rspq_block_t*, 2 * material_count> geometry_{};
    std::vector<std::uint8_t> indices_;
    std::array<std::int16_t, 4> pennant_x_{};
    std::array<std::int16_t, 4> pennant_z_{};
    T3DVertPacked* vertices_{};
    sprite_t* masonry_{};
    sprite_t* wood_{};
    sprite_t* detail_{};
    bool active_{};
    std::int16_t centre_x_{};
    std::int16_t centre_z_{};
    std::int16_t roof_lift_{};
};
}
