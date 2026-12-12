// SPDX-License-Identifier: MIT
#pragma once
#include <libdragon.h>
#include <t3d/t3d.h>
#include <cstdint>
#include <vector>

namespace grandleon::nintendo64::pyrite {
// Instanced settlement prop renderer: loads each unique prop model used on the
// current stage once from DFS and renders repeated placements via T3DMat4FP
// transforms, saving >100 KiB RDRAM on dense orchard/village stages.
class SettlementScenery final {
public:
    static constexpr unsigned kMaterialCount = 5U;
    void begin();
    void set_materials(sprite_t* wood, sprite_t* foliage, sprite_t* detail) {
        materials_[1] = wood;
        materials_[2] = foliage;
        materials_[3] = detail;
    }
    void add(std::uint8_t model, std::int16_t x, std::int16_t y, std::int16_t z);
    bool finish();
    void draw() const;
private:
    struct Instance {
        std::uint8_t model;
        std::uint8_t template_slot;
        std::int16_t x, y, z;
        std::int16_t min[3];
        std::int16_t max[3];
    };
    struct ModelTemplate {
        std::uint8_t model;
        std::int16_t min[3];
        std::int16_t max[3];
        rspq_block_t* commands[kMaterialCount]{};
    };
    std::vector<Instance> instances_;
    std::vector<ModelTemplate> templates_;
    std::vector<T3DVertPacked*> vertex_pages_;
    T3DMat4FP* matrices_{};
    std::size_t matrix_capacity_{};
    sprite_t* masonry_{};
    sprite_t* materials_[kMaterialCount]{};
    std::int16_t* indices_{};
    bool has_pass_[kMaterialCount]{};
};
}
