// SPDX-License-Identifier: MIT
#include "SettlementScenery.hpp"
#include "GeneratedSettlement.hpp"
#include <limits>
#include <array>
#include <algorithm>
#include <cmath>

namespace grandleon::nintendo64::pyrite {
void SettlementScenery::begin() {
    // Recorded draws read the world-space vertex and index arenas. Retire
    // them before either arena or the instance list is changed for a new map.
    if (!groups_.empty() || !vertex_pages_.empty() || indices_) rspq_wait();
    for (auto& group : groups_) {
        for (auto& block : group.commands) {
            if (block) rspq_block_free(block);
            block = nullptr;
        }
    }
    groups_.clear();
    for (unsigned p = 0U; p < kMaterialCount; ++p) has_pass_[p] = false;
    if (indices_) free_uncached(indices_);
    indices_ = nullptr;
    for (auto* page : vertex_pages_) free_uncached(page);
    vertex_pages_.clear();
    instances_.clear();
    batches_.clear();
}
void SettlementScenery::add(std::uint8_t model, std::int16_t x, std::int16_t y, std::int16_t z) {
    instances_.push_back({model,x,y,z});
}
bool SettlementScenery::finish() {
    // Each draw transfers one complete source batch, so it only needs that
    // batch to be contiguous. Pack consecutive batches in small allocations
    // that can fit between earlier boards' live heap blocks.
    constexpr std::size_t vertices_per_page = 512U;
    static_assert(T3D_VERTEX_CACHE_SIZE <= vertices_per_page);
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
    for (const auto& instance : instances_) {
        if (instance.model >= settlement_art::models.size()) return false;
        const auto& model = settlement_art::models[instance.model];
        for (std::size_t p = 0; p < model.count; ++p) {
            const auto source = model.first + p;
            const auto count = settlement_art::batches[source].count;
            // The generated batches hold whole Tiny3D packed vertex pairs.
            if (!count || (count & 1U) || count > T3D_VERTEX_CACHE_SIZE) return false;
            required += count;
            if (required > std::numeric_limits<std::uint16_t>::max()) return false;
            if (page_vertices + count > vertices_per_page && !allocate_page()) return false;
            batches_.push_back({static_cast<std::uint16_t>(source),
                                static_cast<std::uint16_t>(vertex_pages_.size()),
                                static_cast<std::uint16_t>(page_vertices), 0,
                                {32767, 32767, 32767}, {-32768, -32768, -32768}});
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
    std::size_t next = 0;
    std::array<float, T3D_VERTEX_CACHE_SIZE> pnx{}, pny{}, pnz{};
    for (const auto& instance : instances_) {
        const auto& model = settlement_art::models[instance.model];
        for (std::size_t p=0; p<model.count; ++p) {
            auto& batch = batches_[next++];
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
            for (std::size_t i=0; i<part.count; ++i) {
                const auto& source = src_verts[i];
                auto* pos = t3d_vertbuffer_get_pos(vertices, static_cast<int>(i));
                pos[0]=instance.x+source.x; pos[1]=instance.y+source.y; pos[2]=instance.z+source.z;
                for (int axis = 0; axis < 3; ++axis) {
                    if (pos[axis] < batch.min[axis]) batch.min[axis] = pos[axis];
                    if (pos[axis] > batch.max[axis]) batch.max[axis] = pos[axis];
                }
                auto* uv = t3d_vertbuffer_get_uv(vertices, static_cast<int>(i));
                uv[0]=source.u; uv[1]=source.v;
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
    }
    // Keep one encoded index list per used source part, sharing it between
    // repeated instances. Restart each triangle to retain its original order
    // and winding, rather than optimizing or simplifying the source mesh.
    constexpr auto absent = std::numeric_limits<std::uint16_t>::max();
    std::array<std::uint16_t, settlement_art::batches.size()> offsets{};
    offsets.fill(absent);
    std::size_t words = 0;
    for (auto& batch : batches_) {
        const auto& part = settlement_art::batches[batch.source];
        const std::size_t padded_words = (part.index_count + 3U) & ~std::size_t{3};
        // The pinned Tiny3D stores a transformed vertex in 36 DMEM bytes.
        // Index DMA shares the unoccupied end of that vertex cache.
        if (part.count > T3D_VERTEX_CACHE_SIZE || part.index_count % 3U ||
            padded_words * 2U > (T3D_VERTEX_CACHE_SIZE - part.count) * 36U)
            return false;
        if (offsets[batch.source] == absent) {
            if (words + padded_words >= absent) return false;
            offsets[batch.source] = static_cast<std::uint16_t>(words);
            words += padded_words;
        }
        batch.index_word = offsets[batch.source];
    }
    if (words) {
        indices_ = static_cast<std::int16_t*>(malloc_uncached_aligned(16, words * 2U));
        if (!indices_) {
            debugf("GRANDLEON_N64_SETTLEMENT_MEMORY indices bytes=%lu\n",
                   static_cast<unsigned long>(words * 2U));
            return false;
        }
        // Padding is initialized as well as the actual indices because the
        // RSP's final DMA read is aligned to eight bytes.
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
    if (required) {
        debugf("GRANDLEON_N64_SETTLEMENT_BUFFER pages=%lu vertex_bytes=%lu index_bytes=%lu\n",
               static_cast<unsigned long>(vertex_pages_.size()),
               static_cast<unsigned long>(sizeof(T3DVertPacked) * (required / 2U)),
               static_cast<unsigned long>(words * 2U));
    }
    // Partition settlement batches into up to 4 spatial quadrants for cheap
    // frustum culling on large scrolling maps while keeping rspq_block speed.
    if (!batches_.empty()) {
        std::int16_t all_min_x = 32767, all_max_x = -32768;
        std::int16_t all_min_z = 32767, all_max_z = -32768;
        for (const auto& batch : batches_) {
            all_min_x = std::min(all_min_x, batch.min[0]);
            all_max_x = std::max(all_max_x, batch.max[0]);
            all_min_z = std::min(all_min_z, batch.min[2]);
            all_max_z = std::max(all_max_z, batch.max[2]);
        }
        const int mid_x = (static_cast<int>(all_min_x) + static_cast<int>(all_max_x)) / 2;
        const int mid_z = (static_cast<int>(all_min_z) + static_cast<int>(all_max_z)) / 2;
        const bool split = batches_.size() >= 8U;
        const unsigned bucket_count = split ? 4U : 1U;
        for (unsigned bucket = 0U; bucket < bucket_count; ++bucket) {
            SpatialGroup group{{32767, 32767, 32767}, {-32768, -32768, -32768}, {}};
            bool any_in_bucket = false;
            for (const auto& batch : batches_) {
                const int cx = (static_cast<int>(batch.min[0]) + static_cast<int>(batch.max[0])) / 2;
                const int cz = (static_cast<int>(batch.min[2]) + static_cast<int>(batch.max[2])) / 2;
                const unsigned b = split ? ((cx >= mid_x ? 1U : 0U) | (cz >= mid_z ? 2U : 0U)) : 0U;
                if (b != bucket) continue;
                any_in_bucket = true;
                for (int axis = 0; axis < 3; ++axis) {
                    group.min[axis] = std::min(group.min[axis], batch.min[axis]);
                    group.max[axis] = std::max(group.max[axis], batch.max[axis]);
                }
            }
            if (!any_in_bucket) continue;
            for (unsigned pass = 0U; pass < kMaterialCount; ++pass) {
                bool present = false;
                for (const auto& batch : batches_) {
                    const int cx = (static_cast<int>(batch.min[0]) + static_cast<int>(batch.max[0])) / 2;
                    const int cz = (static_cast<int>(batch.min[2]) + static_cast<int>(batch.max[2])) / 2;
                    const unsigned b = split ? ((cx >= mid_x ? 1U : 0U) | (cz >= mid_z ? 2U : 0U)) : 0U;
                    if (b == bucket && settlement_art::batches[batch.source].material == pass) {
                        present = true;
                        break;
                    }
                }
                if (!present) continue;
                has_pass_[pass] = true;
                rspq_block_begin();
                for (const auto& batch : batches_) {
                    const int cx = (static_cast<int>(batch.min[0]) + static_cast<int>(batch.max[0])) / 2;
                    const int cz = (static_cast<int>(batch.min[2]) + static_cast<int>(batch.max[2])) / 2;
                    const unsigned b = split ? ((cx >= mid_x ? 1U : 0U) | (cz >= mid_z ? 2U : 0U)) : 0U;
                    if (b != bucket) continue;
                    const auto& part = settlement_art::batches[batch.source];
                    if (part.material != pass) continue;
                    t3d_vert_load(vertex_pages_[batch.page] + batch.first / 2U, 0, part.count);
                    if (part.index_count)
                        t3d_tri_draw_strip_and_sync(indices_ + batch.index_word, part.index_count);
                    else t3d_tri_sync();
                }
                group.commands[pass] = rspq_block_end();
                if (!group.commands[pass]) return false;
            }
            groups_.push_back(group);
        }
    }
    return true;
}
void SettlementScenery::draw() const {
    if (groups_.empty()) return;
    const auto& frustum = t3d_viewport_get()->viewFrustum;
    for (unsigned pass = 0U; pass < kMaterialCount; ++pass) {
        if (!has_pass_[pass]) continue;
        const bool emissive = (pass == 4U);
        sprite_t* swatch = emissive ? nullptr : (materials_[pass] ? materials_[pass] : masonry_);
        const bool textured = swatch != nullptr;
        rdpq_mode_begin();
            rdpq_mode_zbuf(true,true);
            rdpq_mode_antialias(AA_REDUCED);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_combiner(textured ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_NONE);
            rdpq_mode_blender(0);
            rdpq_mode_alphacompare(0);
            rdpq_mode_fog(RDPQ_FOG_STANDARD);
        rdpq_mode_end();
        if (textured) {
            rdpq_texparms_t repeat{};
            repeat.s.repeats=REPEAT_INFINITE; repeat.t.repeats=REPEAT_INFINITE;
            if (swatch->width >= 64) repeat.s.scale_log = -1;
            if (swatch->height >= 64) repeat.t.scale_log = -1;
            rdpq_sprite_upload(TILE0, swatch, &repeat);
        }
        t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
            T3D_FLAG_SHADED | T3D_FLAG_DEPTH | (textured ? T3D_FLAG_TEXTURED : 0) | (emissive ? T3D_FLAG_NO_LIGHT : 0)));
        for (const auto& group : groups_) {
            if (!group.commands[pass]) continue;
            if (groups_.size() > 1U && !t3d_frustum_vs_aabb_s16(&frustum, group.min, group.max)) continue;
            rspq_block_run(group.commands[pass]);
        }
    }
}
}
