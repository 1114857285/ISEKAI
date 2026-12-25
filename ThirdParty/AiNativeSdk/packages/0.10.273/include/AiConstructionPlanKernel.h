#pragma once

#include <DirectXMath.h>

#include <cstdint>
#include <string>
#include <vector>

// Total resolved parts, including synthesized boundary walls. Resource bound,
// not a geometry/physics tolerance; shared by authoring preflight and Runtime.
inline constexpr std::uint32_t kAiConstructionMaximumParts = 128;
// Separate, explicitly versioned world contract. Never used by legacy plans.
inline constexpr std::uint32_t kAiPartitionedWorldMaximumGeometryParts = 255;
#define AI_NATIVE_PARTITIONED_WORLD_VERSION 1
#define AI_NATIVE_COMPOSED_STRUCTURE_VERSION 1

// Static mesh appearance is separate from the centered, conservative box proxy.
// Coordinates are meters, with no character auto-normalization or per-instance stretch.
struct AiConstructionMeshReference {
	std::string assetId, path, sha256;
	DirectX::XMFLOAT3 boundsMin = {}, boundsMax = {};
};

// Optional explicit finish provenance. Empty means unknown, never inferred
// from asset names, color, aspect ratio or the model's description.
struct AiConstructionFinishBinding {
	std::string surface;
	std::string sourcePartId;
};
#define AI_NATIVE_CONSTRUCTION_FINISH_BINDING_VERSION 1

struct AiConstructionResolvedPart {
	std::string partId;
	std::string anchorPartId;
	std::string relation;
	std::string semanticRole;
	std::string colorRole;
	std::string primitiveKind;
	AiConstructionMeshReference mesh;
	AiConstructionFinishBinding architecturalFinish;
	std::string collisionPolicy;
	// Publisher-owned intent, independent of color and engine collider enums.
	std::string traversalRole = "obstacle";
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 0.72f, 0.78f, 0.82f, 1.0f };
	bool relationSatisfied = false;
	bool colliderRequested = false;
};

struct AiConstructionSpatialContractResult {
	std::string contractId;
	std::string relation;
	std::string fromPartId;
	std::string toPartId;
	bool satisfied = false;
	float measuredHorizontalGap = 0.0f;
	float measuredHeightDelta = 0.0f;
	float measuredLateralOverlap = 0.0f;
	float maximumGap = 0.0f;
	float maximumHeightDelta = 0.0f;
	float minimumLateralOverlap = 0.0f;
	std::string reasonCode;
};

struct AiConstructionTopologyConnectionResult {
	std::string fromPartId;
	std::string toPartId;
	DirectX::XMFLOAT3 fromProbe = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 seamProbe = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 toProbe = { 0.0f, 0.0f, 0.0f };
};

struct AiConstructionBoundarySegmentResult {
	std::string segmentId;
	std::string wallPartId;
	std::string supportPartId;
	DirectX::XMFLOAT3 start = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 end = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 insideNormal = { 0.0f, 0.0f, 0.0f };
	float floorTop = 0.0f;
};

// A Portal is a design-level opening request. It identifies a derived
// boundary side and a width; the compiler derives the actual opening
// endpoints from the walkable-union edge. Callers never submit world-space
// wall endpoints or a free-form hole.
struct AiConstructionPortalOpeningResult {
	std::string portalId;
	std::string boundaryProgramId;
	std::string supportPartId;
	std::string edge;
	DirectX::XMFLOAT3 start = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 end = { 0.0f, 0.0f, 0.0f };
	float openingWidth = 0.0f;
	bool satisfied = false;
};

struct AiConstructionTopologyContractResult {
	std::string contractId;
	std::string relation;
	bool satisfied = false;
	std::uint32_t declaredPartCount = 0;
	std::uint32_t connectedComponentCount = 0;
	std::uint32_t connectionCount = 0;
	std::uint32_t boundarySegmentCount = 0;
	std::uint32_t coveredBoundarySegmentCount = 0;
	std::uint32_t boundaryEnvelopeSegmentCount = 0;
	std::uint32_t generatedWallSegmentCount = 0;
	std::uint32_t boundaryLoopCount = 0;
	std::uint32_t boundaryDuplicateEdgeCount = 0;
	std::uint32_t portalOpeningCount = 0;
	float boundaryEnvelopeLength = 0.0f;
	float coveredBoundaryLength = 0.0f;
	bool boundaryLoopClosed = false;
	bool boundaryCoverageComplete = false;
	std::string reasonCode;
	std::vector<std::string> partIds;
	std::vector<AiConstructionTopologyConnectionResult> connections;
	std::vector<AiConstructionBoundarySegmentResult> boundarySegments;
	std::vector<AiConstructionPortalOpeningResult> portalOpenings;
};

