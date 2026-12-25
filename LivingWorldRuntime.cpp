/*
D18.1 Living World authoritative runtime core.
AI_NAV: AI_NAV_D18_1_AUTO_PROGRESS AI_NAV_ISEKAI_STATE
*/

#include "LivingWorldRuntime.h"

#include <cstddef>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {
	constexpr WorldFactId kFactVisitedOldRuinsEntrance = 1;
	constexpr WorldFactId kFactCollectedGlowMushroom = 2;
	constexpr WorldFactId kFactClearedGoblinCamp01 = 3;
	constexpr WorldFactId kFactSawMonsterNest = 4;
	constexpr WorldFactId kFactTravelerAttackedOnRoad = 5;
	constexpr WorldFactId kFactPlayerReturnedLowHp = 6;

	void TrimRecentEvents(std::vector<WorldEvent>& events) {
		constexpr size_t kMaxRecentEvents = 32;
		if (events.size() > kMaxRecentEvents) {
			events.erase(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(events.size() - kMaxRecentEvents));
		}
	}

	void TrimEventSummaries(std::vector<OverworldEventSummary>& summaries) {
		constexpr size_t kMaxSummaries = 12;
		if (summaries.size() > kMaxSummaries) {
			summaries.erase(summaries.begin(), summaries.begin() + static_cast<std::ptrdiff_t>(summaries.size() - kMaxSummaries));
		}
	}

	uint32_t MaskOf(LivingBehaviorMask mask) {
		return static_cast<uint32_t>(mask);
	}

	DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	DirectX::XMFLOAT3 Subtract(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	DirectX::XMFLOAT3 Scale(const DirectX::XMFLOAT3& v, float scalar) {
		return { v.x * scalar, v.y * scalar, v.z * scalar };
	}

	float LengthXZ(const DirectX::XMFLOAT3& v) {
		return std::sqrt(v.x * v.x + v.z * v.z);
	}

	DirectX::XMFLOAT3 NormalizeXZOr(const DirectX::XMFLOAT3& v, const DirectX::XMFLOAT3& fallback) {
		const float length = LengthXZ(v);
		if (length <= 0.0001f) {
			return fallback;
		}
		return { v.x / length, 0.0f, v.z / length };
	}
}

const char* LivingActorTypeName(LivingActorType type) {
	switch (type) {
	case LivingActorType::Player: return "Player";
	case LivingActorType::Villager: return "Villager";
	case LivingActorType::Merchant: return "Merchant";
	case LivingActorType::Guard: return "Guard";
	case LivingActorType::Traveler: return "Traveler";
	case LivingActorType::Adventurer: return "Adventurer";
	case LivingActorType::WildCreature: return "WildCreature";
	case LivingActorType::Slime: return "Slime";
	case LivingActorType::Goblin: return "Goblin";
	case LivingActorType::Monster: return "Monster";
	default: return "Unknown";
	}
}

const char* LivingActorBehaviorStateName(LivingActorBehaviorState state) {
	switch (state) {
	case LivingActorBehaviorState::Idle: return "Idle";
	case LivingActorBehaviorState::Wandering: return "Wandering";
	case LivingActorBehaviorState::Traveling: return "Traveling";
	case LivingActorBehaviorState::Guarding: return "Guarding";
	case LivingActorBehaviorState::Fleeing: return "Fleeing";
	case LivingActorBehaviorState::Alert: return "Alert";
	case LivingActorBehaviorState::Chasing: return "Chasing";
	case LivingActorBehaviorState::Dead: return "Dead";
	default: return "Unknown";
	}
}

const char* LivingResponseStateName(LivingResponseState state) {
	switch (state) {
	case LivingResponseState::Cautious: return "Cautious";
	case LivingResponseState::WaitingForSafeRoute: return "WaitingForSafeRoute";
	case LivingResponseState::FleeingToSafety: return "FleeingToSafety";
	case LivingResponseState::ReachedSafety: return "ReachedSafety";
	case LivingResponseState::AlertPatrol: return "AlertPatrol";
	case LivingResponseState::InvestigatingThreat: return "InvestigatingThreat";
	case LivingResponseState::ReturningToPatrol: return "ReturningToPatrol";
	case LivingResponseState::ResumingTravel: return "ResumingTravel";
	default: return "None";
	}
}

const char* LivingRouteSafetyStateName(LivingRouteSafetyState state) {
	switch (state) {
	case LivingRouteSafetyState::RumoredDanger: return "RumoredDanger";
	case LivingRouteSafetyState::ConfirmedDanger: return "ConfirmedDanger";
	case LivingRouteSafetyState::ClearedRecently: return "ClearedRecently";
	default: return "Safe";
	}
}

const char* ActivityZoneTypeName(ActivityZoneType type) {
	switch (type) {
	case ActivityZoneType::Town: return "Town";
	case ActivityZoneType::Gate: return "Gate";
	case ActivityZoneType::Road: return "Road";
	case ActivityZoneType::Wild: return "Wild";
	case ActivityZoneType::Camp: return "Camp";
	case ActivityZoneType::Ruins: return "Ruins";
	default: return "Unknown";
	}
}

const char* LivingPoiTypeName(LivingPoiType type) {
	switch (type) {
	case LivingPoiType::TownCenter: return "TownCenter";
	case LivingPoiType::Gate: return "Gate";
	case LivingPoiType::RoadMarker: return "RoadMarker";
	case LivingPoiType::Forest: return "Forest";
	case LivingPoiType::Camp: return "Camp";
	case LivingPoiType::RuinsEntrance: return "RuinsEntrance";
	case LivingPoiType::ResourceNode: return "ResourceNode";
	default: return "Unknown";
	}
}

const char* WorldEventTypeName(WorldEventType type) {
	switch (type) {
	case WorldEventType::ActorSawThreat: return "ActorSawThreat";
	case WorldEventType::ActorFled: return "ActorFled";
	case WorldEventType::ActorReachedTown: return "ActorReachedTown";
	case WorldEventType::ActorKilled: return "ActorKilled";
	case WorldEventType::CampCleared: return "CampCleared";
	case WorldEventType::PoiDiscovered: return "PoiDiscovered";
	case WorldEventType::ResourceCollected: return "ResourceCollected";
	case WorldEventType::TravelerRescued: return "TravelerRescued";
	case WorldEventType::PlayerReturnedLowHp: return "PlayerReturnedLowHp";
	case WorldEventType::RoadEncounterResolved: return "RoadEncounterResolved";
	case WorldEventType::MonsterNestDiscovered: return "MonsterNestDiscovered";
	case WorldEventType::CaravanDelayedByThreat: return "CaravanDelayedByThreat";
	case WorldEventType::RouteTravelResumed: return "RouteTravelResumed";
	default: return "Unknown";
	}
}

namespace LivingWorldFacts {
	WorldFactId VisitedOldRuinsEntrance() { return kFactVisitedOldRuinsEntrance; }
	WorldFactId CollectedGlowMushroom() { return kFactCollectedGlowMushroom; }
	WorldFactId ClearedGoblinCamp01() { return kFactClearedGoblinCamp01; }
	WorldFactId SawMonsterNest() { return kFactSawMonsterNest; }
	WorldFactId TravelerAttackedOnRoad() { return kFactTravelerAttackedOnRoad; }
	WorldFactId PlayerReturnedLowHp() { return kFactPlayerReturnedLowHp; }
}

void LivingWorldRuntime::Reset() {
	mInitialized = false;
	mWorldTime = 0.0f;
	mSeed = 0;
	mNextActorId = 1;
	mNextZoneId = 1;
	mNextPoiId = 1;
	mNextFactId = 1;
	mFactDefs.clear();
	mFactIdsByKey.clear();
	mFacts.clear();
	mPendingEvents.clear();
	mRecentEvents.clear();
	mActors.clear();
	mZones.clear();
	mPois.clear();
	mEventSummaries.clear();
	mPerceptionChecksLastFrame = 0;
	RegisterDefaultFacts();
}

