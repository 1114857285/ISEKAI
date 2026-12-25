#pragma once

#include <array>
#include <chrono>
#include <cstdint>

// Diagnostic-only CPU attribution. A scene owns a sample for exactly one
// application frame; only its gameplay stepper may attach the sample.
namespace IsekaiLegionSimulationTrace {
using Clock = std::chrono::steady_clock;
enum Bucket { Nearest, Tactic, Reach, Crowd, Motor, Sweep, Support, Access,
    Traversal, Squad, TargetIndex, Total, Body, BucketCount };
enum class TacticArm : std::uint8_t { Inherit, A, B };

struct Measurements {
    std::array<Clock::duration, BucketCount> elapsed{};
    std::array<std::uint64_t, BucketCount> calls{};

    double Milliseconds(Bucket bucket) const {
        return std::chrono::duration<double, std::milli>(elapsed[bucket]).count();
    }
};

class Measure {
public:
    Measure(Measurements* sample, Bucket bucket)
        : mSample(sample), mBucket(bucket), mStart(sample ? Clock::now() : Clock::time_point{}) {}
    Measure(const Measure&) = delete;
    Measure& operator=(const Measure&) = delete;

    ~Measure() {
        if (mSample) {
            mSample->elapsed[mBucket] += Clock::now() - mStart;
            ++mSample->calls[mBucket];
        }
    }

private:
    Measurements* mSample;
    Bucket mBucket;
    Clock::time_point mStart;
};

struct Frame {
    Measurements measurements{};
    std::uint32_t updates = 0;
    double simulatedSeconds = 0.0;
    bool detailed = false;
    TacticArm tacticArm = TacticArm::Inherit;
    bool tacticArmApplied = false;
    bool proveTacticSelector = false;
    std::uint32_t baselineTacticQueries = 0, candidateTacticQueries = 0, fallbackTacticQueries = 0;
};

extern thread_local Frame* activeFrame;

class BindFrame {
public:
    explicit BindFrame(Frame* sample) : mPrevious(activeFrame) { activeFrame = sample; }
    BindFrame(const BindFrame&) = delete;
    BindFrame& operator=(const BindFrame&) = delete;
    ~BindFrame() { activeFrame = mPrevious; }

private:
    Frame* mPrevious;
};
}
