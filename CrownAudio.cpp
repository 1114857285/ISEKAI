#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "CrownAudio.h"
#include "CrownPlay.h"
#include <Windows.h>
#include <xaudio2.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <new>

#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

namespace CrownCity {
namespace {
enum class Cue : U { Gather, Cast, Rush, Strike, Quake, Crack, Fall, Thunder, Ice, Flame, Gale, Shower, Count };
constexpr U rate = 24000, block = rate / 50;
constexpr float tau = 6.28318530718f;
float Unit(float x) { return std::clamp(x, 0.f, 1.f); }
float Wave(float cycles) { return std::sin(tau * cycles); }

struct Clip {
    std::array<float, 2 * rate> sample{};
    std::array<float, 2 * rate / block> remainingPeak{};
    U count = 0;

    XAUDIO2_BUFFER Buffer(bool loop) const {
        XAUDIO2_BUFFER b{};
        b.Flags = XAUDIO2_END_OF_STREAM;
        b.AudioBytes = count * sizeof(float);
        b.pAudioData = reinterpret_cast<const BYTE*>(sample.data());
        if (loop) b.LoopCount = XAUDIO2_LOOP_INFINITE;
        return b;
    }
};

// Synthesize once at stage creation. Each band is a difference between
// adjacent low-pass filters driven by the same deterministic noise.
void MakeClip(Clip& clip, Cue cue) {
    constexpr U ms[]{1000, 370, 610, 730, 1270, 870, 1710, 1990, 940, 1600, 1600, 1600};
    static_assert(std::size(ms) == U(Cue::Count));
    clip.count = ms[U(cue)] * (rate / 1000);
    U seed = 11521u + 719u * U(cue);
    auto random = [&]() { seed = Fracture::Hash(seed + 1u); return float(seed & 65535u) / 65535.f; };
    float low = 0, bass = 0, mid = 0, high = 0;
    for (U i = 0; i < clip.count; ++i) {
        const float t = float(i) / rate, u = float(i) / float(clip.count);
        const float noise = 2.f * random() - 1.f;
        low += .007f * (noise - low);
        bass += .038f * (noise - bass);
        mid += .15f * (noise - mid);
        high += .59f * (noise - high);
        const float rumble = (bass - low) * 9.f, gust = (mid - bass) * 5.f;
        const float grit = (high - mid) * 2.f;
        auto thump = [&](float delay, float hz, float drop, float decay) {
            const float age = std::max(0.f, t - delay);
            const float phase = hz * age + drop * (1.f - std::exp(-34.f * age)) / 34.f;
            return Unit(age * 180.f) * std::exp(-age * decay) *
                (.73f * Wave(phase) + .30f * Wave(1.93f * phase) + .28f * rumble);
        };
        float x = 0;
        switch (cue) {
        case Cue::Gather:
            // Integer cycles, including the modulation, make the loop seamless.
            x = (.57f * Wave(86*t) + .26f * Wave(173*t) + .14f * Wave(257*t + .08f*Wave(3*t))
                + .055f * Wave(607*t)) * (.84f + .16f * Wave(5*t));
            break;
        case Cue::Cast:
            x = thump(0, 89, 172, 13) + (.52f * gust + .21f * grit) * std::exp(-t * 12)
                + .25f * Wave(510*t - 525*t*t) * std::exp(-t * 15);
            break;
        case Cue::Rush:
            x = (rumble + .51f * gust + .14f * grit) * Unit(t * 14) * (1.f - u)
                + .7f * thump(.034f, 65, 76, 6);
            break;
        case Cue::Strike:
            x = thump(0, 60, 116, 6.5f) + .39f * thump(.068f, 47, 39, 8)
                + (.45f * grit + .63f * gust) * std::exp(-t * 37);
            break;
        case Cue::Quake:
            x = thump(0, 43, 162, 4.3f) + .65f * thump(.115f, 52, 60, 5.1f)
                + .53f * rumble * std::exp(-t * 2.9f) + .71f * gust * std::exp(-t * 21);
            break;
        case Cue::Crack:
            x = .55f * gust * std::exp(-t * 8) + grit * std::exp(-t * 53);
            break;
        case Cue::Fall:
            x = thump(0, 50, 91, 5) + .77f * thump(.15f, 39, 63, 4.4f)
                + .58f * thump(.39f, 55, 44, 4.7f)
                + (.61f * rumble + .34f * gust) * std::exp(-t * 2.6f);
            break;
        // AI_NAV_CROWN_ELEMENTS. The channel tears, then its far ends arrive.
        case Cue::Thunder:
            x = (1.5f * grit + 1.2f * gust) * std::exp(-t * 19) + thump(.010f, 52, 210, 5.2f)
                + .75f * grit * std::exp(-std::abs(t - .085f) * 60) + .55f * grit * std::exp(-std::abs(t - .15f) * 44)
                + rumble * (.95f * std::exp(-std::abs(t - .33f) * 4.5f) + .70f * std::exp(-std::abs(t - .72f) * 5.f)
                          + .52f * std::exp(-std::abs(t - 1.2f) * 4.f)) + .20f * gust * std::exp(-t * 2.2f);
            break;
        case Cue::Ice:
            x = (.9f * grit + .3f * gust) * std::exp(-t * 46) + .55f * thump(0, 96, 60, 17)
                + .22f * Wave(1150*t - 900*t*t) * std::exp(-t * 17);      // the ring that runs through a sheet
            break;
        case Cue::Flame:
            x = 1.05f * rumble * (.75f + .25f * Wave(5*t/1.6f)) + .42f * gust * (.7f + .3f * Wave(3*t/1.6f + .2f)) + .05f * grit;
            break;
        case Cue::Gale:
            x = (.95f * gust + .5f * rumble) * (.70f + .22f * Wave(2*t/1.6f) + .08f * Wave(5*t/1.6f)) + .05f * grit;
            break;
        case Cue::Shower:
            x = .62f * grit + .16f * gust;
            break;
        default: break;
        }
        clip.sample[i] = x;
    }
    const bool loops = cue == Cue::Flame || cue == Cue::Gale || cue == Cue::Shower;
    if (cue == Cue::Ice) {
        // Splinters: short high bars, glassy, ever fewer.
        for (U n = 0; n < 64; ++n) {
            const float stagger = random();
            const U start = U((.004f + .8f * stagger * stagger) * clip.count);
            const float hz = 1500 + 4200 * random(), gain = (.10f + .32f * random()) * (1 - .75f * stagger), decay = 70 + 150 * random();
            for (U j = start; j < std::min(start + rate / 10, clip.count); ++j) {
                const float t = float(j - start) / rate;
                clip.sample[j] += gain * Unit(t * 2600) * std::exp(-t * decay) * (.6f * Wave(hz*t) + .3f * Wave(1.47f*hz*t));
            }
        }
    }
    if (cue == Cue::Flame) {
        // Sap that bursts.
        for (U n = 0; n < 26; ++n) {
            const U start = U(random() * float(clip.count - rate / 20));
            const float gain = .12f + .75f * random() * random(), decay = 260 + 500 * random();
            for (U j = start; j < start + rate / 24; ++j)
                clip.sample[j] += gain * std::exp(-float(j - start) / rate * decay) * (2 * random() - 1);
        }
    }
    if (loops) {
        // The end runs into the beginning.
        const U seam = rate / 5;
        for (U i = 0; i < seam; ++i) {
            const float w = float(i) / seam;
            clip.sample[i] = clip.sample[i] * std::sqrt(w) + clip.sample[clip.count - seam + i] * std::sqrt(1 - w);
        }
        clip.count -= seam;
        clip.count -= clip.count % block;
    }
    if (cue == Cue::Crack || cue == Cue::Fall) {
        // Stagger the brief stone resonances. The denser tail belongs only
        // to a real landing, never to a timer started when a tower is struck.
        const bool large = cue == Cue::Fall;
        for (U n = 0; n < (large ? 89u : 38u); ++n) {
            const float stagger = random();
            const U start = U(stagger * stagger * .83f * clip.count);
            const float hz = (large ? 128.f : 309.f) + random() * (large ? 637.f : 1650.f);
            const float gain = (.25f + .53f * random()) * (1.f - .8f * stagger);
            const float decay = 41.f + 60.f * random();
            for (U j = start; j < std::min(start + rate / 8, clip.count); ++j) {
                const float t = float(j - start) / rate;
                clip.sample[j] += gain * Unit(t * 1700) * std::exp(-t * decay) *
                    (.58f * Wave(hz*t) + .29f * Wave(1.61f*hz*t) + .45f * (random() - .5f));
            }
        }
    }

    float peak = .01f;
    for (U i = 0; i < clip.count; ++i) {
        auto& x = clip.sample[i];
        if (loops) x = std::tanh(x);
        else if (cue != Cue::Gather) {
            const float edge = Unit(float(i) / 30.f) * Unit(float(clip.count - 1 - i) / 720.f);
            x = edge * std::tanh(x);
        }
        peak = std::max(peak, std::abs(x));
    }
    float suffix = 0;
    for (U i = clip.count; i-- > 0;) {
        clip.sample[i] *= .92f / peak;
        suffix = std::max(suffix, std::abs(clip.sample[i]));
        clip.remainingPeak[i / block] = suffix;
    }
}

struct Voice {
    IXAudio2SourceVoice* source = nullptr;
    const Clip* clip = nullptr;
    float gain = 0;
    bool started = false;
    void Stop() {
        if (!source || !started) return;
        source->Stop();
        source->FlushSourceBuffers();
        started = false;
        clip = nullptr;
    }
    bool Submit(const Clip& sound, bool loop) {
        auto b = sound.Buffer(loop);
        if (FAILED(source->SubmitSourceBuffer(&b))) return false;
        if (!started && FAILED(source->Start())) {
            source->FlushSourceBuffers();
            return false;
        }
        clip = &sound;
        started = true;
        return true;
    }
};

struct Space {
    float level, pan;
    Space(const Report& p, V point) {
        const V off = point - p.eye;
        const float range = std::sqrt(off.x*off.x + off.y*off.y + off.z*off.z);
        level = 1.f / (1.f + std::max(0.f, range - 35.f) * .0048f);
        const float horizontal = std::hypot(p.look.x, p.look.z);
        pan = std::clamp((off.x*p.look.z - off.z*p.look.x) /
            std::max(1.f, horizontal * range), -.85f, .85f);
    }
};
} // namespace

struct Audio::State {
    IXAudio2* engine = nullptr;
    IXAudio2MasteringVoice* output = nullptr;
    bool ownsCom = false, stereo = false, active = false;
    std::array<Clip, U(Cue::Count)> bank;
    std::array<Voice, 8> effects;
    Voice charge;
    std::array<Voice, 4> beds;      // flame, wind, rain, pull, for as long as they last
    U heard = 0;
    Report previous{};
    float transformation=0.f;
    V lastContact{};
    bool pendingContact = false;
    float rush = 0, pulse = 0, fallDelay = 0;
    U variation = 0;
    std::array<U, U(Cue::Count)> queued{};
    U skipped = 0;

