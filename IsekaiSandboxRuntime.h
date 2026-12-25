/*
Isekai Sandbox runtime data adapter.
It lets AI Runtime read facts about the new game world instead of only legacy demo state.
AI_NAV: AI_NAV_ISEKAI_STATE AI_NAV_QUEST_BOARD AI_NAV_TOWN_STATE AI_NAV_WORLD_DATA
AI_NAV: AI_NAV_D18_1_AUTO_PROGRESS
*/

#pragma once

#include "EcsWorld.h"
#include "LivingWorldRuntime.h"
#include "IsekaiNorthRoadPatrol.h"
#include "IsekaiOldRuinsProgress.h"
#include "IsekaiGreenfallMillWorkOrder.h"

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct IsekaiTownDesc {
	std::string id;
	std::string name;
	DirectX::XMFLOAT2 position = { 0.0f, 0.0f };
	float danger = 0.0f;
	std::vector<std::string> tags;
};

struct IsekaiPointOfInterestDesc {
	std::string id;
	std::string name;
	std::string type;
	DirectX::XMFLOAT2 position = { 0.0f, 0.0f };
	float danger = 0.0f;
};

struct IsekaiFactionDesc {
	std::string id;
	std::string name;
	int relationToPlayer = 0;
};

struct IsekaiTownEconomyDesc {
	std::string townId;
	int grain = 0;
	int herb = 0;
	int iron = 0;
	float grainPrice = 1.0f;
	float herbPrice = 1.0f;
	float ironPrice = 1.0f;
	float gatheringPressure = 0.0f;
	float escortPressure = 0.0f;
	float monsterHuntPressure = 0.0f;
};

struct IsekaiBlockDesc {
	std::string id;
	std::string displayName;
	std::string colorHex;
	float roughness = 0.75f;
};

struct IsekaiOverworldDesc {
	std::string generation = "authored_fixed";
	float coordinateScale = 0.35f;
	std::string entryTownId = "town_greenfall";
};

struct IsekaiSandboxState {
	bool loaded = false;
	std::string loadMessage;
	std::string dataRoot = "Res/Gameplay/IsekaiSandbox";
	std::string worldName;
	int day = 1;
	int hour = 8;
	IsekaiOverworldDesc overworld;
	std::vector<IsekaiTownDesc> towns;
	std::vector<IsekaiPointOfInterestDesc> pointsOfInterest;
	std::vector<IsekaiFactionDesc> factions;
	std::vector<IsekaiTownEconomyDesc> townEconomy;
	std::vector<IsekaiBlockDesc> blocks;
};

IsekaiNorthRoadPatrol::Stage GetIsekaiNorthRoadPatrolStage();
IsekaiNorthRoadPatrol::Response ApplyIsekaiNorthRoadPatrolInteraction(IsekaiNorthRoadPatrol::Target target);

// AI_NAV_PLAYER_RPG_PROFILE AI_NAV_ORIGIN_SELECTION
// The origin is a persistent world identity rather than a one-time stat preset.
// R1 owns arrival, an initial advantage, a debt, a concrete contact, starting
// belongings and the first playable problem. Later RPG slices extend this same
// profile instead of creating parallel character-progression state.
enum class IsekaiSandboxPlayerOriginKind : uint8_t {
	None,
	OverworkedCoordinator,
	RepairShopTinkerer,
	NightShiftCook,
	ArchaeologyDropout,
	BeastClinicAssistant,
	CampingGearTester,
	DojoSparringPartner,
	RaidPartyLeader
};

enum class IsekaiSandboxCoordinatorTriagePlan : uint8_t {
	None,
	WellFirst,
	WatchFirst,
	MarketFirst,
	JointRound,
	Resigned
};

enum class IsekaiSandboxRelicShiftPlan : uint8_t {
	None,
	HonestTranslation,
	ForgedHandover,
	SurrenderRelic,
	ClockIn
};

enum class IsekaiSandboxBeastClinicPlan : uint8_t {
	None,
	FieldTreatment,
	EarnTrust,
	ReturnToDen,
	BrokerHuntBoundary
};

enum class IsekaiSandboxArcanePrimerContract : uint8_t {
	None,
	StableScript,
	WildCatalyst,
	DeferredTuition
};

enum class IsekaiSandboxHalfHouseKind : uint8_t {
	None,
	WarmRefuge,
	TrailVault,
	LeakyWorkshop
};

enum class IsekaiSandboxRelicAssayKind : uint8_t {
	None,
	IronfordStable,
	MoonleafEcho,
	OldRuinsBloodproof,
	Scarred
};

// AI_NAV_IRONFORD_FORGE_CANT_R23
// The player's committed interpretation of three physical Ironford work marks.
// Wrong readings remain useful identities until the player pays to correct the
// registry, so language is a world-facing choice rather than a trivia popup.
enum class IsekaiSandboxIronfordCantOutcome : uint8_t {
	None,
	Licensed,
	Provisional,
	FurnaceFeedAuditor,
	Corrected
};

// AI_NAV_OLD_RUINS_RESONANT_SEAM_R24
// A one-pass mining gallery whose unsecured haul competes with a shared cave-in
// meter. The final branch is real equipment, not a detached crafting receipt.
enum class IsekaiSandboxResonantMiningGear : uint8_t {
	None,
	EchoironTrailPick,
	EchoironLoadFrame
};

// AI_NAV_WILD_FOREST_MOONHORN_ACCORD_R25
// A persistent creature relationship earned through three physical field
// reactions. The chosen role changes authoritative gathering, carry, or combat
// behavior instead of merely assigning a pet flag.
enum class IsekaiSandboxMoonhornRole : uint8_t {
	None,
	TrailScout,
	PackRunner,
	Warden
};

enum class IsekaiSandboxPlayerSkillDomain : uint8_t {
	Melee,
	Guard,
	Ranged,
	Arcane,
	Survival,
	Craft,
	Alchemy,
	Negotiation,
	Leadership,
	Count
};

enum class IsekaiSandboxPlayerMilestonePerk : uint8_t {
	None,
	PackMulesRevenge,
	ReadTheFinePrint
};

struct IsekaiSandboxPlayerRpgProfile {
	bool selectionRequired = true;
	bool confirmed = false;
	int level = 1;
	int experience = 0;
	std::array<int, static_cast<size_t>(IsekaiSandboxPlayerSkillDomain::Count)> skillPractice = {};
	std::array<int, static_cast<size_t>(IsekaiSandboxPlayerSkillDomain::Count)> meaningfulSkillActions = {};
	int unspentMilestoneChoices = 0;
	IsekaiSandboxPlayerMilestonePerk firstMilestonePerk = IsekaiSandboxPlayerMilestonePerk::None;
	std::string lastGrowthSource;
	IsekaiSandboxPlayerOriginKind origin = IsekaiSandboxPlayerOriginKind::None;
	EcsVoxelSpecies species = EcsVoxelSpecies::Human;
	std::string originId;
	std::string arrivalId;
	std::string skillFocusId;
	std::string debtId;
	std::string contactId;
	std::vector<std::string> startingItemIds;
	std::string equippedItemId;
	std::string equippedMainHandItemId;
	std::string equippedOffHandItemId;
	std::string equippedBodyItemId;
	std::string equippedInnerItemId;
	bool roadwornKitIssued = false;
	uint32_t equipmentMask = 0;
	int soothingTonicCount = 0;
	int hunterTonicCount = 0;
	int patchworkWardKitCount = 0;
	int moonleafClearDraughtCount = 0;
	int moonleafMurkyDraughtCount = 0;
	int craftingBatchCount = 0;
	std::string firstProblemId;
	std::string firstProblemTitle;
	std::string firstProblemObjective;
	bool firstProblemResolved = false;
	IsekaiSandboxCoordinatorTriagePlan coordinatorTriagePlan = IsekaiSandboxCoordinatorTriagePlan::None;
	uint8_t coordinatorVisitedMask = 0;
	double firstProblemDeadlineTimeSeconds = 0.0;
	int greenfallWellStanding = 0;
	int greenfallWatchStanding = 0;
	int greenfallMarketStanding = 0;
	bool firstProblemFailed = false;
	bool firstProblemWithdrawn = false;
	IsekaiSandboxRelicShiftPlan relicShiftPlan = IsekaiSandboxRelicShiftPlan::None;
	uint8_t relicShiftEvidenceMask = 0;
	int relicShiftSecondsRemaining = 0;
	int oldRuinsSeekerStanding = 0;
	int oldRuinsDutyPressure = 0;
	bool sealedRelicSurrendered = false;
	bool relicShiftRecordGranted = false;
	std::string relicShiftLastOutcome;
	IsekaiSandboxBeastClinicPlan beastClinicPlan = IsekaiSandboxBeastClinicPlan::None;
	uint8_t beastClinicEvidenceMask = 0;
	int beastClinicSecondsRemaining = 0;
	int wildForestScoutStanding = 0;
	int wildForestCreatureTrust = 0;
	int wildForestHuntPressure = 0;
	bool wildForestFamiliarBonded = false;
	bool wildForestSafePassage = false;
	bool beastClinicCareTagGranted = false;
	std::string beastClinicLastOutcome;
	IsekaiSandboxArcanePrimerContract arcanePrimerContract = IsekaiSandboxArcanePrimerContract::None;
	uint8_t arcanePrimerTargetMask = 0;
	int arcanePrimerMistakes = 0;
	int arcaneTuitionDebt = 0;
	bool arcanePrimerCertified = false;
	bool arcanePrimerLicenseGranted = false;
	std::string arcanePrimerLastOutcome;
	uint8_t halfHouseRepairMask = 0;
	IsekaiSandboxHalfHouseKind halfHouseKind = IsekaiSandboxHalfHouseKind::None;
	int halfHouseServiceUses = 0;
	bool halfHouseDeedGranted = false;
	bool halfHouseFirstRestBondGranted = false;
	std::string halfHouseLastOutcome;
	bool relicAssayCoreClaimed = false;
	bool relicAssayTrialActive = false;
	int relicAssayTrialKills = 0;
	IsekaiSandboxRelicAssayKind relicAssayKind = IsekaiSandboxRelicAssayKind::None;
	bool relicAssayItemSalvaged = false;
	int relicAssaySalvageCount = 0;
	std::string relicAssayLastOutcome;
	uint8_t ironfordCantEvidenceMask = 0;
	uint8_t ironfordCantStep = 0;
	int ironfordCantMistakes = 0;
	IsekaiSandboxIronfordCantOutcome ironfordCantOutcome =
		IsekaiSandboxIronfordCantOutcome::None;
	int ironfordForgeStanding = 0;
	int ironfordCantCorrectionCount = 0;
	std::string ironfordCantLastOutcome;
	uint8_t resonantMiningMinedMask = 0;
	bool resonantMiningActive = false;
	bool resonantMiningClosed = false;
	bool resonantMiningCollapsed = false;
	int resonantMiningInstability = 0;
	int resonantMiningLooseOre = 0;
	int resonantMiningBankedOre = 0;
	int resonantMiningAttempts = 0;
	int resonantMiningCollapseCount = 0;
	IsekaiSandboxResonantMiningGear resonantMiningGear =
		IsekaiSandboxResonantMiningGear::None;
	std::string resonantMiningLastOutcome;
	bool moonhornAccordActive = false;
	uint8_t moonhornAccordStationMask = 0;
	int moonhornAccordHarmony = 0;
	int moonhornAccordStress = 0;
	int moonhornScoutAffinity = 0;
	int moonhornPackAffinity = 0;
	int moonhornWardenAffinity = 0;
	int moonhornAccordAttempts = 0;
	int moonhornAccordFailureCount = 0;
	IsekaiSandboxMoonhornRole moonhornRole = IsekaiSandboxMoonhornRole::None;
	std::string moonhornAccordLastOutcome;
};

struct IsekaiSandboxPlayerOriginConfirmDesc {
	std::string originId;
	EcsVoxelSpecies species = EcsVoxelSpecies::Human;
};

struct IsekaiSandboxPlayerOriginActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool playerLevelUp = false;
	std::string feedbackText;
	IsekaiSandboxPlayerRpgProfile profile;
};

struct IsekaiSandboxArcanePrimerFeedback {
	bool visible = false;
	bool eligible = false;
	bool active = false;
	bool readyToCertify = false;
	bool certified = false;
	IsekaiSandboxArcanePrimerContract contract = IsekaiSandboxArcanePrimerContract::None;
	uint8_t targetMask = 0;
	int targetCount = 0;
	int nextTargetIndex = 0;
	int mistakes = 0;
	int tuitionDebt = 0;
	int playerGold = 0;
	int playerHerbs = 0;
	float damage = 0.0f;
	float staminaCost = 0.0f;
	float castLockSeconds = 0.0f;
	float cooldownSeconds = 0.0f;
	float strainPerCast = 0.0f;
	float projectileSpeed = 0.0f;
	float projectileRadius = 0.0f;
	std::string contractId;
	std::string spellName;
	std::string objectiveText;
	std::string lastOutcome;
};

struct IsekaiSandboxHalfHouseFeedback {
	bool visible = false;
	bool eligible = false;
	bool completed = false;
	bool canUseService = false;
	uint8_t repairMask = 0;
	int repairedCount = 0;
	int playerGold = 0;
	int playerHerbs = 0;
	int banditTokens = 0;
	int monsterMaterials = 0;
	int slimeGel = 0;
	int serviceUses = 0;
	IsekaiSandboxHalfHouseKind kind = IsekaiSandboxHalfHouseKind::None;
	std::string kindId;
	std::string title;
	std::string serviceTitle;
	std::string objectiveText;
	std::string lastOutcome;
};

struct IsekaiSandboxHalfHouseActionResult : IsekaiSandboxPlayerOriginActionResult {
	bool restorePlayer = false;
	bool restoreCompanion = false;
	bool craftedWardKit = false;
};

struct IsekaiSandboxRelicAssayFeedback {
	bool visible = false;
	bool eligible = false;
	bool guardDefeated = false;
	bool coreClaimed = false;
	bool coreHeld = false;
	bool trialActive = false;
	bool completed = false;
	bool itemSalvaged = false;
	int trialKills = 0;
	int trialKillsRequired = 2;
	int playerGold = 0;
	int playerHerbs = 0;
	int slimeGel = 0;
	int monsterMaterials = 0;
	IsekaiSandboxRelicAssayKind kind = IsekaiSandboxRelicAssayKind::None;
	std::string kindId;
	std::string resultItemId;
	std::string objectiveText;
	std::string lastOutcome;
};

struct IsekaiSandboxRelicAssayActionResult : IsekaiSandboxPlayerOriginActionResult {
	std::string itemId;
	std::string outcomeId;
};

struct IsekaiSandboxDraftObjectDesc {
	uint64_t draftId = 0;
	std::string kind;
	std::string displayName;
	std::string layer;
	std::string blockId;
	uint32_t entityId = 0;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
	uint64_t frameId = 0;
	double timeSeconds = 0.0;
};

struct IsekaiSandboxQuestHudFeedback {
	bool visible = false;
	bool hudReady = false;
	bool completed = false;
	bool hasVisibleProgress = false;
	bool hasResourceDelta = false;
	bool hasTurnInReward = false;
	std::string questId;
	std::string questName;
	std::string sourceBoardId;
	std::string status;
	std::string objectiveText;
	std::string nextAction;
	std::string feedbackText;
	std::string inventoryLine;
	std::string rewardLine;
	std::string claimBoundary;
	int playerHerbs = 0;
	int requiredHerbs = 1;
	int remainingHerbs = 1;
	int rewardGold = 0;
	int reputationDelta = 0;
	int primaryProgressCurrent = -1;
	int primaryProgressRequired = -1;
	int secondaryProgressCurrent = -1;
	int secondaryProgressRequired = -1;
	int tertiaryProgressCurrent = -1;
	int tertiaryProgressRequired = -1;
};

