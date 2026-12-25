/*
D18.1 Living World shared types.
AI_NAV: AI_NAV_D18_1_AUTO_PROGRESS AI_NAV_ISEKAI_STATE
*/

#pragma once

#include "EcsWorld.h"

#include <DirectXMath.h>
#include <cstdint>
#include <string>
#include <vector>

using WorldFactId = uint32_t;
using LivingActorId = uint32_t;
using ActivityZoneId = uint32_t;
using LivingPoiId = uint32_t;
using LivingFactionId = uint32_t;

constexpr WorldFactId InvalidWorldFactId = 0;
constexpr LivingActorId InvalidLivingActorId = 0;
constexpr ActivityZoneId InvalidActivityZoneId = 0;
constexpr LivingPoiId InvalidLivingPoiId = 0;
constexpr LivingFactionId InvalidLivingFactionId = 0;

enum class LivingActorType : uint8_t {
	Unknown,
	Player,
	Villager,
	Merchant,
	Guard,
	Traveler,
	Adventurer,
	WildCreature,
	Slime,
	Goblin,
	Monster
};

enum class LivingActorBehaviorState : uint8_t {
	Idle,
	Wandering,
	Traveling,
	Guarding,
	Fleeing,
	Alert,
	Chasing,
	Dead
};

enum class LivingResponseState : uint8_t {
	None,
	Cautious,
	WaitingForSafeRoute,
	FleeingToSafety,
	ReachedSafety,
	AlertPatrol,
	InvestigatingThreat,
	ReturningToPatrol,
	ResumingTravel
};

enum class LivingRouteSafetyState : uint8_t {
	Safe,
	RumoredDanger,
	ConfirmedDanger,
	ClearedRecently
};

enum class LivingBehaviorType : uint8_t {
	Idle,
	WanderInZone,
	PatrolRoute,
	RoadTravel,
	FleeFromThreat,
	LookAtPlayer,
	CampIdle,
	CampGuard,
	WildCreatureWander
};

enum class LivingBehaviorMask : uint32_t {
	None = 0,
	Idle = 1u << 0,
	WanderInZone = 1u << 1,
	PatrolRoute = 1u << 2,
	RoadTravel = 1u << 3,
	FleeFromThreat = 1u << 4,
	LookAtPlayer = 1u << 5,
	CampIdle = 1u << 6,
	CampGuard = 1u << 7,
	WildCreatureWander = 1u << 8
};

inline uint32_t LivingBehaviorMaskValue(LivingBehaviorMask mask) {
	return static_cast<uint32_t>(mask);
}

enum class ActivityZoneType : uint8_t {
	Unknown,
	Town,
	Gate,
	Road,
	Wild,
	Camp,
	Ruins
};

enum class LivingPoiType : uint8_t {
	Unknown,
	TownCenter,
	Gate,
	RoadMarker,
	Forest,
	Camp,
	RuinsEntrance,
	ResourceNode
};

enum class WorldEventType : uint8_t {
	Unknown,
	ActorSawThreat,
	ActorFled,
	ActorReachedTown,
	ActorKilled,
	CampCleared,
	PoiDiscovered,
	ResourceCollected,
	TravelerRescued,
	PlayerReturnedLowHp,
	RoadEncounterResolved,
	MonsterNestDiscovered,
	CaravanDelayedByThreat,
	RouteTravelResumed
};

enum class LivingWorldDebugCommandType : uint8_t {
	None,
	Reset,
	InitializeGreenfallPrototype,
	EmitTravelerAttackedDebugEvent,
	EmitResourceCollectedDebugEvent,
	EmitCampClearedDebugEvent,
	SetFactClearedGoblinCamp01,
	SetFactCollectedGlowMushroom,
	SetFactVisitedOldRuinsEntrance
};

struct WorldFactDef {
	WorldFactId id = InvalidWorldFactId;
	const char* key = "";
	const char* debugName = "";
};

struct WorldFact {
	WorldFactId id = InvalidWorldFactId;
	int value = 0;
	float timestamp = 0.0f;
	uint32_t sourceActorId = 0;
	uint32_t sourcePoiId = 0;
	std::string source;
};

struct LivingActorDesc {
	LivingActorType type = LivingActorType::Unknown;
	EcsEntity entity = {};
	LivingFactionId factionId = InvalidLivingFactionId;
	ActivityZoneId homeZoneId = InvalidActivityZoneId;
	ActivityZoneId currentZoneId = InvalidActivityZoneId;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	uint32_t behaviorMask = LivingBehaviorMaskValue(LivingBehaviorMask::Idle);
	float hp = 1.0f;
	float perceptionRadius = 8.0f;
	float threatRadius = 5.0f;
	std::string debugName;
};

