// SPDX-License-Identifier: MIT
#include "StoneKeep.hpp"
#include "GeneratedStoneKeep.hpp"
#include "GeneratedKeepMotion.hpp"
#include <grandleon/view/ambient_motion.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace grandleon::nintendo64::pyrite {

bool StoneKeep::build(std::int16_t centre_x, std::int16_t centre_z,
                     std::int16_t wall_floor, std::int16_t gate_floor) {
    active_ = false;
    if (castle_art::vertices.empty()) return false;
    if (!vertices_) {
        vertices_ = static_cast<T3DVertPacked*>(malloc_uncached(
            sizeof(T3DVertPacked) * ((castle_art::vertices.size() + 1U) / 2U)));
        masonry_ = sprite_load("rom:/castle_masonry.sprite");
    }
    if (!vertices_ || !masonry_) return false;
    std::vector<float> nx(castle_art::vertices.size(), 0.0F);
    std::vector<float> ny(castle_art::vertices.size(), 0.0F);
    std::vector<float> nz(castle_art::vertices.size(), 0.0F);
    for (const auto& part : castle_art::parts) {
        for (std::size_t i = 0; i + 2U < part.index_count; i += 3U) {
            const auto ia = part.first + castle_art::indices[part.index_first + i];
            const auto ib = part.first + castle_art::indices[part.index_first + i + 1U];
            const auto ic = part.first + castle_art::indices[part.index_first + i + 2U];
            const auto& a = castle_art::vertices[ia];
            const auto& b = castle_art::vertices[ib];
            const auto& c = castle_art::vertices[ic];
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
                nx[idx] += cx / len;
                ny[idx] += cy / len;
                nz[idx] += cz / len;
            }
        }
    }
    for (const auto& part : castle_art::parts) {
        std::int16_t bottom = 32767;
        for (std::size_t i = 0; i < part.count; ++i) {
            bottom = std::min(bottom, castle_art::vertices[part.first + i].y);
        }
        const std::int16_t floor = bottom <= 6 ? gate_floor : wall_floor;
        for (std::size_t i = 0; i < part.count; ++i) {
            const auto index = part.first + i;
            const auto& source = castle_art::vertices[index];
            auto* position = t3d_vertbuffer_get_pos(vertices_, static_cast<int>(index));
            position[0] = centre_x + source.x;
            position[1] = part.grounded && source.y == bottom
                ? std::min<std::int16_t>(source.y, floor - 4) : source.y;
            position[2] = centre_z + source.z;
            auto* uv = t3d_vertbuffer_get_uv(vertices_, static_cast<int>(index));
            uv[0] = source.u;
            uv[1] = source.v;
            *t3d_vertbuffer_get_color(vertices_, static_cast<int>(index)) = source.colour;
            // Blend outward face normal with up so baked masonry keeps crisp
            // relief while catching live directional sun and beacon lights.
            float fx = nx[index], fy = ny[index], fz = nz[index];
            const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
            if (flen > 0.001F) { fx /= flen; fy /= flen; fz /= flen; }
            else { fx = 0.0F; fy = 1.0F; fz = 0.0F; }
            fx *= 0.40F; fy = 0.60F + fy * 0.40F; fz *= 0.40F;
            const float blen = std::max(0.001F, std::sqrt(fx * fx + fy * fy + fz * fz));
            const fm_vec3_t n = {{fx / blen, fy / blen, fz / blen}};
            const auto normal = t3d_vert_pack_normal(&n);
            auto& packed = vertices_[index / 2U];
            if ((index & 1U) == 0U) packed.normA = normal;
            else packed.normB = normal;
        }
    }
    centre_x_ = centre_x;
    centre_z_ = centre_z;
    roof_lift_ = 0;
    active_ = true;
    return true;
}

void StoneKeep::animate(std::uint32_t tick, bool enabled, std::int16_t roof_lift) {
    if (!active_) return;
    // The generated rig names only the four free-edge cloth vertices. Its
    // attachment edge, pole, lanterns and stonework retain their exact poses.
    // Called after SwapChain retires the previous pass, before vertex loads.
    for (const auto& cloth : castle_motion::entrance_pennant) {
        const auto wave_x = enabled ? grandleon::view::ambient_wave_q12(tick, cloth.phase) : 0;
        const auto wave_z = enabled ? grandleon::view::ambient_wave_q12(tick + 19U, cloth.phase ^ 11U) : 0;
        const int scaled_x = wave_x * cloth.amplitude;
        const int offset_x = (scaled_x + (scaled_x < 0 ? -2048 : 2048)) / 4096;
        const int scaled_z = wave_z * (cloth.amplitude / 2);
        const int offset_z = (scaled_z + (scaled_z < 0 ? -2048 : 2048)) / 4096;
        auto* position = t3d_vertbuffer_get_pos(vertices_, cloth.index);
        position[0] = centre_x_ + castle_art::vertices[cloth.index].x + offset_x;
        position[2] = centre_z_ + castle_art::vertices[cloth.index].z + offset_z;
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
    const auto draw_subset = [&](bool upper_only, std::uint8_t alpha) {
        const bool translucent = alpha < 255U;
        for (const bool textured : {true, false}) {
            rdpq_mode_begin();
                rdpq_mode_zbuf(true, !translucent);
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
                rdpq_mode_alphacompare(0);
                rdpq_mode_fog(0);
            rdpq_mode_end();
            if (translucent) rdpq_set_prim_color({255, 255, 255, alpha});
            if (textured) {
                rdpq_texparms_t repeat{};
                repeat.s.repeats = REPEAT_INFINITE;
                repeat.t.repeats = REPEAT_INFINITE;
                rdpq_sprite_upload(TILE0, masonry_, &repeat);
            }
            t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_DEPTH |
                (textured ? T3D_FLAG_TEXTURED : 0)));
            for (const auto& part : castle_art::parts) {
                if (part.masonry != textured || part.upper != upper_only) continue;
                t3d_vert_load(vertices_ + part.first / 2U, 0, part.count);
                for (std::size_t i = 0; i < part.index_count; i += 3U) {
                    const auto first = part.index_first + i;
                    t3d_tri_draw(castle_art::indices[first], castle_art::indices[first + 1U],
                                 castle_art::indices[first + 2U]);
                }
                t3d_tri_sync();
            }
        }
    };
    draw_subset(false, 255U);
    if (roof_alpha > 0U) draw_subset(true, roof_alpha);
}
}
