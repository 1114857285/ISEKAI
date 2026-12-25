/*
EN: Runtime game UI layer. This is player-facing UI, separate from ImGui debug/editor UI.
AI_NAV: AI_NAV_GAME_UI AI_NAV_PLAYER_HUD AI_NAV_NOTICE_BOARD_UI AI_NAV_PACK_UI
*/

#pragma once

#include "EcsWorld.h"
#include "CombatShieldHud.h"
#include "GameUiLocalization.h"
#include "ArenaRosterLayout.h"
#include "IsekaiSiegeTestMapId.h"
#include "IsekaiSandboxRuntime.h"
#include "InputActionLayer.h"
#include "Direct3D12.h"
#include "IsekaiTeravaAtlas.h"
#include "IsekaiCastleBattleHud.h"
#include "IsekaiCastleWithdrawal.h"
#include "IsekaiCastleWorksFeedback.h"
#include "IsekaiHighridgeWardFeedback.h"
#include "IsekaiCampaignOutcomePresentation.h"

#include <cstddef>
#include <array>
#include <optional>
#include <string>
#include <vector>

struct RenderFrameContext;

struct GameUiColor {
	float r = 1.0f;
	float g = 1.0f;
	float b = 1.0f;
	float a = 1.0f;
};

struct GameUiRectCommand {
	float x = 0.0f;
	float y = 0.0f;
	float w = 0.0f;
	float h = 0.0f;
	GameUiColor color = {};
	float u0 = 0.0f;
	float v0 = 0.0f;
	float u1 = 0.0f;
	float v1 = 0.0f;
	// 0 = solid colour, 1 = font atlas alpha, 2 = RGBA item thumbnail atlas.
	uint8_t textureKind = 0;
};

enum class GameUiHudDensity {
	Minimal,
	Standard,
	Expanded
};

struct GameUiFrameDrawData {
	bool visible = false;
	bool capturesGameplayInput = false;
	GameUiHudDensity hudDensity = GameUiHudDensity::Standard;
	float persistentPanelCoverage = 0.0f;
	float persistentPanelCoverageBudget = 0.18f;
	bool persistentPanelCoverageWithinBudget = true;
	std::vector<GameUiRectCommand> rects;
	std::shared_ptr<const std::vector<IsekaiTerava::Vertex>> campaignSurface;
};

enum class GameUiOverworldPartyRelation {
	Ally,
	Neutral,
	Enemy
};

enum class GameUiOverworldNodeKind {
	Settlement,
	AdventureSite,
	DangerSite,
	ResourceSite,
	Waypoint
};

enum class GameUiOverworldHeraldry {
	Leaf,
	Anvil,
	Sun,
	Ruin,
	Flame,
	Tree,
	Crystal,
	Prism,
	CrownedLeaf,
	MoonPine,
	CaravanWheel,
	CovenantHorns
};

struct GameUiOverworldRegionLabel {
	uint32_t regionId = 0;
	std::string authorityId;
	std::string majorFactionId;
	float screenX = 0.0f;
	float screenY = 0.0f;
	GameUiColor color = {};
	GameUiOverworldHeraldry heraldry = GameUiOverworldHeraldry::Leaf;
	GameUiColor authorityColor = {};
	GameUiOverworldHeraldry authorityHeraldry = GameUiOverworldHeraldry::Leaf;
	std::string nameText;
	std::string majorFactionText;
	std::string authorityText;
	std::string cultureText;
	std::string peoplesText;
	std::string homelandText;
	std::string factionKindText;
	std::string economyText;
	std::string militaryText;
	std::string strategicInterestText;
	std::string accordText;
	std::string frictionText;
	std::string territoryActivityText;
	std::string factionStateText;
	std::string statusText;
	std::vector<float> boundaryScreenPoints;
};

struct GameUiOverworldPartyLabel {
	uint32_t partyId = 0;
	bool strategicEngagement = false;
	uint32_t strategicEngagementId = 0;
	uint32_t strategicEngagementOpponentPartyId = 0;
	float screenX = 0.0f;
	float screenY = 0.0f;
	int memberCount = 0;
	int woundedCount = 0;
	bool normalTradeCargo = false;
	int normalTradeCargoUnits = 0;
	std::string normalTradeRouteText;
	int stolenCargoUnits = 0;
	int campPlunderUnits = 0;
	float campPlunderSecondsRemaining = 0.0f;
	int captiveCount = 0;
	bool captiveDeliveredToCamp = false;
	float captiveSecondsRemaining = 0.0f;
	bool stolenIntelAmbush = false;
	bool stolenIntelAmbushPrepared = false;
	bool stolenIntelAmbushTargetWarned = false;
	bool stolenIntelAmbushTarget = false;
	float stolenIntelAmbushSecondsRemaining = 0.0f;
	bool campRetaliation = false;
	float campRetaliationSecondsRemaining = 0.0f;
	bool emergencyReliefConvoy = false;
	bool emergencyReliefPlayerInvested = false;
	bool emergencyReliefBlockadeActive = false;
	bool emergencyReliefWithdrawing = false;
	bool emergencyReliefTributeDemandActive = false;
	bool emergencyReliefTributePaid = false;
	float emergencyReliefBlockadeSecondsRemaining = 0.0f;
	float emergencyReliefTributeDemandSecondsRemaining = 0.0f;
	int emergencyReliefCargoUnits = 0;
	int emergencyReliefInvestmentGold = 0;
	int emergencyReliefTributeDemandUnits = 0;
	std::string emergencyReliefBlockerText;
	bool isPlayerParty = false;
	bool objectiveTracked = false;
	bool needsRoadsideRescue = false;
	GameUiOverworldPartyRelation relation = GameUiOverworldPartyRelation::Neutral;
	GameUiColor color = {};
	GameUiColor bannerColor = {};
	std::string nameText;
	std::string shortNameText;
	std::string roleText;
	std::string statusText;
	std::string compactStatusText;
	bool compactStatusResolved = false;
};