void LivingWorldRuntime::InitializeGreenfallPrototype(uint32_t seed) {
	Reset();
	mInitialized = true;
	mSeed = seed;

	ActivityZoneDesc greenfallTown = {};
	greenfallTown.type = ActivityZoneType::Town;
	greenfallTown.center = { 0.0f, 0.0f, 0.0f };
	greenfallTown.radius = 18.0f;
	greenfallTown.owningFactionId = 1;
	greenfallTown.debugName = "GreenfallTown";
	const ActivityZoneId greenfallTownId = RegisterZone(greenfallTown);

	// Greenfall is authored as several readable work/life clusters.  Residents use
	// these smaller zones instead of orbiting the whole settlement and collapsing
	// back into the central square after the scene's authored placement is loaded.
	ActivityZoneDesc greenfallFarm = {};
	greenfallFarm.type = ActivityZoneType::Town;
	greenfallFarm.center = { -9.25f, 0.0f, 7.75f };
	greenfallFarm.radius = 3.4f;
	greenfallFarm.owningFactionId = 1;
	greenfallFarm.debugName = "GreenfallFarmWorkCluster";
	const ActivityZoneId greenfallFarmId = RegisterZone(greenfallFarm);

	ActivityZoneDesc greenfallWell = {};
	greenfallWell.type = ActivityZoneType::Town;
	greenfallWell.center = { 0.0f, 0.0f, 2.0f };
	greenfallWell.radius = 2.4f;
	greenfallWell.owningFactionId = 1;
	greenfallWell.debugName = "GreenfallWellLifeCluster";
	const ActivityZoneId greenfallWellId = RegisterZone(greenfallWell);

	ActivityZoneDesc greenfallMarket = {};
	greenfallMarket.type = ActivityZoneType::Town;
	greenfallMarket.center = { 1.25f, 0.0f, -1.1f };
	greenfallMarket.radius = 2.8f;
	greenfallMarket.owningFactionId = 1;
	greenfallMarket.debugName = "GreenfallMarketWorkCluster";
	const ActivityZoneId greenfallMarketId = RegisterZone(greenfallMarket);

	ActivityZoneDesc greenfallGuild = {};
	greenfallGuild.type = ActivityZoneType::Town;
	greenfallGuild.center = { 8.2f, 0.0f, -4.2f };
	greenfallGuild.radius = 2.6f;
	greenfallGuild.owningFactionId = 1;
	greenfallGuild.debugName = "GreenfallGuildWorkCluster";
	const ActivityZoneId greenfallGuildId = RegisterZone(greenfallGuild);

	ActivityZoneDesc greenfallGate = {};
	greenfallGate.type = ActivityZoneType::Gate;
	greenfallGate.center = { 0.0f, 0.0f, -11.1f };
	greenfallGate.radius = 3.6f;
	greenfallGate.owningFactionId = 1;
	greenfallGate.debugName = "GreenfallGate";
	const ActivityZoneId greenfallGateId = RegisterZone(greenfallGate);

	ActivityZoneDesc road = {};
	road.type = ActivityZoneType::Road;
	road.center = { 24.0f, 0.0f, 0.0f };
	road.halfExtents = { 18.0f, 2.0f, 4.0f };
	road.radius = 20.0f;
	road.debugName = "Road_Greenfall_To_Forest";
	const ActivityZoneId roadId = RegisterZone(road);

	ActivityZoneDesc wildForest = {};
	wildForest.type = ActivityZoneType::Wild;
	wildForest.center = { 42.0f, 0.0f, 0.0f };
	wildForest.radius = 16.0f;
	wildForest.dangerLevel = 0.35f;
	wildForest.debugName = "WildForestOuter";
	const ActivityZoneId wildForestId = RegisterZone(wildForest);

	ActivityZoneDesc goblinCamp = {};
	goblinCamp.type = ActivityZoneType::Camp;
	goblinCamp.center = { 52.0f, 0.0f, -8.0f };
	goblinCamp.radius = 10.0f;
	goblinCamp.owningFactionId = 2;
	goblinCamp.dangerLevel = 0.70f;
	goblinCamp.debugName = "GoblinCamp01";
	const ActivityZoneId goblinCampId = RegisterZone(goblinCamp);

	ActivityZoneDesc oldRuins = {};
	oldRuins.type = ActivityZoneType::Ruins;
	oldRuins.center = { -18.0f, 0.0f, 0.0f };
	oldRuins.radius = 8.0f;
	oldRuins.dangerLevel = 0.55f;
	oldRuins.debugName = "OldRuinsEntrance";
	const ActivityZoneId oldRuinsId = RegisterZone(oldRuins);

	LivingPoiDesc poi = {};
	poi.type = LivingPoiType::TownCenter;
	poi.position = greenfallTown.center;
	poi.zoneId = greenfallTownId;
	poi.debugName = "GreenfallTown";
	const LivingPoiId greenfallPoi = RegisterPoi(poi);
	mZones[greenfallTownId - 1].linkedPoiId = greenfallPoi;

	poi = {};
	poi.type = LivingPoiType::Gate;
	poi.position = greenfallGate.center;
	poi.zoneId = greenfallGateId;
	poi.debugName = "GreenfallGate";
	const LivingPoiId gatePoi = RegisterPoi(poi);
	mZones[greenfallGateId - 1].linkedPoiId = gatePoi;

	poi = {};
	poi.type = LivingPoiType::RoadMarker;
	poi.position = road.center;
	poi.zoneId = roadId;
	poi.debugName = "Road_Greenfall_To_Forest";
	const LivingPoiId roadPoi = RegisterPoi(poi);
	mZones[roadId - 1].linkedPoiId = roadPoi;

	poi = {};
	poi.type = LivingPoiType::Forest;
	poi.position = wildForest.center;
	poi.zoneId = wildForestId;
	poi.debugName = "WildForestOuter";
	const LivingPoiId forestPoi = RegisterPoi(poi);
	mZones[wildForestId - 1].linkedPoiId = forestPoi;

	poi = {};
	poi.type = LivingPoiType::Camp;
	poi.position = goblinCamp.center;
	poi.zoneId = goblinCampId;
	poi.dangerLevel = goblinCamp.dangerLevel;
	poi.debugName = "GoblinCamp01";
	const LivingPoiId campPoi = RegisterPoi(poi);
	mZones[goblinCampId - 1].linkedPoiId = campPoi;

	poi = {};
	poi.type = LivingPoiType::RuinsEntrance;
	poi.position = oldRuins.center;
	poi.zoneId = oldRuinsId;
	poi.dangerLevel = oldRuins.dangerLevel;
	poi.debugName = "OldRuinsEntrance";
	const LivingPoiId ruinsPoi = RegisterPoi(poi);
	mZones[oldRuinsId - 1].linkedPoiId = ruinsPoi;

	auto registerLivingActor = [this](
		LivingActorType type,
		LivingFactionId factionId,
		ActivityZoneId homeZoneId,
		ActivityZoneId currentZoneId,
		const DirectX::XMFLOAT3& position,
		float perceptionRadius,
		const char* debugName,
		uint32_t behaviorMask,
		float threatRadius = 5.0f) {
		LivingActorDesc actor = {};
		actor.type = type;
		actor.factionId = factionId;
		actor.homeZoneId = homeZoneId;
		actor.currentZoneId = currentZoneId;
		actor.position = position;
		actor.destination = position;
		actor.perceptionRadius = perceptionRadius;
		actor.threatRadius = threatRadius;
		actor.debugName = debugName ? debugName : LivingActorTypeName(type);
		actor.behaviorMask = behaviorMask;
		RegisterActor(actor);
	};

	const uint32_t idleLook =
		LivingBehaviorMaskValue(LivingBehaviorMask::Idle) |
		LivingBehaviorMaskValue(LivingBehaviorMask::LookAtPlayer);
	const uint32_t wanderLook =
		LivingBehaviorMaskValue(LivingBehaviorMask::WanderInZone) |
		LivingBehaviorMaskValue(LivingBehaviorMask::LookAtPlayer);
	const uint32_t patrolLook =
		LivingBehaviorMaskValue(LivingBehaviorMask::PatrolRoute) |
		LivingBehaviorMaskValue(LivingBehaviorMask::LookAtPlayer);
	const uint32_t roadTravelFlee =
		LivingBehaviorMaskValue(LivingBehaviorMask::RoadTravel) |
		LivingBehaviorMaskValue(LivingBehaviorMask::FleeFromThreat);
	const uint32_t wildWanderFlee =
		LivingBehaviorMaskValue(LivingBehaviorMask::WildCreatureWander) |
		LivingBehaviorMaskValue(LivingBehaviorMask::FleeFromThreat);
	const uint32_t wildWander =
		LivingBehaviorMaskValue(LivingBehaviorMask::WildCreatureWander);
	const uint32_t campGuard =
		LivingBehaviorMaskValue(LivingBehaviorMask::CampGuard);
	const uint32_t campIdle =
		LivingBehaviorMaskValue(LivingBehaviorMask::CampIdle);
	const uint32_t campGuardIdle =
		LivingBehaviorMaskValue(LivingBehaviorMask::CampGuard) |
		LivingBehaviorMaskValue(LivingBehaviorMask::CampIdle);

	registerLivingActor(LivingActorType::Villager, 1, greenfallFarmId, greenfallFarmId, { -9.85f, 0.0f, 6.95f }, 9.0f, "Greenfall_Villager_Miller", wanderLook);
	registerLivingActor(LivingActorType::Villager, 1, greenfallFarmId, greenfallFarmId, { -8.45f, 0.0f, 8.55f }, 9.0f, "Greenfall_Villager_Herbalist", wanderLook);
	registerLivingActor(LivingActorType::Villager, 1, greenfallWellId, greenfallWellId, { 0.65f, 0.0f, 2.55f }, 9.0f, "Greenfall_Villager_Wellkeeper", wanderLook);
	registerLivingActor(LivingActorType::Villager, 1, greenfallGateId, greenfallGateId, { 1.45f, 0.0f, -10.55f }, 9.0f, "Greenfall_Villager_GateCaller", wanderLook);
	registerLivingActor(LivingActorType::Merchant, 1, greenfallMarketId, greenfallMarketId, { 1.25f, 0.0f, -1.85f }, 7.0f, "Greenfall_Merchant_Herbs", idleLook);
	registerLivingActor(LivingActorType::Guard, 1, greenfallGateId, greenfallGateId, { -1.35f, 0.0f, -11.15f }, 18.0f, "Greenfall_Guard_NorthGate", patrolLook);
	registerLivingActor(LivingActorType::Guard, 1, greenfallMarketId, greenfallMarketId, { 2.20f, 0.0f, 0.05f }, 14.0f, "Greenfall_Guard_Market", patrolLook);
	registerLivingActor(LivingActorType::Adventurer, 1, greenfallTownId, greenfallTownId, { -3.0f, 0.0f, -3.0f }, 10.0f, "Greenfall_Adventurer_Recruit", idleLook);
	registerLivingActor(LivingActorType::Adventurer, 1, greenfallGuildId, greenfallGuildId, { 7.10f, 0.0f, -4.05f }, 10.0f, "Greenfall_Adventurer_Scout", wanderLook);
	registerLivingActor(LivingActorType::Traveler, 1, roadId, greenfallGateId, { -2.35f, 0.0f, -12.05f }, 12.0f, "Greenfall_Traveler_Resting", idleLook);
	std::printf("[GreenfallStaging] localDistricts=arrival+civic+market+residential_farm+defense_edge+outside_road ambientClusters=4 centralAmbientActors=0 gateActors=3 farmActors=2 marketActors=2 guildActors=1.\n");

	registerLivingActor(LivingActorType::Guard, 1, roadId, roadId, { 40.0f, 0.0f, -5.0f }, 18.0f, "Road_Guard_Patrol", patrolLook);
	registerLivingActor(LivingActorType::Traveler, 1, roadId, roadId, { 38.0f, 0.0f, -4.0f }, 22.0f, "Road_Traveler_Eastbound", roadTravelFlee);
	registerLivingActor(LivingActorType::Merchant, 1, roadId, roadId, { 20.0f, 0.0f, 3.0f }, 16.0f, "Road_Traveler_PackMule", roadTravelFlee);

	registerLivingActor(LivingActorType::Player, 1, wildForestId, wildForestId, { 43.0f, 0.0f, -2.0f }, 0.0f, "D18_1D_PlayerProxy", LivingBehaviorMaskValue(LivingBehaviorMask::Idle));
	registerLivingActor(LivingActorType::WildCreature, 3, wildForestId, wildForestId, { 42.0f, 0.0f, 2.0f }, 12.0f, "WildForest_Critter_Deer", wildWanderFlee);
	registerLivingActor(LivingActorType::WildCreature, 3, wildForestId, wildForestId, { 35.0f, 0.0f, 6.0f }, 10.0f, "WildForest_Glowbug_Swarm", wildWanderFlee);
	registerLivingActor(LivingActorType::Slime, 2, wildForestId, wildForestId, { 39.0f, 0.0f, -1.0f }, 13.0f, "WildForest_Slime_Wanderer", wildWander);
	registerLivingActor(LivingActorType::Monster, 2, wildForestId, wildForestId, { 47.0f, 0.0f, 3.0f }, 14.0f, "WildForest_SmallMonster", wildWander);

	registerLivingActor(LivingActorType::Goblin, 2, goblinCampId, goblinCampId, { 48.0f, 0.0f, -6.0f }, 18.0f, "GoblinCamp01_Goblin_Guard", campGuardIdle);
	registerLivingActor(LivingActorType::Goblin, 2, goblinCampId, goblinCampId, { 53.0f, 0.0f, -10.0f }, 16.0f, "GoblinCamp01_Goblin_Sentry", campGuard);
	registerLivingActor(LivingActorType::Goblin, 2, goblinCampId, goblinCampId, { 50.0f, 0.0f, -3.0f }, 14.0f, "GoblinCamp01_Goblin_CampIdle", campIdle);
	registerLivingActor(LivingActorType::Goblin, 2, goblinCampId, goblinCampId, { 55.0f, 0.0f, -6.0f }, 14.0f, "GoblinCamp01_Goblin_CratePicker", campIdle);

	SetFact(LivingWorldFacts::VisitedOldRuinsEntrance(), 0, "InitializeGreenfallPrototype");
	SetFact(LivingWorldFacts::CollectedGlowMushroom(), 0, "InitializeGreenfallPrototype");
	SetFact(LivingWorldFacts::ClearedGoblinCamp01(), 0, "InitializeGreenfallPrototype");
	SetFact(LivingWorldFacts::SawMonsterNest(), 0, "InitializeGreenfallPrototype");
	SetFact(LivingWorldFacts::TravelerAttackedOnRoad(), 0, "InitializeGreenfallPrototype");
	SetFact(LivingWorldFacts::PlayerReturnedLowHp(), 0, "InitializeGreenfallPrototype");

	WorldEvent event = {};
	event.type = WorldEventType::PoiDiscovered;
	event.poiId = greenfallPoi;
	event.zoneId = greenfallTownId;
	event.worldPosition = greenfallTown.center;
	event.timestamp = mWorldTime;
	event.debugLabel = "LivingWorld initialized Greenfall prototype";
	EmitEvent(event);
}

