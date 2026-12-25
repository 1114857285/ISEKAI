// AI_NAV_SIEGE_ARENA_STATE
// Per-host siege owners and reservation/return state. Include once after the scene ECS world.
#include "Direct3D12.h"
#include "IsekaiCastleBattlefield.h"
#include "IsekaiCastleBattleWorks.h"
#include "IsekaiCastleBreach.h"
#include "IsekaiCastleCurtainArt.h"
#include "IsekaiCastleFallenPlayer.h"
#include "IsekaiCastleFrontline.h"
#include "IsekaiCastleRiftRuntime.h"
#include "IsekaiCastleRecap.h"
#include "IsekaiCastleVictoryCue.h"
#include "IsekaiCastleVisitRelease.h"
#include "IsekaiCastleWallSupplyArt.h"
#include "IsekaiCastleWorksFeedback.h"
#include "IsekaiHighridgeWardFeedback.h"
#include "IsekaiHighridgeWardTrial.h"
#include "IsekaiSiegeWardCamera.h"
#include "RuntimeEnvironment.h"
#include <chrono>

static IsekaiCastleBattle::BattlefieldVisit gCloudbreakCastle;
static IsekaiCastleBattle::Frontline gCloudbreakFrontline;
static IsekaiCastleBattle::BattleWorks gCloudbreakWorks;
struct CloudbreakPhysicalInput {
	float selectionY = 0.f;
	bool confirmDown = false;
	bool pointerDown = false;
	bool riftHeld = false, riftReplayed = false;
};
static IsekaiCastleBreach::Panel gCloudbreakMasonry;
static IsekaiCastleRift::Runtime gCastleRift;
static std::array<RenderAssetHandle,IsekaiCastleInterior::kAssets.size()> gCloudbreakInteriorAssets;
static RenderAssetHandle gCloudbreakGatehouseAsset{};
static RenderAssetHandle gCloudbreakFieldScreenAsset{};
static RenderAssetHandle gCloudbreakCampAsset{};
static RenderAssetHandle gCloudbreakWoodlandAsset{};
static std::array<RenderAssetHandle,IsekaiCastleMap::kWallSupplyArt.size()> gCloudbreakWallSupplyAssets{};
static RenderAssetHandle gCloudbreakBattlementAsset{};
static RenderAssetHandle gCloudbreakCurtainAsset{};
static RenderAssetHandle gCloudbreakIntactBreachArt{};
static RenderAssetHandle gHighridgeOpenBreachArt{};
static_assert(IsekaiCastleMap::kHighridgeRubbleArtMaxRelief <= IsekaiCastleBreach::kRubbleRise);
static std::array<RenderAssetHandle,IsekaiCastleRoomArchitecture::kArt.size()> gCloudbreakRoomAssets;
static std::array<RenderAssetHandle,IsekaiMistbankServiceArt::kSlotCount> gSiegeWardArt{};
struct CloudbreakEntryResources {
	EcsEntity boundProjection{};
	std::optional<std::uint64_t> sourceDeployment; // Bound when the ordinary entry is accepted.
	std::optional<ForwardRenderTargetLayout> terrainTargets;
	std::optional<ForwardRenderTargetLayout> effectsTargets;
	std::optional<DXGI_FORMAT> surfaceMarkTarget;
	RenderAssetHandle gatehouse{};
	RenderAssetHandle fieldScreen{};
	RenderAssetHandle camp{};
	RenderAssetHandle woodland{};
	decltype(gCloudbreakWallSupplyAssets) wallSupply{};
	RenderAssetHandle battlements{};
	RenderAssetHandle curtain{};
	RenderAssetHandle intactBreach{};
	RenderAssetHandle highridgeOpenBreach{};
	decltype(gCloudbreakRoomAssets) rooms{};
	std::array<RenderAssetHandle,IsekaiMistbankServiceArt::kSlotCount> wardArt{};
	std::array<RenderAssetHandle,IsekaiCastleBattle::BattleWorks::Assets.size()> works{};
	decltype(gCloudbreakInteriorAssets) interiors{};
	std::size_t nextModel=0;
	std::size_t nextEffectTexture=0;
	bool announced=false;
	bool terrainPreparing=false;
	bool effectsPreparing=false;
	std::chrono::steady_clock::time_point lastNotice{};
};
// Ordinary Arena owns travel/return. The castle visit owns only this battle's
// geometry, characters and results; it never enters the campaign party loop.
struct CloudbreakTravel {
	EcsEntity player{};
	uint32_t entranceNodeId = 0;
	EcsEntity submittedEntrance{}; // First entry only; never reused after strategic unload.
	uint64_t epoch = 0;
	uint64_t identity = 0;
	uint64_t physicsStep = 0;
	IsekaiSiegeTestMaps::Map siegeMap=IsekaiSiegeTestMaps::Map::Original;
	isekai::camera::SiegeWardCameraScope wardCamera;
	std::optional<std::chrono::steady_clock::time_point> entryTimingStart;
	IsekaiCastleBattle::WorksFeedback equipmentFeedback{};
	IsekaiHighridgeWardFeedback::Report wardContactReport{};
	struct WardTrialObservation {
		IsekaiHighridgeWardTrial::Case test=IsekaiHighridgeWardTrial::Case::Off;
		EcsEntity attacker{};
		std::uint64_t seedStep=0,cursor=0;
		std::optional<IsekaiCastleMap::Point> previous;
		std::optional<std::size_t> door;
		float distance=0.f;
		bool initialized=false,terminal=false;
	} wardTrial;
	struct WallBowEvidence {
		unsigned hits=0;
		std::uint64_t eventSequence=0, projectileSerial=0;
		EcsEntity shooter{}, victim{};
	} wallBows;
	std::array<unsigned,2> screenArrowContacts{}, screenExposedHits{};
	std::array<WallBowEvidence,3> assaultBows{}; // gate, west, east
	std::array<unsigned,2> assaultBowLadderHits{};
	std::array<unsigned,2> assaultCentreLadderHits{};
	struct AimPreview {
		EcsEntity station{};
		uint64_t sampledStep=0;
		IsekaiCastleMap::Point eye{}, direction{};
		IsekaiCastleMap::ManualAimCue cue=IsekaiCastleMap::ManualAimCue::Unavailable;
	} aimPreview;
	IsekaiCastleBattle::FallenExitHold fallenExit{};
	struct FallenView {
		EcsEntity subject{}, viewActor{};
		DirectX::XMFLOAT3 eye{}, focus{};
		float azimuth=0.f;
		bool valid=false;
	} fallenView;
	DirectX::XMFLOAT3 returnFeet{};
	float returnYaw = 0.f;
	EcsCombatStatsComponent returnVitals{};
	EcsCombatActionStateComponent returnActions{};
	bool hadActions = false;
	IsekaiCastleBattle::EntryRoute pendingEntry = IsekaiCastleBattle::EntryRoute::None;
	CloudbreakEntryResources entryResources{};
	std::optional<std::chrono::steady_clock::time_point> rematchQueuedAt;
	bool rematchWaitAnnounced = false;
	bool departed = false;
	bool withdrawArmed = false;
	bool combatEdgeWarning = false;
	float withdrawHold = 0.f;
	IsekaiCastleBattle::AdmissionProbeSchedule deploymentSchedule{};
	IsekaiCastleBattle::AdmissionStage admissionStage = IsekaiCastleBattle::AdmissionStage::Waiting;
	std::uint64_t admissionAttemptStep = 0;
	std::optional<IsekaiCastleBattle::DeploymentObservation> latestDeployment;
	IsekaiCastleBattle::AdmissionFailureHistory admissionFailures{};
	bool settlementPresented = false;
	IsekaiCastleBattle::RecapControls settlementControls{};
	IsekaiCastleBattle::RecapChoice settlementChoice = IsekaiCastleBattle::RecapChoice::Return;
	IsekaiCastleBattle::SettlementRecord settlement{};
	IsekaiCastleBattle::VisitVictoryCue victoryGesture{};
	IsekaiCastleBattle::Side side = IsekaiCastleBattle::Side::Attackers;
};
static CloudbreakTravel gCloudbreakTravel;
static IsekaiCastleBattle::VisitReentryInterlock gCloudbreakReentry;
static IsekaiCastleBattle::AdmissionReturnNotice gCloudbreakAdmissionNotice;
static uint64_t gCloudbreakNextIdentity = 1;

std::optional<IsekaiSiegeTestMaps::VisitMapBinding> IsekaiSiegeTestMaps::ActiveVisit() {
	return BindVisitMap(gCloudbreakTravel.identity,gCloudbreakTravel.epoch,
		gGameWorld.GetWorldLifetimeEpoch(),gCloudbreakTravel.siegeMap);
}

static IsekaiCastleBattle::ArenaCommandHold CloudbreakArenaCommandHold() {
	return IsekaiCastleBattle::ReadArenaCommandHold(gCloudbreakReentry.State(gGameWorld.GetWorldLifetimeEpoch()),
		IsekaiSiegeTestMaps::ActiveVisit().has_value(),gCloudbreakTravel.pendingEntry,gCloudbreakTravel.departed);
}

static bool CloudbreakFrameTimingRequested() {
	static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_MANUAL_CLOUDBREAK_FRAME_TAGS",false);
	return enabled;
}
