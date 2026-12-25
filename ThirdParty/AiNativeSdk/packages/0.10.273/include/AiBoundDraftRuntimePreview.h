#pragma once

#include <DirectXMath.h>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

struct AiBoundDraftPreviewObject {
	std::string draftObjectId;
	std::string semanticId;
	std::string prefabId;
	std::string prefabPath;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
};

struct AiBoundDraftPreviewPlan {
	bool valid = false;
	std::string sourceKind = "bound_sidecar";
	std::string draftSceneId;
	std::string revisionId;
	std::string boundDraftPath;
	std::string boundDraftSha256;
	std::string validationReportPath;
	std::string validationReportSha256;
	std::string manifestPath;
	std::string manifestSha256;
	std::string payloadPath;
	std::string payloadSha256;
	std::vector<AiBoundDraftPreviewObject> objects;
	std::string errorCode;
	std::string message;
};

struct AiHeroPlayableDraftObject {
	std::string objectId;
	std::string sceneRoleId;
	std::string majorObjectId;
	std::string sourceOperatorId;
	std::string semanticRole;
	std::string designPurpose;
	std::string zoneId;
	std::string prefabId;
	std::string visualCategory;
	std::string colliderPolicy;
	std::string supportRelationship;
	std::string sessionOwnershipPolicy;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
};

struct AiHeroPlayableRouteCheckpoint {
	std::string checkpointId;
	std::string evidenceRole;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	// Evaluator-only support identity imported from the hash-pinned L0 legal
	// path report. The limited-information Actor never receives this data.
	std::vector<std::string> legalSupportObjectIds;
};

struct AiHeroPlayableRoutePlan {
	std::string routeId;
	std::string spatialIdentity;
	float derivedWorldDistance = 0.0f;
	std::vector<AiHeroPlayableRouteCheckpoint> checkpoints;
};

struct AiHeroPlayableDraftPlan {
	bool valid = false;
	std::string draftSceneId;
	std::string revisionId;
	std::string packagePath;
	std::string packageSha256;
	std::string validationReportPath;
	std::string validationReportSha256;
	std::string legalPathValidationPath;
	std::string legalPathValidationSha256;
	std::vector<AiHeroPlayableDraftObject> objects;
	std::vector<AiHeroPlayableRoutePlan> routes;
	std::string errorCode;
	std::string message;
};

struct AiHeroRouteIdentityEvaluationContract {
	bool valid = false;
	std::string identityGranularity =
		"route_specific_corridor_and_commitment_state";
	float corridorRadiusMeters = 5.0f;
	float verticalToleranceMeters = 2.75f;
	bool declaredSupportEnvelopeEnabled = false;
	std::string supportBindingSource = "none";
	uint32_t entryConsecutiveSamples = 2;
	float entryProgressMaximum = 0.75f;
	uint32_t commitmentConsecutiveSamples = 3;
	uint32_t exitConsecutiveSamples = 3;
	float commitmentProgressMinimum = 0.15f;
	float reconvergenceRadiusMeters = 5.0f;
	float meaningfulProgressDelta = 0.04f;
};

struct AiHeroRouteUtilityContract {
	std::string routeId;
	std::string role;
	std::string advantageHypothesis;
	std::string costHypothesis;
	std::string uniqueValueHypothesis;
	std::string removalImpactHypothesis;
	std::vector<std::string> intendedPlayerProfiles;
	std::vector<std::string> requiredUniqueMilestones;
};

struct AiHeroRouteChoiceAffordanceBinding {
	std::string routeId;
	std::vector<std::string> cueObjectIds;
	uint32_t completeComponentCount = 0;
};

struct AiHeroRouteChoiceAffordanceContract {
	bool valid = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	std::string evaluationWindow = "before_first_route_commitment";
	std::vector<AiHeroRouteChoiceAffordanceBinding> routes;
	float naturalComparisonMaximumSeconds = 4.0f;
	float naturalComparisonMaximumYawSweepRadians = 2.0943951f;
	float naturalComparisonMaximumPlayerTranslationMeters = 2.5f;
};

struct AiHeroStatefulAccessConstraint {
	std::string constraintId;
	std::string gateKind;
	std::string fromBeat;
	std::string toBeat;
	std::string routeId;
	std::string requiredStateToken;
	std::string unlockEvent;
	std::string allowedDirection;
	std::string runtimeInstantiation;
	bool consumesStateToken = false;
	bool physicalBarrierInstantiated = false;
};