void LivingWorldRuntime::Tick(float deltaTime, EcsWorld&) {
	if (!mInitialized) {
		return;
	}
	if (deltaTime > 0.0f) {
		mWorldTime += deltaTime;
	}
	UpdateRouteSafetyProjection();
	UpdateNpcReactionStates();
	UpdateBehaviorModules(deltaTime);
	UpdatePerception(deltaTime);
	std::vector<WorldEvent> events;
	events.swap(mPendingEvents);
	for (WorldEvent event : events) {
		if (event.timestamp <= 0.0f) {
			event.timestamp = mWorldTime;
		}
		ProcessEvent(event);
		mRecentEvents.push_back(event);
	}
	TrimRecentEvents(mRecentEvents);
	TrimEventSummaries(mEventSummaries);
}

void LivingWorldRuntime::SyncPlayerProxyPosition(const DirectX::XMFLOAT3& position) {
	if (!mInitialized ||
		!std::isfinite(position.x) ||
		!std::isfinite(position.y) ||
		!std::isfinite(position.z)) {
		return;
	}

	const ActivityZoneId resolvedZone = ResolveZoneForPosition(position);
	for (LivingActor& actor : mActors) {
		if (actor.type != LivingActorType::Player && actor.debugName != "D18_1D_PlayerProxy") {
			continue;
		}
		const DirectX::XMFLOAT3 previous = actor.position;
		actor.position = position;
		actor.destination = position;
		actor.alive = true;
		if (resolvedZone != InvalidActivityZoneId) {
			actor.currentZoneId = resolvedZone;
		}
		const DirectX::XMFLOAT3 delta = Subtract(position, previous);
		if (LengthXZ(delta) > 0.001f) {
			actor.facingYawRadians = std::atan2(delta.x, delta.z);
		}
		return;
	}
}

LivingActorId LivingWorldRuntime::RegisterActor(const LivingActorDesc& desc) {
	LivingActor actor = {};
	actor.actorId = mNextActorId++;
	actor.entity = desc.entity;
	actor.type = desc.type;
	actor.factionId = desc.factionId;
	actor.homeZoneId = desc.homeZoneId;
	actor.currentZoneId = desc.currentZoneId;
	actor.position = desc.position;
	actor.destination = desc.destination;
	actor.behaviorMask = desc.behaviorMask;
	actor.hp = desc.hp;
	actor.alive = desc.hp > 0.0f;
	actor.behaviorState = actor.alive ? LivingActorBehaviorState::Idle : LivingActorBehaviorState::Dead;
	actor.responseState = LivingResponseState::None;
	actor.perceptionRadius = desc.perceptionRadius;
	actor.threatRadius = desc.threatRadius;
	actor.nextThinkTime = mWorldTime;
	actor.nextPerceptionTime = mWorldTime;
	actor.facingYawRadians = 0.0f;
	actor.responseStateChangedTime = mWorldTime;
	actor.debugName = desc.debugName.empty() ? LivingActorTypeName(desc.type) : desc.debugName;
	mActors.push_back(actor);
	return actor.actorId;
}

ActivityZoneId LivingWorldRuntime::RegisterZone(const ActivityZoneDesc& desc) {
	ActivityZone zone = {};
	zone.zoneId = mNextZoneId++;
	zone.type = desc.type;
	zone.center = desc.center;
	zone.halfExtents = desc.halfExtents;
	zone.radius = desc.radius;
	zone.owningFactionId = desc.owningFactionId;
	zone.dangerLevel = desc.dangerLevel;
	zone.baseDangerLevel = desc.dangerLevel;
	zone.routeSafetyState = desc.routeSafetyState;
	zone.linkedPoiId = desc.linkedPoiId;
	zone.debugName = desc.debugName.empty() ? ActivityZoneTypeName(desc.type) : desc.debugName;
	mZones.push_back(zone);
	return zone.zoneId;
}

LivingPoiId LivingWorldRuntime::RegisterPoi(const LivingPoiDesc& desc) {
	LivingPoi poi = {};
	poi.poiId = mNextPoiId++;
	poi.type = desc.type;
	poi.position = desc.position;
	poi.zoneId = desc.zoneId;
	poi.dangerLevel = desc.dangerLevel;
	poi.debugName = desc.debugName.empty() ? LivingPoiTypeName(desc.type) : desc.debugName;
	mPois.push_back(poi);
	return poi.poiId;
}

void LivingWorldRuntime::EmitEvent(const WorldEvent& event) {
	WorldEvent queued = event;
	if (queued.timestamp <= 0.0f) {
		queued.timestamp = mWorldTime;
	}
	mPendingEvents.push_back(queued);
}