struct GameUiOverworldIntelHint {
	std::string stableId;
	float screenX = 0.0f;
	float screenY = 0.0f;
	float radiusPixels = 0.0f;
	float confidence = 0.0f;
	float ageSeconds = 0.0f;
	GameUiColor color = {};
	std::string label;
};

struct GameUiOverworldNodeLabel {
	uint32_t nodeId = 0;
	float screenX = 0.0f;
	float screenY = 0.0f;
	float dangerLevel = 0.0f;
	int activePartiesInside = 0;
	GameUiOverworldNodeKind kind = GameUiOverworldNodeKind::Waypoint;
	GameUiColor color = {};
	GameUiColor bannerColor = {};
	std::string nameText;
	std::string shortNameText;
	std::string typeText;
	std::string statusText;
};

enum class GameUiCloudbreakAssetState { Unknown, Intact, Damaged, Lost };

enum class GameUiCompanionFollowupStage { None, Ready, Blocked, Committed, Released, Hit, Missed, Drawing, Lost,
	Shielded, Obstructed, OtherTarget, OutOfSync, LaneObstructed };

// Textual feedback only. HeartfireRenderer draws the actual footprint with depth.
struct GameUiHeartfire {
	float timeLeft = 0.f;
	bool visible = false, armed = false, amplified = false, hastened = false;
	uint32_t hits = 0;
};

struct GameUiCombatFeedback {
	GameUiHeartfire heartfire;
	std::string companionFollowupCue;
	bool companionFollowupCombo = false;
	bool companionPairCinematicCaption = false; // frame's chosen, safe in-world pair view
	bool companionPairPlayerHit = false;
	bool companionPairAllyHit = false;
	std::string companionFollowupKey;
	float companionFollowupTimeFraction = 0.0f;
	float companionFollowupAcknowledge = 0.0f;
	int companionFollowupMotionFrame = -1;
	bool companionFollowupConfirmed = false;
	GameUiCompanionFollowupStage companionFollowupStage = GameUiCompanionFollowupStage::None;
	bool valid = false;
	bool adventurerArenaRound = false;
	bool tntArenaRound = false;
	bool playerAlive = true;
	bool targetValid = false;
	bool targetLocked = false;
	bool recentDamageValid = false;
	bool recentStaminaEmptyValid = false;
	bool recentDeath = false;
	bool playerRecentlyHit = false;
	bool recentDamageFromPlayer = false;
	bool recentDamageFromAlly = false;
	bool playerActionValid = false;
	bool playerAttackAction = false;
	bool playerDodging = false;
	bool playerInvulnerable = false;
	bool playerAttackHitWindow = false;
	bool playerAttackTargetInRange = false;
	bool rangedWeaponEquipped = false;
	bool weaponFromLoadout = false;
	bool enemyThreatValid = false;
	bool enemyThreatHitWindow = false;
	bool enemyThreatPlayerInRange = false;
	bool encounterForcesValid = false;
	bool encounterAlliesValid = false;
	bool withdrawalAvailable = false;
	bool enemySurrenderOfferActive = false;
	bool professionTechniqueVisible = false;
	bool professionTechniqueActive = false;
	bool professionTechniqueReady = false;
	bool arcanePrimerSpellVisible = false;
	bool arcanePrimerSpellReady = false;
	bool arcanePrimerPracticalActive = false;
	float playerHealth = 0.0f;
	float playerMaxHealth = 0.0f;
	float playerStamina = 0.0f;
	float playerMaxStamina = 0.0f;
	float targetHealth = 0.0f;
	float targetMaxHealth = 0.0f;
	CombatShieldHud::Readout targetShield;
	CombatShieldHud::Readout playerShield;
	std::string playerShieldKey;
	bool playerShieldStowed = false;
	unsigned playerArrowCapacity = 0, playerArrows = 0;
	std::string playerSwordKey;
	bool targetArrowsSpent = false;
	float targetDistance = 0.0f;
	float recentDamage = 0.0f;
	float recentDamageAge = 0.0f;
	float recentStaminaEmptyAge = 0.0f;
	float playerActionProgress = 0.0f;
	float playerAttackWindowProgress = 0.0f;
	float playerAttackReach = 0.0f;
	float playerAttackTargetForward = 0.0f;
	float playerAttackTargetSide = 0.0f;
	float rangedCooldownRemaining = 0.0f;
	bool bowDrawing = false;
	float bowDrawCharge = 0.0f;
	enum class CrossbowHud { Hidden, Empty, Loading, Loaded, NoBolts } crossbow = CrossbowHud::Hidden;
	float enemyThreatProgress = 0.0f;
	float enemyThreatTimeToHit = 0.0f;
	float withdrawalHoldProgress = 0.0f;
	float enemySurrenderAcceptProgress = 0.0f;
	float enemySurrenderDecisionProgress = 0.0f;
	float professionTechniqueActiveRemaining = 0.0f;
	float professionTechniqueActiveDuration = 0.0f;
	float professionTechniqueCooldownRemaining = 0.0f;
	float professionTechniqueCooldownDuration = 0.0f;
	float professionTechniqueTargetDistance = 0.0f;
	float arcanePrimerCooldownRemaining = 0.0f;
	float arcanePrimerCooldownDuration = 0.0f;
	float arcanePrimerStrain = 0.0f;
	int professionTechniqueHerbCount = 0;
	int encounterAlliesAlive = 0;
	int encounterAlliesCommitted = 0;
	int encounterEnemiesAlive = 0;
	int encounterEnemiesCommitted = 0;
	std::string targetLabel;
	std::string recentDamageLabel;
	std::string recentDamageSourceLabel;
	std::string recentStaminaEmptyLabel;
	std::string playerActionLabel;
	std::string playerActionPhaseLabel;
	std::string weaponLabel;
	std::string enemyThreatLabel;
	std::string enemyThreatActionLabel;
	std::string encounterAlliesLabel;
	std::string encounterEnemiesLabel;
	std::string withdrawalPrompt;
	std::string enemySurrenderPrompt;
	std::string professionTechniqueName;
	std::string professionTechniqueIconKind;
	std::string professionTechniqueBinding;
	std::string professionTechniqueCondition;
	std::string professionTechniqueCost;
	std::string professionTechniqueStatus;
	std::string professionTechniqueTargetLabel;
	std::string arcanePrimerSpellName;
	std::string arcanePrimerBinding;
	std::string arcanePrimerContract;
	std::string arcanePrimerObjective;
	std::string arcanePrimerStatus;
	std::string siegeMapName; // Localized name of the current, mounted siege visit.
	std::string siegePlayerLocation; // Optional grounded location; not used for the visit identity.
	bool cloudbreakDeploying = false;
	int cloudbreakDeploymentCleared = 0, cloudbreakDeploymentTotal = 0;
	std::string cloudbreakDeploymentDetail;
	std::string cloudbreakDeploymentCancelKey;
	bool cloudbreakRouteStrip=false;
	bool cloudbreakSpectating=false;
	bool cloudbreakNoWayIn=false;
	bool castleRiftEnabled=false,castleRiftAiming=false;
	float castleRiftCharge=0.f;
	unsigned castleRiftPassages=0;
	std::string cloudbreakWorksLoss;
	IsekaiHighridgeWardFeedback::StreetMask highridgeWardReport=0;
	IsekaiCastleBattle::CounterpushNotice highridgeCounterpush=IsekaiCastleBattle::CounterpushNotice::None;
	IsekaiCastleBattle::ArrowReserve cloudbreakNearbyArrowReserve=IsekaiCastleBattle::ArrowReserve::None;
	unsigned cloudbreakNearbyArrowStock=0;
	IsekaiCastleBattle::RouteBoard cloudbreakRoutes{};
	bool cloudbreakSettlement = false;
	std::string cloudbreakSettlementTitle;
	int cloudbreakAttackersAlive = 0, cloudbreakAttackersInitial = 0;
	int cloudbreakDefendersAlive = 0, cloudbreakDefendersInitial = 0;
	int cloudbreakSettlementChoice = 0;
	bool cloudbreakRematchAvailable = false;
	bool cloudbreakInputReady = false;
	std::string cloudbreakConfirmKey;
	// Attacker ram, arc catapult, west/east ladders; defender ballista, main gate, west wall.
	std::array<GameUiCloudbreakAssetState,IsekaiCastleBattle::kWorksAssets> cloudbreakAssets{};
	bool cloudbreakHasDefenseArc=false;
};

