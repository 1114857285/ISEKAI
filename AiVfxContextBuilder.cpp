/*
Interview Review Notes / 面接レビュー注釈
JP: AI 向け VFX 証拠パイプラインです。画像・ROI・GPU readback は必ず境界とハッシュ証拠を持ちます。
EN: AI-facing VFX evidence pipeline. Image, ROI, and GPU readback data are kept behind explicit boundaries and hash-pinned evidence.
Focus: AI VFX evidence and GPU/readback pipeline.
*/

#include "AiVfxContextBuilder.h"

#include "EffectsSystem.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <sstream>

namespace {
	constexpr size_t kAiVfxContextParametersPerEmitter = 13;
	constexpr float kAiVfxProjectedBoundsDefaultCaptureWidth = 640.0f;
	constexpr float kAiVfxProjectedBoundsDefaultCaptureHeight = 360.0f;

	std::string EscapeJson(const std::string& value) {
		std::string escaped;
		escaped.reserve(value.size() + 8);
		for (const char c : value) {
			switch (c) {
			case '\\': escaped += "\\\\"; break;
			case '"': escaped += "\\\""; break;
			case '\n': escaped += "\\n"; break;
			case '\r': escaped += "\\r"; break;
			case '\t': escaped += "\\t"; break;
			default:
				escaped += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
				break;
			}
		}
		return escaped;
	}

	void AppendString(std::ostream& out, const std::string& value) {
		out << "\"" << EscapeJson(value) << "\"";
	}

	void AppendVec2(std::ostream& out, const DirectX::XMFLOAT2& value) {
		out << "{\"x\":" << value.x << ",\"y\":" << value.y << "}";
	}

	void AppendVec3(std::ostream& out, const DirectX::XMFLOAT3& value) {
		out << "{\"x\":" << value.x << ",\"y\":" << value.y << ",\"z\":" << value.z << "}";
	}

	void AppendBoundsAabb(std::ostream& out, const EffectBoundsAabb& bounds) {
		out << "{\"available\":" << (bounds.available ? "true" : "false")
			<< ",\"min\":";
		AppendVec3(out, bounds.min);
		out << ",\"max\":";
		AppendVec3(out, bounds.max);
		out << ",\"center\":";
		AppendVec3(out, bounds.center);
		out << ",\"extent\":";
		AppendVec3(out, bounds.extent);
		out << ",\"paddingWorldUnits\":" << bounds.paddingWorldUnits << "}";
	}

	bool IsPositiveFinite(float value) {
		return std::isfinite(value) && value > 0.0f;
	}

	float ClampFloat(float value, float minValue, float maxValue) {
		return (std::max)(minValue, (std::min)(value, maxValue));
	}

	bool ValidateProjectionContext(const AiVfxProjectionContext* projectionContext) {
		return projectionContext &&
			projectionContext->available &&
			IsPositiveFinite(projectionContext->sourceViewportWidth) &&
			IsPositiveFinite(projectionContext->sourceViewportHeight) &&
			IsPositiveFinite(projectionContext->captureViewportWidth) &&
			IsPositiveFinite(projectionContext->captureViewportHeight);
	}

	void AppendRect(std::ostream& out, float x, float y, float width, float height) {
		out << "{\"x\":" << x
			<< ",\"y\":" << y
			<< ",\"width\":" << width
			<< ",\"height\":" << height << "}";
	}

	bool ProjectWorldPointToSourceViewport(
		const DirectX::XMFLOAT3& point,
		const AiVfxProjectionContext& projectionContext,
		float* outX,
		float* outY,
		float* outDepth) {
		DirectX::XMMATRIX viewProjection = DirectX::XMLoadFloat4x4(&projectionContext.viewProjection);
		DirectX::XMVECTOR projected = DirectX::XMVector3TransformCoord(DirectX::XMLoadFloat3(&point), viewProjection);
		const float ndcX = DirectX::XMVectorGetX(projected);
		const float ndcY = DirectX::XMVectorGetY(projected);
		const float ndcZ = DirectX::XMVectorGetZ(projected);
		if (!std::isfinite(ndcX) || !std::isfinite(ndcY) || !std::isfinite(ndcZ)) {
			return false;
		}
		if (outX) {
			*outX = (ndcX * 0.5f + 0.5f) * projectionContext.sourceViewportWidth;
		}
		if (outY) {
			*outY = (-ndcY * 0.5f + 0.5f) * projectionContext.sourceViewportHeight;
		}
		if (outDepth) {
			*outDepth = ndcZ;
		}
		return true;
	}

