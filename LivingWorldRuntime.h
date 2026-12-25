/*
D18.1 Living World authoritative runtime core.
AI_NAV: AI_NAV_D18_1_AUTO_PROGRESS AI_NAV_ISEKAI_STATE
*/

#pragma once

#include "LivingWorldTypes.h"

#include <cstddef>
#include <unordered_map>

class LivingWorldRuntime {
public:
	void Reset();
	void InitializeGreenfallPrototype(uint32_t seed);
	void Tick(float deltaTime, EcsWorld& ecsWorld);
	void SyncPlayerProxyPosition(const DirectX::XMFLOAT3& position);

	LivingActorId RegisterActor(const LivingActorDesc& desc);
	ActivityZoneId RegisterZone(const ActivityZoneDesc& desc);
	LivingPoiId RegisterPoi(const LivingPoiDesc& desc);

	void EmitEvent(const WorldEvent& event);
	void SetFact(WorldFactId id, int value, const std::string& source = "runtime", LivingActorId sourceActorId = InvalidLivingActorId, LivingPoiId sourcePoiId = InvalidLivingPoiId);
	void SetFact(const std::string& key, int value, const std::string& source = "runtime", LivingActorId sourceActorId = InvalidLivingActorId, LivingPoiId sourcePoiId = InvalidLivingPoiId);
	int GetFactValue(WorldFactId id, int fallback = 0) const;
	int GetFactValue(const std::string& key, int fallback = 0) const;

	LivingWorldDebugSnapshot BuildDebugSnapshot(size_t recentEventLimit = 12) const;
	LivingRouteReactionSnapshot BuildRouteReactionSnapshot() const;
	std::vector<OverworldEventSummary> ConsumeEventSummaries();

	const std::vector<WorldFactDef>& GetFactDefs() const { return mFactDefs; }
	bool IsInitialized() const { return mInitialized; }
	float GetWorldTime() const { return mWorldTime; }

private:
	void RegisterDefaultFacts();
	WorldFactId RegisterFactDef(const char* key, const char* debugName);
	const WorldFactDef* FindFactDef(WorldFactId id) const;
	const WorldFactDef* FindFactDef(const std::string& key) const;
	const ActivityZone* FindZone(ActivityZoneId id) const;
	ActivityZone* FindZoneMutable(ActivityZoneId id);
	const ActivityZone* FindZoneByType(ActivityZoneType type) const;
	const LivingActor* FindActor(LivingActorId id) const;
	ActivityZoneId ResolveZoneForPosition(const DirectX::XMFLOAT3& position) const;
	bool IsTownActor(const LivingActor& actor) const;
	bool IsRoadActor(const LivingActor& actor) const;
	bool IsWildActor(const LivingActor& actor) const;
	void ProcessEvent(const WorldEvent& event);
	void PushSummaryForEvent(const WorldEvent& event, const std::vector<std::string>& factsChanged, const std::vector<std::string>& reactionsUnlocked);
	void UpdateBehaviorModules(float deltaTime);
	void UpdatePerception(float deltaTime);
	void UpdateRouteSafetyProjection();
	void UpdateNpcReactionStates();
	void SetActorResponseState(LivingActor& actor, LivingResponseState state, const char* decision);
	void EmitActorReactionEvent(LivingActor& actor, WorldEventType type, const char* label);
	bool ActorHasBehavior(const LivingActor& actor, LivingBehaviorMask behavior) const;
	bool AreFactionsHostile(LivingFactionId observerFaction, LivingFactionId targetFaction) const;
	bool IsThreatForActor(const LivingActor& observer, const LivingActor& target) const;
	void ApplyThreatReaction(LivingActor& observer, const LivingActor& target, float deltaTime);
	DirectX::XMFLOAT3 ClampToZone(const DirectX::XMFLOAT3& position, const ActivityZone& zone) const;
	void MoveActorToward(LivingActor& actor, const DirectX::XMFLOAT3& destination, float speed, float deltaTime);
	void UpdateIdleBehavior(LivingActor& actor, float deltaTime);
	void UpdateWanderInZoneBehavior(LivingActor& actor, float deltaTime);
	void UpdatePatrolRouteBehavior(LivingActor& actor, float deltaTime);
	void UpdateRoadTravelBehavior(LivingActor& actor, float deltaTime);
	void UpdateFleeFromThreatBehavior(LivingActor& actor, float deltaTime);
	void UpdateLookAtPlayerBehavior(LivingActor& actor, float deltaTime);
	void UpdateCampIdleBehavior(LivingActor& actor, float deltaTime);
	void UpdateCampGuardBehavior(LivingActor& actor, float deltaTime);
	void UpdateWildCreatureWanderBehavior(LivingActor& actor, float deltaTime);

	bool mInitialized = false;
	float mWorldTime = 0.0f;
	uint32_t mSeed = 0;
	LivingActorId mNextActorId = 1;
	ActivityZoneId mNextZoneId = 1;
	LivingPoiId mNextPoiId = 1;
	WorldFactId mNextFactId = 1;

	std::vector<WorldFactDef> mFactDefs;
	std::unordered_map<std::string, WorldFactId> mFactIdsByKey;
	std::unordered_map<WorldFactId, WorldFact> mFacts;
	std::vector<WorldEvent> mPendingEvents;
	std::vector<WorldEvent> mRecentEvents;
	std::vector<LivingActor> mActors;
	std::vector<ActivityZone> mZones;
	std::vector<LivingPoi> mPois;
	std::vector<OverworldEventSummary> mEventSummaries;
	uint32_t mPerceptionChecksLastFrame = 0;
};

namespace LivingWorldFacts {
	WorldFactId VisitedOldRuinsEntrance();
	WorldFactId CollectedGlowMushroom();
	WorldFactId ClearedGoblinCamp01();
	WorldFactId SawMonsterNest();
	WorldFactId TravelerAttackedOnRoad();
	WorldFactId PlayerReturnedLowHp();
}