enum class GameUiActionKind {
	None,
	PlayerOriginPreview,
	PlayerOriginConfirm,
	PlayerOriginTroubleChoosePlan,
	PlayerOriginTroubleAdvance,
	ArcanePrimerChooseContract,
	ArcanePrimerCertify,
	HalfHouseRepair,
	HalfHouseUseService,
	RelicAssayResolve,
	RelicAssaySalvage,
	CompanionFieldAccordChoose,
	CompanionFieldAccordCertify,
	CompanionFieldAccordWithdraw,
	NiaRosterBegin,
	NiaRosterResolveNia,
	NiaRosterResolveGuild,
	NiaRosterResolveFamilies,
	FishingCast,
	FishingSlack,
	FishingHold,
	FishingReel,
	FishingPack,
	FishingRelease,
	FishingShare,
	FishingAbort,
	NoticeBoardAcceptHerbQuest,
	NoticeBoardAcceptOldRuinsQuest,
	NoticeBoardReportOldRuinsRelic,
	NoticeBoardAcceptGreenfallFirstSteps,
	NoticeBoardCompleteGreenfallFirstSteps,
	NoticeBoardAcceptWildBanditHunt,
	NoticeBoardReportWildBanditHunt,
	NoticeBoardAcceptRegionalContract,
	NoticeBoardReportRegionalContract,
	NoticeBoardAcceptFrontierExpedition,
	NoticeBoardReportFrontierExpedition,
	NoticeBoardAcceptCrimsonMoon,
	NoticeBoardFundCrimsonMoonScouts,
	NoticeBoardSupplyCrimsonMoonDefense,
	NoticeBoardClaimCrimsonMoonVictory,
	StrongholdBuildTradePost,
	StrongholdBuildRangerLodge,
	StrongholdBuildArcaneWorkshop,
	StrongholdUpgradeFacility,
	StrongholdSendSupplies,
	StrongholdReinforceGarrison,
	StrongholdCollectRevenue,
	FrontierTrainProspector,
	FrontierTrainFieldAlchemist,
	FrontierTrainMonsterScholar,
	FrontierDeliverCargo,
	HireRegionalEscort,
	FrontierAcquireProvision,
	FrontierSurveySite,
	FrontierEstablishCamp,
	FrontierFortifyCamp,
	FrontierGatherResource,
	FrontierAdvanceDeepLair,
	FrontierClaimDeepLairCache,
	SettlementCollectGoods,
	RegionalServiceRestCompany,
	RegionalServiceFortifyWard,
	RegionalServiceFundPatrol,
	RegionalServiceResolveCrisis,
	NoticeBoardAcceptProfessionContract,
	NoticeBoardReportProfessionContract,
	NoticeBoardAcceptSettlementFreight,
	NoticeBoardDeliverSettlementFreight,
	FactionAgencyEscortTrade,
	FactionAgencyEnforceSeizure,
	FactionAgencyBrokerReroute,
	SunglassAcceptCouncilCharter,
	SunglassAcceptCaravanCharter,
	SunglassReportCharter,
	SunglassResolveEventByOath,
	SunglassResolveEventByMercy,
	GameUiSetLanguageChinese,
	GameUiSetLanguageEnglish,
	GameUiSetLanguageJapanese,
	GuildCharterCompany,
	GuildRecruitVanguard,
	GuildRecruitRanger,
	GuildRecruitArcanist,
	GuildRecruitPriest,
	GuildPrepareMoonwellElixir,
	GuildPrepareSkyIronFieldKit,
	GuildPrepareWyvernTrailCloak,
	GuildDispatchDuskwoodCull,
	GuildDispatchFrostmereRelief,
	GuildDispatchAshenLeySurvey,
	GuildDispatchSunglassConcord,
	GuildLeadDuskwoodCull,
	GuildLeadFrostmereRelief,
	GuildLeadAshenLeySurvey,
	GuildLeadSunglassConcord,
	GuildReportExpedition,
	GuildCampFieldDrill,
	GuildCampRecoveryLeave,
	GuildCampSharedTable,
	GuildCampMentorMember,
	GuildCampEventBoldChoice,
	GuildCampEventCarefulChoice,
	GuildRecruitCandidate,
	GuildLeadHomecoming,
	GuildReportHomecoming,
	GuildLeadLegacyRequest,
	GuildReportLegacyRequest,
	WaystationTravelGreenfall,
	WaystationTravelIronford,
	WaystationTravelSunmarket,
	WaystationTravelAshenCamp,
	WaystationTravelDuskwood,
	WaystationTravelFrostmere,
	WaystationTravelSunglass,
	InventoryEquipItem,
	InventoryUnequipItem,
	InventoryUseItem,
	InventoryTransferToCompanion,
	InventoryTransferFromCompanion,
	CompanionTravelMode,
	CraftingCreateItem,
	ManualAlchemyBegin,
	ManualAlchemyStep,
	IronfordCantInspect,
	IronfordCantSubmit,
	IronfordCantCorrect,
	ResonantMiningAct,
	ResonantMiningWithdraw,
	ResonantMiningForge,
	MoonhornAccordBegin,
	MoonhornAccordRespond,
	MoonhornAccordWithdraw,
	MoonhornAccordBond,
	CharacterChooseMilestone,
	MerchantTradeOffer,
	MerchantTurnInHerbQuest,
	MerchantSellCommonMaterials,
	AdventurerRecruit,
	PellaPartnershipRecruit,
	CompanionBeginExpedition,
	AdventurerLicenseRegister,
	AdventurerLicenseCertify,
	GuildFieldDispatchAccept,
	GuildFieldDispatchWithdraw,
	GuildFieldDispatchReport,
	ProfessionRefinementSelect,
	SilverCommissionAccept,
	SilverCommissionWithdraw,
	SilverCommissionReport,
	OldRuinsOpenChest,
	ReliefDistributionInteract,
	RestRecover,
	OverworldEngagementSupport,
	RoamingEncounterEngage,
	RoamingEncounterTalk,
	TavernRumorTalk,
	GuildReportTalk,
	TownNpcTalk,
	ArenaLaunch,
	ArenaRestart,
	ArenaClear,
	CloudbreakWithdraw
};