	void AppendUnavailableProjectedBounds(std::ostream& out, const char* reason) {
		out << "{\"available\":false"
			<< ",\"reason\":\"" << reason << "\""
			<< ",\"projectionSource\":\"EffectsLiveBoundsSnapshot + Scene camera/viewProjection/viewport\""
			<< ",\"rectPixels\":null"
			<< ",\"rectNormalized\":null"
			<< ",\"depthRange\":null"
			<< ",\"cornerCount\":8"
			<< ",\"visibleCornerCount\":0"
			<< ",\"clipped\":false"
			<< ",\"outsideView\":true"
			<< ",\"imageRoiAvailable\":false}";
	}

	bool AppendProjectedBoundsMetadata(
		std::ostream& out,
		const EffectBoundsAabb& bounds,
		const AiVfxProjectionContext* projectionContext) {
		if (!bounds.available) {
			AppendUnavailableProjectedBounds(out, "World bounds are unavailable for this emitter.");
			return false;
		}
		if (!ValidateProjectionContext(projectionContext)) {
			AppendUnavailableProjectedBounds(out, "Projection context is not connected or has invalid viewport dimensions.");
			return false;
		}

		const DirectX::XMFLOAT3 corners[8] = {
			{ bounds.min.x, bounds.min.y, bounds.min.z },
			{ bounds.max.x, bounds.min.y, bounds.min.z },
			{ bounds.min.x, bounds.max.y, bounds.min.z },
			{ bounds.max.x, bounds.max.y, bounds.min.z },
			{ bounds.min.x, bounds.min.y, bounds.max.z },
			{ bounds.max.x, bounds.min.y, bounds.max.z },
			{ bounds.min.x, bounds.max.y, bounds.max.z },
			{ bounds.max.x, bounds.max.y, bounds.max.z },
		};

		float minX = (std::numeric_limits<float>::max)();
		float minY = (std::numeric_limits<float>::max)();
		float maxX = (std::numeric_limits<float>::lowest)();
		float maxY = (std::numeric_limits<float>::lowest)();
		float minDepth = (std::numeric_limits<float>::max)();
		float maxDepth = (std::numeric_limits<float>::lowest)();
		size_t validCornerCount = 0;
		size_t visibleCornerCount = 0;

		for (const DirectX::XMFLOAT3& corner : corners) {
			float x = 0.0f;
			float y = 0.0f;
			float depth = 0.0f;
			if (!ProjectWorldPointToSourceViewport(corner, *projectionContext, &x, &y, &depth)) {
				continue;
			}
			++validCornerCount;
			minDepth = (std::min)(minDepth, depth);
			maxDepth = (std::max)(maxDepth, depth);
			if (depth < 0.0f || depth > 1.0f) {
				continue;
			}
			++visibleCornerCount;
			minX = (std::min)(minX, x);
			minY = (std::min)(minY, y);
			maxX = (std::max)(maxX, x);
			maxY = (std::max)(maxY, y);
		}

		if (validCornerCount == 0) {
			AppendUnavailableProjectedBounds(out, "All projected corners are invalid.");
			return false;
		}
		if (visibleCornerCount == 0) {
			AppendUnavailableProjectedBounds(out, "All projected corners are outside the camera depth range.");
			return false;
		}

		const bool clipped =
			minX < 0.0f ||
			minY < 0.0f ||
			maxX > projectionContext->sourceViewportWidth ||
			maxY > projectionContext->sourceViewportHeight;
		const float clampedMinX = ClampFloat(minX, 0.0f, projectionContext->sourceViewportWidth);
		const float clampedMinY = ClampFloat(minY, 0.0f, projectionContext->sourceViewportHeight);
		const float clampedMaxX = ClampFloat(maxX, 0.0f, projectionContext->sourceViewportWidth);
		const float clampedMaxY = ClampFloat(maxY, 0.0f, projectionContext->sourceViewportHeight);
		if (clampedMaxX <= clampedMinX || clampedMaxY <= clampedMinY) {
			AppendUnavailableProjectedBounds(out, "Projected bounds collapse after viewport clipping.");
			return false;
		}

		const float captureScaleX = projectionContext->captureViewportWidth / projectionContext->sourceViewportWidth;
		const float captureScaleY = projectionContext->captureViewportHeight / projectionContext->sourceViewportHeight;
		const float captureX = clampedMinX * captureScaleX;
		const float captureY = clampedMinY * captureScaleY;
		const float captureWidth = (clampedMaxX - clampedMinX) * captureScaleX;
		const float captureHeight = (clampedMaxY - clampedMinY) * captureScaleY;

		out << "{\"available\":true"
			<< ",\"reason\":\"Projected from live CPU world bounds into capped capture-space metadata.\""
			<< ",\"projectionSource\":\"EffectsLiveBoundsSnapshot + Scene camera/viewProjection/viewport\""
			<< ",\"rectPixels\":";
		AppendRect(out, captureX, captureY, captureWidth, captureHeight);
		out << ",\"rectNormalized\":";
		AppendRect(
			out,
			captureX / projectionContext->captureViewportWidth,
			captureY / projectionContext->captureViewportHeight,
			captureWidth / projectionContext->captureViewportWidth,
			captureHeight / projectionContext->captureViewportHeight);
		out << ",\"depthRange\":{\"min\":" << minDepth << ",\"max\":" << maxDepth << "}"
			<< ",\"cornerCount\":8"
			<< ",\"visibleCornerCount\":" << visibleCornerCount
			<< ",\"clipped\":" << (clipped ? "true" : "false")
			<< ",\"outsideView\":false"
			<< ",\"sourceViewport\":{\"width\":" << projectionContext->sourceViewportWidth
			<< ",\"height\":" << projectionContext->sourceViewportHeight << "}"
			<< ",\"captureViewport\":{\"width\":" << projectionContext->captureViewportWidth
			<< ",\"height\":" << projectionContext->captureViewportHeight << "}"
			<< ",\"imageRoiAvailable\":false}";
		return true;
	}

