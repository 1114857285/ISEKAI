#include "AiLevelSpatialAuthoringKernel.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace {
	constexpr float kPi = 3.14159265358979323846f;
	constexpr float kEpsilon = 0.0001f;

	bool Finite3(const DirectX::XMFLOAT3& value) {
		return std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z);
	}

	float Distance3(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		const float dx = a.x - b.x;
		const float dy = a.y - b.y;
		const float dz = a.z - b.z;
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	}

	float DistanceXZ(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		const float dx = a.x - b.x;
		const float dz = a.z - b.z;
		return std::sqrt(dx * dx + dz * dz);
	}

	float PointToSegmentDistanceXZ(
		const DirectX::XMFLOAT3& point,
		const DirectX::XMFLOAT3& start,
		const DirectX::XMFLOAT3& end) {
		const float dx = end.x - start.x;
		const float dz = end.z - start.z;
		const float lengthSquared = dx * dx + dz * dz;
		if (lengthSquared <= kEpsilon) {
			return DistanceXZ(point, start);
		}
		const float projection =
			((point.x - start.x) * dx + (point.z - start.z) * dz) /
			lengthSquared;
		const float t = (std::max)(0.0f, (std::min)(1.0f, projection));
		const DirectX::XMFLOAT3 closest = {
			start.x + dx * t,
			point.y,
			start.z + dz * t
		};
		return DistanceXZ(point, closest);
	}

	float WrapAngle(float value) {
		while (value > kPi) value -= 2.0f * kPi;
		while (value < -kPi) value += 2.0f * kPi;
		return value;
	}

	float RotationDistance(
		const DirectX::XMFLOAT3& a,
		const DirectX::XMFLOAT3& b) {
		const float dx = WrapAngle(a.x - b.x);
		const float dy = WrapAngle(a.y - b.y);
		const float dz = WrapAngle(a.z - b.z);
		return std::sqrt(dx * dx + dy * dy + dz * dz);
	}

	void FinalizeTransformErrors(AiLevelSpatialOperatorProposal& result) {
		result.positionErrorBefore =
			Distance3(result.before.position, result.after.position);
		result.rotationErrorBeforeRadians =
			RotationDistance(
				result.before.rotationEulerRadians,
				result.after.rotationEulerRadians);
		result.scaleErrorBefore =
			Distance3(result.before.scale, result.after.scale);
		result.positionErrorAfter = 0.0f;
		result.rotationErrorAfterRadians = 0.0f;
		result.scaleErrorAfter = 0.0f;
		result.translationDistance = result.positionErrorBefore;
		result.relationErrorBefore = (std::max)(
			result.positionErrorBefore,
			(std::max)(
				result.rotationErrorBeforeRadians,
				result.scaleErrorBefore));
		result.relationErrorAfter = 0.0f;
		result.relationSatisfiedBefore =
			result.positionErrorBefore <= 0.05f &&
			result.rotationErrorBeforeRadians <= 0.01f &&
			result.scaleErrorBefore <= 0.05f;
		result.relationSatisfiedAfter = true;
	}

	AiLevelSpatialOperatorProposal Failure(
		const char* operatorId,
		const char* reasonCode,
		const char* relationKind,
		const AiLevelSpatialTransform& source) {
		AiLevelSpatialOperatorProposal result;
		result.operatorId = operatorId ? operatorId : "";
		result.reasonCode = reasonCode ? reasonCode : "spatial_operator_failed";
		result.relationKind = relationKind ? relationKind : "";
		result.before = source;
		result.after = source;
		return result;
	}

	DirectX::XMFLOAT3 LocalXZToWorld(
		const DirectX::XMFLOAT3& local,
		const AiLevelSpatialTransform& transform) {
		const float cosine = std::cos(transform.rotationEulerRadians.y);
		const float sine = std::sin(transform.rotationEulerRadians.y);
		return {
			transform.position.x + cosine * local.x + sine * local.z,
			transform.position.y + local.y,
			transform.position.z - sine * local.x + cosine * local.z
		};
	}

	struct SupportInterfaceRelation {
		bool valid = false;
		bool normalAlongX = false;
		float inwardSign = 0.0f;
		float destinationNormalHalf = 0.0f;
		float destinationTangentHalf = 0.0f;
		float sharedTangentMinimum = 0.0f;
		float sharedTangentMaximum = 0.0f;
	};

	SupportInterfaceRelation ResolveSupportInterfaceRelation(
		const AiLevelSpatialTransform& destination,
		const AiLevelSpatialTransform& approach) {
		SupportInterfaceRelation result;
		if (!Finite3(destination.position) || !Finite3(destination.scale) ||
			!Finite3(approach.position) || !Finite3(approach.scale) ||
			std::fabs(destination.rotationEulerRadians.x) > 0.02f ||
			std::fabs(destination.rotationEulerRadians.z) > 0.02f ||
			std::fabs(approach.rotationEulerRadians.x) > 0.02f ||
			std::fabs(approach.rotationEulerRadians.z) > 0.02f) {
			return result;
		}
		float relativeYaw = WrapAngle(
			approach.rotationEulerRadians.y -
				destination.rotationEulerRadians.y);
		// A support rectangle has the same horizontal axes after a 180-degree
		// yaw.  Reduce the relative orientation to the smallest unsigned OBB
		// axis angle before projecting its extents.  The earlier 45-degree
		// rejection made dependent threshold mechanisms fail whenever a route
		// entry deliberately aligned a local X axis with its continuation (for
		// example, a 67.5-degree entry relative to the decision support), even
		// though the SAT below could prove a valid, level overlap.  This keeps
		// the hard geometric checks and removes that cardinal-only assumption.
		if (relativeYaw > kPi * 0.5f) {
			relativeYaw -= kPi;
		}
		else if (relativeYaw < -kPi * 0.5f) {
			relativeYaw += kPi;
		}

		const float cosine =
			std::cos(destination.rotationEulerRadians.y);
		const float sine =
			std::sin(destination.rotationEulerRadians.y);
		const float worldX =
			approach.position.x - destination.position.x;
		const float worldZ =
			approach.position.z - destination.position.z;
		const float approachLocalX =
			cosine * worldX - sine * worldZ;
		const float approachLocalZ =
			sine * worldX + cosine * worldZ;
		const float absoluteX = std::fabs(approachLocalX);
		const float absoluteZ = std::fabs(approachLocalZ);
		const float destinationHalfX =
			std::fabs(destination.scale.x) * 0.5f;
		const float destinationHalfZ =
			std::fabs(destination.scale.z) * 0.5f;
		const float approachSourceHalfX =
			std::fabs(approach.scale.x) * 0.5f;
		const float approachSourceHalfZ =
			std::fabs(approach.scale.z) * 0.5f;
		const float relativeCosine = std::fabs(std::cos(relativeYaw));
		const float relativeSine = std::fabs(std::sin(relativeYaw));
		const float approachHalfX =
			relativeCosine * approachSourceHalfX +
			relativeSine * approachSourceHalfZ;
		const float approachHalfZ =
			relativeSine * approachSourceHalfX +
			relativeCosine * approachSourceHalfZ;
		const bool rotatedInterface = std::fabs(relativeYaw) > 0.02f;
		const float maximumNormalOverlapX = rotatedInterface
			? (std::min)(destinationHalfX, approachHalfX) * 0.99f
			: 0.75f;
		const float maximumNormalOverlapZ = rotatedInterface
			? (std::min)(destinationHalfZ, approachHalfZ) * 0.99f
			: 0.75f;

		// Projected AABB depth in the destination frame is not a valid OBB
		// penetration measure when a small route entry meets a much wider
		// decision support at a yaw.  Use the four horizontal SAT axes for
		// connection and penetration, then keep the destination frame only
		// for deterministic threshold placement.
		const float destinationAxisXx = cosine;
		const float destinationAxisXz = -sine;
		const float destinationAxisZx = sine;
		const float destinationAxisZz = cosine;
		const float approachCosine =
			std::cos(approach.rotationEulerRadians.y);
		const float approachSine =
			std::sin(approach.rotationEulerRadians.y);
		const float approachAxisXx = approachCosine;
		const float approachAxisXz = -approachSine;
		const float approachAxisZx = approachSine;
		const float approachAxisZz = approachCosine;
		const auto separationOnAxis =
			[&](float axisX, float axisZ) {
				const float destinationRadius =
					destinationHalfX * std::fabs(
						axisX * destinationAxisXx +
						axisZ * destinationAxisXz) +
					destinationHalfZ * std::fabs(
						axisX * destinationAxisZx +
						axisZ * destinationAxisZz);
				const float approachRadius =
					approachSourceHalfX * std::fabs(
						axisX * approachAxisXx +
						axisZ * approachAxisXz) +
					approachSourceHalfZ * std::fabs(
						axisX * approachAxisZx +
						axisZ * approachAxisZz);
				return std::fabs(axisX * worldX + axisZ * worldZ) -
					(destinationRadius + approachRadius);
			};
		const float separationDestinationX = separationOnAxis(
			destinationAxisXx,
			destinationAxisXz);
		const float separationDestinationZ = separationOnAxis(
			destinationAxisZx,
			destinationAxisZz);
		const float separationApproachX = separationOnAxis(
			approachAxisXx,
			approachAxisXz);
		const float separationApproachZ = separationOnAxis(
			approachAxisZx,
			approachAxisZz);
		const float maximumSeparation = (std::max)(
			(std::max)(separationDestinationX, separationDestinationZ),
			(std::max)(separationApproachX, separationApproachZ));
		if (maximumSeparation > 0.75f) {
			return result;
		}

		// A valid route entry may occupy an offset slot on a much wider
		// decision support.  Center-vector angle is therefore not a stable
		// interface test.  Select the axis whose actual opposing faces meet,
		// while requiring overlap on the tangent axis.
		const float normalizedCenterX = absoluteX /
			(std::max)(destinationHalfX + approachHalfX, kEpsilon);
		const float normalizedCenterZ = absoluteZ /
			(std::max)(destinationHalfZ + approachHalfZ, kEpsilon);
		result.normalAlongX = normalizedCenterX > normalizedCenterZ;
		const float approachNormal =
			result.normalAlongX ? approachLocalX : approachLocalZ;
		const float approachTangent =
			result.normalAlongX ? approachLocalZ : approachLocalX;
		result.inwardSign = approachNormal < 0.0f ? 1.0f : -1.0f;
		result.destinationNormalHalf = result.normalAlongX
			? std::fabs(destination.scale.x) * 0.5f
			: std::fabs(destination.scale.z) * 0.5f;
		result.destinationTangentHalf = result.normalAlongX
			? std::fabs(destination.scale.z) * 0.5f
			: std::fabs(destination.scale.x) * 0.5f;
		// approachHalfX / approachHalfZ are the approach OBB projected into
		// the destination support frame.  Reusing the unrotated local scale
		// here would accept the interface candidate above, then reject that
		// same interface during the final gap/overlap calculation whenever a
		// route entry diverges from its decision support.
		const float approachTangentHalf = result.normalAlongX
			? approachHalfZ
			: approachHalfX;
		const float maximumNormalOverlap = result.normalAlongX
			? maximumNormalOverlapX
			: maximumNormalOverlapZ;
		const bool horizontalObbsOverlap = maximumSeparation <= 0.0f;
		const float minimumPenetration = horizontalObbsOverlap
			? (std::min)(
				(std::min)(
					-separationDestinationX,
					-separationDestinationZ),
				(std::min)(
					-separationApproachX,
					-separationApproachZ))
			: 0.0f;
		if (horizontalObbsOverlap &&
			minimumPenetration > maximumNormalOverlap) {
			return result;
		}

		result.sharedTangentMinimum = (std::max)(
			-result.destinationTangentHalf,
			approachTangent - approachTangentHalf);
		result.sharedTangentMaximum = (std::min)(
			result.destinationTangentHalf,
			approachTangent + approachTangentHalf);
		const float destinationTop =
			destination.position.y +
			std::fabs(destination.scale.y) * 0.5f;
		const float approachTop =
			approach.position.y +
			std::fabs(approach.scale.y) * 0.5f;
		if (result.sharedTangentMaximum -
				result.sharedTangentMinimum <= kEpsilon ||
			std::fabs(destinationTop - approachTop) > 0.60f) {
			return SupportInterfaceRelation{};
		}
		result.valid = true;
		return result;
	}
}