// Derived standing-access route, not an interaction/animation success claim.
struct AiConstructionAssetUseResult {
	std::string instanceId, corridorId, supportPartId, fromPartId, toPartId;
	float measuredWidth = 0, requiredWidth = 0;
	std::uint32_t testedCandidates = 0;
	std::vector<DirectX::XMFLOAT3> route;
	// Optional cross-asset relation; member identity is not a substitute for
	// the complete group Bounds used by this calibrated shared aisle.
	std::string adjacentInstanceId, relativeSide, facing;
	DirectX::XMFLOAT3 frontDirection = {};
	int separationAxis = -1;
};

// A conservative spatial reservation, not simulated crowd capacity or an
// optimal-room claim. Dimensions are derived before ordinary floor relations.
struct AiConstructionSpaceUsageBudget {
	std::string supportPartId, instanceId;
	DirectX::XMFLOAT3 assetFootprint = {}, derivedFloorSize = {};
	unsigned standingPlaces = 0, circulationLanes = 0;
	float standingDiameter = 0, circulationWidth = 0, perimeterMargin = 0;
};

// Native-only provenance, populated from vertical compilation, not append JSON.
struct AiConstructionStructureBinding {
	std::string partId, levelId, roomId, sourceId;
};

// Pure source reference, not a loaded/verified topology certificate. A Host
// binds the referenced final file bytes separately before any automatic move.
struct AiConstructionWorldTopologyReference {
	bool present = false;
	std::string contractId, scope, relativePath, boundaryMode;
};

struct AiConstructionPlanCompileResult {
	bool valid = false;
	std::string errorCode;
	std::string message;
	std::string planId;
	std::string planKind;
	std::string themeId;
	std::string boundaryMode;
	// Nonempty only for an explicitly admitted construction-only vertical draft.
	// Serialized by the shared kernel so consumers cannot reinterpret layers/voids.
	std::string verticalStructureEvidenceJson;
	std::string partitionedWorldEvidenceJson;
	AiConstructionWorldTopologyReference worldTopologyContract;
	std::vector<AiConstructionStructureBinding> verticalStructureBindings;
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	std::uint32_t relationValidationCount = 0;
	bool allRelationsSatisfied = false;
	std::uint32_t declaredSpatialContractCount = 0;
	std::uint32_t verifiedSpatialContractCount = 0;
	bool allDeclaredSpatialContractsSatisfied = false;
	std::uint32_t declaredTopologyContractCount = 0;
	std::uint32_t verifiedTopologyContractCount = 0;
	bool allDeclaredTopologyContractsSatisfied = false;
	bool topologyPreflightSatisfied = false;
	std::vector<AiConstructionResolvedPart> parts;
	std::vector<AiConstructionSpatialContractResult> spatialContracts;
	std::vector<AiConstructionTopologyContractResult> topologyContracts;
	std::vector<AiConstructionAssetUseResult> assetUseRoutes;
	std::vector<AiConstructionSpaceUsageBudget> spaceUsageBudgets;
};

struct AiConstructionPlanCompileOptions {
	// Host-only opt-in: permits placement, NEVER topology/Actor authorization.
	// Legacy adapters reject the new program schema unless explicitly bound.
	bool allowUnverifiedVerticalStructureDraft = false;
	// Separate Host binding for native structure + relation-only additions.
	// Requires the vertical binding too; grants no topology/Actor authority.
	bool allowUnverifiedComposedStructureDraft = false;
	bool allowUnverifiedPartitionedWorldDraft = false;
	// Old adapters must reject rather than silently lower mesh appearance to cubes.
	bool allowStaticMeshInstances = false;
	bool requireDeclaredSpatialContractsForLevelBlockout = false;
	bool requireTopologyPreflightForLevelBlockout = false;
	float calibratedCapsuleRadius = 0.34f;
	float calibratedCapsuleHeight = 1.80f;
	float calibratedStepHeight = 0.38f;
	float calibratedSkinWidth = 0.035f;
	float calibratedCameraRadius = 0.25f;
	float calibratedMaximumWalkableGap = 0.035f;
	float calibratedMaximumWalkableSlopeDegrees = 50.0f;
};
// Typed, bounded read of project calibration; compilation/admission flags are
// preserved. No default player/camera values replace absent source fields.
bool AiReadConstructionCalibrationJson(const std::string& calibrationJson,
	AiConstructionPlanCompileOptions& options, std::string& error);