struct AiHeroLevelDesignIntentContract {
	bool valid = false;
	std::string contractId;
	std::string contractPath;
	std::string contractSha256;
	AiHeroRouteIdentityEvaluationContract routeIdentity;
	std::vector<AiHeroRouteUtilityContract> routeUtilities;
	AiHeroRouteChoiceAffordanceContract routeChoiceAffordance;
	std::vector<AiHeroStatefulAccessConstraint> statefulAccessConstraints;
	std::string errorCode;
	std::string message;
};

// Generic bounded capability contract used by the Level Design Capability
// Stack. Unlike the Hero002 route-intent contract, this schema does not assume
// two named routes. It binds player-view information value and/or a physical
// stateful access loop to exact objects inside one hash-pinned fixture.
struct AiLevelInformationValueContract {
	bool valid = false;
	bool enabled = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	std::string sourceViewObjectId;
	std::string observationViewObjectId;
	std::string informationTargetObjectId;
	std::string requiredOccluderObjectId;
	// Exact, ordered occluder members used by the physical information
	// relation. Older contracts omit this list and receive the legacy
	// requiredOccluderObjectId as a one-member group. The first member remains
	// the primary diagnostic/GPU identity; every member must resolve to a live
	// collider and expose an allowed occluder semantic role.
	std::vector<std::string> boundOccluderObjectIds;
	float eyeHeightMeters = 1.55f;
	float sourceMaximumVisibleAreaRatio = 0.001f;
	float observationMinimumVisibleAreaRatio = 0.0025f;
	float viewpointToleranceMeters = 1.5f;
	bool sourceRequiresBoundOccluder = true;
	bool observationRequiresClearLineOfSight = true;
	bool markerOnlyEvidenceSufficient = false;
};

struct AiLevelJourneyRouteEntryBinding {
	std::string routeId;
	std::string objectId;
};

// Evaluator-owned proof that a committed first route was actually traversed
// before the Actor is allowed to claim the shared reconvergence.  The bound
// support identity is never exposed to the Actor as a navigation target.
struct AiLevelJourneyRouteCompletionBinding {
	std::string routeId;
	std::string objectId;
};

struct AiLevelRouteOutcomeTerminalBinding {
	std::string routeId;
	std::string objectId;
	std::string supportObjectId;
	std::string expectedState;
};

struct AiLevelRouteUtilityOutcomeContract {
	bool valid = false;
	bool enabled = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	// Existing route-outcome fixtures bind the visible consequence to the
	// second route choice.  First-decision product slices opt in explicitly;
	// keeping this default preserves every older contract.
	std::string decisionRoutePhase = "second_decision";
	// A public signal is an authored, visible pre-commitment world-state cue.
	// It must not be confused with the older control/treatment apparatus that
	// creates a session-only occluder to withhold the signal.
	bool publicPrecommitmentSignal = false;
	std::string outcomeKind = "state_conditioned_route_terminal";
	std::string terminalTriggerKind = "point_radius";
	std::string activeRouteId;
	std::vector<AiLevelRouteOutcomeTerminalBinding> terminals;
	uint32_t maximumOutcomeSteps = 120;
	float terminalReachRadiusMeters = 3.0f;
	float terminalLongitudinalHalfDepthMeters = 3.5f;
	float supportEdgeInsetMeters = 0.25f;
	float maximumVerticalOffsetMeters = 3.0f;
	bool activeTerminalCompletesObjective = true;
	bool inactiveTerminalIsWrongBranch = true;
	bool terminalStateVisibleOnlyAfterCommitment = true;
	bool hiddenOutcomeStateConsumedBeforeCommitment = false;
	bool staticRouteSelectionSufficient = false;
};

struct AiLevelPlayerReadableDownstreamGateContract {
	bool valid = false;
	bool enabled = false;
	bool graphAuthored = false;
	bool actorPolicyInput = false;
	std::string approachSupportObjectId;
	std::string egressSupportObjectId;
	std::string negativeWingObjectId;
	std::string positiveWingObjectId;
	std::string negativePostObjectId;
	std::string positivePostObjectId;
	std::string lintelObjectId;
	std::string continuationCueObjectId;
	float openingWidthMeters = 4.0f;
	float barrierOverlapMeters = 0.20f;
	std::string lockedFeedbackSemantic =
		"clearance_locked";
	std::string clearedFeedbackSemantic =
		"clearance_open";
	bool actorStateAvailableOnlyAtGate = true;
	bool hiddenRouteAssignmentConsumed = false;
	bool directPhysicalProbeRequired = true;
	bool actorEncounterReportedSeparately = true;
	bool staticGeometryEvidenceSufficient = false;
};

struct AiLevelInformationConsequenceContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = false;
	std::string cueObjectId;
	std::string sourceStartObjectId;
	std::string observationStartObjectId;
	std::string effectKind = "visibility_gated_approach";
	uint32_t maximumDecisionSteps = 12;
	float targetReachRadiusMeters = 3.0f;
	float minimumTreatmentProgressMeters = 1.5f;
	std::string sharedDecisionStartObjectId;
	std::vector<AiLevelJourneyRouteEntryBinding> downstreamRouteEntries;
	std::string intendedPayoffRouteId;
	std::string decisionGuidanceKind = "remembered_target_bearing";
	std::string visibleSignalMeaning;
	bool visibleSignalMeaningAvailableWithoutCue = false;
	float routeCommitmentRadiusMeters = 5.0f;
	bool sameDecisionStartRequired = false;
	bool hiddenTargetCoordinatesConsumed = false;
	bool staticVisibilityEvidenceSufficient = false;
	AiLevelRouteUtilityOutcomeContract downstreamOutcome;
	AiLevelPlayerReadableDownstreamGateContract downstreamGate;
};

struct AiLevelStatefulInteractionContract {
	bool valid = false;
	bool enabled = false;
	std::string keyObjectId;
	std::string gateBarrierObjectId;
	std::string preGateAnchorObjectId;
	std::string postGateAnchorObjectId;
	std::string goalObjectId;
	std::string stateToken;
	float pickupRadiusMeters = 2.0f;
	float unlockRadiusMeters = 2.5f;
	float goalRadiusMeters = 2.0f;
	float minimumBlockedDistanceMeters = 0.4f;
	float minimumGoalBeyondGateMeters = 2.0f;
	bool consumesStateToken = true;
	bool physicalBarrierRequired = true;
	bool staticSequenceEvidenceSufficient = false;
};

struct AiLevelStatefulTopologyContract {
	bool valid = false;
	bool enabled = false;
	std::string routeId;
	std::vector<std::string> controlCheckpointSequence;
	std::vector<std::string> treatmentCheckpointSequence;
	std::string keyCheckpointId;
	std::string gateCheckpointId;
	std::string postGateCheckpointId;
	std::string goalCheckpointId;
	bool noKeyGoalMustRemainUnreachable = true;
	bool keyTreatmentGoalMustBecomeReachable = true;
	bool uninterruptedTreatmentTraversalRequired = true;
	bool staticGraphOrderSufficient = false;
};

// Evaluator-only presentation contract for one bounded route-choice decision.
// The cue bindings describe truthful, relation-derived entrance presentation
// geometry. They are sampled from the gameplay camera before commitment and
// are never exposed to the Actor as hidden route identity or coordinates.
struct AiLevelDecisionZonePresentationRouteBinding {
	std::string routeId;
	std::vector<std::string> cueObjectIds;
	uint32_t completeComponentCount = 0;
};

struct AiLevelDecisionZonePresentationContract {
	bool valid = false;
	bool enabled = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	std::string evaluationWindow = "before_first_route_commitment";
	std::string decisionObjectId;
	std::vector<AiLevelDecisionZonePresentationRouteBinding> routes;
	float naturalComparisonMaximumSeconds = 4.0f;
	float naturalComparisonMaximumYawSweepRadians = 2.0943951f;
	float naturalComparisonMaximumPlayerTranslationMeters = 2.5f;
	bool staticGeometryEvidenceSufficient = false;
	bool humanReadabilityClaimed = false;
};

