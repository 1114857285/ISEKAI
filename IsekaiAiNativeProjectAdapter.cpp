#include "IsekaiAiNativeProjectAdapter.h"

#include "AiLevelSpatialAuthoringKernel.h"
#include "AiNativeStableProfile.h"
#include "AiNativeAssetInteraction.h"
#include "AiDataChangeQueryParser.h"
#include "AiNativeEditorProperty.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>
#include <utility>

namespace {
	constexpr const char* kWorldQueryCapability = "world.query.readonly";
	constexpr const char* kPhysicsProbeCapability = "physics.probe.readonly";
	constexpr const char* kFrameCaptureCapability = "frame.capture.readonly";
	constexpr const char* kSpatialPreviewCapability = "spatial.authoring.preview";
	constexpr const char* kSessionDraftCapability = "session.editor.draft";
	constexpr const char* kPlayerControlCapability = "player.control.session";
	constexpr const char* kDataQueryCapability = "data.provenance.readonly";
	constexpr const char* kReadCapabilityVersion = "1.0.0";
	constexpr const char* kPhysicsProbeCapabilityVersion = "1.2.0";
	constexpr const char* kFrameCaptureCapabilityVersion = "1.1.0";
	constexpr const char* kSessionDraftCapabilityVersion = "1.6.0";

	std::string EscapeJson(const std::string& value) {
		std::string escaped;
		escaped.reserve(value.size() + 16);
		for (const char c : value) {
			switch (c) {
			case '\\': escaped += "\\\\"; break;
			case '"': escaped += "\\\""; break;
			case '\n': escaped += "\\n"; break;
			case '\r': escaped += "\\r"; break;
			case '\t': escaped += "\\t"; break;
			default:
				if (static_cast<unsigned char>(c) >= 0x20) {
					escaped.push_back(c);
				}
				break;
			}
		}
		return escaped;
	}

	bool ExtractFloat(const std::string& json, const char* key, float& outValue) {
		const std::string token = std::string("\"") + key + "\"";
		const size_t keyPos = json.find(token);
		if (keyPos == std::string::npos) return false;
		const size_t colon = json.find(':', keyPos + token.size());
		if (colon == std::string::npos) return false;
		size_t begin = colon + 1;
		while (begin < json.size() && std::isspace(static_cast<unsigned char>(json[begin]))) ++begin;
		size_t end = begin;
		while (end < json.size()) {
			const char c = json[end];
			if (!(std::isdigit(static_cast<unsigned char>(c)) || c == '-' || c == '+' ||
				c == '.' || c == 'e' || c == 'E')) break;
			++end;
		}
		if (end == begin) return false;
		std::istringstream in(json.substr(begin, end - begin));
		return static_cast<bool>(in >> outValue) && std::isfinite(outValue);
	}

	bool ExtractFloat3(const std::string& json, const char* key, DirectX::XMFLOAT3& outValue) {
		const std::string token = std::string("\"") + key + "\"";
		const size_t keyPos = json.find(token);
		if (keyPos == std::string::npos) return false;
		const size_t open = json.find('[', keyPos + token.size());
		const size_t close = json.find(']', open == std::string::npos ? keyPos : open);
		if (open == std::string::npos || close == std::string::npos || close <= open) return false;
		std::string values = json.substr(open + 1, close - open - 1);
		std::replace(values.begin(), values.end(), ',', ' ');
		std::istringstream in(values);
		return static_cast<bool>(in >> outValue.x >> outValue.y >> outValue.z) &&
			std::isfinite(outValue.x) && std::isfinite(outValue.y) && std::isfinite(outValue.z);
	}

	AiNativeAdapterConsumerRequirements BuildConsumerSafety() {
		AiNativeAdapterConsumerRequirements requirements = {};
		requirements.allowProductionWrite = false;
		return requirements;
	}

	AiNativeAdapterCallResult Rejected(
		const AiNativeAdapterCall& call,
		const std::string& code,
		const std::string& message) {
		AiNativeAdapterCallResult result = {};
		result.status = AiNativeAdapterCallStatus::Rejected;
		result.requestId = call.requestId;
		result.errorCode = code;
		result.errorMessage = message;
		return result;
	}