	void AppendLiveBoundsRuntimeSummary(
		std::ostream& out,
		const EffectsLiveBoundsSnapshot* liveBoundsSnapshot,
		const AiVfxProjectionContext* projectionContext,
		size_t* outProjectedEmitterCount) {
		if (outProjectedEmitterCount) {
			*outProjectedEmitterCount = 0;
		}
		if (!liveBoundsSnapshot) {
			out << "{\"available\":false"
				<< ",\"reason\":\"No live EffectsSystem snapshot is connected to this context build.\""
				<< ",\"source\":\".dxvfx descriptor only\""
				<< ",\"boundsSpace\":\"world\""
				<< ",\"projectedBoundsAvailable\":false"
				<< ",\"emitters\":[]}";
			return;
		}

		out << "{\"available\":" << (liveBoundsSnapshot->available ? "true" : "false")
			<< ",\"status\":\"" << (liveBoundsSnapshot->available ? "LiveBoundsMetadata" : "NoLiveEmitterBounds") << "\""
			<< ",\"source\":\"EffectsSystem::GetLiveBoundsSnapshot\""
			<< ",\"snapshotSequence\":" << liveBoundsSnapshot->sequence
			<< ",\"activeParticles\":" << liveBoundsSnapshot->activeParticles
			<< ",\"emitterCount\":" << liveBoundsSnapshot->emitterCount
			<< ",\"boundsSpace\":\"world\""
			<< ",\"projectedBoundsAvailable\":" << (ValidateProjectionContext(projectionContext) ? "true" : "false")
			<< ",\"imageRoiAvailable\":false"
			<< ",\"reason\":\""
			<< (liveBoundsSnapshot->available
				? "Live CPU particle bounds are connected as metadata; projected bounds are metadata-only and ROI image output is deferred."
				: "EffectsSystem snapshot is connected, but no live emitter bounds are available for this frame.")
			<< "\",\"emitters\":[";
		for (size_t i = 0; i < liveBoundsSnapshot->emitters.size(); ++i) {
			const EffectEmitterLiveBounds& emitter = liveBoundsSnapshot->emitters[i];
			if (i > 0) {
				out << ",";
			}
			out << "{\"emitterIndex\":" << emitter.emitterIndex
				<< ",\"emitterNameHash\":" << emitter.emitterNameHash
				<< ",\"activeParticles\":" << emitter.activeParticles
				<< ",\"confidence\":" << emitter.confidence
				<< ",\"worldBounds\":";
			AppendBoundsAabb(out, emitter.worldBounds);
			out << ",\"projectedBounds\":";
			if (AppendProjectedBoundsMetadata(out, emitter.worldBounds, projectionContext) && outProjectedEmitterCount) {
				++(*outProjectedEmitterCount);
			}
			out << ",\"limitations\":[\"World bounds are conservative CPU particle AABBs.\",\"Projected bounds are metadata-only and do not authorize ROI image writes.\",\"No screen-space ROI crop is authorized by this metadata.\"]}";
		}
		out << "],\"limitations\":["
			<< "\"CPU-only live bounds metadata; no GPU feature buffer is included.\","
			<< "\"Projected bounds are metadata-only; semantic ROI image writes require later gates.\","
			<< "\"No runtime mutation or asset write is performed.\""
			<< "]}";
	}

