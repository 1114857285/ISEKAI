#include "../../CharacterWeaponControl.h"

#include <cstdlib>
#include <cstdio>

using namespace isekai::character::weapon;

static void Require(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "%s\n", message);
        std::exit(1);
    }
}

static void VerifyStepRate(float step) {
    constexpr float contact = .24f;
    BowDraw draw;
    draw.Begin(false);
    float t = 0.f;
    for (float held = 0.f; held < 1.6f; held += step) {
        t += AdvanceDraw(draw, true, false, step, t, contact).advance;
        Require(t < contact, "holding must never emit an arrow");
    }
    Require(Charge(draw) == 1.f, "large hold saturates");
    Require(t + AdvanceDraw(draw, false, true, step, t, contact).advance > contact,
        "full draw must release in the next simulation step");

    draw.Begin(true); // the down/up edges arrived before the next simulation tick
    t = 0.f;
    float timeToContact = 0.f;
    while (t < contact && timeToContact < 1.f) {
        t += AdvanceDraw(draw, false, false, step, t, contact).advance;
        timeToContact += step;
    }
    Require(t > contact && timeToContact <= contact * kTapPoseFraction + step + .001f,
        "tap release is retained and only plays a brief nock");
    Require(Charge(draw) == 0.f, "tap does not inherit another shot's charge");
    Require(draw.Waiting(false) && !draw.Waiting(true), "consumed release cannot remain in draw phase");
    draw = {}; // simulations cancel this state before considering an up edge
    Require(!draw.Waiting(false), "cancelled draw has no pending release");
}

static void VerifyFootwork(float step) {
    constexpr float contact = .24f;
    BowDraw draw;
    draw.Begin(false);
    draw.heldSeconds = .33f;
    const float before = Charge(draw);
    Require(ReadBowFootwork(-1.f, 0.f, false, false) == BowFootwork::Walk, "unmodified lateral input is a walk");
    Require(ReadBowFootwork(0.f, 0.f, true, false) == BowFootwork::Walk, "pressing sprint first does not drop the draw");
    Require(ReadBowFootwork(-1.f, -.8f, true, false) == BowFootwork::Cancel, "diagonal sprint withdraws the bow");
    Require(ReadBowFootwork(0.f, -1.f, true, false) == BowFootwork::Cancel, "backward sprint withdraws the bow");
    Require(ReadBowFootwork(1.f, 0.f, true, true) == BowFootwork::Cancel, "ordinary dodge wins over a sprint sidestep");
    const auto right = ReadBowFootwork(1.f, 0.f, true, false);
    Require(!TryBeginBowSidestep(draw, right, true, false), "insufficient stamina cannot start a brisk step");
    Require(!TryBeginBowSidestep(draw, right, true, true), "recovering stamina while held is not another press");
    Require(!TryBeginBowSidestep(draw, BowFootwork::Walk, true, true), "neutral cannot spend stamina");
    Require(TryBeginBowSidestep(draw, right, true, true) && draw.sidestepDirection == 1,
        "a fresh affordable right sidestep starts once");
    float elapsed = 0.f, burst = 0.f, animationTime = .18f;
    while (draw.sidestepRemaining > 0.f) {
        Require(!TryBeginBowSidestep(draw, right, true, true), "held direction cannot repeat the sidestep");
        TickBowSidestep(draw, step);
        burst += draw.sidestepFrameSeconds;
        elapsed += step;
        animationTime += AdvanceDraw(draw, true, false, step, animationTime, contact).advance;
        Require(animationTime < contact, "a sidestep must not fire the arrow");
    }
    Require(std::abs(burst - kBowSidestepSeconds) <= .00001f, "sidestep duration is independent of fixed step rate");
    Require(std::abs(draw.heldSeconds - (.33f + elapsed - burst)) <= .00001f && Charge(draw) >= before,
        "sidestep preserves charge and charges only uncovered frame time");
    Require(!TryBeginBowSidestep(draw, right, true, true), "held direction cannot repeat after the brisk step ends");
    TryBeginBowSidestep(draw, BowFootwork::Walk, true, true);
    Require(TryBeginBowSidestep(draw, ReadBowFootwork(-1.f, 0.f, true, false), true, true) && draw.sidestepDirection == -1,
        "a deliberate new left sidestep can follow the first");
    TickBowSidestep(draw, step);
    const float finalCharge = Charge(draw);
    Require(animationTime + AdvanceDraw(draw, false, true, step, animationTime, contact).advance > contact &&
        Charge(draw) == finalCharge, "ordinary release during a sidestep uses the preserved charge");
    draw = {}; // simulate Q/sprint before an up edge reaches the contact clock
    Require(AdvanceDraw(draw, false, true, step, animationTime, contact).advance == 0.f && !draw.releaseRequested,
        "a release edge after withdrawal is discarded rather than firing");
}

int main() {
    for (const float step : {1.f / 30.f, 1.f / 60.f, 1.f / 144.f, .10f}) {
        VerifyStepRate(step);
        VerifyFootwork(step);
    }
    Require(BowLaunchSpeed(16.f, 0.f) < BowLaunchSpeed(16.f, .5f) &&
        BowLaunchSpeed(16.f, .5f) < BowLaunchSpeed(16.f, 1.f) && BowLaunchSpeed(16.f, 1.f) == 16.f,
        "quick, partial and full shots have distinct physical launch velocities");
    Require(MayReturnToGuard(true, true, true, true, 0.f, false), "guard may follow contact in recovery");
    Require(!MayReturnToGuard(true, true, true, true, .01f, false), "guard cannot erase an active swing");
    Require(!MayReturnToGuard(true, true, false, true, 0.f, false), "guard cannot erase committed recovery");
    Require(!MayReturnToGuard(true, true, true, false, 0.f, false), "guard cannot skip unconsumed contact");
    Require(!MayReturnToGuard(true, true, true, true, 0.f, true), "continue attack overrides return to guard");
    Require(!MayReturnToGuard(true, false, true, true, 0.f, false), "other actions must explicitly opt in");
    std::puts("PASS CharacterWeaponControl: 4 step rates, hold, tap, cancel, bow footwork and ballistics, guard recovery and precedence");
}