struct IsekaiSandboxQuestEntryFeedback {
	bool visible = false;
	bool accepted = false;
	bool active = false;
	bool completed = false;
	bool canAccept = false;
	bool readyToTurnIn = false;
	bool readyToReport = false;
	bool rewardClaimed = false;
	bool hasVisibleProgress = false;
	bool hasResourceDelta = false;
	std::string questId;
	std::string questName;
	std::string sourceBoardId;
	std::string status;
	std::string boardText;
	std::string disabledFeedback;
	std::string objectiveText;
	std::string nextAction;
	std::string feedbackText;
	std::string inventoryLine;
	std::string rewardLine;
	std::string claimBoundary;
	int playerHerbs = 0;
	int requiredHerbs = 0;
	int remainingHerbs = 0;
	int relicShardCount = 0;
	int rewardGold = 0;
	int reputationDelta = 0;
	int primaryProgressCurrent = -1;
	int primaryProgressRequired = -1;
	int secondaryProgressCurrent = -1;
	int secondaryProgressRequired = -1;
	int tertiaryProgressCurrent = -1;
	int tertiaryProgressRequired = -1;
};

struct IsekaiSandboxQuestBoardFeedback {
	bool visible = false;
	bool hasActionableEntry = false;
	std::string boardId;
	std::string boardTitle;
	std::string summaryLine;
	std::vector<IsekaiSandboxQuestEntryFeedback> entries;
};

// Regional overworld remains authoritative in Scene.cpp. The sandbox runtime
// can only request a one-shot settlement consequence after a player report.
struct IsekaiSandboxRegionalNodeLifeRequest {
	bool valid = false;
	uint32_t nodeId = 0;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string reason;
};

enum class IsekaiSandboxFrontierExpeditionAction {
	AcceptCharter,
	AcquireProvision,
	SurveySite,
	EstablishCamp,
	FortifyCamp,
	ReportExpedition
};

struct IsekaiSandboxFrontierExpeditionFeedback {
	bool visible = false;
	bool charterAccepted = false;
	bool campEstablished = false;
	bool campFortified = false;
	bool readyToReport = false;
	bool completed = false;
	bool canAcquireProvision = false;
	bool canEstablishCamp = false;
	bool canFortifyCamp = false;
	int provisions = 0;
	int maxProvisions = 8;
	int provisionGoldCost = 8;
	int surveyedSiteCount = 0;
	int requiredSurveySiteCount = 3;
	int frontierThreatsDefeated = 0;
	int requiredThreatDefeats = 2;
	int rewardGold = 80;
	int rewardReputation = 8;
	std::string status;
	std::string objectiveText;
	std::string supplyLine;
	std::string progressLine;
	std::string feedbackText;
};

struct IsekaiSandboxFrontierExpeditionActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int provisionsDelta = 0;
	int goldDelta = 0;
	int reputationDelta = 0;
	std::string siteId;
	std::string feedbackText;
};

enum class IsekaiSandboxStrongholdFacility {
	None,
	TradePost,
	RangerLodge,
	ArcaneWorkshop
};

enum class IsekaiSandboxStrongholdAction {
	BuildTradePost,
	BuildRangerLodge,
	BuildArcaneWorkshop,
	UpgradeFacility,
	SendSupplies,
	ReinforceGarrison,
	CollectRevenue
};

enum class IsekaiSandboxFrontierProfession {
	None,
	Prospector,
	FieldAlchemist,
	MonsterScholar
};

enum class IsekaiSandboxFrontierResourceAction {
	TrainProspector,
	TrainFieldAlchemist,
	TrainMonsterScholar,
	Gather,
	DeliverCargo
};

struct IsekaiSandboxFrontierResourceFeedback {
	std::string siteId;
	std::string displayName;
	std::string resourceName;
	std::string linkedStrongholdId;
	IsekaiSandboxFrontierProfession preferredProfession = IsekaiSandboxFrontierProfession::None;
	bool discovered = false;
	bool accessible = false;
	bool depleted = false;
	int stock = 0;
	int maxStock = 0;
	int cargo = 0;
	int cargoCapacity = 0;
	int harvestCount = 0;
	int recoverySeconds = 0;
	int danger = 0;
	std::string professionLabel;
	std::string stateLabel;
	std::string effectLine;
	std::string objectiveText;
};

struct IsekaiSandboxFrontierResourceActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool ambushRequested = false;
	int cargoDelta = 0;
	int goldDelta = 0;
	int strongholdSuppliesDelta = 0;
	std::string siteId;
	std::string feedbackText;
};

struct IsekaiSandboxFrontierResourceAmbushRequest {
	bool valid = false;
	std::string siteId;
	uint32_t generation = 0;
	int memberCount = 0;
};

enum class IsekaiSandboxDeepLairAction {
	AdvanceDelve,
	ClaimCache
};

struct IsekaiSandboxDeepLairFeedback {
	std::string lairId;
	std::string displayName;
	std::string linkedStrongholdId;
	bool unlocked = false;
	bool bossActive = false;
	bool rewardReady = false;
	bool recovering = false;
	uint32_t clearCount = 0;
	int depth = 0;
	int maxDepth = 3;
	int rewardGold = 0;
	int rewardReputation = 0;
	int recoverySeconds = 0;
	std::string rankLabel;
	std::string stateLabel;
	std::string routeLine;
	std::string objectiveText;
};

struct IsekaiSandboxDeepLairActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool bossSpawnRequested = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	std::string lairId;
	std::string feedbackText;
};

struct IsekaiSandboxDeepLairBossRequest {
	bool valid = false;
	std::string lairId;
	uint32_t generation = 0;
	int memberCount = 0;
	float qualityMultiplier = 1.0f;
};

enum class IsekaiSandboxSettlementIndustryAction {
	CollectGoods
};

struct IsekaiSandboxSettlementIndustryFeedback {
	std::string industryId;
	std::string settlementId;
	std::string displayName;
	std::string inputName;
	std::string productName;
	int inputStock = 0;
	int inputCapacity = 0;
	int outputStock = 0;
	int outputCapacity = 0;
	int playerProductCount = 0;
	int productionSeconds = 0;
	bool unlocked = false;
	bool canCollect = false;
	std::string stateLabel;
	std::string effectLine;
	std::string objectiveText;
};

struct IsekaiSandboxSettlementIndustryActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int productDelta = 0;
	std::string industryId;
	std::string feedbackText;
};

struct IsekaiSandboxFrontierEcologyFeedback {
	std::string ecologyId;
	std::string regionName;
	std::string phaseName;
	std::string favoredResourceSiteId;
	int pressure = 0;
	int cycle = 0;
	int secondsUntilShift = 0;
	float yieldMultiplier = 1.0f;
	float dangerMultiplier = 1.0f;
	std::string stateLabel;
	std::string effectLine;
};

enum class IsekaiSandboxRegionalServiceAction {
	RestCompany,
	FortifyWard,
	FundPatrol,
	ResolveCrisis
};

struct IsekaiSandboxRegionalServiceFeedback {
	std::string facilityId;
	std::string regionId;
	std::string regionName;
	std::string facilityName;
	std::string serviceKind;
	bool unlocked = false;
	bool crisisActive = false;
	bool canRest = false;
	bool canFortifyWard = false;
	bool canFundPatrol = false;
	bool canResolveCrisis = false;
	int restGoldCost = 0;
	int patrolGoldCost = 0;
	int wardStrength = 0;
	int patrolStrength = 0;
	int readiness = 0;
	int requiredReadiness = 0;
	int crisisSeverity = 0;
	int crisisSecondsRemaining = 0;
	int completedCrises = 0;
	int failedCrises = 0;
	std::string crisisName;
	std::string wardProductName;
	std::string stateLabel;
	std::string effectLine;
	std::string objectiveText;
};

struct IsekaiSandboxRegionalServiceActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool crisisResolved = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	int timeAdvanceSeconds = 0;
	std::string regionId;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string feedbackText;
};

struct IsekaiSandboxRegionalCrisisSpawnRequest {
	bool valid = false;
	std::string regionId;
	std::string crisisName;
	uint32_t generation = 0;
	int severity = 0;
	int memberCount = 0;
};

struct IsekaiSandboxRegionalCrisisWorldEffectRequest {
	bool valid = false;
	std::string regionId;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string feedbackText;
};

enum class IsekaiSandboxProfessionContractAction {
	Accept,
	Report
};

struct IsekaiSandboxProfessionContractFeedback {
	bool visible = false;
	bool accepted = false;
	bool readyToReport = false;
	bool completed = false;
	std::string contractId;
	std::string professionName;
	std::string resourceSiteId;
	std::string resourceName;
	int delivered = 0;
	int required = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	std::string status;
	std::string objectiveText;
	std::string rewardLine;
};

struct IsekaiSandboxProfessionContractActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	std::string feedbackText;
};

enum class IsekaiSandboxSettlementTradeAction {
	AcceptCargo,
	DeliverCargo
};

struct IsekaiSandboxSettlementTradeFeedback {
	bool visible = false;
	bool active = false;
	bool canAccept = false;
	bool canDeliver = false;
	bool late = false;
	std::string contractId;
	std::string originSettlementId;
	std::string originName;
	std::string destinationSettlementId;
	std::string destinationName;
	std::string industryId;
	std::string productName;
	int cargoUnits = 0;
	int riskPercent = 0;
	int secondsRemaining = 0;
	int quotedGold = 0;
	int encounterVictories = 0;
	int completedCount = 0;
	int failedCount = 0;
	int sunglassDeliveredCount = 0;
	std::string stateLabel;
	std::string objectiveText;
	std::string rewardLine;
};

struct IsekaiSandboxSettlementTradeActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string settlementId;
	std::string feedbackText;
};

enum class IsekaiSandboxSunglassCompactAction {
	AcceptCouncilCharter,
	AcceptCaravanCharter,
	ReportCharter,
	ResolveEventByOath,
	ResolveEventByMercy
};

struct IsekaiSandboxSunglassCompactFeedback {
	bool visible = false;
	bool unlocked = false;
	bool active = false;
	bool readyToReport = false;
	bool personalEventPending = false;
	uint32_t eventMemberId = 0;
	std::string eventMemberName;
	std::string patronName;
	std::string contractName;
	std::string stateLabel;
	std::string objectiveText;
	std::string progressLine;
	std::string rewardLine;
	std::string eventTitle;
	std::string eventText;
	std::string lastOutcome;
	int councilStanding = 0;
	int caravanStanding = 0;
	int redScorpionHostility = 0;
	int progress = 0;
	int required = 0;
	int secondsRemaining = 0;
	int completedContracts = 0;
	int failedContracts = 0;
	int councilContracts = 0;
	int caravanContracts = 0;
	int compactTradeDeliveries = 0;
	int councilActionCount = 0;
	int sunglassTradeDeliveries = 0;
	std::string factionLine;
	std::string pressureLine;
};

struct IsekaiSandboxSunglassCompactActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	int timeAdvanceSeconds = 0;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string feedbackText;
};

enum class IsekaiSandboxGuildRole {
	Vanguard,
	Ranger,
	Arcanist,
	Priest
};

enum class IsekaiSandboxGuildExpeditionType {
	None,
	DuskwoodCull,
	FrostmereRelief,
	AshenLeySurvey,
	SunglassConcord
};

enum class IsekaiSandboxGuildCompanyAction {
	CharterCompany,
	RecruitVanguard,
	RecruitRanger,
	RecruitArcanist,
	RecruitPriest,
	PrepareMoonwellElixir,
	PrepareSkyIronFieldKit,
	PrepareWyvernTrailCloak,
	DispatchDuskwoodCull,
	DispatchFrostmereRelief,
	DispatchAshenLeySurvey,
	DispatchSunglassConcord,
	LeadDuskwoodCull,
	LeadFrostmereRelief,
	LeadAshenLeySurvey,
	LeadSunglassConcord,
	ReportExpedition,
	CampFieldDrill,
	CampRecoveryLeave,
	CampSharedTable,
	CampMentorMember,
	CampEventBoldChoice,
	CampEventCarefulChoice,
	LeadHomecoming,
	ReportHomecoming,
	LeadLegacyRequest,
	ReportLegacyRequest
};

struct IsekaiSandboxGuildMemberFeedback {
	uint32_t memberId = 0;
	std::string name;
	std::string roleName;
	std::string traitName;
	std::string originSettlementId;
	std::string originName;
	std::string aspirationId;
	std::string aspirationName;
	std::string statusLabel;
	std::string effectLine;
	int level = 1;
	int experience = 0;
	int bond = 0;
	int expeditions = 0;
	int victories = 0;
	int injurySeverity = 0;
	int trainingMarks = 0;
	int personalEventsResolved = 0;
	uint32_t relationshipPartnerId = 0;
	std::string relationshipPartnerName;
	std::string relationshipName;
	int relationshipScore = 0;
	int homecomingCompletions = 0;
	int legacyCompletions = 0;
	bool wounded = false;
	bool fallen = false;
	bool departed = false;
};

struct IsekaiSandboxGuildHomecomingFeedback {
	bool visible = false;
	bool active = false;
	bool readyToReport = false;
	bool canLead = false;
	bool canReport = false;
	std::string boardId;
	std::string originSettlementId;
	std::string originName;
	uint32_t memberId = 0;
	std::string memberName;
	uint32_t partnerId = 0;
	std::string partnerName;
	std::string relationshipName;
	int relationshipScore = 0;
	int homeStanding = 0;
	int completedCount = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	std::string title;
	std::string stateLabel;
	std::string objectiveText;
	std::string rewardLine;
	std::string disabledFeedback;
};

struct IsekaiSandboxGuildLegacyRequestFeedback {
	bool visible = false;
	bool active = false;
	bool readyToReport = false;
	bool canLead = false;
	bool canReport = false;
	std::string boardId;
	std::string originSettlementId;
	std::string originName;
	uint32_t memberId = 0;
	std::string memberName;
	uint32_t partnerId = 0;
	std::string partnerName;
	std::string relationshipName;
	int relationshipScore = 0;
	int homeStanding = 0;
	int completedCount = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	std::string title;
	std::string requestType;
	std::string stateLabel;
	std::string objectiveText;
	std::string rewardLine;
	std::string disabledFeedback;
};

struct IsekaiSandboxGuildRecruitCandidateFeedback {
	std::string candidateId;
	std::string boardId;
	std::string name;
	std::string roleName;
	std::string traitName;
	std::string originName;
	std::string aspirationName;
	std::string effectLine;
	int signingCost = 0;
	int startingLevel = 1;
	int startingBond = 0;
	int acceptanceChancePercent = 0;
	int effectiveAcceptanceChancePercent = 0;
	bool demonstrationAcceptanceGuaranteed = false;
	bool canRecruit = false;
	std::string disabledFeedback;
};

struct IsekaiSandboxGuildRecruitmentMarketFeedback {
	bool visible = false;
	std::string boardId;
	std::string settlementName;
	std::string cultureLine;
	std::string refreshLine;
	int refreshSeconds = 0;
	int rosterCreditGold = 0;
	std::vector<IsekaiSandboxGuildRecruitCandidateFeedback> candidates;
};

