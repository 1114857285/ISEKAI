#pragma once
// AI_NAV_PHYSICS_PARALLEL. One loop over thousands of like things, shared by
// the cores. Since the solver went to the GPU all that is left on the CPU ran
// on the main thread alone, and in the three seconds after a quarter of the
// city is blown up that was what the frame waited for.
//
// The rule that keeps results the same on any machine: lanes only compute, each
// into its own things; what goes into a common list is put there afterwards by
// the caller, lane after lane, in the order of the plain loop.
//
// The threads are those of Windows' own pool, through the standard library
// (std::execution::par), so nothing of ours spins or has to be shut down.
// DX12_CROWN_THREADS=1 runs everything on the caller; otherwise two threads are
// left to the renderer, the driver and the sound.
#include <algorithm>
#include <cstddef>
#include <cstdlib>
#include <execution>
#include <numeric>
#include <thread>
#include <vector>

namespace Phys {
inline unsigned ParallelLanes() {
    static const unsigned lanes = [] {
        const unsigned cores = std::max(1u, std::thread::hardware_concurrency());
        unsigned n = std::min(64u, cores > 3u ? cores - 2u : cores);
        char* v = nullptr; std::size_t size = 0;
        if (_dupenv_s(&v, &size, "DX12_CROWN_THREADS") == 0 && v) n = unsigned(std::clamp(std::atoi(v), 1, 64));
        std::free(v);
        return n;
    }();
    return lanes;
}
// How many lanes n things take when one should have at least `grain`.
inline std::size_t LanesFor(std::size_t n, std::size_t grain) {
    return std::clamp<std::size_t>(n / std::max<std::size_t>(1, grain), 1, ParallelLanes());
}
// f(lane, begin, end) for each lane; returns when all are done.
template <class F>
void Parallel(std::size_t n, std::size_t grain, F&& f) {
    const std::size_t lanes = LanesFor(n, grain);
    if (lanes < 2) { if (n) f(std::size_t(0), std::size_t(0), n); return; }
    std::size_t ids[64];   // as many as ParallelLanes can say
    std::iota(ids, ids + lanes, std::size_t(0));
    std::for_each(std::execution::par, ids, ids + lanes, [&](std::size_t k) { f(k, n * k / lanes, n * (k + 1) / lanes); });
}
// Give it an order without ties and the result is the same on any machine.
template <class I, class C>
void ParallelSort(I first, I last, C before) {
    if (last - first < 4096 || ParallelLanes() < 2) std::sort(first, last, before);
    else std::sort(std::execution::par, first, last, before);
}
} // namespace Phys
