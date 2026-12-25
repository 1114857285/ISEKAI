#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace GreenfallLake {
inline constexpr int FirstGridX = -21;
inline constexpr int FirstGridZ = 11;
inline constexpr int CellsX = 11;
inline constexpr int CellsZ = 8;
inline constexpr float CellMeters = 3.0f;
inline constexpr float MinGridX = FirstGridX - 0.5f;
inline constexpr float MinGridZ = FirstGridZ - 0.5f;
inline constexpr float WidthMeters = CellsX * CellMeters;
inline constexpr float LengthMeters = CellsZ * CellMeters;
inline constexpr float BedTopMeters = 0.025f;
inline constexpr float ShoreTopMeters = 0.14f;
inline constexpr float DockTopMeters = 0.37f;

inline float EdgeDistance(float x, float z) {
    const auto box = [=](float x0, float z0, float x1, float z1) {
        return (std::min)({x-x0, z-z0, x1-x, z1-z});
    };
    // Union of overlapping shallows. Cut corners leave a stepped natural bank.
    return (std::max)({box(3, 0, WidthMeters-3, LengthMeters),
        box(0, 3, WidthMeters, LengthMeters-3), box(0, 9, 15, LengthMeters)});
}

inline bool WaterCell(int gridX, int gridZ) {
    return EdgeDistance((gridX - FirstGridX + 0.5f) * CellMeters,
        (gridZ - FirstGridZ + 0.5f) * CellMeters) > 0;
}

inline float ShoreEnvelope(float x, float z) {
    const float t = std::clamp(EdgeDistance(x, z) / 1.2f, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

inline float RestHeight(float x, float z) {
    return 0.105f + 0.098f * ShoreEnvelope(x, z);
}

class WaveField {
public:
    static constexpr float LifetimeSeconds = 3.6f;
    static constexpr std::size_t Capacity = 12;

    void Advance(float dt) {
        if (!(dt > 0.0f)) return;
        dt = (std::min)(dt, 0.12f);
        mAmbientSeconds = std::fmod(mAmbientSeconds + dt, 120.0f);
        for (auto& pulse : mPulses) {
            if (!pulse.active) continue;
            pulse.age += dt;
            if (pulse.age >= LifetimeSeconds) pulse.active = false;
        }
    }

    void Disturb(float x, float z, float amplitudeMeters) {
        if (EdgeDistance(x, z) < 0.0f || !(amplitudeMeters > 0.0f)) return;
        mPulses[mNextPulse] = {x, z, 0.0f, amplitudeMeters, true};
        mNextPulse = (mNextPulse + 1) % Capacity;
    }

    float Height(float x, float z) const {
        return Height(x, z, ShoreEnvelope(x, z));
    }

    float Height(float x, float z, float edge) const {
        constexpr float tau = 6.283185307f;
        const float rest = 0.105f + 0.098f * edge;
        if (edge == 0.0f) return rest;
        // Both ambient periods divide the wrap interval, avoiding a phase jump.
        float displacement = 0.012f * std::sin(tau * (0.41f*x + 0.15f*z - mAmbientSeconds / 3.0f))
            + 0.008f * std::sin(tau * (-0.19f*x + 0.53f*z - mAmbientSeconds / 2.0f));
        constexpr float wavelengthMeters = 1.90f;
        constexpr float periodSeconds = 0.58f;
        for (const auto& pulse : mPulses) {
            if (!pulse.active) continue;
            const float dx = x - pulse.x, dz = z - pulse.z;
            const float radius = std::sqrt(dx*dx + dz*dz);
            const float travel = pulse.age * (wavelengthMeters / periodSeconds) - radius;
            if (travel <= 0.0f || travel >= 3.5f) continue;
            const float envelope = (1.0f - travel / 3.5f) *
                (1.0f - pulse.age / LifetimeSeconds) / (1.0f + 0.24f * radius);
            displacement += pulse.amplitude * envelope *
                std::sin(tau * (radius / wavelengthMeters - pulse.age / periodSeconds));
        }
        return rest + edge * std::clamp(displacement, -0.15f, 0.15f);
    }

private:
    struct Pulse { float x = 0, z = 0, age = 0, amplitude = 0; bool active = false; };
    std::array<Pulse, Capacity> mPulses{};
    std::size_t mNextPulse = 0;
    float mAmbientSeconds = 0;
};

enum class Contact { None, Entry, Step, Landing };

// Physical feet and grounded state, not keys or a synthetic time interval.
class WadeContact {
public:
    Contact Observe(float x, float y, float z, bool grounded) {
        const bool inside = EdgeDistance(x, z) > 0.04f;
        const bool wet = inside && grounded && y <= RestHeight(x, z) + 0.018f;
        const float dx = x - mX, dz = z - mZ;
        const float distanceSquared = dx*dx + dz*dz;
        Contact result = Contact::None;
        if (!mObserved || distanceSquared > 2.5f * 2.5f || !wet) {
            mStrideMeters = 0.0f;
        } else if (mAirborne && mInside) {
            result = Contact::Landing;
        } else if (!mWet) {
            result = Contact::Entry;
        } else {
            mStrideMeters += std::sqrt(distanceSquared);
            if (mStrideMeters >= 0.58f) {
                result = Contact::Step;
                mStrideMeters = 0.0f;
            }
        }
        mX = x; mZ = z; mObserved = true; mWet = wet;
        mAirborne = !grounded && inside && (mAirborne || y > RestHeight(x, z) + 0.18f);
        mInside = inside;
        return result;
    }

private:
    float mX = 0, mZ = 0, mStrideMeters = 0;
    bool mObserved = false, mWet = false, mAirborne = false, mInside = false;
};
}