	void AppendSidecarRoiEvidence(std::ostream& out, const AiVfxSidecarRoiEvidence* evidence) {
		out << "{\"requested\":" << (evidence && evidence->requested ? "true" : "false");
		if (!evidence || !evidence->requested) {
			out << ",\"supplementalAvailable\":false"
				<< ",\"semantic\":false"
				<< ",\"heuristicFallback\":false"
				<< ",\"hashPinned\":false"
				<< ",\"sourceBundleMutation\":false"
				<< ",\"canonicalRoiReplacement\":false"
				<< ",\"copyIntoSourceBundle\":false"
				<< ",\"errorCode\":\"not_requested\""
				<< ",\"message\":\"No explicit sidecarRoiExtensionPath was provided.\""
				<< ",\"limitations\":[\"Sidecar ROI is optional supplemental evidence and never replaces canonical ROI.\"]}";
			return;
		}

		out << ",\"supplementalAvailable\":" << (evidence->supplementalAvailable ? "true" : "false")
			<< ",\"semantic\":" << (evidence->semantic ? "true" : "false")
			<< ",\"heuristicFallback\":" << (evidence->heuristicFallback ? "true" : "false")
			<< ",\"hashPinned\":" << (evidence->hashPinned ? "true" : "false")
			<< ",\"sourceBundleMutation\":" << (evidence->sourceBundleMutation ? "true" : "false")
			<< ",\"canonicalRoiReplacement\":" << (evidence->canonicalRoiReplacement ? "true" : "false")
			<< ",\"copyIntoSourceBundle\":" << (evidence->copyIntoSourceBundle ? "true" : "false")
			<< ",\"errorCode\":";
		AppendString(out, evidence->errorCode);
		out << ",\"message\":";
		AppendString(out, evidence->message);
		out << ",\"extension\":{\"path\":";
		AppendString(out, evidence->extensionPath);
		out << ",\"sha256\":";
		AppendString(out, evidence->extensionSha256);
		out << "},\"source\":{\"bundlePath\":";
		AppendString(out, evidence->sourceBundlePath);
		out << ",\"finalColorPath\":";
		AppendString(out, evidence->sourceFinalColorPath);
		out << ",\"finalColorSha256\":";
		AppendString(out, evidence->sourceFinalColorSha256);
		out << ",\"canonicalRoiPath\":";
		AppendString(out, evidence->canonicalRoiPath);
		out << ",\"canonicalRoiSha256\":";
		AppendString(out, evidence->canonicalRoiSha256);
		out << "},\"sidecar\":{\"roiPath\":";
		AppendString(out, evidence->sidecarRoiPath);
		out << ",\"roiSha256\":";
		AppendString(out, evidence->sidecarRoiSha256);
		out << ",\"width\":" << evidence->sidecarRoiWidth
			<< ",\"height\":" << evidence->sidecarRoiHeight
			<< "},\"candidate\":{\"id\":";
		AppendString(out, evidence->candidateId);
		out << ",\"source\":";
		AppendString(out, evidence->candidateSource);
		out << "},\"limitations\":["
			<< "\"Supplemental sidecar ROI evidence only; canonical bundle ROI is not replaced.\","
			<< "\"No source bundle mutation, image write, GPU readback, RenderGraph copy, or replay compare is authorized by this metadata.\","
			<< "\"runtimeSummary.imageRoiAvailable remains false until a later gate authorizes canonical ROI image evidence.\""
			<< "]}";
	}