// Evaluator-only design contract for what each route promises immediately
// after its real entry. Unlike portal presentation, this binds the actual
// walkable entry and first continuation geometry. The Actor never receives
// route IDs, object IDs, Transforms, cost intent, or payoff hypotheses.
struct AiLevelDecisionZoneExperienceContrastRouteBinding {
	std::string routeId;
	std::string entryObjectId;
	std::vector<std::string> firstContinuationObjectIds;
	std::string costIntent;
	std::string experienceIntent;
	std::string uniquePayoffHypothesis;
	std::string commitmentBoundary;
	std::string commitmentBoundaryObjectId;
	bool preservedTopology = true;
	float entryElevationMeters = 0.0f;
	float maximumContinuationElevationDeltaMeters = 0.0f;
	float maximumContinuationHorizontalDistanceMeters = 0.0f;
};

struct AiLevelDecisionZoneExperienceContrastContract {
	bool valid = false;
	bool enabled = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	std::string evaluationWindow = "before_first_route_commitment";
	std::string comparisonMode = "legacy_nominal_length_transfer";
	std::string decisionObjectId;
	std::vector<AiLevelDecisionZoneExperienceContrastRouteBinding> routes;
	float nominalLengthTransferMeters = 0.0f;
	float sourcePreAscentLengthMeters = 0.0f;
	float revisedPreAscentLengthMeters = 0.0f;
	float sourceCostTransferTargetLengthMeters = 0.0f;
	float revisedCostTransferTargetLengthMeters = 0.0f;
	bool observationPayoffRequiresIndependentEvidence = true;
	bool staticGeometryEvidenceSufficient = false;
	bool humanReadabilityClaimed = false;
	bool routeUtilityClaimed = false;
	bool preservedTopology = true;
};

// A bounded continuous-journey contract joins multiple visible decisions,
// information acquisition, one physical stateful return, and final completion
// without exposing evaluator coordinates to the Actor. Exact object bindings
// are used to evaluate what happened and to classify visible semantic cues;
// transforms remain engine-owned and are never copied into policy input.
struct AiLevelContinuousJourneyContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = true;
	std::string startObjectId;
	std::string firstDecisionObjectId;
	std::vector<AiLevelJourneyRouteEntryBinding> firstDecisionRouteEntries;
	std::string firstReconvergenceObjectId;
	std::vector<AiLevelJourneyRouteCompletionBinding>
		firstRouteCompletionBindings;
	bool firstRouteCompletionRequired = false;
	float firstRouteCompletionReachRadiusMeters = 3.0f;
	float firstRouteMinimumTravelMetersAfterCommitment = 0.0f;
	bool firstRouteCompletionEvidenceConsumedByActor = false;
	bool reconvergenceRequiresRouteCompletion = false;
	std::string requiredInformationTargetObjectId;
	// v0.11 allows a journey to state honestly that no information-value
	// mechanic belongs to this map. Older contracts keep this required.
	bool informationValueRequired = true;
	// Optional evaluation-only route-value contract.  The Actor never
	// receives this route identity or any bound Transform; it only lets the
	// Runtime distinguish "information was seen" from "the declared
	// observation route uniquely earned that information before
	// reconvergence."
	std::string informationRewardRouteId;
	bool informationRewardExclusiveBeforeFirstReconvergence = false;
	std::string secondDecisionObjectId;
	std::vector<AiLevelJourneyRouteEntryBinding> secondDecisionRouteEntries;
	std::string finalReconvergenceObjectId;
	std::string wholeLevelGoalObjectId;
	std::vector<std::string> completionObjectIds;
	uint32_t maximumJourneySteps = 520;
	float decisionReachRadiusMeters = 8.0f;
	float routeCommitmentRadiusMeters = 5.0f;
	float reconvergenceReachRadiusMeters = 8.0f;
	// A large XZ support footprint may overlap an upper route. A journey
	// reconvergence is therefore not reached until the CharacterVirtual
	// stands within this vertical distance of the bound support surface.
	// Older contracts retain the pre-v0.9 unbounded behavior.
	float reconvergenceMaximumVerticalOffsetMeters = 100000.0f;
	bool reconvergenceSupportIdentityRequired = false;
	float wholeLevelGoalRadiusMeters = 3.0f;
	bool firstDecisionRequired = true;
	bool statefulReturnRequired = true;
	bool secondDecisionRequired = true;
	bool wholeLevelCompletionRequired = true;
	bool visibleSemanticCuesOnly = true;
	bool hiddenObjectCoordinatesConsumed = false;
	bool evaluatorMilestonesConsumedByActor = false;
	bool staticGraphOrderSufficient = false;
};

