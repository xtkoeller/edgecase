#include "sim/fixed.hpp"
#include "sim/input.hpp"
#include "sim/rng.hpp"
#include "tests/test_harness.hpp"

#include <array>

#include <cstdint>
#include <limits>
#include <type_traits>

using namespace edgecase::sim;

EDGECASE_TEST(test_fixed32_construction_and_traits) {
    static_assert(sizeof(Fixed32) == 4);
    static_assert(std::is_trivially_copyable_v<Fixed32>);
    static_assert(std::is_standard_layout_v<Fixed32>);
    static_assert(std::has_unique_object_representations_v<Fixed32>);

    EXPECT_EQ(Fixed32::from_int(0), Fixed32::zero());
    EXPECT_EQ(Fixed32::from_int(1), Fixed32::one());
    EXPECT_EQ(Fixed32::from_raw(65536), Fixed32::one());
    EXPECT_EQ(Fixed32::from_int(40000), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-40000), Fixed32::min_val());
    EXPECT_EQ(Fixed32::from_ratio(533, 1000).raw, 34930);
    EXPECT_EQ(Fixed32::from_ratio(-533, 1000).raw, -34930);
    EXPECT_EQ(Fixed32::from_ratio(1, 0), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_ratio(-1, 0), Fixed32::min_val());
    EXPECT_EQ(Fixed32::from_ratio(0, 0), Fixed32::zero());
}

EDGECASE_TEST(test_fixed32_saturating_arithmetic) {
    EXPECT_EQ(Fixed32::from_int(3) + Fixed32::from_int(4), Fixed32::from_int(7));
    EXPECT_EQ(Fixed32::from_int(20000) + Fixed32::from_int(20000), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-20000) - Fixed32::from_int(20000), Fixed32::min_val());

    // Review Focus #1: -INT32_MIN must saturate cleanly with zero UB
    EXPECT_EQ(-Fixed32::min_val(), Fixed32::max_val());
    EXPECT_EQ(abs(Fixed32::min_val()), Fixed32::max_val());
    EXPECT_EQ(abs(Fixed32::from_int(-7)), Fixed32::from_int(7));

    EXPECT_EQ(Fixed32::from_ratio(3, 2) * Fixed32::from_int(4), Fixed32::from_int(6));
    EXPECT_EQ(Fixed32::from_int(300) * Fixed32::from_int(300), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-300) * Fixed32::from_int(300), Fixed32::min_val());

    EXPECT_EQ(Fixed32::from_int(7) / Fixed32::from_int(2), Fixed32::from_ratio(7, 2));
    EXPECT_EQ(Fixed32::from_int(5) / Fixed32::zero(), Fixed32::max_val());
    EXPECT_EQ(Fixed32::from_int(-5) / Fixed32::zero(), Fixed32::min_val());
    EXPECT_EQ(Fixed32::zero() / Fixed32::zero(), Fixed32::zero());

    EXPECT_EQ(min(Fixed32::from_int(2), Fixed32::from_int(5)), Fixed32::from_int(2));
    EXPECT_EQ(max(Fixed32::from_int(2), Fixed32::from_int(5)), Fixed32::from_int(5));
    EXPECT_EQ(clamp(Fixed32::from_int(10), Fixed32::from_int(0), Fixed32::from_int(5)),
              Fixed32::from_int(5));
    EXPECT_EQ(lerp(Fixed32::from_int(10), Fixed32::from_int(20), Fixed32::from_ratio(1, 4)),
              Fixed32::from_ratio(25, 2));
}