inline constexpr size_t kGameUiArenaRosterArchetypeCount = kGameplayArenaRosterArchetypeCount;

struct GameUiPendingAction {
	GameUiActionKind kind = GameUiActionKind::None;
	EcsEntity actor = {};
	EcsEntity target = {};
	std::string label;
	std::string questId;
	std::string marketSettlementId;
	uint32_t partyId = 0;
	int price = 0;
	uint32_t memberId = 0;
	uint8_t arenaMode = 0;
	uint64_t cloudbreakWithdrawalRound = 0;
	bool arenaCompanionPractice = false;
	bool arenaAdventurerBoss = false;
	bool arenaTntPractice = false;
	bool arenaCastleDefending = false; // Mode 2 only; false joins the attackers.
	uint8_t arenaCastleMap = 0;
	std::array<int, kGameUiArenaRosterArchetypeCount> arenaAllyCounts = {};
	std::array<int, kGameUiArenaRosterArchetypeCount> arenaEnemyCounts = {};

	bool IsValid() const {
		return kind != GameUiActionKind::None && (actor.IsValid() ||
			kind == GameUiActionKind::InventoryEquipItem ||
			kind == GameUiActionKind::InventoryUnequipItem ||
			kind == GameUiActionKind::InventoryUseItem ||
			kind == GameUiActionKind::InventoryTransferToCompanion ||
			kind == GameUiActionKind::InventoryTransferFromCompanion ||
			kind == GameUiActionKind::CompanionTravelMode ||
			kind == GameUiActionKind::CraftingCreateItem ||
			kind == GameUiActionKind::ManualAlchemyBegin ||
			kind == GameUiActionKind::ManualAlchemyStep ||
			kind == GameUiActionKind::IronfordCantInspect ||
			kind == GameUiActionKind::IronfordCantSubmit ||
			kind == GameUiActionKind::IronfordCantCorrect ||
			kind == GameUiActionKind::ResonantMiningAct ||
			kind == GameUiActionKind::ResonantMiningWithdraw ||
			kind == GameUiActionKind::ResonantMiningForge ||
			kind == GameUiActionKind::MoonhornAccordBegin ||
			kind == GameUiActionKind::MoonhornAccordRespond ||
			kind == GameUiActionKind::MoonhornAccordWithdraw ||
			kind == GameUiActionKind::MoonhornAccordBond ||
			kind == GameUiActionKind::CharacterChooseMilestone ||
			kind == GameUiActionKind::ArcanePrimerChooseContract ||
			kind == GameUiActionKind::ArcanePrimerCertify ||
			kind == GameUiActionKind::HalfHouseRepair ||
			kind == GameUiActionKind::HalfHouseUseService ||
			kind == GameUiActionKind::RelicAssayResolve ||
			kind == GameUiActionKind::RelicAssaySalvage ||
			kind == GameUiActionKind::FishingCast ||
			kind == GameUiActionKind::FishingSlack ||
			kind == GameUiActionKind::FishingHold ||
			kind == GameUiActionKind::FishingReel ||
			kind == GameUiActionKind::FishingPack ||
			kind == GameUiActionKind::FishingRelease ||
			kind == GameUiActionKind::FishingShare ||
			kind == GameUiActionKind::FishingAbort ||
			kind == GameUiActionKind::ArenaLaunch ||
			kind == GameUiActionKind::ArenaRestart ||
			kind == GameUiActionKind::ArenaClear);
	}
};