struct LivingActor {
	LivingActorId actorId = InvalidLivingActorId;
	EcsEntity entity = {};
	LivingActorType type = LivingActorType::Unknown;
	LivingFactionId factionId = InvalidLivingFactionId;
	ActivityZoneId homeZoneId = InvalidActivityZoneId;
	ActivityZoneId currentZoneId = InvalidActivityZoneId;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	LivingActorBehaviorState behaviorState = LivingActorBehaviorState::Idle;
	LivingResponseState responseState = LivingResponseState::None;
	uint32_t behaviorMask = LivingBehaviorMaskValue(LivingBehaviorMask::Idle);
	float hp = 1.0f;
	bool alive = true;
	LivingActorId currentTargetActorId = InvalidLivingActorId;
	LivingPoiId currentPoiId = InvalidLivingPoiId;
	float perceptionRadius = 8.0f;
	float threatRadius = 5.0f;
	float nextThinkTime = 0.0f;
	float nextPerceptionTime = 0.0f;
	float facingYawRadians = 0.0f;
	float responseStateChangedTime = 0.0f;
	float lastReactionTime = -1000.0f;
	float reactionCooldownUntil = 0.0f;
	LivingActorId lastThreatActorId = InvalidLivingActorId;
	std::string routeSafetyDecision;
	std::string lastWorldEventEmitted;
	std::string debugName;
};

struct ActivityZoneDesc {
	ActivityZoneType type = ActivityZoneType::Unknown;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 4.0f, 4.0f, 4.0f };
	float radius = 4.0f;
	LivingFactionId owningFactionId = InvalidLivingFactionId;
	float dangerLevel = 0.0f;
	LivingRouteSafetyState routeSafetyState = LivingRouteSafetyState::Safe;
	LivingPoiId linkedPoiId = InvalidLivingPoiId;
	std::string debugName;
};

struct ActivityZone {
	ActivityZoneId zoneId = InvalidActivityZoneId;
	ActivityZoneType type = ActivityZoneType::Unknown;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 4.0f, 4.0f, 4.0f };
	float radius = 4.0f;
	LivingFactionId owningFactionId = InvalidLivingFactionId;
	float dangerLevel = 0.0f;
	float baseDangerLevel = 0.0f;
	LivingRouteSafetyState routeSafetyState = LivingRouteSafetyState::Safe;
	float lastThreatTime = -1000.0f;
	float lastResolvedThreatTime = -1000.0f;
	LivingActorId activeThreatActorId = InvalidLivingActorId;
	LivingPoiId activeCampThreatPoiId = InvalidLivingPoiId;
	DirectX::XMFLOAT3 threatPosition = { 0.0f, 0.0f, 0.0f };
	LivingPoiId linkedPoiId = InvalidLivingPoiId;
	std::string debugName;
};

struct LivingPoiDesc {
	LivingPoiType type = LivingPoiType::Unknown;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	ActivityZoneId zoneId = InvalidActivityZoneId;
	float dangerLevel = 0.0f;
	std::string debugName;
};

struct LivingPoi {
	LivingPoiId poiId = InvalidLivingPoiId;
	LivingPoiType type = LivingPoiType::Unknown;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	ActivityZoneId zoneId = InvalidActivityZoneId;
	float dangerLevel = 0.0f;
	std::string debugName;
};

struct WorldEvent {
	WorldEventType type = WorldEventType::Unknown;
	LivingActorId actorId = InvalidLivingActorId;
	LivingActorId targetActorId = InvalidLivingActorId;
	LivingPoiId poiId = InvalidLivingPoiId;
	ActivityZoneId zoneId = InvalidActivityZoneId;
	LivingFactionId factionId = InvalidLivingFactionId;
	DirectX::XMFLOAT3 worldPosition = { 0.0f, 0.0f, 0.0f };
	float timestamp = 0.0f;
	uint32_t flags = 0;
	std::string debugLabel;
};

struct OverworldEventSummary {
	std::string title;
	std::string description;
	std::vector<std::string> factsChanged;
	std::vector<std::string> reactionsUnlocked;
	int gold = 0;
	int reputation = 0;
	std::vector<std::string> items;
};

struct WorldFactDebugEntry {
	WorldFactId id = InvalidWorldFactId;
	std::string key;
	std::string debugName;
	int value = 0;
	float timestamp = 0.0f;
	std::string source;
};

struct WorldEventDebugEntry {
	WorldEventType type = WorldEventType::Unknown;
	std::string typeName;
	LivingActorId actorId = InvalidLivingActorId;
	LivingActorId targetActorId = InvalidLivingActorId;
	LivingPoiId poiId = InvalidLivingPoiId;
	ActivityZoneId zoneId = InvalidActivityZoneId;
	float timestamp = 0.0f;
	std::string debugLabel;
};

