#include "../../CompanionFollowupFeedback.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace isekai::companion::feedback;

static void Require(bool test, const char* failure) {
    if (test) return;
    std::fprintf(stderr, "%s\n", failure);
    std::exit(1);
}

static uint32_t ReadLittleEndian(const Wave& wave, uint32_t start, uint32_t count) {
    uint32_t value = 0;
    for (uint32_t i = 0; i < count; ++i)
        value |= static_cast<uint32_t>(wave.bytes[start + i]) << (8 * i);
    return value;
}

int main() {
    constexpr Opening first{ 4, 11, 0, 20, 2, 1, 7, 1 };
    ObservedCue observed;
    Require(!observed.Acknowledge(.1f) && !observed.Release(80, 80), "unbound scene cannot generate feedback");
    Require(observed.Rebind(first) && !observed.Acknowledge(0.f), "offer alone is silent");
    Require(observed.Acknowledge(.24f) && !observed.Acknowledge(.18f), "acknowledgement is consumed once");
    Require(!observed.Pull(30, .27f) && !observed.Pull(0, .9f) && observed.Pull(30, .30f) && !observed.Pull(30, .7f),
        "pull must have its own native action and meaningful progress");
    Require(!observed.Release(0, 81) && !observed.Release(80, 81) && observed.Release(81, 81) &&
        !observed.Release(81, 81) && observed.Tracks(81) && !observed.Tracks(80), "exact arrow, including stale and duplicate releases");
    Require(!observed.Impact(80) && observed.Impact(81) && !observed.Impact(81) && !observed.Interrupt(),
        "positive actual impact is emitted once; other arrows and subsequent cancel cannot be confirmed");
    Require(!observed.Rebind(first) && !observed.Acknowledge(.24f), "new render frame is not a new opening");
    Require(observed.Rebind(Opening{4, 12, 0, 20, 2, 1, 7, 1}) && observed.Acknowledge(.24f) &&
        observed.Interrupt() && !observed.Interrupt() && !observed.Release(81, 81) && !observed.Impact(81),
        "new same-entity round does not replay release; interruption prevents delayed proof");
    Require(Stronger(Cue::Pull, Cue::Acknowledge) == Cue::Pull && Stronger(Cue::Interrupt, Cue::Release) == Cue::Release &&
        Stronger(Cue::Release, Cue::Impact) == Cue::Impact, "single voice prefers the most authoritative same-frame signal");
    for (bool reverse : {false, true}) {
        CueFramePlan frame{};
        frame.Record(Cue::Pull);
        frame.Record(reverse ? Cue::Impact : Cue::Release);
        frame.Record(reverse ? Cue::Release : Cue::Impact);
        frame.Record(Cue::Release);
        Require(frame.primary==Cue::Impact && frame.Additional()==Cue::Release,
            "same-frame exact release and impact preserve two timbres with impact first and no duplicate");
        frame.Record(Cue::JointImpact);
        Require(frame.primary==Cue::JointImpact && frame.Additional()==Cue::None,
            "joint confirmation does not inherit a small extra");
        frame={};
        frame.Record(Cue::Impact);
        Require(frame.Additional()==Cue::None,"a fresh frame cannot replay release");
        frame={};
        frame.Record(Cue::Release);
        frame.Record(Cue::Interrupt);
        Require(frame.primary==Cue::Release && frame.Additional()==Cue::None,
            "no impact fabricated for a release without damage");
    }

    constexpr ArrowImpactKey convergence{12,57,2,1,7,3};
    Require(ReserveConvergenceArrowFocus(true,convergence,{12,57,2,1,7,3}),
        "only the exact second companion arrow reserves the convergence light");
    Require(!ReserveConvergenceArrowFocus(false,convergence,convergence) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,58,2,1,7,3}) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,0,2,1,7,3}),
        "first, blocked, ordinary and unrelated arrows keep native feedback");
    Require(!ReserveConvergenceArrowFocus(true,convergence,{13,57,2,1,7,3}) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,57,2,2,7,3}) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,57,2,1,7,4}) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,57,8,1,7,3}) &&
        !ReserveConvergenceArrowFocus(true,convergence,{12,57,2,1,5,3}),
        "never reserve a replayed visit, entity generation or different target");

    constexpr PlayerArrowTrailKey acceptedArrow{1,0,14,3,2,1,4};
    Require(acceptedArrow.Matches({1,0,14,3,2,1,4}), "the birth and travel of the exact accepted CompanionPractice arrow share one source");
    Require(!acceptedArrow.Matches({1,0,0,3,2,1,4}) && !acceptedArrow.Matches({1,0,16,3,2,1,4}) &&
        !acceptedArrow.Matches({1,0,14,3,2,1,5}) && !acceptedArrow.Matches({1,0,14,3,2,2,4}) &&
        !acceptedArrow.Matches({1,0,14,3,7,1,4}) && !acceptedArrow.Matches({1,13,14,3,2,1,4}) &&
        !acceptedArrow.Matches({2,0,14,3,2,1,4}) && !acceptedArrow.Matches({1,0,14,5,2,1,4}) &&
        !PlayerArrowTrailKey{}.Matches({}) && !PlayerArrowTrailKey{0,0,14,3,2,1,4}.Matches({0,0,14,3,2,1,4}),
        "unregistered, companion, cancelled, unrelated and recycled arrows cannot enter the flight light comparison");

    Require(MakeCueWave(Cue::None).samples == 0, "no audio is emitted for no cue");
    for (const Cue cue : {Cue::Acknowledge, Cue::Pull, Cue::Interrupt, Cue::Release, Cue::Impact, Cue::JointImpact}) {
        const Wave wave = MakeCueWave(cue);
        Require(wave.samples >= 1900 && wave.samples <= Wave::kMaxSamples, "bounded cue length");
        Require(std::memcmp(wave.bytes.data(), "RIFF", 4) == 0 && std::memcmp(wave.bytes.data()+8, "WAVEfmt ", 8) == 0 &&
            std::memcmp(wave.bytes.data()+36, "data", 4) == 0, "actual RIFF PCM structure");
        Require(ReadLittleEndian(wave, 4, 4) == 36u + wave.samples * 2u && ReadLittleEndian(wave, 16, 4) == 16 &&
            ReadLittleEndian(wave, 20, 2) == 1 && ReadLittleEndian(wave, 22, 2) == 1 &&
            ReadLittleEndian(wave, 24, 4) == Wave::kRate && ReadLittleEndian(wave, 28, 4) == Wave::kRate * 2 &&
            ReadLittleEndian(wave, 32, 2) == 2 && ReadLittleEndian(wave, 34, 2) == 16 &&
            ReadLittleEndian(wave, 40, 4) == wave.samples * 2, "valid short mono 24 kHz signed 16-bit lengths and format");
        Require(ReadLittleEndian(wave, Wave::kHeader, 2) == 0 &&
            ReadLittleEndian(wave, Wave::kHeader + (wave.samples - 1) * 2u, 2) == 0, "starts and ends silent to avoid clicks");
        bool nonzero = false;
        for (uint32_t i = 1; i < wave.samples - 1; ++i) {
            const uint32_t sample = ReadLittleEndian(wave, Wave::kHeader + i * 2u, 2);
            const uint32_t amplitude = sample > 32767u ? 65536u - sample : sample;
            nonzero |= amplitude > 200;
            Require(amplitude <= 9000, "bounded near-field cue peak");
        }
        Require(nonzero, "each cue renders an actual audible waveform, not an empty stub");
    }
    std::puts("PASS CompanionFollowupFeedback: exact source/one-shot/reset, priority, bounded RIFF PCM for 6 original cues");
}