// v0.12 binds a graph-authored direction cue to one first-decision route.
// Stable IDs are used only to validate the construction/runtime relationship.
// Policy input remains a current camera observation; the continuation support
// transform is never copied into the Actor.
struct AiLevelDirectionalAffordanceRouteBinding {
	std::string routeId;
	std::string entryObjectId;
	std::string directionCueObjectId;
	std::string continuationSupportObjectId;
};

struct AiLevelDirectionalAffordanceContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = true;
	bool visibleEvidenceOnly = true;
	bool hiddenObjectCoordinatesConsumed = false;
	bool staticGraphOrderSufficient = false;
	std::string decisionObjectId;
	std::vector<AiLevelDirectionalAffordanceRouteBinding> routes;
	float maximumGuidanceDistanceMeters = 12.0f;
};

// v0.13 binds a visible, operator-authored direction cue to a committed
// route's downstream continuation.  Stable object IDs validate the graph to
// Runtime relationship only.  The Actor consumes the cue's visible +Z axis;
// it never receives the continuation support transform or a hidden waypoint.
struct AiLevelRouteContinuationAffordanceBinding {
	std::string routeId;
	std::string directionCueObjectId;
	std::string continuationSupportObjectId;
};

struct AiLevelRouteContinuationAffordanceContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = true;
	bool visibleEvidenceOnly = true;
	bool hiddenObjectCoordinatesConsumed = false;
	bool staticGraphOrderSufficient = false;
	std::vector<AiLevelRouteContinuationAffordanceBinding> routes;
	float maximumGuidanceDistanceMeters = 18.0f;
	uint32_t maximumRecentObservationAgeSteps = 24;
};

// v0.15 evaluator-only line-of-fire relationship.  The bound source is a
// public, graph-authored world object, but its identity and Transform never
// enter the Actor policy.  Runtime rays measure only whether session-owned
// geometry occludes that source from body-height samples along positions the
// Actor actually traversed.  This is not damage, safety, or human-value proof.
struct AiLevelThreatRelativeShelterRouteBinding {
	std::string routeId;
	std::string relationshipHypothesis;
};

struct AiLevelThreatRelativeShelterContract {
	bool valid = false;
	bool enabled = false;
	bool evaluationOnly = true;
	bool actorPolicyInput = false;
	std::string threatSourceObjectId;
	std::string threatStateKind = "line_of_fire";
	std::vector<AiLevelThreatRelativeShelterRouteBinding> routes;
	float threatOriginHeightOffsetMeters = 0.0f;
	float lowerBodyHeightMeters = 0.45f;
	float torsoHeightMeters = 1.05f;
	float headHeightMeters = 1.65f;
	float maximumThreatRangeMeters = 80.0f;
	float minimumSampleSeparationMeters = 1.0f;
	bool sessionOwnedOccludersOnly = true;
	bool gameplayDamageSimulated = false;
	bool staticGeometryEvidenceSufficient = false;
};

// v0.16 allows the limited-information Actor to react to a public threat
// source without receiving route ids, route hypotheses, evaluator results, or
// hidden Transforms.  The Actor must first observe the source and route-entry
// cues through the normal camera observation, then compares short, supported
// candidate trajectories with fresh Runtime physics rays.  This is a bounded
// behavior experiment, not simulated damage, safety, or route-utility proof.
struct AiLevelPublicThreatChoiceContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = true;
	std::string decisionPhase = "first_decision";
	std::string threatSourceObjectId;
	std::string threatSourceSemanticRole;
	std::string sensorModel =
		"visible_source_observed_entry_local_trajectory_raycast";
	float maximumThreatObservationDistanceMeters = 120.0f;
	float candidateLookaheadDistanceMeters = 6.0f;
	uint32_t candidateLongitudinalSampleCount = 3;
	float bodyHeightMeters = 1.05f;
	float minimumExposureRatioDelta = 0.20f;
	float threatPreferenceWeight = 6.0f;
	bool publicVisualEvidenceOnly = true;
	bool hiddenRouteIdentityConsumed = false;
	bool hiddenObjectTransformsConsumed = false;
	bool threatEvaluatorResultsConsumed = false;
	bool controlTreatmentRequired = true;
	bool staticGeometryEvidenceSufficient = false;
};