	void AppendFloat3Json(std::ostringstream& out, const DirectX::XMFLOAT3& value) {
		out << '[' << value.x << ',' << value.y << ',' << value.z << ']';
	}

	void AppendTransformJson(std::ostringstream& out, const AiLevelSpatialTransform& transform) {
		out << "{\"position\":";
		AppendFloat3Json(out, transform.position);
		out << ",\"rotationEulerRadians\":";
		AppendFloat3Json(out, transform.rotationEulerRadians);
		out << ",\"scale\":";
		AppendFloat3Json(out, transform.scale);
		out << '}';
	}
}

AiNativeProjectAdapterDescriptor IsekaiAiNativeProjectAdapter::Describe() const {
	AiNativeProjectAdapterDescriptor descriptor = {};
	descriptor.adapterId = "isekai.runtime.project-adapter";
	descriptor.projectId = "isekai";
	descriptor.implementationVersion = "0.5.0";
	descriptor.selectedProfileId = kAiNativeMapDesignReactStableProfileId;
	descriptor.selectedProfileVersion = kAiNativeStableProfileVersion;
	descriptor.runtimeSemantics = {
		"independent_construction_host",
		"authored_game_suppressed",
		"visible_runtime_editor_construction",
		"topology_gate_before_playtest",
		"gameplay_test_worker_handoff",
		"visual_semantic_overlay_bound",
		"explicit_capture_layer",
		"explicit_evidence_purpose",
		"purpose_layer_fail_closed",
		"actual_composite_pass_disclosure",
		"one_whole_walkable_topology",
		"calibration_bounded_connections",
		"union_derived_closed_boundary",
		"boundary_ring_ordered_and_closed",
		"portal_bound_boundary_openings",
		"runtime_boundary_physics_coverage",
		"runtime_topology_before_playtest"
	};
	descriptor.capabilities = {
		{ AiNativeAssetInteraction::CapabilityId, AiNativeAssetInteraction::CapabilityVersion, AiNativeAdapterAccessClass::SessionDraft, true, true, false },
		{ kWorldQueryCapability, kReadCapabilityVersion, AiNativeAdapterAccessClass::ReadOnly, false, false, false },
		{ kPhysicsProbeCapability, kPhysicsProbeCapabilityVersion, AiNativeAdapterAccessClass::ReadOnly, false, false, false },
		{ kFrameCaptureCapability, kFrameCaptureCapabilityVersion, AiNativeAdapterAccessClass::CaptureOnly, true, false, false },
		{ kSpatialPreviewCapability, kReadCapabilityVersion, AiNativeAdapterAccessClass::ReadOnly, false, false, false },
		{ kSessionDraftCapability, kSessionDraftCapabilityVersion, AiNativeAdapterAccessClass::SessionDraft, false, true, false },
		{ kPlayerControlCapability, kReadCapabilityVersion, AiNativeAdapterAccessClass::SessionDraft, true, true, false }
	};
	const bool sessionDraftReady = static_cast<bool>(mSessionDraftHandler);
	const bool physicsReady = static_cast<bool>(mPhysicsProbeHandler);
	const bool frameReady = static_cast<bool>(mFrameCaptureHandler) && static_cast<bool>(mPollHandler) && static_cast<bool>(mCancelHandler);
	const bool playerReady = static_cast<bool>(mPlayerControlHandler) && static_cast<bool>(mPollHandler) && static_cast<bool>(mCancelHandler);
	const bool interactionReady = bool(mAssetInteractionHandler) && bool(mPollHandler) && bool(mCancelHandler);
	descriptor.methodBindings = {
		{ AiNativeAssetInteraction::CapabilityId, "configureReadable", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "configureOutcome", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "collectResource", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "completeOutcome", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "clearOutcome", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "openReadable", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "closeReadable", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ AiNativeAssetInteraction::CapabilityId, "clearInteractions", interactionReady, interactionReady, interactionReady ? "isolated_world_binding" : "interaction_or_async_binding_missing" },
		{ kWorldQueryCapability, "getLatestSnapshot", true, true, "bound_to_ai_runtime_host_snapshot" },
		{ kPhysicsProbeCapability, "raycast", physicsReady, physicsReady,
			physicsReady ? "bound_to_engine_physics_world" : "physics_probe_handler_missing" },
		{ kPhysicsProbeCapability, "capsuleSweep", physicsReady, physicsReady,
			physicsReady ? "bound_to_engine_physics_world" : "physics_probe_handler_missing" },
		{ kFrameCaptureCapability, "captureFullFrame", frameReady, frameReady,
			frameReady ? "bound_to_explicit_scene_player_developer_composite_capture" : "frame_capture_or_async_lifecycle_handler_missing" },
		{ kSpatialPreviewCapability, "fitSpanBetweenPoints", true, true, "bound_to_shared_spatial_kernel" },
		{ kSessionDraftCapability, "placeTemporaryBox", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_runtime_editor" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "applyConstructionPlan", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_runtime_editor" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "applyRoomAppearance", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_publisher_room_appearance" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "clearSessionDrafts", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_runtime_editor" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "inspectSessionDraft", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_publisher_ownership_ledger" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "undoSessionEdit", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_scoped_editor_history" : "session_draft_handler_missing" },
		{ kSessionDraftCapability, "redoSessionEdit", sessionDraftReady, sessionDraftReady,
			sessionDraftReady ? "bound_to_scoped_editor_history" : "session_draft_handler_missing" },
		{ kPlayerControlCapability, "moveTo", playerReady, playerReady,
			playerReady ? "bound_to_continuous_engine_input" : "player_control_or_async_lifecycle_handler_missing" },
		{ kPlayerControlCapability, "stop", playerReady, playerReady,
			playerReady ? "bound_to_continuous_engine_input" : "player_control_or_async_lifecycle_handler_missing" }
	};
	descriptor.productionWriteEnabledByDefault = false;
	// A separate optional write boundary. A map handler does not prove that
	// same-entity property editing is bound; require its own native callback.
	if (mEditorPropertyHandler) {
		const char* propertyVersion = AiNativeEditorProperty::LatestCapabilityVersion;
#if defined(AI_NATIVE_EDITOR_MESH_TINT_VERSION) && AI_NATIVE_EDITOR_MESH_TINT_VERSION >= 1
		if (mEditorMeshTintBound) propertyVersion = AiNativeEditorProperty::MeshTintCapabilityVersion;
#endif
		descriptor.capabilities.push_back({ AiNativeEditorProperty::CapabilityId,
			propertyVersion, AiNativeAdapterAccessClass::SessionDraft,
			false, true, false });
		descriptor.methodBindings.push_back({ AiNativeEditorProperty::CapabilityId,
			AiNativeEditorProperty::Method, true, true, "bound_to_native_owned_editor_property_writer" });
		descriptor.methodBindings.push_back({ AiNativeEditorProperty::CapabilityId,
			AiNativeEditorProperty::MaterialMethod, true, true, "bound_to_native_owned_editor_material_writer" });
#if defined(AI_NATIVE_EDITOR_MESH_TINT_VERSION) && AI_NATIVE_EDITOR_MESH_TINT_VERSION >= 1
		if (mEditorMeshTintBound) descriptor.methodBindings.push_back({ AiNativeEditorProperty::CapabilityId,
			AiNativeEditorProperty::MeshTintMethod, true, true, "bound_to_native_owned_glb_instance_tint_writer" });
#endif
	}
	// Optional v2 component: both verified read paths must be bound. This does
	// not upgrade the unrelated map profile or claim complete engine coverage.
	if (mDataQueryHandler && mDataTextEvidenceHandler) {
		descriptor.capabilities.push_back({ kDataQueryCapability, "2.0.0",
			AiNativeAdapterAccessClass::ReadOnly, false, false, false });
		descriptor.methodBindings.push_back({ kDataQueryCapability, "getChanges", true, true,
			"bound_to_engine_owned_native_data_journal" });
		descriptor.methodBindings.push_back({ kDataQueryCapability, "getTextEvidence", true, true,
			"bound_to_engine_owned_verified_text_evidence" });
	}
	return descriptor;
}

