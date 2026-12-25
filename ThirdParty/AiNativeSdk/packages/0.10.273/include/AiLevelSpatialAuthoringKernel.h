#pragma once

#include <DirectXMath.h>

#include <string>

// Deterministic geometry belongs in the engine-side authoring kernel. Agent
// callers select an operator and a semantic target; they do not hand-author the
// final transform that the operator is expected to derive.
struct AiLevelSpatialTransform {
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
};

struct AiLevelSpatialOperatorProposal {
	bool valid = false;
	std::string operatorId;
	std::string reasonCode;
	std::string relationKind;
	AiLevelSpatialTransform before = {};
	AiLevelSpatialTransform after = {};
	float translationDistance = 0.0f;
	float relationErrorBefore = 0.0f;
	float relationErrorAfter = 0.0f;
	float positionErrorBefore = 0.0f;
	float positionErrorAfter = 0.0f;
	float rotationErrorBeforeRadians = 0.0f;
	float rotationErrorAfterRadians = 0.0f;
	float scaleErrorBefore = 0.0f;
	float scaleErrorAfter = 0.0f;
	float derivedLength = 0.0f;
	float derivedSlopeRadians = 0.0f;
	float derivedEndpointOverlap = 0.0f;
	float derivedViewCenterlineClearance = 0.0f;
	float derivedPortalCenterShift = 0.0f;
	bool derivedTopSurfaceAlignmentApplied = false;
	bool relationSatisfiedBefore = false;
	bool relationSatisfiedAfter = false;
};

// Fits an existing occluder center to the XZ sightline from a pre-reveal
// viewpoint to a landmark. Height, thickness and orientation are preserved.
// This is a relationship operator, not a generic arbitrary-transform command.
AiLevelSpatialOperatorProposal AiLevelPreviewFitRevealOccluderToSightline(
	const AiLevelSpatialTransform& occluder,
	const DirectX::XMFLOAT3& preRevealViewpoint,
	const DirectX::XMFLOAT3& landmarkCenter,
	float maximumTranslation);

// Creates a new wall-like occluder between a support-bound source viewpoint
// and an information target. The caller declares minimum dimensions, a
// bounded sightline fraction, and eye height; the kernel derives position,
// yaw, and the minimum vertical coverage for the target bounds.
AiLevelSpatialOperatorProposal AiLevelPreviewPlaceSightlineOccluderBetween(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& sourceSurfaceTop,
	const AiLevelSpatialTransform& informationTarget,
	float sightlineFraction,
	float eyeHeightMeters);

// Creates a wall-like occluder that covers the information-target sightline
// from a bounded source support footprint rather than only from its center.
// The kernel samples the source envelope and derives the minimum wall width
// and height at the declared sightline fraction. Fresh Runtime visibility
// evidence is still required; this operator only closes the deterministic
// geometry gap that a large decision zone exposes.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceSightlineOccluderForSourceEnvelope(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& sourceSupport,
	const DirectX::XMFLOAT3& sourceSurfaceTop,
	const AiLevelSpatialTransform& informationTarget,
	float sightlineFraction,
	float eyeHeightMeters);

// Creates one bounded wall-like occluder for two disjoint source supports
// (for example, a decision hall plus its incoming approach). The primary
// source defines the occluder plane; both source footprints and the target
// bounds define the minimum lateral and vertical coverage on that plane.
// This preserves one semantic occluder identity without forcing callers to
// guess a final transform or cover an unrelated whole-map envelope.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceSightlineOccluderForDualSourceEnvelopes(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& primarySourceSupport,
	const DirectX::XMFLOAT3& primarySourceSurfaceTop,
	const AiLevelSpatialTransform& secondarySourceSupport,
	const DirectX::XMFLOAT3& secondarySourceSurfaceTop,
	const AiLevelSpatialTransform& informationTarget,
	float sightlineFraction,
	float eyeHeightMeters,
	bool includeRasterSilhouetteSafetyMargin = false,
	bool includeResidualGpuLeakSafetyMargin = false);

// Builds a deterministic bridge/deck transform between two endpoints. The
// result is useful to higher-level corridor/bridge operators; it is not exposed
// as a production scene write.
AiLevelSpatialOperatorProposal AiLevelPreviewFitSpanBetweenPoints(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& start,
	const DirectX::XMFLOAT3& end,
	float width,
	float thickness);

