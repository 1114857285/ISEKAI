/*
Interview Review Notes
EN: CPU-side cache for delayed battlefield GPU target-candidate results.
Focus: battlefield compute target candidate cache.
*/

#include "BattlefieldTargetCandidateCache.h"

#include <algorithm>
#include <vector>

namespace {
	// Entity ids are already dense ECS handles. A direct-index table avoids one
	// hash lookup per soldier AI tick and is filled once when the whole GPU batch
	// is consumed. Only ids touched by the previous batch are cleared.
	std::vector<BattlefieldTargetCandidate> gBattlefieldTargetCandidates;
	std::vector<uint32_t> gBattlefieldTargetCandidateActiveIds;
	BattlefieldTargetCandidateCacheStats gBattlefieldTargetCandidateStats = {};
}

void BattlefieldTargetCandidateCachePublish(
	const BattlefieldComputeOutput* outputs,
	uint32_t outputCount,
	uint32_t frameIndex) {
	for (uint32_t entityId : gBattlefieldTargetCandidateActiveIds) {
		if (entityId < gBattlefieldTargetCandidates.size()) {
			gBattlefieldTargetCandidates[entityId] = {};
		}
	}
	gBattlefieldTargetCandidateActiveIds.clear();
	gBattlefieldTargetCandidateStats.entryCount = 0;
	gBattlefieldTargetCandidateStats.totalCandidateCount = 0;
	gBattlefieldTargetCandidateStats.frameIndex = frameIndex;
	gBattlefieldTargetCandidateStats.queryHits = 0;
	gBattlefieldTargetCandidateStats.queryMisses = 0;
	if (!outputs || outputCount == 0) {
		return;
	}
	gBattlefieldTargetCandidateActiveIds.reserve((std::max)(
		gBattlefieldTargetCandidateActiveIds.capacity(),
		static_cast<size_t>(outputCount)));
	for (uint32_t i = 0; i < outputCount; ++i) {
		const BattlefieldComputeOutput& output = outputs[i];
		if (output.soldierId == 0 || output.alive == 0 || output.nearestHostileId == 0) {
			continue;
		}
		BattlefieldTargetCandidate candidate = {};
		candidate.targetEntityId = output.nearestHostileId;
		candidate.targetAlive = output.nearestHostileAlive;
		candidate.distanceSq = output.nearestHostileDistanceSq;
		candidate.candidateCount = output.candidateCount;
		candidate.frameIndex = frameIndex;
		gBattlefieldTargetCandidateStats.totalCandidateCount += output.candidateCount;
		if (output.soldierId >= gBattlefieldTargetCandidates.size()) {
			gBattlefieldTargetCandidates.resize(static_cast<size_t>(output.soldierId) + 1u);
		}
		gBattlefieldTargetCandidates[output.soldierId] = candidate;
		gBattlefieldTargetCandidateActiveIds.push_back(output.soldierId);
	}
	gBattlefieldTargetCandidateStats.entryCount = static_cast<uint32_t>(gBattlefieldTargetCandidateActiveIds.size());
}

bool BattlefieldTargetCandidateCacheTryGet(
	uint32_t soldierEntityId,
	BattlefieldTargetCandidate& outCandidate) {
	if (soldierEntityId >= gBattlefieldTargetCandidates.size() ||
		gBattlefieldTargetCandidates[soldierEntityId].targetEntityId == 0u) {
		++gBattlefieldTargetCandidateStats.queryMisses;
		return false;
	}
	outCandidate = gBattlefieldTargetCandidates[soldierEntityId];
	++gBattlefieldTargetCandidateStats.queryHits;
	return true;
}

void BattlefieldTargetCandidateCacheClear() {
	gBattlefieldTargetCandidates.clear();
	gBattlefieldTargetCandidateActiveIds.clear();
	gBattlefieldTargetCandidateStats = {};
}

BattlefieldTargetCandidateCacheStats BattlefieldTargetCandidateCacheGetStats() {
	gBattlefieldTargetCandidateStats.entryCount = static_cast<uint32_t>(gBattlefieldTargetCandidateActiveIds.size());
	return gBattlefieldTargetCandidateStats;
}
