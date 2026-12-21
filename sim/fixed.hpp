#pragma once

#include <array>
#include <compare>
#include <cstddef>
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
        if (num == std::numeric_limits<int64_t>::min() && den == -1) {
            return max_val();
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

// ============================================================================
// Binary Angular Measurement (Angle16: 0..65535 = [0, 360 deg)) & Integer LUTs
// ============================================================================

using Angle16 = uint16_t;

inline constexpr Angle16 kAngle90 = 16384u;
inline constexpr Angle16 kAngle180 = 32768u;
inline constexpr Angle16 kAngle270 = 49152u;

[[nodiscard]] constexpr Angle16 degrees_to_bam(int32_t deg) noexcept {
    const int64_t num = static_cast<int64_t>(deg) * 65536;
    const int64_t q = num >= 0 ? (num + 180) / 360 : (num - 180) / 360;
    return static_cast<Angle16>(q & 0xFFFF);
}

namespace detail {

// Quarter-wave sine LUT: round(sin(i * pi / 512) * 65536) for i in [0..256].
inline constexpr std::array<int32_t, 257> kQuarterSinLut = {
    0, 402, 804, 1206, 1608, 2010, 2412, 2814, 3216, 3617, 4019, 4420, 4821, 5222, 5623, 6023,
    6424, 6824, 7224, 7623, 8022, 8421, 8820, 9218, 9616, 10014, 10411, 10808, 11204, 11600, 11996, 12391,
    12785, 13180, 13573, 13966, 14359, 14751, 15143, 15534, 15924, 16314, 16703, 17091, 17479, 17867, 18253, 18639,
    19024, 19409, 19792, 20175, 20557, 20939, 21320, 21699, 22078, 22457, 22834, 23210, 23586, 23961, 24335, 24708,
    25080, 25451, 25821, 26190, 26558, 26925, 27291, 27656, 28020, 28383, 28745, 29106, 29466, 29824, 30182, 30538,
    30893, 31248, 31600, 31952, 32303, 32652, 33000, 33347, 33692, 34037, 34380, 34721, 35062, 35401, 35738, 36075,
    36410, 36744, 37076, 37407, 37736, 38064, 38391, 38716, 39040, 39362, 39683, 40002, 40320, 40636, 40951, 41264,
    41576, 41886, 42194, 42501, 42806, 43110, 43412, 43713, 44011, 44308, 44604, 44898, 45190, 45480, 45769, 46056,
    46341, 46624, 46906, 47186, 47464, 47741, 48015, 48288, 48559, 48828, 49095, 49361, 49624, 49886, 50146, 50404,
    50660, 50914, 51166, 51417, 51665, 51911, 52156, 52398, 52639, 52878, 53114, 53349, 53581, 53812, 54040, 54267,
    54491, 54714, 54934, 55152, 55368, 55582, 55794, 56004, 56212, 56418, 56621, 56823, 57022, 57219, 57414, 57607,
    57798, 57986, 58172, 58356, 58538, 58718, 58896, 59071, 59244, 59415, 59583, 59750, 59914, 60075, 60235, 60392,
    60547, 60700, 60851, 60999, 61145, 61288, 61429, 61568, 61705, 61839, 61971, 62101, 62228, 62353, 62476, 62596,
    62714, 62830, 62943, 63054, 63162, 63268, 63372, 63473, 63572, 63668, 63763, 63854, 63944, 64031, 64115, 64197,
    64277, 64354, 64429, 64501, 64571, 64639, 64704, 64766, 64827, 64884, 64940, 64993, 65043, 65091, 65137, 65180,
    65220, 65259, 65294, 65328, 65358, 65387, 65413, 65436, 65457, 65476, 65492, 65505, 65516, 65525, 65531, 65535,
    65536
};

// Octant atan LUT: round(atan(i / 64) * 32768 / pi) for i in [0..64], output in [0..8192] BAM.
inline constexpr std::array<uint16_t, 65> kOctantAtanLut = {
    0, 163, 326, 489, 651, 813, 975, 1136, 1297, 1457, 1617, 1775, 1933, 2090, 2246, 2401,
    2555, 2708, 2860, 3010, 3159, 3307, 3453, 3599, 3742, 3884, 4025, 4164, 4302, 4438, 4572, 4705,
    4836, 4966, 5094, 5220, 5344, 5467, 5589, 5708, 5826, 5943, 6058, 6171, 6282, 6392, 6500, 6607,
    6712, 6815, 6917, 7018, 7117, 7214, 7310, 7405, 7498, 7589, 7679, 7768, 7856, 7942, 8026, 8110,
    8192
};

[[nodiscard]] constexpr int32_t sample_quarter_sin(uint32_t t) noexcept {
    if (t >= 16384u) {
        return kOneRaw;
    }
    const uint32_t entry = t >> 6;
    const uint32_t frac = t & 63u;
    const int32_t v0 = kQuarterSinLut[entry];
    const int32_t v1 = kQuarterSinLut[entry + 1u];
    return v0 + (((v1 - v0) * static_cast<int32_t>(frac) + 32) >> 6);
}

[[nodiscard]] constexpr uint64_t abs_raw_u64(int32_t v) noexcept {
    return v < 0 ? static_cast<uint64_t>(-static_cast<int64_t>(v))
                 : static_cast<uint64_t>(v);
}

[[nodiscard]] constexpr uint64_t vec_len_raw(uint64_t ax, uint64_t ay, uint64_t az) noexcept {
    constexpr uint64_t kSafeComp = uint64_t{1} << 30;
    if (ax >= kSafeComp || ay >= kSafeComp || az >= kSafeComp) {
        const uint64_t sx = ax >> 1;
        const uint64_t sy = ay >> 1;
        const uint64_t sz = az >> 1;
        return isqrt64(sx * sx + sy * sy + sz * sz) << 1;
    }
    return isqrt64(ax * ax + ay * ay + az * az);
}

}  // namespace detail

[[nodiscard]] constexpr Fixed32 sin_bam(Angle16 angle) noexcept {
    const uint32_t quadrant = static_cast<uint32_t>(angle >> 14);
    const uint32_t idx = static_cast<uint32_t>(angle & 0x3FFFu);
    switch (quadrant) {
        case 0u:
            return Fixed32::from_raw(detail::sample_quarter_sin(idx));
        case 1u:
            return Fixed32::from_raw(detail::sample_quarter_sin(16384u - idx));
        case 2u:
            return Fixed32::from_raw(-detail::sample_quarter_sin(idx));
        default:
            return Fixed32::from_raw(-detail::sample_quarter_sin(16384u - idx));
    }
}

[[nodiscard]] constexpr Fixed32 cos_bam(Angle16 angle) noexcept {
    return sin_bam(static_cast<Angle16>(angle + kAngle90));
}

[[nodiscard]] constexpr Angle16 atan2_bam(Fixed32 y, Fixed32 x) noexcept {
    if (x.raw == 0 && y.raw == 0) {
        return 0u;
    }
    const uint64_t ax = detail::abs_raw_u64(x.raw);
    const uint64_t ay = detail::abs_raw_u64(y.raw);
    const bool x_ge_y = ax >= ay;
    const uint64_t lo = x_ge_y ? ay : ax;
    const uint64_t hi = x_ge_y ? ax : ay;

    // Map lo / hi in [0, 1] to [0..4096] (64 LUT steps * 64 sub-steps).
    const uint32_t idx12 = static_cast<uint32_t>((lo * 4096u) / hi);
    uint32_t base = 0u;
    if (idx12 >= 4096u) {
        base = 8192u;
    } else {
        const uint32_t entry = idx12 >> 6;
        const uint32_t frac = idx12 & 63u;
        const uint32_t v0 = detail::kOctantAtanLut[entry];
        const uint32_t v1 = detail::kOctantAtanLut[entry + 1u];
        base = v0 + (((v1 - v0) * frac + 32u) >> 6);
    }

    uint32_t result = 0u;
    if (x.raw >= 0 && y.raw >= 0) {
        result = x_ge_y ? base : (16384u - base);
    } else if (x.raw < 0 && y.raw >= 0) {
        result = x_ge_y ? (32768u - base) : (16384u + base);
    } else if (x.raw < 0 && y.raw < 0) {
        result = x_ge_y ? (32768u + base) : (49152u - base);
    } else {
        result = x_ge_y ? (65536u - base) : (49152u + base);
    }
    return static_cast<Angle16>(result & 0xFFFFu);
}

// ============================================================================
// 2D / 3D Fixed-Point Vectors & Right-Handed 3x3 Rotation Matrix
// ============================================================================

struct Vec2 {
    Fixed32 x{};
    Fixed32 y{};

    [[nodiscard]] static constexpr Vec2 zero() noexcept { return Vec2{}; }

    [[nodiscard]] constexpr Vec2 operator-() const noexcept { return Vec2{-x, -y}; }
    [[nodiscard]] constexpr Vec2 operator+(Vec2 rhs) const noexcept { return Vec2{x + rhs.x, y + rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator-(Vec2 rhs) const noexcept { return Vec2{x - rhs.x, y - rhs.y}; }
    [[nodiscard]] constexpr Vec2 operator*(Fixed32 s) const noexcept { return Vec2{x * s, y * s}; }
    [[nodiscard]] constexpr Vec2 operator/(Fixed32 s) const noexcept { return Vec2{x / s, y / s}; }

    constexpr Vec2& operator+=(Vec2 rhs) noexcept { x += rhs.x; y += rhs.y; return *this; }
    constexpr Vec2& operator-=(Vec2 rhs) noexcept { x -= rhs.x; y -= rhs.y; return *this; }

    [[nodiscard]] constexpr bool operator==(const Vec2&) const noexcept = default;

    [[nodiscard]] constexpr Fixed32 dot(Vec2 rhs) const noexcept {
        return (x * rhs.x) + (y * rhs.y);
    }

    [[nodiscard]] constexpr Fixed32 length() const noexcept {
        const uint64_t len_raw = detail::vec_len_raw(
            detail::abs_raw_u64(x.raw), detail::abs_raw_u64(y.raw), 0u);
        return Fixed32::from_raw(detail::clamp_to_i32(static_cast<int64_t>(len_raw)));
    }

    [[nodiscard]] constexpr Vec2 normalized() const noexcept {
        const uint64_t len_raw = detail::vec_len_raw(
            detail::abs_raw_u64(x.raw), detail::abs_raw_u64(y.raw), 0u);
        if (len_raw == 0u) {
            return Vec2::zero();
        }
        const int64_t d = static_cast<int64_t>(len_raw);
        return Vec2{
            Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(x.raw) * kOneRaw) / d)),
            Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(y.raw) * kOneRaw) / d)),
        };
    }
};

