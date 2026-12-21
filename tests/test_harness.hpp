#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace edgecase::test {

struct TestCase {
    const char* name;
    void (*fn)();
};

inline std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

inline int& failure_count() {
    static int failures = 0;
    return failures;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) {
        registry().push_back(TestCase{name, fn});
    }
};

inline int run_all() {
    int passed = 0;
    int failed = 0;
    for (const auto& tc : registry()) {
        const int before = failure_count();
        tc.fn();
        if (failure_count() == before) {
            std::printf("[PASS] %s\n", tc.name);
            ++passed;
        } else {
            std::printf("[FAIL] %s\n", tc.name);
            ++failed;
        }
    }
    std::printf("\nSummary: %d/%d tests passed (%d failed)\n",
                passed, passed + failed, failed);
    return failed == 0 ? 0 : 1;
}

}  // namespace edgecase::test

#define EDGECASE_TEST(Name)                                                   \
    static void edgecase_test_##Name();                                       \
    static ::edgecase::test::Registrar edgecase_reg_##Name(                   \
        #Name, &edgecase_test_##Name);                                        \
    static void edgecase_test_##Name()

#define EXPECT_TRUE(Cond)                                                     \
    do {                                                                      \
        if (!(Cond)) {                                                        \
            std::fprintf(stderr, "  %s:%d: EXPECT_TRUE(%s) failed\n",         \
                         __FILE__, __LINE__, #Cond);                          \
            ++::edgecase::test::failure_count();                              \
        }                                                                     \
    } while (false)

#define EXPECT_EQ(Actual, Expected)                                           \
    do {                                                                      \
        const auto& edgecase_act_ = (Actual);                                 \
        const auto& edgecase_exp_ = (Expected);                               \
        if (!(edgecase_act_ == edgecase_exp_)) {                              \
            std::fprintf(stderr, "  %s:%d: EXPECT_EQ(%s, %s) failed\n",       \
                         __FILE__, __LINE__, #Actual, #Expected);             \
            ++::edgecase::test::failure_count();                              \
        }                                                                     \
    } while (false)

#define EXPECT_NEAR_RAW(ActualRaw, ExpectedRaw, TolRaw)                       \
    do {                                                                      \
        const int64_t edgecase_a_ = static_cast<int64_t>(ActualRaw);          \
        const int64_t edgecase_e_ = static_cast<int64_t>(ExpectedRaw);        \
        const int64_t edgecase_d_ =                                           \
            edgecase_a_ >= edgecase_e_ ? (edgecase_a_ - edgecase_e_)          \
                                       : (edgecase_e_ - edgecase_a_);         \
        if (edgecase_d_ > static_cast<int64_t>(TolRaw)) {                     \
            std::fprintf(stderr,                                              \
                         "  %s:%d: EXPECT_NEAR_RAW(%s=%lld, %s=%lld, tol=%lld) failed (diff=%lld)\n", \
                         __FILE__, __LINE__, #ActualRaw,                      \
                         static_cast<long long>(edgecase_a_), #ExpectedRaw,   \
                         static_cast<long long>(edgecase_e_),                 \
                         static_cast<long long>(TolRaw),                      \
                         static_cast<long long>(edgecase_d_));                \
            ++::edgecase::test::failure_count();                              \
        }                                                                     \
    } while (false)