struct IsekaiSandboxGuildCompanyFeedback {
	bool unlocked = false;
	bool chartered = false;
	bool active = false;
	bool outbound = false;
	bool returning = false;
	bool readyToReport = false;
	bool succeeded = false;
	bool playerLed = false;
	bool homecomingActive = false;
	bool legacyRequestActive = false;
	std::string companyName;
	std::string rankName;
	std::string expeditionId;
	std::string expeditionName;
	std::string targetName;
	std::string stateLabel;
	std::string compositionLine;
	std::string preparationLine;
	std::string rosterLine;
	std::string objectiveText;
	std::string rewardLine;
	std::string lastOutcome;
	std::string lastRosterEvent;
	std::vector<IsekaiSandboxGuildMemberFeedback> members;
	int vanguards = 0;
	int rangers = 0;
	int arcanists = 0;
	int priests = 0;
	int totalMembers = 0;
	int availableMembers = 0;
	int woundedMembers = 0;
	int rosterCapacity = 0;
	int fatigue = 0;
	int renown = 0;
	int successfulExpeditions = 0;
	int failedExpeditions = 0;
	int riskPercent = 0;
	int successChancePercent = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	int moonwellElixirs = 0;
	int skyIronFieldKits = 0;
	int wyvernTrailCloaks = 0;
	int campActivityCount = 0;
	bool campEventPending = false;
	uint32_t campEventMemberId = 0;
	std::string campEventTitle;
	std::string campEventText;
	std::string campBoldChoiceLabel;
	std::string campBoldChoiceEffect;
	std::string campCarefulChoiceLabel;
	std::string campCarefulChoiceEffect;
	std::string lastCampEvent;
	std::string homecomingLine;
	std::string legacyRequestLine;
	std::string relationshipSynergyLine;
	int greenfallStanding = 0;
	int ironfordStanding = 0;
	int sunmarketStanding = 0;
	int sunglassStanding = 0;
	int activeRelationshipPairs = 0;
	int relationshipRiskReduction = 0;
	int relationshipSuccessBonus = 0;
};

struct IsekaiSandboxGuildMemberDeployment {
	uint32_t memberId = 0;
	std::string name;
	IsekaiSandboxGuildRole role = IsekaiSandboxGuildRole::Vanguard;
	std::string traitName;
	std::string originSettlementId;
	std::string aspirationId;
	int level = 1;
	int bond = 0;
	int trainingMarks = 0;
	uint32_t relationshipPartnerId = 0;
	int relationshipKind = 0;
	int relationshipScore = 0;
};

struct IsekaiSandboxGuildMemberBattleResult {
	uint32_t memberId = 0;
	bool survived = false;
	float healthRatio = 0.0f;
};

struct IsekaiSandboxGuildCompanyActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool spawnRequested = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	int timeAdvanceSeconds = 0;
	std::string expeditionId;
	std::string settlementId;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	int acceptanceChancePercent = 0;
	int acceptanceRollPercent = 0;
	bool demonstrationGuaranteeApplied = false;
	std::string feedbackText;
};

struct IsekaiSandboxGuildExpeditionSpawnRequest {
	bool valid = false;
	bool outbound = true;
	bool playerLed = false;
	std::string expeditionId;
	IsekaiSandboxGuildExpeditionType expeditionType = IsekaiSandboxGuildExpeditionType::None;
	std::string companyName;
	std::string rankName;
	std::string leaderName;
	std::string rosterSummary;
	int memberCount = 0;
	float qualityMultiplier = 1.0f;
	std::vector<IsekaiSandboxGuildMemberDeployment> members;
};

struct IsekaiSandboxGuildExpeditionWorldResult {
	bool handled = false;
	bool succeeded = false;
	bool disbandParty = false;
	int survivingMembers = 0;
	int woundedMembers = 0;
	std::string settlementId;
	float supplyDelta = 0.0f;
	float securityDelta = 0.0f;
	float questPressureDelta = 0.0f;
	std::string feedbackText;
};

// AI_NAV_FACTION_ACTOR_AGENCY
// Runtime owns the persistent event state. Scene.cpp owns the physical roaming
// parties and reports producer-side evidence back through the observation API.
enum class IsekaiSandboxFactionAgencyPartyRole {
	None,
	GlassgrainConvoy,
	CompactInspectors,
	FreebladeRaiders
};

enum class IsekaiSandboxFactionAgencyStance {
	None,
	EscortTrade,
	EnforceSeizure,
	BrokerReroute
};

enum class IsekaiSandboxFactionAgencyOutcome {
	None,
	EscortSucceeded,
	SeizureSucceeded,
	BrokerSucceeded,
	ConvoyPassedUnassisted,
	InspectionSeizedCargo,
	RaidersLootedCargo,
	PlayerInterventionFailed
};

struct IsekaiSandboxFactionAgencyFeedback {
	bool visible = false;
	bool active = false;
	bool awaitingPlayerChoice = false;
	bool brokerConvoyContacted = false;
	bool brokerInspectorsContacted = false;
	bool rerouteAuthorized = false;
	bool threatDefeated = false;
	uint32_t generation = 0;
	uint32_t worldRevision = 0;
	uint32_t convoyPartyId = 0;
	uint32_t inspectorsPartyId = 0;
	uint32_t raidersPartyId = 0;
	IsekaiSandboxFactionAgencyStance stance = IsekaiSandboxFactionAgencyStance::None;
	IsekaiSandboxFactionAgencyOutcome outcome = IsekaiSandboxFactionAgencyOutcome::None;
	int secondsRemaining = 0;
	int escortSeconds = 0;
	int requiredEscortSeconds = 12;
	int brokerGoldCost = 16;
	int convoyMemberCount = 0;
	int inspectorsMemberCount = 0;
	int raidersMemberCount = 0;
	float convoyProgress = 0.0f;
	float inspectorsProgress = 0.0f;
	int standingDelta = 0;
	float tradeAccessDelta = 0.0f;
	float patrolCoordinationDelta = 0.0f;
	float borderFrictionDelta = 0.0f;
	float routeDangerDelta = 0.0f;
	float routeGuardDelta = 0.0f;
	float greenfallSupplyDelta = 0.0f;
	float greenfallSecurityDelta = 0.0f;
	float sunmarketSupplyDelta = 0.0f;
	float sunmarketSecurityDelta = 0.0f;
	std::string eventId;
	std::string eventName;
	std::string stateLabel;
	std::string objectiveText;
	std::string riskLine;
	std::string adaptationLine;
	std::string consequenceLine;
	std::string lastOutcome;
};

struct IsekaiSandboxFactionAgencySpawnRequest {
	bool valid = false;
	uint32_t generation = 0;
	IsekaiSandboxFactionAgencyPartyRole role = IsekaiSandboxFactionAgencyPartyRole::None;
	int memberCount = 0;
	float qualityMultiplier = 1.0f;
	float savedRouteProgress = 0.0f;
	bool rerouted = false;
};

struct IsekaiSandboxFactionAgencyWorldObservation {
	uint32_t generation = 0;
	float deltaSeconds = 0.0f;
	float convoyProgress = 0.0f;
	float inspectorsProgress = 0.0f;
	bool convoyPresent = false;
	bool inspectorsPresent = false;
	bool raidersPresent = false;
	bool playerNearConvoy = false;
	bool convoyReachedDestination = false;
	bool inspectorsContactedConvoy = false;
	bool raidersContactedConvoy = false;
};

struct IsekaiSandboxFactionAgencyActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool worldResolved = false;
	int goldDelta = 0;
	std::string feedbackText;
};

struct IsekaiSandboxFrontierStrongholdFeedback {
	std::string strongholdId;
	std::string displayName;
	std::string archetype;
	std::string regionName;
	bool scouted = false;
	bool liberated = false;
	bool counterattackActive = false;
	int control = 0;
	int assaultVictories = 0;
	int defenseVictories = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	IsekaiSandboxStrongholdFacility facility = IsekaiSandboxStrongholdFacility::None;
	int facilityLevel = 0;
	int garrison = 0;
	int supplies = 0;
	int prosperity = 0;
	int pendingRevenue = 0;
	int lifetimeRevenue = 0;
	int facilityBuildCost = 0;
	int facilityUpgradeCost = 0;
	int supplyCost = 0;
	int reinforcementCost = 0;
	bool canBuildFacility = false;
	bool canUpgradeFacility = false;
	bool canSendSupplies = false;
	bool canReinforceGarrison = false;
	bool canCollectRevenue = false;
	std::string stateLabel;
	std::string facilityLabel;
	std::string domainLine;
	std::string effectLine;
	std::string resourceLine;
	std::string lairLine;
	std::string objectiveText;
};

struct IsekaiSandboxStrongholdActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	int suppliesDelta = 0;
	int garrisonDelta = 0;
	int revenueCollected = 0;
	std::string strongholdId;
	std::string feedbackText;
};

struct IsekaiSandboxFrontierCounterattackRequest {
	bool valid = false;
	std::string strongholdId;
	uint32_t generation = 0;
	int defenderStrength = 0;
};

enum class IsekaiSandboxCrimsonMoonAction {
	AcceptEmergencyQuest,
	FundScouts,
	SupplyDefense,
	ClaimVictory
};

struct IsekaiSandboxCrimsonMoonFeedback {
	bool visible = false;
	bool canAccept = false;
	bool active = false;
	bool victoryReady = false;
	bool completed = false;
	bool failed = false;
	bool scoutsFunded = false;
	bool defenseSupplied = false;
	uint32_t cycle = 0;
	uint32_t wave = 0;
	uint32_t maxWaves = 3;
	uint32_t activeHostCount = 0;
	uint32_t defeatedHostCount = 0;
	uint32_t breachedHostCount = 0;
	uint32_t playerVictoryCount = 0;
	int defenseIntegrity = 100;
	int scoutGoldCost = 18;
	int supplyGoldCost = 24;
	int rewardGold = 120;
	int rewardReputation = 12;
	std::string status;
	std::string objectiveText;
	std::string progressLine;
	std::string preparationLine;
	std::string feedbackText;
};

struct IsekaiSandboxCrimsonMoonActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	std::string feedbackText;
};

struct IsekaiSandboxCrimsonMoonSpawnRequest {
	bool valid = false;
	uint32_t cycle = 0;
	uint32_t wave = 0;
	uint32_t hostCount = 0;
	bool bossWave = false;
	bool scoutsFunded = false;
};

struct IsekaiSandboxTownStateFeedback {
	bool visible = false;
	bool hudReady = false;
	bool questCompleted = false;
	bool economyChanged = false;
	std::string townId;
	std::string townName;
	std::string statusLine;
	std::string herbStockLine;
	std::string pressureLine;
	std::string rewardImpactLine;
	std::string claimBoundary;
	int baseHerbStock = 0;
	int runtimeHerbStock = 0;
	int deliveredHerbStockDelta = 0;
	int rewardGold = 0;
	int reputationDelta = 0;
	float baseGatheringPressure = 0.0f;
	float runtimeGatheringPressure = 0.0f;
	float questPressureDelta = 0.0f;
	float baseMonsterHuntPressure = 0.0f;
	float runtimeMonsterHuntPressure = 0.0f;
	float monsterPressureDelta = 0.0f;
};

struct IsekaiSandboxInventoryFeedback {
	bool visible = false;
	bool companionJoined = false;
	bool companionCombatAssistReady = false;
	int gold = 0;
	int reputation = 0;
	int playerHerbs = 0;
	int requiredHerbs = 0;
	int relicShardCount = 0;
	int slimeGelCount = 0;
	int banditTokenCount = 0;
	int monsterMaterialCount = 0;
	int herbStock = 0;
	float gatheringPressure = 0.0f;
	float monsterHuntPressure = 0.0f;
	float totalWeightKg = 0.0f;
	float carryCapacityKg = 18.0f;
	float companionWeightKg = 0.0f;
	float companionCarryCapacityKg = 8.0f;
	bool overCapacity = false;
	int layeredProtectionPercent = 0;
	std::string title;
	std::string goldLine;
	std::string reputationLine;
	std::string herbLine;
	std::string relicLine;
	std::string materialLine;
	std::string trophyLine;
	std::string mainlineLine;
	std::string herbQuestLine;
	std::string oldRuinsLine;
	std::string huntQuestLine;
	std::string companionLine;
	std::string expeditionLine;
	std::string provisionLine;
	std::string industryLine;
	std::string ecologyLine;
	std::string townStateLine;
	std::string pressureLine;
	std::string lastRewardLine;
	std::string hintLine;
	std::string claimBoundary;
	struct Item {
		std::string itemId;
		std::string name;
		std::string category;
		std::string description;
		std::string source;
		std::string equipSlot;
		std::string iconKind;
		std::string quality;
		int count = 0;
		int value = 0;
		int conditionPercent = 100;
		int power = 0;
		int protection = 0;
		int layeredProtectionPercent = 0;
		int utility = 0;
		float weightKg = 0.0f;
		uint32_t equipmentMask = 0;
		bool canEquip = false;
		bool canUse = false;
		bool equipped = false;
		bool stowed = false;
		bool carriedByCompanion = false;
		bool canTransfer = false;
		std::string useLabel;
		std::string ownerLabel;
		std::string transferLabel;
		std::string transferDisabledFeedback;
		std::string disabledFeedback;
	};
	std::vector<Item> items;
};

struct IsekaiSandboxInventoryActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	uint32_t equipmentMask = 0;
	std::string equippedItemId;
	std::string feedbackText;
};

enum class IsekaiSandboxCompanionRecruitmentOffer : uint8_t {
	CoinRetainer,
	SoothingTonic,
	FirstShare
};

enum class IsekaiSandboxPellaPartnershipContract : uint8_t {
	None,
	PaidFieldRetainer,
	RelicResearchSample,
	PublicationShare
};

enum class IsekaiSandboxCompanionExpeditionPlan : uint8_t {
	ScoutLead,
	WardShortcut,
	SharedTonic
};

enum class IsekaiSandboxCompanionFieldRole : uint8_t {
	None,
	Roadguard,
	Trailstriker,
	FieldMedic
};

enum class IsekaiSandboxCompanionTravelMode : uint8_t {
	Reserve = 0,
	DefensiveFollow,
	FullAssist
};

enum class IsekaiSandboxNiaRosterOutcome : uint8_t {
	None,
	NiaKeeps,
	GuildArchives,
	FamiliesNotified
};

// AI_NAV_GREENFALL_RIVER_FISHING_R21
// A physical, repeatable riverbank verb.  Bait is committed before a three-pull
// line-control challenge, and a landed fish must be assigned one real outcome.
enum class IsekaiSandboxFishingCatch : uint8_t {
	None,
	MoonleafTrout,
	GlassbackCarp,
	TollkeeperEel
};

enum class IsekaiSandboxFishingPhase : uint8_t {
	Idle,
	Hooked,
	Landed,
	LineBroken
};

enum class IsekaiSandboxFishingSignal : uint8_t {
	None,
	BubbleRing,
	FloatDart,
	LineTremble
};

enum class IsekaiSandboxFishingResponse : uint8_t {
	None,
	Slack,
	Hold,
	Reel
};

enum class IsekaiSandboxFishingResolution : uint8_t {
	Pack,
	Release,
	Share
};

// AI_NAV_MOONLEAF_MANUAL_ALCHEMY_R22
// Deepens the existing Greenfall apothecary instead of adding another quest
// marker. The player reads a physical signal at three workshop stations and
// accepts a quality outcome that remains useful even after mistakes.
enum class IsekaiSandboxManualAlchemyStage : uint8_t {
	Idle,
	Grind,
	Heat,
	Clarify
};

enum class IsekaiSandboxManualAlchemyQuality : uint8_t {
	None,
	Murky,
	Standard,
	Clear
};

// AI_NAV_ADVENTURER_LICENSE_R9
// A first field license is earned through world actions and certified by the
// Greenfall receptionist. It is not a menu-only class preset.
enum class IsekaiSandboxAdventurerLicensePath : uint8_t {
	None,
	Vanguard,
	Surveyor,
	Quartermaster
};