void LivingWorldRuntime::SetFact(WorldFactId id, int value, const std::string& source, LivingActorId sourceActorId, LivingPoiId sourcePoiId) {
	if (id == InvalidWorldFactId) {
		return;
	}
	WorldFact& fact = mFacts[id];
	fact.id = id;
	fact.value = value;
	fact.timestamp = mWorldTime;
	fact.sourceActorId = sourceActorId;
	fact.sourcePoiId = sourcePoiId;
	fact.source = source;
}

void LivingWorldRuntime::SetFact(const std::string& key, int value, const std::string& source, LivingActorId sourceActorId, LivingPoiId sourcePoiId) {
	const WorldFactDef* def = FindFactDef(key);
	if (!def) {
		return;
	}
	SetFact(def->id, value, source, sourceActorId, sourcePoiId);
}

int LivingWorldRuntime::GetFactValue(WorldFactId id, int fallback) const {
	const auto it = mFacts.find(id);
	return it != mFacts.end() ? it->second.value : fallback;
}

int LivingWorldRuntime::GetFactValue(const std::string& key, int fallback) const {
	const WorldFactDef* def = FindFactDef(key);
	return def ? GetFactValue(def->id, fallback) : fallback;
}

LivingWorldDebugSnapshot LivingWorldRuntime::BuildDebugSnapshot(size_t recentEventLimit) const {
	LivingWorldDebugSnapshot snapshot = {};
	snapshot.initialized = mInitialized;
	snapshot.worldTime = mWorldTime;
	snapshot.livingActorCount = static_cast<uint32_t>(mActors.size());
	for (const LivingActor& actor : mActors) {
		if (IsTownActor(actor)) {
			++snapshot.townNpcCount;
		}
		if (IsRoadActor(actor)) {
			++snapshot.roadTravelerCount;
		}
		if (IsWildActor(actor)) {
			++snapshot.wildCreatureCount;
		}
		if (actor.responseState == LivingResponseState::WaitingForSafeRoute) {
			++snapshot.caravanWaitingCount;
		}
		if (actor.responseState == LivingResponseState::FleeingToSafety) {
			++snapshot.travelerFleeingCount;
		}
		if (actor.responseState == LivingResponseState::AlertPatrol) {
			++snapshot.guardAlertCount;
		}
		if (actor.responseState == LivingResponseState::InvestigatingThreat) {
			++snapshot.guardInvestigatingCount;
		}
	}
	snapshot.zoneCount = static_cast<uint32_t>(mZones.size());
	snapshot.poiCount = static_cast<uint32_t>(mPois.size());
	snapshot.worldFactCount = static_cast<uint32_t>(mFactDefs.size());
	snapshot.pendingWorldEventCount = static_cast<uint32_t>(mPendingEvents.size());
	snapshot.eventSummaryCount = static_cast<uint32_t>(mEventSummaries.size());
	snapshot.perceptionChecksPerFrame = mPerceptionChecksLastFrame;

	const size_t recentCount = (std::min)(recentEventLimit, mRecentEvents.size());
	const size_t recentStart = mRecentEvents.size() - recentCount;
	for (size_t i = recentStart; i < mRecentEvents.size(); ++i) {
		const WorldEvent& event = mRecentEvents[i];
		WorldEventDebugEntry entry = {};
		entry.type = event.type;
		entry.typeName = WorldEventTypeName(event.type);
		entry.actorId = event.actorId;
		entry.targetActorId = event.targetActorId;
		entry.poiId = event.poiId;
		entry.zoneId = event.zoneId;
		entry.timestamp = event.timestamp;
		entry.debugLabel = event.debugLabel;
		snapshot.recentEvents.push_back(entry);
	}

	for (const WorldFactDef& def : mFactDefs) {
		WorldFactDebugEntry entry = {};
		entry.id = def.id;
		entry.key = def.key ? def.key : "";
		entry.debugName = def.debugName ? def.debugName : "";
		const auto factIt = mFacts.find(def.id);
		if (factIt != mFacts.end()) {
			entry.value = factIt->second.value;
			entry.timestamp = factIt->second.timestamp;
			entry.source = factIt->second.source;
		}
		snapshot.worldFacts.push_back(entry);
	}

	for (const LivingActor& actor : mActors) {
		LivingActorDebugEntry entry = {};
		entry.actorId = actor.actorId;
		entry.debugName = actor.debugName;
		entry.typeName = LivingActorTypeName(actor.type);
		entry.stateName = LivingActorBehaviorStateName(actor.behaviorState);
		entry.responseStateName = LivingResponseStateName(actor.responseState);
		entry.behaviorMask = actor.behaviorMask;
		entry.currentZoneId = actor.currentZoneId;
		entry.currentTargetActorId = actor.currentTargetActorId;
		entry.position = actor.position;
		entry.destination = actor.destination;
		entry.hp = actor.hp;
		entry.nextThinkTime = actor.nextThinkTime;
		entry.facingYawRadians = actor.facingYawRadians;
		entry.responseStateChangedTime = actor.responseStateChangedTime;
		entry.lastThreatActorId = actor.lastThreatActorId;
		entry.routeSafetyDecision = actor.routeSafetyDecision;
		entry.lastWorldEventEmitted = actor.lastWorldEventEmitted;
		entry.alive = actor.alive;
		snapshot.actors.push_back(entry);
	}

	for (const ActivityZone& zone : mZones) {
		ActivityZoneDebugEntry entry = {};
		entry.zoneId = zone.zoneId;
		entry.debugName = zone.debugName;
		entry.typeName = ActivityZoneTypeName(zone.type);
		entry.dangerLevel = zone.dangerLevel;
		entry.routeSafetyStateName = LivingRouteSafetyStateName(zone.routeSafetyState);
		entry.activeThreatActorId = zone.activeThreatActorId;
		entry.activeCampThreatPoiId = zone.activeCampThreatPoiId;
		entry.lastThreatTime = zone.lastThreatTime;
		entry.lastResolvedThreatTime = zone.lastResolvedThreatTime;
		entry.threatPosition = zone.threatPosition;
		entry.linkedPoiId = zone.linkedPoiId;
		snapshot.zones.push_back(entry);
	}

	for (const LivingPoi& poi : mPois) {
		LivingPoiDebugEntry entry = {};
		entry.poiId = poi.poiId;
		entry.debugName = poi.debugName;
		entry.typeName = LivingPoiTypeName(poi.type);
		entry.zoneId = poi.zoneId;
		entry.dangerLevel = poi.dangerLevel;
		snapshot.pois.push_back(entry);
	}

	for (const OverworldEventSummary& summary : mEventSummaries) {
		OverworldEventSummaryDebugEntry entry = {};
		entry.title = summary.title;
		entry.description = summary.description;
		entry.factsChanged = summary.factsChanged;
		entry.reactionsUnlocked = summary.reactionsUnlocked;
		snapshot.summaries.push_back(entry);
	}

	return snapshot;
}

LivingRouteReactionSnapshot LivingWorldRuntime::BuildRouteReactionSnapshot() const {
	LivingRouteReactionSnapshot snapshot = {};
	for (const ActivityZone& zone : mZones) {
		if (zone.debugName != "Road_Greenfall_To_Forest") {
			continue;
		}
		snapshot.valid = true;
		snapshot.zoneId = zone.debugName;
		snapshot.routeSafetyState = zone.routeSafetyState;
		snapshot.dangerLevel = zone.dangerLevel;
		snapshot.activeThreatActorId = zone.activeThreatActorId;
		snapshot.activeCampThreatPoiId = zone.activeCampThreatPoiId;
		snapshot.threatPosition = zone.threatPosition;
		snapshot.lastThreatTime = zone.lastThreatTime;
		snapshot.lastResolvedThreatTime = zone.lastResolvedThreatTime;
		break;
	}
	for (const LivingActor& actor : mActors) {
		switch (actor.responseState) {
		case LivingResponseState::WaitingForSafeRoute: ++snapshot.caravanWaitingCount; break;
		case LivingResponseState::FleeingToSafety: ++snapshot.travelerFleeingCount; break;
		case LivingResponseState::AlertPatrol: ++snapshot.guardAlertCount; break;
		case LivingResponseState::InvestigatingThreat: ++snapshot.guardInvestigatingCount; break;
		default: break;
		}
	}
	return snapshot;
}

std::vector<OverworldEventSummary> LivingWorldRuntime::ConsumeEventSummaries() {
	std::vector<OverworldEventSummary> summaries;
	summaries.swap(mEventSummaries);
	return summaries;
}

void LivingWorldRuntime::RegisterDefaultFacts() {
	RegisterFactDef("visitedOldRuinsEntrance", "Visited Old Ruins Entrance");
	RegisterFactDef("collectedGlowMushroom", "Collected Glow Mushroom");
	RegisterFactDef("clearedGoblinCamp01", "Cleared Goblin Camp 01");
	RegisterFactDef("sawMonsterNest", "Saw Monster Nest");
	RegisterFactDef("travelerAttackedOnRoad", "Traveler Attacked On Road");
	RegisterFactDef("playerReturnedLowHp", "Player Returned Low HP");
}

WorldFactId LivingWorldRuntime::RegisterFactDef(const char* key, const char* debugName) {
	const WorldFactId id = mNextFactId++;
	WorldFactDef def = {};
	def.id = id;
	def.key = key;
	def.debugName = debugName;
	mFactDefs.push_back(def);
	mFactIdsByKey[key ? key : ""] = id;
	return id;
}

