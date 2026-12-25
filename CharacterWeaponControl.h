#pragma once

#include <algorithm>
#include <cmath>

namespace isekai::character::weapon {
// Input selects intent; this policy only governs the pre-release phase. The
// CharacterBase action clock, socket sampler and projectile system own fire.
struct BowDraw {
    bool active = false;           // retained through the committed recovery
    bool releaseRequested = false;
    float heldSeconds = 0.f;
    int sidestepDirection = 0;     // left/right in the current aim basis
    float sidestepRemaining = 0.f;
    float sidestepFrameSeconds = 0.f;
    bool sidestepRequestedLastStep = false;

    constexpr bool Waiting(bool contactConsumed) const { return active && !contactConsumed; }
    constexpr void Begin(bool releaseAlreadyReceived) { *this = {true, releaseAlreadyReceived}; }
};

inline constexpr float kFullDrawSeconds = .66f;
inline constexpr float kTapPoseFraction = .34f;
inline constexpr float kDrawWalkScale = .59f;
inline constexpr float kReleaseWalkScale = .73f;
inline constexpr float kShieldWalkScale = .62f;
inline constexpr float kFacingResponse = 16.f;
inline constexpr float kDrawStaminaPerSecond = 5.f;
inline constexpr float kBowSidestepSeconds = .20f;
inline constexpr float kBowSidestepSpeedScale = 1.32f;
inline constexpr float kBowSidestepStaminaCost = 10.f;
inline constexpr float kShieldSwordContactStop = .060f;
inline constexpr float kFullDrawContactStop = .045f;

inline float Charge(const BowDraw& draw) {
    return std::clamp(draw.heldSeconds / kFullDrawSeconds, 0.f, 1.f);
}

inline float BowLaunchSpeed(float fullDrawSpeed, float charge) {
    // This is actual initial velocity; existing gravity, target collision and
    // obstruction govern both shots, without a mode-specific range override.
    constexpr float kTapSpeedFraction = .73f;
    return fullDrawSpeed * (kTapSpeedFraction + (1.f - kTapSpeedFraction) * std::clamp(charge, 0.f, 1.f));
}

enum class BowFootwork { Walk, Left, Right, Cancel };

inline BowFootwork ReadBowFootwork(float x, float y, bool brisk, bool dodge) {
    if (dodge) return BowFootwork::Cancel;
    if (!brisk || (std::abs(x) < .20f && std::abs(y) < .20f)) return BowFootwork::Walk;
    if (std::abs(y) >= .20f) return BowFootwork::Cancel;
    return x < 0.f ? BowFootwork::Left : BowFootwork::Right;
}

inline bool TryBeginBowSidestep(BowDraw& draw, BowFootwork footwork, bool stillHeld, bool canSpendStamina) {
    const bool requested = footwork == BowFootwork::Left || footwork == BowFootwork::Right;
    const bool newPress = requested && !draw.sidestepRequestedLastStep;
    draw.sidestepRequestedLastStep = requested;
    if (!newPress || !draw.active || draw.releaseRequested || !stillHeld || !canSpendStamina ||
        draw.sidestepRemaining > 0.f) return false;
    draw.sidestepDirection = footwork == BowFootwork::Left ? -1 : 1;
    draw.sidestepRemaining = kBowSidestepSeconds;
    return true;
}

inline void TickBowSidestep(BowDraw& draw, float actionStepSeconds) {
    draw.sidestepFrameSeconds = (std::min)(draw.sidestepRemaining, (std::max)(0.f, actionStepSeconds));
    draw.sidestepRemaining -= draw.sidestepFrameSeconds;
}

struct DrawStep { float advance = 0.f; };

inline DrawStep AdvanceDraw(BowDraw& draw, bool held, bool released, float stepSeconds,
    float actionTime, float contactTime) {
    if (!draw.active) return {};
    draw.releaseRequested |= released;
    if (stepSeconds <= 0.f) return {};
    if (held && !draw.releaseRequested) {
        const float chargeSeconds = (std::max)(0.f, stepSeconds - draw.sidestepFrameSeconds);
        draw.heldSeconds = (std::min)(kFullDrawSeconds, draw.heldSeconds + chargeSeconds);
    }
    if (contactTime <= 0.f) return {draw.releaseRequested ? stepSeconds : 0.f};
    const float untilContact = (std::max)(0.f, contactTime - actionTime);
    // A tap still gets a short nock/pull. A held draw is never allowed to
    // cross the contact marker, even for a large simulation step.
    if (draw.releaseRequested && actionTime + stepSeconds >= contactTime * kTapPoseFraction)
        return {(std::max)(stepSeconds, untilContact + .0001f)};
    const float holdAt = contactTime * .995f;
    return {(std::min)(stepSeconds, (std::max)(0.f, holdAt - actionTime))};
}

inline constexpr bool MayReturnToGuard(bool guardRequested, bool eligibleCut, bool cancelWindow,
    bool contactConsumed, float activeRemaining, bool anotherActionRequested) {
    return guardRequested && eligibleCut && cancelWindow && contactConsumed &&
        activeRemaining <= 0.f && !anotherActionRequested;
}
} // namespace isekai::character::weapon