struct IsekaiSandboxAdventurerLicenseRouteFeedback {
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	std::string pathId;
	std::string name;
	std::string badgeItemId;
	std::string iconKind;
	std::string fieldObjective;
	std::string riskLine;
	std::string benefitLine;
	std::string progressLine;
	std::string disabledFeedback;
	int progress = 0;
	int required = 1;
	bool recommended = false;
	bool registered = false;
	bool readyToCertify = false;
	bool certified = false;
	bool canRegister = false;
};

struct IsekaiSandboxAdventurerLicenseFeedback {
	bool visible = false;
	bool originConfirmed = false;
	bool companionJoined = false;
	bool eligible = false;
	bool hasRegistration = false;
	bool certified = false;
	int playerLevel = 1;
	IsekaiSandboxAdventurerLicensePath registeredPath = IsekaiSandboxAdventurerLicensePath::None;
	IsekaiSandboxAdventurerLicensePath certifiedPath = IsekaiSandboxAdventurerLicensePath::None;
	std::string status;
	std::string recommendationLine;
	std::string recommendationJoke;
	std::string objectiveLine;
	std::string lastFeedback;
	float maxHealthBonus = 0.0f;
	float maxStaminaBonus = 0.0f;
	float carryCapacityBonusKg = 0.0f;
	int campMealRecoveryBonus = 0;
	std::array<IsekaiSandboxAdventurerLicenseRouteFeedback, 3> routes = {};
};

struct IsekaiSandboxAdventurerLicenseActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool certifiedNow = false;
	bool playerLevelUp = false;
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	std::string pathId;
	std::string badgeItemId;
	std::string feedbackText;
	float maxHealthDelta = 0.0f;
	float maxStaminaDelta = 0.0f;
	IsekaiSandboxAdventurerLicenseFeedback license;
};

// AI_NAV_GUILD_FIELD_DISPATCH_R10
// The first licensed commission consumes the R9 credential in a real local-scene
// rescue. Evidence comes from combat, separated landmarks, or camp cooking before
// the player can aid the named courier and report to the receptionist.
enum class IsekaiSandboxGuildFieldDispatchAction : uint8_t {
	Accept,
	Withdraw,
	Report
};

struct IsekaiSandboxGuildFieldDispatchRouteFeedback {
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	std::string pathId;
	std::string name;
	std::string badgeItemId;
	std::string iconKind;
	std::string professionAction;
	std::string preparationLine;
	std::string riskLine;
	std::string consequenceLine;
	bool licensed = false;
};

struct IsekaiSandboxGuildFieldDispatchFeedback {
	bool visible = false;
	bool available = false;
	bool accepted = false;
	bool evidenceReady = false;
	bool courierAided = false;
	bool readyToReport = false;
	bool completed = false;
	bool canAccept = false;
	bool canWithdraw = false;
	bool canReport = false;
	IsekaiSandboxAdventurerLicensePath licensedPath = IsekaiSandboxAdventurerLicensePath::None;
	std::string contractId;
	std::string contractName;
	std::string courierName;
	std::string status;
	std::string objectiveLine;
	std::string evidenceLine;
	std::string nextAction;
	std::string rewardLine;
	std::string lastFeedback;
	std::string outcomeLine;
	std::string recordItemId;
	int progress = 0;
	int required = 1;
	int rewardGold = 18;
	int rewardReputation = 2;
	std::array<IsekaiSandboxGuildFieldDispatchRouteFeedback, 3> routes = {};
};

struct IsekaiSandboxGuildFieldDispatchActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool completedNow = false;
	bool playerLevelUp = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	int standingDelta = 0;
	int bondDelta = 0;
	std::string feedbackText;
	std::string recordItemId;
	IsekaiSandboxGuildFieldDispatchFeedback dispatch;
};

// AI_NAV_PROFESSION_TECHNIQUE_R11
// A completed licensed dispatch unlocks one context-sensitive field verb.  The
// Scene owns short-lived pose/cooldown timing, while this runtime remains the
// authority for the credential, material cost and meaningful growth reward.
enum class IsekaiSandboxProfessionRefinement : uint8_t {
	None,
	Deliberate,
	Swift
};

struct IsekaiSandboxProfessionTechniqueFeedback {
	bool visible = false;
	bool unlocked = false;
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	std::string techniqueId;
	std::string name;
	std::string iconKind;
	std::string fantasyLine;
	std::string conditionLine;
	std::string costLine;
	std::string successLine;
	std::string lockedReason;
	float staminaCost = 0.0f;
	float activeSeconds = 0.0f;
	float cooldownSeconds = 0.0f;
	float staminaRefund = 0.0f;
	float minTargetDistanceMeters = 3.0f;
	float maxTargetDistanceMeters = 45.0f;
	int herbCost = 0;
	int playerHeal = 0;
	int companionHeal = 0;
	IsekaiSandboxProfessionRefinement refinement = IsekaiSandboxProfessionRefinement::None;
	bool requiresOffHandGuard = false;
	bool offHandGuardEquipped = false;
};

struct IsekaiSandboxProfessionTechniqueResourceResult {
	bool succeeded = false;
	int herbDelta = 0;
	int herbsRemaining = 0;
	std::string feedbackText;
};

struct IsekaiSandboxProfessionTechniqueGrowthResult {
	bool succeeded = false;
	bool playerLevelUp = false;
	int experienceDelta = 0;
	int meaningfulUseCount = 0;
	int requiredMeaningfulUses = 2;
	bool refinementUnlockedNow = false;
	std::string feedbackText;
};

// AI_NAV_PROFESSION_REFINEMENT_R12
// Meaningful field use unlocks a mutually exclusive refinement.  Selection is
// exposed only through the physical Greenfall guild receptionist; the field
// continues to consume the single ProfessionTechnique input.
struct IsekaiSandboxProfessionRefinementOptionFeedback {
	IsekaiSandboxProfessionRefinement refinement = IsekaiSandboxProfessionRefinement::None;
	std::string techniqueId;
	std::string name;
	std::string iconKind;
	std::string fantasyLine;
	std::string conditionLine;
	std::string costLine;
	std::string consequenceLine;
	bool selected = false;
	bool canSelect = false;
	std::string disabledFeedback;
};

struct IsekaiSandboxProfessionRefinementFeedback {
	bool visible = false;
	bool unlocked = false;
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	IsekaiSandboxProfessionRefinement selectedRefinement = IsekaiSandboxProfessionRefinement::None;
	int meaningfulUseCount = 0;
	int requiredMeaningfulUses = 2;
	int recutCount = 0;
	bool loanGuardIssued = false;
	bool loanGuardOwned = false;
	bool loanGuardEquipped = false;
	std::string title;
	std::string practiceLine;
	std::string currentLoadoutLine;
	std::string nextFieldLine;
	std::string feedbackText;
	std::array<IsekaiSandboxProfessionRefinementOptionFeedback, 2> options = {};
};

struct IsekaiSandboxProfessionRefinementActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool loanGuardIssuedNow = false;
	std::string feedbackText;
	IsekaiSandboxProfessionRefinementFeedback refinement;
};

// AI_NAV_SILVER_COMMISSION_R13
// A repeatable silver-rank request freezes one explainable Greenfall world
// pressure at acceptance.  The player's current engraving changes the field
// tempo, while authoritative technique success and a real site interaction
// are both required before reception can file the result.
enum class IsekaiSandboxSilverCommissionCase : uint8_t {
	None,
	RoadThreat,
	SupplyShortage,
	RuinsPressure
};

enum class IsekaiSandboxSilverCommissionAction : uint8_t {
	Accept,
	Withdraw,
	Report
};

struct IsekaiSandboxSilverCommissionFeedback {
	bool visible = false;
	bool unlocked = false;
	bool active = false;
	bool readyToReport = false;
	bool canAccept = false;
	bool canWithdraw = false;
	bool canReport = false;
	bool techniqueVerified = false;
	bool siteConfirmed = false;
	IsekaiSandboxSilverCommissionCase caseKind = IsekaiSandboxSilverCommissionCase::None;
	IsekaiSandboxAdventurerLicensePath path = IsekaiSandboxAdventurerLicensePath::None;
	IsekaiSandboxProfessionRefinement refinement = IsekaiSandboxProfessionRefinement::None;
	int generation = 0;
	int completedCount = 0;
	int failedCount = 0;
	int secondsRemaining = 0;
	int rewardGold = 0;
	int rewardReputation = 0;
	float sourceSupply = 0.0f;
	float sourceSecurity = 0.0f;
	float sourceQuestPressure = 0.0f;
	int sourceRouteRiskPercent = 0;
	std::string contractId;
	std::string title;
	std::string caseName;
	std::string iconKind;
	std::string sourceName;
	std::string sourceLine;
	std::string whyNowLine;
	std::string worldStateLine;
	std::string targetLayer;
	std::string targetLabelNeedle;
	std::string locationLine;
	std::string professionLine;
	std::string techniqueProgressLine;
	std::string siteProgressLine;
	std::string timeLine;
	std::string failureLine;
	std::string rewardLine;
	std::string consequenceLine;
	std::string status;
	std::string objectiveLine;
	std::string nextAction;
	std::string lastFeedback;
	std::string lastOutcome;
};

struct IsekaiSandboxSilverCommissionActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool completedNow = false;
	int goldDelta = 0;
	int reputationDelta = 0;
	int standingDelta = 0;
	int bondDelta = 0;
	std::string feedbackText;
	IsekaiSandboxSilverCommissionFeedback commission;
};

struct IsekaiSandboxNamedCompanionFeedback {
	bool visible = false;
	bool joined = false;
	bool partyFull = false;
	bool followsPlayer = false;
	bool combatAssistReady = false;
	IsekaiSandboxCompanionTravelMode travelMode =
		IsekaiSandboxCompanionTravelMode::Reserve;
	std::string companionId;
	std::string name;
	std::string species;
	std::string roleName;
	std::string skillLine;
	std::string equipmentLine;
	std::string conditionLine;
	std::string moraleLine;
	std::string sourceLine;
	std::string goalLine;
	std::string recruitmentRoute;
	int level = 1;
	int bond = 0;
	int partyMembers = 1;
	int partyCapacity = 2;
	int coinRetainerCost = 4;
	int playerGold = 0;
	int soothingTonicCost = 1;
	int soothingTonicOwned = 0;
	int firstShareOutstandingGold = 0;
	int coinAcceptanceChancePercent = 0;
	int tonicAcceptanceChancePercent = 0;
	int firstShareAcceptanceChancePercent = 0;
	float health = 0.0f;
	float maxHealth = 0.0f;
	bool demonstrationAcceptanceGuaranteed = false;
	bool canPayCoinRetainer = false;
	bool canOfferTonic = false;
	bool canPromiseFirstShare = false;
	std::string coinDisabledFeedback;
	std::string tonicDisabledFeedback;
	std::string firstShareDisabledFeedback;
};

struct IsekaiSandboxCompanionTravelModeActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	IsekaiSandboxCompanionTravelMode travelMode =
		IsekaiSandboxCompanionTravelMode::Reserve;
	std::string feedbackText;
	IsekaiSandboxNamedCompanionFeedback companion;
};

struct IsekaiSandboxCompanionRecruitmentActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	std::string companionId;
	std::string companionName;
	std::string recruitmentRoute;
	int goldDelta = 0;
	int soothingTonicDelta = 0;
	int firstShareOutstandingGold = 0;
	int bond = 0;
	int acceptanceChancePercent = 0;
	int acceptanceRollPercent = 0;
	bool demonstrationGuaranteeApplied = false;
	std::string feedbackText;
};

struct IsekaiSandboxPellaPartnershipFeedback {
	bool visible = false;
	bool eligible = false;
	bool joined = false;
	bool activeInOldRuins = false;
	IsekaiSandboxPellaPartnershipContract contract =
		IsekaiSandboxPellaPartnershipContract::None;
	IsekaiSandboxNamedCompanionFeedback companion;
	int playerGold = 0;
	int relicShardCount = 0;
	int publicationShareOutstandingGold = 0;
	int assistCount = 0;
	float assistDamage = 0.0f;
	float assistCooldownSeconds = 0.0f;
	float damageContributed = 0.0f;
	bool canPayRetainer = false;
	bool canOfferRelicSample = false;
	bool canPromisePublicationShare = false;
	std::string paidDisabledFeedback;
	std::string relicDisabledFeedback;
	std::string shareDisabledFeedback;
	std::string statusLine;
	std::string consequenceLine;
	std::string lastFeedback;
};

struct IsekaiSandboxPellaPartnershipActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	IsekaiSandboxPellaPartnershipContract contract =
		IsekaiSandboxPellaPartnershipContract::None;
	int goldDelta = 0;
	int relicShardDelta = 0;
	int bond = 0;
	int publicationShareOutstandingGold = 0;
	std::string feedbackText;
	IsekaiSandboxPellaPartnershipFeedback partnership;
};

struct IsekaiSandboxCompanionExpeditionFeedback {
	bool visible = false;
	bool joined = false;
	bool active = false;
	bool completed = false;
	bool partialResult = false;
	bool threatDefeated = false;
	bool rewardOwned = false;
	IsekaiSandboxCompanionExpeditionPlan plan = IsekaiSandboxCompanionExpeditionPlan::ScoutLead;
	std::string planId;
	std::string status;
	std::string objectiveLine;
	std::string progressLine;
	std::string threatLine;
	std::string consequenceLine;
	std::string lastFeedback;
	int surveyedLandmarks = 0;
	int requiredLandmarks = 3;
	int attemptCount = 0;
	int partialCount = 0;
	int playerWardKits = 0;
	int companionWardKits = 0;
	int playerSoothingTonics = 0;
	int companionSoothingTonics = 0;
	int bond = 0;
	bool requiresThreatClear = true;
	bool canStartScoutLead = false;
	bool canStartWardShortcut = false;
	bool canStartSharedTonic = false;
	std::string scoutDisabledFeedback;
	std::string wardDisabledFeedback;
	std::string tonicDisabledFeedback;
};

struct IsekaiSandboxCompanionExpeditionActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool playerLevelUp = false;
	std::string planId;
	std::string consumedItemId;
	std::string feedbackText;
	IsekaiSandboxCompanionExpeditionFeedback expedition;
};

struct IsekaiSandboxCompanionFieldRoleCardFeedback {
	IsekaiSandboxCompanionFieldRole role = IsekaiSandboxCompanionFieldRole::None;
	std::string roleId;
	std::string name;
	std::string iconItemId;
	std::string trainingCostLine;
	std::string proofLine;
	std::string fieldBehaviorLine;
	std::string riskLine;
	bool canChoose = false;
	std::string disabledFeedback;
};

struct IsekaiSandboxCompanionFieldAccordFeedback {
	bool visible = false;
	bool eligible = false;
	bool active = false;
	bool readyToCertify = false;
	bool certified = false;
	bool failed = false;
	IsekaiSandboxCompanionFieldRole role = IsekaiSandboxCompanionFieldRole::None;
	std::string roleId;
	std::string roleName;
	std::string status;
	std::string objectiveLine;
	std::string progressLine;
	std::string persistentEffectLine;
	std::string lastOutcome;
	std::string lastFeedback;
	int proofCount = 0;
	int proofRequired = 0;
	int attemptCount = 0;
	int failedCount = 0;
	int bond = 0;
	int partyWardKits = 0;
	int partySoothingTonics = 0;
	int partyWildHerbs = 0;
	std::vector<IsekaiSandboxCompanionFieldRoleCardFeedback> roles;
};

struct IsekaiSandboxCompanionFieldAccordActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool playerLevelUp = false;
	int healAmount = 0;
	std::string consumedItemId;
	std::string feedbackText;
	IsekaiSandboxCompanionFieldAccordFeedback accord;
};