const WorldFactDef* LivingWorldRuntime::FindFactDef(WorldFactId id) const {
	for (const WorldFactDef& def : mFactDefs) {
		if (def.id == id) {
			return &def;
		}
	}
	return nullptr;
}

const WorldFactDef* LivingWorldRuntime::FindFactDef(const std::string& key) const {
	const auto it = mFactIdsByKey.find(key);
	if (it == mFactIdsByKey.end()) {
		return nullptr;
	}
	return FindFactDef(it->second);
}

const ActivityZone* LivingWorldRuntime::FindZone(ActivityZoneId id) const {
	if (id == InvalidActivityZoneId) {
		return nullptr;
	}
	for (const ActivityZone& zone : mZones) {
		if (zone.zoneId == id) {
			return &zone;
		}
	}
	return nullptr;
}

ActivityZone* LivingWorldRuntime::FindZoneMutable(ActivityZoneId id) {
	if (id == InvalidActivityZoneId) {
		return nullptr;
	}
	for (ActivityZone& zone : mZones) {
		if (zone.zoneId == id) {
			return &zone;
		}
	}
	return nullptr;
}

const ActivityZone* LivingWorldRuntime::FindZoneByType(ActivityZoneType type) const {
	for (const ActivityZone& zone : mZones) {
		if (zone.type == type) {
			return &zone;
		}
	}
	return nullptr;
}

const LivingActor* LivingWorldRuntime::FindActor(LivingActorId id) const {
	for (const LivingActor& actor : mActors) {
		if (actor.actorId == id) {
			return &actor;
		}
	}
	return nullptr;
}

ActivityZoneId LivingWorldRuntime::ResolveZoneForPosition(const DirectX::XMFLOAT3& position) const {
	ActivityZoneId bestZone = InvalidActivityZoneId;
	float bestDistanceSq = std::numeric_limits<float>::max();
	for (const ActivityZone& zone : mZones) {
		const float dx = position.x - zone.center.x;
		const float dy = position.y - zone.center.y;
		const float dz = position.z - zone.center.z;
		const float distanceSq = dx * dx + dz * dz;
		const float radius = (std::max)(zone.radius, 0.001f);
		const bool insideRadius = distanceSq <= radius * radius;
		const bool insideBox =
			std::fabs(dx) <= (std::max)(zone.halfExtents.x, radius) &&
			std::fabs(dy) <= (std::max)(zone.halfExtents.y, 2.0f) &&
			std::fabs(dz) <= (std::max)(zone.halfExtents.z, radius);
		if ((insideRadius || insideBox) && distanceSq < bestDistanceSq) {
			bestDistanceSq = distanceSq;
			bestZone = zone.zoneId;
		}
	}
	if (bestZone != InvalidActivityZoneId) {
		return bestZone;
	}
	for (const ActivityZone& zone : mZones) {
		const float dx = position.x - zone.center.x;
		const float dz = position.z - zone.center.z;
		const float distanceSq = dx * dx + dz * dz;
		if (distanceSq < bestDistanceSq) {
			bestDistanceSq = distanceSq;
			bestZone = zone.zoneId;
		}
	}
	return bestZone;
}

bool LivingWorldRuntime::IsTownActor(const LivingActor& actor) const {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	return zone &&
		(zone->type == ActivityZoneType::Town || zone->type == ActivityZoneType::Gate) &&
		actor.type != LivingActorType::Player;
}

bool LivingWorldRuntime::IsRoadActor(const LivingActor& actor) const {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	return zone &&
		zone->type == ActivityZoneType::Road &&
		(actor.type == LivingActorType::Traveler || actor.type == LivingActorType::Merchant);
}

bool LivingWorldRuntime::IsWildActor(const LivingActor& actor) const {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	return zone &&
		zone->type == ActivityZoneType::Wild &&
		(actor.type == LivingActorType::WildCreature ||
			actor.type == LivingActorType::Slime ||
			actor.type == LivingActorType::Monster);
}

void LivingWorldRuntime::UpdateRouteSafetyProjection() {
	ActivityZone* road = nullptr;
	ActivityZone* camp = nullptr;
	for (ActivityZone& zone : mZones) {
		if (zone.debugName == "Road_Greenfall_To_Forest") {
			road = &zone;
		}
		else if (zone.debugName == "GoblinCamp01") {
			camp = &zone;
		}
	}
	if (!road) {
		return;
	}

	const bool campCleared = GetFactValue(LivingWorldFacts::ClearedGoblinCamp01(), 0) > 0;
	bool campThreatActive = false;
	if (!campCleared && camp) {
		for (const LivingActor& actor : mActors) {
			if (actor.alive && actor.type == LivingActorType::Goblin &&
				(actor.currentZoneId == camp->zoneId || actor.homeZoneId == camp->zoneId)) {
				campThreatActive = true;
				break;
			}
		}
	}

	const LivingActor* activeThreat = FindActor(road->activeThreatActorId);
	const bool confirmedThreatActive = activeThreat && activeThreat->alive;
	if (campCleared) {
		if (road->routeSafetyState == LivingRouteSafetyState::RumoredDanger ||
			road->routeSafetyState == LivingRouteSafetyState::ConfirmedDanger) {
			road->lastResolvedThreatTime = mWorldTime;
		}
		road->activeThreatActorId = InvalidLivingActorId;
		road->activeCampThreatPoiId = InvalidLivingPoiId;
		road->dangerLevel = 0.10f;
		road->routeSafetyState = mWorldTime - road->lastResolvedThreatTime < 45.0f
			? LivingRouteSafetyState::ClearedRecently
			: LivingRouteSafetyState::Safe;
		return;
	}

	if (confirmedThreatActive) {
		road->routeSafetyState = LivingRouteSafetyState::ConfirmedDanger;
		road->dangerLevel = 0.90f;
		road->threatPosition = activeThreat->position;
		return;
	}
	road->activeThreatActorId = InvalidLivingActorId;
	if (campThreatActive) {
		road->routeSafetyState = LivingRouteSafetyState::RumoredDanger;
		road->dangerLevel = 0.45f;
		road->activeCampThreatPoiId = camp ? camp->linkedPoiId : InvalidLivingPoiId;
		road->threatPosition = camp ? camp->center : road->center;
		return;
	}

	road->routeSafetyState = LivingRouteSafetyState::Safe;
	road->dangerLevel = road->baseDangerLevel;
	road->activeCampThreatPoiId = InvalidLivingPoiId;
	road->threatPosition = road->center;
}

void LivingWorldRuntime::SetActorResponseState(
	LivingActor& actor,
	LivingResponseState state,
	const char* decision) {
	actor.routeSafetyDecision = decision ? decision : "";
	if (actor.responseState == state) {
		return;
	}
	actor.responseState = state;
	actor.responseStateChangedTime = mWorldTime;
	actor.lastReactionTime = mWorldTime;
}

void LivingWorldRuntime::EmitActorReactionEvent(
	LivingActor& actor,
	WorldEventType type,
	const char* label) {
	if (mWorldTime + 0.0001f < actor.reactionCooldownUntil) {
		return;
	}
	WorldEvent event = {};
	event.type = type;
	event.actorId = actor.actorId;
	event.targetActorId = actor.currentTargetActorId;
	event.zoneId = actor.currentZoneId;
	event.factionId = actor.factionId;
	event.worldPosition = actor.position;
	event.timestamp = mWorldTime;
	event.debugLabel = label ? label : actor.debugName + " changed reaction";
	actor.lastWorldEventEmitted = WorldEventTypeName(type);
	actor.reactionCooldownUntil = mWorldTime + 8.0f;
	EmitEvent(event);
}

