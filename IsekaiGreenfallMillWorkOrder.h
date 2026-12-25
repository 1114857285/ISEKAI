#pragma once

#include <cstdint>

// A small Greenfall delivery order, not a second global market or a bag item.
// Save owner supplies actual coins; all other durable counters are local to the
// authored service and survive scene teardown. The miller pays on delivery.
namespace IsekaiGreenfallMillWorkOrder {
inline constexpr int InitialGrain = 8;
inline constexpr int GrainPerBatch = 2;
inline constexpr int DeliveryWage = 3;
inline constexpr std::int32_t BatchMilliseconds = 4400;

enum class Stage : std::uint8_t { AwaitingGrain, HopperLoaded, Milling, SackReady };
enum class Action : std::uint8_t { LoadHopper, StartSluice, DeliverSack };
enum class ResultCode : std::uint8_t {
    Unavailable, Loaded, Running, Delivered, NoGrain, HopperAlreadyOccupied, NeedsGrain,
    AlreadyMilling, NeedsMilling, DeliverExistingSack, NoSack, LedgerFull
};

struct State {
    Stage stage = Stage::AwaitingGrain;
    int rawGrainRemaining = InitialGrain;
    int deliveredFlourSacks = 0;
    std::int32_t remainingMilliseconds = 0;
};

struct Result {
    ResultCode code = ResultCode::Unavailable;
    bool changed = false;
    int wage = 0;
};

[[nodiscard]] constexpr bool Valid(const State& s) noexcept {
    if (s.stage > Stage::SackReady || s.rawGrainRemaining < 0 || s.rawGrainRemaining > InitialGrain ||
        s.deliveredFlourSacks < 0 || s.deliveredFlourSacks > InitialGrain / GrainPerBatch) return false;
    const int inProcess = s.stage == Stage::AwaitingGrain ? 0 : 1;
    return s.rawGrainRemaining + (s.deliveredFlourSacks + inProcess) * GrainPerBatch == InitialGrain &&
        (s.stage == Stage::Milling
            ? s.remainingMilliseconds > 0 && s.remainingMilliseconds <= BatchMilliseconds
            : s.remainingMilliseconds == 0);
}

// Approve and mutate the mill state in one unit. The host calculates wage
// capacity before calling, then records the real gold delta and order together.
[[nodiscard]] constexpr Result Apply(State& s, Action action, bool canCreditWage) noexcept {
    if (!Valid(s)) return {};
    switch (action) {
    case Action::LoadHopper:
        if (s.stage != Stage::AwaitingGrain) return {ResultCode::HopperAlreadyOccupied};
        if (s.rawGrainRemaining < GrainPerBatch) return {ResultCode::NoGrain};
        s.rawGrainRemaining -= GrainPerBatch;
        s.stage=Stage::HopperLoaded;
        return {ResultCode::Loaded,true,0};
    case Action::StartSluice:
        if (s.stage==Stage::AwaitingGrain) return {ResultCode::NeedsGrain};
        if (s.stage==Stage::Milling) return {ResultCode::AlreadyMilling};
        if (s.stage==Stage::SackReady) return {ResultCode::DeliverExistingSack};
        s.stage=Stage::Milling;
        s.remainingMilliseconds=BatchMilliseconds;
        return {ResultCode::Running,true,0};
    case Action::DeliverSack:
        if (s.stage==Stage::AwaitingGrain) return {ResultCode::NoSack};
        if (s.stage==Stage::HopperLoaded) return {ResultCode::NeedsMilling};
        if (s.stage==Stage::Milling) return {ResultCode::AlreadyMilling};
        if (!canCreditWage) return {ResultCode::LedgerFull};
        ++s.deliveredFlourSacks;
        s.stage=Stage::AwaitingGrain;
        return {ResultCode::Delivered,true,DeliveryWage};
    }
    return {};
}

// The real game loop owns the delta; translating snapshots never advances it.
[[nodiscard]] constexpr bool Advance(State& s, std::int32_t milliseconds) noexcept {
    if (!Valid(s) || s.stage!=Stage::Milling || milliseconds<=0) return false;
    if (milliseconds<s.remainingMilliseconds) {
        s.remainingMilliseconds-=milliseconds;
        return false;
    }
    s.stage=Stage::SackReady;
    s.remainingMilliseconds=0;
    return true;
}
} // namespace IsekaiGreenfallMillWorkOrder