	void AppendCurveSummary(std::ostream& out, const char* name, const VfxFloatCurve& curve) {
		out << "\"" << name << "\":{\"keyCount\":" << curve.keys.size()
			<< ",\"default\":" << curve.defaultValue << "}";
	}

	void AppendCurveSummary(std::ostream& out, const char* name, const VfxColorCurve& curve) {
		out << "\"" << name << "\":{\"keyCount\":" << curve.keys.size()
			<< ",\"default\":{\"r\":" << curve.defaultValue.x
			<< ",\"g\":" << curve.defaultValue.y
			<< ",\"b\":" << curve.defaultValue.z
			<< ",\"a\":" << curve.defaultValue.w << "}}";
	}

	void AppendCurveSummary(std::ostream& out, const char* name, const VfxVector2Curve& curve) {
		out << "\"" << name << "\":{\"keyCount\":" << curve.keys.size() << ",\"default\":";
		AppendVec2(out, curve.defaultValue);
		out << "}";
	}

	void AppendModuleSummary(std::ostream& out, const VfxEmitterDesc& emitter) {
		out << "{\"flags\":" << emitter.moduleFlags
			<< ",\"curlNoise\":{\"enabled\":" << ((emitter.moduleFlags & VfxEmitterModule_CurlNoise) ? "true" : "false")
			<< ",\"strength\":" << emitter.curlNoiseStrength
			<< ",\"frequency\":" << emitter.curlNoiseFrequency << "}"
			<< ",\"vortex\":{\"enabled\":" << ((emitter.moduleFlags & VfxEmitterModule_Vortex) ? "true" : "false")
			<< ",\"strength\":" << emitter.vortexStrength
			<< ",\"radius\":" << emitter.vortexRadius << "}"
			<< ",\"orbit\":{\"enabled\":" << ((emitter.moduleFlags & VfxEmitterModule_Orbit) ? "true" : "false")
			<< ",\"strength\":" << emitter.orbitStrength << "}"
			<< ",\"dynamicMaterial\":{\"enabled\":" << ((emitter.moduleFlags & VfxEmitterModule_DynamicMaterial) ? "true" : "false")
			<< ",\"scale\":" << emitter.dynamicMaterialScale << "}}";
	}

	void AppendMaterialSummary(std::ostream& out, const VfxMaterialDesc& material) {
		out << "{\"name\":";
		AppendString(out, material.name);
		out << ",\"texturePath\":";
		AppendString(out, material.texturePath);
		out << ",\"noiseTexturePath\":";
		AppendString(out, material.noiseTexturePath);
		out << ",\"normalTexturePath\":";
		AppendString(out, material.normalTexturePath);
		out << ",\"flowTexturePath\":";
		AppendString(out, material.flowTexturePath);
		out << ",\"atlas\":{\"columns\":" << material.atlasColumns
			<< ",\"rows\":" << material.atlasRows
			<< ",\"index\":" << material.atlasIndex << "}"
			<< ",\"blendMode\":\"" << VfxBlendModeName(material.blendMode) << "\""
			<< ",\"emissive\":" << material.emissive
			<< ",\"bloomScale\":" << material.bloomScale
			<< ",\"depthFade\":" << material.depthFade
			<< ",\"softness\":" << material.softness
			<< ",\"noiseScale\":" << material.noiseScale
			<< ",\"dissolveStrength\":" << material.dissolveStrength
			<< ",\"distortionStrength\":" << material.distortionStrength
			<< ",\"uvScroll\":";
		AppendVec2(out, material.uvScroll);
		out << ",\"twoSided\":" << (material.twoSided ? "true" : "false") << "}";
	}

	void AppendRange(std::ostream& out, double minValue, double maxValue) {
		out << "{\"min\":" << minValue << ",\"max\":" << maxValue << "}";
	}