AiLevelSpatialOperatorProposal AiLevelPreviewFitRevealOccluderToSightline(
	const AiLevelSpatialTransform& occluder,
	const DirectX::XMFLOAT3& preRevealViewpoint,
	const DirectX::XMFLOAT3& landmarkCenter,
	float maximumTranslation) {
	static constexpr const char* kOperator =
		"fit_reveal_occluder_to_sightline.v0.1";
	static constexpr const char* kRelation =
		"occluder_center_on_pre_reveal_landmark_sightline_xz";
	if (!Finite3(occluder.position) || !Finite3(occluder.scale) ||
		!Finite3(preRevealViewpoint) || !Finite3(landmarkCenter) ||
		!std::isfinite(maximumTranslation) || maximumTranslation <= 0.0f) {
		return Failure(kOperator, "non_finite_or_invalid_input", kRelation, occluder);
	}

	const float sightlineDz = landmarkCenter.z - preRevealViewpoint.z;
	if (std::fabs(sightlineDz) <= kEpsilon) {
		return Failure(kOperator, "sightline_has_no_z_span", kRelation, occluder);
	}
	const float t = (occluder.position.z - preRevealViewpoint.z) / sightlineDz;
	if (t <= 0.0f || t >= 1.0f) {
		return Failure(
			kOperator,
			"occluder_not_between_pre_reveal_and_landmark",
			kRelation,
			occluder);
	}

	const float expectedX =
		preRevealViewpoint.x + (landmarkCenter.x - preRevealViewpoint.x) * t;
	AiLevelSpatialOperatorProposal result;
	result.operatorId = kOperator;
	result.relationKind = kRelation;
	result.before = occluder;
	result.after = occluder;
	result.relationErrorBefore = std::fabs(occluder.position.x - expectedX);
	result.positionErrorBefore = result.relationErrorBefore;
	result.after.position.x = expectedX;
	result.translationDistance = std::fabs(result.after.position.x - occluder.position.x);
	result.relationErrorAfter = 0.0f;
	result.positionErrorAfter = 0.0f;
	const float halfWidth = std::max(0.05f, std::fabs(occluder.scale.x) * 0.5f);
	result.relationSatisfiedBefore = result.relationErrorBefore <= halfWidth;
	result.relationSatisfiedAfter = true;
	if (result.translationDistance > maximumTranslation) {
		result.reasonCode = "translation_budget_exceeded";
		result.after = result.before;
		result.relationErrorAfter = result.relationErrorBefore;
		result.relationSatisfiedAfter = result.relationSatisfiedBefore;
		return result;
	}
	result.valid = true;
	result.reasonCode = result.translationDistance <= kEpsilon
		? "already_satisfies_relation"
		: "proposal_ready";
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewPlaceSightlineOccluderBetween(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& sourceSurfaceTop,
	const AiLevelSpatialTransform& informationTarget,
	float sightlineFraction,
	float eyeHeightMeters) {
	static constexpr const char* kOperator =
		"place_sightline_occluder_between.v0.1";
	static constexpr const char* kRelation =
		"physical_occluder_covers_source_to_information_sightline";
	if (!Finite3(source.position) ||
		!Finite3(source.scale) ||
		!Finite3(sourceSurfaceTop) ||
		!Finite3(informationTarget.position) ||
		!Finite3(informationTarget.scale) ||
		!std::isfinite(sightlineFraction) ||
		!std::isfinite(eyeHeightMeters) ||
		sightlineFraction < 0.15f ||
		sightlineFraction > 0.85f ||
		eyeHeightMeters < 1.0f ||
		eyeHeightMeters > 2.2f ||
		std::fabs(source.scale.x) < 0.25f ||
		std::fabs(source.scale.y) < 0.5f ||
		std::fabs(source.scale.z) < 0.1f ||
		std::fabs(informationTarget.scale.y) < 0.1f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_sightline_occluder_input",
			kRelation,
			source);
	}
	const DirectX::XMFLOAT3 sourceEye = {
		sourceSurfaceTop.x,
		sourceSurfaceTop.y + eyeHeightMeters,
		sourceSurfaceTop.z
	};
	const DirectX::XMFLOAT3 informationTargetCenter =
		informationTarget.position;
	const DirectX::XMFLOAT3 sightline = {
		informationTargetCenter.x - sourceEye.x,
		informationTargetCenter.y - sourceEye.y,
		informationTargetCenter.z - sourceEye.z
	};
	const float horizontalLength =
		std::sqrt(
			sightline.x * sightline.x +
			sightline.z * sightline.z);
	if (horizontalLength <= 1.0f) {
		return Failure(
			kOperator,
			"information_sightline_span_too_small",
			kRelation,
			source);
	}
	const float targetTopY =
		informationTarget.position.y +
		std::fabs(informationTarget.scale.y) * 0.5f;
	const float targetBottomY =
		informationTarget.position.y -
		std::fabs(informationTarget.scale.y) * 0.5f;
	const float upperCoverageY =
		sourceEye.y +
		(targetTopY - sourceEye.y) *
			sightlineFraction;
	const float lowerCoverageY =
		sourceEye.y +
		(targetBottomY - sourceEye.y) *
			sightlineFraction;
	const float wallBottomY =
		sourceSurfaceTop.y;
	if (lowerCoverageY <
		wallBottomY - 0.25f) {
		return Failure(
			kOperator,
			"occluder_bottom_cannot_cover_target_bounds",
			kRelation,
			source);
	}
	const float derivedWallHeight =
		(std::max)(
			std::fabs(source.scale.y),
			upperCoverageY - wallBottomY + 0.25f);

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		sourceEye.x + sightline.x * sightlineFraction,
		wallBottomY + derivedWallHeight * 0.5f,
		sourceEye.z + sightline.z * sightlineFraction
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(sightline.x, sightline.z),
		0.0f
	};
	result.after.scale.y =
		derivedWallHeight;
	result.derivedLength = horizontalLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceSightlineOccluderForSourceEnvelope(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& sourceSupport,
	const DirectX::XMFLOAT3& sourceSurfaceTop,
	const AiLevelSpatialTransform& informationTarget,
	float sightlineFraction,
	float eyeHeightMeters) {
	static constexpr const char* kOperator =
		"place_sightline_occluder_between.v0.2";
	static constexpr const char* kRelation =
		"physical_occluder_covers_source_envelope_to_information_sightline";
	if (!Finite3(source.position) ||
		!Finite3(source.scale) ||
		!Finite3(sourceSupport.position) ||
		!Finite3(sourceSupport.scale) ||
		!Finite3(sourceSurfaceTop) ||
		!Finite3(informationTarget.position) ||
		!Finite3(informationTarget.scale) ||
		!std::isfinite(sightlineFraction) ||
		!std::isfinite(eyeHeightMeters) ||
		sightlineFraction < 0.15f ||
		sightlineFraction > 0.85f ||
		eyeHeightMeters < 1.0f ||
		eyeHeightMeters > 2.2f ||
		std::fabs(source.scale.x) < 0.25f ||
		std::fabs(source.scale.y) < 0.5f ||
		std::fabs(source.scale.z) < 0.1f ||
		std::fabs(sourceSupport.scale.x) < 0.25f ||
		std::fabs(sourceSupport.scale.z) < 0.25f ||
		std::fabs(informationTarget.scale.y) < 0.1f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_source_envelope_occluder_input",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 sourceEye = {
		sourceSurfaceTop.x,
		sourceSurfaceTop.y + eyeHeightMeters,
		sourceSurfaceTop.z
	};
	const DirectX::XMFLOAT3 targetCenter = informationTarget.position;
	const DirectX::XMFLOAT3 centerSightline = {
		targetCenter.x - sourceEye.x,
		targetCenter.y - sourceEye.y,
		targetCenter.z - sourceEye.z
	};
	const float horizontalLength = std::sqrt(
		centerSightline.x * centerSightline.x +
		centerSightline.z * centerSightline.z);
	if (horizontalLength <= 1.0f) {
		return Failure(
			kOperator,
			"information_sightline_span_too_small",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 forward = {
		centerSightline.x / horizontalLength,
		0.0f,
		centerSightline.z / horizontalLength
	};
	const DirectX::XMFLOAT3 right = {
		forward.z,
		0.0f,
		-forward.x
	};
	const DirectX::XMFLOAT3 planeCenter = {
		sourceEye.x + centerSightline.x * sightlineFraction,
		sourceEye.y + centerSightline.y * sightlineFraction,
		sourceEye.z + centerSightline.z * sightlineFraction
	};
	const float sourceRadius = 0.5f * std::sqrt(
		sourceSupport.scale.x * sourceSupport.scale.x +
		sourceSupport.scale.z * sourceSupport.scale.z);
	const float targetRadius = 0.5f * std::sqrt(
		informationTarget.scale.x * informationTarget.scale.x +
		informationTarget.scale.z * informationTarget.scale.z);
	const float targetTopY =
		targetCenter.y + std::fabs(informationTarget.scale.y) * 0.5f;
	const float targetBottomY =
		targetCenter.y - std::fabs(informationTarget.scale.y) * 0.5f;
	const float wallBottomY = sourceSurfaceTop.y;

	float maximumRightDistance = 0.0f;
	float maximumCoverageY = wallBottomY;
	float minimumCoverageY = wallBottomY;
	static constexpr int kSourceSampleCount = 16;
	for (int sourceIndex = 0;
		sourceIndex < kSourceSampleCount;
		++sourceIndex) {
		const float angle =
			DirectX::XM_2PI *
			static_cast<float>(sourceIndex) /
			static_cast<float>(kSourceSampleCount);
		const DirectX::XMFLOAT3 envelopeEye = {
			sourceEye.x + std::cos(angle) * sourceRadius,
			sourceEye.y,
			sourceEye.z + std::sin(angle) * sourceRadius
		};
		for (int horizontalSign = -1;
			horizontalSign <= 1;
			horizontalSign += 2) {
			for (int verticalIndex = 0;
				verticalIndex < 2;
				++verticalIndex) {
				const float targetY =
					verticalIndex == 0 ? targetBottomY : targetTopY;
				const DirectX::XMFLOAT3 targetSample = {
					targetCenter.x +
						right.x * targetRadius *
						static_cast<float>(horizontalSign),
					targetY,
					targetCenter.z +
						right.z * targetRadius *
						static_cast<float>(horizontalSign)
				};
				const DirectX::XMFLOAT3 ray = {
					targetSample.x - envelopeEye.x,
					targetSample.y - envelopeEye.y,
					targetSample.z - envelopeEye.z
				};
				const float denominator =
					ray.x * forward.x + ray.z * forward.z;
				const float numerator =
					(planeCenter.x - envelopeEye.x) * forward.x +
					(planeCenter.z - envelopeEye.z) * forward.z;
				if (denominator <= 0.25f) {
					return Failure(
						kOperator,
						"source_envelope_ray_does_not_cross_occluder_plane",
						kRelation,
						source);
				}
				const float rayFraction = numerator / denominator;
				if (rayFraction <= 0.0f || rayFraction >= 1.0f) {
					return Failure(
						kOperator,
						"source_envelope_crossing_outside_sightline",
						kRelation,
						source);
				}
				const DirectX::XMFLOAT3 crossing = {
					envelopeEye.x + ray.x * rayFraction,
					envelopeEye.y + ray.y * rayFraction,
					envelopeEye.z + ray.z * rayFraction
				};
				const float rightDistance = std::fabs(
					(crossing.x - planeCenter.x) * right.x +
					(crossing.z - planeCenter.z) * right.z);
				maximumRightDistance =
					(std::max)(maximumRightDistance, rightDistance);
				maximumCoverageY =
					(std::max)(maximumCoverageY, crossing.y);
				minimumCoverageY =
					(std::min)(minimumCoverageY, crossing.y);
			}
		}
	}
	if (minimumCoverageY < wallBottomY - 0.25f) {
		return Failure(
			kOperator,
			"occluder_bottom_cannot_cover_source_envelope_target_bounds",
			kRelation,
			source);
	}

	const float derivedWallWidth = (std::max)(
		std::fabs(source.scale.x),
		maximumRightDistance * 2.0f + 0.5f);
	const float derivedWallHeight = (std::max)(
		std::fabs(source.scale.y),
		maximumCoverageY - wallBottomY + 0.25f);
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		planeCenter.x,
		wallBottomY + derivedWallHeight * 0.5f,
		planeCenter.z
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(centerSightline.x, centerSightline.z),
		0.0f
	};
	result.after.scale.x = derivedWallWidth;
	result.after.scale.y = derivedWallHeight;
	result.derivedLength = horizontalLength;
	FinalizeTransformErrors(result);
	return result;
}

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
	bool includeRasterSilhouetteSafetyMargin,
	bool includeResidualGpuLeakSafetyMargin) {
	const char* kOperator = includeResidualGpuLeakSafetyMargin
		? "place_sightline_occluder_between.v0.5"
		: includeRasterSilhouetteSafetyMargin
			? "place_sightline_occluder_between.v0.4"
			: "place_sightline_occluder_between.v0.3";
	const char* kRelation = includeResidualGpuLeakSafetyMargin
		? "physical_occluder_covers_dual_source_envelopes_with_gpu_residual_margin"
		: includeRasterSilhouetteSafetyMargin
			? "physical_occluder_covers_dual_source_envelopes_with_raster_silhouette_margin"
			: "physical_occluder_covers_dual_source_envelopes_to_information_sightline";
	if (!Finite3(source.position) ||
		!Finite3(source.scale) ||
		!Finite3(primarySourceSupport.position) ||
		!Finite3(primarySourceSupport.scale) ||
		!Finite3(primarySourceSurfaceTop) ||
		!Finite3(secondarySourceSupport.position) ||
		!Finite3(secondarySourceSupport.scale) ||
		!Finite3(secondarySourceSurfaceTop) ||
		!Finite3(informationTarget.position) ||
		!Finite3(informationTarget.scale) ||
		!std::isfinite(sightlineFraction) ||
		!std::isfinite(eyeHeightMeters) ||
		sightlineFraction < 0.50f ||
		sightlineFraction > 0.98f ||
		eyeHeightMeters < 1.0f ||
		eyeHeightMeters > 2.2f ||
		std::fabs(source.scale.x) < 0.25f ||
		std::fabs(source.scale.y) < 0.5f ||
		std::fabs(source.scale.z) < 0.1f ||
		std::fabs(primarySourceSupport.scale.x) < 0.25f ||
		std::fabs(primarySourceSupport.scale.z) < 0.25f ||
		std::fabs(secondarySourceSupport.scale.x) < 0.25f ||
		std::fabs(secondarySourceSupport.scale.z) < 0.25f ||
		std::fabs(informationTarget.scale.y) < 0.1f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_dual_source_occluder_input",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 primaryEye = {
		primarySourceSurfaceTop.x,
		primarySourceSurfaceTop.y + eyeHeightMeters,
		primarySourceSurfaceTop.z
	};
	const DirectX::XMFLOAT3 targetCenter = informationTarget.position;
	const DirectX::XMFLOAT3 centerSightline = {
		targetCenter.x - primaryEye.x,
		targetCenter.y - primaryEye.y,
		targetCenter.z - primaryEye.z
	};
	const float horizontalLength = std::sqrt(
		centerSightline.x * centerSightline.x +
		centerSightline.z * centerSightline.z);
	if (horizontalLength <= 1.0f) {
		return Failure(
			kOperator,
			"information_sightline_span_too_small",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 forward = {
		centerSightline.x / horizontalLength,
		0.0f,
		centerSightline.z / horizontalLength
	};
	const DirectX::XMFLOAT3 right = {
		forward.z,
		0.0f,
		-forward.x
	};
	const DirectX::XMFLOAT3 planeCenter = {
		primaryEye.x + centerSightline.x * sightlineFraction,
		primaryEye.y + centerSightline.y * sightlineFraction,
		primaryEye.z + centerSightline.z * sightlineFraction
	};
	const float targetRadius = 0.5f * std::sqrt(
		informationTarget.scale.x * informationTarget.scale.x +
		informationTarget.scale.z * informationTarget.scale.z);
	const float targetTopY =
		targetCenter.y + std::fabs(informationTarget.scale.y) * 0.5f;
	const float targetBottomY =
		targetCenter.y - std::fabs(informationTarget.scale.y) * 0.5f;
	const float wallBottomY = (std::min)(
		primarySourceSurfaceTop.y,
		secondarySourceSurfaceTop.y);

	float minimumRightDistance =
		std::numeric_limits<float>::max();
	float maximumRightDistance =
		-std::numeric_limits<float>::max();
	float maximumCoverageY = wallBottomY;
	float minimumCoverageY = wallBottomY;
	bool sampledAnyCrossing = false;
	const auto sampleSourceEnvelope =
		[&](const AiLevelSpatialTransform& support,
			const DirectX::XMFLOAT3& surfaceTop) -> bool {
			const DirectX::XMFLOAT3 sourceEye = {
				surfaceTop.x,
				surfaceTop.y + eyeHeightMeters,
				surfaceTop.z
			};
			const float sourceRadius = 0.5f * std::sqrt(
				support.scale.x * support.scale.x +
				support.scale.z * support.scale.z);
			static constexpr int kSourceSampleCount = 16;
			for (int sourceIndex = 0;
				sourceIndex < kSourceSampleCount;
				++sourceIndex) {
				const float angle =
					DirectX::XM_2PI *
					static_cast<float>(sourceIndex) /
					static_cast<float>(kSourceSampleCount);
				const DirectX::XMFLOAT3 envelopeEye = {
					sourceEye.x + std::cos(angle) * sourceRadius,
					sourceEye.y,
					sourceEye.z + std::sin(angle) * sourceRadius
				};
				for (int horizontalSign = -1;
					horizontalSign <= 1;
					horizontalSign += 2) {
					for (int verticalIndex = 0;
						verticalIndex < 2;
						++verticalIndex) {
						const float targetY =
							verticalIndex == 0 ?
								targetBottomY :
								targetTopY;
						const DirectX::XMFLOAT3 targetSample = {
							targetCenter.x +
								right.x * targetRadius *
								static_cast<float>(horizontalSign),
							targetY,
							targetCenter.z +
								right.z * targetRadius *
								static_cast<float>(horizontalSign)
						};
						const DirectX::XMFLOAT3 ray = {
							targetSample.x - envelopeEye.x,
							targetSample.y - envelopeEye.y,
							targetSample.z - envelopeEye.z
						};
						const float denominator =
							ray.x * forward.x +
							ray.z * forward.z;
						const float numerator =
							(planeCenter.x - envelopeEye.x) *
								forward.x +
							(planeCenter.z - envelopeEye.z) *
								forward.z;
						if (denominator <= 0.25f) {
							return false;
						}
						const float rayFraction =
							numerator / denominator;
						if (rayFraction <= 0.0f ||
							rayFraction >= 1.0f) {
							return false;
						}
						const DirectX::XMFLOAT3 crossing = {
							envelopeEye.x + ray.x * rayFraction,
							envelopeEye.y + ray.y * rayFraction,
							envelopeEye.z + ray.z * rayFraction
						};
						const float rightDistance =
							(crossing.x - planeCenter.x) *
								right.x +
							(crossing.z - planeCenter.z) *
								right.z;
						minimumRightDistance = (std::min)(
							minimumRightDistance,
							rightDistance);
						maximumRightDistance = (std::max)(
							maximumRightDistance,
							rightDistance);
						maximumCoverageY = (std::max)(
							maximumCoverageY,
							crossing.y);
						minimumCoverageY = (std::min)(
							minimumCoverageY,
							crossing.y);
						sampledAnyCrossing = true;
					}
				}
			}
			return true;
		};
	if (!sampleSourceEnvelope(
			primarySourceSupport,
			primarySourceSurfaceTop) ||
		!sampleSourceEnvelope(
			secondarySourceSupport,
			secondarySourceSurfaceTop) ||
		!sampledAnyCrossing) {
		return Failure(
			kOperator,
			"dual_source_envelope_ray_does_not_cross_occluder_plane",
			kRelation,
			source);
	}
	if (minimumCoverageY < wallBottomY - 0.25f) {
		return Failure(
			kOperator,
			"occluder_bottom_cannot_cover_dual_source_target_bounds",
			kRelation,
			source);
	}

	const float coverageCenter =
		(minimumRightDistance + maximumRightDistance) * 0.5f;
	const float targetDimension = (std::max)(
		std::fabs(informationTarget.scale.x),
		(std::max)(
			std::fabs(informationTarget.scale.y),
			std::fabs(informationTarget.scale.z)));
	const float horizontalRasterSilhouetteSafetyMargin =
		includeRasterSilhouetteSafetyMargin ||
		includeResidualGpuLeakSafetyMargin
		? (std::max)(
			0.75f,
			(std::min)(
				1.5f,
				targetDimension * 0.2f))
		: 0.0f;
	const float verticalRasterSilhouetteSafetyMargin =
		includeResidualGpuLeakSafetyMargin
		? (std::max)(
			1.0f,
			(std::min)(
				2.5f,
				targetDimension * 0.4f))
		: horizontalRasterSilhouetteSafetyMargin;
	const float derivedWallWidth = (std::max)(
		std::fabs(source.scale.x),
		maximumRightDistance -
			minimumRightDistance +
			0.5f +
			horizontalRasterSilhouetteSafetyMargin * 2.0f);
	const float derivedWallHeight = (std::max)(
		std::fabs(source.scale.y),
		maximumCoverageY -
			wallBottomY +
			0.25f +
			verticalRasterSilhouetteSafetyMargin);
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		planeCenter.x + right.x * coverageCenter,
		wallBottomY + derivedWallHeight * 0.5f,
		planeCenter.z + right.z * coverageCenter
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(centerSightline.x, centerSightline.z),
		0.0f
	};
	result.after.scale.x = derivedWallWidth;
	result.after.scale.y = derivedWallHeight;
	result.derivedLength = horizontalLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewFitSpanBetweenPoints(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& start,
	const DirectX::XMFLOAT3& end,
	float width,
	float thickness) {
	static constexpr const char* kOperator = "fit_span_between_points.v0.1";
	static constexpr const char* kRelation = "span_endpoints_connected";
	if (!Finite3(source.position) || !Finite3(start) || !Finite3(end) ||
		!std::isfinite(width) || !std::isfinite(thickness) ||
		width <= 0.0f || thickness <= 0.0f) {
		return Failure(kOperator, "non_finite_or_invalid_input", kRelation, source);
	}
	const float horizontalLength = DistanceXZ(start, end);
	if (horizontalLength <= kEpsilon) {
		return Failure(kOperator, "span_endpoints_too_close", kRelation, source);
	}

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		(start.x + end.x) * 0.5f,
		(start.y + end.y) * 0.5f,
		(start.z + end.z) * 0.5f
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(end.x - start.x, end.z - start.z),
		0.0f
	};
	result.after.scale = { width, thickness, horizontalLength };
	result.derivedLength = horizontalLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewFitTopAlignedSpanBetweenPoints(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& startTopEdge,
	const DirectX::XMFLOAT3& endTopEdge,
	float width,
	float thickness) {
	static constexpr const char* kOperator =
		"fit_span_between_points.v0.2";
	static constexpr const char* kRelation =
		"span_top_surface_overlaps_support_edges";
	static constexpr float kEndpointOverlap = 0.5f;
	if (!Finite3(source.position) || !Finite3(startTopEdge) ||
		!Finite3(endTopEdge) || !std::isfinite(width) ||
		!std::isfinite(thickness) || width <= 0.0f ||
		thickness <= 0.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_input",
			kRelation,
			source);
	}
	if (std::fabs(startTopEdge.y - endTopEdge.y) > 0.05f) {
		return Failure(
			kOperator,
			"span_support_top_surfaces_not_coplanar",
			kRelation,
			source);
	}
	const float horizontalLength = DistanceXZ(startTopEdge, endTopEdge);
	if (horizontalLength <= kEpsilon) {
		return Failure(
			kOperator,
			"span_support_edges_too_close",
			kRelation,
			source);
	}

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		(startTopEdge.x + endTopEdge.x) * 0.5f,
		(startTopEdge.y + endTopEdge.y) * 0.5f - thickness * 0.5f,
		(startTopEdge.z + endTopEdge.z) * 0.5f
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(
			endTopEdge.x - startTopEdge.x,
			endTopEdge.z - startTopEdge.z),
		0.0f
	};
	result.after.scale = {
		width,
		thickness,
		horizontalLength + kEndpointOverlap * 2.0f
	};
	result.derivedLength =
		horizontalLength + kEndpointOverlap * 2.0f;
	result.derivedEndpointOverlap = kEndpointOverlap;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewConnectPlatformsWithRamp(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& lowerConnection,
	const DirectX::XMFLOAT3& upperConnection,
	float width,
	float thickness,
	float maximumSlopeRadians,
	float endpointOverlap,
	bool exactTopSurfaceSeam) {
	const bool overlapEnabled = endpointOverlap > kEpsilon;
	const char* kOperator = exactTopSurfaceSeam
		? "connect_platforms_with_ramp.v0.3"
		: (overlapEnabled
			? "connect_platforms_with_ramp.v0.2"
			: "connect_platforms_with_ramp.v0.1");
	const char* kRelation = exactTopSurfaceSeam
		? "ramp_top_surface_meets_platform_edges"
		: (overlapEnabled
			? "ramp_overlaps_platform_endpoints"
			: "ramp_connects_platform_endpoints");
	if (!Finite3(source.position) || !Finite3(lowerConnection) ||
		!Finite3(upperConnection) || !std::isfinite(width) ||
		!std::isfinite(thickness) || !std::isfinite(maximumSlopeRadians) ||
		!std::isfinite(endpointOverlap) ||
		width <= 0.0f || thickness <= 0.0f ||
		maximumSlopeRadians <= 0.0f || maximumSlopeRadians >= kPi * 0.5f ||
		endpointOverlap < 0.0f || endpointOverlap > 1.0f ||
		(exactTopSurfaceSeam && overlapEnabled)) {
		return Failure(kOperator, "non_finite_or_invalid_input", kRelation, source);
	}
	const float baseHorizontalLength = DistanceXZ(lowerConnection, upperConnection);
	const float heightDelta = upperConnection.y - lowerConnection.y;
	if (baseHorizontalLength <= kEpsilon) {
		return Failure(kOperator, "ramp_horizontal_span_too_small", kRelation, source);
	}
	DirectX::XMFLOAT3 rampLowerConnection = lowerConnection;
	DirectX::XMFLOAT3 rampUpperConnection = upperConnection;
	float horizontalLength = baseHorizontalLength;
	if (overlapEnabled || exactTopSurfaceSeam) {
		// Extend the relationship into both platform footprints instead of
		// extending the already-sloped cuboid beyond its connection line.
		// Extending the cuboid along local Z raises its high end above the
		// upper platform by sin(slope) * overlap, which becomes a real
		// CharacterVirtual blocker on steeper but otherwise legal ramps.
		const float directionX =
			(upperConnection.x - lowerConnection.x) / baseHorizontalLength;
		const float directionZ =
			(upperConnection.z - lowerConnection.z) / baseHorizontalLength;
		rampLowerConnection.x -= directionX * endpointOverlap;
		rampLowerConnection.z -= directionZ * endpointOverlap;
		rampUpperConnection.x += directionX * endpointOverlap;
		rampUpperConnection.z += directionZ * endpointOverlap;
		horizontalLength += endpointOverlap * 2.0f;
	}
	const float pitch = -std::atan2(heightDelta, horizontalLength);
	if (std::fabs(pitch) > maximumSlopeRadians) {
		return Failure(kOperator, "ramp_slope_budget_exceeded", kRelation, source);
	}

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		(rampLowerConnection.x + rampUpperConnection.x) * 0.5f,
		(rampLowerConnection.y + rampUpperConnection.y) * 0.5f,
		(rampLowerConnection.z + rampUpperConnection.z) * 0.5f
	};
	result.after.rotationEulerRadians = {
		pitch,
		std::atan2(
			rampUpperConnection.x - rampLowerConnection.x,
			rampUpperConnection.z - rampLowerConnection.z),
		0.0f
	};
	if (overlapEnabled || exactTopSurfaceSeam) {
		// The connection points describe the walkable top surfaces of the two
		// platforms.  A ramp centered directly on that line places its local
		// top plane above both connection points and can turn the destination
		// platform edge into a capsule blocker. v0.2 aligns the ramp's top
		// plane but keeps its historical footprint overlap. v0.3 instead uses
		// the exact platform edges as its top-face endpoints so the overlap
		// extension cannot leave a residual vertical lip.
		const float yaw = result.after.rotationEulerRadians.y;
		const float halfThickness = thickness * 0.5f;
		const DirectX::XMFLOAT3 rotatedLocalTopNormal = {
			std::sin(yaw) * std::sin(pitch),
			std::cos(pitch),
			std::cos(yaw) * std::sin(pitch)
		};
		result.after.position.x -=
			rotatedLocalTopNormal.x * halfThickness;
		result.after.position.y -=
			rotatedLocalTopNormal.y * halfThickness;
		result.after.position.z -=
			rotatedLocalTopNormal.z * halfThickness;
		result.derivedTopSurfaceAlignmentApplied = true;
	}
	result.after.scale = {
		width,
		thickness,
		std::sqrt(horizontalLength * horizontalLength + heightDelta * heightDelta)
	};
	result.derivedLength = result.after.scale.z;
	result.derivedSlopeRadians = std::fabs(pitch);
	result.derivedEndpointOverlap = endpointOverlap;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRampApproachSupportWithSlopeBudget(
	const AiLevelSpatialTransform& source,
	const DirectX::XMFLOAT3& lowerConnection,
	const DirectX::XMFLOAT3& upperConnection,
	float width,
	float thickness,
	float maximumSlopeRadians,
	float lowerSupportOverlap) {
	static constexpr const char* kOperator =
		"place_ramp_approach_support_with_slope_budget.v0.1";
	static constexpr const char* kRelation =
		"lower_support_extension_reserves_declared_ramp_slope_run";
	if (!Finite3(source.position) || !Finite3(lowerConnection) ||
		!Finite3(upperConnection) || !std::isfinite(width) ||
		!std::isfinite(thickness) || !std::isfinite(maximumSlopeRadians) ||
		!std::isfinite(lowerSupportOverlap) || width <= 0.0f ||
		thickness <= 0.0f || maximumSlopeRadians <= 0.0f ||
		maximumSlopeRadians >= kPi * 0.5f || lowerSupportOverlap < 0.0f ||
		lowerSupportOverlap > 1.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_ramp_approach_input",
			kRelation,
			source);
	}

	const float horizontalSpan = DistanceXZ(lowerConnection, upperConnection);
	const float heightDelta = upperConnection.y - lowerConnection.y;
	if (horizontalSpan <= kEpsilon || heightDelta <= 0.10f) {
		return Failure(
			kOperator,
			"ramp_approach_requires_distinct_lower_and_upper_supports",
			kRelation,
			source);
	}
	const float requiredRampRun =
		heightDelta / std::tan(maximumSlopeRadians);
	const float approachLength = horizontalSpan - requiredRampRun;
	if (!std::isfinite(requiredRampRun) ||
		requiredRampRun <= 0.25f || approachLength <= 0.50f) {
		return Failure(
			kOperator,
			"ramp_slope_budget_consumes_available_approach_span",
			kRelation,
			source);
	}

	const float directionX =
		(upperConnection.x - lowerConnection.x) / horizontalSpan;
	const float directionZ =
		(upperConnection.z - lowerConnection.z) / horizontalSpan;
	const DirectX::XMFLOAT3 start = {
		lowerConnection.x - directionX * lowerSupportOverlap,
		lowerConnection.y,
		lowerConnection.z - directionZ * lowerSupportOverlap
	};
	const DirectX::XMFLOAT3 end = {
		lowerConnection.x + directionX * approachLength,
		lowerConnection.y,
		lowerConnection.z + directionZ * approachLength
	};

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		(start.x + end.x) * 0.5f,
		lowerConnection.y - thickness * 0.5f,
		(start.z + end.z) * 0.5f
	};
	result.after.rotationEulerRadians = {
		0.0f,
		std::atan2(directionX, directionZ),
		0.0f
	};
	result.after.scale = {
		width,
		thickness,
		approachLength + lowerSupportOverlap
	};
	result.derivedLength = approachLength + lowerSupportOverlap;
	result.derivedSlopeRadians =
		std::atan2(heightDelta, requiredRampRun);
	result.derivedEndpointOverlap = lowerSupportOverlap;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewPlaceOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float edgeInset) {
	static constexpr const char* kOperator = "place_on_surface.v0.1";
	static constexpr const char* kRelation =
		"subject_supported_inside_horizontal_surface";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!std::isfinite(normalizedOffsetX) ||
		!std::isfinite(normalizedOffsetZ) ||
		!std::isfinite(edgeInset) ||
		std::fabs(normalizedOffsetX) > 1.0f ||
		std::fabs(normalizedOffsetZ) > 1.0f ||
		edgeInset < 0.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_surface_input",
			kRelation,
			source);
	}
	const float availableX =
		std::fabs(support.scale.x) * 0.5f -
		std::fabs(source.scale.x) * 0.5f - edgeInset;
	const float availableZ =
		std::fabs(support.scale.z) * 0.5f -
		std::fabs(source.scale.z) * 0.5f - edgeInset;
	if (availableX < -kEpsilon || availableZ < -kEpsilon) {
		return Failure(
			kOperator,
			"subject_footprint_exceeds_support_surface",
			kRelation,
			source);
	}
	const DirectX::XMFLOAT3 local = {
		normalizedOffsetX * (std::max)(0.0f, availableX),
		std::fabs(support.scale.y) * 0.5f +
			std::fabs(source.scale.y) * 0.5f,
		normalizedOffsetZ * (std::max)(0.0f, availableZ)
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	FinalizeTransformErrors(result);
	return result;
}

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
	float minimumCenterlineClearance) {
	static constexpr const char* kOperator =
		"place_portal_post_with_view_clearance.v0.1";
	static constexpr const char* kRelation =
		"portal_threshold_centerline_clears_competing_visual_object";
	const bool axisX =
		std::fabs(openingAxisX) >= 0.99f &&
		std::fabs(openingAxisZ) <= 0.01f;
	const bool axisZ =
		std::fabs(openingAxisZ) >= 0.99f &&
		std::fabs(openingAxisX) <= 0.01f;
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(viewerSupport.position) || !Finite3(viewerSupport.scale) ||
		!Finite3(competingObject.position) ||
		!std::isfinite(normalizedCenterOffsetX) ||
		!std::isfinite(normalizedCenterOffsetZ) ||
		!std::isfinite(viewerNormalizedOffsetX) ||
		!std::isfinite(viewerNormalizedOffsetZ) ||
		!std::isfinite(openingWidth) ||
		!std::isfinite(postSide) ||
		!std::isfinite(edgeInset) ||
		!std::isfinite(minimumCenterlineClearance) ||
		(!axisX && !axisZ) ||
		std::fabs(normalizedCenterOffsetX) > 1.0f ||
		std::fabs(normalizedCenterOffsetZ) > 1.0f ||
		std::fabs(viewerNormalizedOffsetX) > 1.0f ||
		std::fabs(viewerNormalizedOffsetZ) > 1.0f ||
		std::fabs(std::fabs(postSide) - 1.0f) > 0.01f ||
		openingWidth < 1.2f ||
		edgeInset < 0.0f ||
		minimumCenterlineClearance < 0.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f ||
		std::fabs(viewerSupport.rotationEulerRadians.x) > 0.02f ||
		std::fabs(viewerSupport.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_view_clearance_input",
			kRelation,
			source);
	}

	const float supportHalfX = std::fabs(support.scale.x) * 0.5f;
	const float supportHalfZ = std::fabs(support.scale.z) * 0.5f;
	const float postHalfX = std::fabs(source.scale.x) * 0.5f;
	const float postHalfZ = std::fabs(source.scale.z) * 0.5f;
	const float axisSupportHalf = axisX ? supportHalfX : supportHalfZ;
	const float axisPostHalf = axisX ? postHalfX : postHalfZ;
	const float offAxisSupportHalf = axisX ? supportHalfZ : supportHalfX;
	const float offAxisPostHalf = axisX ? postHalfZ : postHalfX;
	const float postCenterDistance = openingWidth * 0.5f + axisPostHalf;
	const float centerLimit =
		axisSupportHalf - axisPostHalf - edgeInset - postCenterDistance;
	const float offAxisAvailable =
		offAxisSupportHalf - offAxisPostHalf - edgeInset;
	if (centerLimit < -kEpsilon || offAxisAvailable < -kEpsilon) {
		return Failure(
			kOperator,
			"portal_frame_exceeds_support_surface",
			kRelation,
			source);
	}

	const float requestedAxisCenter =
		(axisX ? normalizedCenterOffsetX : normalizedCenterOffsetZ) *
		(std::max)(0.0f, centerLimit);
	const float fixedOffAxisCenter =
		(axisX ? normalizedCenterOffsetZ : normalizedCenterOffsetX) *
		(std::max)(0.0f, offAxisAvailable);
	const DirectX::XMFLOAT3 viewerLocal = {
		viewerNormalizedOffsetX *
			std::fabs(viewerSupport.scale.x) * 0.5f,
		std::fabs(viewerSupport.scale.y) * 0.5f + 1.55f,
		viewerNormalizedOffsetZ *
			std::fabs(viewerSupport.scale.z) * 0.5f
	};
	const DirectX::XMFLOAT3 viewer =
		LocalXZToWorld(viewerLocal, viewerSupport);

	float bestCenter = requestedAxisCenter;
	float bestClearance = -1.0f;
	float bestRequestedDistance = 0.0f;
	static constexpr int kCandidateCount = 41;
	for (int candidateIndex = 0;
		candidateIndex < kCandidateCount;
		++candidateIndex) {
		const float alpha =
			static_cast<float>(candidateIndex) /
			static_cast<float>(kCandidateCount - 1);
		const float center =
			-centerLimit + 2.0f * centerLimit * alpha;
		const DirectX::XMFLOAT3 portalCenterLocal = axisX
			? DirectX::XMFLOAT3{
				center,
				std::fabs(support.scale.y) * 0.5f,
				fixedOffAxisCenter }
			: DirectX::XMFLOAT3{
				fixedOffAxisCenter,
				std::fabs(support.scale.y) * 0.5f,
				center };
		const DirectX::XMFLOAT3 portalCenter =
			LocalXZToWorld(portalCenterLocal, support);
		const float clearance = PointToSegmentDistanceXZ(
			competingObject.position,
			viewer,
			portalCenter);
		const float requestedDistance =
			std::fabs(center - requestedAxisCenter);
		if (clearance > bestClearance + kEpsilon ||
			(std::fabs(clearance - bestClearance) <= kEpsilon &&
				requestedDistance < bestRequestedDistance)) {
			bestCenter = center;
			bestClearance = clearance;
			bestRequestedDistance = requestedDistance;
		}
	}
	if (bestClearance + kEpsilon < minimumCenterlineClearance) {
		AiLevelSpatialOperatorProposal result = Failure(
			kOperator,
			"view_clearance_budget_unreachable",
			kRelation,
			source);
		result.derivedViewCenterlineClearance = bestClearance;
		result.derivedPortalCenterShift =
			std::fabs(bestCenter - requestedAxisCenter);
		return result;
	}

	const float postAxisCenter =
		bestCenter + postSide * postCenterDistance;
	const DirectX::XMFLOAT3 postLocal = axisX
		? DirectX::XMFLOAT3{
			postAxisCenter,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			fixedOffAxisCenter }
		: DirectX::XMFLOAT3{
			fixedOffAxisCenter,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			postAxisCenter };
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(postLocal, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	result.derivedViewCenterlineClearance = bestClearance;
	result.derivedPortalCenterShift =
		std::fabs(bestCenter - requestedAxisCenter);
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThresholdPostAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float openingWidth,
	float postSide,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_threshold_post_at_support_interface.v0.1";
	static constexpr const char* kRelation =
		"threshold_post_derived_from_shared_support_interface";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!std::isfinite(openingWidth) || !std::isfinite(postSide) ||
		!std::isfinite(edgeInset) ||
		openingWidth < 1.2f ||
		std::fabs(std::fabs(postSide) - 1.0f) > 0.01f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_threshold_interface_input",
			kRelation,
			source);
	}
	const SupportInterfaceRelation interfaceRelation =
		ResolveSupportInterfaceRelation(
			destinationSupport,
			approachSupport);
	if (!interfaceRelation.valid) {
		return Failure(
			kOperator,
			"support_interface_not_cardinal_connected_or_level",
			kRelation,
			source);
	}

	const float postNormalHalf = interfaceRelation.normalAlongX
		? std::fabs(source.scale.x) * 0.5f
		: std::fabs(source.scale.z) * 0.5f;
	const float postTangentHalf = interfaceRelation.normalAlongX
		? std::fabs(source.scale.z) * 0.5f
		: std::fabs(source.scale.x) * 0.5f;
	const float usableMinimum =
		interfaceRelation.sharedTangentMinimum + edgeInset;
	const float usableMaximum =
		interfaceRelation.sharedTangentMaximum - edgeInset;
	const float usableWidth = usableMaximum - usableMinimum;
	const float requiredWidth =
		openingWidth + postTangentHalf * 2.0f;
	if (usableWidth + kEpsilon < requiredWidth ||
		interfaceRelation.destinationNormalHalf + kEpsilon <
			postNormalHalf + edgeInset) {
		return Failure(
			kOperator,
			"threshold_opening_does_not_fit_shared_interface",
			kRelation,
			source);
	}

	const float sharedCenter =
		(usableMinimum + usableMaximum) * 0.5f;
	const float tangent =
		sharedCenter +
		postSide * (openingWidth * 0.5f + postTangentHalf);
	const float normal =
		-interfaceRelation.inwardSign *
		(interfaceRelation.destinationNormalHalf -
			postNormalHalf - edgeInset);
	DirectX::XMFLOAT3 local = {};
	if (interfaceRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(destinationSupport.scale.y) * 0.5f +
		std::fabs(source.scale.y) * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position =
		LocalXZToWorld(local, destinationSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		destinationSupport.rotationEulerRadians.y,
		0.0f
	};
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThresholdWingAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float openingWidth,
	float wingSide,
	float thickness,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_threshold_wing_at_support_interface.v0.1";
	static constexpr const char* kRelation =
		"threshold_wing_closes_destination_support_outside_opening";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!std::isfinite(openingWidth) || !std::isfinite(wingSide) ||
		!std::isfinite(thickness) || !std::isfinite(edgeInset) ||
		openingWidth < 1.2f ||
		std::fabs(std::fabs(wingSide) - 1.0f) > 0.01f ||
		thickness < 0.05f || thickness > 4.0f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		std::fabs(source.scale.y) < 0.5f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_threshold_wing_input",
			kRelation,
			source);
	}
	const SupportInterfaceRelation interfaceRelation =
		ResolveSupportInterfaceRelation(
			destinationSupport,
			approachSupport);
	if (!interfaceRelation.valid) {
		return Failure(
			kOperator,
			"support_interface_not_cardinal_connected_or_level",
			kRelation,
			source);
	}

	// The opening belongs to the actual shared interface, but the physical
	// wings must close the entire destination support width.  Restricting the
	// wings to only the overlap leaves a traversable shoulder whenever the
	// egress support is wider than the approach support.
	const float usableMinimum =
		-interfaceRelation.destinationTangentHalf + edgeInset;
	const float usableMaximum =
		interfaceRelation.destinationTangentHalf - edgeInset;
	const float usableWidth = usableMaximum - usableMinimum;
	const float sharedCenter =
		(interfaceRelation.sharedTangentMinimum +
			interfaceRelation.sharedTangentMaximum) * 0.5f;
	const float openingMinimum =
		sharedCenter - openingWidth * 0.5f;
	const float openingMaximum =
		sharedCenter + openingWidth * 0.5f;
	if (usableWidth <= openingWidth + kEpsilon ||
		openingMinimum <= usableMinimum + kEpsilon ||
		openingMaximum >= usableMaximum - kEpsilon ||
		interfaceRelation.destinationNormalHalf + kEpsilon <
			thickness * 0.5f + edgeInset) {
		return Failure(
			kOperator,
			"threshold_wing_opening_does_not_fit_shared_interface",
			kRelation,
			source);
	}

	const float segmentMinimum =
		wingSide < 0.0f ? usableMinimum : openingMaximum;
	const float segmentMaximum =
		wingSide < 0.0f ? openingMinimum : usableMaximum;
	const float segmentLength = segmentMaximum - segmentMinimum;
	if (segmentLength < 0.10f) {
		return Failure(
			kOperator,
			"threshold_wing_segment_too_short",
			kRelation,
			source);
	}

	const float tangent =
		(segmentMinimum + segmentMaximum) * 0.5f;
	const float normal =
		-interfaceRelation.inwardSign *
		(interfaceRelation.destinationNormalHalf -
			thickness * 0.5f - edgeInset);
	DirectX::XMFLOAT3 local = {};
	if (interfaceRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(destinationSupport.scale.y) * 0.5f +
		std::fabs(source.scale.y) * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position =
		LocalXZToWorld(local, destinationSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		destinationSupport.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = interfaceRelation.normalAlongX
		? DirectX::XMFLOAT3{
			thickness,
			std::fabs(source.scale.y),
			segmentLength}
		: DirectX::XMFLOAT3{
			segmentLength,
			std::fabs(source.scale.y),
			thickness};
	result.derivedLength = segmentLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteContinuationCueAtSupportInterface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& destinationSupport,
	const AiLevelSpatialTransform& approachSupport,
	float cueLength,
	float cueWidth,
	float cueThickness,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_route_continuation_cue_at_support_interface.v0.1";
	static constexpr const char* kRelation =
		"route_continuation_cue_extends_inward_from_shared_interface";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!std::isfinite(cueLength) || !std::isfinite(cueWidth) ||
		!std::isfinite(cueThickness) || !std::isfinite(edgeInset) ||
		cueLength < 0.5f || cueLength > 32.0f ||
		cueWidth < 0.1f || cueWidth > 8.0f ||
		cueThickness < 0.05f || cueThickness > 0.30f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_continuation_cue_input",
			kRelation,
			source);
	}
	const SupportInterfaceRelation interfaceRelation =
		ResolveSupportInterfaceRelation(
			destinationSupport,
			approachSupport);
	if (!interfaceRelation.valid) {
		return Failure(
			kOperator,
			"support_interface_not_cardinal_connected_or_level",
			kRelation,
			source);
	}
	const float availableNormal =
		interfaceRelation.destinationNormalHalf * 2.0f -
		edgeInset * 2.0f;
	const float availableTangent =
		interfaceRelation.sharedTangentMaximum -
		interfaceRelation.sharedTangentMinimum -
		edgeInset * 2.0f;
	if (cueLength > availableNormal + kEpsilon ||
		cueWidth > availableTangent + kEpsilon) {
		return Failure(
			kOperator,
			"continuation_cue_does_not_fit_destination_support",
			kRelation,
			source);
	}

	const float sharedCenter =
		(interfaceRelation.sharedTangentMinimum +
			interfaceRelation.sharedTangentMaximum) * 0.5f;
	const float incomingEdge =
		-interfaceRelation.inwardSign *
		(interfaceRelation.destinationNormalHalf - edgeInset);
	const float normal =
		incomingEdge +
		interfaceRelation.inwardSign * cueLength * 0.5f;
	DirectX::XMFLOAT3 local = {};
	if (interfaceRelation.normalAlongX) {
		local.x = normal;
		local.z = sharedCenter;
	}
	else {
		local.x = sharedCenter;
		local.z = normal;
	}
	local.y =
		std::fabs(destinationSupport.scale.y) * 0.5f +
		cueThickness * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position =
		LocalXZToWorld(local, destinationSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		destinationSupport.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = interfaceRelation.normalAlongX
		? DirectX::XMFLOAT3{ cueLength, cueThickness, cueWidth }
		: DirectX::XMFLOAT3{ cueWidth, cueThickness, cueLength };
	result.derivedLength = cueLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteBearingCueOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& continuationSupport,
	float cueLength,
	float cueWidth,
	float cueThickness,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_route_bearing_cue_on_surface.v0.1";
	static constexpr const char* kRelation =
		"route_bearing_cue_points_from_entry_support_toward_continuation_support";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(continuationSupport.position) ||
		!std::isfinite(cueLength) || !std::isfinite(cueWidth) ||
		!std::isfinite(cueThickness) || !std::isfinite(edgeInset) ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f ||
		cueLength < 0.5f || cueLength > 32.0f ||
		cueWidth < 0.1f || cueWidth > 8.0f ||
		cueThickness < 0.05f || cueThickness > 0.30f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_route_bearing_cue_input",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	const float worldX =
		continuationSupport.position.x - support.position.x;
	const float worldZ =
		continuationSupport.position.z - support.position.z;
	const float localX = cosine * worldX - sine * worldZ;
	const float localZ = sine * worldX + cosine * worldZ;
	const float horizontalDistance =
		std::sqrt(localX * localX + localZ * localZ);
	if (horizontalDistance <= 0.5f) {
		return Failure(
			kOperator,
			"continuation_support_direction_degenerate",
			kRelation,
			source);
	}

	const float directionX = localX / horizontalDistance;
	const float directionZ = localZ / horizontalDistance;
	const float halfLength = cueLength * 0.5f;
	const float halfWidth = cueWidth * 0.5f;
	const float centerX = directionX * halfLength;
	const float centerZ = directionZ * halfLength;
	const float extentX =
		std::fabs(directionX) * halfLength +
		std::fabs(directionZ) * halfWidth;
	const float extentZ =
		std::fabs(directionZ) * halfLength +
		std::fabs(directionX) * halfWidth;
	const float availableHalfX =
		std::fabs(support.scale.x) * 0.5f - edgeInset;
	const float availableHalfZ =
		std::fabs(support.scale.z) * 0.5f - edgeInset;
	if (availableHalfX <= 0.0f || availableHalfZ <= 0.0f ||
		std::fabs(centerX) + extentX > availableHalfX + kEpsilon ||
		std::fabs(centerZ) + extentZ > availableHalfZ + kEpsilon) {
		return Failure(
			kOperator,
			"route_bearing_cue_does_not_fit_support",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 local = {
		centerX,
		std::fabs(support.scale.y) * 0.5f + cueThickness * 0.5f,
		centerZ
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y + std::atan2(directionX, directionZ),
		0.0f
	};
	result.after.scale = { cueWidth, cueThickness, cueLength };
	result.derivedLength = cueLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteBearingGlyphHeadWingOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& continuationSupport,
	float cueLength,
	float headLength,
	float cueThickness,
	float sideSign,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_route_bearing_glyph_head_wing_on_surface.v0.1";
	static constexpr const char* kRelation =
		"direction_glyph_head_wing_converges_on_route_bearing_tip";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(continuationSupport.position) ||
		!std::isfinite(cueLength) || !std::isfinite(headLength) ||
		!std::isfinite(cueThickness) || !std::isfinite(sideSign) ||
		!std::isfinite(edgeInset) ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f ||
		cueLength < 0.5f || cueLength > 32.0f ||
		headLength < 0.35f || headLength > 6.0f ||
		cueThickness < 0.05f || cueThickness > 0.30f ||
		std::fabs(std::fabs(sideSign) - 1.0f) > 0.01f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_route_bearing_glyph_head_input",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	const float worldX =
		continuationSupport.position.x - support.position.x;
	const float worldZ =
		continuationSupport.position.z - support.position.z;
	const float localX = cosine * worldX - sine * worldZ;
	const float localZ = sine * worldX + cosine * worldZ;
	const float horizontalDistance =
		std::sqrt(localX * localX + localZ * localZ);
	if (horizontalDistance <= 0.5f) {
		return Failure(
			kOperator,
			"continuation_support_direction_degenerate",
			kRelation,
			source);
	}

	const float directionX = localX / horizontalDistance;
	const float directionZ = localZ / horizontalDistance;
	const float perpendicularX = -directionZ;
	const float perpendicularZ = directionX;
	const float backwardLength = headLength * 0.82f;
	const float lateralSpread = headLength * 0.58f * sideSign;
	const float tipX = directionX * cueLength;
	const float tipZ = directionZ * cueLength;
	const float baseX =
		directionX * (cueLength - backwardLength) +
		perpendicularX * lateralSpread;
	const float baseZ =
		directionZ * (cueLength - backwardLength) +
		perpendicularZ * lateralSpread;
	const float wingX = tipX - baseX;
	const float wingZ = tipZ - baseZ;
	const float wingLength = std::sqrt(wingX * wingX + wingZ * wingZ);
	if (wingLength <= 0.25f) {
		return Failure(
			kOperator,
			"direction_glyph_head_wing_degenerate",
			kRelation,
			source);
	}

	const float wingDirectionX = wingX / wingLength;
	const float wingDirectionZ = wingZ / wingLength;
	const float wingWidth =
		std::max(0.12f, std::min(0.45f, headLength * 0.22f));
	const float centerX = (tipX + baseX) * 0.5f;
	const float centerZ = (tipZ + baseZ) * 0.5f;
	const float halfLength = wingLength * 0.5f;
	const float halfWidth = wingWidth * 0.5f;
	const float extentX =
		std::fabs(wingDirectionX) * halfLength +
		std::fabs(wingDirectionZ) * halfWidth;
	const float extentZ =
		std::fabs(wingDirectionZ) * halfLength +
		std::fabs(wingDirectionX) * halfWidth;
	const float availableHalfX =
		std::fabs(support.scale.x) * 0.5f - edgeInset;
	const float availableHalfZ =
		std::fabs(support.scale.z) * 0.5f - edgeInset;
	if (availableHalfX <= 0.0f || availableHalfZ <= 0.0f ||
		std::fabs(centerX) + extentX > availableHalfX + kEpsilon ||
		std::fabs(centerZ) + extentZ > availableHalfZ + kEpsilon) {
		return Failure(
			kOperator,
			"route_bearing_glyph_head_does_not_fit_support",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 local = {
		centerX,
		std::fabs(support.scale.y) * 0.5f + cueThickness * 0.5f,
		centerZ
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y +
			std::atan2(wingDirectionX, wingDirectionZ),
		0.0f
	};
	result.after.scale = { wingWidth, cueThickness, wingLength };
	result.derivedLength = wingLength;
	FinalizeTransformErrors(result);
	return result;
}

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
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_elevated_route_preview_rail_at_support_interface.v0.1";
	static constexpr const char* kRelation =
		"elevated_route_preview_rail_extends_inward_from_shared_interface";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!std::isfinite(previewLength) || !std::isfinite(openingWidth) ||
		!std::isfinite(railWidth) || !std::isfinite(railThickness) ||
		!std::isfinite(previewHeight) || !std::isfinite(sideSign) ||
		!std::isfinite(edgeInset) ||
		previewLength < 0.5f || previewLength > 32.0f ||
		openingWidth < 1.8f || openingWidth > 24.0f ||
		railWidth < 0.1f || railWidth > 2.0f ||
		railThickness < 0.1f || railThickness > 2.0f ||
		previewHeight < 2.5f || previewHeight > 12.0f ||
		previewHeight <= railThickness ||
		std::fabs(std::fabs(sideSign) - 1.0f) > 0.01f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_elevated_interface_preview_input",
			kRelation,
			source);
	}
	const SupportInterfaceRelation interfaceRelation =
		ResolveSupportInterfaceRelation(destinationSupport, approachSupport);
	if (!interfaceRelation.valid) {
		return Failure(
			kOperator,
			"support_interface_not_cardinal_connected_or_level",
			kRelation,
			source);
	}
	const float availableNormal =
		interfaceRelation.destinationNormalHalf * 2.0f - edgeInset * 2.0f;
	const float availableTangent =
		interfaceRelation.sharedTangentMaximum -
		interfaceRelation.sharedTangentMinimum - edgeInset * 2.0f;
	if (previewLength > availableNormal + kEpsilon ||
		openingWidth > availableTangent + kEpsilon ||
		railWidth > openingWidth + kEpsilon) {
		return Failure(
			kOperator,
			"elevated_interface_preview_does_not_fit_support",
			kRelation,
			source);
	}

	const float sharedCenter =
		(interfaceRelation.sharedTangentMinimum +
			interfaceRelation.sharedTangentMaximum) * 0.5f;
	const float incomingEdge =
		-interfaceRelation.inwardSign *
		(interfaceRelation.destinationNormalHalf - edgeInset);
	const float normal =
		incomingEdge + interfaceRelation.inwardSign * previewLength * 0.5f;
	const float tangent =
		sharedCenter + sideSign * (openingWidth - railWidth) * 0.5f;
	DirectX::XMFLOAT3 local = {};
	if (interfaceRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(destinationSupport.scale.y) * 0.5f +
		previewHeight - railThickness * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, destinationSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		destinationSupport.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = interfaceRelation.normalAlongX
		? DirectX::XMFLOAT3{ previewLength, railThickness, railWidth }
		: DirectX::XMFLOAT3{ railWidth, railThickness, previewLength };
	result.derivedLength = previewLength;
	FinalizeTransformErrors(result);
	return result;
}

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
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_elevated_route_bearing_preview_rail_on_surface.v0.1";
	static constexpr const char* kRelation =
		"elevated_route_preview_rail_projects_entry_to_continuation_bearing";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(continuationSupport.position) ||
		!std::isfinite(previewLength) || !std::isfinite(openingWidth) ||
		!std::isfinite(railWidth) || !std::isfinite(railThickness) ||
		!std::isfinite(previewHeight) || !std::isfinite(sideSign) ||
		!std::isfinite(edgeInset) ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f ||
		previewLength < 0.5f || previewLength > 32.0f ||
		openingWidth < 1.8f || openingWidth > 24.0f ||
		railWidth < 0.1f || railWidth > 2.0f ||
		railThickness < 0.1f || railThickness > 2.0f ||
		previewHeight < 2.5f || previewHeight > 12.0f ||
		previewHeight <= railThickness ||
		std::fabs(std::fabs(sideSign) - 1.0f) > 0.01f ||
		edgeInset < 0.0f || edgeInset > 4.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_elevated_bearing_preview_input",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	const float worldX = continuationSupport.position.x - support.position.x;
	const float worldZ = continuationSupport.position.z - support.position.z;
	const float localX = cosine * worldX - sine * worldZ;
	const float localZ = sine * worldX + cosine * worldZ;
	const float horizontalDistance = std::sqrt(localX * localX + localZ * localZ);
	if (horizontalDistance <= 0.5f) {
		return Failure(
			kOperator,
			"continuation_support_direction_degenerate",
			kRelation,
			source);
	}
	const float directionX = localX / horizontalDistance;
	const float directionZ = localZ / horizontalDistance;
	const float perpendicularX = -directionZ;
	const float perpendicularZ = directionX;
	const float lateralOffset = sideSign * (openingWidth - railWidth) * 0.5f;
	const float halfWidth = railWidth * 0.5f;
	const float availableHalfX = std::fabs(support.scale.x) * 0.5f - edgeInset;
	const float availableHalfZ = std::fabs(support.scale.z) * 0.5f - edgeInset;
	float effectivePreviewLength = 0.0f;
	float centerX = 0.0f;
	float centerZ = 0.0f;
	const auto fitsSupport = [&](float candidateLength) {
		const float halfLength = candidateLength * 0.5f;
		const float candidateCenterX =
			directionX * halfLength + perpendicularX * lateralOffset;
		const float candidateCenterZ =
			directionZ * halfLength + perpendicularZ * lateralOffset;
		const float extentX =
			std::fabs(directionX) * halfLength +
			std::fabs(directionZ) * halfWidth;
		const float extentZ =
			std::fabs(directionZ) * halfLength +
			std::fabs(directionX) * halfWidth;
		if (std::fabs(candidateCenterX) + extentX >
				availableHalfX + kEpsilon ||
			std::fabs(candidateCenterZ) + extentZ >
				availableHalfZ + kEpsilon) {
			return false;
		}
		centerX = candidateCenterX;
		centerZ = candidateCenterZ;
		return true;
	};
	if (availableHalfX > 0.0f && availableHalfZ > 0.0f) {
		// The requested preview is a maximum semantic extent, not a caller-
		// authored final transform.  Select the longest deterministic length
		// that remains fully supported after an entry/continuation turn.
		for (int i = 0; i <= 128; ++i) {
			const float t = static_cast<float>(i) / 128.0f;
			const float candidateLength =
				previewLength - (previewLength - 0.5f) * t;
			if (fitsSupport(candidateLength)) {
				effectivePreviewLength = candidateLength;
				break;
			}
		}
	}
	if (effectivePreviewLength < 0.5f - kEpsilon) {
		return Failure(
			kOperator,
			"elevated_bearing_preview_does_not_fit_support",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 local = {
		centerX,
		std::fabs(support.scale.y) * 0.5f +
			previewHeight - railThickness * 0.5f,
		centerZ
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode =
		effectivePreviewLength + kEpsilon < previewLength
		? "proposal_ready_length_clamped_to_support"
		: "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y + std::atan2(directionX, directionZ),
		0.0f
	};
	result.after.scale = {
		railWidth,
		railThickness,
		effectivePreviewLength
	};
	result.derivedLength = effectivePreviewLength;
	result.derivedEndpointOverlap =
		previewLength - effectivePreviewLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceRouteDepthPostOnContinuationSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& entrySupport,
	const AiLevelSpatialTransform& continuationSupport,
	float openingWidth,
	float postThickness,
	float frameHeight,
	float sideSign,
	float edgeInset) {
	AiLevelSpatialOperatorProposal result =
		AiLevelPreviewPlaceRouteDepthPostAtContinuationFraction(
			source,
			entrySupport,
			continuationSupport,
			openingWidth,
			postThickness,
			frameHeight,
			sideSign,
			edgeInset,
			0.0f);
	result.operatorId =
		"place_route_depth_post_on_continuation_surface.v0.1";
	result.relationKind =
		"route_depth_post_faces_entry_from_continuation_near_edge";
	return result;
}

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
	float depthFraction) {
	static constexpr const char* kOperator =
		"place_route_depth_post_at_continuation_fraction.v0.1";
	static constexpr const char* kRelation =
		"camera_candidate_route_depth_post_on_continuation_support";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(entrySupport.position) ||
		!Finite3(continuationSupport.position) ||
		!Finite3(continuationSupport.scale) ||
		!std::isfinite(openingWidth) ||
		!std::isfinite(postThickness) ||
		!std::isfinite(frameHeight) || !std::isfinite(sideSign) ||
		!std::isfinite(edgeInset) || !std::isfinite(depthFraction) ||
		std::fabs(continuationSupport.rotationEulerRadians.x) > 0.02f ||
		std::fabs(continuationSupport.rotationEulerRadians.z) > 0.02f ||
		openingWidth < 1.8f || openingWidth > 24.0f ||
		postThickness < 0.1f || postThickness > 2.0f ||
		frameHeight < 2.5f || frameHeight > 12.0f ||
		std::fabs(std::fabs(sideSign) - 1.0f) > 0.01f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		depthFraction < 0.0f || depthFraction > 1.0f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_route_depth_post_input",
			kRelation,
			source);
	}

	const float cosine =
		std::cos(continuationSupport.rotationEulerRadians.y);
	const float sine =
		std::sin(continuationSupport.rotationEulerRadians.y);
	const float worldX =
		entrySupport.position.x - continuationSupport.position.x;
	const float worldZ =
		entrySupport.position.z - continuationSupport.position.z;
	const float localX = cosine * worldX - sine * worldZ;
	const float localZ = sine * worldX + cosine * worldZ;
	const float horizontalDistance =
		std::sqrt(localX * localX + localZ * localZ);
	if (horizontalDistance <= 0.5f) {
		return Failure(
			kOperator,
			"route_depth_entry_direction_degenerate",
			kRelation,
			source);
	}

	const float outwardX = localX / horizontalDistance;
	const float outwardZ = localZ / horizontalDistance;
	const float lateralX = -outwardZ;
	const float lateralZ = outwardX;
	const float lateralOffset =
		sideSign * (openingWidth - postThickness) * 0.5f;
	const float halfPost = postThickness * 0.5f;
	const float availableHalfX =
		std::fabs(continuationSupport.scale.x) * 0.5f - edgeInset - halfPost;
	const float availableHalfZ =
		std::fabs(continuationSupport.scale.z) * 0.5f - edgeInset - halfPost;
	if (availableHalfX <= 0.0f || availableHalfZ <= 0.0f) {
		return Failure(
			kOperator,
			"route_depth_post_support_too_small",
			kRelation,
			source);
	}

	float lower = -(std::numeric_limits<float>::max)();
	float upper = std::numeric_limits<float>::max();
	const auto constrainAxis = [&](float direction, float offset, float extent) {
		if (std::fabs(direction) <= kEpsilon) {
			return std::fabs(offset) <= extent + kEpsilon;
		}
		const float first = (-extent - offset) / direction;
		const float second = (extent - offset) / direction;
		lower = std::max(lower, std::min(first, second));
		upper = std::min(upper, std::max(first, second));
		return lower <= upper + kEpsilon;
	};
	if (!constrainAxis(outwardX, lateralX * lateralOffset, availableHalfX) ||
		!constrainAxis(outwardZ, lateralZ * lateralOffset, availableHalfZ) ||
		upper - lower <= kEpsilon ||
		!std::isfinite(lower) || !std::isfinite(upper)) {
		return Failure(
			kOperator,
			"route_depth_post_pair_does_not_fit_continuation_support",
			kRelation,
			source);
	}

	const float longitudinal =
		upper - depthFraction * (upper - lower);
	const float centerX =
		outwardX * longitudinal + lateralX * lateralOffset;
	const float centerZ =
		outwardZ * longitudinal + lateralZ * lateralOffset;
	const DirectX::XMFLOAT3 local = {
		centerX,
		std::fabs(continuationSupport.scale.y) * 0.5f +
			frameHeight * 0.5f,
		centerZ
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, continuationSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		continuationSupport.rotationEulerRadians.y +
			std::atan2(outwardX, outwardZ),
		0.0f
	};
	result.after.scale = { postThickness, frameHeight, postThickness };
	result.derivedLength = longitudinal;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlacePairedRouteEntryAtDecisionForwardEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& decisionSupport,
	const AiLevelSpatialTransform& approachSupport,
	float entrySide,
	float pairGap,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_paired_route_entry_at_decision_forward_edge.v0.1";
	static constexpr const char* kRelation =
		"paired_route_entry_faces_approach_on_decision_forward_edge";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(decisionSupport.position) ||
		!Finite3(decisionSupport.scale) ||
		!Finite3(approachSupport.position) ||
		!Finite3(approachSupport.scale) ||
		!std::isfinite(entrySide) || !std::isfinite(pairGap) ||
		!std::isfinite(edgeInset) ||
		std::fabs(std::fabs(entrySide) - 1.0f) > 0.01f ||
		pairGap < 0.0f || pairGap > 24.0f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		std::fabs(source.scale.x) < 0.5f ||
		std::fabs(source.scale.y) < 0.1f ||
		std::fabs(source.scale.z) < 0.5f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_comparative_entry_input",
			kRelation,
			source);
	}

	const SupportInterfaceRelation approachRelation =
		ResolveSupportInterfaceRelation(
			decisionSupport,
			approachSupport);
	if (!approachRelation.valid) {
		return Failure(
			kOperator,
			"decision_and_approach_supports_do_not_share_cardinal_interface",
			kRelation,
			source);
	}

	const float entryNormalHalf = approachRelation.normalAlongX
		? std::fabs(source.scale.x) * 0.5f
		: std::fabs(source.scale.z) * 0.5f;
	const float entryTangentHalf = approachRelation.normalAlongX
		? std::fabs(source.scale.z) * 0.5f
		: std::fabs(source.scale.x) * 0.5f;
	const float usableTangentHalf =
		approachRelation.destinationTangentHalf - edgeInset;
	const float requiredTangentHalf =
		entryTangentHalf * 2.0f + pairGap * 0.5f;
	if (usableTangentHalf + kEpsilon < requiredTangentHalf) {
		AiLevelSpatialOperatorProposal result = Failure(
			kOperator,
			"paired_route_entries_do_not_fit_decision_forward_edge",
			kRelation,
			source);
		result.derivedPortalCenterShift = requiredTangentHalf;
		return result;
	}

	const float normal =
		approachRelation.inwardSign *
		(approachRelation.destinationNormalHalf + entryNormalHalf);
	const float tangent =
		entrySide * (entryTangentHalf + pairGap * 0.5f);
	DirectX::XMFLOAT3 local = {};
	if (approachRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(decisionSupport.scale.y) * 0.5f -
		std::fabs(source.scale.y) * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, decisionSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		decisionSupport.rotationEulerRadians.y,
		0.0f
	};
	result.derivedLength = std::fabs(normal);
	result.derivedPortalCenterShift = std::fabs(tangent);
	result.derivedEndpointOverlap = 0.0f;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceDivergingPairedRouteEntryAtDecisionForwardEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& decisionSupport,
	const AiLevelSpatialTransform& approachSupport,
	float entrySide,
	float pairGap,
	float edgeInset,
	float branchYawRadians,
	float decisionOverlap) {
	static constexpr const char* kOperator =
		"place_diverging_paired_route_entry_at_decision_forward_edge.v0.1";
	static constexpr const char* kRelation =
		"paired_route_entries_diverge_from_shared_decision_forward_edge";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(decisionSupport.position) ||
		!Finite3(decisionSupport.scale) ||
		!Finite3(approachSupport.position) ||
		!Finite3(approachSupport.scale) ||
		!std::isfinite(entrySide) || !std::isfinite(pairGap) ||
		!std::isfinite(edgeInset) ||
		!std::isfinite(branchYawRadians) ||
		!std::isfinite(decisionOverlap) ||
		std::fabs(std::fabs(entrySide) - 1.0f) > 0.01f ||
		pairGap < 0.0f || pairGap > 24.0f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		branchYawRadians < 5.0f * kPi / 180.0f ||
		branchYawRadians > 35.0f * kPi / 180.0f ||
		decisionOverlap < 0.25f || decisionOverlap > 2.0f ||
		std::fabs(source.scale.x) < 0.5f ||
		std::fabs(source.scale.y) < 0.1f ||
		std::fabs(source.scale.z) < 0.5f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_diverging_entry_input",
			kRelation,
			source);
	}

	const SupportInterfaceRelation approachRelation =
		ResolveSupportInterfaceRelation(
			decisionSupport,
			approachSupport);
	if (!approachRelation.valid) {
		return Failure(
			kOperator,
			"decision_and_approach_supports_do_not_share_cardinal_interface",
			kRelation,
			source);
	}

	const float halfX = std::fabs(source.scale.x) * 0.5f;
	const float halfZ = std::fabs(source.scale.z) * 0.5f;
	const float cosine = std::cos(branchYawRadians);
	const float sine = std::sin(branchYawRadians);
	const float projectedTangentHalf = approachRelation.normalAlongX
		? halfZ * cosine + halfX * sine
		: halfX * cosine + halfZ * sine;
	const float projectedNormalHalf = approachRelation.normalAlongX
		? halfX * cosine + halfZ * sine
		: halfZ * cosine + halfX * sine;
	const float entryTangentHalf = approachRelation.normalAlongX
		? halfZ
		: halfX;
	const float tangent =
		entrySide * (entryTangentHalf + pairGap * 0.5f);
	const float usableTangentHalf =
		approachRelation.destinationTangentHalf - edgeInset;
	if (usableTangentHalf <= 0.0f ||
		std::fabs(tangent) + projectedTangentHalf >
			usableTangentHalf + kEpsilon) {
		AiLevelSpatialOperatorProposal result = Failure(
			kOperator,
			"diverging_route_entries_do_not_fit_decision_forward_edge",
			kRelation,
			source);
		result.derivedPortalCenterShift =
			std::fabs(tangent) + projectedTangentHalf;
		return result;
	}

	// decisionOverlap is measured on the decision support's interface
	// normal.  That guarantees an actual shared support wedge in the same
	// frame used by L0, rather than merely overlapping the broad projection
	// of the decision court in the rotated entry frame.
	const float normal =
		approachRelation.inwardSign *
		(approachRelation.destinationNormalHalf +
			projectedNormalHalf - decisionOverlap);
	DirectX::XMFLOAT3 local = {};
	if (approachRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(decisionSupport.scale.y) * 0.5f -
		std::fabs(source.scale.y) * 0.5f;

	// Positive yaw rotates local +Z toward local +X. When the interface
	// normal lies on X, the equivalent outward divergence uses the opposite
	// yaw sign so the two entries still rotate away from the shared center.
	const float yawSign = approachRelation.normalAlongX
		? -entrySide * approachRelation.inwardSign
		: entrySide * approachRelation.inwardSign;
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, decisionSupport);
	result.after.rotationEulerRadians = {
		0.0f,
		decisionSupport.rotationEulerRadians.y +
			yawSign * branchYawRadians,
		0.0f
	};
	result.derivedLength = branchYawRadians;
	result.derivedPortalCenterShift = std::fabs(tangent);
	result.derivedEndpointOverlap = decisionOverlap;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}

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
	const DirectX::XMFLOAT2& continuationLocalAxisXZ) {
	static constexpr const char* kOperator =
		"place_continuation_aligned_paired_route_entry_at_decision_forward_edge.v0.1";
	static constexpr const char* kRelation =
		"paired_route_entries_align_declared_continuation_axes_with_diverging_world_branches";
	const float axisLength = std::sqrt(
		continuationLocalAxisXZ.x * continuationLocalAxisXZ.x +
		continuationLocalAxisXZ.y * continuationLocalAxisXZ.y);
	const bool cardinalAxis =
		std::isfinite(axisLength) &&
		std::fabs(axisLength - 1.0f) <= 0.01f &&
		((std::fabs(continuationLocalAxisXZ.x) >= 0.99f &&
			std::fabs(continuationLocalAxisXZ.y) <= 0.01f) ||
			(std::fabs(continuationLocalAxisXZ.y) >= 0.99f &&
				std::fabs(continuationLocalAxisXZ.x) <= 0.01f));
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(decisionSupport.position) ||
		!Finite3(decisionSupport.scale) ||
		!Finite3(approachSupport.position) ||
		!Finite3(approachSupport.scale) ||
		!std::isfinite(entrySide) || !std::isfinite(pairGap) ||
		!std::isfinite(edgeInset) ||
		!std::isfinite(branchYawRadians) ||
		!std::isfinite(decisionOverlap) || !cardinalAxis ||
		std::fabs(std::fabs(entrySide) - 1.0f) > 0.01f ||
		pairGap < 0.0f || pairGap > 24.0f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		branchYawRadians < 5.0f * kPi / 180.0f ||
		branchYawRadians > 35.0f * kPi / 180.0f ||
		decisionOverlap < 0.25f || decisionOverlap > 2.0f ||
		std::fabs(source.scale.x) < 0.5f ||
		std::fabs(source.scale.y) < 0.1f ||
		std::fabs(source.scale.z) < 0.5f) {
		return Failure(
			kOperator,
			"non_finite_invalid_or_non_cardinal_continuation_axis_input",
			kRelation,
			source);
	}

	const SupportInterfaceRelation approachRelation =
		ResolveSupportInterfaceRelation(decisionSupport, approachSupport);
	if (!approachRelation.valid) {
		return Failure(
			kOperator,
			"decision_and_approach_supports_do_not_share_cardinal_interface",
			kRelation,
			source);
	}

	// Build the intended branch in the decision support's local frame.  The
	// normal points away from the approach and the tangent points toward this
	// member's side of the pair.
	DirectX::XMFLOAT2 desiredLocal = {};
	const float cosineBranch = std::cos(branchYawRadians);
	const float sineBranch = std::sin(branchYawRadians);
	if (approachRelation.normalAlongX) {
		desiredLocal.x = approachRelation.inwardSign * cosineBranch;
		desiredLocal.y = entrySide * sineBranch;
	}
	else {
		desiredLocal.x = entrySide * sineBranch;
		desiredLocal.y = approachRelation.inwardSign * cosineBranch;
	}
	const float decisionCosine =
		std::cos(decisionSupport.rotationEulerRadians.y);
	const float decisionSine =
		std::sin(decisionSupport.rotationEulerRadians.y);
	const DirectX::XMFLOAT2 desiredWorld = {
		decisionCosine * desiredLocal.x +
			decisionSine * desiredLocal.y,
		-decisionSine * desiredLocal.x +
			decisionCosine * desiredLocal.y
	};
	const float desiredWorldYaw =
		std::atan2(desiredWorld.x, desiredWorld.y);
	const float continuationLocalYaw = std::atan2(
		continuationLocalAxisXZ.x,
		continuationLocalAxisXZ.y);
	const float entryYaw = WrapAngle(
		desiredWorldYaw - continuationLocalYaw);
	const float relativeYaw = WrapAngle(
		entryYaw - decisionSupport.rotationEulerRadians.y);
	const float relativeCosine = std::fabs(std::cos(relativeYaw));
	const float relativeSine = std::fabs(std::sin(relativeYaw));
	const float halfX = std::fabs(source.scale.x) * 0.5f;
	const float halfZ = std::fabs(source.scale.z) * 0.5f;
	const float projectedXHalf =
		halfX * relativeCosine + halfZ * relativeSine;
	const float projectedZHalf =
		halfX * relativeSine + halfZ * relativeCosine;
	const float projectedTangentHalf = approachRelation.normalAlongX
		? projectedZHalf
		: projectedXHalf;
	const float projectedNormalHalf = approachRelation.normalAlongX
		? projectedXHalf
		: projectedZHalf;
	const float entryTangentHalf = approachRelation.normalAlongX
		? halfZ
		: halfX;
	const float tangent =
		entrySide * (entryTangentHalf + pairGap * 0.5f);
	const float usableTangentHalf =
		approachRelation.destinationTangentHalf - edgeInset;
	if (usableTangentHalf <= 0.0f ||
		std::fabs(tangent) + projectedTangentHalf >
			usableTangentHalf + kEpsilon) {
		AiLevelSpatialOperatorProposal result = Failure(
			kOperator,
			"continuation_aligned_route_entries_do_not_fit_decision_forward_edge",
			kRelation,
			source);
		result.derivedPortalCenterShift =
			std::fabs(tangent) + projectedTangentHalf;
		return result;
	}

	const float normal =
		approachRelation.inwardSign *
		(approachRelation.destinationNormalHalf +
			projectedNormalHalf - decisionOverlap);
	DirectX::XMFLOAT3 local = {};
	if (approachRelation.normalAlongX) {
		local.x = normal;
		local.z = tangent;
	}
	else {
		local.x = tangent;
		local.z = normal;
	}
	local.y =
		std::fabs(decisionSupport.scale.y) * 0.5f -
		std::fabs(source.scale.y) * 0.5f;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, decisionSupport);
	result.after.rotationEulerRadians = { 0.0f, entryYaw, 0.0f };
	result.derivedLength = branchYawRadians;
	result.derivedPortalCenterShift = std::fabs(tangent);
	result.derivedEndpointOverlap = decisionOverlap;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceVisibilityCalibratedSignalOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& observationSupport,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float edgeInset,
	float eyeHeightMeters,
	float minimumProjectedAreaRatio) {
	static constexpr const char* kOperator =
		"place_visibility_calibrated_signal_on_surface.v0.1";
	static constexpr const char* kRelation =
		"surface_supported_signal_meets_projected_area_budget";
	if (!Finite3(source.position) ||
		!Finite3(source.scale) ||
		!Finite3(support.position) ||
		!Finite3(support.scale) ||
		!Finite3(observationSupport.position) ||
		!Finite3(observationSupport.scale) ||
		!std::isfinite(normalizedOffsetX) ||
		!std::isfinite(normalizedOffsetZ) ||
		!std::isfinite(edgeInset) ||
		!std::isfinite(eyeHeightMeters) ||
		!std::isfinite(minimumProjectedAreaRatio) ||
		eyeHeightMeters < 1.0f ||
		eyeHeightMeters > 2.2f ||
		minimumProjectedAreaRatio < 0.0001f ||
		minimumProjectedAreaRatio > 0.05f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_visibility_budget_input",
			kRelation,
			source);
	}

	AiLevelSpatialOperatorProposal initial =
		AiLevelPreviewPlaceOnSurface(
			source,
			support,
			normalizedOffsetX,
			normalizedOffsetZ,
			edgeInset);
	if (!initial.valid) {
		return Failure(
			kOperator,
			initial.reasonCode.c_str(),
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 observationEye = {
		observationSupport.position.x,
		observationSupport.position.y +
			std::fabs(observationSupport.scale.y) * 0.5f +
			eyeHeightMeters,
		observationSupport.position.z
	};
	const float distance = Distance3(
		observationEye,
		initial.after.position);
	if (!std::isfinite(distance) || distance < 2.0f ||
		distance > 256.0f) {
		return Failure(
			kOperator,
			"visibility_budget_observation_distance_invalid",
			kRelation,
			source);
	}

	// Conservative perspective proxy for the fixed third-person evidence
	// camera family. A safety factor deliberately overshoots the requested
	// minimum because actual AABB projection and camera offset are validated
	// later by level.evaluate_information_value.
	const float projectedAreaCoefficient = 0.42f;
	const float sourceFaceArea =
		(std::max)(0.01f, std::fabs(source.scale.x)) *
		(std::max)(0.01f, std::fabs(source.scale.y));
	const float estimatedArea =
		projectedAreaCoefficient * sourceFaceArea /
		(distance * distance);
	const float uniformScale =
		(std::max)(
			1.0f,
			(std::min)(
				4.0f,
				std::sqrt(
					minimumProjectedAreaRatio /
					(std::max)(estimatedArea, 0.000001f)) *
					1.20f));
	AiLevelSpatialTransform calibrated = source;
	calibrated.scale = {
		source.scale.x * uniformScale,
		source.scale.y * uniformScale,
		source.scale.z * uniformScale
	};
	if (std::fabs(calibrated.scale.x) > 64.0f ||
		std::fabs(calibrated.scale.y) > 64.0f ||
		std::fabs(calibrated.scale.z) > 64.0f) {
		return Failure(
			kOperator,
			"visibility_budget_scale_exceeds_limit",
			kRelation,
			source);
	}
	AiLevelSpatialOperatorProposal placed =
		AiLevelPreviewPlaceOnSurface(
			calibrated,
			support,
			normalizedOffsetX,
			normalizedOffsetZ,
			edgeInset);
	if (!placed.valid) {
		return Failure(
			kOperator,
			placed.reasonCode.c_str(),
			kRelation,
			source);
	}
	placed.operatorId = kOperator;
	placed.relationKind = kRelation;
	placed.before = source;
	placed.derivedLength = distance;
	placed.relationErrorBefore =
		(std::max)(
			0.0f,
			minimumProjectedAreaRatio - estimatedArea);
	placed.relationErrorAfter = 0.0f;
	placed.relationSatisfiedBefore =
		estimatedArea >= minimumProjectedAreaRatio;
	placed.relationSatisfiedAfter = true;
	FinalizeTransformErrors(placed);
	return placed;
}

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
	float minimumCenterlineClearanceMeters) {
	static constexpr const char* kOperator =
		"place_visibility_calibrated_signal_on_surface.v0.2";
	static constexpr const char* kRelation =
		"surface_supported_signal_clears_bound_occluder_and_area_budget";
	if (!Finite3(occluder.position) ||
		!Finite3(occluder.scale) ||
		!std::isfinite(minimumCenterlineClearanceMeters) ||
		minimumCenterlineClearanceMeters < 0.0f ||
		minimumCenterlineClearanceMeters > 4.0f) {
		return Failure(
			kOperator,
			"invalid_bound_occluder_or_centerline_clearance",
			kRelation,
			source);
	}

	AiLevelSpatialOperatorProposal calibrated =
		AiLevelPreviewPlaceVisibilityCalibratedSignalOnSurface(
			source,
			support,
			observationSupport,
			normalizedOffsetX,
			normalizedOffsetZ,
			edgeInset,
			eyeHeightMeters,
			minimumProjectedAreaRatio);
	if (!calibrated.valid) {
		return Failure(
			kOperator,
			calibrated.reasonCode.c_str(),
			kRelation,
			source);
	}

	const DirectX::XMFLOAT3 observationEye = {
		observationSupport.position.x,
		observationSupport.position.y +
			std::fabs(observationSupport.scale.y) * 0.5f +
			eyeHeightMeters,
		observationSupport.position.z
	};
	const float targetDx =
		calibrated.after.position.x - observationEye.x;
	const float targetDz =
		calibrated.after.position.z - observationEye.z;
	const float targetLengthSquared =
		targetDx * targetDx + targetDz * targetDz;
	if (!std::isfinite(targetLengthSquared) ||
		targetLengthSquared < 4.0f) {
		return Failure(
			kOperator,
			"occluder_clearance_observation_distance_invalid",
			kRelation,
			source);
	}
	const float occluderDx = occluder.position.x - observationEye.x;
	const float occluderDz = occluder.position.z - observationEye.z;
	const float sightlineFraction =
		(occluderDx * targetDx + occluderDz * targetDz) /
		targetLengthSquared;
	if (!std::isfinite(sightlineFraction) ||
		sightlineFraction <= 0.05f || sightlineFraction >= 0.95f) {
		return Failure(
			kOperator,
			"bound_occluder_not_between_observer_and_signal",
			kRelation,
			source);
	}
	const float closestX =
		observationEye.x + targetDx * sightlineFraction;
	const float closestZ =
		observationEye.z + targetDz * sightlineFraction;
	const float lateralDx = occluder.position.x - closestX;
	const float lateralDz = occluder.position.z - closestZ;
	const float lateralDistance =
		std::sqrt(lateralDx * lateralDx + lateralDz * lateralDz);
	const float occluderHalfDiagonal = std::sqrt(
		occluder.scale.x * occluder.scale.x * 0.25f +
		occluder.scale.z * occluder.scale.z * 0.25f);
	if (!std::isfinite(lateralDistance) ||
		lateralDistance > occluderHalfDiagonal) {
		return Failure(
			kOperator,
			"bound_occluder_does_not_overlap_signal_sightline",
			kRelation,
			source);
	}

	const float occluderTop =
		occluder.position.y + std::fabs(occluder.scale.y) * 0.5f;
	const float requiredSignalCenterY =
		observationEye.y +
		(occluderTop + minimumCenterlineClearanceMeters -
			observationEye.y) /
			sightlineFraction;
	const float supportTop =
		support.position.y + std::fabs(support.scale.y) * 0.5f;
	const float requiredHeight =
		(std::max)(
			std::fabs(calibrated.after.scale.y),
			2.0f * (requiredSignalCenterY - supportTop));
	if (!std::isfinite(requiredHeight) ||
		requiredHeight <= 0.0f || requiredHeight > 64.0f) {
		return Failure(
			kOperator,
			"occluder_clearance_signal_height_exceeds_limit",
			kRelation,
			source);
	}

	const float beforeSightlineHeight =
		observationEye.y +
		(calibrated.after.position.y - observationEye.y) *
			sightlineFraction;
	AiLevelSpatialTransform derived = calibrated.after;
	derived.scale.y = std::copysign(
		requiredHeight,
		calibrated.after.scale.y == 0.0f
			? 1.0f
			: calibrated.after.scale.y);
	derived.position.y = supportTop + requiredHeight * 0.5f;
	const float afterSightlineHeight =
		observationEye.y +
		(derived.position.y - observationEye.y) * sightlineFraction;
	const float beforeClearance = beforeSightlineHeight - occluderTop;
	const float afterClearance = afterSightlineHeight - occluderTop;

	calibrated.operatorId = kOperator;
	calibrated.relationKind = kRelation;
	calibrated.before = source;
	calibrated.after = derived;
	calibrated.derivedViewCenterlineClearance = afterClearance;
	calibrated.relationErrorBefore =
		(std::max)(
			0.0f,
			minimumCenterlineClearanceMeters - beforeClearance);
	calibrated.relationErrorAfter =
		(std::max)(
			0.0f,
			minimumCenterlineClearanceMeters - afterClearance);
	calibrated.relationSatisfiedBefore =
		calibrated.relationSatisfiedBefore &&
		beforeClearance >= minimumCenterlineClearanceMeters;
	calibrated.relationSatisfiedAfter =
		calibrated.relationErrorAfter <= 0.001f;
	calibrated.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(calibrated);
	return calibrated;
}

