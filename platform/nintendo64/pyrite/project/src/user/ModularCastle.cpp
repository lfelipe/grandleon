// SPDX-License-Identifier: MIT
#include "ModularCastle.hpp"
#include "GeneratedSettlement.hpp"
#include <t3d/t3dmath.h>
#include "scene/sceneManager.h"
#include "scene/scene.h"
#include "scene/camera.h"
#include "renderer/renderScale.h"
#include <algorithm>
#include <cmath>

namespace grandleon::nintendo64::pyrite {
namespace {
const auto& first_model = settlement_art::models[settlement_art::model_castle_wall_horizontal];
constexpr auto last_model = settlement_art::models[settlement_art::model_visual_cover];
const auto first_vertex = settlement_art::batches[first_model.first].first;
constexpr auto last_batch = settlement_art::batches[last_model.first + last_model.count - 1U];
const auto vertex_count = last_batch.first + last_batch.count - first_vertex;
}
void ModularCastle::begin() {
    rspq_wait();
    instances_.clear();
}
void ModularCastle::add(std::uint8_t model, std::uint16_t cell,
                      std::int16_t x, std::int16_t y, std::int16_t z, bool roof) {
    instances_.push_back({model, cell, x, y, z, roof});
}
bool ModularCastle::finish() {
    if (instances_.empty()) return true;
    visible_.assign(instances_.size(), 1U);
    if (bounds_.empty() || !vertices_) {
        const int art_fp = dfs_open("/settlement_art.bin");
        if (art_fp < 0) return false;
        const std::size_t indices_base = settlement_art::vertex_count * sizeof(settlement_art::Vertex);
        std::vector<settlement_art::Vertex> castle_verts(vertex_count);
        dfs_seek(art_fp, static_cast<int>(first_vertex * sizeof(settlement_art::Vertex)), SEEK_SET);
        if (dfs_read(castle_verts.data(), sizeof(settlement_art::Vertex), vertex_count, art_fp) !=
            static_cast<int>(vertex_count * sizeof(settlement_art::Vertex))) {
            dfs_close(art_fp);
            return false;
        }
        if (bounds_.empty()) {
            for (unsigned model_id = settlement_art::model_castle_wall_horizontal;
                 model_id <= settlement_art::model_visual_cover; ++model_id) {
                const auto& model = settlement_art::models[model_id];
                float minimum[3] = {32767,32767,32767}, maximum[3] = {-32768,-32768,-32768};
                for (unsigned p = 0; p < model.count; ++p) {
                    const auto& part = settlement_art::batches[model.first+p];
                    for (unsigned v = 0; v < part.count; ++v) {
                        const auto& point = castle_verts[part.first + v - first_vertex];
                        const float at[3] = {float(point.x),float(point.y),float(point.z)};
                        for (unsigned axis = 0; axis < 3; ++axis) {
                            minimum[axis] = std::min(minimum[axis],at[axis]);
                            maximum[axis] = std::max(maximum[axis],at[axis]);
                        }
                    }
                }
                const float x = (maximum[0]-minimum[0])*0.5F;
                const float y = (maximum[1]-minimum[1])*0.5F;
                const float z = (maximum[2]-minimum[2])*0.5F;
                bounds_.push_back({(maximum[0]+minimum[0])*0.5F,
                                   (maximum[1]+minimum[1])*0.5F,
                                   (maximum[2]+minimum[2])*0.5F,
                                   std::sqrt(x*x+y*y+z*z)+1.0F});
            }
        }
        if (!vertices_) {
            vertices_ = static_cast<T3DVertPacked*>(malloc_uncached(
                sizeof(T3DVertPacked) * ((vertex_count + 1U) / 2U)));
            masonry_ = sprite_load("rom:/castle_masonry.sprite");
            if (!vertices_ || !masonry_) { dfs_close(art_fp); return false; }
            std::vector<float> nx(vertex_count, 0.0F), ny(vertex_count, 0.0F), nz(vertex_count, 0.0F);
            std::vector<std::uint8_t> part_idx;
            for (unsigned model_id = settlement_art::model_castle_wall_horizontal;
                 model_id <= settlement_art::model_visual_cover; ++model_id) {
                const auto& model = settlement_art::models[model_id];
                for (unsigned p = 0; p < model.count; ++p) {
                    const auto& part = settlement_art::batches[model.first + p];
                    part_idx.resize(part.index_count);
                    if (part.index_count) {
                        dfs_seek(art_fp, static_cast<int>(indices_base + part.index_first), SEEK_SET);
                        if (dfs_read(part_idx.data(), 1, part.index_count, art_fp) !=
                            static_cast<int>(part.index_count)) {
                            dfs_close(art_fp);
                            return false;
                        }
                    }
                    for (unsigned i = 0; i + 2U < part.index_count; i += 3U) {
                        const unsigned ia = part.first + part_idx[i] - first_vertex;
                        const unsigned ib = part.first + part_idx[i + 1U] - first_vertex;
                        const unsigned ic = part.first + part_idx[i + 2U] - first_vertex;
                        if (ia >= vertex_count || ib >= vertex_count || ic >= vertex_count) continue;
                        const auto& a = castle_verts[ia];
                        const auto& b = castle_verts[ib];
                        const auto& c = castle_verts[ic];
                        const float ux = float(b.x - a.x), uy = float(b.y - a.y), uz = float(b.z - a.z);
                        const float vx = float(c.x - a.x), vy = float(c.y - a.y), vz = float(c.z - a.z);
                        const float cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
                        const float len = std::sqrt(cx * cx + cy * cy + cz * cz);
                        if (len < 0.001F) continue;
                        for (const unsigned idx : {ia, ib, ic}) {
                            nx[idx] += cx / len; ny[idx] += cy / len; nz[idx] += cz / len;
                        }
                    }
                }
            }
            for (unsigned i = 0; i < vertex_count; ++i) {
                const auto& source = castle_verts[i];
                auto* pos = t3d_vertbuffer_get_pos(vertices_, i);
                pos[0] = source.x; pos[1] = source.y; pos[2] = source.z;
                auto* uv = t3d_vertbuffer_get_uv(vertices_, i);
                uv[0] = source.u; uv[1] = source.v;
                *t3d_vertbuffer_get_color(vertices_, i) = source.colour;
                float fx = nx[i], fy = ny[i], fz = nz[i];
                const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
                if (flen > 0.001F) { fx /= flen; fy /= flen; fz /= flen; }
                else { fx = 0.0F; fy = 1.0F; fz = 0.0F; }
                fx *= 0.78F; fy = 0.25F + fy * 0.75F; fz *= 0.78F;
                const float blen = std::max(0.001F, std::sqrt(fx * fx + fy * fy + fz * fz));
                const fm_vec3_t n = {{fx / blen, fy / blen, fz / blen}};
                const auto normal = t3d_vert_pack_normal(&n);
                if (i & 1U) vertices_[i / 2U].normB = normal;
                else vertices_[i / 2U].normA = normal;
            }
            for (unsigned model_id = settlement_art::model_castle_wall_horizontal;
                 model_id <= settlement_art::model_visual_cover; ++model_id) {
                const unsigned slot = model_id - settlement_art::model_castle_wall_horizontal;
                const auto& model = settlement_art::models[model_id];
                for (unsigned pass = 0U; pass < material_count; ++pass) {
                    bool present = false;
                    for (unsigned p = 0; p < model.count; ++p) {
                        if (settlement_art::batches[model.first + p].material == pass) {
                            present = true;
                            break;
                        }
                    }
                    if (!present) continue;
                    rspq_block_begin();
                    for (unsigned p = 0; p < model.count; ++p) {
                        const auto& part = settlement_art::batches[model.first + p];
                        if (part.material != pass) continue;
                        part_idx.resize(part.index_count);
                        if (part.index_count) {
                            dfs_seek(art_fp, static_cast<int>(indices_base + part.index_first), SEEK_SET);
                            dfs_read(part_idx.data(), 1, part.index_count, art_fp);
                        }
                        t3d_vert_load(vertices_ + (part.first - first_vertex) / 2U, 0, part.count);
                        for (unsigned j = 0; j < part.index_count; j += 3U) {
                            t3d_tri_draw(part_idx[j], part_idx[j + 1U], part_idx[j + 2U]);
                        }
                        t3d_tri_sync();
                    }
                    model_blocks_[slot][pass] = rspq_block_end();
                }
            }
        }
        dfs_close(art_fp);
    }
    if (instances_.size() + 1U > matrix_capacity_) {
        rspq_wait();
        if (matrices_) free_uncached(matrices_);
        matrices_ = static_cast<T3DMat4FP*>(malloc_uncached_aligned(
            16, sizeof(T3DMat4FP) * (instances_.size() + 1U)));
        if (!matrices_) { matrix_capacity_ = 0; return false; }
        matrix_capacity_ = instances_.size() + 1U;
    }
    for (unsigned i = 0; i < instances_.size(); ++i) {
        const auto& instance = instances_[i];
        if (instance.model < settlement_art::model_castle_wall_horizontal ||
            instance.model > settlement_art::model_visual_cover) return false;
        t3d_mat4fp_identity(&matrices_[i]);
        const float at[3] = {float(instance.x), float(instance.y), float(instance.z)};
        t3d_mat4fp_set_pos(&matrices_[i], at);
    }
    t3d_mat4fp_identity(&matrices_[instances_.size()]);
    debugf("GRANDLEON_N64_MODULAR_CASTLE instances=%lu template_vertices=%u matrix_bytes=%lu\n",
           static_cast<unsigned long>(instances_.size()), unsigned(vertex_count),
           static_cast<unsigned long>((instances_.size() + 1U) * sizeof(T3DMat4FP)));
    return true;
}
void ModularCastle::draw(const bool* revealed, std::size_t cells) const {
    if (instances_.empty()) return;
    auto* camera = P64::SceneManager::getCurrent().getCamera();
    const float render_scale = P64::Renderer::getRenderScale();
    for (unsigned i = 0; i < instances_.size(); ++i) {
        const auto& instance = instances_[i];
        const auto& bound = bounds_[instance.model-settlement_art::model_castle_wall_horizontal];
        visible_[i] = 1U;
        if (camera && camera->getProjection() == P64::Camera::Projection::ORTHOGRAPHIC) {
            const fm_vec3_t world = {{(instance.x+bound.x)/render_scale,
                                     (instance.y+bound.y)/render_scale,
                                     (instance.z+bound.z)/render_scale}};
            const auto screen = camera->getScreenPos(world);
            const float radius = bound.radius/render_scale*120.0F/camera->orthoSize;
            // An enclosing sphere remains conservative through camera pans,
            // elevation and yaw. No partly visible wall or roof is removed.
            visible_[i] = screen.v[0]+radius >= 0 && screen.v[0]-radius <= 320 &&
                          screen.v[1]+radius >= 0 && screen.v[1]-radius <= 240;
        }
    }
    // Pyrite has already reserved the model slot above the view matrix.
    const std::array<sprite_t*, material_count> swatches{masonry_, wood_, detail_, detail_, nullptr};
    for (unsigned pass = 0U; pass < material_count; ++pass) {
        const bool emissive = (pass == 4U);
        auto* swatch = emissive ? nullptr : swatches[pass];
        const bool textured = swatch != nullptr;
        rdpq_mode_begin();
            rdpq_mode_zbuf(true, true);
            rdpq_mode_antialias(AA_REDUCED);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_combiner(textured ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_SQUARE);
            rdpq_mode_blender(0);
            rdpq_mode_alphacompare(0);
            rdpq_mode_fog(RDPQ_FOG_STANDARD);
        rdpq_mode_end();
        if (textured) {
            rdpq_texparms_t repeat{};
            repeat.s.repeats = REPEAT_INFINITE; repeat.t.repeats = REPEAT_INFINITE;
            if (swatch->width >= 64) repeat.s.scale_log = -1;
            if (swatch->height >= 64) repeat.t.scale_log = -1;
            rdpq_sprite_upload(TILE0, swatch, &repeat);
        }
        t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED | T3D_FLAG_DEPTH |
            (textured ? T3D_FLAG_TEXTURED : 0) | (emissive ? T3D_FLAG_NO_LIGHT : 0)));
        for (unsigned i = 0; i < instances_.size(); ++i) {
            const auto& instance = instances_[i];
            if (!visible_[i]) continue;
            if (instance.roof && instance.cell < cells && revealed[instance.cell]) continue;
            const unsigned slot = instance.model - settlement_art::model_castle_wall_horizontal;
            auto* block = model_blocks_[slot][pass];
            if (!block) continue;
            t3d_matrix_set(&matrices_[i], true);
            rspq_block_run(block);
        }
    }
    // Restore world-space drawing for units, trees and overlays in this hook.
    t3d_matrix_set(&matrices_[instances_.size()], true);
}
}
