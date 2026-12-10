#pragma once

// 依存を増やさないための最小のテストハーネス（GoogleTest に置き換えられる）。
#include <cstdio>
#include <string>
#include <vector>

namespace vrtest {

struct Case {
    const char* name;
    void (*fn)();
};

inline std::vector<Case>& registry() {
    static std::vector<Case> cases;
    return cases;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Registrar {
    Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

}  // namespace vrtest

#define VR_CONCAT_(a, b) a##b
#define VR_CONCAT(a, b) VR_CONCAT_(a, b)

#define TEST_CASE(name)                                                    \
    static void VR_CONCAT(vr_test_fn_, __LINE__)();                        \
    static ::vrtest::Registrar VR_CONCAT(vr_test_reg_, __LINE__)(          \
        name, &VR_CONCAT(vr_test_fn_, __LINE__));                          \
    static void VR_CONCAT(vr_test_fn_, __LINE__)()

#define CHECK(cond)                                                        \
    do {                                                                   \
        if (!(cond)) {                                                     \
            std::fprintf(stderr, "  %s:%d: CHECK failed: %s\n", __FILE__,  \
                         __LINE__, #cond);                                 \
            ++::vrtest::failures();                                        \
        }                                                                  \
    } while (0)

#define CHECK_EQ(actual, expected)                                         \
    do {                                                                   \
        if (!((actual) == (expected))) {                                   \
            std::fprintf(stderr, "  %s:%d: CHECK_EQ failed: %s == %s\n",   \
                         __FILE__, __LINE__, #actual, #expected);          \
            ++::vrtest::failures();                                        \
        }                                                                  \
    } while (0)
