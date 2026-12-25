#pragma once

#include "LegionResidentProjectileCapture.h"
#include "LegionResidentProjectileGuardAbi.h"

#include <cmath>
#include <cstring>

namespace LegionResidentProjectileBodyCapture {
inline constexpr std::uint32_t MaxCandidates = 2048;
inline constexpr std::uint32_t MissingIndex = UINT32_MAX;
enum : std::uint32_t { ActorKnown = 1u, ActorEligible = 2u, ActorGuardEligible = 4u };

constexpr bool PlateSlotAvailable(std::size_t extent, std::uint32_t entity, std::uint32_t sampleStamp) {
	return sampleStamp != 0u && entity != 0u && entity < extent;
}
static_assert(!PlateSlotAvailable(0u, 1u, 1u) && !PlateSlotAvailable(4u, 4u, 1u) &&
	!PlateSlotAvailable(4u, 3u, 0u) && !PlateSlotAvailable(4u, 0u, 1u) && PlateSlotAvailable(4u, 3u, 1u));

// Read at the actual native ordered callback, not sampled after the projectile
// stage: an earlier flight may change this same body's shield or i-frames.
struct NativeBodyInput {
	std::uint32_t entity{}, generation{};
	std::uint64_t deploymentRevision{};
	float nativeRoot[3]{}, rotatedScaledOffset[3]{}, localHalf[3]{}, signedScale[3]{};
	float invulnerableRemaining{};
	bool deployed{}, guardEligible{};
};

// Diagnostic-only. These values and the native root witness below are never
// sent to GPU solve/selection as a claimed result or as an actor position.
struct BodyExpected {
	bool intersects{}, accessTested{}, accessAllowed{}, guardSelected{};
	float bodyT{};
};
struct GuardExpected {
	bool eligible{}, frontal{}, intersects{}, precedes{}, accessTested{}, accessAllowed{}, blockedByWorld{};
	float t{1.0f}, bodyOrEarlierT{1.0001f}, probe[3]{};
};
struct SelectionExpected {
	std::uint32_t kind{}, subjectLo{}, subjectHi{};
	float t{1.0001f};
};

struct MotionBinding {
	std::uint32_t motionIndex{MissingIndex}, residentIndex{MissingIndex};
	constexpr bool Valid() const { return motionIndex != MissingIndex && residentIndex != MissingIndex; }
};
struct FlightRange {
	std::uint32_t start{}, count{};
	bool complete{}; // means native ordering and capacity, not that GPU cover/pose/guard is supported
	bool guardPossible{}; // original shield eligibility, not the outcome of its contact/visibility probes
	bool guardUnsupported{}; // eligible but the original sample cannot be represented
};

struct Inputs {
	std::vector<LegionResidentProjectileBodyAbi::Segment> segments;
	std::vector<LegionResidentProjectileBodyAbi::Job> jobs;
	std::vector<LegionResidentProjectileBodyAbi::Shape> shapes;
	std::vector<LegionResidentProjectileBodyAbi::CombatActor> actors;
	std::vector<LegionResidentProjectileWorldAbi::ActorScope> scopes;
	std::vector<LegionResidentProjectileGuardAbi::Plate> guards; // dense by body candidate row
	std::vector<FlightRange> ranges;
};

struct PairSeed {
	LegionResidentProjectileBodyAbi::Job job;
	LegionResidentProjectileBodyAbi::Shape shape;
	LegionResidentProjectileBodyAbi::CombatActor actor;
	LegionResidentProjectileWorldAbi::ActorScope scope;
};

constexpr PairSeed MakePairSeed(const LegionResidentProjectileBodyAbi::Segment& segment,
	std::uint32_t flight, std::uint32_t row, std::uint32_t sourceOrdinal, const NativeBodyInput& input, bool nativeShape) {
	using namespace LegionResidentProjectileBodyAbi;
	const std::uint32_t revision = static_cast<std::uint32_t>(input.deploymentRevision);
	return {
		{segment.key, flight, segment.segmentRevision, sourceOrdinal, row, row, MissingIndex, MissingIndex, revision,
			input.entity, input.generation, PairEligible, 0u},
		{{input.rotatedScaledOffset[0], input.rotatedScaledOffset[1], input.rotatedScaledOffset[2]}, input.entity,
			{input.localHalf[0], input.localHalf[1], input.localHalf[2]}, input.generation,
			{input.signedScale[0], input.signedScale[1], input.signedScale[2]}, revision,
			nativeShape ? NativeSoldierBounds : 0u, 0u, 0u, 0u},
		{input.entity, input.generation, revision,
			ActorKnown | ActorEligible | (input.guardEligible ? ActorGuardEligible : 0u), input.invulnerableRemaining,
			segment.key.stepLo, segment.key.stepHi, segment.key.phaseToken},
		{input.entity, input.generation, revision, input.deployed ? 1u : 0u,
			segment.key.stepLo, segment.key.stepHi, segment.key.phaseToken, 0u},
	};
}

inline bool HasNativeShape(const NativeBodyInput& input) {
	if (!input.entity || !input.generation || input.deploymentRevision > UINT32_MAX ||
		!std::isfinite(input.invulnerableRemaining)) return false;
	for (std::uint32_t axis = 0; axis < 3; ++axis) {
		if (!std::isfinite(input.nativeRoot[axis]) || !std::isfinite(input.rotatedScaledOffset[axis]) ||
			!std::isfinite(input.nativeRoot[axis] + input.rotatedScaledOffset[axis]) ||
			!std::isfinite(input.localHalf[axis]) || input.localHalf[axis] < 0.0f ||
			!std::isfinite(input.signedScale[axis]) || !std::isfinite(input.localHalf[axis] * input.signedScale[axis])) return false;
	}
	return true;
}

inline bool HasNativeGuard(const LegionResidentProjectileGuardAbi::Plate& guard) {
	if (guard.flags != LegionResidentProjectileGuardAbi::PlateReady || guard.shape > 1u ||
		!std::isfinite(guard.scale) || !(guard.scale > 0.0f) ||
		!std::isfinite(guard.facingLength) || !std::isfinite(guard.incomingLength)) return false;
	for (const auto& row : guard.worldToSocket) {
		for (const float value : row) if (!std::isfinite(value)) return false;
	}
	for (const float value : guard.capturedRoot) if (!std::isfinite(value)) return false;
	for (const float value : guard.facingXZ) if (!std::isfinite(value)) return false;
	for (const float value : guard.incomingXZ) if (!std::isfinite(value)) return false;
	return true;
}

// Capture the unique, pair-eligible occurrence, preserving the existing native
// callback order (before raw AABB/cover result pruning). No sorting/dedup here:
// the caller must invoke only after original cell duplicate & eligibility gates.
class Capture {
public:
	void Begin(std::uint64_t visit, std::uint64_t step, std::uint32_t worldRevision) {
		visit_ = visit;
		step_ = step;
		worldRevision_ = worldRevision;
		phase_ = visit && step && worldRevision ? Phase::Collecting : Phase::Invalid;
		data_.segments.clear(); data_.jobs.clear(); data_.shapes.clear();
		data_.actors.clear(); data_.scopes.clear(); data_.guards.clear(); data_.ranges.clear();
		witness_.clear(); selection_.clear();
	}
	bool BeginFlight(std::uint32_t flight, const LegionResidentProjectileBodyAbi::Segment& segment) {
		if (phase_ != Phase::Collecting || data_.segments.size() >= LegionResidentProjectileCapture::MaxFlights ||
			flight != data_.segments.size() || !segment.key.entity || !segment.segmentRevision ||
			segment.key.stepLo != static_cast<std::uint32_t>(step_) || segment.key.stepHi != static_cast<std::uint32_t>(step_ >> 32u) ||
			segment.key.phaseToken != LegionResidentProjectileCapture::ProjectilePhase || segment.key.worldRevision != worldRevision_) {
			phase_ = Phase::Invalid;
			return false;
		}
		data_.segments.push_back(segment);
		data_.ranges.push_back({static_cast<std::uint32_t>(data_.jobs.size()), 0u, true});
		phase_ = Phase::Flight;
		return true;
	}