AiNativeAdapterCallResult IsekaiAiNativeProjectAdapter::Invoke(const AiNativeAdapterCall& call) {
	std::string errorCode;
	std::string errorMessage;
	if (call.capabilityId == AiNativeEditorProperty::CapabilityId) {
		if (!AiNativeValidateAdapterCall(Describe(), BuildConsumerSafety(), call,
			errorCode, errorMessage)) return Rejected(call, errorCode, errorMessage);
		if (call.requestedAccess != AiNativeAdapterAccessClass::SessionDraft)
			return Rejected(call, "editor_property_session_access_required", "Use SessionDraft access for an owned temporary Editor edit.");
		if (call.method == AiNativeEditorProperty::MaterialMethod) {
			if (call.capabilityVersion != AiNativeEditorProperty::MaterialCapabilityVersion)
				return Rejected(call, "editor_property_material_version_required", "setMaterial requires the explicit shared 1.1.0 capability.");
			AiNativeEditorProperty::MaterialRequest request;
			if (!AiNativeEditorProperty::ParseMaterial(call.payloadJson, request, errorCode))
				return Rejected(call, errorCode, "Invalid shared material input; no mutation performed.");
		}
#if defined(AI_NATIVE_EDITOR_MESH_TINT_VERSION) && AI_NATIVE_EDITOR_MESH_TINT_VERSION >= 1
		else if (call.method == AiNativeEditorProperty::MeshTintMethod) {
			if (!mEditorMeshTintBound || call.capabilityVersion != AiNativeEditorProperty::MeshTintCapabilityVersion)
				return Rejected(call, "editor_property_mesh_tint_binding_required", "setMeshTint requires the explicitly bound shared 1.2.0 method.");
			AiNativeEditorProperty::MeshTintRequest request;
			if (!AiNativeEditorProperty::ParseMeshTint(call.payloadJson, request, errorCode))
				return Rejected(call, errorCode, "Invalid shared instance tint input; no mutation performed.");
		}
#endif
		else if (call.method == AiNativeEditorProperty::Method) {
			AiNativeEditorProperty::Request request;
			if (!AiNativeEditorProperty::Parse(call.payloadJson, request, errorCode))
				return Rejected(call, errorCode, "Invalid shared Editor property input; no mutation performed.");
		} else return Rejected(call, "method_not_supported", "Use an editor.property.session method explicitly advertised by this adapter's Describe().");
		return mEditorPropertyHandler(call);
	}
	if (call.capabilityId == kDataQueryCapability) {
		// A diagnostic must remain available while unrelated map bindings are
		// incomplete. Apply the shared call/access validator, not a fake Profile.
		if (!AiNativeValidateAdapterCall(Describe(), BuildConsumerSafety(), call,
			errorCode, errorMessage)) return Rejected(call, errorCode, errorMessage);
		AiNativeAdapterCallResult result;
		result.status = AiNativeAdapterCallStatus::Completed;
		result.requestId = call.requestId;
		if (call.method == "getChanges") {
			AiDataChangeQuery query;
			if (!AiParseDataChangeQueryJson(call.payloadJson, query, errorCode))
				return Rejected(call, errorCode, "invalid native data query; use flat exact selectors");
			result.outputJson = mDataQueryHandler(query).ToJson();
		} else if (call.method == "getTextEvidence") {
			AiDataTextReadQuery query;
			if (!AiParseDataTextEvidenceReadJson(call.payloadJson, query, errorCode))
				return Rejected(call, errorCode, "invalid text evidence query; use an opaque evidenceId");
			// Completed describes query execution, not evidence availability.
			// A missing or altered body remains unavailable in the shared result.
			result.outputJson = mDataTextEvidenceHandler(query.evidenceId, query.maxBytes).ToJson();
		} else {
			return Rejected(call, "method_not_supported", "data.provenance.readonly supports getChanges and getTextEvidence");
		}
		return result;
	}
	if (!AiNativeValidateAdapterCallAgainstOfficialProfile(
		Describe(), BuildConsumerSafety(), call, errorCode, errorMessage)) {
		return Rejected(call, errorCode, errorMessage);
	}

	if (call.capabilityId == kWorldQueryCapability) {
		if (call.method != "getLatestSnapshot") {
			return Rejected(call, "method_not_supported", "world.query.readonly supports getLatestSnapshot");
		}
		if (!mHasWorldSnapshot) {
			return Rejected(call, "world_snapshot_not_ready", "no runtime World snapshot has been published yet");
		}
		AiNativeAdapterCallResult result = {};
		result.status = AiNativeAdapterCallStatus::Completed;
		result.requestId = call.requestId;
		std::ostringstream out;
		out << std::setprecision(9)
			<< "{\"source\":\"Isekai.AiRuntimeHost.World\""
			<< ",\"frameId\":" << mLatestWorldSnapshot.frameId
			<< ",\"fixedTick\":" << mLatestWorldSnapshot.fixedTick
			<< ",\"timeSeconds\":" << mLatestWorldSnapshot.timeSeconds
			<< ",\"domain\":\"" << EscapeJson(mLatestWorldSnapshot.domain) << "\""
			<< ",\"snapshot\":" << (mLatestWorldSnapshot.summaryJson.empty() ? "{}" : mLatestWorldSnapshot.summaryJson)
			<< ",\"projectRuntimeMutated\":false,\"productionContentMutated\":false}";
		result.outputJson = out.str();
		return result;
	}

	if (call.capabilityId == kSpatialPreviewCapability) {
		if (call.method != "fitSpanBetweenPoints") {
			return Rejected(call, "method_not_supported", "spatial.authoring.preview supports fitSpanBetweenPoints");
		}
		DirectX::XMFLOAT3 start = {};
		DirectX::XMFLOAT3 end = {};
		float width = 0.0f;
		float thickness = 0.0f;
		if (!ExtractFloat3(call.payloadJson, "start", start) ||
			!ExtractFloat3(call.payloadJson, "end", end) ||
			!ExtractFloat(call.payloadJson, "width", width) ||
			!ExtractFloat(call.payloadJson, "thickness", thickness)) {
			return Rejected(call, "invalid_payload", "start/end float3 and positive width/thickness are required");
		}
		if (width <= 0.0f || thickness <= 0.0f) {
			return Rejected(call, "invalid_dimensions", "width and thickness must be positive");
		}
		AiLevelSpatialTransform source = {};
		const AiLevelSpatialOperatorProposal proposal =
			AiLevelPreviewFitSpanBetweenPoints(source, start, end, width, thickness);
		if (!proposal.valid) {
			return Rejected(call, "spatial_relation_unsatisfied", proposal.reasonCode);
		}
		AiNativeAdapterCallResult result = {};
		result.status = AiNativeAdapterCallStatus::Completed;
		result.requestId = call.requestId;
		std::ostringstream out;
		out << std::setprecision(9)
			<< "{\"operatorId\":\"" << EscapeJson(proposal.operatorId) << "\""
			<< ",\"relationKind\":\"" << EscapeJson(proposal.relationKind) << "\""
			<< ",\"relationSatisfied\":" << (proposal.relationSatisfiedAfter ? "true" : "false")
			<< ",\"derivedLength\":" << proposal.derivedLength
			<< ",\"previewTransform\":";
		AppendTransformJson(out, proposal.after);
		out << ",\"previewOnly\":true,\"projectRuntimeMutated\":false,\"productionContentMutated\":false}";
		result.outputJson = out.str();
		return result;
	}

	if (call.capabilityId == kSessionDraftCapability) {
		if (!mSessionDraftHandler) {
			return Rejected(call, "session_draft_binding_unavailable", "Isekai Runtime Editor session binding is not ready");
		}
		return mSessionDraftHandler(call);
	}
	if (call.capabilityId == kPhysicsProbeCapability) {
		if (!mPhysicsProbeHandler) {
			return Rejected(call, "physics_probe_binding_unavailable", "Isekai PhysicsWorld binding is not ready");
		}
		return mPhysicsProbeHandler(call);
	}
	if (call.capabilityId == kFrameCaptureCapability) {
		if (!mFrameCaptureHandler) {
			return Rejected(call, "frame_capture_binding_unavailable", "Isekai full-frame capture binding is not ready");
		}
		return mFrameCaptureHandler(call);
	}
	if (call.capabilityId == AiNativeAssetInteraction::CapabilityId) {
		if (!mAssetInteractionHandler) return Rejected(call, "asset_interaction_binding_unavailable", "No native asset interaction binding");
		return mAssetInteractionHandler(call);
	}
	if (call.capabilityId == kPlayerControlCapability) {
		if (!mPlayerControlHandler) {
			return Rejected(call, "player_control_binding_unavailable", "Isekai continuous player control binding is not ready");
		}
		return mPlayerControlHandler(call);
	}

	return Rejected(call, "capability_not_implemented", "Isekai adapter has no handler for the negotiated capability");
}

