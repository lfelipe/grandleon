// SPDX-License-Identifier: MIT
#include "SettlementScenery.hpp"
#include "GeneratedSettlement.hpp"
#include <limits>
#include <array>
#include <algorithm>
#include <cmath>

namespace grandleon::nintendo64::pyrite {
void SettlementScenery::begin() {
    if (!templates_.empty() || !vertex_pages_.empty() || indices_) rspq_wait();
    for (auto& tmpl : templates_) {
        for (auto& block : tmpl.commands) {
            if (block) rspq_block_free(block);
            block = nullptr;
        }
    }
    templates_.clear();
    for (unsigned p = 0U; p < kMaterialCount; ++p) has_pass_[p] = false;
    if (indices_) free_uncached(indices_);
    indices_ = nullptr;
    for (auto* page : vertex_pages_) free_uncached(page);
    vertex_pages_.clear();
    instances_.clear();
}

void SettlementScenery::add(std::uint8_t model, std::int16_t x, std::int16_t y, std::int16_t z) {
    instances_.push_back({model, 0U, x, y, z, {0, 0, 0}, {0, 0, 0}});
}

bool SettlementScenery::finish() {
    if (instances_.empty()) return true;
    constexpr std::size_t vertices_per_page = 512U;
    static_assert(T3D_VERTEX_CACHE_SIZE <= vertices_per_page);

    // Map each distinct model used on this stage to one shared template slot.
    constexpr std::uint8_t kAbsentSlot = 0xFFU;
    std::array<std::uint8_t, settlement_art::models.size()> model_to_slot{};
    model_to_slot.fill(kAbsentSlot);
    for (auto& instance : instances_) {
        if (instance.model >= settlement_art::models.size()) return false;
        if (model_to_slot[instance.model] == kAbsentSlot) {
            model_to_slot[instance.model] = static_cast<std::uint8_t>(templates_.size());
            templates_.push_back({instance.model, {32767, 32767, 32767}, {-32768, -32768, -32768}, {}});
        }
        instance.template_slot = model_to_slot[instance.model];
    }

    struct TemplateBatch {
        std::uint16_t source, page, first, index_word;
        std::uint8_t slot;
    };
    std::vector<TemplateBatch> batches;
    std::size_t required = 0;
    std::size_t page_vertices = 0;
    const auto allocate_page = [&] {
        const auto bytes = sizeof(T3DVertPacked) * (page_vertices / 2U);
        auto* page = static_cast<T3DVertPacked*>(malloc_uncached(bytes));
        if (!page) {
            debugf("GRANDLEON_N64_SETTLEMENT_MEMORY vertices page=%lu bytes=%lu\n",
                   static_cast<unsigned long>(vertex_pages_.size()), static_cast<unsigned long>(bytes));
            return false;
        }
        vertex_pages_.push_back(page);
        page_vertices = 0;
        return true;
    };

    for (std::size_t s = 0; s < templates_.size(); ++s) {
        const auto& model = settlement_art::models[templates_[s].model];
        for (std::size_t p = 0; p < model.count; ++p) {
            const auto source = model.first + p;
            const auto count = settlement_art::batches[source].count;
            if (!count || (count & 1U) || count > T3D_VERTEX_CACHE_SIZE) return false;
            required += count;
            if (required > std::numeric_limits<std::uint16_t>::max()) return false;
            if (page_vertices + count > vertices_per_page && !allocate_page()) return false;
            batches.push_back({static_cast<std::uint16_t>(source),
                               static_cast<std::uint16_t>(vertex_pages_.size()),
                               static_cast<std::uint16_t>(page_vertices), 0,
                               static_cast<std::uint8_t>(s)});
            page_vertices += count;
        }
    }
    if (page_vertices && !allocate_page()) return false;
    if (required && !masonry_) masonry_ = sprite_load("rom:/castle_masonry.sprite");
    if (required && !masonry_) return false;
    materials_[0] = masonry_;

    const int art_fp = required ? dfs_open("/settlement_art.bin") : -1;
    if (required && art_fp < 0) return false;
    const std::size_t indices_base = settlement_art::vertex_count * sizeof(settlement_art::Vertex);
    std::array<settlement_art::Vertex, T3D_VERTEX_CACHE_SIZE> src_verts{};
    std::vector<std::uint8_t> src_idx;
    std::array<float, T3D_VERTEX_CACHE_SIZE> pnx{}, pny{}, pnz{};

    for (auto& batch : batches) {
        auto& tmpl = templates_[batch.slot];
        const auto& part = settlement_art::batches[batch.source];
        auto* vertices = vertex_pages_[batch.page] + batch.first / 2U;
        const std::size_t vcount = std::min<std::size_t>(part.count, T3D_VERTEX_CACHE_SIZE);
        dfs_seek(art_fp, static_cast<int>(part.first * sizeof(settlement_art::Vertex)), SEEK_SET);
        if (dfs_read(src_verts.data(), sizeof(settlement_art::Vertex), vcount, art_fp) !=
            static_cast<int>(vcount * sizeof(settlement_art::Vertex))) {
            dfs_close(art_fp);
            return false;
        }
        src_idx.resize(part.index_count);
        if (part.index_count) {
            dfs_seek(art_fp, static_cast<int>(indices_base + part.index_first), SEEK_SET);
            if (dfs_read(src_idx.data(), 1, part.index_count, art_fp) !=
                static_cast<int>(part.index_count)) {
                dfs_close(art_fp);
                return false;
            }
        }
        for (std::size_t i = 0; i < vcount; ++i) { pnx[i] = pny[i] = pnz[i] = 0.0F; }
        for (std::size_t i = 0; i + 2U < part.index_count; i += 3U) {
            const auto ia = src_idx[i];
            const auto ib = src_idx[i + 1U];
            const auto ic = src_idx[i + 2U];
            if (ia >= vcount || ib >= vcount || ic >= vcount) continue;
            const auto& a = src_verts[ia];
            const auto& b = src_verts[ib];
            const auto& c = src_verts[ic];
            const float ux = static_cast<float>(b.x - a.x), uy = static_cast<float>(b.y - a.y), uz = static_cast<float>(b.z - a.z);
            const float vx = static_cast<float>(c.x - a.x), vy = static_cast<float>(c.y - a.y), vz = static_cast<float>(c.z - a.z);
            const float cx = uy * vz - uz * vy, cy = uz * vx - ux * vz, cz = ux * vy - uy * vx;
            const float len = std::sqrt(cx * cx + cy * cy + cz * cz);
            if (len < 0.001F) continue;
            for (const auto idx : {ia, ib, ic}) {
                pnx[idx] += cx / len; pny[idx] += cy / len; pnz[idx] += cz / len;
            }
        }
        for (std::size_t i = 0; i < part.count; ++i) {
            const auto& source = src_verts[i];
            auto* pos = t3d_vertbuffer_get_pos(vertices, static_cast<int>(i));
            pos[0] = source.x; pos[1] = source.y; pos[2] = source.z;
            for (int axis = 0; axis < 3; ++axis) {
                if (pos[axis] < tmpl.min[axis]) tmpl.min[axis] = pos[axis];
                if (pos[axis] > tmpl.max[axis]) tmpl.max[axis] = pos[axis];
            }
            auto* uv = t3d_vertbuffer_get_uv(vertices, static_cast<int>(i));
            uv[0] = source.u; uv[1] = source.v;
            *t3d_vertbuffer_get_color(vertices, static_cast<int>(i)) = source.colour;
            float fx = i < vcount ? pnx[i] : 0.0F;
            float fy = i < vcount ? pny[i] : 1.0F;
            float fz = i < vcount ? pnz[i] : 0.0F;
            const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
            if (flen > 0.001F) { fx /= flen; fy /= flen; fz /= flen; }
            else { fx = 0.0F; fy = 1.0F; fz = 0.0F; }
            fx *= 0.78F; fy = 0.25F + fy * 0.75F; fz *= 0.78F;
            const float blen = std::max(0.001F, std::sqrt(fx * fx + fy * fy + fz * fz));
            const fm_vec3_t n = {{fx / blen, fy / blen, fz / blen}};
            const auto normal = t3d_vert_pack_normal(&n);
            auto& packed = vertices[i / 2U];
            if (i & 1U) packed.normB = normal; else packed.normA = normal;
        }
    }

    constexpr auto absent = std::numeric_limits<std::uint16_t>::max();
    std::array<std::uint16_t, settlement_art::batches.size()> offsets{};
    offsets.fill(absent);
    std::size_t words = 0;
    for (auto& batch : batches) {
        const auto& part = settlement_art::batches[batch.source];
        const std::size_t padded_words = (part.index_count + 3U) & ~std::size_t{3};
        if (part.count > T3D_VERTEX_CACHE_SIZE || part.index_count % 3U ||
            padded_words * 2U > (T3D_VERTEX_CACHE_SIZE - part.count) * 36U) {
            if (art_fp >= 0) dfs_close(art_fp);
            return false;
        }
        if (offsets[batch.source] == absent) {
            if (words + padded_words >= absent) {
                if (art_fp >= 0) dfs_close(art_fp);
                return false;
            }
            offsets[batch.source] = static_cast<std::uint16_t>(words);
            words += padded_words;
        }
        batch.index_word = offsets[batch.source];
    }
    if (words) {
        indices_ = static_cast<std::int16_t*>(malloc_uncached_aligned(16, words * 2U));
        if (!indices_) {
            if (art_fp >= 0) dfs_close(art_fp);
            debugf("GRANDLEON_N64_SETTLEMENT_MEMORY indices bytes=%lu\n",
                   static_cast<unsigned long>(words * 2U));
            return false;
        }
        for (std::size_t word = 0; word < words; ++word) indices_[word] = 0;
        for (std::size_t source = 0; source < offsets.size(); ++source) {
            if (offsets[source] == absent) continue;
            const auto& part = settlement_art::batches[source];
            auto* target = indices_ + offsets[source];
            src_idx.resize(part.index_count);
            if (part.index_count) {
                dfs_seek(art_fp, static_cast<int>(indices_base + part.index_first), SEEK_SET);
                if (dfs_read(src_idx.data(), 1, part.index_count, art_fp) !=
                    static_cast<int>(part.index_count)) {
                    dfs_close(art_fp);
                    return false;
                }
            }
            for (unsigned i = 0; i < part.index_count; ++i) {
                const auto index = src_idx[i];
                if (index >= part.count) { dfs_close(art_fp); return false; }
                target[i] = static_cast<std::int16_t>(index | (i && i % 3U == 0U ? 0x8000U : 0U));
            }
            if (part.index_count) t3d_indexbuffer_convert(target, part.index_count);
        }
    }
    if (art_fp >= 0) dfs_close(art_fp);

    // Record one compact RSP display block per (unique template, material pass).
    for (std::size_t s = 0; s < templates_.size(); ++s) {
        for (unsigned pass = 0U; pass < kMaterialCount; ++pass) {
            bool present = false;
            for (const auto& batch : batches) {
                if (batch.slot == s && settlement_art::batches[batch.source].material == pass) {
                    present = true;
                    break;
                }
            }
            if (!present) continue;
            has_pass_[pass] = true;
            rspq_block_begin();
            for (const auto& batch : batches) {
                if (batch.slot != s) continue;
                const auto& part = settlement_art::batches[batch.source];
                if (part.material != pass) continue;
                t3d_vert_load(vertex_pages_[batch.page] + batch.first / 2U, 0, part.count);
                if (part.index_count)
                    t3d_tri_draw_strip_and_sync(indices_ + batch.index_word, part.index_count);
                else t3d_tri_sync();
            }
            templates_[s].commands[pass] = rspq_block_end();
            if (!templates_[s].commands[pass]) return false;
        }
    }

    // Build per-instance translation matrices + world-space AABBs (+ trailing identity).
    if (instances_.size() + 1U > matrix_capacity_) {
        rspq_wait();
        if (matrices_) free_uncached(matrices_);
        matrices_ = static_cast<T3DMat4FP*>(malloc_uncached_aligned(
            16, sizeof(T3DMat4FP) * (instances_.size() + 1U)));
        if (!matrices_) { matrix_capacity_ = 0U; return false; }
        matrix_capacity_ = instances_.size() + 1U;
    }
    for (std::size_t i = 0; i < instances_.size(); ++i) {
        auto& inst = instances_[i];
        const auto& tmpl = templates_[inst.template_slot];
        inst.min[0] = static_cast<std::int16_t>(inst.x + tmpl.min[0]);
        inst.min[1] = static_cast<std::int16_t>(inst.y + tmpl.min[1]);
        inst.min[2] = static_cast<std::int16_t>(inst.z + tmpl.min[2]);
        inst.max[0] = static_cast<std::int16_t>(inst.x + tmpl.max[0]);
        inst.max[1] = static_cast<std::int16_t>(inst.y + tmpl.max[1]);
        inst.max[2] = static_cast<std::int16_t>(inst.z + tmpl.max[2]);
        t3d_mat4fp_identity(&matrices_[i]);
        const float at[3] = {static_cast<float>(inst.x), static_cast<float>(inst.y), static_cast<float>(inst.z)};
        t3d_mat4fp_set_pos(&matrices_[i], at);
    }
    t3d_mat4fp_identity(&matrices_[instances_.size()]);
    if (required) {
        debugf("GRANDLEON_N64_SETTLEMENT_BUFFER pages=%lu vertex_bytes=%lu index_bytes=%lu instances=%lu templates=%lu\n",
               static_cast<unsigned long>(vertex_pages_.size()),
               static_cast<unsigned long>(sizeof(T3DVertPacked) * (required / 2U)),
               static_cast<unsigned long>(words * 2U),
               static_cast<unsigned long>(instances_.size()),
               static_cast<unsigned long>(templates_.size()));
    }
    return true;
}

void SettlementScenery::draw() const {
    if (instances_.empty() || !matrices_) return;
    const auto& frustum = t3d_viewport_get()->viewFrustum;
    for (unsigned pass = 0U; pass < kMaterialCount; ++pass) {
        if (!has_pass_[pass]) continue;
        const bool emissive = (pass == 4U);
        sprite_t* swatch = emissive ? nullptr : (materials_[pass] ? materials_[pass] : masonry_);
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
        t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
            T3D_FLAG_SHADED | T3D_FLAG_DEPTH | (textured ? T3D_FLAG_TEXTURED : 0) | (emissive ? T3D_FLAG_NO_LIGHT : 0)));
        for (std::size_t i = 0; i < instances_.size(); ++i) {
            const auto& inst = instances_[i];
            auto* block = templates_[inst.template_slot].commands[pass];
            if (!block) continue;
            if (instances_.size() > 2U && !t3d_frustum_vs_aabb_s16(&frustum, inst.min, inst.max)) continue;
            t3d_matrix_set(&matrices_[i], true);
            rspq_block_run(block);
        }
    }
    t3d_matrix_set(&matrices_[instances_.size()], true);
}
}
