#pragma once

#include "sim/fixed.hpp"

#include <cstdint>
#include <type_traits>

namespace edgecase::sim {

struct Xorshift32 {
    static constexpr uint32_t kDefaultSeed = 0x9E3779B9u;

    uint32_t state{kDefaultSeed};

    [[nodiscard]] static constexpr Xorshift32 from_seed(uint32_t seed) noexcept {
        return Xorshift32{seed == 0u ? kDefaultSeed : seed};
    }

    constexpr uint32_t next_u32() noexcept {
        if (state == 0u) {
            state = kDefaultSeed;
        }
        uint32_t x = state;
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        state = x;
        return x;
    }

    constexpr uint32_t next_range(uint32_t bound) noexcept {
        if (bound <= 1u) {
            return 0u;
        }
        const uint32_t threshold = (0u - bound) % bound;
        uint32_t r = next_u32();
        while (r < threshold) {
            r = next_u32();
        }
        return r % bound;
    }

    constexpr Fixed32 next_fixed_01() noexcept {
        return Fixed32::from_raw(static_cast<int32_t>(next_u32() >> 16));
    }

    [[nodiscard]] constexpr bool operator==(const Xorshift32&) const noexcept = default;
};

static_assert(sizeof(Xorshift32) == 4);
static_assert(std::is_trivially_copyable_v<Xorshift32>);
static_assert(std::is_standard_layout_v<Xorshift32>);
static_assert(std::has_unique_object_representations_v<Xorshift32>);

}  // namespace edgecase::sim