// Builds a coplanar support span between two platform edge points. Unlike the
// generic center-to-center span used for lintels, the cuboid top is aligned to
// the declared support top surfaces and applies one bounded endpoint seam
// overlap so the conservative capsule-support graph does not inherit a crack.
AiLevelSpatialOperatorProposal AiLevelPreviewFitTopAlignedSpanBetweenPoints(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& startTopEdge,
	const DirectX::XMFLOAT3& endTopEdge,
	float width,
	float thickness);

// Builds a deterministic ramp transform between two platform connection
// points. The local +Z axis spans the endpoints and pitch carries the height
// delta. Collision/walkability still require the normal L0/L1 validation stack.
AiLevelSpatialOperatorProposal AiLevelPreviewConnectPlatformsWithRamp(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& lowerConnection,
	const DirectX::XMFLOAT3& upperConnection,
	float width,
	float thickness,
	float maximumSlopeRadians,
	float endpointOverlap = 0.0f,
	bool exactTopSurfaceSeam = false);

// Extends a lower horizontal support toward an upper support while reserving
// exactly the horizontal run required by a declared ramp-slope budget. This
// is the deterministic repair for cases where a caller-authored connector
// leaves a ramp too short or too steep: the caller selects the two supports
// and the slope budget, while the kernel derives the connector transform.
// The result remains a horizontal support; a subsequent
// connect_platforms_with_ramp operator builds the actual ramp into the
// reserved gap.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRampApproachSupportWithSlopeBudget(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& lowerConnection,
	const DirectX::XMFLOAT3& upperConnection,
	float width,
	float thickness,
	float maximumSlopeRadians,
	float lowerSupportOverlap = 0.25f);

// Places a subject on the top surface of a horizontal support. X/Z offsets
// are normalized design coordinates inside the support footprint; the kernel
// derives the final world transform and rejects unsupported overhang.
AiLevelSpatialOperatorProposal AiLevelPreviewPlaceOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float edgeInset);

// Places one post of a portal frame while solving a shared portal center on
// the declared support. The kernel samples the bounded center interval and
// maximizes XZ centerline clearance between a relation-derived viewer point
// and a competing visual object. Both posts receive the same relationship
// inputs and therefore derive the same center without caller-authored world
// transforms. Fresh full-frame evidence remains required for visual meaning.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlacePortalPostWithViewClearance(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& viewerSupport,
	const AiLevelSpatialTransform& competingObject,
	float normalizedCenterOffsetX,
	float normalizedCenterOffsetZ,
	float viewerNormalizedOffsetX,
	float viewerNormalizedOffsetZ,
	float openingAxisX,
	float openingAxisZ,
	float openingWidth,
	float postSide,
	float edgeInset,
	float minimumCenterlineClearance);

// Places one post at the shared cardinal interface between an approach
// support and a destination support. The live support transforms determine
// the incoming edge, shared tangent interval and opening center. The caller
// supplies a semantic opening width and post side, never a final transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThresholdPostAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float openingWidth,
	float postSide,
	float edgeInset);

// Fills one side of a destination support interface while preserving an
// opening centered on the actual overlap with the approach support. Unlike a
// caller-authored wall Transform, the live supports determine the opening
// center, full destination-side wing length and incoming-edge plane. Closing
// the full destination width prevents a wider egress shoulder from becoming
// an unintended bypass around the gate.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThresholdWingAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float openingWidth,
	float wingSide,
	float thickness,
	float edgeInset);

// Places a thin route-continuation cue on the destination support, starting
// at the same shared interface and extending inward. The cue is a physical
// graybox guiding line whose transform is derived from the two live supports;
// visual meaning still requires player-scale evidence and human review.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteContinuationCueAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float cueLength,
	float cueWidth,
	float cueThickness,
	float edgeInset);

// Places a second, collision-free direction-bearing strip on a route-entry
// support.  The strip starts at the support centre and points toward the next
// live support selected by the Design Graph.  This complements the interface
// cue above: together they can express an entry followed by an immediate turn
// without accepting a caller-authored world position or hidden Actor waypoint.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteBearingCueOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& continuationSupport,
	float cueLength,
	float cueWidth,
	float cueThickness,
	float edgeInset);

// Places one visual-only arrowhead wing at the end of a route-bearing cue.
// The wing direction is derived from the same entry/continuation supports as
// the semantic shaft. Pairing sideSign -1 and +1 creates a human-readable
// arrow without introducing another Actor-consumable route-direction cue.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteBearingGlyphHeadWingOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& continuationSupport,
	float cueLength,
	float headLength,
	float cueThickness,
	float sideSign,
	float edgeInset);

