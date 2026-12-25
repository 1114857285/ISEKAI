#pragma once
// AI_NAV_SHARED_SIMULATION_CLOCK. The world advances by whole 120 Hz ticks.
// A displayed frame can retire at most two contact steps. Extra wall time
// is slow motion, never a backlog to run through on the next frame.
#include <algorithm>
#include <cmath>

namespace Phys {
struct FrameTime {
    float motion = 0;  // continuous input / camera time
    float world = 0;   // one grant shared by terrain, water and contacts
};

struct FrameClock {
    static constexpr double tick = 1.0 / 120.0;
    static constexpr unsigned maxSteps = 2;
    struct Batch {
        unsigned width[maxSteps]{};
        unsigned count = 0;
        unsigned Ticks() const { return width[0] + width[1]; }
    } due;
    double fraction = 0; // ticks toward the next step, for display interpolation

    // The first GPU result may already be in flight at the preceding rate.
    // A body held for an edit reserves its original steps until publication.
    // The same ticks must never be issued to soil or water a second time.
    FrameTime Grant(float wall, unsigned rate, unsigned inFlight) {
        if (!(wall > 0) || !std::isfinite(wall)) return {};
        const unsigned first = inFlight ? inFlight : rate;
        const unsigned budget = (std::min)(4u, first + rate);
        const double seconds = (std::min)(double(wall), budget * tick);
        const unsigned reserved = due.Ticks();
        double credit = fraction + seconds / tick;
        while (due.count < maxSteps) {
            const unsigned n = due.count ? rate : first;
            if (due.Ticks() + n > budget || credit + 1e-7 < n) break;
            due.width[due.count++] = n;
            credit -= n;
        }
        // Discard only time that cannot be serviced within this frame's
        // grant. A sub-step phase is not a debt, including across rate changes.
        const unsigned next = due.count ? rate : first;
        fraction = std::fmod((std::max)(0., credit), double(next));
        return {float(seconds), float((due.Ticks() - reserved) * tick)};
    }
};
} // namespace Phys