// v0.17 turns the measured line-of-fire relationship into one bounded,
// session-only gameplay consequence.  Route choice and outcome activation are
// independent experimental factors: shadow mode records the exact samples and
// would-apply dose without mutating HP, while active mode sends the same dose
// through the engine's normal combat event path.  Session Close must restore
// the captured player combat baseline.
struct AiLevelThreatExposureOutcomeContract {
	bool valid = false;
	bool enabled = false;
	bool actorPolicyInput = false;
	std::string applicationPhase = "first_committed_route";
	std::string outcomeKind = "gameplay_combat_damage";
	float bodyHeightMeters = 1.05f;
	float minimumSampleSeparationMeters = 1.5f;
	float damagePerDirectExposureSample = 1.5f;
	float maximumCumulativeDamage = 36.0f;
	bool shadowActiveComparisonRequired = true;
	bool sessionOnly = true;
	bool combatBaselineRestoreRequired = true;
	bool hiddenRouteIdentityConsumedForApplication = false;
	bool staticGeometryEvidenceSufficient = false;
};

struct AiLevelExperienceStatefulContract {
	bool valid = false;
	std::string contractId;
	std::string contractPath;
	std::string contractSha256;
	AiLevelInformationValueContract informationValue;
	AiLevelInformationConsequenceContract informationConsequence;
	AiLevelStatefulInteractionContract statefulInteraction;
	AiLevelStatefulTopologyContract statefulTopology;
	AiLevelDecisionZonePresentationContract decisionZonePresentation;
	AiLevelDecisionZoneExperienceContrastContract
		decisionZoneExperienceContrast;
	AiLevelContinuousJourneyContract continuousJourney;
	AiLevelDirectionalAffordanceContract directionalAffordance;
	AiLevelRouteContinuationAffordanceContract routeContinuationAffordance;
	AiLevelThreatRelativeShelterContract threatRelativeShelter;
	AiLevelPublicThreatChoiceContract publicThreatChoice;
	AiLevelThreatExposureOutcomeContract threatExposureOutcome;
	bool productionWriteAuthorized = false;
	bool contractConformanceEqualsDesignQuality = false;
	std::string errorCode;
	std::string message;
};

// Loads the explicitly pinned PR6-C bound sidecar and PR7 Ready validation.
// This function is read-only. It accepts only canonical project-relative paths,
// verifies both SHA-256 pins, and never instantiates Prefabs or mutates a scene.
AiBoundDraftPreviewPlan LoadAiBoundDraftTemporaryPreviewPlan(
	const std::filesystem::path& projectRoot,
	const std::string& boundDraftPath,
	const std::string& boundDraftSha256,
	const std::string& validationReportPath,
	const std::string& validationReportSha256);

// Loads one explicit immutable PR8.2 revision through its pinned manifest and
// .dxdraftlevel payload. Parsing is read-only and never dispatches SaveLevel,
// LoadLevel, promotion, merge, or production scene mutation.
AiBoundDraftPreviewPlan LoadAiPersistedDraftTemporaryPreviewPlan(
	const std::filesystem::path& projectRoot,
	const std::string& manifestPath,
	const std::string& manifestSha256);

// Loads the one bounded Hero F2 playable package through explicit SHA-256 pins.
// This is a narrow read-only adapter input. It does not alter the legacy
// preview-only loader and it never authorizes production scene writes.
AiHeroPlayableDraftPlan LoadAiHeroPlayableDraftPlan(
	const std::filesystem::path& projectRoot,
	const std::string& packagePath,
	const std::string& packageSha256,
	const std::string& validationReportPath,
	const std::string& validationReportSha256);

// Loads the explicitly pinned Hero002 design-intent contract for evaluation.
// The returned route and gate data are evaluator-only context: they are never
// exposed to the limited-information Actor observation or action policy.
AiHeroLevelDesignIntentContract LoadAiHeroLevelDesignIntentContract(
	const std::filesystem::path& projectRoot,
	const std::string& contractPath,
	const std::string& contractSha256);

// Loads one explicit Level Design Capability Stack experience/state contract.
// The contract is evaluator/runtime context only and never grants production
// write authority or turns a passing proxy metric into a design-quality claim.
AiLevelExperienceStatefulContract LoadAiLevelExperienceStatefulContract(
	const std::filesystem::path& projectRoot,
	const std::string& contractPath,
	const std::string& contractSha256);
