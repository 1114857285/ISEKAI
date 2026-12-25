/*
Interview Review Notes
EN: CPU-side cache for delayed battlefield GPU target-candidate results.
Focus: battlefield compute target candidate cache.
*/

#pragma once

#include "BattlefieldComputeTypes.h"

#include <cstdint>

struct BattlefieldTargetCandidate {
	uint32_t targetEntityId = 0;
	uint32_t targetAlive = 0;
	float distanceSq = 0.0f;
	uint32_t candidateCount = 0;
	uint32_t frameIndex = 0;
};

struct BattlefieldTargetCandidateCacheStats {
	uint32_t entryCount = 0;
	uint32_t totalCandidateCount = 0;
	uint32_t frameIndex = 0;
	uint32_t queryHits = 0;
	uint32_t queryMisses = 0;
};

void BattlefieldTargetCandidateCachePublish(
	const BattlefieldComputeOutput* outputs,
	uint32_t outputCount,
	uint32_t frameIndex);

bool BattlefieldTargetCandidateCacheTryGet(
	uint32_t soldierEntityId,
	BattlefieldTargetCandidate& outCandidate);

void BattlefieldTargetCandidateCacheClear();
BattlefieldTargetCandidateCacheStats BattlefieldTargetCandidateCacheGetStats();
