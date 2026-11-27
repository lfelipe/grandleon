// SPDX-License-Identifier: MIT
#pragma once
#include <libdragon.h>
#include <t3d/t3d.h>
#include <array>
#include "GeneratedSceneryStyle.hpp"

namespace grandleon::nintendo64::pyrite {
class ScenerySprites final {
public:
    void begin() { count_ = 0; dirty_ = true; }
    bool add_house(int tile_x, int tile_y, int x, int floor, int z, unsigned family = 0);
    bool add_grove(int x, int floor, int z);
    void draw(float eye_x, float eye_y, float eye_z, float target_x, float target_y, float target_z,
              float half_height, float render_scale);
private:
    struct House { int x,y,z; unsigned drawing; bool mirror; float side; };
    std::array<House,70> houses_{};
    std::array<sprite_t*,scenery_style::house_drawing_count + 1> sprites_{};
    T3DVertPacked* vertices_{};
    unsigned count_{};
    bool dirty_{true};
    float last_x_{}, last_y_{}, last_z_{};
};
}