AiNativeAdapterCallResult IsekaiAiNativeProjectAdapter::Poll(const std::string& requestId) {
	if (mPollHandler) return mPollHandler(requestId);
	AiNativeAdapterCallResult result = {};
	result.status = AiNativeAdapterCallStatus::Rejected;
	result.requestId = requestId;
	result.errorCode = "async_lifecycle_binding_unavailable";
	result.errorMessage = "Isekai adapter Poll binding is not ready";
	return result;
}

bool IsekaiAiNativeProjectAdapter::Cancel(const std::string& requestId, std::string& outError) {
	if (mCancelHandler) return mCancelHandler(requestId, outError);
	outError = "Isekai adapter Cancel binding is not ready";
	return false;
}

void IsekaiAiNativeProjectAdapter::UpdateWorldSnapshot(const AiRuntimeSnapshot& snapshot) {
	if (snapshot.domain == "World") {
		mLatestWorldSnapshot = snapshot;
		mHasWorldSnapshot = true;
	}
}

void IsekaiAiNativeProjectAdapter::ResetRuntimeState() {
	mLatestWorldSnapshot = {};
	mHasWorldSnapshot = false;
	mEditorPropertyHandler = {};
	mEditorMeshTintBound = false;
	mDataQueryHandler = {};
	mDataTextEvidenceHandler = {};
}

