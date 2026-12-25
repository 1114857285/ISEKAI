#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace isekai::character {

// Presentation policy. This type only chooses how much of the incoming pose
// to display; no clock, event, or gameplay state is advanced here.
enum class AnimationLane : uint8_t { Locomotion, Context, Action, Support, Hit, Death, Revive };

struct CharacterBracePoseTargets {
    float shield = 0.f;
    float procedural = 0.f;
};

// The shield-contact sampler and the authored guard layer use the same pose.
inline constexpr float RaisedShieldPoseWeight(float pulseFraction) {
    return .96f - .26f * std::clamp(pulseFraction, 0.f, 1.f);
}

// The procedural proxy can still show tension from a cast or light recoil.
// Neither is an authorization to borrow the left arm's real shield pose.
inline constexpr CharacterBracePoseTargets CharacterBraceTargets(
    bool shieldRaised, float pulseFraction, bool casting, float hit) {
    if (shieldRaised) {
        const float weight = RaisedShieldPoseWeight(pulseFraction);
        return {weight, weight};
    }
    return {0.f, (std::max)(casting ? .32f : 0.f, hit * .22f)};
}

struct AnimationPresentationIdentity {
    uint64_t worldEpoch = 0;
    uint64_t deploymentRevision = 0;
    uint64_t bindingRevision = 0;
    uint32_t generation = 0;

    constexpr bool operator==(const AnimationPresentationIdentity& rhs) const {
        return worldEpoch == rhs.worldEpoch && deploymentRevision == rhs.deploymentRevision &&
            bindingRevision == rhs.bindingRevision && generation == rhs.generation;
    }
};

struct AnimationStateKey {
    AnimationLane lane = AnimationLane::Locomotion;
    uint16_t family = 0;
    uint16_t clipSlot = 0;
    uint32_t serial = 0;

    constexpr bool operator==(const AnimationStateKey& rhs) const {
        return lane == rhs.lane && family == rhs.family && clipSlot == rhs.clipSlot && serial == rhs.serial;
    }
};

struct AnimationTransitionInput {
    AnimationPresentationIdentity identity{};
    AnimationStateKey key{};
    double presentationSeconds = 0.0;
    float requestedBlendSeconds = 0.0f;
    float actionSeconds = 0.0f;
    // For action/support lanes, transition may never outlast this authority
    // boundary even on large rendered steps or late entry from culling.
    float exactPoseFromSeconds = 0.0f;
};

struct AnimationTransitionPlan {
    bool capturePreviousOutput = false;
    float targetWeight = 1.0f;
};

struct AnimationTransitionState {
    bool initialized = false;
    AnimationPresentationIdentity identity{};
    AnimationStateKey key{};
    double lastSampleSeconds = 0.0;
    double transitionStartSeconds = 0.0;
    float transitionStartActionSeconds = 0.0f;
    float transitionSeconds = 0.0f;

    [[nodiscard]] AnimationTransitionPlan Sample(const AnimationTransitionInput& input) {
        const double now = input.presentationSeconds;
        if (!std::isfinite(now)) {
            *this = {};
            return {};
        }
        if (!initialized || !(identity == input.identity) || now < lastSampleSeconds ||
            now - lastSampleSeconds > 0.25) {
            *this = {};
            initialized = true;
            identity = input.identity;
            key = input.key;
            lastSampleSeconds = transitionStartSeconds = now;
            return {};
        }

        const bool contactLane = input.key.lane == AnimationLane::Action ||
            input.key.lane == AnimationLane::Support;
        const float remainingToContact = contactLane &&
            std::isfinite(input.actionSeconds) && std::isfinite(input.exactPoseFromSeconds)
            ? (std::max)(0.0f, input.exactPoseFromSeconds - input.actionSeconds) : 0.0f;
        bool capture = false;
        if (!(key == input.key)) {
            key = input.key;
            transitionStartSeconds = now;
            transitionStartActionSeconds = contactLane ? input.actionSeconds : 0.0f;
            transitionSeconds = std::isfinite(input.requestedBlendSeconds)
                ? std::clamp(input.requestedBlendSeconds, 0.0f, 0.24f) : 0.0f;
            if (contactLane) transitionSeconds = (std::min)(transitionSeconds, remainingToContact);
            capture = transitionSeconds > 0.0f;
        }
        lastSampleSeconds = now;
        if (contactLane && remainingToContact <= 0.0f) transitionSeconds = 0.0f;
        if (transitionSeconds <= 0.0f) return {};
        const float blendElapsed = contactLane
            ? input.actionSeconds - transitionStartActionSeconds
            : static_cast<float>(now - transitionStartSeconds);
        const float t = std::clamp(blendElapsed / transitionSeconds, 0.0f, 1.0f);
        if (t >= 1.0f) {
            transitionSeconds = 0.0f;
            return {};
        }
        return { capture, t * t * (3.0f - 2.0f * t) };
    }
};

} // namespace isekai::character