	void AppendParameter(std::ostream& out, const char* path, const char* name, const char* type, double value, double minValue, double maxValue, const char* visualEffect, const char* risk, bool& first) {
		if (!first) {
			out << ",";
		}
		first = false;
		out << "{\"name\":\"" << name << "\",\"path\":\"" << path << "\",\"type\":\"" << type
			<< "\",\"range\":";
		AppendRange(out, minValue, maxValue);
		out << ",\"default\":" << value << ",\"unit\":\"\",\"visualEffect\":";
		AppendString(out, visualEffect);
		out << ",\"risk\":\"" << risk << "\",\"related\":[]}";
	}

	void AppendEmitterParameters(std::ostream& out, size_t index, const VfxEmitterDesc& emitter, bool& first) {
		std::ostringstream path;
		path << "emitters[" << index << "].";
		const std::string base = path.str();
		AppendParameter(out, (base + "burstCount").c_str(), "burstCount", "int", emitter.burstCount, 0.0, 512.0, "Particle density for burst effects.", "medium", first);
		AppendParameter(out, (base + "spawnRate").c_str(), "spawnRate", "float", emitter.spawnRate, 0.0, 512.0, "Continuous particle density.", "medium", first);
		AppendParameter(out, (base + "duration").c_str(), "duration", "float", emitter.duration, 0.0, 10.0, "Emitter active time.", "low", first);
		AppendParameter(out, (base + "lifetimeMax").c_str(), "lifetimeMax", "float", emitter.lifetimeMax, 0.01, 10.0, "Trail thickness and lingering visual weight.", "medium", first);
		AppendParameter(out, (base + "velocityMax").c_str(), "velocityMax", "float", emitter.velocityMax, 0.0, 100.0, "Particle reach and energy.", "medium", first);
		AppendParameter(out, (base + "startSize").c_str(), "startSize", "float", emitter.startSize, 0.001, 20.0, "Initial screen coverage.", "medium", first);
		AppendParameter(out, (base + "endSize").c_str(), "endSize", "float", emitter.endSize, 0.0, 20.0, "Final screen coverage.", "medium", first);
		AppendParameter(out, (base + "material.emissive").c_str(), "emissive", "float", emitter.material.emissive, 0.0, 100.0, "HDR brightness and perceived energy.", "high", first);
		AppendParameter(out, (base + "material.bloomScale").c_str(), "bloomScale", "float", emitter.material.bloomScale, 0.0, 20.0, "Bloom contribution.", "high", first);
		AppendParameter(out, (base + "material.softness").c_str(), "softness", "float", emitter.material.softness, 0.0, 10.0, "Edge softness and smoke/glow blending.", "medium", first);
		AppendParameter(out, (base + "material.depthFade").c_str(), "depthFade", "float", emitter.material.depthFade, 0.0, 10.0, "Intersection softness near world geometry.", "medium", first);
		AppendParameter(out, (base + "material.dissolveStrength").c_str(), "dissolveStrength", "float", emitter.material.dissolveStrength, 0.0, 10.0, "Broken edge and disappearance style.", "medium", first);
		AppendParameter(out, (base + "material.distortionStrength").c_str(), "distortionStrength", "float", emitter.material.distortionStrength, 0.0, 10.0, "Heatwave or energy refraction amount.", "high", first);
	}

	bool HasDxVfxExtension(const std::string& path) {
		const std::string suffix = ".dxvfx";
		if (path.size() < suffix.size()) {
			return false;
		}
		const std::string tail = path.substr(path.size() - suffix.size());
		for (size_t i = 0; i < suffix.size(); ++i) {
			if (static_cast<char>(std::tolower(static_cast<unsigned char>(tail[i]))) != suffix[i]) {
				return false;
			}
		}
		return true;
	}
}

