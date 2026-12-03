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
    if (commands_[0] || commands_[1] || !vertex_pages_.empty() || indices_) rspq_wait();
    for (auto& block : commands_) {
        if (block) rspq_block_free(block);
        block = nullptr;
    }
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
                                static_cast<std::uint16_t>(page_vertices), 0});
            page_vertices += count;
        }
    }
    if (page_vertices && !allocate_page()) return false;
    if (required && !masonry_) masonry_ = sprite_load("rom:/castle_masonry.sprite");
    if (required && !masonry_) return false;
    std::size_t next = 0;
    std::array<float, T3D_VERTEX_CACHE_SIZE> pnx{}, pny{}, pnz{};
    for (const auto& instance : instances_) {
        const auto& model = settlement_art::models[instance.model];
        for (std::size_t p=0; p<model.count; ++p) {
            const auto& batch = batches_[next++];
            const auto& part = settlement_art::batches[batch.source];
            auto* vertices = vertex_pages_[batch.page] + batch.first / 2U;
            const std::size_t vcount = std::min<std::size_t>(part.count, T3D_VERTEX_CACHE_SIZE);
            for (std::size_t i = 0; i < vcount; ++i) { pnx[i] = pny[i] = pnz[i] = 0.0F; }
            for (std::size_t i = 0; i + 2U < part.index_count; i += 3U) {
                const auto ia = settlement_art::indices[part.index_first + i];
                const auto ib = settlement_art::indices[part.index_first + i + 1U];
                const auto ic = settlement_art::indices[part.index_first + i + 2U];
                if (ia >= vcount || ib >= vcount || ic >= vcount) continue;
                const auto& a = settlement_art::vertices[part.first + ia];
                const auto& b = settlement_art::vertices[part.first + ib];
                const auto& c = settlement_art::vertices[part.first + ic];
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
                const auto& source = settlement_art::vertices[part.first+i];
                auto* pos = t3d_vertbuffer_get_pos(vertices, static_cast<int>(i));
                pos[0]=instance.x+source.x; pos[1]=instance.y+source.y; pos[2]=instance.z+source.z;
                auto* uv = t3d_vertbuffer_get_uv(vertices, static_cast<int>(i));
                uv[0]=source.u; uv[1]=source.v;
                *t3d_vertbuffer_get_color(vertices, static_cast<int>(i)) = source.colour;
                float fx = i < vcount ? pnx[i] : 0.0F;
                float fy = i < vcount ? pny[i] : 1.0F;
                float fz = i < vcount ? pnz[i] : 0.0F;
                const float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
                if (flen > 0.001F) { fx /= flen; fy /= flen; fz /= flen; }
                else { fx = 0.0F; fy = 1.0F; fz = 0.0F; }
                fx *= 0.40F; fy = 0.60F + fy * 0.40F; fz *= 0.40F;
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
            for (unsigned i = 0; i < part.index_count; ++i) {
                const auto index = settlement_art::indices[part.index_first + i];
                if (index >= part.count) return false;
                target[i] = static_cast<std::int16_t>(index | (i && i % 3U == 0U ? 0x8000U : 0U));
            }
            if (part.index_count) t3d_indexbuffer_convert(target, part.index_count);
        }
    }
    if (required) {
        debugf("GRANDLEON_N64_SETTLEMENT_BUFFER pages=%lu vertex_bytes=%lu index_bytes=%lu\n",
               static_cast<unsigned long>(vertex_pages_.size()),
               static_cast<unsigned long>(sizeof(T3DVertPacked) * (required / 2U)),
               static_cast<unsigned long>(words * 2U));
    }
    for (unsigned pass = 0; pass < 2U; ++pass) {
        const bool textured = pass == 0U;
        const bool present = std::any_of(batches_.begin(), batches_.end(), [&](const auto& batch) {
            return settlement_art::batches[batch.source].masonry == textured;
        });
        if (!present) continue;
        rspq_block_begin();
        for (const auto& batch : batches_) {
            const auto& part = settlement_art::batches[batch.source];
            if (part.masonry != textured) continue;
            t3d_vert_load(vertex_pages_[batch.page] + batch.first / 2U, 0, part.count);
            if (part.index_count)
                t3d_tri_draw_strip_and_sync(indices_ + batch.index_word, part.index_count);
            else t3d_tri_sync();
        }
        commands_[pass] = rspq_block_end();
        if (!commands_[pass]) return false;
    }
    return true;
}
void SettlementScenery::draw() const {
    if (batches_.empty()) return;
    for (const bool textured : {true,false}) {
        // There is no material consumer when the textured command block is
        // absent. The final untextured pass still establishes the same state.
        if (textured && !commands_[0]) continue;
        rdpq_mode_begin();
            rdpq_mode_zbuf(true,true);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_combiner(textured ? RDPQ_COMBINER_TEX_SHADE : RDPQ_COMBINER_SHADE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_blender(0);
            rdpq_mode_alphacompare(0);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        if (textured) {
            rdpq_texparms_t repeat{};
            repeat.s.repeats=REPEAT_INFINITE; repeat.t.repeats=REPEAT_INFINITE;
            rdpq_sprite_upload(TILE0,masonry_,&repeat);
        }
        t3d_state_set_drawflags(static_cast<T3DDrawFlags>(T3D_FLAG_SHADED|T3D_FLAG_DEPTH|(textured ? T3D_FLAG_TEXTURED : 0)));
        if (commands_[textured ? 0U : 1U]) rspq_block_run(commands_[textured ? 0U : 1U]);
    }
}
}