// Places one collision-free overhead preview rail from a route threshold
// interface into the entry support. Pairing sideSign -1 and +1 makes the
// opening continue into player-scale depth without accepting a world-space
// transform from the caller.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceElevatedRoutePreviewRailAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float previewLength,
	float openingWidth,
	float railWidth,
	float railThickness,
	float previewHeight,
	float sideSign,
	float edgeInset);

// Places one collision-free overhead preview rail from the entry support
// toward the next live continuation support. Together with the interface
// rail, this exposes an immediate downstream turn at portal height while the
// Actor continues to consume only the existing floor semantic shaft.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceElevatedRouteBearingPreviewRailOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& continuationSupport,
	float previewLength,
	float openingWidth,
	float railWidth,
	float railThickness,
	float previewHeight,
	float sideSign,
	float edgeInset);

// Places one collision-free depth post on the near edge of the actual
// continuation support.  Pairing sideSign -1 and +1, then spanning the two
// posts, creates a second perspective frame derived from the live
// entry-to-continuation relation.  It is visual evidence only: it does not
// expose another Actor waypoint and does not change support topology.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteDepthPostOnContinuationSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& entrySupport,
	const AiLevelSpatialTransform& continuationSupport,
	float openingWidth,
	float postThickness,
	float frameHeight,
	float sideSign,
	float edgeInset);

// Generates one member of a paired route-depth frame at a bounded normalized
// position along the actual continuation support. depthFraction=0 is the near
// edge facing the entry and depthFraction=1 is the opposite usable edge.  The
// caller may compare a fixed candidate set using engine-native camera and
// occlusion evidence, but it still cannot author a final world transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteDepthPostAtContinuationFraction(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& entrySupport,
	const AiLevelSpatialTransform& continuationSupport,
	float openingWidth,
	float postThickness,
	float frameHeight,
	float sideSign,
	float edgeInset,
	float depthFraction);

// Places one of a paired set of route-entry supports on the forward edge of
// a decision support. "Forward" is derived from the live approach/decision
// interface, and entrySide selects the negative or positive tangent slot.
// This turns a left/right side attachment into a player-facing comparative
// threshold without accepting a final world transform or changing route
// topology.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlacePairedRouteEntryAtDecisionForwardEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& decisionSupport,
	const AiLevelSpatialTransform& approachSupport,
	float entrySide,
	float pairGap,
	float edgeInset);

// Places one member of a symmetric, diverging route pair at the forward edge
// of a decision support. The branch yaw is applied away from the shared
// centerline and the entry is pushed into the decision support by a bounded
// overlap, so downstream local-face extension inherits a real branch
// direction without caller-authored world transforms.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceDivergingPairedRouteEntryAtDecisionForwardEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& decisionSupport,
	const AiLevelSpatialTransform& approachSupport,
	float entrySide,
	float pairGap,
	float edgeInset,
	float branchYawRadians,
	float decisionOverlap);

// Places one member of a symmetric route pair while aligning the caller's
// declared first-continuation local axis with the intended world-space branch
// direction.  Unlike the legacy diverging operator, this does not assume that
// every downstream extension uses local +Z.  The axis is a bounded cardinal
// relationship token (+/-X or +/-Z), not a caller-authored world transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceContinuationAlignedPairedRouteEntryAtDecisionForwardEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& decisionSupport,
	const AiLevelSpatialTransform& approachSupport,
	float entrySide,
	float pairGap,
	float edgeInset,
	float branchYawRadians,
	float decisionOverlap,
	const DirectX::XMFLOAT2& continuationLocalAxisXZ);

// Extends one continuation from a locally rotated entry while restoring the
// continuation's orientation to a declared reference support frame.  This
// localizes a route-choice turnout: the entry may communicate a branch yaw,
// but unrelated downstream stateful gates and completion structures do not
// inherit that yaw.  Both axes are relationship tokens; no world transform is
// supplied by the caller.
AiLevelSpatialOperatorProposal
AiLevelPreviewExtendFaceAlignedToReferenceFrame(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& anchor,
	const AiLevelSpatialTransform& referenceFrame,
	const DirectX::XMFLOAT2& continuationLocalAxisXZ,
	float gap);

// Places a semantic signal on a support surface and derives the smallest
// uniformly scaled transform expected to satisfy a bounded screen-area budget
// from a declared observation support. The result still requires Fresh
// engine-native projection/visibility validation; this operator only prevents
// the Agent from guessing world scale from map-specific coordinates.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceVisibilityCalibratedSignalOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& observationSupport,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float edgeInset,
	float eyeHeightMeters,
	float minimumProjectedAreaRatio);