struct LivingActorDebugEntry {
	LivingActorId actorId = InvalidLivingActorId;
	std::string debugName;
	std::string typeName;
	std::string stateName;
	std::string responseStateName;
	uint32_t behaviorMask = 0;
	ActivityZoneId currentZoneId = InvalidActivityZoneId;
	LivingActorId currentTargetActorId = InvalidLivingActorId;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 destination = { 0.0f, 0.0f, 0.0f };
	float hp = 0.0f;
	float nextThinkTime = 0.0f;
	float facingYawRadians = 0.0f;
	float responseStateChangedTime = 0.0f;
	LivingActorId lastThreatActorId = InvalidLivingActorId;
	std::string routeSafetyDecision;
	std::string lastWorldEventEmitted;
	bool alive = false;
};

struct ActivityZoneDebugEntry {
	ActivityZoneId zoneId = InvalidActivityZoneId;
	std::string debugName;
	std::string typeName;
	float dangerLevel = 0.0f;
	std::string routeSafetyStateName;
	LivingActorId activeThreatActorId = InvalidLivingActorId;
	LivingPoiId activeCampThreatPoiId = InvalidLivingPoiId;
	float lastThreatTime = -1000.0f;
	float lastResolvedThreatTime = -1000.0f;
	DirectX::XMFLOAT3 threatPosition = { 0.0f, 0.0f, 0.0f };
	LivingPoiId linkedPoiId = InvalidLivingPoiId;
};

struct LivingPoiDebugEntry {
	LivingPoiId poiId = InvalidLivingPoiId;
	std::string debugName;
	std::string typeName;
	ActivityZoneId zoneId = InvalidActivityZoneId;
	float dangerLevel = 0.0f;
};

struct OverworldEventSummaryDebugEntry {
	std::string title;
	std::string description;
	std::vector<std::string> factsChanged;
	std::vector<std::string> reactionsUnlocked;
};

struct LivingWorldDebugSnapshot {
	bool initialized = false;
	float worldTime = 0.0f;
	uint32_t livingActorCount = 0;
	uint32_t townNpcCount = 0;
	uint32_t roadTravelerCount = 0;
	uint32_t wildCreatureCount = 0;
	uint32_t zoneCount = 0;
	uint32_t poiCount = 0;
	uint32_t worldFactCount = 0;
	uint32_t pendingWorldEventCount = 0;
	uint32_t eventSummaryCount = 0;
	uint32_t perceptionChecksPerFrame = 0;
	uint32_t caravanWaitingCount = 0;
	uint32_t travelerFleeingCount = 0;
	uint32_t guardAlertCount = 0;
	uint32_t guardInvestigatingCount = 0;
	std::vector<WorldEventDebugEntry> recentEvents;
	std::vector<WorldFactDebugEntry> worldFacts;
	std::vector<LivingActorDebugEntry> actors;
	std::vector<ActivityZoneDebugEntry> zones;
	std::vector<LivingPoiDebugEntry> pois;
	std::vector<OverworldEventSummaryDebugEntry> summaries;
};

struct LivingRouteReactionSnapshot {
	bool valid = false;
	std::string zoneId;
	LivingRouteSafetyState routeSafetyState = LivingRouteSafetyState::Safe;
	float dangerLevel = 0.0f;
	LivingActorId activeThreatActorId = InvalidLivingActorId;
	LivingPoiId activeCampThreatPoiId = InvalidLivingPoiId;
	DirectX::XMFLOAT3 threatPosition = { 0.0f, 0.0f, 0.0f };
	float lastThreatTime = -1000.0f;
	float lastResolvedThreatTime = -1000.0f;
	uint32_t caravanWaitingCount = 0;
	uint32_t travelerFleeingCount = 0;
	uint32_t guardAlertCount = 0;
	uint32_t guardInvestigatingCount = 0;
};

struct LivingWorldDebugCommand {
	LivingWorldDebugCommandType type = LivingWorldDebugCommandType::None;
	WorldFactId factId = InvalidWorldFactId;
	int value = 0;
	std::string source = "debug_ui";
};

const char* LivingActorTypeName(LivingActorType type);
const char* LivingActorBehaviorStateName(LivingActorBehaviorState state);
const char* LivingResponseStateName(LivingResponseState state);
const char* LivingRouteSafetyStateName(LivingRouteSafetyState state);
const char* ActivityZoneTypeName(ActivityZoneType type);
const char* LivingPoiTypeName(LivingPoiType type);
const char* WorldEventTypeName(WorldEventType type);
