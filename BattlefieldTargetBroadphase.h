#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

// Pure tactical scoring and conservative broad phase. Blocks retain CombatStats
// dense order; no nearest-K cap, radius, eligibility snapshot or pointer cache.
namespace BattlefieldTargetSelection {
struct Position { float x = 0.0f, y = 0.0f, z = 0.0f; };
inline float LengthSquared(const Position& p) { return p.x * p.x + p.y * p.y + p.z * p.z; }
inline Position Subtract(const Position& a, const Position& b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
inline float DotHorizontal(const Position& a, const Position& b) { return a.x * b.x + a.z * b.z; }
inline bool Finite(const Position& p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
inline float HealthFraction(float health, float maximum) {
	const float fraction = maximum > 0.001f ? health / maximum : 1.0f;
	// Matches EcsWorld's Clamp01, including invalid health values.
	return std::isfinite(fraction) ? (std::max)(0.0f, (std::min)(1.0f, fraction)) : 0.0f;
}

struct Query {
	Position self, slot, front, medic;
	float slotRadius = 0.0f;
	float engagementDepth = 0.0f;
	bool backline = false;
	bool breaker = false;
	bool lineShield = false;
	bool eliteSword = false;
	bool medicValid = false;
	bool threatenedBackline = false;
};
struct Candidate {
	Position position;
	float health = 0.0f;
	float maximumHealth = 0.0f;
	bool preferred = false;
	bool tacticEnabled = false;
	bool squadMatches = false;
	bool rangedRole = false;
	bool backline = false;
};
struct Weights {
	static constexpr float PreferredBackline = 900.0f, PreferredFrontline = 260.0f;
	static constexpr float WoundedBackline = 260.0f, WoundedFrontline = 140.0f;
	static constexpr float Squad = 420.0f, RangedBackline = -60.0f, RangedFrontline = 120.0f;
	static constexpr float Breaker = 760.0f, BreakerProgressLimit = 36.0f, BreakerProgressScale = 10.0f;
	static constexpr float ShieldPenalty = 520.0f;
	static constexpr float MedicShield = 2450.0f, MedicEliteSword = 2250.0f;
	static constexpr float MedicBackline = 1450.0f, MedicFrontline = 1850.0f;
	static constexpr float Threatened = 1850.0f, Penetrated = 1200.0f;
	static constexpr float ForwardScale = 7.0f, LateralScale = 5.0f, BehindPenalty = 950.0f;
	static constexpr float ForwardBreakerLimit = 60.0f, ForwardBreakerScale = 6.0f;
};
inline float MedicPriority(const Query& q) {
	return q.lineShield ? Weights::MedicShield : q.eliteSword ? Weights::MedicEliteSword :
		q.backline ? Weights::MedicBackline : Weights::MedicFrontline;
}

// Operation/branch order is the original tactical selector's order. The audit
// full scan calls this same function, and the pure test retains the old formula.
inline float Score(const Query& q, const Candidate& target) {
	const Position toTarget = { target.position.x - q.self.x, 0.0f, target.position.z - q.self.z };
	const float distanceSq = LengthSquared(toTarget);
	const Position targetToSlot = { target.position.x - q.slot.x, 0.0f, target.position.z - q.slot.z };
	const float slotDistanceSq = LengthSquared(targetToSlot);
	const float frontProgress = DotHorizontal(targetToSlot, q.front);
	const float selfProgress = DotHorizontal(Subtract(q.self, q.slot), q.front);
	float score = distanceSq;
	if (target.preferred) score -= q.backline ? Weights::PreferredBackline : Weights::PreferredFrontline;
	score -= (1.0f - HealthFraction(target.health, target.maximumHealth)) *
		(q.backline ? Weights::WoundedBackline : Weights::WoundedFrontline);
	if (target.tacticEnabled) {
		if (target.squadMatches) score -= Weights::Squad;
		if (target.rangedRole) score += q.backline ? Weights::RangedBackline : Weights::RangedFrontline;
		if (q.breaker && target.backline && frontProgress > 6.0f) {
			score -= Weights::Breaker;
			score -= (std::min)(selfProgress, Weights::BreakerProgressLimit) * Weights::BreakerProgressScale;
		}
		if (q.lineShield && target.backline && frontProgress > q.engagementDepth * 0.65f) score += Weights::ShieldPenalty;
	}
	if (q.medicValid) {
		const float medicDistanceSq = LengthSquared(Subtract(target.position, q.medic));
		if (medicDistanceSq <= 14.5f * 14.5f) score -= MedicPriority(q);
	}
	if (q.backline) {
		const float protectRadius = (std::max)(q.slotRadius * 2.2f, 10.0f);
		const bool penetrated = slotDistanceSq <= protectRadius * protectRadius || frontProgress < -2.0f;
		if (penetrated) score -= q.threatenedBackline ? Weights::Threatened : Weights::Penetrated;
		else score += (std::max)(0.0f, frontProgress) * Weights::ForwardScale;
	}
	else {
		const float lateral = std::fabs(targetToSlot.x);
		score += lateral * Weights::LateralScale;
		if (frontProgress < -4.0f) score += Weights::BehindPenalty;
		if (q.breaker && frontProgress > 10.0f) score -=
			(std::min)(frontProgress, Weights::ForwardBreakerLimit) * Weights::ForwardBreakerScale;
	}
	return score;
}

struct BoundQuery {
	Query query;
	float selfProgress = 0.0f;
	bool finite = false;
	explicit BoundQuery(const Query& q) : query(q), selfProgress(DotHorizontal(Subtract(q.self, q.slot), q.front)) {
		finite = Finite(q.self) && Finite(q.slot) && Finite(q.front) &&
			(!q.medicValid || Finite(q.medic)) && std::isfinite(q.slotRadius) &&
			std::isfinite(q.engagementDepth) && std::isfinite(selfProgress);
	}
};
struct Block {
	float minX = 0.0f, maxX = 0.0f, minZ = 0.0f, maxZ = 0.0f;
	bool initialized = false;
	bool finite = true;
	void Include(const Position& p) {
		if (!Finite(p)) { finite = false; return; }
		if (!initialized) { minX = maxX = p.x; minZ = maxZ = p.z; initialized = true; return; }
		minX = (std::min)(minX, p.x); maxX = (std::max)(maxX, p.x);
		minZ = (std::min)(minZ, p.z); maxZ = (std::max)(maxZ, p.z);
	}
	// Separate finite-radius query for local steering, not tactical scoring.
	// Invalid bounds cannot exclude anything; the live narrow phase rejects
	// invalid actor positions. Expanded old/new movement bounds stay conservative.
	bool MayIntersectRadiusXZ(const Position& center, float radius) const {
		if (!finite || !initialized || !Finite(center) || !std::isfinite(radius) || radius < 0.0f) return true;
		const float nearestX = (std::max)(minX, (std::min)(center.x, maxX));
		const float nearestZ = (std::max)(minZ, (std::min)(center.z, maxZ));
		const float distanceSq = LengthSquared({ nearestX - center.x, 0.0f, nearestZ - center.z });
		const float radiusSq = radius * radius;
		if (!std::isfinite(distanceSq) || !std::isfinite(radiusSq)) return true;
		const double guard = 16.0 * std::numeric_limits<float>::epsilon() *
			(static_cast<double>(distanceSq) + static_cast<double>(radiusSq) + 1.0);
		return static_cast<double>(distanceSq) <= static_cast<double>(radiusSq) + guard;
	}
	bool CannotImprove(const BoundQuery& boundQuery, float bestScore) const {
		if (!finite || !initialized || !boundQuery.finite || !std::isfinite(bestScore)) return false;
		const Query& q = boundQuery.query;
		const float nearestX = (std::max)(minX, (std::min)(q.self.x, maxX));
		const float nearestZ = (std::max)(minZ, (std::min)(q.self.z, maxZ));
		const float distanceSq = LengthSquared({ nearestX - q.self.x, 0.0f, nearestZ - q.self.z });
		if (!std::isfinite(distanceSq)) return false;
		float lower = distanceSq;
		// Maximum possible negative terms, in precisely the scoring order. All
		// omitted terms are nonnegative. backline and breaker may BOTH be true.
		lower -= q.backline ? Weights::PreferredBackline : Weights::PreferredFrontline;
		lower -= q.backline ? Weights::WoundedBackline : Weights::WoundedFrontline;
		lower -= Weights::Squad;
		if (q.backline) lower += Weights::RangedBackline;
		if (q.breaker) {
			lower -= Weights::Breaker;
			lower -= (std::max)(0.0f, (std::min)(boundQuery.selfProgress, Weights::BreakerProgressLimit) * Weights::BreakerProgressScale);
		}
		if (q.medicValid) lower -= MedicPriority(q);
		if (q.backline) lower -= q.threatenedBackline ? Weights::Threatened : Weights::Penetrated;
		else if (q.breaker) lower -= Weights::ForwardBreakerLimit * Weights::ForwardBreakerScale;
		if (!std::isfinite(lower)) return false;
		// Outward guard deliberately exceeds the roundoff of the distance and
		// ordered score operations. Work in double so the guard cannot overflow
		// or round back upwards for a large but finite float distance.
		const double guard = 64.0 * std::numeric_limits<float>::epsilon() *
			(std::fabs(static_cast<double>(lower)) + static_cast<double>(distanceSq) + 8192.0);
		return static_cast<double>(lower) - guard >= static_cast<double>(bestScore);
	}
};

class StableBlocks {
public:
	static constexpr std::size_t BlockSize = 32;
	static constexpr std::size_t CrowdBlockSize = 8;
	static_assert(BlockSize % CrowdBlockSize == 0, "crowd leaves must stay inside tactical blocks");
	struct Record { std::uint32_t entityId = 0, generation = 0; };
	void Reset(std::size_t count, std::size_t maximumEntityId, bool useCrowdSubBlocks = false) {
		mRecords.resize(count);
		mBlocks.assign((count + BlockSize - 1) / BlockSize, {});
		mCrowdBlocks.assign(useCrowdSubBlocks ? (count + CrowdBlockSize - 1) / CrowdBlockSize : 0, {});
		if (mOrdinalByEntity.size() <= maximumEntityId) mOrdinalByEntity.resize(maximumEntityId + 1, NoOrdinal);
	}
	void Set(std::size_t ordinal, std::uint32_t entityId, std::uint32_t generation, const Position* position) {
		mRecords[ordinal] = { entityId, generation };
		if (entityId < mOrdinalByEntity.size()) mOrdinalByEntity[entityId] = ordinal;
		Include(ordinal, position);
	}
	void Expand(std::uint32_t entityId, std::uint32_t generation, const Position* position) {
		if (entityId >= mOrdinalByEntity.size()) return;
		const std::size_t ordinal = mOrdinalByEntity[entityId];
		if (ordinal >= mRecords.size() || mRecords[ordinal].entityId != entityId || mRecords[ordinal].generation != generation) return;
		Include(ordinal, position);
	}
	std::size_t Size() const { return mRecords.size(); }
	const Block& BlockAt(std::size_t blockIndex) const { return mBlocks[blockIndex]; }
	const Block& CrowdBlockAt(std::size_t blockIndex) const { return mCrowdBlocks[blockIndex]; }
	const Record& RecordAt(std::size_t ordinal) const { return mRecords[ordinal]; }
private:
	void Include(std::size_t ordinal, const Position* position) {
		auto& parent = mBlocks[ordinal / BlockSize];
		if (position) parent.Include(*position);
		else parent.finite = false;
		if (mCrowdBlocks.empty()) return;
		auto& child = mCrowdBlocks[ordinal / CrowdBlockSize];
		if (position) child.Include(*position);
		else child.finite = false;
	}

	static constexpr std::size_t NoOrdinal = (std::numeric_limits<std::size_t>::max)();
	std::vector<Record> mRecords;
	std::vector<Block> mBlocks;
	std::vector<Block> mCrowdBlocks;
	std::vector<std::size_t> mOrdinalByEntity;
};

// The callable only captures entity identity; it must reacquire the transform
// because spawning a projectile may reallocate the component pool mid-actor.
template<class Callback>
class OnActorExit {
public:
	explicit OnActorExit(Callback callback) : mCallback(callback) {}
	~OnActorExit() { mCallback(); }
	OnActorExit(const OnActorExit&) = delete;
	OnActorExit& operator=(const OnActorExit&) = delete;
private:
	Callback mCallback;
};

// Existing authored steering radii/weights remain unchanged. Only the actual
// elite melee skill consumer needs the wider awareness query; other frontliners
// can only act on the contact neighborhood.
inline constexpr float CrowdAllyRadius = 1.35f;
inline constexpr float CrowdContactRadius = 1.65f;
inline constexpr float CrowdAwarenessRadius = 6.50f;
inline constexpr float CrowdNearOverlapDistanceSq = 1.0e-5f;
inline float CrowdQueryRadius(bool eliteSword, float targetDistance) {
	return eliteSword && targetDistance <= CrowdAwarenessRadius ? CrowdAwarenessRadius : CrowdContactRadius;
}
inline bool TryCrowdDistanceSquared(const Position& self, const Position& other, float& distanceSq) {
	if (!Finite(self) || !Finite(other)) return false;
	distanceSq = LengthSquared({ self.x - other.x, 0.0f, self.z - other.z });
	return std::isfinite(distanceSq);
}
inline Position CrowdOverlapDirection(std::uint32_t selfId, std::uint32_t otherId, const Position& heading) {
	if (selfId == otherId) return {};
	// Deterministic pair axis, no RNG/state. Reversing the pair reverses the
	// direction exactly for equal/opposite headings, even at coincident centers.
	// A longitudinal push can disappear when the final velocity is normalized:
	// choose the more transverse X/Z axis (at least 45 degrees from heading).
	// Absolute components give identical axis selection for +/- heading, without
	// normalization, division by near-zero distance, or an unbounded contribution.
	const float sign = selfId < otherId ? 1.0f : -1.0f;
	const bool xAxis = ((selfId ^ otherId) & 1u) != 0u;
	Position direction = xAxis ? Position{ sign, 0.0f, 0.0f } : Position{ 0.0f, 0.0f, sign };
	const float absX = Finite(heading) ? std::fabs(heading.x) : 0.0f;
	const float absZ = Finite(heading) ? std::fabs(heading.z) : 1.0f;
	if ((xAxis && absX > absZ) || (!xAxis && absZ > absX)) {
		direction = { -direction.z, 0.0f, direction.x };
	}
	return direction;
}
}
