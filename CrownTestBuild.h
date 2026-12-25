#pragma once
// AI_NAV_CROWN_TEST_BUILD
// Test build switch. Play-Test.cmd builds the latest code into x64\Test and
// starts it with DX12_TEST_BUILD=1. New, not yet accepted features (for now:
// the GPU rigid solver, P0-2/P0-3) turn on only when this is set, so the
// ordinary Release (Play-CrownCity.cmd) keeps the accepted behaviour.
#include <cstdlib>

namespace Crown {
inline bool TestBuild() {
    static const bool on = [] {
        char* v = nullptr;
        size_t n = 0;
        const bool set = _dupenv_s(&v, &n, "DX12_TEST_BUILD") == 0 && v && v[0] == '1';
        std::free(v);
        return set;
    }();
    return on;
}
} // namespace Crown
