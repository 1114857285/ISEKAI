#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace isekai::companion::feedback {

enum class Cue : uint8_t { None, Acknowledge, Pull, Interrupt, Release, Impact, JointImpact };

struct Opening {
    uint64_t worldEpoch = 0, round = 0, visit = 0;
    uint32_t openingSerial = 0, nia = 0, niaGeneration = 0, target = 0, targetGeneration = 0;
    constexpr bool operator==(const Opening& rhs) const {
        return worldEpoch == rhs.worldEpoch && round == rhs.round && visit == rhs.visit &&
            openingSerial == rhs.openingSerial && nia == rhs.nia && niaGeneration == rhs.niaGeneration &&
            target == rhs.target && targetGeneration == rhs.targetGeneration;
    }
};

// Presentation is an idempotent observer: a phase may remain visible for many
// render frames, or the simulation can pass through two phases in one frame.
struct ObservedCue {
    Opening opening{};
    uint64_t arrow = 0;
    bool called = false, pulled = false, interrupted = false, hit = false;

    constexpr bool Rebind(Opening next) {
        if (opening == next) return false;
        *this = {};
        opening = next;
        return true;
    }
    constexpr bool Acknowledge(float seconds) {
        if (!opening.round || called || !(seconds > 0.f)) return false;
        called = true;
        return true;
    }
    constexpr bool Pull(uint32_t action, float progress) {
        if (!opening.round || pulled || interrupted || arrow || !action || !(progress >= .28f)) return false;
        pulled = true;
        return true;
    }
    constexpr bool Release(uint64_t actual, uint64_t expected) {
        if (!opening.round || arrow || interrupted || !actual || actual != expected) return false;
        arrow = actual;
        return true;
    }
    constexpr bool Tracks(uint64_t actual) const { return actual && actual == arrow; }
    constexpr bool Impact(uint64_t actual) {
        if (!Tracks(actual) || interrupted || hit) return false;
        hit = true;
        return true;
    }
    constexpr bool Interrupt() {
        if (interrupted || hit || !(called || pulled || arrow)) return false;
        interrupted = true;
        return true;
    }
};

constexpr Cue Stronger(Cue first, Cue second) { return first < second ? second : first; }

struct CueFramePlan {
    Cue primary = Cue::None;
    bool hasRelease = false;

    constexpr void Record(Cue cue) {
        primary = Stronger(primary, cue);
        hasRelease = hasRelease || cue == Cue::Release;
    }
    // Both were admitted by the same exact-projectile observer. A short
    // flight can release and hit in one rendered frame; keep the launch if
    // the output has a spare voice, without delaying the real contact.
    constexpr Cue Additional() const { return primary == Cue::Impact && hasRelease ? Cue::Release : Cue::None; }
};

inline constexpr char kReleaseLabel[] = "NiaFollowupArrowRelease";
inline constexpr char kPulseGraph[] = "Res/Effects/nia_followup_pulse.dxvfx";

struct ArrowImpactKey {
    uint64_t visit = 0, projectile = 0;
    uint32_t actor = 0, actorGeneration = 0, target = 0, targetGeneration = 0;
    constexpr bool Matches(const ArrowImpactKey& other) const {
        return projectile && projectile == other.projectile && visit == other.visit &&
            actor && actor == other.actor && actorGeneration && actorGeneration == other.actorGeneration &&
            target && target == other.target && targetGeneration && targetGeneration == other.targetGeneration;
    }
};

// Only the matching real arrow on a completed second beat shares emphasis
// with the convergence graph. Its sparks and the target's reaction stay active.
constexpr bool ReserveConvergenceArrowFocus(bool completedSecondArrow, const ArrowImpactKey& bound,
    const ArrowImpactKey& incoming) {
    return completedSecondArrow && bound.Matches(incoming);
}