struct GameUiInput {
	bool interactPressed = false;
	bool cloudbreakHumanOwns = false;
	bool cloudbreakHumanConfirmHeld = false;
	bool cloudbreakHumanConfirm = false;
	bool cloudbreakHumanClick = false;
	bool cloudbreakHumanPointerDown = false;
	bool cloudbreakHumanPointerValid = false;
	float cloudbreakHumanPointerX = 0.f, cloudbreakHumanPointerY = 0.f;
	bool inventoryPressed = false;
	bool worldMapPressed = false;
	bool hudDensityPressed = false;
	bool mousePrimaryPressed = false;
	bool mousePrimaryHeld = false;
	bool mouseSecondaryHeld = false;
	float mouseWheelDelta = 0.0f;
	bool cancelPressed = false;
	bool gamepadConnected = false;
	int keyboardPressedVirtualKey = 0;
	bool keyboardConfirmDown = false;
	bool mousePositionValid = false;
	float mouseX = 0.0f;
	float mouseY = 0.0f;
	float moveX = 0.0f;
	float moveY = 0.0f;
	int viewportWidth = 0;
	int viewportHeight = 0;
};

struct GameUiFocusContext {
	bool isekaiActive = false;
	bool focusValid = false;
	bool noticeBoard = false;
	bool merchant = false;
	bool merchantSalvageOnly = false; // Set only by the exact Greenfall smithy counter target.
	std::string marketSettlementId;
	bool caravanOffice = false;
	bool frontierExpedition = false;
	bool frontierQuartermaster = false;
	bool frontierSurveySite = false;
	bool frontierCamp = false;
	bool frontierResourceSite = false;
	bool frontierDeepLair = false;
	bool settlementIndustry = false;
	bool regionalService = false;
	bool waystation = false;
	bool adventurer = false;
	bool oldRuinsChest = false;
	bool relicAssayContact = false;
	bool companionFieldAccordContact = false;
	bool reliefDistribution = false;
	bool restRecover = false;
	bool portal = false;
	bool roamingEncounter = false;
	bool roamingParley = false;
	bool strategicEngagement = false;
	bool siegeEngine = false;
	bool siegeEngineActionAvailable = false;
	bool cloudbreakArrowSupply = false;
	bool cloudbreakArrowSupplyActionAvailable = false;
	bool siegeAimWarning = false;
	float siegeEngineCharge = 0.0f;
	bool arena = false;
	uint32_t arenaNodeId = 0;
	bool arenaBattleActive = false;
	uint8_t arenaBattleMode = 0;
	bool arenaCastleAvailable = false; // Current host capability; never infer readiness from the menu.
	bool arenaBattleCommandsBlocked = false; // Shared player owned by siege entry, combat or verified return.
	std::string arenaCastleEntryNotice;
	bool arenaCastleDefending = false; // Side in the active castle round.
	std::optional<IsekaiSiegeTestMaps::Map> arenaCastleMountedMap;
	uint64_t cloudbreakWithdrawalRound = 0;
	int arenaActiveAllyCount = 0;
	int arenaActiveEnemyCount = 0;
	uint32_t strategicEngagementId = 0;
	uint32_t strategicEngagementFocusedPartyId = 0;
	uint32_t strategicEngagementOpponentPartyId = 0;
	std::string strategicEngagementFocusedName;
	std::string strategicEngagementOpponentName;
	std::string strategicEngagementFocusedRelation;
	std::string strategicEngagementOpponentRelation;
	int strategicEngagementFocusedMembers = 0;
	int strategicEngagementOpponentMembers = 0;
	bool strategicEngagementCanSupportFocused = false;
	bool strategicEngagementCanSupportOpponent = false;
	std::string strategicEngagementFocusedDisabledReason;
	std::string strategicEngagementOpponentDisabledReason;
	bool tavernRumor = false;
	bool guildReport = false;
	bool townNpc = false;
	bool originProblemContact = false;
	bool arcanePrimerContact = false;
	bool halfHouseContact = false;
	std::string halfHouseContactId;
	bool fishingBank = false;
	std::string fishingBankId;
	bool ironfordCantContext = false;
	std::string ironfordCantContextId;
	bool resonantMiningContact = false;
	std::string resonantMiningNodeId;
	bool moonhornAccordContact = false;
	std::string moonhornAccordStationId;
	EcsEntity actor = {};
	EcsEntity target = {};
	float distance = 0.0f;
	bool mousePositionValid = false;
	float mouseX = 0.0f;
	float mouseY = 0.0f;
	float overworldCameraDistance = 58.0f;
	int overworldDay = 1;
	int overworldHour = 8;
	std::string label;
	std::string prompt;
	std::string hint;
	std::string state;
	std::string currentLayer;
	bool campaignOutcomeSurface = false;
	std::string currentLocation;
	// Area presentation policy only. It must not change any quest progression.
	bool deferRemoteOriginHint = false;
	bool escortOfferAvailable = false;
	bool escortAlreadyActive = false;
	bool escortAffordable = false;
	uint32_t escortPartyId = 0;
	int escortQuote = 0;
	int escortBaseQuote = 0;
	int escortDiscountPercent = 0;
	int escortMemberCount = 0;
	int escortDurationSeconds = 0;
	std::string escortLeader;
	std::string escortCondition;
	std::string escortRelationshipTier;
	std::string escortOfferLine;
	std::string frontierSiteId;
	std::string settlementIndustryId;
	std::string regionalServiceId;
	std::string originProblemContactId;
	std::string arcanePrimerContactId;
	std::string relicAssayContactId;
	double regionalServiceTimeSeconds = 0.0;
};

