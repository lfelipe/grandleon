// SPDX-License-Identifier: MIT
#pragma once
#include <libdragon.h>
#include <t3d/t3d.h>
#include <array>
#include "GeneratedSceneryStyle.hpp"

namespace grandleon::nintendo64::pyrite {
class ScenerySprites final {
public:
    void begin();
    bool add_house(int tile_x, int tile_y, int x, int floor, int z, unsigned family = 0);
    bool last_chimney_top(int& out_x, int& out_y, int& out_z) const;
    bool add_grove(int x, int floor, int z);
    void draw(float eye_x, float eye_y, float eye_z, float target_x, float target_y, float target_z,
              float half_height, float render_scale);
private:
    struct House {
        int x, y, z;
        unsigned drawing;
        unsigned family;
        bool mirror;
        float side;
    };
    struct Grove {
        int x, y, z;
        float side;
    };
    struct CottageBatch {
        rspq_block_t* walls{};
        rspq_block_t* roofs{};
        float x{}, y{}, z{}, radius{};
    };
    void build_cottages();
    std::array<House, 40> cottages_{};
    unsigned cottage_count_{};
    std::array<Grove, 30> groves_{};
    unsigned grove_count_{};
    sprite_t* cottage_wall_{};
    sprite_t* cottage_roof_{};
    sprite_t* grove_sprite_{};
    T3DVertPacked* cottage_wall_verts_{};
    T3DVertPacked* cottage_roof_verts_{};
    std::array<CottageBatch, 4> cottage_batches_{};
    T3DVertPacked* grove_verts_{};
    bool cottages_built_{};
    bool dirty_{true};
    float last_x_{}, last_y_{}, last_z_{};
};
}