void IsekaiAiNativeProjectAdapter::BindSessionDraftHandler(IsekaiAiNativeCapabilityHandler handler) {
	mSessionDraftHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindEditorPropertyHandler(IsekaiAiNativeCapabilityHandler handler, bool meshTintBound) {
	mEditorPropertyHandler = std::move(handler);
	mEditorMeshTintBound = mEditorPropertyHandler && meshTintBound;
}

void IsekaiAiNativeProjectAdapter::BindPhysicsProbeHandler(IsekaiAiNativeCapabilityHandler handler) {
	mPhysicsProbeHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindFrameCaptureHandler(IsekaiAiNativeCapabilityHandler handler) {
	mFrameCaptureHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindPlayerControlHandler(IsekaiAiNativeCapabilityHandler handler) {
	mPlayerControlHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindAssetInteractionHandler(IsekaiAiNativeCapabilityHandler handler) {
	mAssetInteractionHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindDataQueryHandler(
	std::function<AiDataChangeQueryResult(const AiDataChangeQuery&)> handler) {
	mDataQueryHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindDataTextEvidenceHandler(
	std::function<AiDataTextReadResult(const std::string&, size_t)> handler) {
	mDataTextEvidenceHandler = std::move(handler);
}

void IsekaiAiNativeProjectAdapter::BindAsyncLifecycleHandlers(
	IsekaiAiNativePollHandler pollHandler,
	IsekaiAiNativeCancelHandler cancelHandler) {
	mPollHandler = std::move(pollHandler);
	mCancelHandler = std::move(cancelHandler);
}

std::string IsekaiAiNativeSerializeDescriptorJson(const AiNativeProjectAdapterDescriptor& descriptor) {
	std::ostringstream out;
	out << "{\"contractId\":\"" << EscapeJson(descriptor.contractId) << "\""
		<< ",\"contractVersion\":\"" << EscapeJson(descriptor.contractVersion) << "\""
		<< ",\"adapterId\":\"" << EscapeJson(descriptor.adapterId) << "\""
		<< ",\"projectId\":\"" << EscapeJson(descriptor.projectId) << "\""
		<< ",\"implementationVersion\":\"" << EscapeJson(descriptor.implementationVersion) << "\""
		<< ",\"selectedProfileId\":\"" << EscapeJson(descriptor.selectedProfileId) << "\""
		<< ",\"selectedProfileVersion\":\"" << EscapeJson(descriptor.selectedProfileVersion) << "\""
		<< ",\"runtimeSemantics\":[";
	for (size_t i = 0; i < descriptor.runtimeSemantics.size(); ++i) {
		if (i > 0) out << ',';
		out << '\"' << EscapeJson(descriptor.runtimeSemantics[i]) << '\"';
	}
	out << "]"
		<< ",\"productionWriteEnabledByDefault\":" << (descriptor.productionWriteEnabledByDefault ? "true" : "false")
		<< ",\"capabilities\":[";
	for (size_t i = 0; i < descriptor.capabilities.size(); ++i) {
		if (i > 0) out << ',';
		const auto& capability = descriptor.capabilities[i];
		out << "{\"capabilityId\":\"" << EscapeJson(capability.capabilityId) << "\""
			<< ",\"version\":\"" << EscapeJson(capability.version) << "\""
			<< ",\"maximumAccess\":\"" << AiNativeAdapterAccessClassName(capability.maximumAccess) << "\""
			<< ",\"asynchronous\":" << (capability.asynchronous ? "true" : "false")
			<< ",\"sessionRequired\":" << (capability.sessionRequired ? "true" : "false")
			<< ",\"productionWritePossible\":" << (capability.productionWritePossible ? "true" : "false") << '}';
	}
	out << "],\"methodBindings\":[";
	for (size_t i = 0; i < descriptor.methodBindings.size(); ++i) {
		if (i > 0) out << ',';
		const auto& binding = descriptor.methodBindings[i];
		out << "{\"capabilityId\":\"" << EscapeJson(binding.capabilityId) << "\""
			<< ",\"method\":\"" << EscapeJson(binding.method) << "\""
			<< ",\"bound\":" << (binding.bound ? "true" : "false")
			<< ",\"ready\":" << (binding.ready ? "true" : "false")
			<< ",\"detailCode\":\"" << EscapeJson(binding.detailCode) << "\"}";
	}
	const AiNativeStableProfileReport profileReport =
		AiNativeEvaluateOfficialStableProfile(descriptor);
	out << "],\"stableProfile\":"
		<< AiNativeSerializeStableProfileReportJson(profileReport)
		<< '}';
	return out.str();
}

std::string IsekaiAiNativeSerializeCallResultJson(const AiNativeAdapterCallResult& result) {
	std::ostringstream out;
	out << "{\"status\":\"" << AiNativeAdapterCallStatusName(result.status) << "\""
		<< ",\"requestId\":\"" << EscapeJson(result.requestId) << "\""
		<< ",\"outputJson\":" << (result.outputJson.empty() ? "{}" : result.outputJson)
		<< ",\"artifacts\":[";
	for (size_t i = 0; i < result.artifacts.size(); ++i) {
		if (i > 0) out << ',';
		const auto& artifact = result.artifacts[i];
		out << "{\"artifactId\":\"" << EscapeJson(artifact.artifactId) << "\""
			<< ",\"resourceKind\":\"" << EscapeJson(artifact.resourceKind) << "\""
			<< ",\"mediaType\":\"" << EscapeJson(artifact.mediaType) << "\""
			<< ",\"path\":\"" << EscapeJson(artifact.path) << "\""
			<< ",\"sha256\":\"" << EscapeJson(artifact.sha256) << "\"}";
	}
	out << "]"
		<< ",\"errorCode\":\"" << EscapeJson(result.errorCode) << "\""
		<< ",\"errorMessage\":\"" << EscapeJson(result.errorMessage) << "\""
		<< ",\"projectRuntimeMutated\":" << (result.projectRuntimeMutated ? "true" : "false")
		<< ",\"productionContentMutated\":" << (result.productionContentMutated ? "true" : "false") << '}';
	return out.str();
}
