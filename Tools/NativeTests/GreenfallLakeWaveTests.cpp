#include "../../GreenfallLakeWave.h"

#include <cstdio>
#include <cstdlib>

using namespace GreenfallLake;

namespace {
void Check(bool condition, const char* description) {
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", description);
        std::exit(1);
    }
}
bool Near(float a, float b) { return std::fabs(a - b) < 0.00001f; }
}

int main() {
    WaveField ambient, left, right, both;
    left.Disturb(3, 4, 0.055f);
    right.Disturb(4, 5, 0.065f);
    both.Disturb(3, 4, 0.055f);
    both.Disturb(4, 5, 0.065f);
    Check(Near(both.Height(4, 4), ambient.Height(4, 4)), "future wave cannot affect point");
    for (int i = 0; i < 5; ++i) for (auto* f : {&ambient, &left, &right, &both}) f->Advance(0.1f);
    const float baseline = ambient.Height(4, 4);
    const float one = left.Height(4, 4), two = right.Height(4, 4);
    Check(!Near(one, baseline) && !Near(two, baseline), "both sources reach the sample");
    Check(Near(both.Height(4, 4), one + two - baseline), "interference is signed displacement on one mesh");
    Check(Near(both.Height(0, 4), ambient.Height(0, 4)) &&
        Near(both.Height(4, LengthMeters), ambient.Height(4, LengthMeters)), "all sources vanish at shore");
    Check(WidthMeters == 33 && LengthMeters == 24 && !WaterCell(FirstGridX, FirstGridZ) &&
        WaterCell(FirstGridX, FirstGridZ + 1) && !WaterCell(FirstGridX + CellsX, FirstGridZ + 1),
        "metre dimensions and matching stepped bank cells");
    Check(Near(left.Height(7, 4), ambient.Height(7, 4)), "far vertex remains ahead of the wave front");
    for (int i = 0; i < 36; ++i) for (auto* f : {&ambient, &both}) f->Advance(0.1f);
    Check(Near(both.Height(4, 4), ambient.Height(4, 4)), "waves expire to ordinary ambient mesh");
    for (int i = 0; i < 100; ++i) both.Disturb(4, 4, 0.25f);
    both.Advance(0.12f);
    Check(both.Height(4, 4) >= BedTopMeters && both.Height(4, 4) <= DockTopMeters,
        "overlapping disturbances cannot escape vertical bounds");

    WadeContact feet;
    Check(feet.Observe(-0.15f, ShoreTopMeters, 4, true) == Contact::None, "dry feet");
    Check(feet.Observe(0.18f, BedTopMeters, 4, true) == Contact::Entry, "enter by continuous motion");
    Check(feet.Observe(0.42f, BedTopMeters, 4, true) == Contact::None, "short step does not spam");
    Check(feet.Observe(0.86f, BedTopMeters, 4, true) == Contact::Step, "distance creates wade pulse");
    Check(feet.Observe(0.86f, BedTopMeters, 4, true) == Contact::None, "stand still");
    Check(feet.Observe(0.86f, 0.55f, 4, false) == Contact::None, "no air footsteps");
    Check(feet.Observe(0.90f, BedTopMeters, 4, true) == Contact::Landing, "separate stronger landing pulse");
    Check(feet.Observe(0.9f, DockTopMeters, 4, true) == Contact::None, "dry on elevated deck");
    Check(feet.Observe(5, BedTopMeters, 4, true) == Contact::None, "discontinuity does not fake stride");
    Check(feet.Observe(5.7f, BedTopMeters, 4, true) == Contact::Step, "movement resumes after discontinuity");
    Check(feet.Observe(0.22f, BedTopMeters, 4, true) == Contact::None, "return near bank");
    Check(feet.Observe(-0.1f, ShoreTopMeters, 4, true) == Contact::None, "exit without a water pulse");
    Check(feet.Observe(0.23f, BedTopMeters, 4, true) == Contact::Entry, "re-entry is repeatable");
    std::puts("GreenfallLake: 20 numerical/contact checks passed; no game runtime.");
}