AiLevelSpatialOperatorProposal AiLevelPreviewPlaceOverhangOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float normalizedOffsetX,
	float normalizedOffsetZ,
	float maximumOverhang) {
	static constexpr const char* kOperator =
		"place_overhang_on_surface.v0.1";
	static constexpr const char* kRelation =
		"subject_supported_with_bounded_horizontal_overhang";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!std::isfinite(normalizedOffsetX) ||
		!std::isfinite(normalizedOffsetZ) ||
		!std::isfinite(maximumOverhang) ||
		std::fabs(normalizedOffsetX) > 1.0f ||
		std::fabs(normalizedOffsetZ) > 1.0f ||
		maximumOverhang < 0.0f || maximumOverhang > 4.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_overhang_input",
			kRelation,
			source);
	}
	const float supportHalfX =
		std::fabs(support.scale.x) * 0.5f;
	const float supportHalfZ =
		std::fabs(support.scale.z) * 0.5f;
	const float subjectHalfX =
		std::fabs(source.scale.x) * 0.5f;
	const float subjectHalfZ =
		std::fabs(source.scale.z) * 0.5f;
	const float offsetRangeX = (std::max)(
		0.0f,
		supportHalfX + maximumOverhang - subjectHalfX);
	const float offsetRangeZ = (std::max)(
		0.0f,
		supportHalfZ + maximumOverhang - subjectHalfZ);
	const float localX = normalizedOffsetX * offsetRangeX;
	const float localZ = normalizedOffsetZ * offsetRangeZ;
	const float overhangX = (std::max)(
		0.0f,
		subjectHalfX + std::fabs(localX) - supportHalfX);
	const float overhangZ = (std::max)(
		0.0f,
		subjectHalfZ + std::fabs(localZ) - supportHalfZ);
	if (overhangX > maximumOverhang + kEpsilon ||
		overhangZ > maximumOverhang + kEpsilon) {
		return Failure(
			kOperator,
			"subject_overhang_budget_exceeded",
			kRelation,
			source);
	}
	const DirectX::XMFLOAT3 local = {
		localX,
		std::fabs(support.scale.y) * 0.5f +
			std::fabs(source.scale.y) * 0.5f,
		localZ
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewPlaceBoundaryOnSurfaceEdge(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float localEdgeDirectionX,
	float localEdgeDirectionZ,
	float normalizedTangentOffset,
	float segmentLength,
	float thickness,
	float cornerInset) {
	static constexpr const char* kOperator =
		"place_boundary_on_surface_edge.v0.1";
	static constexpr const char* kRelation =
		"surface_supported_cardinal_edge_boundary_segment";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!std::isfinite(localEdgeDirectionX) ||
		!std::isfinite(localEdgeDirectionZ) ||
		!std::isfinite(normalizedTangentOffset) ||
		!std::isfinite(segmentLength) ||
		!std::isfinite(thickness) ||
		!std::isfinite(cornerInset) ||
		std::fabs(normalizedTangentOffset) > 1.0f ||
		segmentLength < 0.0f || segmentLength > 64.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		cornerInset < 0.0f || cornerInset > 4.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_boundary_input",
			kRelation,
			source);
	}
	const float directionLength = std::sqrt(
		localEdgeDirectionX * localEdgeDirectionX +
		localEdgeDirectionZ * localEdgeDirectionZ);
	if (directionLength <= kEpsilon) {
		return Failure(
			kOperator,
			"boundary_edge_direction_missing",
			kRelation,
			source);
	}
	const float dx = localEdgeDirectionX / directionLength;
	const float dz = localEdgeDirectionZ / directionLength;
	const bool normalAlongX = std::fabs(dx) >= std::fabs(dz);
	const float dominant = normalAlongX ? std::fabs(dx) : std::fabs(dz);
	const float minor = normalAlongX ? std::fabs(dz) : std::fabs(dx);
	if (dominant < 0.999f || minor > 0.02f) {
		return Failure(
			kOperator,
			"boundary_edge_direction_not_cardinal",
			kRelation,
			source);
	}

	const float supportNormalLength = normalAlongX
		? std::fabs(support.scale.x)
		: std::fabs(support.scale.z);
	const float supportTangentLength = normalAlongX
		? std::fabs(support.scale.z)
		: std::fabs(support.scale.x);
	const float availableTangentLength =
		supportTangentLength - 2.0f * cornerInset;
	if (supportNormalLength + kEpsilon < thickness ||
		availableTangentLength < 0.05f) {
		return Failure(
			kOperator,
			"boundary_does_not_fit_support_edge",
			kRelation,
			source);
	}
	const float resolvedLength =
		segmentLength <= kEpsilon
		? availableTangentLength
		: segmentLength;
	if (resolvedLength > availableTangentLength + kEpsilon) {
		return Failure(
			kOperator,
			"boundary_segment_length_exceeds_support_edge",
			kRelation,
			source);
	}
	const float maximumTangentOffset =
		(std::max)(
			0.0f,
			(availableTangentLength - resolvedLength) * 0.5f);
	const float tangentOffset =
		normalizedTangentOffset * maximumTangentOffset;
	const float normalOffset =
		(supportNormalLength - thickness) * 0.5f;
	const DirectX::XMFLOAT3 local = normalAlongX
		? DirectX::XMFLOAT3{
			dx >= 0.0f ? normalOffset : -normalOffset,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			tangentOffset}
		: DirectX::XMFLOAT3{
			tangentOffset,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			dz >= 0.0f ? normalOffset : -normalOffset};

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = normalAlongX
		? DirectX::XMFLOAT3{
			thickness,
			std::fabs(source.scale.y),
			resolvedLength}
		: DirectX::XMFLOAT3{
			resolvedLength,
			std::fabs(source.scale.y),
			thickness};
	result.derivedLength = resolvedLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceThreatRelativeShelterOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	float segmentLength,
	float thickness,
	float cornerInset) {
	static constexpr const char* kOperator =
		"place_threat_relative_shelter_on_surface.v0.1";
	static constexpr const char* kRelation =
		"support_edge_facing_declared_threat_shelter";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(threatSource.position) ||
		!Finite3(threatSource.scale) ||
		!std::isfinite(segmentLength) ||
		!std::isfinite(thickness) ||
		!std::isfinite(cornerInset) ||
		segmentLength < 0.0f || segmentLength > 64.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		cornerInset < 0.0f || cornerInset > 4.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_threat_shelter_input",
			kRelation,
			source);
	}

	const float worldX =
		threatSource.position.x - support.position.x;
	const float worldZ =
		threatSource.position.z - support.position.z;
	const float horizontalDistance =
		std::sqrt(worldX * worldX + worldZ * worldZ);
	if (horizontalDistance <= kEpsilon) {
		return Failure(
			kOperator,
			"threat_direction_undefined",
			kRelation,
			source);
	}

	const float cosine =
		std::cos(support.rotationEulerRadians.y);
	const float sine =
		std::sin(support.rotationEulerRadians.y);
	const float localThreatX = cosine * worldX - sine * worldZ;
	const float localThreatZ = sine * worldX + cosine * worldZ;
	const float supportHalfX = std::fabs(support.scale.x) * 0.5f;
	const float supportHalfZ = std::fabs(support.scale.z) * 0.5f;
	if (supportHalfX <= kEpsilon || supportHalfZ <= kEpsilon) {
		return Failure(
			kOperator,
			"threat_shelter_support_extent_invalid",
			kRelation,
			source);
	}
	const float timeToXEdge = std::fabs(localThreatX) > kEpsilon
		? supportHalfX / std::fabs(localThreatX)
		: (std::numeric_limits<float>::max)();
	const float timeToZEdge = std::fabs(localThreatZ) > kEpsilon
		? supportHalfZ / std::fabs(localThreatZ)
		: (std::numeric_limits<float>::max)();
	const bool threatAlongX = timeToXEdge <= timeToZEdge;
	const float edgeDirectionX = threatAlongX
		? (localThreatX >= 0.0f ? 1.0f : -1.0f)
		: 0.0f;
	const float edgeDirectionZ = threatAlongX
		? 0.0f
		: (localThreatZ >= 0.0f ? 1.0f : -1.0f);
	const float supportTangentLength = threatAlongX
		? std::fabs(support.scale.z)
		: std::fabs(support.scale.x);
	const float availableTangentLength =
		supportTangentLength - 2.0f * cornerInset;
	const float resolvedLength = segmentLength <= kEpsilon
		? availableTangentLength
		: segmentLength;
	if (availableTangentLength < 0.05f ||
		resolvedLength > availableTangentLength + kEpsilon) {
		return Failure(
			kOperator,
			"threat_shelter_segment_does_not_fit_edge",
			kRelation,
			source);
	}
	const float hitT = threatAlongX ? timeToXEdge : timeToZEdge;
	const float hitTangent = threatAlongX
		? localThreatZ * hitT
		: localThreatX * hitT;
	const float maximumTangentOffset = (std::max)(
		0.0f,
		(availableTangentLength - resolvedLength) * 0.5f);
	const float tangentCenter = (std::max)(
		-maximumTangentOffset,
		(std::min)(maximumTangentOffset, hitTangent));
	const float normalizedTangentOffset =
		maximumTangentOffset > kEpsilon
		? tangentCenter / maximumTangentOffset
		: 0.0f;

	AiLevelSpatialOperatorProposal result =
		AiLevelPreviewPlaceBoundaryOnSurfaceEdge(
			source,
			support,
			edgeDirectionX,
			edgeDirectionZ,
			normalizedTangentOffset,
			segmentLength,
			thickness,
			cornerInset);
	result.operatorId = kOperator;
	result.relationKind = kRelation;
	return result;
}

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
	float inwardInset) {
	static constexpr const char* kOperator =
		"place_threat_relative_shelter_on_surface.v0.2";
	static constexpr const char* kRelation =
		"inset_threat_facing_shelter_preserving_route_opening";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(threatSource.position) ||
		!Finite3(continuationTarget.position) ||
		!std::isfinite(segmentLength) ||
		!std::isfinite(thickness) ||
		!std::isfinite(cornerInset) ||
		!std::isfinite(minimumRouteOpening) ||
		!std::isfinite(inwardInset) ||
		segmentLength < 0.05f || segmentLength > 64.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		cornerInset < 0.0f || cornerInset > 4.0f ||
		minimumRouteOpening < 1.8f || minimumRouteOpening > 12.0f ||
		inwardInset < 0.1f || inwardInset > 12.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_route_preserving_shelter_input",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	auto worldToLocalDirection = [&](const DirectX::XMFLOAT3& target) {
		const float worldX = target.x - support.position.x;
		const float worldZ = target.z - support.position.z;
		return DirectX::XMFLOAT2{
			cosine * worldX - sine * worldZ,
			sine * worldX + cosine * worldZ};
	};
	const DirectX::XMFLOAT2 localThreat =
		worldToLocalDirection(threatSource.position);
	const DirectX::XMFLOAT2 localContinuation =
		worldToLocalDirection(continuationTarget.position);
	const float threatDistance = std::sqrt(
		localThreat.x * localThreat.x + localThreat.y * localThreat.y);
	const float continuationDistance = std::sqrt(
		localContinuation.x * localContinuation.x +
		localContinuation.y * localContinuation.y);
	if (threatDistance <= kEpsilon || continuationDistance <= kEpsilon) {
		return Failure(
			kOperator,
			"threat_or_continuation_direction_undefined",
			kRelation,
			source);
	}

	const float supportHalfX = std::fabs(support.scale.x) * 0.5f;
	const float supportHalfZ = std::fabs(support.scale.z) * 0.5f;
	const float timeToXEdge = std::fabs(localThreat.x) > kEpsilon
		? supportHalfX / std::fabs(localThreat.x)
		: (std::numeric_limits<float>::max)();
	const float timeToZEdge = std::fabs(localThreat.y) > kEpsilon
		? supportHalfZ / std::fabs(localThreat.y)
		: (std::numeric_limits<float>::max)();
	const bool threatAlongX = timeToXEdge <= timeToZEdge;
	const float edgeSign = threatAlongX
		? (localThreat.x >= 0.0f ? 1.0f : -1.0f)
		: (localThreat.y >= 0.0f ? 1.0f : -1.0f);
	const float supportNormalLength = threatAlongX
		? std::fabs(support.scale.x)
		: std::fabs(support.scale.z);
	const float supportTangentLength = threatAlongX
		? std::fabs(support.scale.z)
		: std::fabs(support.scale.x);
	const float availableTangentLength =
		supportTangentLength - 2.0f * cornerInset;
	if (availableTangentLength <
		segmentLength + minimumRouteOpening - kEpsilon) {
		return Failure(
			kOperator,
			"route_opening_and_shelter_do_not_fit_support",
			kRelation,
			source);
	}
	const float baseNormalOffset =
		(supportNormalLength - thickness) * 0.5f;
	if (baseNormalOffset - inwardInset < 0.0f) {
		return Failure(
			kOperator,
			"shelter_inward_inset_exceeds_support_depth",
			kRelation,
			source);
	}

	const float threatHitT = threatAlongX ? timeToXEdge : timeToZEdge;
	const float threatHitTangent = threatAlongX
		? localThreat.y * threatHitT
		: localThreat.x * threatHitT;
	const float continuationNormal = threatAlongX
		? localContinuation.x
		: localContinuation.y;
	const float continuationTangent = threatAlongX
		? localContinuation.y
		: localContinuation.x;
	const float continuationEdgeT = std::fabs(continuationNormal) > kEpsilon
		? (supportNormalLength * 0.5f) /
			std::fabs(continuationNormal)
		: 0.0f;
	const float continuationHitTangent =
		continuationTangent * continuationEdgeT;
	const float relativeTangent =
		continuationHitTangent - threatHitTangent;
	const bool openingOnPositiveSide = std::fabs(relativeTangent) > 0.1f
		? relativeTangent > 0.0f
		: threatHitTangent < 0.0f;
	const float tangentHalf = availableTangentLength * 0.5f;
	const float tangentCenter = openingOnPositiveSide
		? -tangentHalf + segmentLength * 0.5f
		: tangentHalf - segmentLength * 0.5f;
	const float normalCenter =
		edgeSign * (baseNormalOffset - inwardInset);
	const DirectX::XMFLOAT3 local = threatAlongX
		? DirectX::XMFLOAT3{
			normalCenter,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			tangentCenter}
		: DirectX::XMFLOAT3{
			tangentCenter,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			normalCenter};

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = threatAlongX
		? DirectX::XMFLOAT3{
			thickness,
			std::fabs(source.scale.y),
			segmentLength}
		: DirectX::XMFLOAT3{
			segmentLength,
			std::fabs(source.scale.y),
			thickness};
	result.derivedLength = segmentLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewPlaceContinuationAlignedThreatScreenOnSurface(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	const AiLevelSpatialTransform& threatSource,
	const AiLevelSpatialTransform& continuationTarget,
	float segmentLength,
	float thickness,
	float cornerInset,
	float minimumRouteOpening) {
	static constexpr const char* kOperator =
		"place_continuation_aligned_threat_screen_on_surface.v0.1";
	static constexpr const char* kRelation =
		"continuation_aligned_threat_facing_route_screen";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(threatSource.position) ||
		!Finite3(continuationTarget.position) ||
		!std::isfinite(segmentLength) ||
		!std::isfinite(thickness) ||
		!std::isfinite(cornerInset) ||
		!std::isfinite(minimumRouteOpening) ||
		segmentLength < 0.0f || segmentLength > 64.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		cornerInset < 0.0f || cornerInset > 4.0f ||
		minimumRouteOpening < 1.8f || minimumRouteOpening > 12.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_continuation_threat_screen_input",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	auto worldToLocalDirection = [&](const DirectX::XMFLOAT3& target) {
		const float worldX = target.x - support.position.x;
		const float worldZ = target.z - support.position.z;
		return DirectX::XMFLOAT2{
			cosine * worldX - sine * worldZ,
			sine * worldX + cosine * worldZ};
	};
	const DirectX::XMFLOAT2 localThreat =
		worldToLocalDirection(threatSource.position);
	const DirectX::XMFLOAT2 localContinuation =
		worldToLocalDirection(continuationTarget.position);
	const float continuationDistance = std::sqrt(
		localContinuation.x * localContinuation.x +
		localContinuation.y * localContinuation.y);
	if (continuationDistance <= kEpsilon) {
		return Failure(
			kOperator,
			"continuation_direction_undefined",
			kRelation,
			source);
	}

	const bool continuationAlongX =
		std::fabs(localContinuation.x) >= std::fabs(localContinuation.y);
	const float lateralThreat = continuationAlongX
		? localThreat.y
		: localThreat.x;
	if (std::fabs(lateralThreat) <= 0.10f) {
		return Failure(
			kOperator,
			"threat_has_no_stable_lateral_side_relative_to_continuation",
			kRelation,
			source);
	}

	const float supportRouteWidth = continuationAlongX
		? std::fabs(support.scale.z)
		: std::fabs(support.scale.x);
	if (supportRouteWidth - thickness < minimumRouteOpening - kEpsilon) {
		return Failure(
			kOperator,
			"continuation_threat_screen_violates_route_opening",
			kRelation,
			source);
	}

	const float lateralSign = lateralThreat >= 0.0f ? 1.0f : -1.0f;
	AiLevelSpatialOperatorProposal result =
		AiLevelPreviewPlaceBoundaryOnSurfaceEdge(
			source,
			support,
			continuationAlongX ? 0.0f : lateralSign,
			continuationAlongX ? lateralSign : 0.0f,
			0.0f,
			segmentLength,
			thickness,
			cornerInset);
	result.operatorId = kOperator;
	result.relationKind = kRelation;
	return result;
}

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
	float minimumRouteOpening) {
	static constexpr const char* kOperator =
		"place_continuation_aligned_threat_screen_on_surface.v0.2";
	static constexpr const char* kRelation =
		"topology_preserving_continuation_aligned_threat_facing_route_screen";
	if (!Finite3(routeEntryTarget.position) ||
		!Finite3(continuationTarget.position) ||
		!Finite3(support.position)) {
		return Failure(
			kOperator,
			"route_entry_or_continuation_not_finite",
			kRelation,
			source);
	}

	const DirectX::XMFLOAT2 entry{
		routeEntryTarget.position.x - support.position.x,
		routeEntryTarget.position.z - support.position.z};
	const DirectX::XMFLOAT2 continuation{
		continuationTarget.position.x - support.position.x,
		continuationTarget.position.z - support.position.z};
	const float entryLength = std::sqrt(
		entry.x * entry.x + entry.y * entry.y);
	const float continuationLength = std::sqrt(
		continuation.x * continuation.x +
		continuation.y * continuation.y);
	if (entryLength <= kEpsilon || continuationLength <= kEpsilon) {
		return Failure(
			kOperator,
			"route_entry_or_continuation_direction_undefined",
			kRelation,
			source);
	}
	const float throughRouteDot =
		(entry.x * continuation.x + entry.y * continuation.y) /
		(entryLength * continuationLength);
	if (throughRouteDot > -0.65f) {
		return Failure(
			kOperator,
			"support_is_not_a_topology_safe_through_route_segment",
			kRelation,
			source);
	}

	AiLevelSpatialOperatorProposal result =
		AiLevelPreviewPlaceContinuationAlignedThreatScreenOnSurface(
			source,
			support,
			threatSource,
			continuationTarget,
			segmentLength,
			thickness,
			cornerInset,
			minimumRouteOpening);
	result.operatorId = kOperator;
	result.relationKind = kRelation;
	return result;
}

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
	float cornerInset) {
	static constexpr const char* kOperator =
		"place_boundary_threshold_segment_on_surface_edge.v0.1";
	static constexpr const char* kRelation =
		"target_aligned_surface_edge_threshold_segment";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!Finite3(openingTarget.position) ||
		!std::isfinite(localEdgeDirectionX) ||
		!std::isfinite(localEdgeDirectionZ) ||
		!std::isfinite(segmentSide) ||
		!std::isfinite(openingWidth) ||
		!std::isfinite(thickness) ||
		!std::isfinite(cornerInset) ||
		std::fabs(std::fabs(segmentSide) - 1.0f) > 0.02f ||
		openingWidth < 1.2f || openingWidth > 24.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		cornerInset < 0.0f || cornerInset > 4.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_target_aligned_threshold_input",
			kRelation,
			source);
	}
	const float directionLength = std::sqrt(
		localEdgeDirectionX * localEdgeDirectionX +
		localEdgeDirectionZ * localEdgeDirectionZ);
	if (directionLength <= kEpsilon) {
		return Failure(
			kOperator,
			"boundary_edge_direction_missing",
			kRelation,
			source);
	}
	const float dx = localEdgeDirectionX / directionLength;
	const float dz = localEdgeDirectionZ / directionLength;
	const bool normalAlongX = std::fabs(dx) >= std::fabs(dz);
	const float dominant = normalAlongX ? std::fabs(dx) : std::fabs(dz);
	const float minor = normalAlongX ? std::fabs(dz) : std::fabs(dx);
	if (dominant < 0.999f || minor > 0.02f) {
		return Failure(
			kOperator,
			"boundary_edge_direction_not_cardinal",
			kRelation,
			source);
	}

	const float supportNormalLength = normalAlongX
		? std::fabs(support.scale.x)
		: std::fabs(support.scale.z);
	const float supportTangentLength = normalAlongX
		? std::fabs(support.scale.z)
		: std::fabs(support.scale.x);
	const float availableTangentHalf =
		supportTangentLength * 0.5f - cornerInset;
	if (supportNormalLength + kEpsilon < thickness ||
		availableTangentHalf <= kEpsilon ||
		openingWidth >= 2.0f * availableTangentHalf - 0.10f) {
		return Failure(
			kOperator,
			"target_aligned_threshold_does_not_fit_support_edge",
			kRelation,
			source);
	}

	const float cosine = std::cos(support.rotationEulerRadians.y);
	const float sine = std::sin(support.rotationEulerRadians.y);
	const float targetWorldX =
		openingTarget.position.x - support.position.x;
	const float targetWorldZ =
		openingTarget.position.z - support.position.z;
	const float targetLocalX =
		cosine * targetWorldX - sine * targetWorldZ;
	const float targetLocalZ =
		sine * targetWorldX + cosine * targetWorldZ;
	const float openingCenter =
		normalAlongX ? targetLocalZ : targetLocalX;
	const float openingHalf = openingWidth * 0.5f;
	const float openingMinimum = openingCenter - openingHalf;
	const float openingMaximum = openingCenter + openingHalf;
	if (openingMinimum <= -availableTangentHalf + 0.05f ||
		openingMaximum >= availableTangentHalf - 0.05f) {
		return Failure(
			kOperator,
			"target_aligned_threshold_opening_exceeds_edge_budget",
			kRelation,
			source);
	}

	const bool negativeSide = segmentSide < 0.0f;
	const float segmentMinimum = negativeSide
		? -availableTangentHalf
		: openingMaximum;
	const float segmentMaximum = negativeSide
		? openingMinimum
		: availableTangentHalf;
	const float segmentLength = segmentMaximum - segmentMinimum;
	if (segmentLength < 0.05f) {
		return Failure(
			kOperator,
			"target_aligned_threshold_segment_too_short",
			kRelation,
			source);
	}
	const float tangentOffset =
		(segmentMinimum + segmentMaximum) * 0.5f;
	const float normalOffset =
		(supportNormalLength - thickness) * 0.5f;
	const DirectX::XMFLOAT3 local = normalAlongX
		? DirectX::XMFLOAT3{
			dx >= 0.0f ? normalOffset : -normalOffset,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			tangentOffset}
		: DirectX::XMFLOAT3{
			tangentOffset,
			std::fabs(support.scale.y) * 0.5f +
				std::fabs(source.scale.y) * 0.5f,
			dz >= 0.0f ? normalOffset : -normalOffset};

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, support);
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = normalAlongX
		? DirectX::XMFLOAT3{
			thickness,
			std::fabs(source.scale.y),
			segmentLength}
		: DirectX::XMFLOAT3{
			segmentLength,
			std::fabs(source.scale.y),
			thickness};
	result.derivedLength = segmentLength;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewPlaceCeilingOverSupport(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& support,
	float clearHeight,
	float thickness,
	float edgeInset) {
	static constexpr const char* kOperator =
		"place_ceiling_over_support.v0.1";
	static constexpr const char* kRelation =
		"horizontal_ceiling_above_support_with_clear_height";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(support.position) || !Finite3(support.scale) ||
		!std::isfinite(clearHeight) ||
		!std::isfinite(thickness) ||
		!std::isfinite(edgeInset) ||
		clearHeight < 2.5f || clearHeight > 12.0f ||
		thickness < 0.05f || thickness > 4.0f ||
		edgeInset < 0.0f || edgeInset > 4.0f ||
		std::fabs(support.rotationEulerRadians.x) > 0.02f ||
		std::fabs(support.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_ceiling_input",
			kRelation,
			source);
	}
	const float ceilingX =
		std::fabs(support.scale.x) - 2.0f * edgeInset;
	const float ceilingZ =
		std::fabs(support.scale.z) - 2.0f * edgeInset;
	if (ceilingX < 0.05f || ceilingZ < 0.05f) {
		return Failure(
			kOperator,
			"ceiling_inset_consumes_support_footprint",
			kRelation,
			source);
	}
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		support.position.x,
		support.position.y +
			std::fabs(support.scale.y) * 0.5f +
			clearHeight + thickness * 0.5f,
		support.position.z
	};
	result.after.rotationEulerRadians = {
		0.0f,
		support.rotationEulerRadians.y,
		0.0f
	};
	result.after.scale = { ceilingX, thickness, ceilingZ };
	result.derivedLength = clearHeight;
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal AiLevelPreviewExtendFaceAligned(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& anchor,
	float localDirectionX,
	float localDirectionZ,
	float gap) {
	static constexpr const char* kOperator = "extend_face_aligned.v0.1";
	static constexpr const char* kRelation =
		"parallel_face_extension";
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(anchor.position) || !Finite3(anchor.scale) ||
		!std::isfinite(localDirectionX) ||
		!std::isfinite(localDirectionZ) || !std::isfinite(gap) ||
		gap < 0.0f || gap > 8.0f ||
		std::fabs(anchor.rotationEulerRadians.x) > 0.02f ||
		std::fabs(anchor.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_or_invalid_extension_input",
			kRelation,
			source);
	}
	const float directionLength = std::sqrt(
		localDirectionX * localDirectionX +
		localDirectionZ * localDirectionZ);
	if (directionLength <= kEpsilon) {
		return Failure(
			kOperator,
			"extension_direction_missing",
			kRelation,
			source);
	}
	const float dx = localDirectionX / directionLength;
	const float dz = localDirectionZ / directionLength;
	const bool alongX = std::fabs(dx) >= std::fabs(dz);
	const float anchorHalf =
		alongX
		? std::fabs(anchor.scale.x) * 0.5f
		: std::fabs(anchor.scale.z) * 0.5f;
	const float subjectHalf =
		alongX
		? std::fabs(source.scale.x) * 0.5f
		: std::fabs(source.scale.z) * 0.5f;
	const float distance = anchorHalf + subjectHalf + gap;
	const DirectX::XMFLOAT3 local = {
		alongX ? (dx >= 0.0f ? distance : -distance) : 0.0f,
		0.0f,
		alongX ? 0.0f : (dz >= 0.0f ? distance : -distance)
	};
	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = LocalXZToWorld(local, anchor);
	result.after.rotationEulerRadians = {
		0.0f,
		anchor.rotationEulerRadians.y,
		0.0f
	};
	FinalizeTransformErrors(result);
	return result;
}

