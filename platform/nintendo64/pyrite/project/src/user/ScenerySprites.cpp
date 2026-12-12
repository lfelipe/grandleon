// SPDX-License-Identifier: MIT
#include "ScenerySprites.hpp"
#include "ScenerySlices.hpp"
#include "GeneratedSceneryStyle.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace grandleon::nintendo64::pyrite {
namespace {

constexpr unsigned kWallVertsPerCottage = 44U;  // 4 walls(16) + 2 gables(6) + 2 pad + chimney(20)
constexpr unsigned kRoofVertsPerCottage = 16U;  // 2 main slopes(8) + 2 thick fascia eaves(8)

std::uint32_t pack_rgb(std::uint8_t r, std::uint8_t g, std::uint8_t b) {
    return (static_cast<std::uint32_t>(r) << 24U) |
           (static_cast<std::uint32_t>(g) << 16U) |
           (static_cast<std::uint32_t>(b) << 8U) | 255U;
}

std::uint32_t tint_scale(std::uint32_t rgba, unsigned num) {
    const auto ch = [num](unsigned v) -> std::uint8_t {
        return static_cast<std::uint8_t>(std::min(255U, (v * num) / 255U));
    };
    return pack_rgb(ch((rgba >> 24U) & 255U), ch((rgba >> 16U) & 255U), ch((rgba >> 8U) & 255U));
}

std::uint16_t pack_norm(float nx, float ny, float nz) {
    const float len = std::max(0.001F, std::sqrt(nx * nx + ny * ny + nz * nz));
    const fm_vec3_t n = {{nx / len, ny / len, nz / len}};
    return t3d_vert_pack_normal(&n);
}

void write_vert(T3DVertPacked* buf, unsigned idx,
                int x, int y, int z,
                std::int16_t u, std::int16_t v,
                std::uint32_t rgba, std::uint16_t norm) {
    auto* pos = t3d_vertbuffer_get_pos(buf, static_cast<int>(idx));
    pos[0] = static_cast<std::int16_t>(x);
    pos[1] = static_cast<std::int16_t>(y);
    pos[2] = static_cast<std::int16_t>(z);
    auto* uv = t3d_vertbuffer_get_uv(buf, static_cast<int>(idx));
    uv[0] = u;
    uv[1] = v;
    *t3d_vertbuffer_get_color(buf, static_cast<int>(idx)) = rgba;
    auto& pair = buf[idx / 2U];
    if (idx & 1U) pair.normB = norm; else pair.normA = norm;
}

void emit_quad(T3DVertPacked* buf, unsigned first,
               const int p0[3], const int p1[3], const int p2[3], const int p3[3],
               std::int16_t u0, std::int16_t v0, std::int16_t u1, std::int16_t v1,
               std::uint32_t col_bot, std::uint32_t col_top, std::uint16_t norm) {
    // p0=BL, p1=BR, p2=TR, p3=TL -> triangles (0,1,2) and (0,2,3)
    write_vert(buf, first + 0U, p0[0], p0[1], p0[2], u0, v1, col_bot, norm);
    write_vert(buf, first + 1U, p1[0], p1[1], p1[2], u1, v1, col_bot, norm);
    write_vert(buf, first + 2U, p2[0], p2[1], p2[2], u1, v0, col_top, norm);
    write_vert(buf, first + 3U, p3[0], p3[1], p3[2], u0, v0, col_top, norm);
}

}  // namespace

void ScenerySprites::begin() {
    if (cottage_wall_verts_ || cottage_roof_verts_ || grove_verts_ || grove_sprite_) {
        rspq_wait();
    }
    for (auto& batch : cottage_batches_) {
        if (batch.walls) rspq_block_free(batch.walls);
        if (batch.roofs) rspq_block_free(batch.roofs);
        batch = {};
    }
    if (cottage_wall_verts_) { free_uncached(cottage_wall_verts_); cottage_wall_verts_ = nullptr; }
    if (cottage_roof_verts_) { free_uncached(cottage_roof_verts_); cottage_roof_verts_ = nullptr; }
    if (grove_verts_) { free_uncached(grove_verts_); grove_verts_ = nullptr; }
    if (grove_sprite_) { sprite_free(grove_sprite_); grove_sprite_ = nullptr; }
    cottage_count_ = 0U;
    grove_count_ = 0U;
    cottages_built_ = false;
    dirty_ = true;
}

