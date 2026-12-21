#include "sim/fixed.hpp"
#include "tests/test_harness.hpp"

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

int main() {
    return edgecase::test::run_all();
}
