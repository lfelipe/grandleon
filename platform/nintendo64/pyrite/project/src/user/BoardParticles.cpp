// SPDX-License-Identifier: MIT
#include "BoardParticles.hpp"

#include <grandleon/view/ambient_motion.hpp>

#include <algorithm>
#include <cmath>

namespace grandleon::nintendo64::pyrite {
namespace {

constexpr std::size_t kVerticesPerParticle = 4U;
constexpr std::size_t kParticlesPerBatch = 16U;

std::uint32_t hash_u32(std::uint32_t v) {
    v ^= v >> 16U;
    v *= 0x85EBCA6BU;
    v ^= v >> 13U;
    v *= 0xC2B2AE35U;
    v ^= v >> 16U;
    return v;
}

std::uint32_t pack_rgba(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a) {
    return (static_cast<std::uint32_t>(r) << 24U) |
           (static_cast<std::uint32_t>(g) << 16U) |
           (static_cast<std::uint32_t>(b) << 8U) |
           static_cast<std::uint32_t>(a);
}

void set_vert(T3DVertPacked* buffer, std::size_t idx,
              std::int16_t x, std::int16_t y, std::int16_t z,
              std::int16_t u, std::int16_t v, std::uint32_t rgba) {
    auto* pos = t3d_vertbuffer_get_pos(buffer, static_cast<int>(idx));
    pos[0] = x;
    pos[1] = y;
    pos[2] = z;
    auto* uv = t3d_vertbuffer_get_uv(buffer, static_cast<int>(idx));
    uv[0] = u;
    uv[1] = v;
    *t3d_vertbuffer_get_color(buffer, static_cast<int>(idx)) = rgba;
}

}  // namespace

bool BoardParticles::open(sprite_t* particle_atlas) {
    texture_ = particle_atlas;
    if (!vertices_) {
        vertices_ = static_cast<T3DVertPacked*>(malloc_uncached(
            sizeof(T3DVertPacked) * ((dense_ ? kDenseCapacity : capacity) * kVerticesPerParticle / 2U)
        ));
    }
    active_count_ = 0U;
    return vertices_ != nullptr && texture_ != nullptr;
}

void BoardParticles::configure_ambient(int min_x, int max_x, int min_z, int max_z, AmbientStyle style) {
    min_x_ = min_x;
    max_x_ = std::max(min_x + 32, max_x);
    min_z_ = min_z;
    max_z_ = std::max(min_z + 32, max_z);
    style_ = style;
    fire_emitter_count_ = 0U;
    water_emitter_count_ = 0U;
    smoke_emitter_count_ = 0U;
}

void BoardParticles::clear_effects() {
    for (auto& b : bursts_) b.life = 0U;
    for (auto& pr : projectiles_) pr.active = false;
    next_burst_ = 0U;
    active_count_ = 0U;
}

void BoardParticles::add_fire_emitter(std::int16_t x, std::int16_t y, std::int16_t z) {
    if (fire_emitter_count_ < max_emitters) {
        fire_emitters_[fire_emitter_count_++] = {x, y, z};
    }
}

void BoardParticles::add_smoke_emitter(std::int16_t x, std::int16_t y, std::int16_t z) {
    if (smoke_emitter_count_ < max_emitters) smoke_emitters_[smoke_emitter_count_++] = {x, y, z};
}

void BoardParticles::add_water_emitter(std::int16_t x, std::int16_t y, std::int16_t z) {
    if (water_emitter_count_ < max_emitters) {
        water_emitters_[water_emitter_count_++] = {x, y, z};
    }
}

std::uint32_t BoardParticles::next_rand() {
    rng_ = rng_ * 1664525U + 1013904223U;
    return rng_;
}

void BoardParticles::spawn_dust(std::int16_t x, std::int16_t y, std::int16_t z) {
    for (int i = 0; i < 3; ++i) {
        auto& p = bursts_[next_burst_++ % kBurstCapacity];
        const std::uint32_t r = next_rand();
        p.x = static_cast<float>(x) + static_cast<float>(static_cast<int>(r % 13U) - 6);
        p.y = static_cast<float>(y + 4);
        p.z = static_cast<float>(z) + static_cast<float>(static_cast<int>((r >> 8U) % 13U) - 6);
        p.vx = static_cast<float>(static_cast<int>((r >> 16U) % 7U) - 3) * 0.28F;
        p.vy = 0.45F + static_cast<float>((r >> 20U) % 4U) * 0.14F;
        p.vz = static_cast<float>(static_cast<int>((r >> 24U) % 7U) - 3) * 0.28F;
        p.r = 224U;
        p.g = 210U;
        p.b = 180U;
        p.life = p.max_life = 14U;
        p.radius = 8U;
        p.shape = Shape::orb;
    }
}

void BoardParticles::spawn_water_splash(std::int16_t x, std::int16_t y, std::int16_t z) {
    for (int i = 0; i < 4; ++i) {
        auto& p = bursts_[next_burst_++ % kBurstCapacity];
        const std::uint32_t r = next_rand();
        const float angle = static_cast<float>(i) * 1.57F + static_cast<float>(r & 31U) * 0.03F;
        p.x = static_cast<float>(x) + std::cos(angle) * 4.0F;
        p.y = static_cast<float>(y + 4);
        p.z = static_cast<float>(z) + std::sin(angle) * 4.0F;
        p.vx = std::cos(angle) * 0.7F;
        p.vy = 0.85F + static_cast<float>((r >> 8U) % 4U) * 0.16F;
        p.vz = std::sin(angle) * 0.7F;
        p.r = 192U;
        p.g = 242U;
        p.b = 255U;
        p.life = p.max_life = 13U;
        p.radius = 7U;
        p.shape = (i & 1) ? Shape::star : Shape::orb;
    }
}

void BoardParticles::spawn_defeat_embers(std::int16_t x, std::int16_t y, std::int16_t z) {
    for (int i = 0; i < 10; ++i) {
        auto& p = bursts_[next_burst_++ % kBurstCapacity];
        const std::uint32_t r = next_rand();
        const float angle = static_cast<float>(i) * 0.628F;
        p.x = static_cast<float>(x) + std::cos(angle) * 7.0F;
        p.y = static_cast<float>(y + 8 + (i % 4) * 7);
        p.z = static_cast<float>(z) + std::sin(angle) * 7.0F;
        p.vx = std::cos(angle) * 0.45F;
        p.vy = 1.25F + static_cast<float>((r >> 8U) % 5U) * 0.22F;
        p.vz = std::sin(angle) * 0.45F;
        p.r = 255U;
        p.g = static_cast<std::uint8_t>(216U + (i & 1) * 32U);
        p.b = static_cast<std::uint8_t>(142U + (i & 1) * 60U);
        p.life = p.max_life = 22U;
        p.radius = 9U;
        p.shape = (i % 3 == 0) ? Shape::star : Shape::wisp;
        p.additive = true;
    }
}

void BoardParticles::spawn_style_burst(
    std::int16_t x, std::int16_t y, std::int16_t z,
    std::uint8_t cr, std::uint8_t cg, std::uint8_t cb,
    int count, Shape shape, bool rise
) {
    const int n = std::min(16, dense_ ? (count + 4) : count);
    for (int i = 0; i < n; ++i) {
        auto& p = bursts_[next_burst_++ % kBurstCapacity];
        const std::uint32_t rnd = next_rand();
        const float angle = (6.28318F * static_cast<float>(i)) / static_cast<float>(std::max(1, n))
            + static_cast<float>(rnd & 31U) * 0.02F;
        const float speed = rise ? 0.55F : (1.15F + static_cast<float>((rnd >> 6U) % 5U) * 0.25F);
        p.x = static_cast<float>(x);
        p.y = static_cast<float>(y + (rise ? 12 : 18));
        p.z = static_cast<float>(z);
        p.vx = std::cos(angle) * speed;
        p.vy = rise ? (1.25F + static_cast<float>((rnd >> 10U) % 5U) * 0.18F)
                    : (0.85F + static_cast<float>((rnd >> 10U) % 6U) * 0.28F);
        p.vz = std::sin(angle) * speed;
        p.r = cr;
        p.g = cg;
        p.b = cb;
        p.life = p.max_life = rise ? 24U : 20U;
        p.radius = rise ? 9U : 11U;
        p.shape = (i & 1) ? shape : Shape::orb;
        p.additive = true;
    }
}

void BoardParticles::spawn_miss_whoosh(std::int16_t x, std::int16_t y, std::int16_t z) {
    spawn_style_burst(x, y, z, 178U, 218U, 248U, 5, Shape::wisp, false);
}

void BoardParticles::spawn_projectile(
    std::int16_t x0, std::int16_t y0, std::int16_t z0,
    std::int16_t x1, std::int16_t y1, std::int16_t z1,
    bool magic, std::uint8_t frames
) {
    for (auto& pr : projectiles_) {
        if (!pr.active) {
            pr = {
                static_cast<float>(x0), static_cast<float>(y0 + 22), static_cast<float>(z0),
                static_cast<float>(x1), static_cast<float>(y1 + 20), static_cast<float>(z1),
                0U, std::max<std::uint8_t>(4U, frames), magic, true
            };
            return;
        }
    }
    projectiles_[0] = {
        static_cast<float>(x0), static_cast<float>(y0 + 22), static_cast<float>(z0),
        static_cast<float>(x1), static_cast<float>(y1 + 20), static_cast<float>(z1),
        0U, std::max<std::uint8_t>(4U, frames), magic, true
    };
}

void BoardParticles::spawn_burst(std::int16_t x, std::int16_t y, std::int16_t z, bool heal) {
    for (int i = 0; i < 8; ++i) {
        auto& p = bursts_[next_burst_++ % kBurstCapacity];
        const std::uint32_t r = next_rand();
        const float angle = static_cast<float>(i) * 0.7854F + static_cast<float>(r & 31U) * 0.02F;
        const float speed = heal ? 0.55F : (1.15F + static_cast<float>((r >> 6U) % 5U) * 0.24F);
        p.x = static_cast<float>(x);
        p.y = static_cast<float>(y + 18);
        p.z = static_cast<float>(z);
        p.vx = std::cos(angle) * speed;
        p.vy = heal ? (1.15F + static_cast<float>((r >> 10U) % 5U) * 0.18F)
                    : (0.85F + static_cast<float>((r >> 10U) % 6U) * 0.28F);
        p.vz = std::sin(angle) * speed;
        if (heal) {
            p.r = 128U; p.g = 248U; p.b = 200U;
        } else {
            p.r = 255U; p.g = static_cast<std::uint8_t>(188U + (i & 1) * 56U); p.b = 96U;
        }
        p.life = p.max_life = 20U;
        p.radius = heal ? 9U : 11U;
        p.shape = heal ? ((i & 1) ? Shape::star : Shape::orb) : Shape::star;
        p.additive = true;
    }
}

void BoardParticles::push(
    std::int16_t x, std::int16_t y, std::int16_t z, float radius,
    std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
    Shape shape
) {
    if (!vertices_ || active_count_ >= (dense_ ? kDenseCapacity : capacity) || radius < 1.0F || a < 12U) return;
    const std::size_t first = active_count_ * kVerticesPerParticle;
    const float dx_r = rx_ * radius;
    const float dz_r = rz_ * radius;
    const float dx_u = ux_ * radius;
    const float dy_u = uy_ * radius;
    const float dz_u = uz_ * radius;
    const std::uint32_t rgba = pack_rgba(r, g, b, a);
    // Four 32x32 quadrants inside the 64x64 I8 particle atlas (1-texel inner inset).
    const int qx = (static_cast<int>(shape) & 1) * 32;
    const int qy = ((static_cast<int>(shape) >> 1) & 1) * 32;
    const auto u0 = static_cast<std::int16_t>((qx + 1) << 5);
    const auto u1 = static_cast<std::int16_t>((qx + 30) << 5);
    const auto v0 = static_cast<std::int16_t>((qy + 1) << 5);
    const auto v1 = static_cast<std::int16_t>((qy + 30) << 5);
    set_vert(vertices_, first + 0U,
             static_cast<std::int16_t>(std::round(x - dx_r - dx_u)),
             static_cast<std::int16_t>(std::round(y - dy_u)),
             static_cast<std::int16_t>(std::round(z - dz_r - dz_u)), u0, v1, rgba);
    set_vert(vertices_, first + 1U,
             static_cast<std::int16_t>(std::round(x + dx_r - dx_u)),
             static_cast<std::int16_t>(std::round(y - dy_u)),
             static_cast<std::int16_t>(std::round(z + dz_r - dz_u)), u1, v1, rgba);
    set_vert(vertices_, first + 2U,
             static_cast<std::int16_t>(std::round(x + dx_r + dx_u)),
             static_cast<std::int16_t>(std::round(y + dy_u)),
             static_cast<std::int16_t>(std::round(z + dz_r + dz_u)), u1, v0, rgba);
    set_vert(vertices_, first + 3U,
             static_cast<std::int16_t>(std::round(x - dx_r + dx_u)),
             static_cast<std::int16_t>(std::round(y + dy_u)),
             static_cast<std::int16_t>(std::round(z - dz_r + dz_u)), u0, v0, rgba);
    ++active_count_;
}

void BoardParticles::update(
    std::uint32_t tick, bool animate, int water_axis,
    float eye_x, float eye_y, float eye_z,
    float target_x, float target_y, float target_z
) {
    active_count_ = 0U;
    if (!vertices_) return;
    float fx = target_x - eye_x;
    float fy = target_y - eye_y;
    float fz = target_z - eye_z;
    const float len = std::sqrt(fx * fx + fy * fy + fz * fz);
    if (len < 0.001F) return;
    fx /= len; fy /= len; fz /= len;
    const float horiz = std::sqrt(fx * fx + fz * fz);
    if (horiz < 0.001F) return;
    rx_ = -fz / horiz;
    rz_ = fx / horiz;
    ux_ = -rz_ * fy;
    uy_ = rz_ * fx - rx_ * fz;
    uz_ = rx_ * fy;

    const std::uint32_t t = animate ? tick : 24U;

    // 1. Rising flickering fire embers from signal beacons and keep gate braziers.
    if (fire_emitter_count_ > 0U) {
        const std::size_t per_emitter = std::max<std::size_t>(
            2U, kFireParticles / fire_emitter_count_
        );
        for (std::size_t e = 0U; e < fire_emitter_count_; ++e) {
            const auto& em = fire_emitters_[e];
            // Soft warm halo right at the brazier flame core.
            const int pulse = view::ambient_wave_q12(t * 2U + static_cast<std::uint32_t>(e * 37U),
                                                     static_cast<std::uint32_t>(e * 71U + 5U));
            push(em.x, static_cast<std::int16_t>(em.y + 4), em.z,
                 11.0F + static_cast<float>(pulse) * 2.5F / 4096.0F,
                 255U, 194U, 86U, 130U);
            for (std::size_t k = 0U; k + 1U < per_emitter && active_count_ < kFireParticles; ++k) {
                const std::uint32_t seed = hash_u32(static_cast<std::uint32_t>(e * 97U + k * 31U + 13U));
                const std::uint32_t period = 36U + (seed % 20U);
                const std::uint32_t age = (t + (seed >> 6U)) % period;
                const float frac = static_cast<float>(age) / static_cast<float>(period);
                const int sway_x = view::ambient_wave_q12(t + (seed & 63U), seed) * (4 + static_cast<int>(frac * 8.0F)) / 4096;
                const int sway_z = view::ambient_wave_q12(t + ((seed >> 4U) & 63U), seed ^ 0x5A5AU) * (4 + static_cast<int>(frac * 6.0F)) / 4096;
                const auto py = static_cast<std::int16_t>(em.y + 4 + static_cast<int>(frac * 36.0F));
                const float radius = 6.0F * (1.0F - frac * 0.55F);
                const auto g = static_cast<std::uint8_t>(std::clamp(static_cast<int>(232.0F - frac * 145.0F), 76, 240));
                const auto b = static_cast<std::uint8_t>(std::clamp(static_cast<int>(124.0F - frac * 108.0F), 18, 140));
                const auto a = static_cast<std::uint8_t>(std::clamp(static_cast<int>((1.0F - frac) * 225.0F), 0, 225));
                push(static_cast<std::int16_t>(em.x + sway_x), py,
                     static_cast<std::int16_t>(em.z + sway_z), radius * 1.15F, 255U, g, b, a, Shape::wisp);
            }
        }
    }

    // Pass A (alpha-blended): chimney smoke, ambient petals/leaves, non-additive dust bursts.
    if (animate) {
        for (std::size_t index = 0; index < smoke_emitter_count_; ++index) {
            const auto& source = smoke_emitters_[index];
            const unsigned age = (t + index * 19U) % 37U;
            push(source.x + age / 5, source.y + age, source.z - age / 9,
                4.0F + age * 0.15F, 160U, 170U, 176U,
                static_cast<std::uint8_t>(105U - age * 2U), Shape::wisp);
        }
    }
    if (style_ != AmbientStyle::none) {
        const int span_x = max_x_ - min_x_;
        const int span_z = max_z_ - min_z_;
        const std::size_t ambient_limit = dense_ ? kDenseAmbientCount : kAmbientCount;
        for (std::size_t i = 0U; i < ambient_limit; ++i) {
            const std::uint32_t seed = hash_u32(static_cast<std::uint32_t>(i * 193U + 53U));
            const int speed_x = (style_ == AmbientStyle::orchard || style_ == AmbientStyle::watch) ? 1 : 0;
            const int base_x = static_cast<int>(seed % static_cast<std::uint32_t>(span_x));
            const int base_z = static_cast<int>((seed >> 11U) % static_cast<std::uint32_t>(span_z));
            const int drift_x = static_cast<int>((base_x + static_cast<int>(t * speed_x / 2U)) % span_x);
            const int sway_x = view::ambient_wave_q12(t / 2U + (seed & 63U), seed) * 14 / 4096;
            const int sway_z = view::ambient_wave_q12(t / 2U + ((seed >> 5U) & 63U), seed ^ 0x3333U) * 10 / 4096;
            const int bob_y = view::ambient_wave_q12(t + ((seed >> 9U) & 63U), seed ^ 0x7777U) * 10 / 4096;
            const auto px = static_cast<std::int16_t>(min_x_ + drift_x + sway_x);
            const auto pz = static_cast<std::int16_t>(min_z_ + base_z + sway_z);
            const auto py = static_cast<std::int16_t>(26 + static_cast<int>((seed >> 20U) % 44U) + bob_y);

            std::uint8_t r = 252U, g = 240U, b = 188U, a = 128U;
            float radius = 4.8F;
            Shape shape = Shape::orb;
            if (style_ == AmbientStyle::forest) {
                const int glow = view::ambient_wave_q12(t * 2U + (seed & 127U), seed);
                if (i % 3U == 0U) {
                    r = 148U; g = 212U; b = 122U; a = 165U; radius = 5.4F; shape = Shape::petal;
                } else {
                    r = 224U; g = 255U; b = 160U;
                    a = static_cast<std::uint8_t>(std::clamp(105 + glow * 100 / 4096, 36, 205));
                    radius = 5.6F; shape = Shape::orb;
                }
            } else if (style_ == AmbientStyle::orchard) {
                r = (i & 1U) ? 255U : 250U; g = (i & 1U) ? 236U : 212U; b = (i & 1U) ? 196U : 172U;
                a = 172U; radius = 5.2F; shape = Shape::petal;
            } else if (style_ == AmbientStyle::watch) {
                r = 255U; g = 198U; b = 112U; a = 158U; radius = 5.4F;
                shape = (i & 1U) ? Shape::wisp : Shape::orb;
            } else if (style_ == AmbientStyle::keep) {
                r = 232U; g = 240U; b = 252U; a = 132U; radius = 4.8F;
                shape = (i % 3U == 0U) ? Shape::star : Shape::orb;
            }
            push(px, py, pz, radius, r, g, b, a, shape);
        }
    }
    for (auto& p : bursts_) {
        if (p.life == 0U) continue;
        if (animate) {
            p.x += p.vx;
            p.y += p.vy;
            p.z += p.vz;
            p.vy *= 0.94F;
            --p.life;
        }
        if (p.additive) continue;
        const auto a = static_cast<std::uint8_t>(
            std::clamp<int>(static_cast<int>(p.life) * 220 / std::max<int>(1, p.max_life), 0, 220)
        );
        const float radius = static_cast<float>(p.radius) *
            (static_cast<float>(p.life + 4U) / static_cast<float>(p.max_life + 4U));
        push(static_cast<std::int16_t>(p.x), static_cast<std::int16_t>(p.y),
             static_cast<std::int16_t>(p.z), radius, p.r, p.g, p.b, a, p.shape);
    }
    alpha_count_ = active_count_;

    // Pass B (true hardware RDP additive glow): river sparkles, combat sparks, spells, projectiles.
    if (water_emitter_count_ > 0U) {
        const std::size_t count = std::min(kWaterParticles, water_emitter_count_ * 2U);
        for (std::size_t i = 0U; i < count; ++i) {
            const auto& em = water_emitters_[i % water_emitter_count_];
            const std::uint32_t seed = hash_u32(static_cast<std::uint32_t>(i * 71U + 7U));
            const int pulse = view::ambient_wave_q12(t * 2U + (seed & 63U), seed);
            if (pulse < 1000) continue;
            const int across = static_cast<int>((seed >> 8U) % 29U) - 14;
            const int along = static_cast<int>((t + (seed >> 16U)) % 36U) - 18;
            const int dx = water_axis == 2 ? along : across;
            const int dz = water_axis == 2 ? across : along;
            const auto a = static_cast<std::uint8_t>(std::clamp((pulse - 1000) * 195 / 3096, 36, 195));
            push(static_cast<std::int16_t>(em.x + dx), static_cast<std::int16_t>(em.y + 3),
                 static_cast<std::int16_t>(em.z + dz), 5.8F, 210U, 240U, 248U, a, Shape::star);
        }
    }
    for (const auto& p : bursts_) {
        if (p.life == 0U || !p.additive) continue;
        const auto a = static_cast<std::uint8_t>(
            std::clamp<int>(static_cast<int>(p.life) * 230 / std::max<int>(1, p.max_life), 0, 230)
        );
        const float radius = static_cast<float>(p.radius) *
            (static_cast<float>(p.life + 4U) / static_cast<float>(p.max_life + 4U));
        push(static_cast<std::int16_t>(p.x), static_cast<std::int16_t>(p.y),
             static_cast<std::int16_t>(p.z), radius, p.r, p.g, p.b, a, p.shape);
    }

    // 5. 3D arcing ranged projectiles & magic bolts with glowing additive particle trails.
    const int trail_steps = dense_ ? 5 : 3;
    for (auto& pr : projectiles_) {
        if (!pr.active) continue;
        const float u = std::clamp(
            static_cast<float>(pr.frame) / static_cast<float>(pr.total), 0.0F, 1.0F);
        const float arc = 30.0F * 4.0F * u * (1.0F - u);
        const float px = pr.x0 + (pr.x1 - pr.x0) * u;
        const float py = pr.y0 + (pr.y1 - pr.y0) * u + arc;
        const float pz = pr.z0 + (pr.z1 - pr.z0) * u;
        const std::uint8_t r = pr.magic ? 148U : 255U;
        const std::uint8_t g = pr.magic ? 216U : 234U;
        const std::uint8_t b = pr.magic ? 255U : 138U;
        push(static_cast<std::int16_t>(px), static_cast<std::int16_t>(py),
             static_cast<std::int16_t>(pz), pr.magic ? 15.0F : 11.5F, 255U, 252U, 232U, 248U,
             pr.magic ? Shape::star : Shape::orb);
        for (int trail = 1; trail <= trail_steps; ++trail) {
            const float tu = std::max(0.0F, u - static_cast<float>(trail) * 0.075F);
            const float tarc = 30.0F * 4.0F * tu * (1.0F - tu);
            push(static_cast<std::int16_t>(pr.x0 + (pr.x1 - pr.x0) * tu),
                 static_cast<std::int16_t>(pr.y0 + (pr.y1 - pr.y0) * tu + tarc),
                 static_cast<std::int16_t>(pr.z0 + (pr.z1 - pr.z0) * tu),
                 std::max(3.0F, (pr.magic ? 10.5F : 8.0F) - static_cast<float>(trail) * 1.35F),
                 r, g, b, static_cast<std::uint8_t>(std::max(30, 210 - trail * 34)));
        }
        if (animate) {
            ++pr.frame;
            if (pr.frame > pr.total) pr.active = false;
        }
    }
}

void BoardParticles::draw() const {
    if (!vertices_ || !texture_ || active_count_ == 0U) return;
    const auto submit_range = [&](std::size_t start, std::size_t end) {
        for (std::size_t begin = start; begin < end; begin += kParticlesPerBatch) {
            const std::size_t count = std::min(kParticlesPerBatch, end - begin);
            t3d_vert_load(vertices_ + begin * 2U, 0, static_cast<std::uint32_t>(count * kVerticesPerParticle));
            t3d_quad_draw_unindexed(0, static_cast<std::uint32_t>(count));
        }
    };
    rdpq_sprite_upload(TILE0, texture_, nullptr);
    t3d_state_set_drawflags(static_cast<T3DDrawFlags>(
        T3D_FLAG_SHADED | T3D_FLAG_TEXTURED | T3D_FLAG_DEPTH | T3D_FLAG_NO_LIGHT
    ));
    if (alpha_count_ > 0U) {
        rdpq_mode_begin();
            rdpq_mode_zbuf(true, false);
            rdpq_mode_antialias(AA_NONE);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_NONE);
            rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, SHADE), (TEX0, 0, SHADE, 0)));
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_alphacompare(4);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        submit_range(0U, alpha_count_);
    }
    if (active_count_ > alpha_count_) {
        // Real N64 RDP hardware wraps modulo-256 on MEMORY_RGB * ONE additive overflow;
        // use clamped RDPQ_BLENDER_MULTIPLY with luminous particle colors to avoid neon artifacts.
        rdpq_mode_begin();
            rdpq_mode_zbuf(true, false);
            rdpq_mode_antialias(AA_NONE);
            rdpq_mode_tlut(TLUT_NONE);
            rdpq_mode_filter(FILTER_BILINEAR);
            rdpq_mode_dithering(DITHER_SQUARE_NONE);
            rdpq_mode_combiner(RDPQ_COMBINER1((0, 0, 0, SHADE), (TEX0, 0, SHADE, 0)));
            rdpq_mode_blender(RDPQ_BLENDER_MULTIPLY);
            rdpq_mode_alphacompare(4);
            rdpq_mode_fog(0);
        rdpq_mode_end();
        submit_range(alpha_count_, active_count_);
    }
}

}  // namespace grandleon::nintendo64::pyrite