// The world camera renders the live character behind the formal RPG UI.  The
// preview aperture is not necessarily the physical centre of the client, so
// camera framing must consume the same panel geometry as the UI that exposes it.
struct GameUiPresentationFrame {
	bool valid = false;
	float centerNormalizedX = 0.5f;
	float centerNormalizedY = 0.5f;
	float widthNormalized = 0.0f;
	float heightNormalized = 0.0f;
};

struct GameUiTickResult {
	bool capturesGameplayInput = false;
	bool openedPanel = false;
	bool closedPanel = false;
	GameUiPendingAction action = {};
};

// Heavy detail snapshots can be omitted only when no consumer will read them.
// Quest/town/combat HUD feedback is deliberately outside this demand contract.
struct GameUiFeedbackRequirements {
	bool board = false;
	bool inventory = false;
	bool crafting = false;
};

class GameUiSystem {
public:
	// Physical client coordinates, matched to the same layout used for drawing.
	static int CloudbreakRecapOptionAt(int viewportWidth, int viewportHeight, float x, float y, bool canRematch);
	void Reset();
	void ShowWorldFeedback(
		const std::string& text,
		const GameUiColor& color,
		float durationSeconds = 1.8f,
		bool priority = false);
	void PostCampaignOutcome(const std::string& text,const GameUiColor& color,float durationSeconds);
	void ShowInventoryFeedback(const std::string& text);

	GameUiTickResult Tick(
		const GameUiInput& input,
		const GameUiFocusContext& focus,
		const IsekaiSandboxQuestHudFeedback& quest,
		const IsekaiSandboxQuestBoardFeedback& board,
		const IsekaiSandboxTownStateFeedback& town,
		const IsekaiSandboxInventoryFeedback& inventory,
		const IsekaiSandboxCraftingFeedback& crafting,
		const std::vector<GameUiOverworldRegionLabel>& overworldRegionLabels,
		const std::vector<GameUiOverworldPartyLabel>& overworldPartyLabels,
		const std::vector<GameUiOverworldNodeLabel>& overworldNodeLabels,
		const std::vector<GameUiOverworldIntelHint>& overworldIntelHints,
		InputActionLayer& inputBindings,
		float deltaTime);

	GameUiFrameDrawData BuildFrameDrawData(
		int viewportWidth,
		int viewportHeight,
		const GameUiFocusContext& focus,
		const IsekaiSandboxQuestHudFeedback& quest,
		const IsekaiSandboxQuestBoardFeedback& board,
		const IsekaiSandboxTownStateFeedback& town,
		const IsekaiSandboxInventoryFeedback& inventory,
		const IsekaiSandboxCraftingFeedback& crafting,
		const IsekaiSandboxLivingWorldReactionFeedback& livingWorld,
		const std::vector<GameUiOverworldRegionLabel>& overworldRegionLabels,
		const std::vector<GameUiOverworldPartyLabel>& overworldPartyLabels,
		const std::vector<GameUiOverworldNodeLabel>& overworldNodeLabels,
		const std::vector<GameUiOverworldIntelHint>& overworldIntelHints,
		const GameUiCombatFeedback& combat) const;

