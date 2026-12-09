#include <cstdio>

#include "harness.hpp"

int main() {
    int run = 0;
    for (const auto& c : vrtest::registry()) {
        const int before = vrtest::failures();
        c.fn();
        const bool ok = vrtest::failures() == before;
        std::printf("[%s] %s\n", ok ? "PASS" : "FAIL", c.name);
        ++run;
    }
    std::printf("%d tests, %d failing check(s)\n", run, vrtest::failures());
    return vrtest::failures() == 0 ? 0 : 1;
}