struct PlayerArrowTrailKey {
    uint64_t round = 0, visit = 0, projectile = 0;
    uint32_t opening = 0, actor = 0, generation = 0, action = 0;
    constexpr bool Matches(const PlayerArrowTrailKey& other) const {
        // CompanionPractice has visit zero by contract, and its real round
        // and opening IDs provide the additional lifetime boundary.
        return round && round == other.round && visit == other.visit && projectile && projectile == other.projectile &&
            opening && opening == other.opening &&
            actor && actor == other.actor && generation && generation == other.generation &&
            action && action == other.action;
    }
};

struct Wave {
    static constexpr uint32_t kRate = 24000;
    static constexpr uint32_t kHeader = 44;
    static constexpr uint32_t kMaxSamples = 3000;
    alignas(4) std::array<uint8_t, kHeader + 2u * kMaxSamples> bytes{};
    uint32_t samples = 0;
};

inline Wave MakeCueWave(Cue cue) {
    // Original, short mono PCM accents: rising small acknowledgement,
    // tension, woody pluck, clear impact, and a lower restrained release.
    struct Shape { float seconds, low, high, friction, tone, gain; };
    const Shape spec = [&]() -> Shape {
        switch (cue) {
        case Cue::Acknowledge: return {.090f, 440.f, 600.f, .02f, .94f, .13f};
        case Cue::Pull:        return {.090f, 205.f, 290.f, .41f, .58f, .11f};
        case Cue::Interrupt:   return {.080f, 240.f, 122.f, .28f, .76f, .10f};
        case Cue::Release:     return {.110f, 425.f, 172.f, .32f, .82f, .20f};
        case Cue::Impact:      return {.120f, 336.f, 194.f, .32f, .90f, .22f};
        case Cue::JointImpact: return {.125f, 185.f, 89.f, .56f, .96f, .27f};
        default:               return {0.f, 0.f, 0.f, 0.f, 0.f, 0.f};
        }
    }();
    Wave wave{};
    wave.samples = static_cast<uint32_t>(spec.seconds * Wave::kRate + .5f);
    if (!wave.samples) return wave;
    const auto word = [&](uint32_t offset, uint32_t value, uint32_t size) {
        for (uint32_t b = 0; b < size; ++b)
            wave.bytes[offset + b] = static_cast<uint8_t>(value >> (8u * b));
    };
    const auto tag = [&](uint32_t offset, const char* text) {
        for (uint32_t i = 0; i < 4; ++i) wave.bytes[offset + i] = static_cast<uint8_t>(text[i]);
    };
    tag(0, "RIFF"); word(4, 36u + wave.samples * 2u, 4); tag(8, "WAVE"); tag(12, "fmt ");
    word(16, 16, 4); word(20, 1, 2); word(22, 1, 2); word(24, Wave::kRate, 4);
    word(28, Wave::kRate * 2u, 4); word(32, 2, 2); word(34, 16, 2);
    tag(36, "data"); word(40, wave.samples * 2u, 4);
    uint32_t noise = 0x3ea6d15bu + static_cast<uint32_t>(cue);
    float phase = 0.f, filteredNoise = 0.f;
    for (uint32_t i = 0; i < wave.samples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(wave.samples - 1);
        const float hz = spec.low + (spec.high - spec.low) * t;
        phase += hz * (6.28318530718f / static_cast<float>(Wave::kRate));
        noise ^= noise << 13u; noise ^= noise >> 17u; noise ^= noise << 5u;
        const float source = static_cast<float>(noise & 65535u) * (2.f / 65535.f) - 1.f;
        filteredNoise += (source - filteredNoise) * .32f;
        const float envelope = (std::min)(1.f, t * 30.f) * (1.f - t) * std::exp(-3.8f * t);
        const float tone = .74f * std::sin(phase) + .19f * std::sin(2.04f * phase) + .07f * std::sin(3.1f * phase);
        const float sample = spec.gain * envelope * (spec.tone * tone + spec.friction * filteredNoise);
        const int16_t pcm = static_cast<int16_t>(std::clamp(sample, -1.f, 1.f) * 32767.f);
        word(Wave::kHeader + i * 2u, static_cast<uint16_t>(pcm), 2);
    }
    return wave;
}

} // namespace isekai::companion::feedback