static_assert(sizeof(Vec2) == 8);
static_assert(std::is_trivially_copyable_v<Vec2>);
static_assert(std::is_standard_layout_v<Vec2>);
static_assert(std::has_unique_object_representations_v<Vec2>);

struct Vec3 {
    Fixed32 x{};
    Fixed32 y{};
    Fixed32 z{};

    [[nodiscard]] static constexpr Vec3 zero() noexcept { return Vec3{}; }

    [[nodiscard]] constexpr Vec3 operator-() const noexcept { return Vec3{-x, -y, -z}; }
    [[nodiscard]] constexpr Vec3 operator+(Vec3 rhs) const noexcept {
        return Vec3{x + rhs.x, y + rhs.y, z + rhs.z};
    }
    [[nodiscard]] constexpr Vec3 operator-(Vec3 rhs) const noexcept {
        return Vec3{x - rhs.x, y - rhs.y, z - rhs.z};
    }
    [[nodiscard]] constexpr Vec3 operator*(Fixed32 s) const noexcept {
        return Vec3{x * s, y * s, z * s};
    }
    [[nodiscard]] constexpr Vec3 operator/(Fixed32 s) const noexcept {
        return Vec3{x / s, y / s, z / s};
    }

    constexpr Vec3& operator+=(Vec3 rhs) noexcept { x += rhs.x; y += rhs.y; z += rhs.z; return *this; }
    constexpr Vec3& operator-=(Vec3 rhs) noexcept { x -= rhs.x; y -= rhs.y; z -= rhs.z; return *this; }