AiLevelSpatialOperatorProposal
AiLevelPreviewExtendFaceAlignedToReferenceFrame(
	const AiLevelSpatialTransform& source,
	const AiLevelSpatialTransform& anchor,
	const AiLevelSpatialTransform& referenceFrame,
	const DirectX::XMFLOAT2& continuationLocalAxisXZ,
	float gap) {
	static constexpr const char* kOperator =
		"extend_face_aligned_to_reference_frame.v0.1";
	static constexpr const char* kRelation =
		"localized_route_turnout_returns_to_reference_frame";
	const float axisLength = std::sqrt(
		continuationLocalAxisXZ.x * continuationLocalAxisXZ.x +
		continuationLocalAxisXZ.y * continuationLocalAxisXZ.y);
	const bool cardinalAxis =
		std::isfinite(axisLength) &&
		std::fabs(axisLength - 1.0f) <= 0.01f &&
		((std::fabs(continuationLocalAxisXZ.x) >= 0.99f &&
			std::fabs(continuationLocalAxisXZ.y) <= 0.01f) ||
			(std::fabs(continuationLocalAxisXZ.y) >= 0.99f &&
				std::fabs(continuationLocalAxisXZ.x) <= 0.01f));
	if (!Finite3(source.position) || !Finite3(source.scale) ||
		!Finite3(anchor.position) || !Finite3(anchor.scale) ||
		!Finite3(referenceFrame.position) ||
		!Finite3(referenceFrame.scale) || !cardinalAxis ||
		!std::isfinite(gap) || gap < 0.0f || gap > 8.0f ||
		std::fabs(anchor.rotationEulerRadians.x) > 0.02f ||
		std::fabs(anchor.rotationEulerRadians.z) > 0.02f ||
		std::fabs(referenceFrame.rotationEulerRadians.x) > 0.02f ||
		std::fabs(referenceFrame.rotationEulerRadians.z) > 0.02f) {
		return Failure(
			kOperator,
			"non_finite_invalid_or_non_cardinal_reference_extension_input",
			kRelation,
			source);
	}

	const float dx = continuationLocalAxisXZ.x;
	const float dz = continuationLocalAxisXZ.y;
	const float referenceCosine =
		std::cos(referenceFrame.rotationEulerRadians.y);
	const float referenceSine =
		std::sin(referenceFrame.rotationEulerRadians.y);
	const DirectX::XMFLOAT2 worldDirection = {
		referenceCosine * dx + referenceSine * dz,
		-referenceSine * dx + referenceCosine * dz
	};
	const float anchorCosine =
		std::cos(anchor.rotationEulerRadians.y);
	const float anchorSine =
		std::sin(anchor.rotationEulerRadians.y);
	const float anchorLocalX =
		anchorCosine * worldDirection.x -
		anchorSine * worldDirection.y;
	const float anchorLocalZ =
		anchorSine * worldDirection.x +
		anchorCosine * worldDirection.y;
	const float anchorHalf =
		std::fabs(anchorLocalX) * std::fabs(anchor.scale.x) * 0.5f +
		std::fabs(anchorLocalZ) * std::fabs(anchor.scale.z) * 0.5f;
	const float subjectHalf =
		std::fabs(dx) * std::fabs(source.scale.x) * 0.5f +
		std::fabs(dz) * std::fabs(source.scale.z) * 0.5f;
	const float distance = anchorHalf + subjectHalf + gap;

	AiLevelSpatialOperatorProposal result;
	result.valid = true;
	result.operatorId = kOperator;
	result.reasonCode = "proposal_ready";
	result.relationKind = kRelation;
	result.before = source;
	result.after = source;
	result.after.position = {
		anchor.position.x + worldDirection.x * distance,
		anchor.position.y + std::fabs(anchor.scale.y) * 0.5f -
			std::fabs(source.scale.y) * 0.5f,
		anchor.position.z + worldDirection.y * distance
	};
	result.after.rotationEulerRadians = {
		0.0f,
		referenceFrame.rotationEulerRadians.y,
		0.0f
	};
	result.derivedLength = distance;
	result.derivedTopSurfaceAlignmentApplied = true;
	FinalizeTransformErrors(result);
	return result;
}