EDGECASE_TEST(test_fixed32_rounding_and_sqrt) {
    EXPECT_EQ(floor_int(Fixed32::from_ratio(7, 2)), 3);
    EXPECT_EQ(floor_int(Fixed32::from_ratio(-1, 2)), -1);
    EXPECT_EQ(floor_int(Fixed32::from_int(-2)), -2);

    EXPECT_EQ(ceil_int(Fixed32::from_ratio(1, 2)), 1);
    EXPECT_EQ(ceil_int(Fixed32::from_ratio(-3, 2)), -1);
    EXPECT_EQ(ceil_int(Fixed32::from_int(3)), 3);

    EXPECT_EQ(round_int(Fixed32::from_ratio(3, 2)), 2);
    EXPECT_EQ(round_int(Fixed32::from_ratio(-3, 2)), -2);
    EXPECT_EQ(round_int(Fixed32::from_ratio(5, 4)), 1);

    EXPECT_EQ(sqrt_fixed(Fixed32::zero()), Fixed32::zero());
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(-4)), Fixed32::zero());
    EXPECT_EQ(sqrt_fixed(Fixed32::one()), Fixed32::one());
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(4)), Fixed32::from_int(2));
    EXPECT_NEAR_RAW(sqrt_fixed(Fixed32::from_int(2)).raw, 92681, 1);
    EXPECT_EQ(sqrt_fixed(Fixed32::from_int(100)), Fixed32::from_int(10));
}

EDGECASE_TEST(test_fixed32_smash64_knockback_no_overflow) {
    // KB = (((((p/10 + p*d/20) * w * 1.4) + 18) * s + b) * r)
    const Fixed32 p = Fixed32::from_int(999);
    const Fixed32 d = Fixed32::from_int(25);
    const Fixed32 w = Fixed32::one();
    const Fixed32 s = Fixed32::one();
    const Fixed32 b = Fixed32::from_int(30);
    const Fixed32 r = Fixed32::one();

    const Fixed32 term1 = (p / Fixed32::from_int(10)) + ((p * d) / Fixed32::from_int(20));
    const Fixed32 kb = (((term1 * w * Fixed32::from_ratio(14, 10)) + Fixed32::from_int(18)) * s + b) * r;
    EXPECT_TRUE(kb < Fixed32::max_val());
    EXPECT_TRUE(kb > Fixed32::from_int(1900));
    EXPECT_TRUE(kb < Fixed32::from_int(1940));

    const int32_t hitstun = floor_int(Fixed32::from_ratio(533, 1000) * kb);
    EXPECT_TRUE(hitstun > 1000);
    EXPECT_TRUE(hitstun < 1050);
}

EDGECASE_TEST(test_trig_cardinals_and_circle) {
    EXPECT_EQ(degrees_to_bam(0), static_cast<Angle16>(0));
    EXPECT_EQ(degrees_to_bam(90), kAngle90);
    EXPECT_EQ(degrees_to_bam(180), kAngle180);
    EXPECT_EQ(degrees_to_bam(-90), kAngle270);
    EXPECT_EQ(degrees_to_bam(360), static_cast<Angle16>(0));

    EXPECT_EQ(sin_bam(0), Fixed32::zero());
    EXPECT_EQ(cos_bam(0), Fixed32::one());
    EXPECT_EQ(sin_bam(kAngle90), Fixed32::one());
    EXPECT_EQ(cos_bam(kAngle90), Fixed32::zero());
    EXPECT_EQ(sin_bam(kAngle180), Fixed32::zero());
    EXPECT_EQ(cos_bam(kAngle180), -Fixed32::one());
    EXPECT_EQ(sin_bam(kAngle270), -Fixed32::one());
    EXPECT_EQ(cos_bam(kAngle270), Fixed32::zero());

    for (uint32_t i = 0; i < 65536u; ++i) {
        const Angle16 a = static_cast<Angle16>(i);
        const Fixed32 s = sin_bam(a);
        const Fixed32 c = cos_bam(a);
        const Fixed32 mag_sq = (s * s) + (c * c);
        EXPECT_NEAR_RAW(mag_sq.raw, Fixed32::one().raw, 128);
        const Angle16 neg_a = static_cast<Angle16>(0u - a);
        EXPECT_EQ(sin_bam(neg_a), -s);
    }
}