void LivingWorldRuntime::UpdateNpcReactionStates() {
	const ActivityZone* road = nullptr;
	const ActivityZone* gate = nullptr;
	for (const ActivityZone& zone : mZones) {
		if (zone.debugName == "Road_Greenfall_To_Forest") {
			road = &zone;
		}
		else if (zone.debugName == "GreenfallGate") {
			gate = &zone;
		}
	}
	if (!road) {
		return;
	}

	for (LivingActor& actor : mActors) {
		if (!actor.alive) {
			continue;
		}
		const bool assignedToRoad = actor.homeZoneId == road->zoneId || actor.currentZoneId == road->zoneId;
		if (actor.type == LivingActorType::Traveler && actor.responseState == LivingResponseState::FleeingToSafety) {
			if (gate && LengthXZ(Subtract(gate->center, actor.position)) <= 1.25f) {
				actor.currentTargetActorId = InvalidLivingActorId;
				actor.currentZoneId = gate->zoneId;
				SetActorResponseState(actor, LivingResponseState::ReachedSafety, "reached Greenfall gate");
				actor.behaviorState = LivingActorBehaviorState::Idle;
				actor.destination = actor.position;
				EmitActorReactionEvent(actor, WorldEventType::ActorReachedTown, "Traveler reached safety at Greenfall Gate");
			}
			continue;
		}

		if (assignedToRoad && actor.type == LivingActorType::Merchant) {
			if (road->routeSafetyState == LivingRouteSafetyState::ConfirmedDanger) {
				const bool enteredWaiting = actor.responseState != LivingResponseState::WaitingForSafeRoute;
				SetActorResponseState(actor, LivingResponseState::WaitingForSafeRoute, "confirmed danger: return to gate and wait");
				if (enteredWaiting) {
					EmitActorReactionEvent(actor, WorldEventType::CaravanDelayedByThreat, "Caravan delayed by confirmed road threat");
				}
			}
			else if (road->routeSafetyState == LivingRouteSafetyState::RumoredDanger) {
				SetActorResponseState(actor, LivingResponseState::Cautious, "rumored danger: reduce travel speed");
			}
			else if (actor.responseState == LivingResponseState::WaitingForSafeRoute ||
				actor.responseState == LivingResponseState::Cautious) {
				SetActorResponseState(actor, LivingResponseState::ResumingTravel, "route cleared: resume travel");
				EmitActorReactionEvent(actor, WorldEventType::RouteTravelResumed, "Caravan resumed travel after route cleared");
			}
			else if (actor.responseState == LivingResponseState::ResumingTravel &&
				mWorldTime - actor.responseStateChangedTime >= 8.0f) {
				SetActorResponseState(actor, LivingResponseState::None, "normal road travel");
			}
			continue;
		}

		if (assignedToRoad && actor.type == LivingActorType::Traveler &&
			actor.responseState != LivingResponseState::ReachedSafety) {
			if (road->routeSafetyState == LivingRouteSafetyState::ConfirmedDanger ||
				road->routeSafetyState == LivingRouteSafetyState::RumoredDanger) {
				SetActorResponseState(actor, LivingResponseState::Cautious, "road danger: travel cautiously");
			}
			else if (actor.responseState == LivingResponseState::Cautious) {
				SetActorResponseState(actor, LivingResponseState::ResumingTravel, "route cleared: resume travel");
			}
			else if (actor.responseState == LivingResponseState::ResumingTravel &&
				mWorldTime - actor.responseStateChangedTime >= 8.0f) {
				SetActorResponseState(actor, LivingResponseState::None, "normal road travel");
			}
			continue;
		}

		if (actor.type == LivingActorType::Guard) {
			if (road->routeSafetyState == LivingRouteSafetyState::ConfirmedDanger) {
				SetActorResponseState(actor, LivingResponseState::InvestigatingThreat, "confirmed danger: investigate road threat");
			}
			else if (road->routeSafetyState == LivingRouteSafetyState::RumoredDanger) {
				SetActorResponseState(actor, LivingResponseState::AlertPatrol, "camp rumor: patrol road on alert");
			}
			else if (actor.responseState == LivingResponseState::InvestigatingThreat ||
				actor.responseState == LivingResponseState::AlertPatrol) {
				SetActorResponseState(actor, LivingResponseState::ReturningToPatrol, "threat resolved: return to patrol");
			}
			else if (actor.responseState == LivingResponseState::ReturningToPatrol &&
				mWorldTime - actor.responseStateChangedTime >= 8.0f) {
				SetActorResponseState(actor, LivingResponseState::None, "normal patrol");
			}
		}
	}
}

void LivingWorldRuntime::UpdateBehaviorModules(float deltaTime) {
	struct BehaviorModuleDef {
		LivingBehaviorType type = LivingBehaviorType::Idle;
		LivingBehaviorMask mask = LivingBehaviorMask::Idle;
		void (LivingWorldRuntime::*update)(LivingActor&, float) = nullptr;
	};

	static const BehaviorModuleDef kModules[] = {
		{ LivingBehaviorType::Idle, LivingBehaviorMask::Idle, &LivingWorldRuntime::UpdateIdleBehavior },
		{ LivingBehaviorType::WanderInZone, LivingBehaviorMask::WanderInZone, &LivingWorldRuntime::UpdateWanderInZoneBehavior },
		{ LivingBehaviorType::PatrolRoute, LivingBehaviorMask::PatrolRoute, &LivingWorldRuntime::UpdatePatrolRouteBehavior },
		{ LivingBehaviorType::RoadTravel, LivingBehaviorMask::RoadTravel, &LivingWorldRuntime::UpdateRoadTravelBehavior },
		{ LivingBehaviorType::FleeFromThreat, LivingBehaviorMask::FleeFromThreat, &LivingWorldRuntime::UpdateFleeFromThreatBehavior },
		{ LivingBehaviorType::LookAtPlayer, LivingBehaviorMask::LookAtPlayer, &LivingWorldRuntime::UpdateLookAtPlayerBehavior },
		{ LivingBehaviorType::CampIdle, LivingBehaviorMask::CampIdle, &LivingWorldRuntime::UpdateCampIdleBehavior },
		{ LivingBehaviorType::CampGuard, LivingBehaviorMask::CampGuard, &LivingWorldRuntime::UpdateCampGuardBehavior },
		{ LivingBehaviorType::WildCreatureWander, LivingBehaviorMask::WildCreatureWander, &LivingWorldRuntime::UpdateWildCreatureWanderBehavior }
	};

	const float thinkDelta = (std::max)(deltaTime, 0.25f);
	for (LivingActor& actor : mActors) {
		if (!actor.alive || mWorldTime + 0.0001f < actor.nextThinkTime) {
			continue;
		}
		for (const BehaviorModuleDef& module : kModules) {
			if (ActorHasBehavior(actor, module.mask) && module.update) {
				(this->*module.update)(actor, thinkDelta);
			}
		}
		actor.nextThinkTime = mWorldTime + 0.35f + static_cast<float>(actor.actorId % 4u) * 0.07f;
	}
}

void LivingWorldRuntime::UpdatePerception(float deltaTime) {
	mPerceptionChecksLastFrame = 0;
	if (mActors.empty()) {
		return;
	}
	const float perceptionDelta = (std::max)(deltaTime, 0.25f);
	for (size_t observerIndex = 0; observerIndex < mActors.size(); ++observerIndex) {
		LivingActor& observer = mActors[observerIndex];
		if (!observer.alive ||
			observer.perceptionRadius <= 0.0f ||
			mWorldTime + 0.0001f < observer.nextPerceptionTime) {
			continue;
		}
		const LivingActor* bestTarget = nullptr;
		float bestDistance = observer.perceptionRadius;
		for (size_t targetIndex = 0; targetIndex < mActors.size(); ++targetIndex) {
			if (targetIndex == observerIndex) {
				continue;
			}
			const LivingActor& target = mActors[targetIndex];
			if (!target.alive || !IsThreatForActor(observer, target)) {
				continue;
			}
			++mPerceptionChecksLastFrame;
			const float distance = LengthXZ(Subtract(target.position, observer.position));
			if (distance <= bestDistance) {
				bestDistance = distance;
				bestTarget = &target;
			}
		}
		if (bestTarget) {
			const LivingActorId previousTarget = observer.currentTargetActorId;
			observer.currentTargetActorId = bestTarget->actorId;
			if (previousTarget != bestTarget->actorId) {
				WorldEvent sawThreat = {};
				sawThreat.type = WorldEventType::ActorSawThreat;
				sawThreat.actorId = observer.actorId;
				sawThreat.targetActorId = bestTarget->actorId;
				sawThreat.zoneId = observer.currentZoneId;
				sawThreat.factionId = observer.factionId;
				sawThreat.worldPosition = observer.position;
				sawThreat.timestamp = mWorldTime;
				sawThreat.debugLabel = observer.debugName + " saw threat " + bestTarget->debugName;
				EmitEvent(sawThreat);
			}
			ApplyThreatReaction(observer, *bestTarget, perceptionDelta);
		}
		else if (observer.responseState != LivingResponseState::FleeingToSafety) {
			const LivingActor* previousTarget = FindActor(observer.currentTargetActorId);
			if (!previousTarget || !previousTarget->alive) {
				observer.currentTargetActorId = InvalidLivingActorId;
			}
		}
		observer.nextPerceptionTime = mWorldTime + 0.30f + static_cast<float>((observer.actorId * 3u) % 5u) * 0.09f;
	}
}

bool LivingWorldRuntime::ActorHasBehavior(const LivingActor& actor, LivingBehaviorMask behavior) const {
	return (actor.behaviorMask & MaskOf(behavior)) != 0u;
}

bool LivingWorldRuntime::AreFactionsHostile(LivingFactionId observerFaction, LivingFactionId targetFaction) const {
	if (observerFaction == InvalidLivingFactionId || targetFaction == InvalidLivingFactionId) {
		return false;
	}
	if (observerFaction == targetFaction) {
		return false;
	}
	return observerFaction == 2 || targetFaction == 2;
}

bool LivingWorldRuntime::IsThreatForActor(const LivingActor& observer, const LivingActor& target) const {
	if (observer.actorId == target.actorId) {
		return false;
	}
	if (observer.type == LivingActorType::WildCreature && target.type == LivingActorType::Player) {
		return true;
	}
	if (observer.type == LivingActorType::Traveler && target.type == LivingActorType::Goblin) {
		return true;
	}
	if (observer.type == LivingActorType::Guard && AreFactionsHostile(observer.factionId, target.factionId)) {
		return true;
	}
	if (observer.type == LivingActorType::Goblin && target.type == LivingActorType::Player) {
		return true;
	}
	if (observer.type == LivingActorType::Slime && target.type == LivingActorType::Player) {
		return true;
	}
	if (observer.type == LivingActorType::Monster && target.type == LivingActorType::Player) {
		return true;
	}
	return AreFactionsHostile(observer.factionId, target.factionId);
}