	bool IsPanelOpen() const;
	void RequestSiegeArenaMenu() { mSiegeArenaMenuRequested = true; }
	void CloseArenaPanel();
	void ClosePanelsForBattleResult();
	GameUiFeedbackRequirements FeedbackNeededForInput(const GameUiInput& input) const;
	GameUiFeedbackRequirements FeedbackNeededForPresentation(const GameUiFocusContext& focus) const;
	const char* ActivePanelStableName() const;
	const IsekaiTerava::State* ActiveTeravaAtlas() const;
	int ActiveSelectionIndex() const { return mSelectedIndex; }
	const char* ActiveFocusRegionStableName() const;
	int ActiveFocusedOptionIndex() const;
	const char* ActiveFocusedOptionStableName() const;
	const std::string& ActiveMarketSettlementId() const {
		return mPanelFocus.marketSettlementId.empty() ? mPanelFocus.currentLayer : mPanelFocus.marketSettlementId;
	}
	int ArenaSelectedMode() const { return mArenaModeIndex; }
	bool ArenaCastleDefending() const { return mArenaCastleDefending; }
	uint8_t ArenaCastleMap() const { return mArenaCastleMap; }
	bool ArenaEditingEnemy() const { return mArenaEditingEnemy; }
	isekai::arena::Counts ArenaAllyCounts() const { return isekai::arena::SelectedDraft(mArenaAllyCounts, mArenaPage); }
	isekai::arena::Counts ArenaEnemyCounts() const { return isekai::arena::SelectedDraft(mArenaEnemyCounts, mArenaPage); }
	bool IsOriginSelectionOpen() const;
	bool WantsRpgCharacterPresentation() const;
	bool IsRpgCharacterOpen() const;
	bool IsRpgInventoryOpen() const;
	const std::string& RpgInventoryFocusedItem() const { return mInventoryFocusedItemId; }
	bool IsRpgDialogueOpen() const;
	bool IsRpgRecruitmentOpen() const;
	EcsEntity RpgPresentationTarget() const;
	EcsEntity ActiveNoticeBoardTarget() const { return mPanel == Panel::NoticeBoard ? mPanelFocus.target : EcsEntity{}; }
	void CloseNoticeBoardPanel() { if (mPanel == Panel::NoticeBoard) ClosePanel(); }
	GameUiPresentationFrame RpgPresentationFrame(int viewportWidth, int viewportHeight) const;
	GameUiLanguage Language() const { return mLanguage; }
	GameUiHudDensity HudDensity() const { return mHudDensity; }
	// Standalone HUDs share the regular rasterizer and atlas, in physical client pixels.
	void AppendHudLabel(GameUiFrameDrawData& frame, const std::string& text,
		float centerX, float centerY, float width, float height, GameUiColor color) const;
	float HudLabelWidth(const std::string& text, float width, float height) const;	// of the same label, in pixels

private:
	enum class Panel {
		None,
		OriginSelection,
		OriginTrouble,
		ArcanePrimer,
		HalfHouse,
		Fishing,
		IronfordCant,
		ResonantMining,
		MoonhornAccord,
		RelicAssay,
		CompanionFieldAccord,
		NoticeBoard,
		Dialogue,
		Recruitment,
		CompanionExpedition,
		AdventurerLicense,
		GuildFieldDispatch,
		ProfessionRefinement,
		SilverCommission,
		Merchant,
		Party,
		Inventory,
		Crafting,
		Character,
		StrategicMap,
		Arena,
		SystemMenu
	};
		enum class MapSelectionKind {
		None,
		Region,
		Node,
		NodeCluster,
		Party,
		Intel
	};
	enum class SystemMenuPage {
		Language,
		Controls,
		CloudbreakWithdraw,
		Graphics
	};

	struct NoticeBoardOption {
		std::string text;
		std::string disabledFeedback;
		GameUiActionKind action = GameUiActionKind::None;
		bool enabled = true;
		std::string questId;
		uint32_t partyId = 0;
		int price = 0;
		uint32_t memberId = 0;
	};

