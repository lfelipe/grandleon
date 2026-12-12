// SPDX-License-Identifier: MIT
#include "StoneKeep.hpp"
#include "GeneratedStoneKeep.hpp"
#include "GeneratedKeepMotion.hpp"
#include <grandleon/view/ambient_motion.hpp>

#include <algorithm>
#include <array>
#include <cmath>

namespace grandleon::nintendo64::pyrite {
namespace {

constexpr std::size_t max_part_vertices = [] {
    std::size_t largest = 1U;
    for (const auto& part : castle_art::parts) {
        largest = std::max(largest, static_cast<std::size_t>(part.count));
    }
    return largest;
}();

constexpr auto part_materials = [] {
    std::array<std::array<bool, 4>, 2> present{};
    for (const auto& part : castle_art::parts) present[part.upper][part.material] = true;
    return present;
}();

static_assert([] {
    std::size_t next_vertex = 0;
    for (const auto& part : castle_art::parts) {
        if (part.first != next_vertex || part.index_count % 3U != 0U ||
            static_cast<std::size_t>(part.index_first) + part.index_count > castle_art::index_count) {
            return false;
        }
        next_vertex += part.count;
    }
    return next_vertex == castle_art::vertex_count;
}(), "keep draw batches must own disjoint vertex ranges with local indices");

}  // namespace

bool StoneKeep::build(std::int16_t centre_x, std::int16_t centre_z,
                     std::int16_t wall_floor, std::int16_t gate_floor) {
    clear();
    if (castle_art::vertex_count == 0U) return false;
    const int art_fp = dfs_open("/stone_keep_art.bin");
    if (art_fp < 0) return false;
    indices_.resize(castle_art::index_count);
    dfs_seek(art_fp, static_cast<int>(castle_art::vertex_count * sizeof(castle_art::Vertex)), SEEK_SET);
    if (castle_art::index_count &&
        dfs_read(indices_.data(), 1, castle_art::index_count, art_fp) !=
            static_cast<int>(castle_art::index_count)) {
        dfs_close(art_fp);
        indices_.clear();
        return false;
    }
    if (!vertices_) {
        vertices_ = static_cast<T3DVertPacked*>(malloc_uncached(
            sizeof(T3DVertPacked) * ((castle_art::vertex_count + 1U) / 2U)));
        masonry_ = sprite_load("rom:/castle_masonry.sprite");
    }
    if (!vertices_ || !masonry_) { dfs_close(art_fp); return false; }
    std::array<castle_art::Vertex, max_part_vertices> part_verts{};
    for (const auto& part : castle_art::parts) {
        dfs_seek(art_fp, static_cast<int>(part.first * sizeof(castle_art::Vertex)), SEEK_SET);
        if (dfs_read(part_verts.data(), sizeof(castle_art::Vertex), part.count, art_fp) !=
            static_cast<int>(part.count * sizeof(castle_art::Vertex))) {
            dfs_close(art_fp);
            return false;
        }
        // Cache rest positions for the 4 animated entrance pennant vertices.
        for (std::size_t c = 0; c < castle_motion::entrance_pennant.size() && c < pennant_x_.size(); ++c) {
            const auto ci = castle_motion::entrance_pennant[c].index;
            if (ci >= part.first && ci < part.first + part.count) {
                pennant_x_[c] = part_verts[ci - part.first].x;
                pennant_z_[c] = part_verts[ci - part.first].z;
            }
        }
        // Each draw batch owns its vertices. Accumulate its normals before
        // packing that batch, and reuse the scratch for the next one.
        std::array<std::array<float, 3>, max_part_vertices> normals{};
        for (std::size_t i = 0; i + 2U < part.index_count; i += 3U) {
            const auto ia = indices_[part.index_first + i];
            const auto ib = indices_[part.index_first + i + 1U];
            const auto ic = indices_[part.index_first + i + 2U];
            if (ia >= part.count || ib >= part.count || ic >= part.count) continue;
            const auto& a = part_verts[ia];
            const auto& b = part_verts[ib];
            const auto& c = part_verts[ic];
            const float ux = static_cast<float>(b.x - a.x);
            const float uy = static_cast<float>(b.y - a.y);
            const float uz = static_cast<float>(b.z - a.z);
            const float vx = static_cast<float>(c.x - a.x);
            const float vy = static_cast<float>(c.y - a.y);
            const float vz = static_cast<float>(c.z - a.z);
            const float cx = uy * vz - uz * vy;
            const float cy = uz * vx - ux * vz;
            const float cz = ux * vy - uy * vx;
            const float len = std::sqrt(cx * cx + cy * cy + cz * cz);
            if (len < 0.001F) continue;
            for (const auto idx : {ia, ib, ic}) {
                normals[idx][0] += cx / len;
                normals[idx][1] += cy / len;
                normals[idx][2] += cz / len;
            }
        }
        std::int16_t bottom = 32767;
        for (std::size_t i = 0; i < part.count; ++i) {
            bottom = std::min(bottom, part_verts[i].y);
        }
        const std::int16_t floor = bottom <= 6 ? gate_floor : wall_floor;
        for (std::size_t i = 0; i < part.count; ++i) {
            const auto index = part.first + i;
            const auto& source = part_verts[i];
            auto* position = t3d_vertbuffer_get_pos(vertices_, static_cast<int>(index));
            position[0] = centre_x + source.x;
            position[1] = part.grounded && source.y == bottom
                ? std::min<std::int16_t>(source.y, floor - 4) : source.y;
            position[2] = centre_z + source.z;
            auto* uv = t3d_vertbuffer_get_uv(vertices_, static_cast<int>(index));
            uv[0] = source.u;
            uv[1] = source.v;
            *t3d_vertbuffer_get_color(vertices_, static_cast<int>(index)) = source.colour;
            // Preserve crisp architectural relief under directional sun & beacons.
            float fx = normals[i][0], fy = normals[i][1], fz = normals[i][2];
            const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
            if (flen > 0.001F) { fx /= flen; fy /= flen; fz /= flen; }
            else { fx = 0.0F; fy = 1.0F; fz = 0.0F; }
            fx *= 0.78F; fy = 0.25F + fy * 0.75F; fz *= 0.78F;
            const float blen = std::max(0.001F, std::sqrt(fx * fx + fy * fy + fz * fz));
            const fm_vec3_t n = {{fx / blen, fy / blen, fz / blen}};
            const auto normal = t3d_vert_pack_normal(&n);
            auto& packed = vertices_[index / 2U];
            if ((index & 1U) == 0U) packed.normA = normal;
            else packed.normB = normal;
        }
    }
    dfs_close(art_fp);
    centre_x_ = centre_x;
    centre_z_ = centre_z;
    roof_lift_ = 0;
    active_ = true;
    return true;
}

void StoneKeep::prepare_commands() {
    if (!active_ || geometry_[0]) return;
    heap_stats_t before{};
    sys_get_heap_stats(&before);
    // Allow for queue block growth and preserve space for combat poses,
    // turn events and the next save. The board already has its stage assets.
    constexpr auto command_space = castle_art::index_count / 3U * 8U +
        castle_art::parts.size() * 64U + 4096U;
    constexpr auto battle_reserve = 64U * 1024U;
    const int contiguous_free = before.free - before.fragmented;
    if (contiguous_free < static_cast<int>(command_space) ||
        before.free < static_cast<int>(command_space + battle_reserve)) {
        debugf("GRANDLEON_N64_KEEP_DIRECT free=%d contiguous=%d\n", before.free, contiguous_free);
        return;
    }

    for (const bool upper : {false, true}) {
        for (unsigned material = 0; material < material_count; ++material) {
            if (!part_materials[upper][material]) continue;
            const auto slot = static_cast<unsigned>(upper) * material_count + material;
            rspq_block_begin();
            draw_geometry(upper, material);
            geometry_[slot] = rspq_block_end();
        }
    }
    heap_stats_t after{};
    sys_get_heap_stats(&after);
    if (after.free < static_cast<int>(battle_reserve)) {
        release_commands();
        return;
    }
    // Release source index table once RSPQ command blocks own all draws.
    std::vector<std::uint8_t>{}.swap(indices_);
    debugf("GRANDLEON_N64_KEEP_COMMANDS retained_bytes=%d free=%d\n",
        after.used - before.used, after.total - after.used);
}

void StoneKeep::release_commands() {
    if (std::any_of(geometry_.begin(), geometry_.end(), [](auto* block) { return block != nullptr; })) {
        rspq_wait();
        for (auto*& block : geometry_) {
            if (block) rspq_block_free(block);
            block = nullptr;
        }
    }
}

void StoneKeep::clear() {
    release_commands();
    std::vector<std::uint8_t>{}.swap(indices_);
    active_ = false;
    roof_lift_ = 0;
}

void StoneKeep::draw_geometry(bool upper, unsigned material) const {
    if (indices_.empty()) return;
    for (const auto& part : castle_art::parts) {
        if (part.material != material || part.upper != upper) continue;
        t3d_vert_load(vertices_ + part.first / 2U, 0, part.count);
        for (std::size_t index = 0; index < part.index_count; index += 3U) {
            const auto first = part.index_first + index;
            t3d_tri_draw(indices_[first], indices_[first + 1U], indices_[first + 2U]);
        }
        t3d_tri_sync();
    }
}

void StoneKeep::animate(std::uint32_t tick, bool enabled, std::int16_t roof_lift) {
    if (!active_) return;
    // The generated rig names only the four free-edge cloth vertices. Its
    // attachment edge, pole, lanterns and stonework retain their exact poses.
    // Called after SwapChain retires the previous pass, before vertex loads.
    for (std::size_t c = 0; c < castle_motion::entrance_pennant.size() && c < pennant_x_.size(); ++c) {
        const auto& cloth = castle_motion::entrance_pennant[c];
        const auto wave_x = enabled ? grandleon::view::ambient_wave_q12(tick, cloth.phase) : 0;
        const auto wave_z = enabled ? grandleon::view::ambient_wave_q12(tick + 19U, cloth.phase ^ 11U) : 0;
        const int scaled_x = wave_x * cloth.amplitude;
        const int offset_x = (scaled_x + (scaled_x < 0 ? -2048 : 2048)) / 4096;
        const int scaled_z = wave_z * (cloth.amplitude / 2);
        const int offset_z = (scaled_z + (scaled_z < 0 ? -2048 : 2048)) / 4096;
        auto* position = t3d_vertbuffer_get_pos(vertices_, cloth.index);
        position[0] = centre_x_ + pennant_x_[c] + offset_x;
        position[2] = centre_z_ + pennant_z_[c] + offset_z;
    }
    if (roof_lift != roof_lift_) {
        const int delta = static_cast<int>(roof_lift) - static_cast<int>(roof_lift_);
        for (const auto& part : castle_art::parts) {
            if (!part.upper) continue;
            for (std::size_t i = 0; i < part.count; ++i) {
                auto* position = t3d_vertbuffer_get_pos(vertices_, static_cast<int>(part.first + i));
                position[1] = static_cast<std::int16_t>(position[1] + delta);
            }
        }
        roof_lift_ = roof_lift;
    }
}

void StoneKeep::draw(std::uint8_t roof_alpha) const {
    if (!active_) return;
    const std::array<sprite_t*, material_count> swatches{masonry_, wood_, detail_, nullptr};
    const auto draw_subset = [&](bool upper_only, std::uint8_t alpha) {
        const bool translucent = alpha < 255U;
        for (unsigned material = 0; material < material_count; ++material) {
            if (!part_materials[upper_only][material]) continue;
            auto* swatch = swatches[material];
            const bool textured = swatch != nullptr;
            rdpq_mode_begin();
                rdpq_mode_zbuf(true, !translucent);
                rdpq_mode_antialias(translucent ? AA_NONE : AA_REDUCED);
                rdpq_mode_tlut(TLUT_NONE);
                if (translucent) {
                    if (textured) {
                        rdpq_mode_combiner(RDPQ_COMBINER1(
                            (TEX0, 0, SHADE, 0), (0, 0, 0, PRIM)));
                    } else {
                        rdpq_mode_combiner(RDPQ_COMBINER1(
                            (0, 0, 0, SHADE), (0, 0, 0, PRIM)));
                    }
                    rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
                } else {
                    rdpq_mode_combiner(textured ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE);
                    rdpq_mode_blender(0);
                }
                rdpq_mode_filter(FILTER_BILINEAR);
                rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
                rdpq_mode_alphacompare(0);
                rdpq_mode_fog(translucent ? 0 : RDPQ_FOG_STANDARD);
            rdpq_mode_end();
            if (translucent) rdpq_set_prim_color({255, 255, 255, alpha});
            if (textured) {
                rdpq_texparms_t repeat{};
                repeat.s.repeats = REPEAT_INFINITE;
                repeat.t.repeats = REPEAT_INFINITE;
                if (swatch->width >= 64) repeat.s.scale_log = -1;
                if (swatch->height >= 64) repeat.t.scale_log = -1;
                rdpq_sprite_upload(TILE0, swatch, &repeat);
            }
            t3d_fog_set_enabled(!translucent);
            t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_DEPTH |
                (textured ? T3D_FLAG_TEXTURED : 0) | (material == 3 ? T3D_FLAG_NO_LIGHT : 0)));
            const auto slot = static_cast<unsigned>(upper_only) * material_count + material;
            if (geometry_[slot]) rspq_block_run(geometry_[slot]);
            else draw_geometry(upper_only, material);
        }
    };
    draw_subset(false, 255U);
    if (roof_alpha > 0U) draw_subset(true, roof_alpha);
    t3d_fog_set_enabled(true);
}
}