bool ScenerySprites::add_house(int tile_x, int tile_y, int x, int floor, int z, unsigned family) {
    if (cottage_count_ >= cottages_.size()) return false;
    if (!cottage_wall_) cottage_wall_ = sprite_load("rom:/cottage_wall.sprite");
    if (!cottage_roof_) cottage_roof_ = sprite_load("rom:/cottage_roof.sprite");
    if (!cottage_wall_ || !cottage_roof_) return false;
    const auto style = scenery_style::house_at(tile_x, tile_y, family);
    cottages_[cottage_count_++] = {
        x + static_cast<int>(std::round(style.x * 52)),
        floor,
        z + static_cast<int>(std::round(style.z * 52)),
        style.drawing,
        family,
        style.mirror,
        scenery_style::house_side,
    };
    cottages_built_ = false;
    return true;
}

bool ScenerySprites::last_chimney_top(int& out_x, int& out_y, int& out_z) const {
    if (cottage_count_ == 0U) return false;
    const auto& h = cottages_[cottage_count_ - 1U];
    const unsigned variant = h.drawing & 3U;
    const bool rot90 = (variant == 2U);
    const int hw = (variant == 3U) ? 35 : (variant == 1U ? 33 : 36);
    const int hd = (variant == 3U) ? 29 : (variant == 1U ? 28 : 30);
    const int wall_h = (variant == 3U) ? 40 : 34;
    const int roof_h = (variant == 3U) ? 34 : 30;
    const int chx = (variant & 1U) ? -hw / 2 : hw / 2;
    const int chz = -hd / 3;
    const int ch_top = wall_h + roof_h + 12;
    const int rx = h.mirror ? -chx : chx;
    if (rot90) {
        out_x = h.x + chz;
        out_y = h.y + ch_top;
        out_z = h.z - rx;
    } else {
        out_x = h.x + rx;
        out_y = h.y + ch_top;
        out_z = h.z + chz;
    }
    return true;
}

bool ScenerySprites::add_grove(int x, int floor, int z) {
    if (grove_count_ >= groves_.size()) return false;
    if (!grove_sprite_) grove_sprite_ = sprite_load("rom:/scenery_grove.sprite");
    if (!grove_sprite_) return false;
    groves_[grove_count_++] = {x, floor, z, scenery_style::grove_side};
    dirty_ = true;
    return true;
}