struct IsekaiSandboxCompanionFieldCombatProfile {
	bool enabled = false;
	bool trialActive = false;
	bool certified = false;
	IsekaiSandboxCompanionFieldRole role = IsekaiSandboxCompanionFieldRole::None;
	uint32_t equipmentMask = 0x3u;
	float maxHealth = 80.0f;
	float aggroRange = 18.0f;
	float attackRange = 1.35f;
	float assistStopRange = 1.05f;
	float followMaxDistance = 3.20f;
	float followStopDistance = 1.65f;
	float moveSpeedCombat = 2.15f;
	float moveSpeedFollow = 2.45f;
	float attackDamage = 8.0f;
	float attackCooldown = 1.05f;
	float medicTriggerHealthRatio = 0.0f;
	float medicHealAmount = 0.0f;
	float medicCooldown = 0.0f;
};

struct IsekaiSandboxNiaRosterFeedback {
	bool visible = false;
	bool eligible = false;
	bool canStart = false;
	bool active = false;
	bool thiefDefeated = false;
	bool recovered = false;
	bool completed = false;
	bool itemHeldByPlayer = false;
	bool itemHeldByNia = false;
	IsekaiSandboxNiaRosterOutcome outcome = IsekaiSandboxNiaRosterOutcome::None;
	std::string outcomeId;
	std::string status;
	std::string title;
	std::string objectiveLine;
	std::string progressLine;
	std::string consequenceLine;
	std::string lastFeedback;
	std::string itemId;
	int bond = 0;
	int recruitmentCreditGold = 0;
	int greenfallWatchStanding = 0;
};

struct IsekaiSandboxNiaRosterActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool playerLevelUp = false;
	std::string feedbackText;
	IsekaiSandboxNiaRosterFeedback roster;
};

struct IsekaiSandboxFishingBaitFeedback {
	std::string baitId;
	std::string baitName;
	std::string itemId;
	std::string fishItemId;
	std::string fishName;
	std::string iconKind;
	std::string difficultyLine;
	std::string riskLine;
	std::string outcomeLine;
	std::string disabledFeedback;
	int owned = 0;
	int responseWindowTenths = 0;
	int marketValue = 0;
	bool canCast = false;
};

struct IsekaiSandboxFishingFeedback {
	bool visible = false;
	bool eligible = false;
	bool companionPresent = false;
	bool canShare = false;
	IsekaiSandboxFishingPhase phase = IsekaiSandboxFishingPhase::Idle;
	IsekaiSandboxFishingCatch catchKind = IsekaiSandboxFishingCatch::None;
	IsekaiSandboxFishingSignal signal = IsekaiSandboxFishingSignal::None;
	IsekaiSandboxFishingResponse expectedResponse = IsekaiSandboxFishingResponse::None;
	std::string status;
	std::string title;
	std::string fishItemId;
	std::string fishName;
	std::string fishIconKind;
	std::string signalLine;
	std::string objectiveLine;
	std::string lastFeedback;
	std::string lastBaitId;
	int pullIndex = 0;
	int successfulPulls = 0;
	int lineStrain = 0;
	int responseTenthsRemaining = 0;
	int attempts = 0;
	int catches = 0;
	int failures = 0;
	int riverStewardship = 0;
	int companionBond = 0;
	uint8_t caughtMask = 0;
	uint8_t releasedMask = 0;
	uint8_t sharedMask = 0;
	std::array<int, 3> packedCounts = {};
	std::vector<IsekaiSandboxFishingBaitFeedback> baits;
};

struct IsekaiSandboxFishingActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool caughtNow = false;
	bool lineBrokenNow = false;
	bool playerLevelUp = false;
	bool restorePlayer = false;
	bool restoreCompanion = false;
	int bondDelta = 0;
	int stewardshipDelta = 0;
	std::string itemId;
	std::string feedbackText;
	IsekaiSandboxFishingFeedback fishing;
};

struct IsekaiSandboxCraftingIngredientFeedback {
	std::string itemId;
	std::string name;
	std::string source;
	int owned = 0;
	int required = 0;
	bool sufficient = false;
};

struct IsekaiSandboxCraftingRecipeFeedback {
	std::string recipeId;
	std::string outputItemId;
	std::string name;
	std::string discipline;
	std::string summary;
	std::string quality;
	std::string effect;
	std::string sideEffect;
	std::string iconKind;
	std::vector<IsekaiSandboxCraftingIngredientFeedback> ingredients;
	int outputOwned = 0;
	bool canCraft = false;
	std::string disabledFeedback;
};

struct IsekaiSandboxManualAlchemyOptionFeedback {
	std::string actionId;
	std::string name;
	std::string description;
	std::string iconKind;
	bool enabled = false;
};

struct IsekaiSandboxCraftingFeedback {
	bool visible = false;
	bool immediateUseFacility = false;
	bool companionPresent = false;
	bool manualAlchemyFacility = false;
	bool manualAlchemyActive = false;
	bool manualAlchemyEligible = false;
	bool manualAtCorrectStation = false;
	bool manualCanBegin = false;
	bool manualRankCorrectionAvailable = false;
	bool manualFirstClearRecognitionGranted = false;
	std::string facilityId;
	std::string facilityName;
	std::string stageLine;
	std::string lastResultLine;
	std::string manualStationId;
	std::string manualRequiredStationId;
	std::string manualSignalId;
	std::string manualSignalTitle;
	std::string manualSignalDescription;
	std::string manualDisabledFeedback;
	int companionBond = 0;
	int manualStageIndex = 0;
	int manualCorrectSteps = 0;
	int manualMistakes = 0;
	int manualAlchemyRank = 1;
	int manualBatchGeneration = 0;
	int manualClearOwned = 0;
	int manualMurkyOwned = 0;
	int manualSecondsRemaining = 0;
	std::vector<IsekaiSandboxManualAlchemyOptionFeedback> manualOptions;
	std::vector<IsekaiSandboxCraftingRecipeFeedback> recipes;
};

struct IsekaiSandboxCraftingActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool playerLevelUp = false;
	std::string recipeId;
	std::string outputItemId;
	int outputCount = 0;
	float playerHealthDelta = 0.0f;
	float playerStaminaDelta = 0.0f;
	float companionHealthDelta = 0.0f;
	int bondDelta = 0;
	bool immediateUse = false;
	std::string feedbackText;
};

struct IsekaiSandboxManualAlchemyActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool completed = false;
	bool timedOut = false;
	bool playerLevelUp = false;
	IsekaiSandboxManualAlchemyQuality quality = IsekaiSandboxManualAlchemyQuality::None;
	std::string outputItemId;
	std::string feedbackText;
	IsekaiSandboxCraftingFeedback crafting;
};

struct IsekaiSandboxIronfordCantOptionFeedback {
	std::string meaningId;
	std::string name;
	std::string description;
	std::string iconKind;
	bool enabled = false;
};

struct IsekaiSandboxIronfordCantEvidenceFeedback {
	std::string contextId;
	std::string markName;
	std::string observation;
	std::string iconKind;
	bool observed = false;
};

struct IsekaiSandboxIronfordCantFeedback {
	bool visible = false;
	bool eligible = false;
	bool completed = false;
	bool licensed = false;
	bool canCorrect = false;
	uint8_t evidenceMask = 0;
	int evidenceCount = 0;
	int currentStep = 0;
	int mistakes = 0;
	int correctionCost = 0;
	int playerGold = 0;
	int forgeStanding = 0;
	float carryCapacityBonusKg = 0.0f;
	IsekaiSandboxIronfordCantOutcome outcome = IsekaiSandboxIronfordCantOutcome::None;
	std::string status;
	std::string title;
	std::string currentMarkName;
	std::string currentContext;
	std::string instruction;
	std::string consequenceLine;
	std::string lastFeedback;
	std::string credentialItemId;
	std::array<IsekaiSandboxIronfordCantEvidenceFeedback, 3> evidence = {};
	std::array<IsekaiSandboxIronfordCantOptionFeedback, 3> options = {};
};

struct IsekaiSandboxIronfordCantActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool completed = false;
	bool corrected = false;
	std::string itemId;
	std::string feedbackText;
	IsekaiSandboxIronfordCantFeedback cant;
};

struct IsekaiSandboxResonantMiningNodeFeedback {
	std::string nodeId;
	std::string name;
	std::string trait;
	std::string iconKind;
	bool mined = false;
};

struct IsekaiSandboxResonantMiningOptionFeedback {
	std::string actionId;
	std::string name;
	std::string description;
	std::string iconKind;
	bool enabled = false;
	int oreDelta = 0;
	int instabilityDelta = 0;
	int materialCost = 0;
};

struct IsekaiSandboxResonantMiningFeedback {
	bool visible = false;
	bool eligible = false;
	bool active = false;
	bool closed = false;
	bool collapsed = false;
	bool atForge = false;
	bool canWithdraw = false;
	bool canForge = false;
	uint8_t minedMask = 0;
	int minedCount = 0;
	int currentNode = 0;
	int instability = 0;
	int collapseThreshold = 5;
	int looseOre = 0;
	int bankedOre = 0;
	int monsterMaterials = 0;
	int attempts = 0;
	int collapseCount = 0;
	IsekaiSandboxResonantMiningGear gear = IsekaiSandboxResonantMiningGear::None;
	std::string status;
	std::string instruction;
	std::string consequenceLine;
	std::string lastFeedback;
	std::array<IsekaiSandboxResonantMiningNodeFeedback, 3> nodes = {};
	std::array<IsekaiSandboxResonantMiningOptionFeedback, 4> options = {};
};

struct IsekaiSandboxResonantMiningActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool collapsed = false;
	bool withdrawn = false;
	bool forged = false;
	float healthDelta = 0.0f;
	float staminaDelta = 0.0f;
	std::string itemId;
	std::string feedbackText;
	IsekaiSandboxResonantMiningFeedback mining;
};

struct IsekaiSandboxMoonhornStationFeedback {
	std::string stationId;
	std::string name;
	std::string cue;
	std::string iconKind;
	bool completed = false;
	bool current = false;
};

struct IsekaiSandboxMoonhornChoiceFeedback {
	std::string actionId;
	std::string name;
	std::string description;
	std::string iconKind;
	bool enabled = false;
	int harmonyDelta = 0;
	int stressDelta = 0;
	int scoutDelta = 0;
	int packDelta = 0;
	int wardenDelta = 0;
};

struct IsekaiSandboxMoonhornRoleFeedback {
	IsekaiSandboxMoonhornRole role = IsekaiSandboxMoonhornRole::None;
	std::string roleId;
	std::string name;
	std::string effect;
	std::string iconKind;
	bool enabled = false;
	int affinity = 0;
};

struct IsekaiSandboxMoonhornAccordFeedback {
	bool visible = false;
	bool eligible = false;
	bool active = false;
	bool readyToBond = false;
	bool completed = false;
	bool familiarAdvantage = false;
	uint8_t stationMask = 0;
	int completedStations = 0;
	int currentStation = 0;
	int harmony = 0;
	int stress = 0;
	int stressThreshold = 5;
	int scoutAffinity = 0;
	int packAffinity = 0;
	int wardenAffinity = 0;
	int herbCost = 1;
	int monsterMaterialCost = 1;
	int playerHerbs = 0;
	int playerMonsterMaterials = 0;
	int attempts = 0;
	int failureCount = 0;
	IsekaiSandboxMoonhornRole role = IsekaiSandboxMoonhornRole::None;
	std::string currentStationId;
	std::string status;
	std::string instruction;
	std::string consequenceLine;
	std::string lastFeedback;
	std::array<IsekaiSandboxMoonhornStationFeedback, 3> stations = {};
	std::array<IsekaiSandboxMoonhornChoiceFeedback, 3> choices = {};
	std::array<IsekaiSandboxMoonhornRoleFeedback, 3> roles = {};
};

struct IsekaiSandboxMoonhornAccordActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	bool started = false;
	bool failed = false;
	bool withdrawn = false;
	bool bonded = false;
	std::string feedbackText;
	IsekaiSandboxMoonhornAccordFeedback accord;
};

struct IsekaiSandboxConsumableActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	std::string itemId;
	float healthDelta = 0.0f;
	float staminaDelta = 0.0f;
	float invulnerabilitySeconds = 0.0f;
	std::string feedbackText;
};

struct IsekaiSandboxPlayerGrowthFeedback {
	struct Skill {
		IsekaiSandboxPlayerSkillDomain domain = IsekaiSandboxPlayerSkillDomain::Melee;
		std::string stableId;
		std::string name;
		std::string description;
		std::string iconKind;
		int practice = 0;
		int rank = 1;
		int rankProgress = 0;
		int meaningfulActions = 0;
	};
	bool visible = false;
	int level = 1;
	int totalExperience = 0;
	int currentLevelStartExperience = 0;
	int nextLevelExperience = 20;
	int unspentMilestoneChoices = 0;
	IsekaiSandboxPlayerMilestonePerk selectedPerk = IsekaiSandboxPlayerMilestonePerk::None;
	std::string originId;
	std::string originFocusId;
	std::string lastGrowthSource;
	float carryCapacityKg = 18.0f;
	int marketBuyAdjustment = 0;
	int marketSellAdjustment = 0;
	std::vector<Skill> skills;
};

struct IsekaiSandboxPlayerGrowthActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	IsekaiSandboxPlayerMilestonePerk selectedPerk = IsekaiSandboxPlayerMilestonePerk::None;
	std::string feedbackText;
};

struct IsekaiSandboxMarketOfferFeedback {
	std::string offerId;
	std::string itemId;
	std::string itemName;
	std::string description;
	std::string sourceLine;
	std::string originSettlementName;
	std::string iconKind;
	int unitPrice = 0;
	int playerCount = 0;
	int merchantStock = 0;
	bool playerBuys = false;
	bool canTrade = false;
	std::string disabledFeedback;
};

struct IsekaiSandboxMarketActorFeedback {
	std::string name;
	std::string activity;
	std::string stockItemName;
	int stock = 0;
	int gold = 0;
};

struct IsekaiSandboxMarketFeedback {
	bool visible = false;
	std::string marketId;
	std::string merchantName;
	std::string settlementName;
	std::string marketStateLine;
	std::string productionLine;
	uint64_t arrivedCargoUnits = 0;
	int playerGold = 0;
	int merchantGold = 0;
	int tradeStanding = 0;
	bool hasLocalStanding = false;
	bool tradingDiscountActive = false;
	std::string recentTradeLine;
	std::vector<IsekaiSandboxMarketActorFeedback> economyActors;
	int merchantHerbStock = 0;
	int gatheringPressurePercent = 0;
	std::vector<IsekaiSandboxMarketOfferFeedback> offers;
};

struct IsekaiSandboxMarketActionResult {
	bool succeeded = false;
	bool stateChanged = false;
	int goldDelta = 0;
	std::string itemId;
	std::string feedbackText;
};

struct IsekaiSandboxLivingWorldFeedback {
	bool visible = false;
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
	std::string routeSafetyState;
	float roadThreatLevel = 0.0f;
	uint32_t activeThreatActorId = 0;
	uint32_t activeCampThreatPoiId = 0;
	uint32_t caravanWaitingCount = 0;
	uint32_t travelerFleeingCount = 0;
	uint32_t guardAlertCount = 0;
	uint32_t guardInvestigatingCount = 0;
	DirectX::XMFLOAT3 routeThreatPosition = { 0.0f, 0.0f, 0.0f };
	std::vector<WorldEventDebugEntry> recentEvents;
	std::vector<WorldFactDebugEntry> worldFacts;
	std::vector<LivingActorDebugEntry> actors;
	std::vector<ActivityZoneDebugEntry> zones;
	std::vector<LivingPoiDebugEntry> pois;
	std::vector<OverworldEventSummaryDebugEntry> summaries;
};