void LivingWorldRuntime::ApplyThreatReaction(LivingActor& observer, const LivingActor& target, float deltaTime) {
	const bool shouldFlee =
		observer.type == LivingActorType::Traveler ||
		observer.type == LivingActorType::WildCreature;
	if (shouldFlee && observer.type != LivingActorType::Goblin && observer.type != LivingActorType::Guard) {
		const bool wasFleeing = observer.responseState == LivingResponseState::FleeingToSafety;
		observer.lastThreatActorId = target.actorId;
		observer.lastReactionTime = mWorldTime;
		if (observer.type == LivingActorType::Traveler) {
			SetActorResponseState(observer, LivingResponseState::FleeingToSafety, "visible threat: flee to Greenfall gate");
		}
		UpdateFleeFromThreatBehavior(observer, deltaTime);
		if (!wasFleeing) {
			WorldEvent fled = {};
			fled.type = WorldEventType::ActorFled;
			fled.actorId = observer.actorId;
			fled.targetActorId = target.actorId;
			fled.zoneId = observer.currentZoneId;
			fled.factionId = observer.factionId;
			fled.worldPosition = observer.position;
			fled.timestamp = mWorldTime;
			fled.debugLabel = observer.debugName + " fled from " + target.debugName;
			observer.lastWorldEventEmitted = WorldEventTypeName(fled.type);
			observer.reactionCooldownUntil = mWorldTime + 8.0f;
			EmitEvent(fled);
		}
		return;
	}
	if (observer.type == LivingActorType::Merchant) {
		observer.lastThreatActorId = target.actorId;
		SetActorResponseState(observer, LivingResponseState::WaitingForSafeRoute, "visible threat: caravan waits for safe route");
		observer.behaviorState = LivingActorBehaviorState::Alert;
		return;
	}

	const DirectX::XMFLOAT3 direction = NormalizeXZOr(Subtract(target.position, observer.position), { 0.0f, 0.0f, 1.0f });
	observer.facingYawRadians = std::atan2(direction.x, direction.z);
	observer.destination = target.position;
	if (observer.type == LivingActorType::Goblin) {
		observer.behaviorState = LivingActorBehaviorState::Chasing;
		MoveActorToward(observer, target.position, 2.0f, deltaTime);
	}
	else if (observer.type == LivingActorType::Slime) {
		observer.behaviorState = LivingActorBehaviorState::Chasing;
		MoveActorToward(observer, target.position, 0.75f, deltaTime);
	}
	else if (observer.type == LivingActorType::Monster) {
		observer.behaviorState = LivingActorBehaviorState::Chasing;
		MoveActorToward(observer, target.position, 1.15f, deltaTime);
	}
	else {
		observer.behaviorState = LivingActorBehaviorState::Alert;
		if (observer.type == LivingActorType::Guard) {
			observer.lastThreatActorId = target.actorId;
			SetActorResponseState(observer, LivingResponseState::InvestigatingThreat, "visible threat: investigate");
		}
	}
}

DirectX::XMFLOAT3 LivingWorldRuntime::ClampToZone(const DirectX::XMFLOAT3& position, const ActivityZone& zone) const {
	DirectX::XMFLOAT3 offset = Subtract(position, zone.center);
	const float radius = (std::max)(0.1f, zone.radius);
	const float length = LengthXZ(offset);
	if (length <= radius) {
		return position;
	}
	const DirectX::XMFLOAT3 direction = NormalizeXZOr(offset, { 1.0f, 0.0f, 0.0f });
	return Add(zone.center, Scale(direction, radius));
}

void LivingWorldRuntime::MoveActorToward(LivingActor& actor, const DirectX::XMFLOAT3& destination, float speed, float deltaTime) {
	const DirectX::XMFLOAT3 delta = Subtract(destination, actor.position);
	const float distance = LengthXZ(delta);
	actor.destination = destination;
	if (distance <= 0.01f) {
		actor.position = destination;
		return;
	}
	const float step = (std::min)(distance, (std::max)(0.01f, speed) * (std::max)(0.0f, deltaTime));
	const DirectX::XMFLOAT3 direction = NormalizeXZOr(delta, { 1.0f, 0.0f, 0.0f });
	actor.position = Add(actor.position, Scale(direction, step));
	actor.facingYawRadians = std::atan2(direction.x, direction.z);
}

void LivingWorldRuntime::UpdateIdleBehavior(LivingActor& actor, float) {
	if (actor.behaviorMask == MaskOf(LivingBehaviorMask::Idle)) {
		actor.behaviorState = LivingActorBehaviorState::Idle;
		actor.destination = actor.position;
	}
}

void LivingWorldRuntime::UpdateWanderInZoneBehavior(LivingActor& actor, float deltaTime) {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		return;
	}
	const float angle = mWorldTime * 0.37f + static_cast<float>(actor.actorId) * 1.71f;
	const float radius = (std::max)(0.5f, zone->radius * 0.55f);
	DirectX::XMFLOAT3 destination = {
		zone->center.x + std::cos(angle) * radius,
		zone->center.y,
		zone->center.z + std::sin(angle) * radius
	};
	destination = ClampToZone(destination, *zone);
	actor.behaviorState = LivingActorBehaviorState::Wandering;
	MoveActorToward(actor, destination, 1.1f, deltaTime);
	actor.position = ClampToZone(actor.position, *zone);
}

void LivingWorldRuntime::UpdatePatrolRouteBehavior(LivingActor& actor, float deltaTime) {
	if (actor.responseState == LivingResponseState::InvestigatingThreat ||
		actor.responseState == LivingResponseState::AlertPatrol) {
		const ActivityZone* road = FindZoneByType(ActivityZoneType::Road);
		if (!road) {
			return;
		}
		DirectX::XMFLOAT3 destination = actor.responseState == LivingResponseState::InvestigatingThreat
			? road->threatPosition
			: road->center;
		if (actor.responseState == LivingResponseState::AlertPatrol) {
			destination.z += ((actor.actorId & 1u) == 0u ? 1.0f : -1.0f) * road->halfExtents.z * 0.65f;
		}
		actor.behaviorState = LivingActorBehaviorState::Alert;
		MoveActorToward(actor, destination, actor.responseState == LivingResponseState::InvestigatingThreat ? 1.65f : 1.40f, deltaTime);
		return;
	}
	if (actor.responseState == LivingResponseState::ReturningToPatrol) {
		const ActivityZone* home = FindZone(actor.homeZoneId);
		if (home) {
			actor.behaviorState = LivingActorBehaviorState::Guarding;
			MoveActorToward(actor, home->center, 1.45f, deltaTime);
		}
		return;
	}
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		return;
	}
	const float routeHalfLength = zone->halfExtents.x > 0.1f ? zone->halfExtents.x : zone->radius * 0.65f;
	const bool forward = (static_cast<int>(mWorldTime * 0.25f + static_cast<float>(actor.actorId)) & 1) == 0;
	DirectX::XMFLOAT3 destination = zone->center;
	destination.x += forward ? routeHalfLength : -routeHalfLength;
	destination = ClampToZone(destination, *zone);
	actor.behaviorState = LivingActorBehaviorState::Guarding;
	MoveActorToward(actor, destination, 1.35f, deltaTime);
	actor.position = ClampToZone(actor.position, *zone);
}

void LivingWorldRuntime::UpdateRoadTravelBehavior(LivingActor& actor, float deltaTime) {
	if (actor.responseState == LivingResponseState::FleeingToSafety) {
		return;
	}
	if (actor.responseState == LivingResponseState::ReachedSafety) {
		actor.behaviorState = LivingActorBehaviorState::Idle;
		actor.destination = actor.position;
		return;
	}
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		return;
	}
	if (actor.responseState == LivingResponseState::WaitingForSafeRoute) {
		const ActivityZone* gate = FindZoneByType(ActivityZoneType::Gate);
		actor.behaviorState = LivingActorBehaviorState::Alert;
		if (gate && LengthXZ(Subtract(gate->center, actor.position)) > 1.5f) {
			MoveActorToward(actor, gate->center, 1.25f, deltaTime);
		}
		else {
			actor.destination = actor.position;
		}
		return;
	}
	const float routeHalfLength = zone->halfExtents.x > 0.1f ? zone->halfExtents.x : zone->radius;
	const bool outbound = (static_cast<int>(mWorldTime * 0.18f + static_cast<float>(actor.actorId)) & 1) == 0;
	DirectX::XMFLOAT3 destination = zone->center;
	destination.x += outbound ? routeHalfLength : -routeHalfLength;
	destination = ClampToZone(destination, *zone);
	actor.behaviorState = LivingActorBehaviorState::Traveling;
	const float speed = actor.responseState == LivingResponseState::Cautious
		? 0.72f
		: actor.responseState == LivingResponseState::ResumingTravel ? 1.80f : 1.55f;
	MoveActorToward(actor, destination, speed, deltaTime);
}

void LivingWorldRuntime::UpdateFleeFromThreatBehavior(LivingActor& actor, float deltaTime) {
	if (actor.currentTargetActorId == InvalidLivingActorId) {
		return;
	}
	if (actor.responseState == LivingResponseState::FleeingToSafety) {
		const ActivityZone* gate = FindZoneByType(ActivityZoneType::Gate);
		if (gate) {
			actor.behaviorState = LivingActorBehaviorState::Fleeing;
			MoveActorToward(actor, gate->center, 2.6f, deltaTime);
			return;
		}
	}
	DirectX::XMFLOAT3 away = { 1.0f, 0.0f, 0.0f };
	for (const LivingActor& target : mActors) {
		if (target.actorId == actor.currentTargetActorId) {
			away = NormalizeXZOr(Subtract(actor.position, target.position), away);
			break;
		}
	}
	actor.behaviorState = LivingActorBehaviorState::Fleeing;
	MoveActorToward(actor, Add(actor.position, Scale(away, actor.threatRadius)), 2.6f, deltaTime);
}

