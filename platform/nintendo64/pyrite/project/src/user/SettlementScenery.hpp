// SPDX-License-Identifier: MIT
#pragma once
#include <libdragon.h>
#include <t3d/t3d.h>
#include <cstdint>
#include <vector>

namespace grandleon::nintendo64::pyrite {
// World-space instances avoid per-frame model transformation and retain the
// engine's existing board projection. Geometry is regenerated only per map.
class SettlementScenery final {
public:
    static constexpr unsigned kMaterialCount = 4U;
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
    struct Instance { std::uint8_t model; std::int16_t x,y,z; };
    struct DrawBatch {
        std::uint16_t source, page, first, index_word;
        std::int16_t min[3];
        std::int16_t max[3];
    };
    struct SpatialGroup {
        std::int16_t min[3];
        std::int16_t max[3];
        rspq_block_t* commands[kMaterialCount]{};
    };
    std::vector<Instance> instances_;
    std::vector<DrawBatch> batches_;
    std::vector<SpatialGroup> groups_;
    std::vector<T3DVertPacked*> vertex_pages_;
    sprite_t* masonry_{};
    sprite_t* materials_[kMaterialCount]{};
    std::int16_t* indices_{};
    bool has_pass_[kMaterialCount]{};
};
}