	bool Append(const NativeBodyInput& input, const BodyExpected& expected,
		const LegionResidentProjectileGuardAbi::Plate* guard = nullptr, const GuardExpected* guardExpected = nullptr) {
		if (phase_ != Phase::Flight) return false;
		auto& range = data_.ranges.back();
		range.guardPossible |= input.guardEligible;
		const bool readyGuard = input.guardEligible && guard && HasNativeGuard(*guard);
		range.guardUnsupported |= input.guardEligible && !readyGuard;
		if (!range.complete) return false;
		if (data_.jobs.size() >= MaxCandidates || !input.entity || input.entity == data_.segments.back().sourceOwner) {
			range.complete = false;
			return false;
		}
		const auto row = static_cast<std::uint32_t>(data_.jobs.size());
		const auto flight = static_cast<std::uint32_t>(data_.segments.size() - 1u);
		const auto seed = MakePairSeed(data_.segments.back(), flight, row, range.count, input, HasNativeShape(input));
		data_.jobs.push_back(seed.job);
		data_.shapes.push_back(seed.shape);
		data_.actors.push_back(seed.actor);
		data_.scopes.push_back(seed.scope);
		LegionResidentProjectileGuardAbi::Plate plate = readyGuard ? *guard : LegionResidentProjectileGuardAbi::Plate{};
		plate.key = seed.job.key;
		plate.actorEntity = seed.job.actorEntity;
		plate.actorGeneration = seed.job.actorGeneration;
		plate.actorRevision = seed.job.actorRevision;
		plate.actorOrdinal = seed.job.actorOrdinal;
		plate.flightOrdinal = seed.job.flightOrdinal;
		plate.segmentRevision = seed.job.segmentRevision;
		plate.sourceOrdinal = seed.job.sourceOrdinal;
		data_.guards.push_back(plate);
		witness_.push_back({{input.nativeRoot[0], input.nativeRoot[1], input.nativeRoot[2]}, expected,
			guardExpected ? *guardExpected : GuardExpected{}});
		++range.count;
		return true;
	}

