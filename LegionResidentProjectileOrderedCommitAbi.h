#pragma once

#include "LegionResidentProjectileIntentAbi.h"
#include "LegionResidentProjectileCandidatesAbi.h"
#include "LegionResidentProjectileOrderedSampleAbi.h"
#include "LegionResidentProjectileWorldAbi.h"

#include <cstddef>
#include <cstdint>

namespace LegionResidentProjectileOrderedCommitAbi {
using LegionResidentProjectileBodyAbi::Key;
using Dispatch = LegionResidentProjectileWorldAbi::Dispatch;

struct Vitals {
	float health, lastDamage, hitStunRemaining, invulnerableRemaining;
	float hitFlashRemaining, deathTimer, shieldMaximum, shieldRemaining, shieldContactPulse;
	std::uint32_t combatAlive;
};

struct Actor {
	Vitals vitals;
	std::uint32_t entity, generation, geometryRevision, flags;
	float armorMultiplier;
	std::uint32_t reserved;
};

struct Flight {
	Key key;
	std::uint32_t flightOrdinal, segmentRevision, candidateOffset, candidateCount;
	std::uint32_t flags, sourceOwner, reserved0, reserved1;
	float unshieldedDamage, appliedHitStun, targetInvulnerableSeconds, reservedAmount;
};

struct RawSlot {
	Key key;
	std::uint32_t denseOrdinal, advanceOrdinal, flags, sourceOwner;
	float remainingSeconds, gravity;
	std::uint32_t sourceGeneration, reserved;
	float start[3], reservedStart;
	float velocity[3], reservedVelocity;
};

struct BatchPlan {
	std::uint32_t stepLo, stepHi, phaseToken, worldRevision;
	std::uint32_t visitLo, visitHi, epoch, tokenLo;
	std::uint32_t tokenHi, slotCount, advanceCount, actorCount;
	std::uint32_t flags, splashScratchCapacity, splashEffectCapacity;
	float dt;
};

struct SplashSpec {
	Key key;
	float radius, damageScale, knockback;
	std::uint32_t maxTargets;
	std::uint32_t targetFlags, sourceFaction, coverSourceOwner, sourceCaps;
};

struct SplashActorSeed {
	float root[3]; std::uint32_t entity;
	float centerOffset[3]; std::uint32_t generation;
	std::int32_t cells[4];
	std::uint32_t faction, flags, actorOrdinal;
	float invulnerableRemaining;
	std::uint32_t motionIndex, residentIndex, geometryRevision, reserved;
};

struct SplashScratch {
	float coverEndpoint[3], distanceSq;
	std::uint32_t entity, generation, actorOrdinal, reserved;
};

struct SplashEffect {
	Key key;
	std::uint32_t actorOrdinal, entity, generation, died;
	float healthBefore, healthAfter, appliedDamage, appliedHitStun;
};

struct VitalDecision {
	std::uint32_t status, flags;
	float healthBefore, healthAfter, appliedDamage, shieldBefore, shieldAfter;
	float plateBodyDamage, plateAbsorbed;
	std::uint32_t plateBroke;
};

struct OrderedResult {
	LegionResidentProjectileIntentAbi::Selection selection;
	VitalDecision vitals;
	std::uint32_t status, actorChanged, died, rejectedSourceOrdinal;
};

struct SlotResult {
	OrderedResult ordered;
	float position[3], remainingSeconds;
	float velocity[3]; std::uint32_t disposition;
	std::uint32_t expires, splashEffectBase, splashEffectCount, denseOrdinal;
};

struct BatchReceipt {
	std::uint32_t stepLo, stepHi, phaseToken, worldRevision;
	std::uint32_t visitLo, visitHi, epoch, tokenLo;
	std::uint32_t tokenHi, status, reason, firstFailedDense;
	std::uint32_t slotsResolved, advanceResolved, actorCount, splashEffectCount;
	std::uint32_t launchAppliedCount, launchDirectCount, launchSplashCount, launchRagdollCount;
	// Existing 96-byte layout: use the two reserved words only on rejection.
	std::uint32_t launchOrderHash, launchDamageHash, rejectedActor, rejectDetail;
	LegionResidentProjectileCandidatesAbi::Diagnostic candidateDiagnostic{};
};

enum : std::uint32_t {
	SlotHasTransform = 1u, SlotOwnerExists = 2u, SlotOwnerDeployed = 4u, SlotBelongsToVisit = 8u, SlotActive = 16u,
	SlotSimulationActive = 0x100u, SlotOrdinaryFlight = 0x200u, SlotHasSplash = 0x400u,
	BatchInputsComplete = 1u, BatchAllowPlainSplash = 2u, BatchAllowEliteLaunch = 4u, BatchDeviceCandidates = 8u,
	SplashSourceReady = 1u, SplashPlainNoLaunch = 2u, SplashDeferredLaunch = 4u,
	SlotSkip = 0u, SlotExpire = 1u, SlotAdvance = 2u,
	ReceiptUninitialized = 0u, ReceiptRejected = 1u, ReceiptPrepared = 2u,
	RejectPlan = 1u, RejectCapacity = 2u, RejectActor = 3u, RejectSlot = 4u, RejectSegment = 5u,
	RejectUnhandledSplash = 6u, RejectLaunchRequired = 7u,
	RejectLaunchWorld = 8u, RejectLaunchState = 9u, RejectLaunchLaterRagdoll = 10u,
	RejectDeviceCandidates = 11u,
	RejectOrderedBase = 0x100u, RejectSplashBase = 0x200u, NoRow = 0xffffffffu,
};

enum class RejectStage : std::uint32_t {
	None = 0u, OrderedSample, SplashRequest, SplashGatherActor, SplashGatherCandidate,
	SplashPayload, SplashRecheckActor, SplashCoverPrepare, SplashCoverTrace, SplashArmor, DeviceCandidates,
};
inline constexpr const char* RejectStageName(RejectStage stage) noexcept {
	switch (stage) {
	case RejectStage::OrderedSample: return "ordered_sample";
	case RejectStage::SplashRequest: return "splash_request";
	case RejectStage::SplashGatherActor: return "splash_gather_actor";
	case RejectStage::SplashGatherCandidate: return "splash_gather_candidate";
	case RejectStage::SplashPayload: return "splash_payload";
	case RejectStage::SplashRecheckActor: return "splash_recheck_actor";
	case RejectStage::SplashCoverPrepare: return "splash_cover_prepare";
	case RejectStage::SplashCoverTrace: return "splash_cover_trace";
	case RejectStage::SplashArmor: return "splash_armor";
	case RejectStage::DeviceCandidates: return "device_candidates";
	default: return "none";
	}
}
struct RejectionDetail {
	RejectStage stage{};
	std::uint32_t ordinal{NoRow}; // direct sample, splash actor or device flight ordinal
	std::uint32_t laneStates{}, innerCode{};
	bool hasCandidateWitness{};
};
inline constexpr bool DecodeRejectionDetail(const BatchReceipt& receipt, std::uint32_t slotCount,
	RejectionDetail& detail) noexcept {
	detail = {};
	if (receipt.status != ReceiptRejected || receipt.firstFailedDense >= slotCount) return false;
	const auto stage = static_cast<RejectStage>(receipt.rejectDetail >> 28u);
	const auto ordinal = receipt.rejectDetail & 0x1fffu;
	const auto lanes = (receipt.rejectDetail >> 13u) & 0xffu;
	const auto inner = (receipt.rejectDetail >> 21u) & 0x7fu;
	if (stage == RejectStage::OrderedSample) {
		// Ordered select's UnknownSample (6); an actual eligible row is required.
		if (receipt.reason != (RejectOrderedBase | 6u) || !ordinal || !receipt.rejectedActor) return false;
	} else if (stage == RejectStage::DeviceCandidates) {
		const auto cause = inner & 15u;
		if (receipt.reason != RejectDeviceCandidates || !ordinal || !receipt.rejectedActor ||
			!cause || cause > 4u || (cause != 2u && ((inner & 112u) || lanes))) return false;
		detail = {stage, ordinal - 1u, lanes | ((inner & 64u) ? 256u : 0u) | ((inner & 32u) ? 512u : 0u),
			cause, (inner & 16u) != 0u};
		return true;
	} else {
		if (stage < RejectStage::SplashRequest || stage > RejectStage::SplashArmor ||
			receipt.reason != RejectSplashBase || lanes) return false;
		const bool wholeFlight = stage == RejectStage::SplashRequest || stage == RejectStage::SplashPayload;
		if (wholeFlight ? (ordinal || receipt.rejectedActor) : !ordinal) return false;
	}
	detail = {stage, ordinal ? ordinal - 1u : NoRow, lanes, inner, false};
	return true;
}

// Scheduling must already prove retirement/order; this only checks the GPU's
// semantic receipt. A failed or stale receipt forbids reading even a prefix of
// the actor/slot/effect draft, including the rows that look valid on their own.
inline constexpr bool MatchesPrepared(const BatchPlan& plan, const BatchReceipt& receipt) noexcept {
	return (plan.flags & BatchInputsComplete) && (plan.tokenLo || plan.tokenHi) &&
		receipt.status == ReceiptPrepared && receipt.reason == 0u && receipt.firstFailedDense == NoRow &&
		receipt.stepLo == plan.stepLo && receipt.stepHi == plan.stepHi && receipt.phaseToken == plan.phaseToken &&
		receipt.worldRevision == plan.worldRevision && receipt.visitLo == plan.visitLo && receipt.visitHi == plan.visitHi &&
		receipt.epoch == plan.epoch && receipt.tokenLo == plan.tokenLo && receipt.tokenHi == plan.tokenHi &&
		receipt.slotsResolved == plan.slotCount && receipt.advanceResolved == plan.advanceCount && receipt.actorCount == plan.actorCount &&
		receipt.splashEffectCount <= plan.splashEffectCapacity &&
		((plan.flags & BatchAllowPlainSplash) || receipt.splashEffectCount == 0u) &&
		receipt.launchDirectCount <= plan.advanceCount && receipt.launchSplashCount <= receipt.splashEffectCount &&
		receipt.launchAppliedCount == std::uint64_t(receipt.launchDirectCount) + receipt.launchSplashCount &&
		receipt.launchRagdollCount <= receipt.launchAppliedCount &&
		((plan.flags & BatchAllowEliteLaunch) || receipt.launchAppliedCount == 0u) &&
		(receipt.launchAppliedCount || (!receipt.launchOrderHash && !receipt.launchDamageHash)) &&
		!receipt.rejectedActor && !receipt.rejectDetail && !receipt.candidateDiagnostic.witnessMask;
}

// Direct-only can bind capacity-one valid placeholder resources for optional
// splash inputs/UAVs; disabling BatchAllowPlainSplash also prevents those reads.
// u0/u1/u3/u4/u5 are PRIVATE scratch. Only a matching same-token Prepared u2
// can let a downstream owner consume them; Prepared is not a live ECS write.
static_assert(sizeof(Vitals) == 40 && sizeof(Actor) == 64 && sizeof(Flight) == 80 && sizeof(RawSlot) == 96);
static_assert(sizeof(BatchPlan) == 64 && sizeof(SplashSpec) == 64 && sizeof(SplashActorSeed) == 80);
static_assert(sizeof(SplashScratch) == 32 && sizeof(SplashEffect) == 64 && sizeof(VitalDecision) == 40);
static_assert(sizeof(OrderedResult) == 136 && sizeof(SlotResult) == 184 && sizeof(BatchReceipt) == 288);
static_assert(offsetof(SlotResult, position) == 136 && offsetof(SlotResult, disposition) == 164 &&
	offsetof(SlotResult, splashEffectBase) == 172 && offsetof(BatchReceipt, status) == 36 &&
	offsetof(BatchReceipt, launchAppliedCount) == 64 && offsetof(BatchReceipt, launchOrderHash) == 80 &&
	offsetof(BatchReceipt, rejectedActor) == 88 && offsetof(BatchReceipt, rejectDetail) == 92 &&
	offsetof(BatchReceipt, candidateDiagnostic) == 96);
}