    [[nodiscard]] constexpr bool operator==(const Vec3&) const noexcept = default;

    [[nodiscard]] constexpr Fixed32 dot(Vec3 rhs) const noexcept {
        return (x * rhs.x) + (y * rhs.y) + (z * rhs.z);
    }

    [[nodiscard]] constexpr Vec3 cross(Vec3 rhs) const noexcept {
        return Vec3{
            (y * rhs.z) - (z * rhs.y),
            (z * rhs.x) - (x * rhs.z),
            (x * rhs.y) - (y * rhs.x),
        };
    }

    [[nodiscard]] constexpr Fixed32 length() const noexcept {
        const uint64_t len_raw = detail::vec_len_raw(
            detail::abs_raw_u64(x.raw), detail::abs_raw_u64(y.raw), detail::abs_raw_u64(z.raw));
        return Fixed32::from_raw(detail::clamp_to_i32(static_cast<int64_t>(len_raw)));
    }

    [[nodiscard]] constexpr Vec3 normalized() const noexcept {
        const uint64_t len_raw = detail::vec_len_raw(
            detail::abs_raw_u64(x.raw), detail::abs_raw_u64(y.raw), detail::abs_raw_u64(z.raw));
        if (len_raw == 0u) {
            return Vec3::zero();
        }
        const int64_t d = static_cast<int64_t>(len_raw);
        return Vec3{
            Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(x.raw) * kOneRaw) / d)),
            Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(y.raw) * kOneRaw) / d)),
            Fixed32::from_raw(detail::clamp_to_i32((static_cast<int64_t>(z.raw) * kOneRaw) / d)),
        };
    }
};