EDGECASE_TEST(test_atan2_all_octants) {
    EXPECT_EQ(atan2_bam(Fixed32::zero(), Fixed32::zero()), static_cast<Angle16>(0));
    EXPECT_EQ(atan2_bam(Fixed32::zero(), Fixed32::one()), static_cast<Angle16>(0));
    EXPECT_EQ(atan2_bam(Fixed32::one(), Fixed32::zero()), kAngle90);
    EXPECT_EQ(atan2_bam(Fixed32::zero(), -Fixed32::one()), kAngle180);
    EXPECT_EQ(atan2_bam(-Fixed32::one(), Fixed32::zero()), kAngle270);

    for (int32_t deg = 0; deg < 360; deg += 5) {
        const Angle16 expected = degrees_to_bam(deg);
        const Angle16 actual = atan2_bam(sin_bam(expected), cos_bam(expected));
        const int16_t signed_diff = static_cast<int16_t>(actual - expected);
        const int32_t abs_diff = signed_diff < 0 ? -static_cast<int32_t>(signed_diff)
                                                 : static_cast<int32_t>(signed_diff);
        EXPECT_TRUE(abs_diff <= 200);
    }
}

EDGECASE_TEST(test_vec2_vec3_and_large_length) {
    static_assert(std::has_unique_object_representations_v<Vec2>);
    static_assert(std::has_unique_object_representations_v<Vec3>);

    const Vec2 v2{Fixed32::from_int(3), Fixed32::from_int(4)};
    EXPECT_EQ(v2.length(), Fixed32::from_int(5));
    EXPECT_EQ((Vec2{Fixed32::zero(), Fixed32::zero()}).normalized(),
              (Vec2{Fixed32::zero(), Fixed32::zero()}));

    const Vec3 x_axis{Fixed32::one(), Fixed32::zero(), Fixed32::zero()};
    const Vec3 y_axis{Fixed32::zero(), Fixed32::one(), Fixed32::zero()};
    const Vec3 z_axis{Fixed32::zero(), Fixed32::zero(), Fixed32::one()};
    EXPECT_EQ(x_axis.cross(y_axis), z_axis);
    EXPECT_EQ(x_axis.dot(y_axis), Fixed32::zero());
    EXPECT_EQ(x_axis.dot(x_axis), Fixed32::one());

    // Review Focus #2: Large blast-zone vectors must not overflow length/normalized
    const Vec2 big2{Fixed32::from_int(300), Fixed32::from_int(400)};
    EXPECT_EQ(big2.length(), Fixed32::from_int(500));

    const Vec3 big3{Fixed32::from_int(300), Fixed32::from_int(400), Fixed32::zero()};
    const Vec3 big3_norm = big3.normalized();
    EXPECT_NEAR_RAW(big3_norm.x.raw, Fixed32::from_ratio(3, 5).raw, 4);
    EXPECT_NEAR_RAW(big3_norm.y.raw, Fixed32::from_ratio(4, 5).raw, 4);
    EXPECT_EQ(big3_norm.z, Fixed32::zero());
}

EDGECASE_TEST(test_mat3x3_rotations) {
    const Mat3x3 yaw180 = Mat3x3::from_euler_xyz(0, kAngle180, 0);
    const Vec3 v{Fixed32::from_int(1), Fixed32::from_int(2), Fixed32::from_int(3)};
    EXPECT_EQ(yaw180.transform_vec(v),
              (Vec3{Fixed32::from_int(-1), Fixed32::from_int(2), Fixed32::from_int(-3)}));

    const Mat3x3 roll90 = Mat3x3::from_euler_xyz(0, 0, kAngle90);
    EXPECT_EQ(roll90.transform_vec(Vec3{Fixed32::one(), Fixed32::zero(), Fixed32::zero()}),
              (Vec3{Fixed32::zero(), Fixed32::one(), Fixed32::zero()}));

    const Mat3x3 rot = Mat3x3::from_euler_xyz(
        degrees_to_bam(35), degrees_to_bam(120), degrees_to_bam(210));
    EXPECT_NEAR_RAW(rot.determinant().raw, Fixed32::one().raw, 512);
}

