#pragma once

#include <compare>
#include <cstdint>
#include <limits>
#include <type_traits>

namespace edgecase::sim {

inline constexpr int32_t kFracBits = 16;
inline constexpr int32_t kOneRaw = 1 << kFracBits;

namespace detail {

[[nodiscard]] constexpr int32_t clamp_to_i32(int64_t v) noexcept {
    constexpr int64_t kMin = static_cast<int64_t>(std::numeric_limits<int32_t>::min());
    constexpr int64_t kMax = static_cast<int64_t>(std::numeric_limits<int32_t>::max());
    if (v > kMax) {
        return std::numeric_limits<int32_t>::max();
    }
    if (v < kMin) {
        return std::numeric_limits<int32_t>::min();
    }
    return static_cast<int32_t>(v);
}

[[nodiscard]] constexpr uint64_t isqrt64(uint64_t n) noexcept {
    if (n == 0) {
        return 0;
    }
    uint64_t result = 0;
    uint64_t bit = uint64_t{1} << 62;
    while (bit > n) {
        bit >>= 2;
    }
    while (bit != 0) {
        if (n >= result + bit) {
            n -= result + bit;
            result = (result >> 1) + bit;
        } else {
            result >>= 1;
        }
        bit >>= 2;
    }
    return result;
}

}  // namespace detail

struct Fixed32 {
    int32_t raw{0};

    [[nodiscard]] static constexpr Fixed32 zero() noexcept { return Fixed32{0}; }
    [[nodiscard]] static constexpr Fixed32 one() noexcept { return Fixed32{kOneRaw}; }
    [[nodiscard]] static constexpr Fixed32 min_val() noexcept {
        return Fixed32{std::numeric_limits<int32_t>::min()};
    }
    [[nodiscard]] static constexpr Fixed32 max_val() noexcept {
        return Fixed32{std::numeric_limits<int32_t>::max()};
    }
    [[nodiscard]] static constexpr Fixed32 from_raw(int32_t r) noexcept { return Fixed32{r}; }

    [[nodiscard]] static constexpr Fixed32 from_int(int32_t v) noexcept {
        return Fixed32{detail::clamp_to_i32(static_cast<int64_t>(v) * kOneRaw)};
    }

    [[nodiscard]] static constexpr Fixed32 from_ratio(int64_t num, int64_t den) noexcept {
        if (den == 0) {
            if (num > 0) {
                return max_val();
            }
            if (num < 0) {
                return min_val();
            }
            return zero();
        }
        const int64_t q = num / den;
        if (q > 32768) {
            return max_val();
        }
        if (q < -32769) {
            return min_val();
        }
        int64_t r = num % den;
        // Guard r * kOneRaw against int64_t overflow if |den| is very large.
        constexpr int64_t kSafeRem = std::numeric_limits<int64_t>::max() / kOneRaw;
        int64_t d = den;
        while (r > kSafeRem || r < -kSafeRem) {
            r /= 2;
            d /= 2;
        }
        const int64_t frac = (d != 0) ? ((r * kOneRaw) / d) : 0;
        return Fixed32{detail::clamp_to_i32(q * kOneRaw + frac)};
    }

    [[nodiscard]] constexpr Fixed32 operator-() const noexcept {
        return Fixed32{detail::clamp_to_i32(-static_cast<int64_t>(raw))};
    }

    [[nodiscard]] constexpr Fixed32 operator+(Fixed32 rhs) const noexcept {
        return Fixed32{detail::clamp_to_i32(static_cast<int64_t>(raw) + static_cast<int64_t>(rhs.raw))};
    }

    [[nodiscard]] constexpr Fixed32 operator-(Fixed32 rhs) const noexcept {
        return Fixed32{detail::clamp_to_i32(static_cast<int64_t>(raw) - static_cast<int64_t>(rhs.raw))};
    }

    [[nodiscard]] constexpr Fixed32 operator*(Fixed32 rhs) const noexcept {
        const int64_t prod = static_cast<int64_t>(raw) * static_cast<int64_t>(rhs.raw);
        return Fixed32{detail::clamp_to_i32(prod >> kFracBits)};
    }

    [[nodiscard]] constexpr Fixed32 operator/(Fixed32 rhs) const noexcept {
        if (rhs.raw == 0) {
            if (raw > 0) {
                return max_val();
            }
            if (raw < 0) {
                return min_val();
            }
            return zero();
        }
        const int64_t num = static_cast<int64_t>(raw) * kOneRaw;
        return Fixed32{detail::clamp_to_i32(num / static_cast<int64_t>(rhs.raw))};
    }

    constexpr Fixed32& operator+=(Fixed32 rhs) noexcept {
        *this = *this + rhs;
        return *this;
    }
    constexpr Fixed32& operator-=(Fixed32 rhs) noexcept {
        *this = *this - rhs;
        return *this;
    }
    constexpr Fixed32& operator*=(Fixed32 rhs) noexcept {
        *this = *this * rhs;
        return *this;
    }
    constexpr Fixed32& operator/=(Fixed32 rhs) noexcept {
        *this = *this / rhs;
        return *this;
    }

    [[nodiscard]] constexpr bool operator==(const Fixed32&) const noexcept = default;
    [[nodiscard]] constexpr auto operator<=>(const Fixed32&) const noexcept = default;
};

static_assert(sizeof(Fixed32) == 4);
static_assert(std::is_trivially_copyable_v<Fixed32>);
static_assert(std::is_standard_layout_v<Fixed32>);
static_assert(std::has_unique_object_representations_v<Fixed32>);

[[nodiscard]] constexpr Fixed32 abs(Fixed32 x) noexcept {
    return x.raw < 0 ? -x : x;
}

[[nodiscard]] constexpr Fixed32 min(Fixed32 a, Fixed32 b) noexcept {
    return a.raw < b.raw ? a : b;
}

[[nodiscard]] constexpr Fixed32 max(Fixed32 a, Fixed32 b) noexcept {
    return a.raw > b.raw ? a : b;
}

[[nodiscard]] constexpr Fixed32 clamp(Fixed32 v, Fixed32 lo, Fixed32 hi) noexcept {
    return min(max(v, lo), hi);
}

[[nodiscard]] constexpr int32_t floor_int(Fixed32 x) noexcept {
    return x.raw >> kFracBits;
}

[[nodiscard]] constexpr int32_t ceil_int(Fixed32 x) noexcept {
    return static_cast<int32_t>((static_cast<int64_t>(x.raw) + (kOneRaw - 1)) >> kFracBits);
}

[[nodiscard]] constexpr int32_t round_int(Fixed32 x) noexcept {
    if (x.raw >= 0) {
        return static_cast<int32_t>((static_cast<int64_t>(x.raw) + (kOneRaw / 2)) >> kFracBits);
    }
    const int64_t mag = -static_cast<int64_t>(x.raw);
    return -static_cast<int32_t>((mag + (kOneRaw / 2)) >> kFracBits);
}

[[nodiscard]] constexpr Fixed32 lerp(Fixed32 a, Fixed32 b, Fixed32 t) noexcept {
    return a + (b - a) * t;
}

[[nodiscard]] constexpr Fixed32 sqrt_fixed(Fixed32 x) noexcept {
    if (x.raw <= 0) {
        return Fixed32::zero();
    }
    const uint64_t scaled = static_cast<uint64_t>(x.raw) << kFracBits;
    return Fixed32::from_raw(detail::clamp_to_i32(static_cast<int64_t>(detail::isqrt64(scaled))));
}

}  // namespace edgecase::sim