void LivingWorldRuntime::UpdateLookAtPlayerBehavior(LivingActor& actor, float) {
	const DirectX::XMFLOAT3 playerProxy = { 0.0f, 0.0f, 0.0f };
	const DirectX::XMFLOAT3 direction = NormalizeXZOr(Subtract(playerProxy, actor.position), { 0.0f, 0.0f, 1.0f });
	actor.facingYawRadians = std::atan2(direction.x, direction.z);
}

void LivingWorldRuntime::UpdateCampIdleBehavior(LivingActor& actor, float deltaTime) {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		actor.behaviorState = LivingActorBehaviorState::Idle;
		return;
	}
	const float angle = static_cast<float>(actor.actorId) * 0.83f + mWorldTime * 0.15f;
	DirectX::XMFLOAT3 destination = {
		zone->center.x + std::cos(angle) * zone->radius * 0.25f,
		zone->center.y,
		zone->center.z + std::sin(angle) * zone->radius * 0.25f
	};
	actor.behaviorState = LivingActorBehaviorState::Idle;
	MoveActorToward(actor, ClampToZone(destination, *zone), 0.65f, deltaTime);
}

void LivingWorldRuntime::UpdateCampGuardBehavior(LivingActor& actor, float deltaTime) {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		return;
	}
	const float angle = static_cast<float>(actor.actorId) * 1.19f + mWorldTime * 0.42f;
	DirectX::XMFLOAT3 destination = {
		zone->center.x + std::cos(angle) * zone->radius * 0.75f,
		zone->center.y,
		zone->center.z + std::sin(angle) * zone->radius * 0.75f
	};
	actor.behaviorState = LivingActorBehaviorState::Guarding;
	MoveActorToward(actor, ClampToZone(destination, *zone), 1.15f, deltaTime);
}

void LivingWorldRuntime::UpdateWildCreatureWanderBehavior(LivingActor& actor, float deltaTime) {
	const ActivityZone* zone = FindZone(actor.currentZoneId != InvalidActivityZoneId ? actor.currentZoneId : actor.homeZoneId);
	if (!zone) {
		return;
	}
	const float angle = static_cast<float>(actor.actorId) * 2.07f + mWorldTime * 0.68f;
	DirectX::XMFLOAT3 destination = {
		zone->center.x + std::cos(angle) * zone->radius * 0.85f,
		zone->center.y,
		zone->center.z + std::sin(angle) * zone->radius * 0.85f
	};
	actor.behaviorState = LivingActorBehaviorState::Wandering;
	MoveActorToward(actor, ClampToZone(destination, *zone), 1.75f, deltaTime);
	actor.position = ClampToZone(actor.position, *zone);
}

void LivingWorldRuntime::ProcessEvent(const WorldEvent& event) {
	std::vector<std::string> factsChanged;
	std::vector<std::string> reactionsUnlocked;
	switch (event.type) {
	case WorldEventType::ActorSawThreat: {
		const LivingActor* observer = FindActor(event.actorId);
		const LivingActor* target = FindActor(event.targetActorId);
		if (observer && target &&
			(observer->type == LivingActorType::Traveler ||
				observer->type == LivingActorType::Merchant ||
				observer->type == LivingActorType::Guard)) {
			for (ActivityZone& zone : mZones) {
				if (zone.debugName != "Road_Greenfall_To_Forest") {
					continue;
				}
				zone.lastThreatTime = mWorldTime;
				zone.activeThreatActorId = target->actorId;
				zone.threatPosition = target->position;
				zone.routeSafetyState = LivingRouteSafetyState::ConfirmedDanger;
				zone.dangerLevel = 0.90f;
				break;
			}
			reactionsUnlocked.push_back("route_danger_confirmed");
		}
		break;
	}
	case WorldEventType::ActorFled:
		if (event.debugLabel.find("Traveler") != std::string::npos ||
			event.debugLabel.find("traveler") != std::string::npos) {
			SetFact(LivingWorldFacts::TravelerAttackedOnRoad(), 1, "ActorFled", event.actorId, event.poiId);
			factsChanged.push_back("travelerAttackedOnRoad=1");
			reactionsUnlocked.push_back("guard_road_warning");
		}
		break;
	case WorldEventType::ActorReachedTown:
		SetFact(LivingWorldFacts::TravelerAttackedOnRoad(), 1, "ActorReachedTown", event.actorId, event.poiId);
		factsChanged.push_back("travelerAttackedOnRoad=1");
		reactionsUnlocked.push_back("guard_road_warning");
		break;
	case WorldEventType::CampCleared:
		SetFact(LivingWorldFacts::ClearedGoblinCamp01(), 1, "CampCleared", event.actorId, event.poiId);
		factsChanged.push_back("clearedGoblinCamp01=1");
		reactionsUnlocked.push_back("guard_road_quieter");
		reactionsUnlocked.push_back("goblin_camp_inactive");
		for (ActivityZone& zone : mZones) {
			if (zone.debugName == "Road_Greenfall_To_Forest") {
				zone.lastResolvedThreatTime = mWorldTime;
				zone.activeThreatActorId = InvalidLivingActorId;
				zone.activeCampThreatPoiId = InvalidLivingPoiId;
				zone.routeSafetyState = LivingRouteSafetyState::ClearedRecently;
				zone.dangerLevel = 0.10f;
			}
			if (zone.debugName == "GoblinCamp01") {
				zone.dangerLevel = 0.0f;
				zone.owningFactionId = InvalidLivingFactionId;
				for (LivingActor& actor : mActors) {
					if (actor.currentZoneId == zone.zoneId || actor.homeZoneId == zone.zoneId) {
						actor.hp = 0.0f;
						actor.alive = false;
						actor.behaviorState = LivingActorBehaviorState::Dead;
						actor.currentTargetActorId = InvalidLivingActorId;
						actor.destination = actor.position;
					}
				}
			}
		}
		break;
	case WorldEventType::RoadEncounterResolved:
		for (ActivityZone& zone : mZones) {
			if (zone.debugName == "Road_Greenfall_To_Forest") {
				zone.lastResolvedThreatTime = mWorldTime;
				zone.activeThreatActorId = InvalidLivingActorId;
				zone.routeSafetyState = LivingRouteSafetyState::ClearedRecently;
				zone.dangerLevel = 0.10f;
			}
		}
		reactionsUnlocked.push_back("route_travel_resuming");
		break;
	case WorldEventType::PoiDiscovered:
		if (event.debugLabel.find("OldRuins") != std::string::npos || event.debugLabel.find("Old Ruins") != std::string::npos) {
			SetFact(LivingWorldFacts::VisitedOldRuinsEntrance(), 1, "PoiDiscovered", event.actorId, event.poiId);
			factsChanged.push_back("visitedOldRuinsEntrance=1");
			reactionsUnlocked.push_back("villager_ruins_warning");
		}
		break;
	case WorldEventType::ResourceCollected:
		SetFact(LivingWorldFacts::CollectedGlowMushroom(), GetFactValue(LivingWorldFacts::CollectedGlowMushroom(), 0) + 1, "ResourceCollected", event.actorId, event.poiId);
		factsChanged.push_back("collectedGlowMushroom+1");
		reactionsUnlocked.push_back("merchant_glow_mushroom_line");
		break;
	case WorldEventType::PlayerReturnedLowHp:
		SetFact(LivingWorldFacts::PlayerReturnedLowHp(), 1, "PlayerReturnedLowHp", event.actorId, event.poiId);
		factsChanged.push_back("playerReturnedLowHp=1");
		reactionsUnlocked.push_back("villager_low_hp_line");
		break;
	case WorldEventType::MonsterNestDiscovered:
		SetFact(LivingWorldFacts::SawMonsterNest(), 1, "MonsterNestDiscovered", event.actorId, event.poiId);
		factsChanged.push_back("sawMonsterNest=1");
		break;
	default:
		break;
	}

	if (!factsChanged.empty() ||
		event.type == WorldEventType::PoiDiscovered ||
		event.type == WorldEventType::RoadEncounterResolved ||
		event.type == WorldEventType::TravelerRescued ||
		event.type == WorldEventType::ActorFled ||
		event.type == WorldEventType::ActorSawThreat ||
		event.type == WorldEventType::ActorReachedTown ||
		event.type == WorldEventType::CaravanDelayedByThreat ||
		event.type == WorldEventType::RouteTravelResumed) {
		PushSummaryForEvent(event, factsChanged, reactionsUnlocked);
	}
}

void LivingWorldRuntime::PushSummaryForEvent(
	const WorldEvent& event,
	const std::vector<std::string>& factsChanged,
	const std::vector<std::string>& reactionsUnlocked) {
	OverworldEventSummary summary = {};
	summary.title = WorldEventTypeName(event.type);
	summary.description = event.debugLabel.empty() ? "Living world event processed." : event.debugLabel;
	summary.factsChanged = factsChanged;
	summary.reactionsUnlocked = reactionsUnlocked;
	mEventSummaries.push_back(summary);
}
