#pragma once

#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cmath>
#include <string>

// One observation of the real CPU update, bound on its calling thread only.
// The diagnostic never re-runs queries or changes the responses they return.
namespace IsekaiLegionCollisionReceipt {

class StepReceipt {
public:
    static constexpr std::size_t ByteLimit = 6u * 1024u * 1024u;
    static constexpr unsigned EventLimit = 32768u;

    StepReceipt(std::uint64_t frame, std::uint64_t visit, std::uint64_t priorUpdates,
        double priorSeconds, float incomingDt) noexcept
        : mFrame(frame), mVisit(visit), mPriorUpdates(priorUpdates), mPriorSeconds(priorSeconds), mIncomingDt(incomingDt) {
        try { mRows.reserve(1024u * 1024u); }
        catch (...) { mFailed = true; }
    }

    StepReceipt(const StepReceipt&) = delete;
    StepReceipt& operator=(const StepReceipt&) = delete;

    void Append(const char* kind, const char* format, std::va_list args) noexcept {
        if (mFailed || mCount >= EventLimit) { ++mDropped; return; }
        char fields[1780];
        const int fieldLength = std::vsnprintf(fields, sizeof(fields), format, args);
        char prefix[128];
        const int prefixLength = std::snprintf(prefix, sizeof(prefix), "[LegionCollisionReceiptEvent] seq=%u kind=%s ", mCount + 1, kind);
        if (fieldLength <= 0 || fieldLength >= static_cast<int>(sizeof(fields)) || prefixLength <= 0 ||
            prefixLength >= static_cast<int>(sizeof(prefix)) ||
            mRows.size() + static_cast<std::size_t>(prefixLength + fieldLength + 1) > ByteLimit) {
            mFailed = true; ++mDropped; return;
        }
        const auto before = mRows.size();
        try {
            mRows.append(prefix, static_cast<std::size_t>(prefixLength));
            mRows.append(fields, static_cast<std::size_t>(fieldLength));
            mRows.push_back('\n');
            ++mCount;
        } catch (...) {
            mRows.resize(before);
            mFailed = true; ++mDropped;
        }
    }

    void Publish(std::FILE* output, unsigned updates, double stepSeconds, bool scopeValid) const noexcept {
        auto f = static_cast<unsigned long long>(mFrame);
        auto v = static_cast<unsigned long long>(mVisit);
        std::fprintf(output, "[LegionCollisionReceiptBegin] version=1 frame=%llu visit=%llu priorUpdates=%llu priorSimSeconds=%.17g incomingDt=%.9g\n",
            f, v, static_cast<unsigned long long>(mPriorUpdates), mPriorSeconds, mIncomingDt);
        const auto bytes = std::fwrite(mRows.data(), 1, mRows.size(), output);
        const bool complete = scopeValid && !mFailed && mCount && !mDropped && updates == 1 && stepSeconds > 0.0 && bytes == mRows.size();
        std::fprintf(output, "[LegionCollisionReceiptEnd] version=1 frame=%llu visit=%llu events=%u dropped=%u bytes=%llu updates=%u stepSeconds=%.17g complete=%u\n",
            f, v, mCount, mDropped, static_cast<unsigned long long>(bytes), updates, stepSeconds, complete ? 1u : 0u);
    }

private:
    std::uint64_t mFrame, mVisit, mPriorUpdates;
    double mPriorSeconds;
    float mIncomingDt;
    std::string mRows;
    unsigned mCount = 0, mDropped = 0;
    bool mFailed = false;
};

inline thread_local StepReceipt* active = nullptr;
inline bool Active() noexcept { return active != nullptr; }

class BindStep {
public:
    explicit BindStep(StepReceipt& receipt) noexcept : mPrevious(active) { active = &receipt; }
    ~BindStep() { active = mPrevious; }
    BindStep(const BindStep&) = delete;
    BindStep& operator=(const BindStep&) = delete;
private:
    StepReceipt* mPrevious;
};

inline void Record(const char* kind, const char* format, ...) noexcept {
    if (!active) return;
    std::va_list args;
    va_start(args, format);
    active->Append(kind, format, args);
    va_end(args);
}

// The separate contact hunt formats at most the first positive of each kind.
// It observes the original query/result path, not a delayed replay or a second query.
enum class PositiveCase : unsigned { Sweep, Shield };
struct PositiveStep {
    bool wants[2];
    bool failed = false;
    char payloads[2][1780]{};

    bool Wants(PositiveCase type) const noexcept {
        return !failed && wants[static_cast<unsigned>(type)];
    }
    void Set(PositiveCase type, const char* format, std::va_list args) noexcept {
        const auto i = static_cast<unsigned>(type);
        if (!Wants(type)) return;
        const int size = std::vsnprintf(payloads[i], sizeof(payloads[i]), format, args);
        wants[i] = false;
        if (size <= 0 || size >= static_cast<int>(sizeof(payloads[i]))) failed = true;
    }
    bool Publish(std::FILE* out, std::uint64_t frame, std::uint64_t visit, std::uint64_t priorUpdates,
        double priorSeconds, unsigned updates, double stepSeconds, bool (&fired)[2]) const noexcept {
        if (failed || updates != 1 || !(stepSeconds > 0.0) || !std::isfinite(stepSeconds)) return false;
        constexpr const char* types[] = {"world_sweep", "ecs_shield"};
        for (unsigned i = 0; i < 2; ++i) {
            if (payloads[i][0] == '\0') continue;
            if (fired[i] || std::fprintf(out, "[LegionCollisionContact] frame=%llu visit=%llu priorUpdates=%llu priorSimSeconds=%.17g stepSeconds=%.17g kind=%s %s\n",
                    static_cast<unsigned long long>(frame), static_cast<unsigned long long>(visit),
                    static_cast<unsigned long long>(priorUpdates), priorSeconds, stepSeconds, types[i], payloads[i]) < 0) return false;
            fired[i] = true;
        }
        return true;
    }
};

inline thread_local PositiveStep* positive = nullptr;
inline bool WantsPositive(PositiveCase type) noexcept { return positive && positive->Wants(type); }

class BindPositiveStep {
public:
    explicit BindPositiveStep(PositiveStep& step) noexcept : mPrevious(positive) { positive = &step; }
    ~BindPositiveStep() { positive = mPrevious; }
    BindPositiveStep(const BindPositiveStep&) = delete;
    BindPositiveStep& operator=(const BindPositiveStep&) = delete;
private:
    PositiveStep* mPrevious;
};

inline void RecordPositive(PositiveCase type, const char* format, ...) noexcept {
    if (!WantsPositive(type)) return;
    std::va_list args;
    va_start(args, format);
    positive->Set(type, format, args);
    va_end(args);
}

} // namespace IsekaiLegionCollisionReceipt