EDGECASE_TEST(test_rng_determinism_and_zero_guard) {
    static_assert(std::is_trivially_copyable_v<Xorshift32>);
    static_assert(std::is_standard_layout_v<Xorshift32>);
    static_assert(std::has_unique_object_representations_v<Xorshift32>);

    Xorshift32 zero_rng = Xorshift32::from_seed(0u);
    EXPECT_EQ(zero_rng.state, Xorshift32::kDefaultSeed);
    EXPECT_TRUE(zero_rng.next_u32() != 0u);

    // Also guard manually zeroed state
    Xorshift32 raw_zero{0u};
    EXPECT_TRUE(raw_zero.next_u32() != 0u);

    Xorshift32 a = Xorshift32::from_seed(0x12345678u);
    Xorshift32 b = Xorshift32::from_seed(0x12345678u);
    for (int i = 0; i < 1000; ++i) {
        EXPECT_EQ(a.next_u32(), b.next_u32());
    }

    EXPECT_EQ(a.next_range(0u), 0u);
    EXPECT_EQ(a.next_range(1u), 0u);
    EXPECT_TRUE(a.next_range(std::numeric_limits<uint32_t>::max()) <
                std::numeric_limits<uint32_t>::max());

    std::array<uint32_t, 7> buckets{};
    for (int i = 0; i < 10000; ++i) {
        const uint32_t v = a.next_range(7u);
        EXPECT_TRUE(v < 7u);
        if (v < 7u) {
            ++buckets[v];
        }
    }
    for (uint32_t count : buckets) {
        EXPECT_TRUE(count > 0u);
    }

    for (int i = 0; i < 1000; ++i) {
        const Fixed32 f = a.next_fixed_01();
        EXPECT_TRUE(f >= Fixed32::zero());
        EXPECT_TRUE(f < Fixed32::one());
    }
}

EDGECASE_TEST(test_input_packing_edges_and_stick_symmetry) {
    static_assert(sizeof(PlayerInput) == 4);
    static_assert(sizeof(FrameInputs) == 24);
    static_assert(std::is_trivially_copyable_v<PlayerInput>);
    static_assert(std::has_unique_object_representations_v<PlayerInput>);
    static_assert(std::is_trivially_copyable_v<FrameInputs>);
    static_assert(std::has_unique_object_representations_v<FrameInputs>);

    const PlayerInput prev{InputButton::Jump, 0, 0};
    const PlayerInput curr{InputButton::Attack, 0, 0};
    EXPECT_TRUE(curr.has_button(InputButton::Attack));
    EXPECT_TRUE(!curr.has_button(InputButton::Jump));
    EXPECT_TRUE(curr.pressed(prev, InputButton::Attack));
    EXPECT_TRUE(!curr.pressed(prev, InputButton::Jump));
    EXPECT_TRUE(curr.released(prev, InputButton::Jump));
    EXPECT_TRUE(!curr.released(prev, InputButton::Attack));

    EXPECT_EQ((PlayerInput{0, 127, 0}).stick_x_fixed(), Fixed32::one());
    EXPECT_EQ((PlayerInput{0, -127, 0}).stick_x_fixed(), -Fixed32::one());
    EXPECT_EQ((PlayerInput{0, 0, 0}).stick_x_fixed(), Fixed32::zero());

    // Review Focus #3: INT8_MIN (-128) must clamp to -127 so stick stays symmetric in [-1, +1]
    EXPECT_EQ((PlayerInput{0, -128, -128}).stick_x_fixed(), -Fixed32::one());
    EXPECT_EQ((PlayerInput{0, -128, -128}).stick_y_fixed(), -Fixed32::one());
}

int main() {
    return edgecase::test::run_all();
}
