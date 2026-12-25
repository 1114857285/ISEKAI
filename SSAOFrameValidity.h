#pragma once

#include <cstdint>

// This tracks command-recording validity, not GPU completion or pixel quality.
// A resource pointer alone is never evidence that this frame produced its data.
class SSAOFrameValidity {
public:
    void BeginFrame(std::uint64_t frame) {
        if (!mHasFrame || mFrame != frame) {
            mHasFrame = true;
            mFrame = frame;
            Invalidate();
        }
    }
    void Invalidate() { mPrepared = mRaw = mBlurred = false; }
    void Reset() { mHasFrame = false; Invalidate(); }

    void BeginPrepare(std::uint64_t frame) { BeginFrame(frame); Invalidate(); }
    bool BeginRaw(std::uint64_t frame) {
        BeginFrame(frame);
        mRaw = mBlurred = false;
        return Prepared(frame);
    }
    bool BeginBlur(std::uint64_t frame) {
        BeginFrame(frame);
        mBlurred = false;
        return Raw(frame);
    }
    void CompletePrepare(std::uint64_t frame) { if (Matches(frame)) mPrepared = true; }
    void CompleteRaw(std::uint64_t frame) { if (Prepared(frame)) mRaw = true; }
    void CompleteBlur(std::uint64_t frame) { if (Raw(frame)) mBlurred = true; }

    bool Prepared(std::uint64_t frame) const { return Matches(frame) && mPrepared; }
    bool Raw(std::uint64_t frame) const { return Prepared(frame) && mRaw; }
    bool Blurred(std::uint64_t frame) const { return Raw(frame) && mBlurred; }

private:
    bool Matches(std::uint64_t frame) const { return mHasFrame && mFrame == frame; }
    std::uint64_t mFrame = 0;
    bool mHasFrame = false;
    bool mPrepared = false, mRaw = false, mBlurred = false;
};

enum class SSAOFaultStage { None, Prepare, Raw, Blur };

// Disabled unless explicitly configured. One stage fails once per process;
// skipped/upstream-invalid stages cannot accidentally consume the injection.
class SSAOOneShotFault {
public:
    SSAOOneShotFault(SSAOFaultStage stage = SSAOFaultStage::None, std::uint64_t afterFrame = 0)
        : mStage(stage), mAfterFrame(afterFrame) {}
    bool ShouldFail(SSAOFaultStage stage, std::uint64_t frame) {
        if (mStage == SSAOFaultStage::None || mTriggered || stage != mStage || frame <= mAfterFrame) return false;
        mTriggered = true;
        mTriggerFrame = frame;
        return true;
    }
    bool Enabled() const { return mStage != SSAOFaultStage::None; }
    bool Triggered() const { return mTriggered; }
    std::uint64_t TriggerFrame() const { return mTriggerFrame; }
private:
    SSAOFaultStage mStage;
    std::uint64_t mAfterFrame;
    bool mTriggered = false;
    std::uint64_t mTriggerFrame = 0;
};