static_assert(sizeof(Vec3) == 12);
static_assert(std::is_trivially_copyable_v<Vec3>);
static_assert(std::is_standard_layout_v<Vec3>);
static_assert(std::has_unique_object_representations_v<Vec3>);

// Row-major right-handed 3x3 rotation matrix.
struct Mat3x3 {
    std::array<Fixed32, 9> m{};

    [[nodiscard]] static constexpr Mat3x3 identity() noexcept {
        return Mat3x3{{
            Fixed32::one(), Fixed32::zero(), Fixed32::zero(),
            Fixed32::zero(), Fixed32::one(), Fixed32::zero(),
            Fixed32::zero(), Fixed32::zero(), Fixed32::one(),
        }};
    }

    [[nodiscard]] static constexpr Mat3x3 mul(const Mat3x3& a, const Mat3x3& b) noexcept {
        Mat3x3 out{};
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t c = 0; c < 3; ++c) {
                const int64_t sum =
                    static_cast<int64_t>(a.m[r * 3 + 0].raw) * static_cast<int64_t>(b.m[0 * 3 + c].raw) +
                    static_cast<int64_t>(a.m[r * 3 + 1].raw) * static_cast<int64_t>(b.m[1 * 3 + c].raw) +
                    static_cast<int64_t>(a.m[r * 3 + 2].raw) * static_cast<int64_t>(b.m[2 * 3 + c].raw);
                out.m[r * 3 + c] = Fixed32::from_raw(detail::clamp_to_i32(sum >> kFracBits));
            }
        }
        return out;
    }

    // Composes right-handed rotations as Rz * Ry * Rx (extrinsic XYZ / intrinsic ZYX).
    [[nodiscard]] static constexpr Mat3x3 from_euler_xyz(Angle16 rx, Angle16 ry, Angle16 rz) noexcept {
        const Fixed32 cx = cos_bam(rx);
        const Fixed32 sx = sin_bam(rx);
        const Fixed32 cy = cos_bam(ry);
        const Fixed32 sy = sin_bam(ry);
        const Fixed32 cz = cos_bam(rz);
        const Fixed32 sz = sin_bam(rz);

        const Mat3x3 mx{{
            Fixed32::one(), Fixed32::zero(), Fixed32::zero(),
            Fixed32::zero(), cx, -sx,
            Fixed32::zero(), sx, cx,
        }};
        const Mat3x3 my{{
            cy, Fixed32::zero(), sy,
            Fixed32::zero(), Fixed32::one(), Fixed32::zero(),
            -sy, Fixed32::zero(), cy,
        }};
        const Mat3x3 mz{{
            cz, -sz, Fixed32::zero(),
            sz, cz, Fixed32::zero(),
            Fixed32::zero(), Fixed32::zero(), Fixed32::one(),
        }};
        return mul(mul(mz, my), mx);
    }

    [[nodiscard]] static constexpr Vec3 transform_vec(const Mat3x3& mat, Vec3 v) noexcept {
        const auto row_dot = [&](std::size_t r) constexpr noexcept -> Fixed32 {
            const int64_t sum =
                static_cast<int64_t>(mat.m[r * 3 + 0].raw) * static_cast<int64_t>(v.x.raw) +
                static_cast<int64_t>(mat.m[r * 3 + 1].raw) * static_cast<int64_t>(v.y.raw) +
                static_cast<int64_t>(mat.m[r * 3 + 2].raw) * static_cast<int64_t>(v.z.raw);
            return Fixed32::from_raw(detail::clamp_to_i32(sum >> kFracBits));
        };
        return Vec3{row_dot(0), row_dot(1), row_dot(2)};
    }

    [[nodiscard]] constexpr Vec3 transform_vec(Vec3 v) const noexcept {
        return transform_vec(*this, v);
    }

    [[nodiscard]] constexpr Mat3x3 operator*(const Mat3x3& rhs) const noexcept {
        return mul(*this, rhs);
    }

    [[nodiscard]] constexpr Fixed32 determinant() const noexcept {
        const Fixed32 c0 = (m[4] * m[8]) - (m[5] * m[7]);
        const Fixed32 c1 = (m[3] * m[8]) - (m[5] * m[6]);
        const Fixed32 c2 = (m[3] * m[7]) - (m[4] * m[6]);
        return (m[0] * c0) - (m[1] * c1) + (m[2] * c2);
    }

    [[nodiscard]] constexpr bool operator==(const Mat3x3&) const noexcept = default;
};

}  // namespace edgecase::sim