// Extends the visibility-budget operator with one explicit, graph-bound
// occluder relationship. The signal remains supported by its declared surface,
// while the kernel derives the minimum height needed for the signal centerline
// to clear the occluder from the declared observation support. This is only a
// deterministic construction precondition: Fresh Runtime LOS/screen evidence
// must still prove that a limited-information Actor can observe the cue.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceVisibilityCalibratedSignalOnSurfaceV2(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& observationSupport,
	const AiLevelSpatialTransform& occluder,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float edgeInset,
	float eyeHeightMeters,
	float minimumProjectedAreaRatio,
	float minimumCenterlineClearanceMeters);

// Places a larger subject on a smaller horizontal support while bounding the
// overhang on every X/Z side. This supports cap/platform construction without
// asking the caller to calculate a final transform.
AiLevelSpatialOperatorProposal AiLevelPreviewPlaceOverhangOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float maximumOverhang);

// Places a wall/boundary segment on one cardinal edge of a horizontal
// support. The caller chooses the semantic edge, segment length, tangent
// offset and thickness; the kernel derives world position, yaw and the
// edge-aligned scale. A zero segment length fills the available support edge.
// This is the composable primitive used by room/corridor/threshold mechanisms;
// it does not author a complete room by itself.
AiLevelSpatialOperatorProposal AiLevelPreviewPlaceBoundaryOnSurfaceEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float localEdgeDirectionX,
	float localEdgeDirectionZ,
	float normalizedTangentOffset,
	float segmentLength,
	float thickness,
	float cornerInset);

// Places a shelter segment on the support edge facing a declared threat.
// The kernel transforms the threat direction into support-local space and
// selects the first rectangle edge intersected by the threat ray before
// delegating to the bounded edge-placement primitive. The caller supplies
// semantic relationships and dimensions, but never guesses the final edge
// direction or world transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThreatRelativeShelterOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	float segmentLength,
	float thickness,
	float cornerInset);

// Evolves the threat-facing edge shelter for corridor exits where a wall on
// the edge itself would block the declared continuation. The kernel keeps a
// minimum tangent opening, places the shelter inward as a baffle, and derives
// which side remains open from the threat/continuation relationship. This is
// still relation driven: callers do not provide an edge, yaw, or transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThreatRelativeShelterOnSurfaceV2(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	const AiLevelSpatialTransform& continuationTarget,
	float segmentLength,
	float thickness,
	float cornerInset,
	float minimumRouteOpening,
	float inwardInset);

// Places a full continuation-aligned screen on the threat-facing lateral
// edge of a support. Unlike the local threat-facing baffle above, this
// operator derives its tangent from the declared downstream support so the
// screen protects the route volume instead of merely intersecting one threat
// ray. The caller supplies semantic relationships and bounded dimensions;
// the kernel derives the side, yaw, length and final world transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceContinuationAlignedThreatScreenOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	const AiLevelSpatialTransform& continuationTarget,
	float segmentLength,
	float thickness,
	float cornerInset,
	float minimumRouteOpening);

// Topology-preserving revision of the continuation-aligned screen. The
// predecessor and continuation must describe a through-route across the
// support. This prevents a threat-facing side screen from occupying the
// support edge that is itself the route entrance.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceTopologyPreservingContinuationAlignedThreatScreenOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	const AiLevelSpatialTransform& routeEntryTarget,
	const AiLevelSpatialTransform& continuationTarget,
	float segmentLength,
	float thickness,
	float cornerInset,
	float minimumRouteOpening);

// Places one side of a threshold wall on a cardinal support edge. The
// opening center is projected from a relation target instead of being fixed
// at the support center; this keeps an exit aperture aligned with the actual
// downstream support while the kernel derives the final segment transform.
AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceBoundaryThresholdSegmentOnSurfaceEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& openingTarget,
	float localEdgeDirectionX,
	float localEdgeDirectionZ,
	float segmentSide,
	float openingWidth,
	float thickness,
	float cornerInset);

// Covers a horizontal support with a ceiling while preserving a declared
// clear height above its top surface. The support footprint determines the
// ceiling footprint; the Agent selects only clearance, thickness and inset.
AiLevelSpatialOperatorProposal AiLevelPreviewPlaceCeilingOverSupport(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float clearHeight,
	float thickness,
	float edgeInset);

// Extends a subject from one local X/Z face of an existing anchor. The caller
// chooses a semantic direction, while the kernel derives face contact,
// alignment, rotation and the final world-space position.
AiLevelSpatialOperatorProposal AiLevelPreviewExtendFaceAligned(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& anchor,
	float localDirectionX,
	float localDirectionZ,
	float gap);