	void EndFlight(const SelectionExpected& selected) {
		if (phase_ != Phase::Flight) return;
		auto& segment = data_.segments.back();
		const auto& range = data_.ranges.back();
		segment.candidateBase = range.start;
		segment.candidateCount = range.count;
		selection_.push_back(selected);
		phase_ = Phase::Collecting;
	}

	// Resolve post-body GPU address bindings after native motion Seal. The resolve
	// callback should require exact native root provenance before returning indexes.
	// Candidate sourceOrdinal is relative to the actor slice; a device selector
	// must insert its independently computed world prefix and rebase separately.
	template<class Resolve>
	const Inputs* Bind(const LegionResidentProjectileCapture::Batch& shaft, Resolve&& resolve) {
		if (phase_ != Phase::Collecting || visit_ != shaft.visit || step_ != shaft.step ||
			worldRevision_ != shaft.catalog.revision || data_.segments.size() != shaft.segments.size()) return nullptr;
		for (std::size_t i = 0; i < data_.segments.size(); ++i) {
			const auto& a = data_.segments[i];
			const auto& b = shaft.segments[i];
			if (a.key.entity != b.key.entity || a.key.generation != b.key.generation ||
				a.key.creationLo != b.key.creationLo || a.key.creationHi != b.key.creationHi ||
				a.key.stepLo != b.key.stepLo || a.key.stepHi != b.key.stepHi ||
				a.key.phaseToken != b.key.phaseToken || a.key.worldRevision != b.key.worldRevision ||
				a.segmentRevision != b.segmentRevision || a.sourceOwner != b.sourceOwner ||
				std::memcmp(a.start, b.start, sizeof a.start) != 0 || std::memcmp(a.end, b.end, sizeof a.end) != 0 ||
				std::memcmp(&a.radius, &b.radius, sizeof a.radius) != 0 || a.flags != b.flags) return nullptr;
		}
		for (std::size_t i = 0; i < data_.jobs.size(); ++i) {
			auto& job = data_.jobs[i];
			if (data_.shapes[i].flags != LegionResidentProjectileBodyAbi::NativeSoldierBounds) continue;
			const MotionBinding binding = resolve(job.actorEntity, job.actorGeneration, witness_[i].nativeRoot);
			if (!binding.Valid()) continue; // retains explicit UnsupportedPose for this exact row
			job.motionIndex = binding.motionIndex;
			job.residentIndex = binding.residentIndex;
		}
		phase_ = Phase::Bound;
		return &data_;
	}

	const BodyExpected* Expected(std::uint32_t row) const { return row < witness_.size() ? &witness_[row].expected : nullptr; }
	const GuardExpected* ExpectedGuard(std::uint32_t row) const { return row < witness_.size() ? &witness_[row].guard : nullptr; }
	const SelectionExpected* Selected(std::uint32_t flight) const { return flight < selection_.size() ? &selection_[flight] : nullptr; }
private:
	enum class Phase { Invalid, Collecting, Flight, Bound };
	struct Witness { float nativeRoot[3]; BodyExpected expected; GuardExpected guard; };
	std::uint64_t visit_{}, step_{};
	std::uint32_t worldRevision_{};
	Phase phase_ = Phase::Invalid;
	Inputs data_;
	std::vector<Witness> witness_;
	std::vector<SelectionExpected> selection_;
};

inline Capture& GetCapture() {
	static Capture capture;
	return capture;
}
}