void ScenerySprites::build_cottages() {
    if (cottages_built_ || cottage_count_ == 0U) {
        cottages_built_ = true;
        return;
    }
    cottage_wall_verts_ = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (cottage_count_ * kWallVertsPerCottage / 2U)));
    cottage_roof_verts_ = static_cast<T3DVertPacked*>(malloc_uncached(
        sizeof(T3DVertPacked) * (cottage_count_ * kRoofVertsPerCottage / 2U)));
    if (!cottage_wall_verts_ || !cottage_roof_verts_) return;

    // Distinct architectural roof & plaster palettes across all 7 regional house families
    // (0=medieval, 1=sengoku, 2=pirates, 3=scifi, 4=mythical, 5=nature, 6=undead).
    static constexpr std::uint32_t kRoofPalettes[4] = {
        0xD8684CFFU,  // terracotta clay tiles
        0xB68858FFU,  // weathered cedar shingles
        0x8A9AAEFFU,  // highland slate
        0xD8B062FFU,  // golden harvest thatch
    };
    static constexpr std::uint32_t kFamilyRoofOverrides[7] = {
        0x00000000U,  // medieval: use per-drawing kRoofPalettes
        0x526478FFU,  // sengoku: glazed dark indigo-slate kawara tiles
        0x9C6842FFU,  // pirates: sun-bleached driftwood plank roof
        0x7090ACFFU,  // scifi: brushed titanium plating
        0xC89C4CFFU,  // mythical: gilded marble/bronze dome tiles
        0x5A844AFFU,  // nature: living mossy leaf canopy roof
        0x5E526CFFU,  // undead: weathered crypt plum-slate
    };
    static constexpr std::uint32_t kWallPalettes[7] = {
        0xF4ECE0FFU,  // medieval: warm cream plaster
        0xEFE7D6FFU,  // sengoku: shoji rice-paper plaster
        0xD8BE9AFFU,  // pirates: weathered harbor timber
        0xC8D8E4FFU,  // scifi: alloy hull panels
        0xF2EAD8FFU,  // mythical: sunlit limestone marble
        0xC8D0B2FFU,  // nature: mossy hearthstone & bark
        0x9C94A4FFU,  // undead: ashen crypt stone
    };

    for (unsigned i = 0U; i < cottage_count_; ++i) {
        const auto& h = cottages_[i];
        const unsigned variant = h.drawing & 3U;
        const unsigned family = h.family < 7U ? h.family : (h.family % 7U);
        const bool rot90 = (variant == 2U);
        const int hw = (variant == 3U) ? 35 : (variant == 1U ? 33 : 36);
        const int hd = (variant == 3U) ? 29 : (variant == 1U ? 28 : 30);
        const int wall_h = (variant == 3U) ? 40 : 34;
        const int roof_h = (variant == 3U) ? 34 : 30;
        const int eave_x = hw + 5;
        const int eave_z = hd + 7;
        const int eave_drop = 4;

        const std::uint32_t wall_base = kWallPalettes[family];
        const std::uint32_t wall_bot = tint_scale(wall_base, 194U);
        const std::uint32_t wall_top = tint_scale(wall_base, 242U);
        const std::uint32_t gable_col = tint_scale(wall_base, 226U);
        const std::uint32_t roof_base = kFamilyRoofOverrides[family] ? kFamilyRoofOverrides[family] : kRoofPalettes[variant];
        const std::uint32_t roof_sun = tint_scale(roof_base, 255U);
        const std::uint32_t roof_eave = tint_scale(roof_base, 198U);
        const std::uint32_t chim_col = 0xB8B2A8FFU;
        const std::uint32_t chim_dark = 0x7A7670FFU;

        const auto xf = [&](int lx, int ly, int lz, int out[3]) {
            const int rx = h.mirror ? -lx : lx;
            if (rot90) {
                out[0] = h.x + lz;
                out[1] = h.y + ly;
                out[2] = h.z - rx;
            } else {
                out[0] = h.x + rx;
                out[1] = h.y + ly;
                out[2] = h.z + lz;
            }
        };
        const auto nxf = [&](float nx, float ny, float nz) -> std::uint16_t {
            const float rx = h.mirror ? -nx : nx;
            if (rot90) return pack_norm(nz, ny, -rx);
            return pack_norm(rx, ny, nz);
        };

        const unsigned wb = i * kWallVertsPerCottage;
        int p0[3], p1[3], p2[3], p3[3];
        // Front wall (+Z): right panel of cottage_wall (u = 32..63, arched oak door + lantern)
        xf(-hw, 0, hd, p0); xf(hw, 0, hd, p1); xf(hw, wall_h, hd, p2); xf(-hw, wall_h, hd, p3);
        emit_quad(cottage_wall_verts_, wb + 0U, p0, p1, p2, p3,
                  32 << 5, 0, 63 << 5, 31 << 5, wall_bot, wall_top, nxf(0.0F, 0.25F, 0.96F));
        // Back wall (-Z): left panel (window + shutters)
        xf(hw, 0, -hd, p0); xf(-hw, 0, -hd, p1); xf(-hw, wall_h, -hd, p2); xf(hw, wall_h, -hd, p3);
        emit_quad(cottage_wall_verts_, wb + 4U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 31 << 5, wall_bot, wall_top, nxf(0.0F, 0.25F, -0.96F));
        // Right wall (+X): left panel (window + shutters)
        xf(hw, 0, hd, p0); xf(hw, 0, -hd, p1); xf(hw, wall_h, -hd, p2); xf(hw, wall_h, hd, p3);
        emit_quad(cottage_wall_verts_, wb + 8U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 31 << 5, wall_bot, wall_top, nxf(0.96F, 0.25F, 0.0F));
        // Left wall (-X): left panel (window + shutters)
        xf(-hw, 0, -hd, p0); xf(-hw, 0, hd, p1); xf(-hw, wall_h, hd, p2); xf(-hw, wall_h, -hd, p3);
        emit_quad(cottage_wall_verts_, wb + 12U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 31 << 5, wall_bot, wall_top, nxf(-0.96F, 0.25F, 0.0F));

        // 2 Triangular gable ends (+X and -X)
        int g0[3], g1[3], g2[3];
        xf(hw, wall_h, hd, g0); xf(hw, wall_h, -hd, g1); xf(hw, wall_h + roof_h, 0, g2);
        const std::uint16_t gn_r = nxf(0.96F, 0.28F, 0.0F);
        write_vert(cottage_wall_verts_, wb + 16U, g0[0], g0[1], g0[2], 1 << 5, 22 << 5, gable_col, gn_r);
        write_vert(cottage_wall_verts_, wb + 17U, g1[0], g1[1], g1[2], 30 << 5, 22 << 5, gable_col, gn_r);
        write_vert(cottage_wall_verts_, wb + 18U, g2[0], g2[1], g2[2], 16 << 5, 2 << 5, wall_top, gn_r);

        xf(-hw, wall_h, -hd, g0); xf(-hw, wall_h, hd, g1); xf(-hw, wall_h + roof_h, 0, g2);
        const std::uint16_t gn_l = nxf(-0.96F, 0.28F, 0.0F);
        write_vert(cottage_wall_verts_, wb + 19U, g0[0], g0[1], g0[2], 1 << 5, 22 << 5, gable_col, gn_l);
        write_vert(cottage_wall_verts_, wb + 20U, g1[0], g1[1], g1[2], 30 << 5, 22 << 5, gable_col, gn_l);
        write_vert(cottage_wall_verts_, wb + 21U, g2[0], g2[1], g2[2], 16 << 5, 2 << 5, wall_top, gn_l);
        // Pad slots 22..23 (even alignment for next T3D batch at wb + 24)
        write_vert(cottage_wall_verts_, wb + 22U, g2[0], g2[1], g2[2], 0, 0, wall_top, gn_l);
        write_vert(cottage_wall_verts_, wb + 23U, g2[0], g2[1], g2[2], 0, 0, wall_top, gn_l);

        // Stone chimney stack rising above the rear-side roof slope (wb + 24 .. wb + 43)
        const int chx = (variant & 1U) ? -hw / 2 : hw / 2;
        const int chz = -hd / 3;
        const int chr = 6;
        const int ch_bot = wall_h + roof_h / 3;
        const int ch_top = wall_h + roof_h + 12;
        xf(chx - chr, ch_bot, chz + chr, p0); xf(chx + chr, ch_bot, chz + chr, p1);
        xf(chx + chr, ch_top, chz + chr, p2); xf(chx - chr, ch_top, chz + chr, p3);
        emit_quad(cottage_wall_verts_, wb + 24U, p0, p1, p2, p3,
                  0, 24 << 5, 16 << 5, 31 << 5, chim_dark, chim_col, nxf(0.0F, 0.2F, 0.98F));
        xf(chx + chr, ch_bot, chz - chr, p0); xf(chx - chr, ch_bot, chz - chr, p1);
        xf(chx - chr, ch_top, chz - chr, p2); xf(chx + chr, ch_top, chz - chr, p3);
        emit_quad(cottage_wall_verts_, wb + 28U, p0, p1, p2, p3,
                  0, 24 << 5, 16 << 5, 31 << 5, chim_dark, chim_col, nxf(0.0F, 0.2F, -0.98F));
        xf(chx + chr, ch_bot, chz + chr, p0); xf(chx + chr, ch_bot, chz - chr, p1);
        xf(chx + chr, ch_top, chz - chr, p2); xf(chx + chr, ch_top, chz + chr, p3);
        emit_quad(cottage_wall_verts_, wb + 32U, p0, p1, p2, p3,
                  0, 24 << 5, 16 << 5, 31 << 5, chim_dark, chim_col, nxf(0.98F, 0.2F, 0.0F));
        xf(chx - chr, ch_bot, chz - chr, p0); xf(chx - chr, ch_bot, chz + chr, p1);
        xf(chx - chr, ch_top, chz + chr, p2); xf(chx - chr, ch_top, chz - chr, p3);
        emit_quad(cottage_wall_verts_, wb + 36U, p0, p1, p2, p3,
                  0, 24 << 5, 16 << 5, 31 << 5, chim_dark, chim_col, nxf(-0.98F, 0.2F, 0.0F));
        // Chimney cap top
        xf(chx - chr, ch_top, chz + chr, p0); xf(chx + chr, ch_top, chz + chr, p1);
        xf(chx + chr, ch_top, chz - chr, p2); xf(chx - chr, ch_top, chz - chr, p3);
        emit_quad(cottage_wall_verts_, wb + 40U, p0, p1, p2, p3,
                  2 << 5, 25 << 5, 10 << 5, 30 << 5, 0x484440FFU, 0x484440FFU, nxf(0.0F, 1.0F, 0.0F));

        // Overhanging pitched shingled roof slopes (rb + 0 .. rb + 15)
        const unsigned rb = i * kRoofVertsPerCottage;
        const int eave_y = wall_h - eave_drop;
        const int peak_y = wall_h + roof_h + 2;
        // Front slope (+Z)
        xf(-eave_x, eave_y, eave_z, p0); xf(eave_x, eave_y, eave_z, p1);
        xf(eave_x, peak_y, 0, p2); xf(-eave_x, peak_y, 0, p3);
        emit_quad(cottage_roof_verts_, rb + 0U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 31 << 5, roof_eave, roof_sun, nxf(0.0F, 0.72F, 0.69F));
        // Back slope (-Z)
        xf(eave_x, eave_y, -eave_z, p0); xf(-eave_x, eave_y, -eave_z, p1);
        xf(-eave_x, peak_y, 0, p2); xf(eave_x, peak_y, 0, p3);
        emit_quad(cottage_roof_verts_, rb + 4U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 31 << 5, roof_eave, roof_sun, nxf(0.0F, 0.72F, -0.69F));
        // Subtle thick wooden fascia strips along front and back eave rims
        const std::uint32_t fascia = tint_scale(roof_base, 140U);
        xf(-eave_x, eave_y - 3, eave_z, p0); xf(eave_x, eave_y - 3, eave_z, p1);
        xf(eave_x, eave_y, eave_z, p2); xf(-eave_x, eave_y, eave_z, p3);
        emit_quad(cottage_roof_verts_, rb + 8U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 3 << 5, fascia, fascia, nxf(0.0F, 0.0F, 1.0F));
        xf(eave_x, eave_y - 3, -eave_z, p0); xf(-eave_x, eave_y - 3, -eave_z, p1);
        xf(-eave_x, eave_y, -eave_z, p2); xf(eave_x, eave_y, -eave_z, p3);
        emit_quad(cottage_roof_verts_, rb + 12U, p0, p1, p2, p3,
                  0, 0, 31 << 5, 3 << 5, fascia, fascia, nxf(0.0F, 0.0F, -1.0F));
    }

    // Record one wall and roof list per occupied quadrant.
    int split_x = 0, split_z = 0;
    for (unsigned i = 0; i < cottage_count_; ++i) {
        split_x += cottages_[i].x;
        split_z += cottages_[i].z;
    }
    split_x /= static_cast<int>(cottage_count_);
    split_z /= static_cast<int>(cottage_count_);
    const auto quadrant = [=](const House& house) {
        return static_cast<unsigned>(house.x >= split_x) |
            (static_cast<unsigned>(house.z >= split_z) << 1U);
    };
    const auto emit_walls = [&](unsigned i) {
        const unsigned wb = i * kWallVertsPerCottage;
        t3d_vert_load(cottage_wall_verts_ + wb / 2U, 0, 24U);
        for (int q = 0; q < 4; ++q) {
            const int b = q * 4;
            t3d_tri_draw(b + 0, b + 1, b + 2);
            t3d_tri_draw(b + 0, b + 2, b + 3);
        }
        t3d_tri_draw(16, 17, 18);
        t3d_tri_draw(19, 20, 21);
        t3d_tri_sync();

        t3d_vert_load(cottage_wall_verts_ + (wb + 24U) / 2U, 0, 20U);
        for (int q = 0; q < 5; ++q) {
            const int b = q * 4;
            t3d_tri_draw(b + 0, b + 1, b + 2);
            t3d_tri_draw(b + 0, b + 2, b + 3);
        }
        t3d_tri_sync();
    };
    const auto emit_roofs = [&](unsigned i) {
        const unsigned rb = i * kRoofVertsPerCottage;
        t3d_vert_load(cottage_roof_verts_ + rb / 2U, 0, kRoofVertsPerCottage);
        for (int q = 0; q < 4; ++q) {
            const int b = q * 4;
            t3d_tri_draw(b + 0, b + 1, b + 2);
            t3d_tri_draw(b + 0, b + 2, b + 3);
        }
        t3d_tri_sync();
    };
    for (unsigned q = 0; q < cottage_batches_.size(); ++q) {
        auto& batch = cottage_batches_[q];
        unsigned count = 0;
        for (unsigned i = 0; i < cottage_count_; ++i) {
            const auto& house = cottages_[i];
            if (quadrant(house) != q) continue;
            batch.x += house.x;
            batch.y += house.y + 24;
            batch.z += house.z;
            ++count;
        }
        if (!count) continue;
        batch.x /= count;
        batch.y /= count;
        batch.z /= count;
        for (unsigned i = 0; i < cottage_count_; ++i) {
            const auto& house = cottages_[i];
            if (quadrant(house) != q) continue;
            const float dx = house.x - batch.x, dy = house.y + 24 - batch.y, dz = house.z - batch.z;
            batch.radius = std::max(batch.radius, 66.0F + std::sqrt(dx * dx + dy * dy + dz * dz));
        }
        rspq_block_begin();
        for (unsigned i = 0; i < cottage_count_; ++i)
            if (quadrant(cottages_[i]) == q) emit_walls(i);
        batch.walls = rspq_block_end();
        rspq_block_begin();
        for (unsigned i = 0; i < cottage_count_; ++i)
            if (quadrant(cottages_[i]) == q) emit_roofs(i);
        batch.roofs = rspq_block_end();
    }
    cottages_built_ = true;
}