	void OpenPanel(Panel panel);
	void ClosePanel();
	void MoveSelection(int direction, size_t optionCount);
	GameUiPendingAction ConfirmSelection(
		const GameUiFocusContext& focus,
		const std::vector<NoticeBoardOption>& options);
	std::vector<NoticeBoardOption> BuildNoticeBoardOptions(
		const IsekaiSandboxQuestBoardFeedback& board,
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildOriginTroubleOptions() const;
	std::vector<NoticeBoardOption> BuildArcanePrimerOptions() const;
	std::vector<NoticeBoardOption> BuildHalfHouseOptions(
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildFishingOptions() const;
	std::vector<NoticeBoardOption> BuildIronfordCantOptions() const;
	std::vector<NoticeBoardOption> BuildResonantMiningOptions(
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildMoonhornAccordOptions(
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildRelicAssayOptions(
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildCompanionFieldAccordOptions() const;
	std::vector<NoticeBoardOption> BuildMerchantOptions(
		const IsekaiSandboxQuestBoardFeedback& board,
		const IsekaiSandboxInventoryFeedback& inventory,
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildSystemMenuOptions() const;
	std::vector<NoticeBoardOption> BuildDialogueOptions(
		const IsekaiSandboxQuestBoardFeedback& board,
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildRecruitmentOptions(
		const GameUiFocusContext& focus) const;
	std::vector<NoticeBoardOption> BuildCompanionExpeditionOptions() const;
	std::vector<NoticeBoardOption> BuildAdventurerLicenseOptions() const;
	std::vector<NoticeBoardOption> BuildGuildFieldDispatchOptions() const;
	std::vector<NoticeBoardOption> BuildProfessionRefinementOptions() const;
	std::vector<NoticeBoardOption> BuildSilverCommissionOptions() const;
	std::string Localize(GameUiTextId id) const;
	int ClampSelection(size_t optionCount) const;

	Panel mPanel = Panel::None;
	int mSelectedIndex = 0;
	float mMoveRepeatTimer = 0.0f;
	float mFeedbackTimer = 0.0f;
	std::string mFeedbackText;
	float mWorldFeedbackTimer = 0.0f;
	std::string mWorldFeedbackText;
	GameUiColor mWorldFeedbackColor = {};
	bool mWorldFeedbackPriority = false;
	struct CampaignOutcome { std::string text; GameUiColor color; };
	IsekaiCampaignOutcomePresentation::Inbox<CampaignOutcome> mCampaignOutcomes;
	bool mGuildFieldDispatchProofOpened = false;
	bool mProfessionRefinementProofOpened = false;
	bool mSilverCommissionProofOpened = false;
	bool mArcanePrimerProofOpened = false;
	bool mHalfHouseProofOpened = false;
	bool mRelicAssayProofOpened = false;
	bool mCompanionFieldAccordProofOpened = false;
	bool mNamedCompanionRecruitmentProofOpened = false;
	bool mNiaRosterProofOpened = false;
	bool mFishingProofOpened = false;
	bool mIronfordCantProofOpened = false;
	bool mResonantMiningProofOpened = false;
	bool mMoonhornAccordProofOpened = false;
	float mRoamingTalkCooldown = 0.0f;
	bool mRoamingInteractWasDown = false;
	GameUiLanguage mLanguage = GameUiLanguage::SimplifiedChinese;
	SystemMenuPage mSystemMenuPage = SystemMenuPage::Language;
	bool mSystemMenuHasWithdrawal = false;
	uint64_t mCloudbreakConfirmationRound = 0;
	IsekaiCastleBattle::WithdrawalConfirmation mCloudbreakConfirmation{};
	InputActionLayer* mInputBindings = nullptr;
	EcsInputBindingId mRebindingAction = EcsInputBindingId::Count;
	bool mRebindingWaitForRelease = false;
	GameUiHudDensity mHudDensity = GameUiHudDensity::Standard;
	bool mGamepadConnected = false;
	std::array<bool, 10> mMapFilters = { true, true, true, true, true, true, true, true, true, true };
	IsekaiTerava::State mTeravaAtlas;
	int mMapFocusColumn = 0;
	int mMapSelectedObjectIndex = -1;
	MapSelectionKind mMapSelectionKind = MapSelectionKind::None;
	uint32_t mMapSelectedNumericId = 0;
	std::string mMapSelectedStableId;
	int mOriginIndex = 0;
	int mOriginSpeciesIndex = 0;
	int mOriginFocusArea = 0;
	int mOriginActionIndex = 1;
	bool mOriginPreviewDirty = true;
	float mOriginArrivalAttentionTimer = 0.0f;
	// Filing the prologue invoice awards the first real build choice. Keep that
	// payoff attached to the board interaction: the player's next close/back edge
	// opens Character Growth once instead of dropping them back into the square.
	bool mCharacterGrowthPromptPending = false;
	// A stationary pointer must not steal a keyboard/gamepad milestone selection on
	// every frame. Character cards take pointer focus only after real movement or a
	// click, while still supporting the existing hover preview interaction.
	bool mCharacterPointerInitialized = false;
	float mCharacterPointerX = 0.0f;
	float mCharacterPointerY = 0.0f;
	bool mMarketPointerInitialized = false;
	float mMarketPointerX = 0.0f;
	float mMarketPointerY = 0.0f;
	std::string mFocusedOptionStableId;
	GameUiFocusContext mPanelFocus = {};
	int mRpgFocusArea = 0;
	int mInventoryFilterIndex = 0;
	std::string mInventoryFocusedItemId;
	int mInventorySortIndex = 0;
	int mInventorySlotFilter = -1;
	int mArenaModeIndex = 0;
	uint8_t mArenaCastleMap = 0;
	bool mArenaCastleMapInitialized = false;
	bool mSiegeArenaMenuRequested = false;
	bool mArenaCastleDefending = false;
	bool mArenaEditingEnemy = false;
	int mArenaHorizontalHeldDirection = 0;
	float mArenaHorizontalRepeatTimer = 0.0f;
	bool mArenaPointerInitialized = false;
	float mArenaPointerX = 0.0f;
	float mArenaPointerY = 0.0f;
	isekai::arena::Page mArenaPage = isekai::arena::Page::Troops;
	isekai::arena::Counts mArenaAllyCounts = isekai::arena::initialAllies;
	isekai::arena::Counts mArenaEnemyCounts = isekai::arena::initialEnemies;
};

class GameUiRenderer {
public:
	size_t GetLastSubmittedVertexCount() const { return mLastSubmittedVertexCount; }
	struct Vertex {
		float x = 0.0f;
		float y = 0.0f;
		float r = 1.0f;
		float g = 1.0f;
		float b = 1.0f;
		float a = 1.0f;
		float u = 0.0f;
		float v = 0.0f;
		float textureKind = 0.0f;
	};

	bool Init();
	void Draw(
		const RenderFrameContext& ctx,
		const GameUiFrameDrawData& drawData,
		int viewportWidth,
		int viewportHeight);
	void Shutdown();

private:
	bool EnsurePipelineState(DXGI_FORMAT colorFormat);
	bool EnsureFrameSlots(size_t frameCount);
	bool EnsureUiAtlases(ID3D12GraphicsCommandList* commandList, size_t frameIndex);
	bool EnsureCampaignAtlas(ID3D12GraphicsCommandList* commandList, size_t frameIndex);
	bool EnsureVertexBuffer(size_t frameIndex, size_t vertexCount);
	bool UploadVertices(size_t frameIndex, const std::vector<Vertex>& vertices);
	void ReleasePipelineState();
	struct VertexUploadFrame {
		ID3D12Resource* resource = nullptr;
		void* mapped = nullptr;
		size_t capacity = 0;
		size_t bytes = 0;
	};
	struct FontAtlasFrame {
		ID3D12Resource* texture = nullptr;
		ID3D12Resource* itemTexture = nullptr;
		ID3D12DescriptorHeap* srvHeap = nullptr;
		uint64_t version = 0;
		uint64_t itemVersion = 0;
		bool campaignBound = false;
	};

	ID3D12RootSignature* mRootSignature = nullptr;
	ID3D12PipelineState* mPso = nullptr;
	ID3D12Resource* mCampaignAtlasTexture = nullptr;
	bool mCampaignAtlasLoadFailed = false;
	std::vector<VertexUploadFrame> mVertexFrames;
	std::vector<FontAtlasFrame> mFontAtlasFrames;
	size_t mActiveFrameIndex = 0;
	DXGI_FORMAT mPsoColorFormat = DXGI_FORMAT_UNKNOWN;
	size_t mLastSubmittedVertexCount = 0;
};
