#pragma once

#include <libdragon.h>
#include <t3d/t3d.h>

#include <array>
#include <cstddef>
#include <cstdint>

namespace grandleon::nintendo64::pyrite {

class BoardShadows final {
public:
    static constexpr std::size_t capacity = 48U;

    bool open(const char* sprite_path);
    void begin_frame();
    void add(std::int16_t x, std::int16_t y, std::int16_t z, std::int16_t radius,
             float score, std::uint8_t opacity);
    void add_halo(std::int16_t x, std::int16_t y, std::int16_t z, std::uint8_t opacity);
    void draw(color_t tint) const;
    sprite_t* sprite() const { return texture_; }

private:
    T3DVertPacked* vertices_{};
    sprite_t* texture_{};
    std::size_t count_{};
    std::size_t halo_count_{};
    std::array<float, capacity> scores_{};
};

}  // namespace grandleon::nintendo64::pyrite