void ScenerySprites::draw(float ex, float ey, float ez, float tx, float ty, float tz,
                          float half_height, float render_scale) {
    float fx = tx - ex, fy = ty - ey, fz = tz - ez;
    const float length = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (length < 0.001F) return;
    fx /= length; fy /= length; fz /= length;
    const float horizontal = std::sqrt(fx * fx + fz * fz);
    if (horizontal < 0.001F) return;
    const float rx = -fz / horizontal, rz = fx / horizontal;
    const float ux = -rz * fy, uy = rz * fx - rx * fz, uz = rx * fy;
    const auto in_view = [&](float wx, float wy, float wz, float margin) {
        const float x = wx - tx * render_scale;
        const float y = wy - ty * render_scale;
        const float z = wz - tz * render_scale;
        return std::fabs(x * rx + z * rz) <= half_height * render_scale * (4.0F / 3.0F) + margin &&
            std::fabs(x * ux + y * uy + z * uz) <= half_height * render_scale + margin;
    };
    if (cottage_count_ > 0U) {
        if (!cottages_built_) build_cottages();
        std::array<bool, 4> visible{};
        for (unsigned i = 0; i < cottage_batches_.size(); ++i) {
            const auto& batch = cottage_batches_[i];
            visible[i] = batch.walls && in_view(batch.x, batch.y, batch.z, batch.radius);
        }
        if (std::any_of(visible.begin(), visible.end(), [](bool value) { return value; })) {
            rdpq_mode_begin();
                rdpq_mode_zbuf(true, true);
                rdpq_mode_antialias(AA_REDUCED);
                rdpq_mode_tlut(TLUT_NONE);
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
                rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
                rdpq_mode_alphacompare(0);
                rdpq_mode_blender(0);
                rdpq_mode_fog(RDPQ_FOG_STANDARD);
            rdpq_mode_end();
            t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
                T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH));

            rdpq_texparms_t wall_parms{};
            wall_parms.s.repeats = 1;
            wall_parms.t.repeats = 1;
            rdpq_sprite_upload(TILE0, cottage_wall_, &wall_parms);
            for (unsigned i = 0; i < visible.size(); ++i)
                if (visible[i]) rspq_block_run(cottage_batches_[i].walls);

            rdpq_texparms_t roof_parms{};
            roof_parms.s.repeats = REPEAT_INFINITE;
            roof_parms.t.repeats = 1;
            roof_parms.s.scale_log = -1;
            rdpq_sprite_upload(TILE0, cottage_roof_, &roof_parms);
            for (unsigned i = 0; i < visible.size(); ++i)
                if (visible[i]) rspq_block_run(cottage_batches_[i].roofs);
        }
    }

    if (grove_count_ == 0U || !grove_sprite_) return;
    if (!grove_verts_) {
        grove_verts_ = static_cast<T3DVertPacked*>(malloc_uncached(
            sizeof(T3DVertPacked) * grove_count_ * scenery_slices::pairs_per_house));
        if (!grove_verts_) return;
        dirty_ = true;
    }
    if (dirty_ || std::fabs(fx - last_x_) + std::fabs(fy - last_y_) + std::fabs(fz - last_z_) > 0.0001F) {
        const auto packed_n = pack_norm(-fx * 0.58F, 0.82F, -fz * 0.58F);
        for (unsigned i = 0U; i < grove_count_; ++i) {
            const auto& g = groves_[i];
            const float half = g.side * 26.0F;
            for (unsigned strip = 0; strip < scenery_slices::strips.size(); ++strip) {
                const auto slice = scenery_slices::strips[strip];
                for (unsigned corner = 0U; corner < 4U; ++corner) {
                    const bool right = corner == 1U || corner == 2U;
                    const float sx = right ? half : -half;
                    const int row = corner < 2U ? slice.last : slice.first;
                    const float sy = scenery_slices::vertical(row, half);
                    const unsigned at = i * scenery_slices::vertices_per_house + strip * 4U + corner;
                    const auto channel = [row](unsigned shadow) {
                        return 255U - ((255U - shadow) * row + 31U) / 63U;
                    };
                    const auto& base = scenery_style::cutout_base;
                    const auto colour = pack_rgb(channel(base[0]), channel(base[1]), channel(base[2]));
                    write_vert(grove_verts_, at,
                        std::lround(g.x + rx * sx + ux * sy), std::lround(g.y + uy * (sy + half)),
                        std::lround(g.z + rz * sx + uz * sy), (right ? 63 : 0) << 5, row << 5,
                        colour, packed_n);
                }
            }
        }
        last_x_ = fx; last_y_ = fy; last_z_ = fz; dirty_ = false;
    }
    rdpq_mode_begin();
        rdpq_mode_zbuf(true, true);
        rdpq_mode_antialias(AA_NONE);
        rdpq_mode_tlut(TLUT_RGBA16);
        rdpq_mode_filter(FILTER_BILINEAR);
        rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
        rdpq_mode_mipmap(MIPMAP_NONE, 0);
        rdpq_mode_combiner(RDPQ_COMBINER_TEX_SHADE);
        rdpq_mode_alphacompare(1);
        rdpq_mode_blender(0);
        rdpq_mode_fog(RDPQ_FOG_STANDARD);
    rdpq_mode_end();
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_TEXTURED | T3D_FLAG_SHADED | T3D_FLAG_DEPTH));
    std::array<unsigned, 30> visible{};
    unsigned visible_count = 0;
    for (unsigned i = 0U; i < grove_count_; ++i) {
        const auto& g = groves_[i];
        const float half = g.side * 26.0F;
        const float margin = half * 1.5F + 4.0F;
        if (!in_view(g.x, g.y + uy * half, g.z, margin)) continue;
        visible[visible_count++] = i;
    }
    if (visible_count == 0) return;
    const auto texture = sprite_get_pixels(grove_sprite_);
    rdpq_tex_upload_tlut(sprite_get_palette(grove_sprite_), 0, sprite_get_palette_used_colors(grove_sprite_));
    for (unsigned strip = 0; strip < scenery_slices::strips.size(); ++strip) {
        const auto slice = scenery_slices::strips[strip];
        rdpq_tex_upload_sub(TILE0, &texture, nullptr, 0, slice.upload_first, 64, slice.upload_end);
        for (unsigned i = 0; i < visible_count; ++i) {
            t3d_vert_load(grove_verts_ + visible[i] * scenery_slices::pairs_per_house + strip * 2U, 0, 4);
            t3d_tri_draw(0, 1, 2);
            t3d_tri_draw(0, 2, 3);
            t3d_tri_sync();
        }
    }
}

}  // namespace grandleon::nintendo64::pyrite