// Bounded saved verification-route read for MANUAL spawn only. Does not
// authorize navigation, consume hidden route targets, or certify playability.
bool AiReadManualTerrainRouteSpawnJson(const std::string& json,
    const std::string& terrainSha256, DirectX::XMFLOAT3& footPosition,
    float& yawRadians, std::string& error);

// Publisher development surface. A compiled structure is NOT a whole-map
// topology certificate and is deliberately not accepted by the old plan API.
struct AiVerticalStructurePart {
	AiConstructionResolvedPart geometry;
	std::string levelId, roomId, sourceId;
};
struct AiVerticalOpening {
	std::string connectionId, roomId, levelId;
	DirectX::XMFLOAT3 center = {}, size = {};
	unsigned stepCount = 0;
	float riser = 0, tread = 0;
};
// A source-bound exterior aperture, not a floor hole or a traversed edge.
// The native compiler derives its frame from the room outline; Runtime must
// still bind the matching terrain body and verify support on both sides.
struct AiVerticalTerrainPortal {
	std::string portalId, roomId, levelId, terrainSourceSha256, roadId, padId;
	DirectX::XMFLOAT3 center = {}, outwardNormal = {};
	float width = 0;
	std::vector<std::string> floorSupportPartIds;
};
// Reads only the shared compiler's native evidence, preserving its typed Portal
// identities for an engine binding. Does not compile/reinterpret author JSON,
// alter budgets, or grant Runtime support/topology/Actor authorization.
bool AiReadConstructionTerrainPortals(const AiConstructionPlanCompileResult& result,
	std::vector<AiVerticalTerrainPortal>& portals, std::string& error);
struct AiVerticalStructureResult {
	bool valid = false;
	std::string errorCode;
	// Native evidence for the optional owned compile; empty for legacy calls.
	std::string verticalStructureEvidenceJson, partitionedWorldEvidenceJson;
	std::vector<AiVerticalStructurePart> parts;
	std::vector<AiVerticalOpening> openings;
	std::vector<AiVerticalTerrainPortal> terrainPortals;
	// Always false until the three-dimensional Runtime verifier is connected.
	bool topologyPreflightSatisfied = false;
};
// Native compile selector, not fields accepted in the old author schema.
// All source context is validated; only owned room geometry is returned.
struct AiVerticalStructureOwnership {
	std::vector<std::string> ownerRoomIds;
	std::string partNamespace;
};
AiVerticalStructureResult AiCompileVerticalStructureDraftJson(
	const std::string& programJson, const AiConstructionPlanCompileOptions& calibration,
	float calibratedMaximumSlopeDegrees,
	const AiVerticalStructureOwnership* ownership = nullptr);

// Incremental CPU-only building compile from a complete partitioned-world plan.
// Full ownership/interface admission is repeated; no Runtime approval is issued.
AiConstructionPlanCompileResult AiCompilePartitionedWorldPartitionJson(
	const std::string& payloadJson, const AiConstructionPlanCompileOptions& options,
	const std::string& partitionId);

// Compiles a bounded, transport-neutral primitive construction plan. Only the
// first seed accepts a caller world origin. Every later part is resolved from
// an earlier anchor through a named relation. The compiler never mutates a
// scene; a project Runtime Editor adapter owns visible placement and rollback.
AiConstructionPlanCompileResult AiCompileBoundedConstructionPlanJson(
	const std::string& payloadJson);

AiConstructionPlanCompileResult AiCompileBoundedConstructionPlanJson(
	const std::string& payloadJson,
	const AiConstructionPlanCompileOptions& options);

// Thin adapters append this native evidence array to their construction result.
std::string AiConstructionAssetUseRoutesJson(const AiConstructionPlanCompileResult& result);