struct IsekaiSandboxLivingWorldReactionFeedback {
	bool visible = false;
	bool hudReady = false;
	std::string title;
	std::string summaryTitle;
	std::string summaryDescription;
	std::string factsLine;
	std::string reactionsLine;
	std::vector<std::string> npcReactionLines;
};

enum class IsekaiSandboxOverworldIntelType {
	HostileSighted,
	RouteDanger,
	RouteSafe,
	CampRumor,
	ResourceRumor,
	PoiRumor
};

enum class IsekaiSandboxOverworldIntelSource {
	GuardPatrol,
	AdventurerPatrol,
	MerchantCaravan,
	TravelerCaravan,
	Debug
};

enum class IsekaiSandboxOverworldIntelStatus {
	Active,
	Expired,
	Resolved
};

struct IsekaiSandboxOverworldIntelCreateDesc {
	IsekaiSandboxOverworldIntelType type = IsekaiSandboxOverworldIntelType::HostileSighted;
	IsekaiSandboxOverworldIntelSource source = IsekaiSandboxOverworldIntelSource::Debug;
	uint32_t sourceActorId = 0;
	uint32_t sourcePartyId = 0;
	uint32_t targetPartyId = 0;
	uint32_t targetPoiId = 0;
	std::string zoneId;
	DirectX::XMFLOAT3 approximatePosition = { 0.0f, 0.0f, 0.0f };
	float approximateRadius = 0.0f;
	std::string hostileType;
	int estimatedCount = 0;
	float lifetimeSeconds = 120.0f;
	float confidence = 0.0f;
	std::string displayText;
};

struct IsekaiSandboxRoamingIntelObservation {
	IsekaiSandboxOverworldIntelSource source = IsekaiSandboxOverworldIntelSource::Debug;
	uint32_t sourceActorId = 0;
	uint32_t sourcePartyId = 0;
	DirectX::XMFLOAT3 sourcePosition = { 0.0f, 0.0f, 0.0f };
	bool hostilePresent = false;
	uint32_t hostilePartyId = 0;
	std::string hostileType;
	int hostileCount = 0;
	DirectX::XMFLOAT3 hostilePosition = { 0.0f, 0.0f, 0.0f };
	std::string routeZoneId = "Road_Greenfall_To_Forest";
	bool recognizesPlayer = false;
	int relationshipTrust = 0;
};

enum class IsekaiSandboxRoamingIntelMessageKind {
	Unknown,
	HostileSighting,
	ConfirmedRouteDanger,
	RumoredRouteDanger,
	RouteQuieted,
	GoblinCampRumor,
	RecentRouteAttacks,
	RouteClear
};

struct IsekaiSandboxRoamingIntelResult {
	std::string feedbackText;
	IsekaiSandboxOverworldIntelCreateDesc intel;
	IsekaiSandboxRoamingIntelMessageKind messageKind = IsekaiSandboxRoamingIntelMessageKind::Unknown;
	std::string threatLabel;
	std::string directionLabel;
	bool recognizesPlayer = false;
	std::string relationshipTier;
};

struct IsekaiSandboxOverworldIntelRecord {
	uint32_t intelId = 0;
	IsekaiSandboxOverworldIntelType type = IsekaiSandboxOverworldIntelType::HostileSighted;
	IsekaiSandboxOverworldIntelSource source = IsekaiSandboxOverworldIntelSource::Debug;
	IsekaiSandboxOverworldIntelStatus status = IsekaiSandboxOverworldIntelStatus::Active;
	uint32_t sourceActorId = 0;
	uint32_t sourcePartyId = 0;
	uint32_t targetPartyId = 0;
	uint32_t targetPoiId = 0;
	std::string zoneId;
	DirectX::XMFLOAT3 approximatePosition = { 0.0f, 0.0f, 0.0f };
	float approximateRadius = 0.0f;
	std::string hostileType;
	int estimatedCount = 0;
	uint64_t createdFrameId = 0;
	double createdTime = 0.0;
	double lastUpdatedTime = 0.0;
	double expireTime = 0.0;
	double resolvedTime = 0.0;
	uint32_t observationCount = 1;
	float confidence = 0.0f;
	std::string displayText;
};

struct IsekaiSandboxOverworldIntelFeedback {
	bool visible = false;
	uint32_t activeIntelCount = 0;
	uint32_t expiredIntelCount = 0;
	uint32_t resolvedIntelCount = 0;
	uint32_t hostileIntelCount = 0;
	uint32_t routeIntelCount = 0;
	uint32_t campRumorIntelCount = 0;
	std::string lastIntelSource;
	std::string lastIntelText;
	std::string lastIntelStatusChange;
	std::vector<IsekaiSandboxOverworldIntelRecord> records;
};

enum class IsekaiSandboxTownRumorType {
	RoadDanger,
	RoadSafeAgain,
	GoblinCampActive,
	GoblinCampCleared,
	TravelerAttacked,
	MerchantDelayed,
	GuardReinforcement,
	ThreatResolved,
	OldRuinsDiscovered,
	RareResourceFound,
	PlayerReturnedInjured
};

enum class IsekaiSandboxTownRumorStatus {
	Active,
	Stale,
	Resolved,
	Expired
};

enum class IsekaiSandboxGreenfallTownMood {
	Normal,
	Cautious,
	RoadDanger,
	Relieved,
	CuriousAboutRuins,
	AdventurerBuzz
};

enum class IsekaiSandboxTownNpcType {
	Unknown,
	Guard,
	Merchant,
	Villager,
	Adventurer
};

struct IsekaiSandboxTownRumorRecord {
	uint32_t rumorId = 0;
	IsekaiSandboxTownRumorType type = IsekaiSandboxTownRumorType::RoadDanger;
	IsekaiSandboxTownRumorStatus status = IsekaiSandboxTownRumorStatus::Active;
	uint32_t sourceIntelId = 0;
	WorldFactId sourceFactId = InvalidWorldFactId;
	std::string sourceFact;
	uint64_t sourceEventId = 0;
	uint32_t sourcePartyId = 0;
	uint32_t zoneId = 0;
	uint32_t poiId = 0;
	std::string zoneKey;
	std::string poiKey;
	double createdTime = 0.0;
	double lastUpdatedTime = 0.0;
	double staleTime = 0.0;
	double expireTime = 0.0;
	double resolvedTime = 0.0;
	float confidence = 0.0f;
	float spreadScore = 0.0f;
	uint32_t heardCount = 0;
	std::string shortText;
	std::string publicLine;
	std::string heardFrom;
	std::string ageLabel;
	std::string emotionalTone;
	std::string debugReason;
};

struct IsekaiSandboxNpcReactionProjectionRecord {
	uint32_t actorId = 0;
	IsekaiSandboxTownNpcType actorType = IsekaiSandboxTownNpcType::Unknown;
	uint32_t availableReactionCount = 0;
	std::string selectedReactionText;
	std::string reactionStyle;
	uint32_t sourceRumorId = 0;
	WorldFactId sourceFactId = InvalidWorldFactId;
	std::string sourceFact;
	std::string sourcePublicLine;
	std::string sourceHeardFrom;
	std::string sourceAgeLabel;
	std::string sourceEmotionalTone;
	float sourceSpreadScore = 0.0f;
	double lastReactionTime = 0.0;
	double reactionCooldown = 0.0;
};

struct IsekaiSandboxTownRumorFeedback {
	bool visible = false;
	uint32_t townRumorCount = 0;
	uint32_t activeTownRumorCount = 0;
	uint32_t staleTownRumorCount = 0;
	uint32_t resolvedTownRumorCount = 0;
	uint32_t expiredTownRumorCount = 0;
	IsekaiSandboxGreenfallTownMood townMood = IsekaiSandboxGreenfallTownMood::Normal;
	std::string lastRumorGenerated;
	std::string lastRumorSource;
	uint32_t duplicateRumorSuppressedCount = 0;
	uint32_t npcReactionCandidateCount = 0;
	uint32_t npcReactionShownCount = 0;
	std::vector<IsekaiSandboxTownRumorRecord> records;
	std::vector<IsekaiSandboxNpcReactionProjectionRecord> npcReactionProjection;
};

enum class IsekaiSandboxTownLifeFacility {
	Unknown,
	Tavern,
	AdventurerGuild
};

enum class IsekaiSandboxTownLifeNpcRole {
	Unknown,
	TavernKeeper,
	TavernTraveler,
	TavernMerchant,
	TavernAdventurer,
	GuildReceptionist,
	GuildAdventurer
};

enum class IsekaiSandboxTownRumorPresentationContext {
	TownStreet,
	Gate,
	Market,
	Tavern,
	AdventurerGuild
};

enum class IsekaiSandboxTownRumorPresentationStyle {
	CasualTalk,
	TravelerRetelling,
	MerchantConcern,
	AdventurerInterest,
	GuildBriefing,
	GuildResolvedReport,
	GuildUnverifiedReport,
	DailyChatter
};

struct IsekaiSandboxTownRumorPresentationRecord {
	uint32_t sourceRumorId = 0;
	IsekaiSandboxTownRumorPresentationContext context = IsekaiSandboxTownRumorPresentationContext::TownStreet;
	IsekaiSandboxTownRumorPresentationStyle presentationStyle = IsekaiSandboxTownRumorPresentationStyle::CasualTalk;
	IsekaiSandboxTownNpcType speakerType = IsekaiSandboxTownNpcType::Unknown;
	IsekaiSandboxTownLifeNpcRole speakerRole = IsekaiSandboxTownLifeNpcRole::Unknown;
	IsekaiSandboxTownRumorStatus rumorStatus = IsekaiSandboxTownRumorStatus::Active;
	float confidence = 0.0f;
	float displayPriority = 0.0f;
	bool isEligible = false;
	std::string shortLine;
	std::string fullLine;
	std::string debugReason;
};

struct IsekaiSandboxTownLifeFacilityNpcState {
	uint32_t actorId = 0;
	IsekaiSandboxTownLifeNpcRole role = IsekaiSandboxTownLifeNpcRole::Unknown;
	IsekaiSandboxTownLifeFacility facility = IsekaiSandboxTownLifeFacility::Unknown;
	std::string currentAnchorId;
	std::string lifeState;
	bool interactionAvailable = false;
	uint32_t selectedRumorId = 0;
	double lastInteractionTime = 0.0;
};

struct IsekaiSandboxTownLifeFeedback {
	bool visible = false;
	uint32_t tavernNpcCount = 0;
	uint32_t guildNpcCount = 0;
	uint32_t tavernEligibleRumorCount = 0;
	uint32_t guildEligibleReportCount = 0;
	uint32_t tavernConversationShownCount = 0;
	uint32_t guildReportShownCount = 0;
	uint32_t rumorPresentationProjectionCount = 0;
	uint32_t activeTavernRumorId = 0;
	uint32_t activeGuildReportRumorId = 0;
	std::string lastTavernSpeakerType;
	std::string lastGuildSpeakerType;
	std::vector<IsekaiSandboxTownRumorPresentationRecord> townRumorPresentations;
	std::vector<IsekaiSandboxTownRumorPresentationRecord> tavernRumorProjection;
	std::vector<IsekaiSandboxTownRumorPresentationRecord> guildReportProjection;
	std::vector<IsekaiSandboxTownLifeFacilityNpcState> facilityNpcStates;
};

struct IsekaiSandboxLivingWorldDebugCommand {
	LivingWorldDebugCommandType type = LivingWorldDebugCommandType::None;
	WorldFactId factId = InvalidWorldFactId;
	int value = 0;
	std::string source = "debug_ui";
};

bool IsekaiSandboxProfileEnabled();
const IsekaiSandboxState& GetIsekaiSandboxState();
const IsekaiSandboxState& EnsureIsekaiSandboxStateLoaded();
void ResetIsekaiSandboxStateForReload();
const IsekaiSandboxPlayerRpgProfile& GetIsekaiSandboxPlayerRpgProfile();
IsekaiSandboxPlayerOriginActionResult ConfirmIsekaiSandboxPlayerOrigin(
	const IsekaiSandboxPlayerOriginConfirmDesc& desc);
IsekaiSandboxPlayerOriginActionResult ChooseIsekaiSandboxCoordinatorTriagePlan(
	const std::string& planId,
	double worldTimeSeconds);
IsekaiSandboxPlayerOriginActionResult AdvanceIsekaiSandboxCoordinatorTriage(
	const std::string& contactId,
	double worldTimeSeconds);
IsekaiSandboxPlayerOriginActionResult ChooseIsekaiSandboxRelicShiftPlan(
	const std::string& planId,
	double worldTimeSeconds);
IsekaiSandboxPlayerOriginActionResult AdvanceIsekaiSandboxRelicShift(
	const std::string& contactId,
	double worldTimeSeconds);
IsekaiSandboxPlayerOriginActionResult ChooseIsekaiSandboxBeastClinicPlan(
	const std::string& planId,
	double worldTimeSeconds);
IsekaiSandboxPlayerOriginActionResult AdvanceIsekaiSandboxBeastClinic(
	const std::string& contactId,
	double worldTimeSeconds);
IsekaiSandboxArcanePrimerFeedback BuildIsekaiSandboxArcanePrimerFeedback();
IsekaiSandboxPlayerOriginActionResult ChooseIsekaiSandboxArcanePrimerContract(
	const std::string& contractId);
IsekaiSandboxPlayerOriginActionResult RegisterIsekaiSandboxArcanePrimerTargetHit(
	int targetIndex,
	bool overloaded);
IsekaiSandboxPlayerOriginActionResult CertifyIsekaiSandboxArcanePrimer();
IsekaiSandboxHalfHouseFeedback BuildIsekaiSandboxHalfHouseFeedback();
IsekaiSandboxPlayerOriginActionResult RepairIsekaiSandboxHalfHouse(
	const std::string& repairId);
IsekaiSandboxHalfHouseActionResult UseIsekaiSandboxHalfHouseService();
IsekaiSandboxRelicAssayFeedback BuildIsekaiSandboxRelicAssayFeedback();
IsekaiSandboxRelicAssayActionResult ClaimIsekaiSandboxRelicAssayCore();
IsekaiSandboxRelicAssayActionResult ResolveIsekaiSandboxRelicAssay(
	const std::string& routeId);
IsekaiSandboxRelicAssayActionResult RecordIsekaiSandboxRelicAssayEnemyDefeat();
IsekaiSandboxRelicAssayActionResult FailIsekaiSandboxRelicAssayTrial(
	const std::string& reasonId);
IsekaiSandboxRelicAssayActionResult SalvageIsekaiSandboxRelicAssayItem();
float IsekaiSandboxRelicEquipmentOutgoingDamageMultiplier(float healthRatio);
float IsekaiSandboxResonantMiningCarryBonusKg();
float IsekaiSandboxMoonhornCarryBonusKg();
int IsekaiSandboxMoonhornHerbGatherBonus();
bool IsekaiSandboxMoonhornWardenBonded();
IsekaiSandboxPlayerOriginActionResult TickIsekaiSandboxPlayerOriginProblem(
	double worldTimeSeconds);
const char* IsekaiSandboxPlayerOriginStableId(IsekaiSandboxPlayerOriginKind origin);
float IsekaiSandboxOverworldCoordinateScale(const IsekaiSandboxState& state);
DirectX::XMFLOAT3 IsekaiSandboxOverworldPosition(
	const IsekaiSandboxState& state,
	const DirectX::XMFLOAT2& authoredPosition,
	float y = 0.0f);
const IsekaiTownDesc* FindIsekaiSandboxTownById(
	const IsekaiSandboxState& state,
	const std::string& townId);
uint64_t RegisterIsekaiSandboxDraftObject(
	const IsekaiSandboxDraftObjectDesc& draftObject);