std::string BuildAiVfxContextSummaryJson(
	const char* sourcePath,
	const VfxSystemDesc& system,
	const VfxImportReport* importReport,
	const EffectsLiveBoundsSnapshot* liveBoundsSnapshot,
	const AiVfxProjectionContext* projectionContext,
	const AiVfxSidecarRoiEvidence* sidecarRoiEvidence) {
	std::ostringstream out;
	size_t projectedEmitterCount = 0;
	out << "{\"sourcePath\":";
	AppendString(out, sourcePath ? sourcePath : "");
	out << ",\"system\":{\"name\":";
	AppendString(out, system.name);
	out << ",\"duration\":" << system.duration
		<< ",\"emitterCount\":" << system.emitters.size()
		<< "},\"emitters\":[";
	for (size_t i = 0; i < system.emitters.size(); ++i) {
		const VfxEmitterDesc& emitter = system.emitters[i];
		if (i > 0) {
			out << ",";
		}
		out << "{\"index\":" << i << ",\"name\":";
		AppendString(out, emitter.name);
		out << ",\"shape\":\"" << VfxParticleShapeName(emitter.shape)
			<< "\",\"blendMode\":\"" << VfxBlendModeName(emitter.material.blendMode)
			<< "\",\"facingMode\":\"" << VfxFacingModeName(emitter.facingMode)
			<< "\",\"sortMode\":\"" << VfxSortModeName(emitter.sortMode)
			<< "\",\"spawn\":{\"burstCount\":" << emitter.burstCount
			<< ",\"spawnRate\":" << emitter.spawnRate
			<< ",\"duration\":" << emitter.duration
			<< ",\"lifetimeMin\":" << emitter.lifetimeMin
			<< ",\"lifetimeMax\":" << emitter.lifetimeMax << "}"
			<< ",\"motion\":{\"velocityMin\":" << emitter.velocityMin
			<< ",\"velocityMax\":" << emitter.velocityMax
			<< ",\"velocityConeDeg\":" << emitter.velocityConeDeg
			<< ",\"gravity\":" << emitter.gravity
			<< ",\"drag\":" << emitter.drag
			<< ",\"angularVelocity\":" << emitter.angularVelocity << "}"
			<< ",\"size\":{\"startSize\":" << emitter.startSize
			<< ",\"endSize\":" << emitter.endSize
			<< ",\"aspectRatio\":" << emitter.aspectRatio << "}"
			<< ",\"placement\":{\"localOffset\":";
		AppendVec3(out, emitter.localOffset);
		out << ",\"localJitter\":";
		AppendVec3(out, emitter.localJitter);
		out << "},\"material\":";
		AppendMaterialSummary(out, emitter.material);
		out << ",\"modules\":";
		AppendModuleSummary(out, emitter);
		out << ",\"curves\":{";
		AppendCurveSummary(out, "sizeOverLife", emitter.sizeOverLife);
		out << ",";
		AppendCurveSummary(out, "colorOverLife", emitter.colorOverLife);
		out << ",";
		AppendCurveSummary(out, "emissiveOverLife", emitter.emissiveOverLife);
		out << ",";
		AppendCurveSummary(out, "dissolveOverLife", emitter.dissolveOverLife);
		out << ",";
		AppendCurveSummary(out, "distortionOverLife", emitter.distortionOverLife);
		out << ",";
		AppendCurveSummary(out, "uvScrollOverLife", emitter.uvScrollOverLife);
		out << "}}";
	}
	out << "],\"parameters\":[";
	bool firstParameter = true;
	for (size_t i = 0; i < system.emitters.size(); ++i) {
		AppendEmitterParameters(out, i, system.emitters[i], firstParameter);
	}
	out << "],\"importReport\":{\"sourcePath\":";
	AppendString(out, importReport ? importReport->sourcePath : "");
	out << ",\"objectCount\":" << (importReport ? importReport->objectCount : 0)
		<< ",\"emitterCount\":" << (importReport ? importReport->emitterCount : system.emitters.size())
		<< ",\"rendererCount\":" << (importReport ? importReport->rendererCount : 0)
		<< ",\"curveCount\":" << (importReport ? importReport->curveCount : 0)
		<< ",\"materialRefCount\":" << (importReport ? importReport->materialRefCount : 0)
		<< ",\"textureRefCount\":" << (importReport ? importReport->textureRefCount : 0)
		<< ",\"jsonSidecarUsed\":" << (importReport && importReport->jsonSidecarUsed ? "true" : "false")
		<< ",\"warningCount\":" << (importReport ? importReport->warnings.size() : 0)
		<< ",\"errorCount\":" << (importReport ? importReport->errors.size() : 0)
		<< "},\"runtimeSummary\":";
	AppendLiveBoundsRuntimeSummary(out, liveBoundsSnapshot, projectionContext, &projectedEmitterCount);
	out << ",\"visualEvidence\":{\"sidecarRoi\":";
	AppendSidecarRoiEvidence(out, sidecarRoiEvidence);
	out << "}";
	out
		<< ",\"limitations\":["
		<< "\"CPU-only descriptor built from VfxSystemDesc; no final color or GPU feature buffer is included.\","
		<< "\"No directory scan is performed; file loading, when used, must be an explicit single .dxvfx request.\","
		<< "\"No draft is saved and no original asset is modified.\","
		<< "\"Live bounds, when present, are metadata-only and do not authorize ROI image output.\","
		<< "\"Parameter ranges are P1 authoring safety ranges for validation prep; they are not final engine hard limits.\""
		<< "]}";
	return out.str();
}

