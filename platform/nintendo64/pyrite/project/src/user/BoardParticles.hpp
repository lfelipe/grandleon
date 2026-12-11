// SPDX-License-Identifier: MIT
#pragma once

#include <libdragon.h>
#include <t3d/t3d.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace grandleon::nintendo64::pyrite {

class BoardParticles final {
public:
    static constexpr std::size_t capacity = 96U;
    static constexpr std::size_t max_emitters = 12U;

    enum class AmbientStyle : std::uint8_t {
        none,
        orchard,
        forest,
        watch,
        keep,
    };

    enum class Shape : std::uint8_t {
        orb = 0,
        petal = 1,
        star = 2,
        wisp = 3,
    };

    bool open(sprite_t* particle_atlas);
    void set_dense(bool dense) { dense_ = dense; }
    void configure_ambient(int min_x, int max_x, int min_z, int max_z, AmbientStyle style);
    void clear_effects();
    void add_fire_emitter(std::int16_t x, std::int16_t y, std::int16_t z);
    void add_smoke_emitter(std::int16_t x, std::int16_t y, std::int16_t z);
    void add_water_emitter(std::int16_t x, std::int16_t y, std::int16_t z);
    void spawn_dust(std::int16_t x, std::int16_t y, std::int16_t z);
    void spawn_water_splash(std::int16_t x, std::int16_t y, std::int16_t z);
    void spawn_burst(std::int16_t x, std::int16_t y, std::int16_t z, bool heal);
    void spawn_style_burst(std::int16_t x, std::int16_t y, std::int16_t z,
                           std::uint8_t r, std::uint8_t g, std::uint8_t b,
                           int count, Shape shape = Shape::star, bool rise = false);
    void spawn_miss_whoosh(std::int16_t x, std::int16_t y, std::int16_t z);
    void spawn_defeat_embers(std::int16_t x, std::int16_t y, std::int16_t z);
    void spawn_projectile(std::int16_t x0, std::int16_t y0, std::int16_t z0,
                          std::int16_t x1, std::int16_t y1, std::int16_t z1,
                          bool magic, std::uint8_t frames);
    void update(std::uint32_t tick, bool animate, int water_axis,
                float eye_x, float eye_y, float eye_z,
                float target_x, float target_y, float target_z);
    void draw() const;

private:
    struct Emitter {
        std::int16_t x{};
        std::int16_t y{};
        std::int16_t z{};
    };
    struct BurstParticle {
        float x{}, y{}, z{};
        float vx{}, vy{}, vz{};
        std::uint8_t r{}, g{}, b{};
        std::uint8_t life{}, max_life{}, radius{};
        Shape shape{Shape::orb};
        bool additive{false};
    };
    struct Projectile {
        float x0{}, y0{}, z0{};
        float x1{}, y1{}, z1{};
        std::uint8_t frame{}, total{};
        bool magic{};
        bool active{};
    };

    static constexpr std::size_t kAmbientCount = 24U;
    static constexpr std::size_t kDenseAmbientCount = 40U;
    static constexpr std::size_t kDenseCapacity = 160U;
    static constexpr std::size_t kFireParticles = 20U;
    static constexpr std::size_t kWaterParticles = 8U;
    static constexpr std::size_t kBurstCapacity = capacity - kAmbientCount - kFireParticles - kWaterParticles - max_emitters;
    static constexpr std::size_t kMaxProjectiles = 4U;

    T3DVertPacked* vertices_{};
    sprite_t* texture_{};
    std::size_t active_count_{};
    std::size_t alpha_count_{};
    AmbientStyle style_{AmbientStyle::none};
    bool dense_{false};
    int min_x_{-160}, max_x_{160}, min_z_{-120}, max_z_{120};
    std::array<Emitter, max_emitters> fire_emitters_{};
    std::size_t fire_emitter_count_{};
    std::array<Emitter, max_emitters> smoke_emitters_{};
    std::size_t smoke_emitter_count_{};
    std::array<Emitter, max_emitters> water_emitters_{};
    std::size_t water_emitter_count_{};
    std::array<BurstParticle, kBurstCapacity> bursts_{};
    std::array<Projectile, kMaxProjectiles> projectiles_{};
    std::size_t next_burst_{};
    std::uint32_t rng_{0x5A17C3D1U};

    // Camera billboard axes for the current frame.
    float rx_{1.0F}, rz_{0.0F};
    float ux_{0.0F}, uy_{1.0F}, uz_{0.0F};

    std::uint32_t next_rand();
    void push(std::int16_t x, std::int16_t y, std::int16_t z, float radius,
              std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a,
              Shape shape = Shape::orb);
};

}  // namespace grandleon::nintendo64::pyrite