void ClearIsekaiSandboxDraftObjects();
const std::vector<IsekaiSandboxDraftObjectDesc>& GetIsekaiSandboxDraftObjects();
void UpdateIsekaiSandboxLayerTracking(
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	bool strategicOverworld = false);
bool RecordIsekaiSandboxPortalTransition(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	std::string* outTraceJson = nullptr,
	bool strategicOverworld = false);
bool RecordIsekaiSandboxLocalInteraction(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	std::string* outTraceJson = nullptr);
bool RecordIsekaiSandboxCompanionRecruitmentDirect(
	EcsEntity actor,
	EcsEntity target,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	IsekaiSandboxCompanionRecruitmentOffer offer = IsekaiSandboxCompanionRecruitmentOffer::CoinRetainer,
	IsekaiSandboxCompanionRecruitmentActionResult* outResult = nullptr);
bool RecordIsekaiSandboxCombatEvent(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	std::string* outTraceJson = nullptr);
void BindIsekaiOldRuinsQuestEntities(EcsEntity player, EcsEntity scout, EcsEntity sealedChest);
IsekaiOldRuins::Facts GetIsekaiOldRuinsFacts();
bool RecordIsekaiSandboxRoamingEncounterVictory(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	std::string* outTraceJson = nullptr);
bool IsekaiSandboxCompanionJoined();
bool RecordIsekaiSandboxEnemyAiPressureEvent(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3* playerPosition,
	uint64_t frameId,
	double timeSeconds,
	std::string* outTraceJson = nullptr);
IsekaiSandboxQuestHudFeedback BuildIsekaiSandboxQuestHudFeedback(
	const std::string& currentLayer);
IsekaiSandboxQuestBoardFeedback BuildIsekaiSandboxQuestBoardFeedback(
	const std::string& currentLayer,
	const std::string& boardId = "greenfall_notice_board");
bool RecordIsekaiSandboxRegionalContractAccepted(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3& playerPosition,
	uint64_t frameId,
	double timeSeconds);
bool RecordIsekaiSandboxRegionalContractReport(
	const EcsGameplayEvent& event,
	const DirectX::XMFLOAT3& playerPosition,
	uint64_t frameId,
	double timeSeconds);
bool ConsumeIsekaiSandboxRegionalNodeLifeRequest(
	IsekaiSandboxRegionalNodeLifeRequest* outRequest);
IsekaiSandboxFrontierExpeditionFeedback BuildIsekaiSandboxFrontierExpeditionFeedback();
bool IsekaiSandboxFrontierExpeditionSiteSurveyed(const std::string& siteId);
IsekaiSandboxFrontierExpeditionActionResult ApplyIsekaiSandboxFrontierExpeditionAction(
	IsekaiSandboxFrontierExpeditionAction action,
	const std::string& siteId,
	double overworldTimeSeconds);