AiVfxContextBuildResult BuildAiVfxContextSummaryJsonFromFile(
	const char* sourcePath,
	const EffectsLiveBoundsSnapshot* liveBoundsSnapshot,
	const AiVfxProjectionContext* projectionContext,
	const AiVfxSidecarRoiEvidence* sidecarRoiEvidence) {
	AiVfxContextBuildResult result = {};
	result.sourcePath = sourcePath ? sourcePath : "";
	if (result.sourcePath.empty()) {
		result.message = "VFX context build skipped: source path is empty.";
		return result;
	}
	if (!HasDxVfxExtension(result.sourcePath)) {
		result.message = "VFX context build rejected: source path must point to a single .dxvfx file.";
		return result;
	}
	VfxSystemDesc system = {};
	VfxImportReport report = {};
	if (!LoadVfxSystemFromDxVfx(result.sourcePath.c_str(), system, &report)) {
		result.importReport = report;
		result.emitterCount = report.emitterCount;
		result.warningCount = report.warnings.size();
		result.errorCount = report.errors.size();
		result.message = report.errors.empty() ? "VFX context build failed: unable to load .dxvfx file." : report.errors.front();
		return result;
	}
	result.importReport = report;
	result.emitterCount = system.emitters.size();
	result.parameterCount = result.emitterCount * kAiVfxContextParametersPerEmitter;
	result.warningCount = report.warnings.size();
	result.errorCount = report.errors.size();
	if (liveBoundsSnapshot) {
		result.liveBoundsAvailable = liveBoundsSnapshot->available;
		result.liveBoundsEmitterCount = liveBoundsSnapshot->emitterCount;
		result.liveBoundsActiveParticles = liveBoundsSnapshot->activeParticles;
		result.liveBoundsSequence = liveBoundsSnapshot->sequence;
	}
	result.projectedBoundsAvailable = result.liveBoundsAvailable && ValidateProjectionContext(projectionContext);
	result.projectedBoundsEmitterCount = result.projectedBoundsAvailable && liveBoundsSnapshot ? liveBoundsSnapshot->emitterCount : 0;
	if (sidecarRoiEvidence) {
		result.sidecarRoiSupplementalAvailable = sidecarRoiEvidence->supplementalAvailable;
		result.sidecarRoiSemantic = sidecarRoiEvidence->semantic;
		result.sidecarRoiHeuristicFallback = sidecarRoiEvidence->heuristicFallback;
		result.sidecarRoiHashPinned = sidecarRoiEvidence->hashPinned;
		result.sidecarRoiSourceBundleMutation = sidecarRoiEvidence->sourceBundleMutation;
		result.sidecarRoiCanonicalReplacement = sidecarRoiEvidence->canonicalRoiReplacement;
		result.sidecarRoiErrorCode = sidecarRoiEvidence->errorCode;
	}
	result.contextJson = BuildAiVfxContextSummaryJson(result.sourcePath.c_str(), system, &result.importReport, liveBoundsSnapshot, projectionContext, sidecarRoiEvidence);
	const std::string projectedMarker = "\"projectedBounds\":{\"available\":true";
	size_t projectedSearchPos = 0;
	while ((projectedSearchPos = result.contextJson.find(projectedMarker, projectedSearchPos)) != std::string::npos) {
		++result.projectedBoundsProjectedEmitterCount;
		projectedSearchPos += projectedMarker.size();
	}
	result.message = "VFX context built from an explicit .dxvfx file.";
	result.ok = true;
	return result;
}