    ~State() {
        if (charge.source) charge.source->DestroyVoice();
        for (auto& v : beds) if (v.source) v.source->DestroyVoice();
        for (auto& v : effects) if (v.source) v.source->DestroyVoice();
        if (output) output->DestroyVoice();
        if (engine) engine->Release();
        if (ownsCom) CoUninitialize();
    }
    HRESULT Open() {
        const auto apt = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        ownsCom = SUCCEEDED(apt);
        if (!ownsCom && apt != RPC_E_CHANGED_MODE) return apt;
        auto hr = XAudio2Create(&engine, 0, XAUDIO2_DEFAULT_PROCESSOR);
        if (FAILED(hr)) return hr;
        hr = engine->CreateMasteringVoice(&output, XAUDIO2_DEFAULT_CHANNELS,
            XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects);
        if (FAILED(hr)) return hr;
        XAUDIO2_VOICE_DETAILS details{};
        output->GetVoiceDetails(&details);
        stereo = details.InputChannels == 2;
        WAVEFORMATEX fmt{WAVE_FORMAT_IEEE_FLOAT, 1, rate, rate * 4, 4, 32, 0};
        hr = engine->CreateSourceVoice(&charge.source, &fmt, 0, 1.6f);
        if (FAILED(hr)) return hr;
        for (auto& v : beds) {
            hr = engine->CreateSourceVoice(&v.source, &fmt, 0, 1.6f);
            if (FAILED(hr)) return hr;
        }
        for (auto& v : effects) {
            hr = engine->CreateSourceVoice(&v.source, &fmt, 0, 1.6f);
            if (FAILED(hr)) return hr;
        }
        for (U i = 0; i < bank.size(); ++i) MakeClip(bank[i], Cue(i));
        return S_OK;
    }
    void Accent(Cue id, float gain, float pitch, float pan = 0.f) {
        // Leave room for the independent charge loop. Reserve only the
        // remaining peak of a fading sound, without turning down its tail.
        float budget = .76f;
        Voice* next = nullptr;
        for (auto& v : effects) {
            XAUDIO2_VOICE_STATE cursor{};
            v.source->GetState(&cursor);
            if (!cursor.BuffersQueued) {
                if (!next) next = &v;
            } else if (v.clip) {
                const auto n = cursor.SamplesPlayed;
                const U safe = (n > block && n < v.clip->count) ? U(n) - block : 0;
                budget -= v.gain * v.clip->remainingPeak[safe / block];
            }
        }
        if (!next || budget < .012f) { ++skipped; return; }
        auto* src = next->source;
        if (stereo) {
            const float matrix[]{std::sqrt(.5f - .5f*pan), std::sqrt(.5f + .5f*pan)};
            if (FAILED(src->SetOutputMatrix(output, 1, 2, matrix))) return;
        }
        const float jitter = float(Fracture::Hash(++variation) & 255u) / 2550.f - .05f;
        next->gain = std::min(gain, budget);
        if (FAILED(src->SetFrequencyRatio(pitch + jitter)) || FAILED(src->SetVolume(next->gain))) return;
        if (next->Submit(bank[U(id)], false)) ++queued[U(id)];
    }
    // A bed of sound: swells and dies away over a third of a second.
    void Bed(U k, Cue id, float level, float pitch, float dt) {
        auto& v = beds[k];
        v.gain += (std::min(level, .20f) - v.gain) * (1.f - std::exp(-7.f * dt));
        if (v.gain < .0004f) { v.Stop(); v.gain = 0; return; }
        v.source->SetFrequencyRatio(pitch);
        v.source->SetVolume(v.gain);
        if (!v.started) {
            XAUDIO2_VOICE_STATE cursor{};
            v.source->GetState(&cursor, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!cursor.BuffersQueued && v.Submit(bank[U(id)], true)) ++queued[U(id)];
        }
    }
    void Nature(const Play& game, const Report& p, float dt) {
        const auto& e = game.elements;
        if (e.turn != heard) {
            heard = e.turn;
            for (const auto& n : e.noises) {
                const Space a(p, n.p);
                if (n.kind == 0) Accent(Cue::Thunder, .33f * a.level, 1.f, a.pan);
                else if (n.kind == 1) Accent(Cue::Ice, .24f * a.level, 1.12f - .03f * std::min(n.size, 9.f), a.pan);
                else if (n.kind == 3) Accent(Cue::Rush, .22f * a.level, .82f, a.pan);
                else Accent(Cue::Quake, .36f * a.level, 1.05f - .05f * std::min(std::cbrt(n.size), 8.f), a.pan);
            }
        }
        float gale = 0, shower = 0, pull = 0;
        for (const auto& s : e.active) {
            const Space a(p, s.length > 0 ? s.from : s.at);
            if (s.push > 30) gale = std::max(gale, .16f * a.level);
            if (s.pull > 0) pull = std::max(pull, .085f * a.level);
            if (s.rain > 0) shower = std::max(shower, .13f * a.level);
        }
        const Space fire(p, e.roarAt);
        Bed(0, Cue::Flame, e.roar > .5f ? fire.level * .030f * std::sqrt(std::min(e.roar, 40.f)) : 0.f, 1.08f - .004f * std::min(e.roar, 60.f), dt);
        Bed(1, Cue::Gale, gale, 1.f, dt);
        Bed(2, Cue::Shower, shower, 1.f, dt);
        Bed(3, Cue::Gather, pull, .62f, dt);
    }
    void Sustain(float strength, float dt) {
        const float target = strength > .06f ? .018f + .043f * strength : 0.f;
        charge.gain += (target - charge.gain) * (1.f - std::exp(-52.f * dt));
        if (charge.gain < .0001f) { charge.Stop(); return; }
        if (strength > .06f) charge.source->SetFrequencyRatio(.80f + .67f * strength);
        charge.source->SetVolume(charge.gain);
        if (!charge.started) {
            XAUDIO2_VOICE_STATE cursor{};
            charge.source->GetState(&cursor, XAUDIO2_VOICE_NOSAMPLESPLAYED);
            if (!cursor.BuffersQueued && charge.Submit(bank[U(Cue::Gather)], true)) ++queued[U(Cue::Gather)];
        }
    }
};

Audio::Audio() = default;
Audio::~Audio() = default;
bool Audio::Init() {
    if (state) return true;
    state.reset(new (std::nothrow) State());
    const auto hr = state ? state->Open() : E_OUTOFMEMORY;
    if (FAILED(hr)) state.reset();
    std::printf("[CrownAudio] XAudio2=%d hr=0x%08lX\n", int(bool(state)), static_cast<unsigned long>(hr));
    return bool(state);
}
void Audio::Reset() {
    if (!state || !state->active) return;
    state->charge.Stop();
    state->charge.gain = 0;
    for (auto& v : state->effects) v.Stop();
    for (auto& v : state->beds) { v.Stop(); v.gain = 0; }
    state->active = false;
    state->pendingContact = false;
    state->fallDelay = 0;
    state->variation = 0;
}
void Audio::Shutdown() {
    if (!state) return;
    const auto& q = state->queued;
    std::printf("[CrownAudio] submitted gather=%u cast=%u rush=%u strike=%u quake=%u crack=%u fall=%u budgetSkips=%u\n",
        q[U(Cue::Gather)], q[U(Cue::Cast)], q[U(Cue::Rush)], q[U(Cue::Strike)], q[U(Cue::Quake)],
        q[U(Cue::Crack)], q[U(Cue::Fall)], state->skipped);
    std::printf("[CrownAudio] elements thunder=%u ice=%u flame=%u gale=%u shower=%u\n",
        q[U(Cue::Thunder)], q[U(Cue::Ice)], q[U(Cue::Flame)], q[U(Cue::Gale)], q[U(Cue::Shower)]);
    state.reset();
}
void Audio::SetMuted(bool value) {
    muted = value;
    if (muted) Reset();
}
void Audio::Update(const Play& game, float dt) {
    if (!state || muted) return;
    auto& s = *state;
    const auto p = game.Stats();
    const auto& hud = game.hud;
    if (p.paused || p.failed || game.quit || !hud.ready) { Reset(); return; }
    if (s.previous.generation != p.generation) Reset();
    dt = std::clamp(dt, 0.f, .085f);
    const float form=hud.transforming?game.Pose().awakening:0.f;
    if (s.active) {
        if(s.transformation<.15f&&form>=.15f)s.Accent(Cue::Rush,.18f,.71f);
        if(s.transformation<.77f&&form>=.77f)s.Accent(Cue::Quake,.30f,.79f);
        if (p.casts != s.previous.casts) {
            if (hud.rushCooldown > s.rush) s.Accent(Cue::Rush, .145f, 1.f);
            else if (hud.pulseCooldown <= s.pulse)
                s.Accent(Cue::Cast, .105f + .075f * game.Pose().charge, 1.09f - game.Pose().charge * .17f, .20f);
        }
        // A change belongs to the last submitted contact. Process its GPU
        // acknowledgement before this frame's (possibly unrelated) new hit.
        if (s.pendingContact && p.lost.cells > s.previous.lost.cells) {
            const float weight = Unit(std::cbrt(float(p.lost.cells - s.previous.lost.cells) / 6500.f));
            const Space a(p, s.lastContact);
            s.Accent(Cue::Crack, a.level * (.075f + .133f * weight), 1.22f - .47f * weight, a.pan);
            s.pendingContact = false;
        }
    }
    s.active = true;
    s.Nature(game, p, dt);
    s.Sustain(hud.transforming?std::min(1.f,form*1.65f)*Unit((.81f-form)*9.f):hud.charge,dt);
    s.fallDelay = std::max(0.f, s.fallDelay - dt);
    float fall = 0, pan = 0;
    for (const auto& f : game.feedback) {
        const Space a(p, f.point);
        if (f.type == Flash::Type::Collapse) {
            const float weight = a.level * (.18f + .82f * Unit(f.size / 12.f));
            if (weight > fall) { fall = weight; pan = a.pan; }
        } else if (f.type == Flash::Type::Wave) {
            s.Accent(Cue::Quake, a.level * .286f, 1.f, a.pan);
        } else {
            const float size = Unit(f.size / 26.f);
            s.Accent(Cue::Strike, a.level * (.151f + .153f * size), 1.19f - .38f * size, a.pan);
        }
    }
    if (fall > 0 && !s.fallDelay) {
        s.Accent(Cue::Fall, .26f * fall, 1.18f - .36f * fall, pan);
        s.fallDelay = .125f;
    }
    if (p.sequence != s.previous.sequence && !game.feedback.empty()) {
        s.lastContact = game.feedback.back().point;
        s.pendingContact = true;
    }
    s.transformation=form;
    s.previous = p;
    s.rush = hud.rushCooldown;
    s.pulse = hud.pulseCooldown;
}
} // namespace CrownCity