bool RecordIsekaiSandboxFrontierThreatDefeated(
	uint32_t partyId,
	const std::string& partyLabel,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
std::vector<IsekaiSandboxFrontierStrongholdFeedback> BuildIsekaiSandboxFrontierStrongholdFeedback();
const char* IsekaiSandboxStrongholdFacilityName(IsekaiSandboxStrongholdFacility facility);
IsekaiSandboxStrongholdActionResult ApplyIsekaiSandboxStrongholdAction(
	const std::string& strongholdId,
	IsekaiSandboxStrongholdAction action,
	double overworldTimeSeconds);
bool IsekaiSandboxFrontierStrongholdLiberated(const std::string& strongholdId);
bool RecordIsekaiSandboxFrontierStrongholdScouted(
	const std::string& strongholdId,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
bool RecordIsekaiSandboxFrontierStrongholdVictory(
	const std::string& strongholdId,
	bool counterattack,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
bool RecordIsekaiSandboxFrontierStrongholdLost(
	const std::string& strongholdId,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
void TickIsekaiSandboxFrontierStrongholds(double overworldTimeSeconds);
bool ConsumeIsekaiSandboxFrontierCounterattackRequest(
	IsekaiSandboxFrontierCounterattackRequest* outRequest);
const char* IsekaiSandboxFrontierProfessionName(IsekaiSandboxFrontierProfession profession);
IsekaiSandboxFrontierProfession IsekaiSandboxCurrentFrontierProfession();
std::vector<IsekaiSandboxFrontierResourceFeedback> BuildIsekaiSandboxFrontierResourceFeedback();
IsekaiSandboxFrontierResourceActionResult ApplyIsekaiSandboxFrontierResourceAction(
	IsekaiSandboxFrontierResourceAction action,
	const std::string& siteId,
	double overworldTimeSeconds);
void TickIsekaiSandboxFrontierResources(double overworldTimeSeconds);
bool ConsumeIsekaiSandboxFrontierResourceAmbushRequest(
	IsekaiSandboxFrontierResourceAmbushRequest* outRequest);
std::vector<IsekaiSandboxDeepLairFeedback> BuildIsekaiSandboxDeepLairFeedback();
IsekaiSandboxDeepLairActionResult ApplyIsekaiSandboxDeepLairAction(
	IsekaiSandboxDeepLairAction action,
	const std::string& lairId,
	double overworldTimeSeconds);
bool ConsumeIsekaiSandboxDeepLairBossRequest(IsekaiSandboxDeepLairBossRequest* outRequest);
bool RecordIsekaiSandboxDeepLairBossDefeated(
	const std::string& lairId,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
std::vector<IsekaiSandboxSettlementIndustryFeedback> BuildIsekaiSandboxSettlementIndustryFeedback();
IsekaiSandboxSettlementIndustryActionResult ApplyIsekaiSandboxSettlementIndustryAction(
	IsekaiSandboxSettlementIndustryAction action,
	const std::string& industryId,
	double overworldTimeSeconds);
void TickIsekaiSandboxSettlementIndustries(double overworldTimeSeconds);
void TickIsekaiSandboxLivingMarket(double overworldTimeSeconds);
std::vector<IsekaiSandboxFrontierEcologyFeedback> BuildIsekaiSandboxFrontierEcologyFeedback(
	double overworldTimeSeconds);
void TickIsekaiSandboxFrontierEcology(double overworldTimeSeconds);
std::vector<IsekaiSandboxRegionalServiceFeedback> BuildIsekaiSandboxRegionalServiceFeedback(
	double overworldTimeSeconds);
IsekaiSandboxRegionalServiceActionResult ApplyIsekaiSandboxRegionalServiceAction(
	IsekaiSandboxRegionalServiceAction action,
	const std::string& facilityId,
	double overworldTimeSeconds);
void TickIsekaiSandboxRegionalServices(double overworldTimeSeconds);
bool ConsumeIsekaiSandboxRegionalCrisisSpawnRequest(
	IsekaiSandboxRegionalCrisisSpawnRequest* outRequest);
bool ConsumeIsekaiSandboxRegionalCrisisWorldEffectRequest(
	IsekaiSandboxRegionalCrisisWorldEffectRequest* outRequest);
IsekaiSandboxRegionalServiceActionResult RecordIsekaiSandboxRegionalCrisisBattleResolved(
	const std::string& regionId,
	double overworldTimeSeconds);
IsekaiSandboxProfessionContractFeedback BuildIsekaiSandboxProfessionContractFeedback();
IsekaiSandboxProfessionContractActionResult ApplyIsekaiSandboxProfessionContractAction(
	IsekaiSandboxProfessionContractAction action,
	double overworldTimeSeconds);
void SetIsekaiSandboxSettlementTradeContext(
	const std::string& settlementId,
	float supplyLevel,
	float securityLevel,
	float questPressure,
	int connectedRouteRiskPercent,
	double overworldTimeSeconds,
	uint32_t nodeId = 0);
int IsekaiSandboxSettlementTradeDeliveredCount(const std::string& settlementId);
IsekaiSandboxSettlementTradeFeedback BuildIsekaiSandboxSettlementTradeFeedback(
	const std::string& boardId,
	double overworldTimeSeconds);
IsekaiSandboxSettlementTradeActionResult ApplyIsekaiSandboxSettlementTradeAction(
	IsekaiSandboxSettlementTradeAction action,
	const std::string& boardId,
	double overworldTimeSeconds);
void TickIsekaiSandboxSettlementTrade(double overworldTimeSeconds);
bool RecordIsekaiSandboxSettlementTradeEncounterVictory(double overworldTimeSeconds);
IsekaiSandboxSunglassCompactFeedback BuildIsekaiSandboxSunglassCompactFeedback(
	double overworldTimeSeconds);
IsekaiSandboxSunglassCompactActionResult ApplyIsekaiSandboxSunglassCompactAction(
	IsekaiSandboxSunglassCompactAction action,
	double overworldTimeSeconds);
IsekaiSandboxSunglassCompactActionResult TickIsekaiSandboxSunglassCompact(
	double overworldTimeSeconds);
const char* IsekaiSandboxGuildRoleName(IsekaiSandboxGuildRole role);
const char* IsekaiSandboxGuildExpeditionTypeName(IsekaiSandboxGuildExpeditionType type);
IsekaiSandboxGuildCompanyFeedback BuildIsekaiSandboxGuildCompanyFeedback(double overworldTimeSeconds);
IsekaiSandboxGuildRecruitmentMarketFeedback BuildIsekaiSandboxGuildRecruitmentMarketFeedback(
	const std::string& boardId,
	double overworldTimeSeconds);
IsekaiSandboxGuildHomecomingFeedback BuildIsekaiSandboxGuildHomecomingFeedback(
	const std::string& boardId,
	double overworldTimeSeconds);
IsekaiSandboxGuildLegacyRequestFeedback BuildIsekaiSandboxGuildLegacyRequestFeedback(
	const std::string& boardId,
	double overworldTimeSeconds);
IsekaiSandboxGuildCompanyActionResult RecruitIsekaiSandboxGuildCandidate(
	const std::string& candidateId,
	double overworldTimeSeconds);
IsekaiSandboxGuildCompanyActionResult ApplyIsekaiSandboxGuildCompanyAction(
	IsekaiSandboxGuildCompanyAction action,
	double overworldTimeSeconds,
	uint32_t memberId = 0,
	const std::string& sourceBoardId = {});
void TickIsekaiSandboxGuildCompany(double overworldTimeSeconds);
bool IsIsekaiSandboxSessionProgressPersistenceEnabled();
void FlushIsekaiSandboxSessionProgress();
bool ConsumeIsekaiSandboxGuildExpeditionSpawnRequest(
	IsekaiSandboxGuildExpeditionSpawnRequest* outRequest);
void RecordIsekaiSandboxGuildExpeditionPartySpawned(
	const std::string& expeditionId,
	uint32_t partyId,
	double overworldTimeSeconds);
IsekaiSandboxGuildExpeditionWorldResult RecordIsekaiSandboxGuildExpeditionTargetReached(
	const std::string& expeditionId,
	int survivingMembers,
	int woundedMembers,
	int routeDangerPercent,
	double overworldTimeSeconds);
IsekaiSandboxGuildExpeditionWorldResult RecordIsekaiSandboxGuildExpeditionReturned(
	const std::string& expeditionId,
	int survivingMembers,
	int woundedMembers,
	double overworldTimeSeconds);
IsekaiSandboxGuildExpeditionWorldResult RecordIsekaiSandboxGuildExpeditionForcedReturn(
	const std::string& expeditionId,
	int survivingMembers,
	int woundedMembers,
	const std::string& reason,
	double overworldTimeSeconds);
IsekaiSandboxGuildExpeditionWorldResult RecordIsekaiSandboxPlayerLedGuildExpeditionResolved(
	const std::string& expeditionId,
	const std::vector<IsekaiSandboxGuildMemberBattleResult>& memberResults,
	bool playerVictory,
	double overworldTimeSeconds);
IsekaiSandboxCrimsonMoonFeedback BuildIsekaiSandboxCrimsonMoonFeedback();
IsekaiSandboxCrimsonMoonActionResult ApplyIsekaiSandboxCrimsonMoonAction(
	IsekaiSandboxCrimsonMoonAction action,
	double overworldTimeSeconds);
void TickIsekaiSandboxCrimsonMoonCalamity(double overworldTimeSeconds);
bool ConsumeIsekaiSandboxCrimsonMoonSpawnRequest(
	IsekaiSandboxCrimsonMoonSpawnRequest* outRequest);
void RecordIsekaiSandboxCrimsonMoonHostSpawned(
	uint32_t partyId,
	uint32_t wave,
	bool boss,
	double overworldTimeSeconds);
bool RecordIsekaiSandboxCrimsonMoonHostDefeated(
	uint32_t partyId,
	bool defeatedByPlayer,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
bool RecordIsekaiSandboxCrimsonMoonHostBreached(
	uint32_t partyId,
	bool boss,
	double overworldTimeSeconds,
	std::string* outFeedback = nullptr);
bool IsekaiSandboxRegionalPartyRecognizesPlayer(uint32_t partyId);
int IsekaiSandboxRegionalPartyTrust(uint32_t partyId);
uint32_t IsekaiSandboxRegionalPartyCompletedContracts(uint32_t partyId);
int IsekaiSandboxHighestRegionalRelationshipTrust(std::string* outLeaderName = nullptr);
const char* IsekaiSandboxRegionalRelationshipTierName(int trust);
int RecordIsekaiSandboxRegionalIntelRelaySuccess(
	uint32_t sourcePartyId,
	const std::string& sourceLeaderName,
	double overworldTimeSeconds);
int RecordIsekaiSandboxRegionalRoadsideRescueOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	bool succeeded,
	double overworldTimeSeconds,
	bool deliveredWoundedTradePartyToGreenfall = false,
	bool* outGreenfallNewDiscount = nullptr);
int RecordIsekaiSandboxRegionalCargoRecoveryOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	int recoveredCargoUnits,
	double overworldTimeSeconds);
int RecordIsekaiSandboxRegionalRetaliationOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	bool protectedSettlement,
	double overworldTimeSeconds);
int RecordIsekaiSandboxRegionalHarrierOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	bool protectedCaravan,
	double overworldTimeSeconds);
int RecordIsekaiSandboxRegionalCaptiveOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	bool rescued,
	double overworldTimeSeconds);
int RecordIsekaiSandboxRegionalStolenIntelAmbushOutcome(
	uint32_t partyId,
	const std::string& leaderName,
	bool protectedCaravan,
	double overworldTimeSeconds);
void TickIsekaiSandboxRegionalRelationships(double overworldTimeSeconds);
IsekaiSandboxFactionAgencyFeedback BuildIsekaiSandboxFactionAgencyFeedback();
void TickIsekaiSandboxFactionAgency(double overworldTimeSeconds);
IsekaiSandboxFactionAgencyActionResult ApplyIsekaiSandboxFactionAgencyStance(
	IsekaiSandboxFactionAgencyStance stance,
	double overworldTimeSeconds);
bool ConsumeIsekaiSandboxFactionAgencySpawnRequest(
	IsekaiSandboxFactionAgencySpawnRequest* outRequest);
void RecordIsekaiSandboxFactionAgencyPartySpawned(
	uint32_t generation,
	IsekaiSandboxFactionAgencyPartyRole role,
	uint32_t partyId,
	double overworldTimeSeconds);
IsekaiSandboxFactionAgencyActionResult RecordIsekaiSandboxFactionAgencyPartyInteraction(
	uint32_t partyId,
	double overworldTimeSeconds);
IsekaiSandboxFactionAgencyActionResult RecordIsekaiSandboxFactionAgencyBattleResolved(
	uint32_t partyId,
	bool playerVictory,
	double overworldTimeSeconds);
IsekaiSandboxFactionAgencyActionResult RecordIsekaiSandboxFactionAgencyWorldObservation(
	const IsekaiSandboxFactionAgencyWorldObservation& observation,
	double overworldTimeSeconds);
int IsekaiSandboxPlayerGold();
bool TrySpendIsekaiSandboxGold(int amount);
void GrantIsekaiSandboxGold(int amount);
IsekaiGreenfallMillWorkOrder::State GetIsekaiGreenfallMillWorkOrder();
IsekaiGreenfallMillWorkOrder::Result ApplyIsekaiGreenfallMillWorkOrder(IsekaiGreenfallMillWorkOrder::Action action);
bool TickIsekaiGreenfallMillWorkOrder(std::int32_t elapsedGameMilliseconds);
IsekaiSandboxTownStateFeedback BuildIsekaiSandboxTownStateFeedback(
	const std::string& currentLayer);
IsekaiSandboxInventoryFeedback BuildIsekaiSandboxInventoryFeedback(
	const std::string& currentLayer);
IsekaiSandboxInventoryActionResult EquipIsekaiSandboxPlayerItem(
	const std::string& itemId);
IsekaiSandboxInventoryActionResult UnequipIsekaiSandboxPlayerItem(
	const std::string& itemId);
IsekaiSandboxInventoryActionResult TransferIsekaiSandboxPlayerItemToNamedCompanion(
	const std::string& itemId);
IsekaiSandboxInventoryActionResult TransferIsekaiSandboxNamedCompanionItemToPlayer(
	const std::string& itemId);
IsekaiSandboxNamedCompanionFeedback BuildIsekaiSandboxNamedCompanionFeedback();
IsekaiSandboxCompanionTravelModeActionResult SetIsekaiSandboxCompanionTravelMode(
	IsekaiSandboxCompanionTravelMode travelMode);
void UpdateIsekaiSandboxNamedCompanionVitals(float health, float maxHealth);
IsekaiSandboxPellaPartnershipFeedback BuildIsekaiSandboxPellaPartnershipFeedback();
IsekaiSandboxPellaPartnershipActionResult RecruitIsekaiSandboxPellaPartnership(
	IsekaiSandboxPellaPartnershipContract contract);
IsekaiSandboxPellaPartnershipActionResult RecordIsekaiSandboxPellaAssistStrike(
	float damageContributed);
bool IsekaiSandboxPellaPartnershipJoined();
IsekaiSandboxCompanionExpeditionFeedback BuildIsekaiSandboxCompanionExpeditionFeedback();
IsekaiSandboxCompanionExpeditionActionResult BeginIsekaiSandboxCompanionExpedition(
	IsekaiSandboxCompanionExpeditionPlan plan,
	const DirectX::XMFLOAT3* playerPosition,
	double timeSeconds);
IsekaiSandboxCompanionFieldAccordFeedback BuildIsekaiSandboxCompanionFieldAccordFeedback();
IsekaiSandboxCompanionFieldCombatProfile BuildIsekaiSandboxCompanionFieldCombatProfile();
IsekaiSandboxCompanionFieldAccordActionResult BeginIsekaiSandboxCompanionFieldAccord(
	IsekaiSandboxCompanionFieldRole role,
	const DirectX::XMFLOAT3* playerPosition);
IsekaiSandboxCompanionFieldAccordActionResult CertifyIsekaiSandboxCompanionFieldAccord(
	const DirectX::XMFLOAT3* playerPosition);
IsekaiSandboxCompanionFieldAccordActionResult WithdrawIsekaiSandboxCompanionFieldAccord(
	const DirectX::XMFLOAT3* playerPosition);
IsekaiSandboxCompanionFieldAccordActionResult RecordIsekaiSandboxCompanionFieldGuardedHit();
IsekaiSandboxCompanionFieldAccordActionResult RecordIsekaiSandboxCompanionFieldStrike();
IsekaiSandboxCompanionFieldAccordActionResult TryIsekaiSandboxCompanionFieldMedicHeal();
IsekaiSandboxCompanionFieldAccordActionResult FailIsekaiSandboxCompanionFieldAccordDowned();
IsekaiSandboxNiaRosterFeedback BuildIsekaiSandboxNiaRosterFeedback();
IsekaiSandboxNiaRosterActionResult BeginIsekaiSandboxNiaRosterQuest();
IsekaiSandboxNiaRosterActionResult RecordIsekaiSandboxNiaRosterThiefDefeated();
IsekaiSandboxNiaRosterActionResult RecoverIsekaiSandboxNiaRoster();
IsekaiSandboxNiaRosterActionResult ResolveIsekaiSandboxNiaRoster(
	IsekaiSandboxNiaRosterOutcome outcome);
IsekaiSandboxFishingFeedback BuildIsekaiSandboxFishingFeedback();
IsekaiSandboxFishingActionResult BeginIsekaiSandboxFishing(
	const std::string& baitId);
IsekaiSandboxFishingActionResult RespondIsekaiSandboxFishing(
	IsekaiSandboxFishingResponse response);
IsekaiSandboxFishingActionResult TickIsekaiSandboxFishing(float deltaTimeSeconds);
IsekaiSandboxFishingActionResult ResolveIsekaiSandboxFishing(
	IsekaiSandboxFishingResolution resolution);
IsekaiSandboxFishingActionResult AbortIsekaiSandboxFishing();
IsekaiSandboxAdventurerLicenseFeedback BuildIsekaiSandboxAdventurerLicenseFeedback();
IsekaiSandboxAdventurerLicenseActionResult RegisterIsekaiSandboxAdventurerLicenseTrial(
	IsekaiSandboxAdventurerLicensePath path);
IsekaiSandboxAdventurerLicenseActionResult CertifyIsekaiSandboxAdventurerLicense();
IsekaiSandboxGuildFieldDispatchFeedback BuildIsekaiSandboxGuildFieldDispatchFeedback();
IsekaiSandboxGuildFieldDispatchActionResult ApplyIsekaiSandboxGuildFieldDispatchAction(
	IsekaiSandboxGuildFieldDispatchAction action);
IsekaiSandboxProfessionTechniqueFeedback BuildIsekaiSandboxProfessionTechniqueFeedback();
IsekaiSandboxProfessionTechniqueResourceResult ConsumeIsekaiSandboxProfessionTechniqueHerbs(
	int herbCost);
IsekaiSandboxProfessionTechniqueGrowthResult RecordIsekaiSandboxProfessionTechniqueMeaningfulUse(
	const std::string& outcomeId,
	const std::string& currentLayer = {});
IsekaiSandboxProfessionRefinementFeedback BuildIsekaiSandboxProfessionRefinementFeedback();
IsekaiSandboxProfessionRefinementActionResult ApplyIsekaiSandboxProfessionRefinement(
	IsekaiSandboxProfessionRefinement refinement);
IsekaiSandboxSilverCommissionFeedback BuildIsekaiSandboxSilverCommissionFeedback(
	double overworldTimeSeconds = 0.0);
IsekaiSandboxSilverCommissionActionResult ApplyIsekaiSandboxSilverCommissionAction(
	IsekaiSandboxSilverCommissionAction action,
	double overworldTimeSeconds);
void TickIsekaiSandboxSilverCommission(double overworldTimeSeconds);
IsekaiSandboxCraftingFeedback BuildIsekaiSandboxCraftingFeedback(
	const std::string& facilityId);
IsekaiSandboxCraftingActionResult CraftIsekaiSandboxPlayerItem(
	const std::string& recipeId);
IsekaiSandboxManualAlchemyActionResult BeginIsekaiSandboxManualAlchemy();
IsekaiSandboxManualAlchemyActionResult ApplyIsekaiSandboxManualAlchemyStep(
	const std::string& stationId,
	const std::string& actionId);
IsekaiSandboxManualAlchemyActionResult TickIsekaiSandboxManualAlchemy(
	float deltaTimeSeconds);
IsekaiSandboxIronfordCantFeedback BuildIsekaiSandboxIronfordCantFeedback();
IsekaiSandboxIronfordCantActionResult InspectIsekaiSandboxIronfordCantContext(
	const std::string& contextId);
IsekaiSandboxIronfordCantActionResult SubmitIsekaiSandboxIronfordCantMeaning(
	const std::string& meaningId);
IsekaiSandboxIronfordCantActionResult CorrectIsekaiSandboxIronfordCantRegistration();
IsekaiSandboxResonantMiningFeedback BuildIsekaiSandboxResonantMiningFeedback(
	const std::string& nodeId = {},
	bool atForge = false);
IsekaiSandboxResonantMiningActionResult ApplyIsekaiSandboxResonantMiningAction(
	const std::string& nodeId,
	const std::string& actionId);
IsekaiSandboxResonantMiningActionResult WithdrawIsekaiSandboxResonantMining();
IsekaiSandboxResonantMiningActionResult ForgeIsekaiSandboxResonantMiningGear(
	const std::string& gearId);
IsekaiSandboxMoonhornAccordFeedback BuildIsekaiSandboxMoonhornAccordFeedback(
	const std::string& stationId = {});
IsekaiSandboxMoonhornAccordActionResult BeginIsekaiSandboxMoonhornAccord();
IsekaiSandboxMoonhornAccordActionResult ApplyIsekaiSandboxMoonhornAccordChoice(
	const std::string& stationId,
	const std::string& actionId);
IsekaiSandboxMoonhornAccordActionResult WithdrawIsekaiSandboxMoonhornAccord();
IsekaiSandboxMoonhornAccordActionResult ChooseIsekaiSandboxMoonhornRole(
	const std::string& roleId);
IsekaiSandboxConsumableActionResult UseIsekaiSandboxPlayerConsumable(
	const std::string& itemId,
	bool canApply);
IsekaiSandboxPlayerGrowthFeedback BuildIsekaiSandboxPlayerGrowthFeedback();
IsekaiSandboxPlayerGrowthActionResult ChooseIsekaiSandboxPlayerMilestonePerk(
	const std::string& perkId);
IsekaiSandboxMarketFeedback BuildIsekaiSandboxMarketFeedback(
	const std::string& currentLayer);
// Stable game-owned trade accounts, independent of temporary ECS handles.
struct IsekaiSandboxMarketCarrierFeedback {
	bool valid = false;
	bool initialized = false;
	bool active = false;
	int cargoUnits = 0;
	int gold = 0;
	int sourceRegion = -1;
	int destinationRegion = -1;
	uint64_t voyages = 0;
	uint64_t deliveredUnits = 0;
};
void EnsureIsekaiSandboxMarketCarrier(int account, int sourceRegion);
int TryLoadIsekaiSandboxMarketCarrierAtSource(int account, int sourceRegion);
int VisitIsekaiSandboxMarketCarrier(int account, int destinationRegion);
int LoseIsekaiSandboxMarketCargo(int account, int maxUnits, bool defeated = false);
IsekaiSandboxMarketCarrierFeedback BuildIsekaiSandboxMarketCarrierFeedback(int account);
std::string BuildIsekaiSandboxRegionalEconomyJson();
std::string BuildIsekaiSandboxMarketSnapshotJson(
	const std::string& currentLayer = "GreenfallLocalScene");
IsekaiSandboxMarketActionResult ApplyIsekaiSandboxMarketTrade(
	const std::string& offerId,
	double overworldTimeSeconds,
	const std::string& currentLayer = "GreenfallLocalScene");
std::string BuildIsekaiSandboxSummaryJson(
	const EcsWorldStats& ecsStats,
	const DirectX::XMFLOAT3* playerPosition = nullptr,
	const EcsFocusedInteractableComponent* focusedInteractable = nullptr,
	const EcsInteractableComponent* focusedSource = nullptr,
	const EcsNameComponent* focusedName = nullptr,
	float playerInteractionCooldownRemaining = 0.0f);

const LivingWorldRuntime& GetIsekaiSandboxLivingWorldRuntime();
LivingWorldRuntime& GetIsekaiSandboxLivingWorldRuntimeMutable();
void ResetIsekaiSandboxLivingWorldRuntime();
void InitializeIsekaiSandboxLivingWorldRuntime(uint32_t seed = 0);
void SyncIsekaiSandboxLivingWorldPlayerProxyPosition(const DirectX::XMFLOAT3& position);
void TickIsekaiSandboxLivingWorldRuntime(float deltaTime, EcsWorld& ecsWorld);
IsekaiSandboxLivingWorldFeedback BuildIsekaiSandboxLivingWorldFeedback();
LivingRouteReactionSnapshot BuildIsekaiSandboxRouteReactionSnapshot();
IsekaiSandboxLivingWorldReactionFeedback BuildIsekaiSandboxLivingWorldReactionFeedback();
void QueueIsekaiSandboxLivingWorldDebugCommand(const IsekaiSandboxLivingWorldDebugCommand& command);
bool ConsumeIsekaiSandboxLivingWorldDebugCommand(IsekaiSandboxLivingWorldDebugCommand* outCommand);
void SetIsekaiSandboxRegionalOverworldJson(const std::string& json);
const std::string& GetIsekaiSandboxRegionalOverworldJson();
const char* IsekaiSandboxOverworldIntelTypeName(IsekaiSandboxOverworldIntelType type);
const char* IsekaiSandboxOverworldIntelSourceName(IsekaiSandboxOverworldIntelSource source);
const char* IsekaiSandboxOverworldIntelStatusName(IsekaiSandboxOverworldIntelStatus status);
const char* IsekaiSandboxTownRumorTypeName(IsekaiSandboxTownRumorType type);
const char* IsekaiSandboxTownRumorStatusName(IsekaiSandboxTownRumorStatus status);
const char* IsekaiSandboxGreenfallTownMoodName(IsekaiSandboxGreenfallTownMood mood);
const char* IsekaiSandboxTownNpcTypeName(IsekaiSandboxTownNpcType type);
const char* IsekaiSandboxTownLifeFacilityName(IsekaiSandboxTownLifeFacility facility);
const char* IsekaiSandboxTownLifeNpcRoleName(IsekaiSandboxTownLifeNpcRole role);
const char* IsekaiSandboxTownRumorPresentationContextName(IsekaiSandboxTownRumorPresentationContext context);
const char* IsekaiSandboxTownRumorPresentationStyleName(IsekaiSandboxTownRumorPresentationStyle style);
uint32_t RecordIsekaiSandboxOverworldIntel(
	const IsekaiSandboxOverworldIntelCreateDesc& desc,
	uint64_t frameId,
	double timeSeconds);
IsekaiSandboxRoamingIntelResult GenerateIsekaiSandboxRoamingIntel(
	const IsekaiSandboxRoamingIntelObservation& observation);
void TickIsekaiSandboxOverworldIntel(double timeSeconds);
void ResolveIsekaiSandboxOverworldIntelForParty(uint32_t partyId, double timeSeconds);
IsekaiSandboxOverworldIntelFeedback BuildIsekaiSandboxOverworldIntelFeedback();
void TickIsekaiSandboxTownRumors(
	const std::string& currentLayer,
	const DirectX::XMFLOAT3* playerPosition,
	float playerHealthFraction,
	double timeSeconds);
IsekaiSandboxTownRumorFeedback BuildIsekaiSandboxTownRumorFeedback();
IsekaiSandboxNpcReactionProjectionRecord BuildIsekaiSandboxTownNpcReactionPreview(
	const std::string& npcCategoryOrLabel,
	uint32_t actorId,
	double timeSeconds);
IsekaiSandboxNpcReactionProjectionRecord RecordIsekaiSandboxTownNpcReaction(
	const std::string& npcCategoryOrLabel,
	uint32_t actorId,
	double timeSeconds);
IsekaiSandboxTownLifeFeedback BuildIsekaiSandboxTownLifeFeedback();
IsekaiSandboxTownRumorPresentationRecord BuildIsekaiSandboxTownLifePresentationPreview(
	const std::string& facilityNpcOrLabel,
	uint32_t actorId,
	double timeSeconds);
IsekaiSandboxTownRumorPresentationRecord RecordIsekaiSandboxTownLifePresentation(
	const std::string& facilityNpcOrLabel,
	uint32_t actorId,
	double timeSeconds);
