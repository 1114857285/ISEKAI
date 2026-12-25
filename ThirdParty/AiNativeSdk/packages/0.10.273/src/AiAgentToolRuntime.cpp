#include "AiAgentToolRuntime.h"

#include "AiLdi6ExecutionIdentityVerifier.h"

#include <Windows.h>
#include <algorithm>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace {
	bool Contains(const std::vector<std::string>& values, const std::string& value) {
		return std::find(values.begin(), values.end(), value) != values.end();
	}

	bool IsTerminal(AiAgentToolStatus status) {
		return status == AiAgentToolStatus::Completed || status == AiAgentToolStatus::Failed ||
			status == AiAgentToolStatus::SafetyBlocked || status == AiAgentToolStatus::Cancelled;
	}

	std::string PathToUtf8(const std::filesystem::path& path) {
		const std::wstring wide = path.generic_wstring();
		if (wide.empty()) return {};
		const int required = WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
		if (required <= 0) return {};
		std::string value(static_cast<size_t>(required), '\0');
		WideCharToMultiByte(CP_UTF8, 0, wide.c_str(), static_cast<int>(wide.size()), value.data(), required, nullptr, nullptr);
		return value;
	}

	std::filesystem::path IoPath(
		const std::filesystem::path& source) {
#if defined(_WIN32)
		std::error_code error;
		std::filesystem::path path = source.is_absolute()
			? source
			: std::filesystem::absolute(source, error);
		if (error) path = source;
		path = path.lexically_normal();
		std::wstring wide = path.wstring();
		if (wide.rfind(L"\\\\?\\", 0) == 0) return path;
		if (wide.rfind(L"\\\\", 0) == 0) {
			return std::filesystem::path(
				L"\\\\?\\UNC\\" + wide.substr(2));
		}
		if (path.is_absolute()) {
			return std::filesystem::path(L"\\\\?\\" + wide);
		}
		return path;
#else
		return source;
#endif
	}

	bool WriteBytes(const std::filesystem::path& path, const std::string& bytes, std::string& outError) {
		const std::filesystem::path ioPath = IoPath(path);
		std::error_code error;
		std::filesystem::create_directories(ioPath.parent_path(), error);
		if (error) {
			outError = "artifact_directory_create_failed";
			return false;
		}
		std::ofstream out(ioPath, std::ios::binary | std::ios::trunc);
		if (!out) {
			outError = "artifact_file_open_failed";
			return false;
		}
		out.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
		out.flush();
		if (!out.good()) {
			outError = "artifact_file_write_failed";
			return false;
		}
		return true;
	}

	bool ReadBytes(const std::filesystem::path& path, std::string& outBytes, std::string& outError) {
		std::ifstream in(IoPath(path), std::ios::binary);
		if (!in) {
			outError = "artifact_source_open_failed";
			return false;
		}
		std::ostringstream bytes;
		bytes << in.rdbuf();
		if (!in.good() && !in.eof()) {
			outError = "artifact_source_read_failed";
			return false;
		}
		outBytes = bytes.str();
		return true;
	}

	AiAgentToolHandlerResult ErrorResult(
		AiAgentToolStatus status,
		const char* domain,
		const char* code,
		const std::string& message,
		const char* retry) {
		AiAgentToolHandlerResult result;
		result.status = status;
		result.resultAvailable = false;
		result.errorDomain = domain ? domain : "Gateway";
		result.errorCode = code ? code : "agent_tool_error";
		result.errorMessage = message;
		result.retryDisposition = retry ? retry : "never";
		return result;
	}

	AiAgentToolDescriptor Tool(
		const char* id,
		const char* purpose,
		const char* accessClass,
		std::vector<std::string> profiles,
		const char* sessionRequirement,
		const char* transactionBehavior,
		bool longRunning,
		std::vector<std::string> artifactKinds,
		const char* safetyBoundary,
		const char* handlerBinding) {
		AiAgentToolDescriptor descriptor;
		descriptor.toolId = id;
		descriptor.version = "0.1";
		const std::string prefix = descriptor.toolId.substr(0, descriptor.toolId.find('.'));
		descriptor.domain =
			prefix == "vfx" ? "VFX" :
			prefix == "render" ? "Render" :
			prefix == "level" ? "Level" :
			prefix == "data" ? "Data" :
			"System";
		descriptor.purpose = purpose;
		descriptor.inputSchemaRef = "schema://ai.native/" + descriptor.toolId + ".input/0.1";
		descriptor.outputSchemaRef = "schema://ai.native/" + descriptor.toolId + ".output/0.1";
		descriptor.inputSchemaJson = "{\"type\":\"object\",\"additionalProperties\":true}";
		if (descriptor.toolId == "system.tools.list" ||
			descriptor.toolId == "level.save_editor_construction_draft" ||
			descriptor.toolId == "level.close_editor_construction_session") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "system.tools.describe") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{\"targetToolId\":{\"type\":\"string\",\"minLength\":1}},"
				"\"required\":[\"targetToolId\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "data.get_changes") {
			// queryJson keeps native requestId/correlationId selectors distinct from
			// the outer Agent audit envelope. Native byte limits remain authoritative.
			descriptor.outputSchemaRef = "schema://ai.native/data_changes.v2";
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{\"queryJson\":{\"type\":\"string\","
				"\"maxLength\":4096,\"contentMediaType\":\"application/json\",\"x-maxUtf8Bytes\":4096,"
				"\"description\":\"Serialized exact native Data.getChanges query; selectors match exactly. UTF-8 byte limits, duplicate keys and integer validity are enforced by the shared native parser.\","
				"\"contentSchema\":{\"type\":\"object\",\"properties\":{"
				"\"epoch\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":18446744073709551615},"
				"\"afterSequence\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":18446744073709551615},"
				"\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":128,\"default\":32},"
				"\"sessionId\":{\"type\":\"integer\",\"minimum\":0,\"maximum\":18446744073709551615},"
				"\"provider\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"domain\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"objectId\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"field\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"stage\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"requestId\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"correlationId\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128},"
				"\"operationId\":{\"type\":\"string\",\"maxLength\":128,\"x-maxUtf8Bytes\":128}},"
				"\"additionalProperties\":false}}},\"required\":[\"queryJson\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "data.get_text_evidence") {
			descriptor.outputSchemaRef = "schema://ai.native/text_evidence_read.v1";
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{\"queryJson\":{\"type\":\"string\","
				"\"maxLength\":4096,\"contentMediaType\":\"application/json\",\"x-maxUtf8Bytes\":4096,"
				"\"contentSchema\":{\"type\":\"object\",\"properties\":{"
				"\"evidenceId\":{\"type\":\"string\",\"minLength\":1,\"maxLength\":128,\"pattern\":\"^[A-Za-z0-9_-]+$\"},"
				"\"maxBytes\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":262144,\"default\":262144}},"
				"\"required\":[\"evidenceId\"],\"additionalProperties\":false}}},"
				"\"required\":[\"queryJson\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.open_editor_construction_session") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"cameraPosition\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"lookAt\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"profile\":{\"type\":\"string\"}},\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.set_editor_construction_camera") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"cameraPosition\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"lookAt\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"profile\":{\"type\":\"string\"}},"
				"\"required\":[\"cameraPosition\",\"lookAt\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.place_editor_construction_primitive") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"selector\":{\"type\":\"string\",\"minLength\":1},"
				"\"profile\":{\"type\":\"string\",\"minLength\":1},"
				"\"visualCategory\":{\"type\":\"string\",\"minLength\":1},"
				"\"action\":{\"type\":\"string\",\"minLength\":1},"
				"\"scale\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"color\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":4,\"maxItems\":4},"
				"\"position\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"relationStartSelector\":{\"type\":\"string\"},"
				"\"relationEndSelector\":{\"type\":\"string\"},"
				"\"relationAvoidSelector\":{\"type\":\"string\"},"
				"\"approachSupportSelector\":{\"type\":\"string\"},"
				"\"deltaPosition\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"moveAxis\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
				"\"viewerNormalizedOffsetXZ\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
				"\"radius\":{\"type\":\"number\"},\"stopDistance\":{\"type\":\"number\"},"
				"\"operatorWidth\":{\"type\":\"number\"},\"operatorThickness\":{\"type\":\"number\"},"
				"\"maximumSlopeDegrees\":{\"type\":\"number\"},"
				"\"allowMutation\":{\"const\":true}},"
				"\"required\":[\"selector\",\"profile\",\"action\",\"scale\",\"allowMutation\"],"
				"\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.place_editor_construction_assembly") {
			descriptor.inputSchemaJson = "{\"type\":\"object\",\"properties\":{" "\"selector\":{\"type\":\"string\",\"minLength\":1},"
				"\"relationStartSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"relationStartSocketId\":{\"enum\":[\"shared_volume.activity_cluster.primary\",\"shared_volume.focal_anchor.primary\",\"shared_volume.service_cluster.primary\",\"shared_volume.dwell_cluster.primary\"]},"
				"\"assemblySocketId\":{\"const\":\"support_footprint.center\"},"
				"\"purposeContractId\":{\"type\":\"string\",\"minLength\":1},"
				"\"purposeId\":{\"enum\":[\"choice_deliberation_support\",\"maintenance_work_support\",\"choice_information_anchor\",\"route_state_orientation\",\"service_interaction_support\",\"boundary_display_support\",\"dwell_support\"]},"
				"\"facingPolicy\":{\"enum\":[\"face_primary_approach\",\"face_primary_approach_with_coverage\"]},"
				"\"assemblyFacingSocketId\":{\"enum\":[\"interaction_front\",\"facing_axis\"]},"
				"\"facingReferenceSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"expectedClearanceProfileId\":{\"const\":\"player_capsule_plus_camera_player_relative.v0.1\"},"
				"\"dwellZoneKind\":{\"enum\":[\"decision_dwell\",\"reconvergence_dwell\"]},"
				"\"dwellClearanceClass\":{\"enum\":[\"two_route_comparison_player_relative\",\"route_reorientation_player_relative\"]},"
				"\"interactionSidePolicy\":{\"const\":\"approach_side\"},"
				"\"interactionClearanceClass\":{\"const\":\"interaction_standoff_player_relative\"},"
				"\"reservedFlowIds\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"minLength\":1},\"minItems\":2,\"maxItems\":4,\"uniqueItems\":true},"
				"\"reservedFlowFromSelectors\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"minLength\":1},\"minItems\":2,\"maxItems\":4},"
				"\"reservedFlowToSelectors\":{\"type\":\"array\",\"items\":{\"type\":\"string\",\"minLength\":1},\"minItems\":2,\"maxItems\":4},"
				"\"seed\":{\"type\":\"integer\",\"minimum\":0},"
				"\"themeId\":{\"type\":\"string\",\"minLength\":1},"
				"\"moduleId\":{\"type\":\"string\",\"minLength\":1},"
				"\"expectedAssemblyAssetId\":{\"type\":\"string\",\"minLength\":1},"
				"\"expectedMaterialResolutionSignatureSha256\":{\"type\":\"string\",\"pattern\":\"^[0-9a-f]{64}$\"},"
				"\"compoundCatalogId\":{\"const\":\"ai.native.environment_realization.core_assemblies.v0.1\"},"
				"\"expectedCompoundCatalogSha256\":{\"const\":\"5acd785ad0ff736c5261b8511d024b14b9bf7e42edd3a0c7be04ddd39fccec7f\"},"
				"\"themeCatalogId\":{\"const\":\"ai.native.environment_realization.orthogonal_theme_kits.v0.1\"},"
				"\"expectedThemeCatalogSha256\":{\"const\":\"1464edf35a2e1e59422d51712d96d6b64f1d84afe3c2c62aa63cc3cb89031b10\"},"
				"\"profile\":{\"type\":\"string\"},"
				"\"diagnosticFailAfterPartCount\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":31},"
				"\"allowMutation\":{\"const\":true}},"
				"\"required\":[\"selector\",\"relationStartSelector\",\"relationStartSocketId\",\"assemblySocketId\","
				"\"purposeContractId\",\"purposeId\",\"facingPolicy\",\"assemblyFacingSocketId\",\"facingReferenceSelector\","
				"\"expectedClearanceProfileId\",\"dwellZoneKind\",\"dwellClearanceClass\",\"interactionSidePolicy\","
				"\"interactionClearanceClass\",\"reservedFlowIds\",\"reservedFlowFromSelectors\",\"reservedFlowToSelectors\","
				"\"seed\",\"themeId\",\"moduleId\",\"expectedAssemblyAssetId\","
				"\"expectedMaterialResolutionSignatureSha256\",\"compoundCatalogId\",\"expectedCompoundCatalogSha256\","
				"\"themeCatalogId\",\"expectedThemeCatalogSha256\",\"allowMutation\"],"
				"\"dependentRequired\":{\"diagnosticFailAfterPartCount\":[\"profile\"]},"
				"\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.sample_editor_construction_neighborhood") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{\"selector\":{\"type\":\"string\",\"minLength\":1},"
				"\"radius\":{\"type\":\"number\",\"exclusiveMinimum\":0}},"
				"\"required\":[\"selector\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.validate_editor_construction_geometry") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"action\":{\"type\":\"string\",\"enum\":[\"connected\",\"supported\",\"same_height\","
				"\"horizontal\",\"vertical\",\"parallel\",\"perpendicular\",\"bounded_overhang\",\"clearance\"]},"
				"\"selector\":{\"type\":\"string\",\"minLength\":1},"
				"\"relationStartSelector\":{\"type\":\"string\"},"
				"\"radius\":{\"type\":\"number\",\"exclusiveMinimum\":0}},"
				"\"required\":[\"action\",\"selector\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.editor_construction_history") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"action\":{\"type\":\"string\",\"enum\":[\"delete\",\"undo\",\"redo\"]},"
				"\"selector\":{\"type\":\"string\"},\"allowMutation\":{\"const\":true}},"
				"\"required\":[\"action\",\"allowMutation\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.capture_semantic_beat") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"beatId\":{\"type\":\"string\",\"minLength\":1},"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1},"
				"\"captureWidth\":{\"type\":\"integer\",\"minimum\":160,\"maximum\":1920},"
				"\"captureHeight\":{\"type\":\"integer\",\"minimum\":90,\"maximum\":1080},"
				"\"captureLayer\":{\"type\":\"string\",\"enum\":[\"scene_color\",\"player_presentation\",\"developer_composite\"]},"
				"\"evidencePurpose\":{\"type\":\"string\",\"enum\":[\"world_geometry\",\"visual_attribution\",\"clean_scene_review\",\"player_experience\",\"ui_occlusion\",\"interaction_feedback\",\"developer_workflow\",\"debug_overlay\"]},"
				"\"cameraPosition\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"lookAt\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3},"
				"\"viewDirection\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":3,\"maxItems\":3}},"
				"\"required\":[\"beatId\",\"trialId\",\"captureLayer\",\"evidencePurpose\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.preflight_player_view_mechanism_effect") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"selector\":{\"type\":\"string\",\"minLength\":1},"
				"\"mechanismId\":{\"type\":\"string\",\"minLength\":1},"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1},"
				"\"minimumFullFramePixelCoverage\":{\"type\":\"number\",\"minimum\":0.00001,\"maximum\":0.02},"
				"\"minimumProjectedAreaRatio\":{\"type\":\"number\",\"minimum\":0.00001,\"maximum\":0.02}},"
				"\"required\":[\"selector\",\"mechanismId\",\"trialId\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId ==
			"level.predict_decision_zone_operator_applicability" ||
			descriptor.toolId ==
			"level.preflight_decision_zone_composed_mechanism") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1},"
				"\"decisionSupportSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"approachSupportSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"negativeEntrySelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"negativeContinuationSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"positiveEntrySelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"positiveContinuationSelector\":{\"type\":\"string\",\"minLength\":1},"
				"\"negativeContinuationLocalAxisXZ\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
				"\"positiveContinuationLocalAxisXZ\":{\"type\":\"array\",\"items\":{\"type\":\"number\"},\"minItems\":2,\"maxItems\":2},"
				"\"branchYawDegrees\":{\"type\":\"number\",\"minimum\":5,\"maximum\":35},"
				"\"decisionOverlap\":{\"type\":\"number\",\"minimum\":0.25,\"maximum\":2},"
				"\"pairGap\":{\"type\":\"number\",\"minimum\":0,\"maximum\":24},"
				"\"edgeInset\":{\"type\":\"number\",\"minimum\":0,\"maximum\":4},"
				"\"maximumNaturalComparisonMovementMeters\":{\"type\":\"number\",\"minimum\":0,\"maximum\":8},"
				"\"maximumNaturalComparisonYawDegrees\":{\"type\":\"number\",\"minimum\":10,\"maximum\":180}},"
				"\"required\":[\"trialId\",\"decisionSupportSelector\",\"approachSupportSelector\","
				"\"negativeEntrySelector\",\"negativeContinuationSelector\",\"positiveEntrySelector\","
				"\"positiveContinuationSelector\",\"negativeContinuationLocalAxisXZ\","
				"\"positiveContinuationLocalAxisXZ\",\"branchYawDegrees\",\"decisionOverlap\","
				"\"pairGap\",\"maximumNaturalComparisonMovementMeters\","
				"\"maximumNaturalComparisonYawDegrees\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.open_capability_validation_session") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"fixtureId\":{\"type\":\"string\",\"minLength\":1},"
				"\"sourcePath\":{\"type\":\"string\",\"minLength\":1},"
				"\"boundDraftSha256\":{\"type\":\"string\",\"pattern\":\"^[A-Fa-f0-9]{64}$\"},"
				"\"validationReportPath\":{\"type\":\"string\",\"minLength\":1},"
				"\"validationReportSha256\":{\"type\":\"string\",\"pattern\":\"^[A-Fa-f0-9]{64}$\"},"
				"\"designIntentContractPath\":{\"type\":\"string\",\"minLength\":1},"
				"\"designIntentContractSha256\":{\"type\":\"string\",\"pattern\":\"^[A-Fa-f0-9]{64}$\"},"
				"\"routeIntentContractPath\":{\"type\":\"string\",\"minLength\":1},"
				"\"routeIntentContractSha256\":{\"type\":\"string\",\"pattern\":\"^[A-Fa-f0-9]{64}$\"}},"
				"\"required\":[\"sourcePath\",\"boundDraftSha256\",\"validationReportPath\","
				"\"validationReportSha256\",\"designIntentContractPath\",\"designIntentContractSha256\"],"
				"\"dependentRequired\":{\"routeIntentContractPath\":[\"routeIntentContractSha256\"],"
				"\"routeIntentContractSha256\":[\"routeIntentContractPath\"]},"
				"\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.begin_multi_decision_journey") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1},"
				"\"profile\":{\"type\":\"string\",\"enum\":[\"balanced\",\"efficient\",\"explorer\",\"cautious\"]},"
				"\"activeRouteId\":{\"type\":\"string\",\"minLength\":1},"
				"\"coverageAssignedFirstRouteId\":{\"type\":\"string\",\"minLength\":1},"
				"\"worldStateAssignment\":{\"type\":\"string\",\"enum\":[\"contract_active\",\"complementary_active\"]},"
				"\"threatBehaviorCondition\":{\"type\":\"string\",\"enum\":[\"threat_agnostic_control\",\"public_threat_treatment\"]},"
				"\"threatOutcomeCondition\":{\"type\":\"string\",\"enum\":[\"shadow_no_damage_control\",\"active_gameplay_damage_treatment\"]}},"
				"\"required\":[\"trialId\",\"profile\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId ==
				"level.stage_consequence_aware_choice_trial" ||
			descriptor.toolId ==
				"level.stage_route_utility_outcome_trial") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"action\":{\"type\":\"string\",\"enum\":[\"begin_exposure\",\"enter_decision\"]},"
				"\"profile\":{\"type\":\"string\",\"enum\":[\"uninformed_control\",\"informed_treatment\"]},"
				"\"policyProfile\":{\"type\":\"string\",\"enum\":[\"balanced\",\"efficient\",\"explorer\",\"cautious\"]},"
				"\"activeRouteId\":{\"type\":\"string\",\"minLength\":1},"
				"\"worldStateAssignment\":{\"type\":\"string\",\"enum\":[\"contract_active\",\"complementary_active\"]}},"
				"\"required\":[\"action\",\"profile\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId ==
				"level.begin_route_payoff_continuation" ||
			descriptor.toolId ==
				"level.evaluate_route_payoff_trial") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1}},"
				"\"required\":[\"trialId\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId ==
			"level.compare_route_payoff_trials") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"baselineTrialId\":{\"type\":\"string\",\"minLength\":1},"
				"\"patchedTrialId\":{\"type\":\"string\",\"minLength\":1}},"
				"\"required\":[\"baselineTrialId\",\"patchedTrialId\"],"
				"\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.step_limited_information_playtest") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"durationSeconds\":{\"type\":\"number\",\"minimum\":0.15,\"maximum\":1.5},"
				"\"sprint\":{\"type\":\"boolean\"}},"
				"\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.evaluate_multi_decision_journey" ||
			descriptor.toolId == "level.evaluate_map_quality_scorecard" ||
			descriptor.toolId == "level.critique_multi_decision_journey_experience" ||
			descriptor.toolId == "level.evaluate_route_boundary_exposure" ||
			descriptor.toolId ==
				"level.evaluate_threat_relative_route_shelter" ||
			descriptor.toolId == "level.evaluate_route_choice_affordance" ||
			descriptor.toolId ==
				"level.evaluate_decision_zone_experience_contrast" ||
			descriptor.toolId ==
				"level.inspect_decision_zone_view_corridors") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"trialId\":{\"type\":\"string\",\"minLength\":1}},"
				"\"required\":[\"trialId\"],\"additionalProperties\":false}";
		}
		else if (descriptor.toolId == "level.close_session") {
			descriptor.inputSchemaJson =
				"{\"type\":\"object\",\"properties\":{"
				"\"restoreRootBaseline\":{\"const\":true},"
				"\"requireZeroResidue\":{\"const\":true}},"
				"\"additionalProperties\":false}";
		}
		descriptor.accessClass = accessClass;
		descriptor.supportedExecutionProfiles = std::move(profiles);
		descriptor.sessionRequirement = sessionRequirement;
		descriptor.transactionBehavior = transactionBehavior;
		descriptor.longRunning = longRunning;
		descriptor.artifactKinds = std::move(artifactKinds);
		descriptor.safetyBoundary = safetyBoundary;
		descriptor.handlerBinding = handlerBinding;
		return descriptor;
	}
}

const char* AiAgentToolStatusName(AiAgentToolStatus status) {
	switch (status) {
	case AiAgentToolStatus::Accepted: return "Accepted";
	case AiAgentToolStatus::Running: return "Running";
	case AiAgentToolStatus::Completed: return "Completed";
	case AiAgentToolStatus::SafetyBlocked: return "SafetyBlocked";
	case AiAgentToolStatus::Cancelled: return "Cancelled";
	case AiAgentToolStatus::Failed:
	default: return "Failed";
	}
}

std::string AiAgentToolEscapeJson(const std::string& value) {
	std::string escaped;
	escaped.reserve(value.size() + 16);
	for (const unsigned char c : value) {
		switch (c) {
		case '\\': escaped += "\\\\"; break;
		case '"': escaped += "\\\""; break;
		case '\n': escaped += "\\n"; break;
		case '\r': escaped += "\\r"; break;
		case '\t': escaped += "\\t"; break;
		default:
			if (c < 0x20) {
				std::ostringstream encoded;
				encoded << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c);
				escaped += encoded.str();
			}
			else escaped.push_back(static_cast<char>(c));
			break;
		}
	}
	return escaped;
}

AiAgentToolRegistry::AiAgentToolRegistry() {
	const std::vector<std::string> both = { "InteractiveResident", "FormalCleanValidation" };
	const std::vector<std::string> residentOnly = { "InteractiveResident" };
	mTools = {
		Tool("system.tools.list", "List Registry tool descriptors in compact form.", "read", both, "none", "none", false, {}, "Registry metadata only.", "registry.list_tools"),
		Tool("system.tools.describe", "Return one Registry descriptor and its schema references.", "read", both, "none", "none", false, {}, "Registry metadata only.", "registry.describe_tool"),
		Tool("data.get_changes", "Read bounded native value-change evidence from the shared AiRuntimeHost journal, with exact selectors and explicit coverage/history loss.", "read", both, "none", "none", false, {}, "Read-only current-process memory. No world, settings, file or Production mutation. Only registered write boundaries are covered; unrecorded history and previous-write links are not causality proof.", "data.get_changes"),
		Tool("data.get_text_evidence", "Read a referenced complete original text body after bounded native length and SHA-256 verification.", "read", both, "none", "none", false, {}, "Read-only session-owned evidence. An opaque reference is not the body; missing, expired or altered evidence remains unavailable. No caller filesystem paths or Production mutation.", "data.get_text_evidence"),
		Tool("system.open_session", "Open one domain-neutral, non-production resident tool session without spawning a Level fixture.", "read", both, "must_not_exist", "none", false, { "baseline" }, "Opens a protocol-neutral session for Render/VFX tools only; no world, terrain, asset, or production mutation.", "system.open_session"),
		Tool("system.close_session", "Close one domain-neutral resident session, release session-owned ephemeral artifacts, and verify zero residue.", "draftMutation", both, "required", "none", false, { "validation" }, "Only session-owned draft/effect state may be cleaned; persisted evidence survives and production content is untouched.", "system.close_session"),
		Tool("level.open_session", "Open one non-production fixture session and capture root and working baselines.", "draftMutation", both, "must_not_exist", "none", true, { "baseline" }, "Session-owned spawn and terrain isolation only; no production persistence.", "level.open_session"),
		Tool("level.open_editor_construction_session", "Open one visible terrain-isolated Runtime Editor construction session and preserve the current Editor world for close-time restoration.", "draftMutation", residentOnly, "must_not_exist", "none", false, { "baseline" }, "InteractiveResident only. Uses the real in-game Editor, clears only the session view, disables terrain, and never writes Res/Levels or Production.", "level.open_editor_construction_session"),
		Tool("level.set_editor_construction_camera", "Move the visible read-only construction monitor to one explicit evidence pose without changing scene content.", "debugMutation", residentOnly, "required", "none", false, {}, "Camera-only session state. No world mutation, no hidden window, no human input injection, and close restores the root camera baseline.", "level.set_editor_construction_camera"),
		Tool("level.place_editor_construction_primitive", "Place one visible Editor primitive from a seed or deterministic relationship operator and select its subject plus anchors.", "draftMutation", residentOnly, "required", "creates", false, { "construction_step" }, "One real Editor undo snapshot per placement. Only the first seed accepts a world position; later objects use contained or bounded-overhang surface placement, paired or diverging route-entry placement, extension, span, or ramp relations. No production save.", "level.place_editor_construction_primitive"),
		Tool("level.place_editor_construction_assembly", "Resolve one project-owned theme module and atomically place its compound primitive asset on a session support surface.", "draftMutation", residentOnly, "required", "creates", false, { "construction_assembly" }, "Fixed project catalog IDs and SHA-256 pins only. Theme/module resolution controls asset and palette. Caller paths, materials, final world transforms, gameplay colliders, and production save are forbidden. All parts share one Editor undo snapshot and fail atomically.", "level.place_editor_construction_assembly"),
		Tool("level.sample_editor_construction_neighborhood", "Sample engine-native geometry around one placed construction primitive.", "capture", residentOnly, "required", "none", false, { "construction_neighborhood" }, "Read-only session object/AABB/support context centered on the selected Editor primitive; it is geometry evidence, not gameplay or visual-quality proof.", "level.sample_editor_construction_neighborhood"),
		Tool("level.validate_editor_construction_geometry", "Validate one basic construction relation using current engine-owned transforms.", "read", residentOnly, "required", "tests", false, { "construction_geometry_validation" }, "Checks bounded geometry relations such as connected, supported, same height, horizontal, vertical, parallel, or perpendicular. It does not replace L0/L1 or human review.", "level.validate_editor_construction_geometry"),
		Tool("level.editor_construction_history", "Execute visible Editor delete, undo, or redo and rebuild semantic selector bindings from the restored Editor document.", "draftMutation", residentOnly, "required", "tests", false, { "construction_history_event" }, "Uses the existing in-game Editor history rather than an external file rewrite. Session-only and no production save.", "level.editor_construction_history"),
		Tool("level.save_editor_construction_draft", "Serialize the current in-game Editor document as a persisted session draft artifact.", "capture", residentOnly, "required", "none", false, { "editor_construction_draft" }, "Uses the Editor document capture/serializer but writes only through the Artifact Store. It never invokes SaveLevel or writes Res/Levels.", "level.save_editor_construction_draft"),
		Tool("level.close_editor_construction_session", "Restore the pre-session Editor world, terrain settings, selection, dirty state, and history, then verify zero construction residue.", "draftMutation", residentOnly, "required", "none", false, { "validation" }, "Persisted draft/evidence survives. Runtime Editor state is restored exactly in scope and Production remains untouched.", "level.close_editor_construction_session"),
		Tool("level.open_limited_information_session", "Open one explicit hash-pinned Hero map as a non-production limited-information playtest session.", "draftMutation", residentOnly, "must_not_exist", "none", true, { "baseline", "policy_contract" }, "The Actor may select one bounded heuristic profile and consume current player/camera state, engine-native local physics perception, and currently visible semantic cues only. A Hero002 design-intent contract may be hash-pinned for evaluation context, but hidden route checkpoints and hidden target coordinates remain forbidden policy inputs.", "level.open_limited_information_session"),
		Tool("level.observe_local_navigation", "Return one engine-native local navigation observation without revealing hidden route or target coordinates.", "capture", residentOnly, "required", "none", false, { "local_navigation_observation" }, "Read-only radial Capsule Sweep, support probes, camera state, and visibility-gated semantic cues inside a limited-information Level session.", "level.observe_local_navigation"),
		Tool("level.step_limited_information_playtest", "Choose and apply one bounded local movement/camera action from the current limited-information observation.", "debugMutation", residentOnly, "required", "tests", false, { "local_navigation_observation", "playtest_decision" }, "Session-only player/camera control. No hidden checkpoint or target coordinates, no scene save, and no Production mutation.", "level.step_limited_information_playtest"),
		Tool("level.evaluate_limited_information_playtest", "Summarize bounded limited-information exploration evidence and preserve gameplay/readability unknowns.", "read", residentOnly, "required", "tests", false, { "playtest_evaluation" }, "Evidence summary only; completion of a bounded probe is not human-like play, general readability, NavMesh, or production readiness.", "level.evaluate_limited_information_playtest"),
		Tool("level.evaluate_route_usage_utility", "Evaluate route corridor entry, commitment, leakage, reconvergence, bounded usage metrics, and stateful access constraints.", "read", residentOnly, "required", "tests", false, { "route_usage_utility_evaluation" }, "Evaluator-only route checkpoints and intent contracts remain hidden from the Actor policy. Measured usage does not prove human value, route balance, key-lock gameplay, or general map quality.", "level.evaluate_route_usage_utility"),
		Tool("level.evaluate_route_boundary_exposure", "Evaluate boundary enclosure, open sectors, nearby boundaries, and overhead geometry along positions physically traversed after route commitment.", "read", residentOnly, "required", "tests", false, { "route_boundary_exposure_evaluation" }, "World-space probes are evaluator-only and never consumed by the Actor. Boundary enclosure is not threat-relative cover, overhead geometry is not gameplay shelter, and the Tool cannot prove route utility or human value.", "level.evaluate_route_boundary_exposure"),
		Tool("level.evaluate_threat_relative_route_shelter", "Measure source-relative line-of-fire occlusion at body heights along positions physically traversed after route commitment.", "read", residentOnly, "required", "tests", false, { "threat_relative_route_shelter_evaluation" }, "The public source and route hypotheses are hash-bound evaluator context and never enter Actor policy. Session-owned occlusion is a spatial relationship, not simulated damage, gameplay safety, human-perceived shelter, or route-utility proof.", "level.evaluate_threat_relative_route_shelter"),
		Tool("level.evaluate_threat_informed_route_choice", "Evaluate whether a public, visibly observed threat source changed the first route-entry choice through local supported-trajectory line-of-fire prediction.", "read", residentOnly, "required", "tests", false, { "threat_informed_route_choice_evaluation" }, "The Actor may consume only the visibly observed source and its own visible route-entry memories. Route ids, hidden object transforms, evaluator shelter results, damage, and safety outcomes remain unavailable; control/treatment comparison is required for bounded behavioral attribution.", "level.evaluate_threat_informed_route_choice"),
		Tool("level.evaluate_threat_exposure_outcome", "Evaluate first-committed-route line-of-fire samples and the resulting session-only gameplay-combat HP consequence.", "read", residentOnly, "required", "tests", false, { "threat_exposure_outcome_evaluation", "combat_damage_event" }, "Shadow and active conditions use the same frozen geometry, Actor policy, sampling rule, and damage contract; Fresh runs retain their own non-identical trajectories. Active damage is capped, session-only, and restored at Session Close. It proves a bounded engine-native consequence, not combat balance, survival value, human comprehension, or general route utility.", "level.evaluate_threat_exposure_outcome"),
		Tool("level.evaluate_threat_risk_utility", "Integrate committed-route threat exposure over measured path and time, separating the Actor's local prediction horizon from downstream risk.", "read", residentOnly, "required", "tests", false, { "threat_risk_utility_evaluation" }, "Derived from the frozen public-threat and outcome contracts. It reports censored phases, sampled path coverage, uncapped potential dose, local-vs-downstream attribution, and navigation-cost context. It does not assign map or Actor cause by itself and does not prove route utility, balance, human comprehension, or production readiness.", "level.evaluate_threat_risk_utility"),
		Tool("level.evaluate_route_choice_affordance", "Measure evaluator-bound route portal cue exposure and projected screen-space bounds before the first route commitment.", "read", residentOnly, "required", "tests", false, { "route_choice_affordance_evaluation" }, "Hash-pinned route-to-cue bindings are evaluator-only and never influence Actor decisions. Screen bounds are sampled only after the cue point is in-view with clear line of sight. Component areas use clipped projected object bounds; complete-affordance union values use the bounding rectangle across bound components, include intervening empty space, and are not occlusion-aware pixel masks. These estimates do not prove human readability, route value, or map quality.", "level.evaluate_route_choice_affordance"),
		Tool("level.evaluate_decision_zone_experience_contrast", "Measure whether each bound real route entry and at least one first continuation are visually available before commitment, and return engine-derived elevation/distance relations plus the pinned cost and experience intent.", "read", residentOnly, "required", "tests", false, { "decision_zone_experience_contrast_evaluation" }, "Evaluator-only route and object identity never influences Actor decisions. Same-observation cue evidence is point/LOS qualified and is not an occlusion-aware pixel mask. Nominal length transfer, early ascent, or a loaded information contract do not prove human comprehension, route utility, or gameplay value.", "level.evaluate_decision_zone_experience_contrast"),
		Tool("level.inspect_decision_zone_view_corridors", "Attribute each bound first route continuation during the unscripted pre-survey decision window to outside-view, physics-occluded, raw-LOS-not-admitted, or admitted-visible evidence and report the dominant first-hit blocker.", "read", residentOnly, "required", "tests", false, { "decision_zone_view_corridor_inspection" }, "Evaluator-only diagnostic. The Actor never consumes bound continuation identity, blocker identity, or classifications. Seven-sample physics rays are not a pixel-perfect visibility mask and do not prove human comprehension or authorize map revision.", "level.inspect_decision_zone_view_corridors"),
		Tool("level.derive_limited_information_findings", "Derive policy-relative map-readability findings from the current limited-information playtest state.", "capture", residentOnly, "required", "tests", false, { "playtest_finding" }, "Keeps map-design and Actor-policy hypotheses separate, requires human causal review, and never mutates the map.", "level.derive_limited_information_findings"),
		Tool("level.open_capability_validation_session", "Open one hash-pinned Capability Stack fixture with a hash-pinned experience/stateful Runtime contract.", "draftMutation", residentOnly, "must_not_exist", "none", true, { "baseline", "experience_stateful_contract" }, "Session-only Level/Render validation. Exact object bindings are checked in-engine; contract conformance never equals general design quality and never authorizes production write.", "level.open_capability_validation_session"),
		Tool("level.evaluate_information_value", "Evaluate the current player-view information target against a bound source or observation viewpoint.", "read", residentOnly, "required", "tests", false, { "information_value_evaluation" }, "Uses the actual third-person camera, screen projection, line of sight, and the hash-bound exact occluder member set plus target. Marker presence alone is rejected as information-value proof; human comprehension remains unknown.", "level.evaluate_information_value"),
		Tool("level.inspect_information_reward_relation", "Inspect the current live camera against the bound information target and exact occluder member set, and compare legacy full-bounds admission with visibility-weighted admission.", "read", residentOnly, "required", "tests", false, { "information_reward_relation_inspection" }, "Evaluator-only diagnosis. It reports all seven target samples, aggregate and per-hit bound-occluder identity, projected and visibility-weighted area, and the current journey phase without exposing hidden coordinates to the Actor. It does not prove human comprehension or authorize a map revision.", "level.inspect_information_reward_relation"),
		Tool("level.inspect_information_reward_gpu_relation", "Bind the current physical information-reward relation to same-request ObjectId and Depth pixels for the exact semantic target and occluder, with optional bounded screen-region semantic identity lookup.", "capture", residentOnly, "required", "tests", true, { "information_reward_relation_inspection", "render_diagnosis", "capture_identity" }, "Read-only causal isolation. By default the engine samples the projected target ROI. A caller may instead supply a bounded human-selected physical-pixel ROI; non-zero RenderObject histogram bins are then mapped back to session-owned semantic object, role, visual category, and prefab identities. It never proves human comprehension, general visual quality, or authorizes Production mutation.", "level.inspect_information_reward_gpu_relation"),
		Tool("level.inspect_traversal_support_failure", "Inspect the most recent limited-information movement prediction, or a prior-report-bound replay probe, against live CharacterVirtual support and owner-bound longitudinal support samples.", "read", residentOnly, "required", "tests", false, { "traversal_support_failure_inspection" }, "Read-only causal isolation. Live inspection reconstructs the recorded movement origin. Explicit replay requires a project report path plus caller-pinned SHA-256, remains non-formal, and never changes the map, Actor, evaluator, or Production.", "level.inspect_traversal_support_failure"),
		Tool("level.inspect_first_route_reconvergence_guidance", "Inspect first-route visible continuation memory, transition-entry targeting, progress identity, reconvergence distance, and Runtime safety without exposing evaluator coordinates to the Actor.", "read", residentOnly, "required", "tests", false, { "first_route_reconvergence_guidance_inspection" }, "Read-only causal isolation. Evaluator distance and bound identity stay diagnostic-only; the Actor receives only current visible transition geometry, local physics perception, and its own traversal memory. No map, evaluator, or Production mutation.", "level.inspect_first_route_reconvergence_guidance"),
		Tool("level.inspect_post_reconvergence_goal_guidance", "Inspect the bounded whole-level Goal acquisition state after final route reconvergence, including visible-cue memory, survey, guidance, current distance, and safety counters.", "read", residentOnly, "required", "tests", false, { "post_reconvergence_goal_guidance_inspection" }, "Read-only diagnosis. Goal position is never returned or consumed by the Actor; current distance and bound identity remain evaluator-side diagnostics. The Tool cannot mutate the map, policy, evaluator, or Production.", "level.inspect_post_reconvergence_goal_guidance"),
		Tool("level.inspect_post_unlock_continuation_relation", "Inspect the L0-bound live support sequence from the physical post-gate departure through terminal ascent to the stateful Goal, and report whether each stage exposes state-post-gate affordance vocabulary to the limited-information Actor.", "read", residentOnly, "required", "tests", false, { "post_unlock_continuation_relation_inspection" }, "Read-only causal isolation. Evaluator route/checkpoint identities and support bindings are diagnostic-only and are never consumed by the Actor. A bound L0 sequence does not by itself prove Strict L1, human readability, route utility, or map quality; this Tool never mutates the map, policy, evaluator, or Production.", "level.inspect_post_unlock_continuation_relation"),
		Tool("level.begin_information_consequence_trial", "Begin one bounded source-control or observation-treatment trial using the resident limited-information Actor.", "debugMutation", residentOnly, "required", "tests", false, { "information_consequence_trial_start" }, "The Actor receives only a visibility-gated cue and local engine perception. Exact target coordinates remain evaluator-only; the two contract-bound viewpoints are a bounded spatial-condition comparison, not a randomized human study.", "level.begin_information_consequence_trial"),
		Tool("level.evaluate_information_consequence_trial", "Record behavior produced by one bounded visibility-gated information trial.", "read", residentOnly, "required", "tests", false, { "information_consequence_trial" }, "Records cue discovery, cue-driven movement, progress, and safety evidence. A single condition does not prove general information utility or human comprehension.", "level.evaluate_information_consequence_trial"),
		Tool("level.compare_information_consequence_trials", "Compare paired source-control and observation-treatment information trials inside the resident session.", "read", residentOnly, "required", "tests", false, { "information_consequence_comparison" }, "Proves only a bounded spatial-condition behavior consequence with the same heuristic profile. It is not a randomized causal effect or human-comprehension claim.", "level.compare_information_consequence_trials"),
		Tool("level.stage_consequence_aware_choice_trial", "Stage one uninformed-control or informed-treatment exposure, then place both conditions at the exact same downstream Decision Zone.", "debugMutation", residentOnly, "required", "tests", false, { "consequence_aware_choice_stage" }, "Use action begin_exposure followed by enter_decision. Only a currently visible cue may create policy memory; fixture coordinates are used by setup/evaluation only and are not exposed to the decision policy.", "level.stage_consequence_aware_choice_trial"),
		Tool("level.evaluate_consequence_aware_choice_trial", "Record route commitment and bounded search cost after a same-start consequence-aware choice trial.", "read", residentOnly, "required", "tests", false, { "consequence_aware_choice_trial" }, "One bounded condition does not prove human comprehension, route utility, or general causal effect.", "level.evaluate_consequence_aware_choice_trial"),
		Tool("level.compare_consequence_aware_choice_trials", "Compare paired uninformed and informed same-start route-choice trials.", "read", residentOnly, "required", "tests", false, { "consequence_aware_choice_comparison" }, "Reports route choice and search-cost differences without treating a single heuristic pair as human or randomized causal evidence.", "level.compare_consequence_aware_choice_trials"),
		Tool("level.stage_route_utility_outcome_trial", "Stage a same-start control or treatment route-choice trial whose committed branch ends at an engine-owned active or inactive state-conditioned terminal. An optional session-only activeRouteId assignment can exchange the visible signal and terminal state without changing route geometry.", "debugMutation", residentOnly, "required", "tests", false, { "route_utility_outcome_stage" }, "The signal may affect route choice but never exposes terminal state before commitment. Active-route exchange is immutable within one fresh session, changes only session-owned signal/outcome state, and does not prove general route utility or human comprehension.", "level.stage_route_utility_outcome_trial"),
		Tool("level.evaluate_route_utility_outcome_trial", "Record the committed route and the actual active-terminal objective or inactive-terminal wrong-branch result reached in Runtime.", "read", residentOnly, "required", "tests", false, { "route_utility_outcome_trial" }, "A terminal result proves one bounded downstream consequence, not that the route is generally valuable, balanced, or production-ready.", "level.evaluate_route_utility_outcome_trial"),
		Tool("level.compare_route_utility_outcome_trials", "Compare paired uninformed and informed same-start route outcomes using engine-owned terminal state, objective completion, travel, and safety evidence.", "read", residentOnly, "required", "tests", false, { "route_utility_outcome_comparison" }, "A passing pair proves only that information changed the bounded route outcome in the current world state. It is not a randomized human study or a universal route-utility claim.", "level.compare_route_utility_outcome_trials"),
		Tool("level.begin_route_payoff_continuation", "Continue a completed active/inactive route-terminal trial from its actual terminal through the same final reconvergence to the same whole-level goal.", "debugMutation", residentOnly, "required", "tests", false, { "route_payoff_continuation_start" }, "No continuation teleport is allowed. Active state is acquired only at the active terminal; both conditions must physically reach the shared goal. This measures a bounded task consequence and does not define a scalar value for time, distance, or task completion.", "level.begin_route_payoff_continuation"),
		Tool("level.evaluate_route_payoff_trial", "Evaluate shared-goal reach, active-state task completion, travel, time, replanning, regress, revisit, safety costs, and the first unresolved downstream opportunity layer for one continued route-outcome trial.", "read", residentOnly, "required", "tests", false, { "route_payoff_trial", "downstream_opportunity_attribution" }, "The phase/cue/proximity/state/outcome attribution is evaluator-only and never consumed by the Actor. It separates evidence boundaries without proving whether a remaining failure is caused by map affordance or policy. Metrics are not collapsed into an arbitrary scalar and do not prove general route utility.", "level.evaluate_route_payoff_trial"),
		Tool("level.compare_route_payoff_trials", "Compare paired control and treatment continuations using task completion first and the measured cost vector second.", "read", residentOnly, "required", "tests", false, { "route_payoff_comparison" }, "Lexicographic task completion and Pareto-style costs are reported separately. No scalar benefit-exceeds-cost, randomized causal, human, or universal utility claim is permitted.", "level.compare_route_payoff_trials"),
		Tool("level.begin_multi_decision_journey", "Begin one continuous journey across two route decisions, one physical key-return gate, and whole-level completion in either natural-choice or explicitly bounded semantic route-coverage mode.", "debugMutation", residentOnly, "required", "tests", false, { "multi_decision_journey_start" }, "One trial-start placement is allowed. Natural-choice mode remains limited-information. coverageAssignedFirstRouteId may expose one hash-bound semantic RouteId for coverage, but never coordinates or evaluator milestones; assigned coverage cannot support natural-choice, human-readability, or route-preference claims.", "level.begin_multi_decision_journey"),
		Tool("level.evaluate_multi_decision_journey", "Evaluate the active continuous journey, ordered mechanism completion, runtime safety, and the earliest unresolved failure boundary.", "read", residentOnly, "required", "tests", false, { "multi_decision_journey_evaluation" }, "Passing proves only one bounded continuous engine-native journey. It does not prove human navigation, pacing, route utility, comprehension, or general map quality.", "level.evaluate_multi_decision_journey"),
		Tool("level.evaluate_map_quality_scorecard", "Evaluate hard legality and safety gates first, then compute a transparent bounded machine scorecard from the active continuous journey.", "read", residentOnly, "required", "tests", false, { "map_quality_scorecard" }, "Hard-gate failure withholds the aggregate score. Unknown human readability, visual quality, gameplay value, and production readiness are never converted to zero or averaged into the machine score. The score is diagnostic only and cannot authorize promotion or Production write.", "level.evaluate_map_quality_scorecard"),
		Tool("level.critique_multi_decision_journey_experience", "Attribute bounded per-stage journey cost from engine-owned movement, perception, revisit, recovery, and safety counters.", "read", residentOnly, "required", "tests", false, { "multi_decision_journey_experience_critique" }, "Soft phase shares are diagnostic for the current medium-journey curriculum and never universal pacing rules. A finding is a cause candidate requiring cross-profile and single-variable review.", "level.critique_multi_decision_journey_experience"),
		Tool("level.begin_stateful_return_playtest", "Begin one limited-information continuous locked-gate, key-search, remembered-return, unlock, and goal playtest.", "debugMutation", residentOnly, "required", "tests", false, { "stateful_return_playtest_start" }, "One trial-start placement is allowed. After start the policy receives only local physics, visible semantic cues, and memory acquired after physically encountering the gate; hidden checkpoint, key, gate, and goal coordinates are forbidden.", "level.begin_stateful_return_playtest"),
		Tool("level.evaluate_stateful_return_playtest", "Evaluate one continuous limited-information stateful-return playtest from locked-gate encounter through goal.", "read", residentOnly, "required", "tests", false, { "stateful_return_playtest_evaluation" }, "Passing proves one bounded engine-native stateful return loop. It does not prove human memory, general lock-and-key gameplay, route utility, or production readiness.", "level.evaluate_stateful_return_playtest"),
		Tool("level.perform_stateful_transition", "Perform one bounded key pickup or gate unlock transition against exact session-owned objects.", "debugMutation", residentOnly, "required", "creates", false, { "stateful_transition" }, "Requires physical proximity and the hash-bound state token. Gate removal is session-only, never a production scene write, and must be cleared by session close.", "level.perform_stateful_transition"),
		Tool("level.begin_stateful_topology_trial", "Begin one contract-bound no-key control or key-treatment traversal from the fixture player start.", "debugMutation", residentOnly, "required", "tests", false, { "stateful_topology_trial_start" }, "Trial initialization may reset the player to the fixture start. After start, ordered route-checkpoint traversal must remain position-continuous; no production or scene persistence is allowed.", "level.begin_stateful_topology_trial"),
		Tool("level.run_capability_segment", "Run one contract-bound pre-key, post-unlock, or goal traversal segment.", "debugMutation", residentOnly, "required", "tests", true, { "episode", "trace" }, "Targets are selected from the hash-pinned stateful contract, not arbitrary caller coordinates. A blocked pre-key run and successful post-unlock run remain separate evidence.", "level.run_capability_segment"),
		Tool("level.evaluate_stateful_utility", "Evaluate physical key, barrier, unlock, crossing, and independent-goal evidence for the active capability session.", "read", residentOnly, "required", "tests", false, { "stateful_utility_evaluation" }, "Static beat order is insufficient. Passing requires fresh runtime episodes plus engine-owned state transitions; it does not prove general gameplay quality.", "level.evaluate_stateful_utility"),
		Tool("level.evaluate_stateful_topology", "Record or compare no-key and key-treatment topology trials using exact barrier, state-transition, route-order, and position-continuity evidence.", "read", residentOnly, "required", "tests", false, { "stateful_topology_trial", "stateful_topology_comparison" }, "A pass proves bounded unreachable-to-reachable topology change and a finite treatment path. It does not prove shortcut value, human memory behavior, or general key-lock gameplay.", "level.evaluate_stateful_topology"),
		Tool("level.run_segment", "Run one pinned segment and return engine-native Episode evidence.", "debugMutation", both, "required", "tests", true, { "episode", "trace" }, "Movement and test state stay inside the active non-production session.", "level.run_segment"),
		Tool("level.capture_semantic_beat", "Capture one engine-internal image plus a structured semantic summary.", "capture", both, "required", "none", true, { "capture" }, "Readback and artifact creation only; no production mutation.", "level.capture_semantic_beat"),
		Tool("level.preflight_player_view_mechanism_effect", "Measure one session-owned construction candidate's actual topmost ObjectId/Depth pixel contribution in the current visible player-view camera before expensive cross-Brief validation.", "capture", residentOnly, "required", "none", true, { "mechanism_effect_projection", "render_diagnosis", "runtime_result", "capture_identity" }, "Target-only bounded ROI readback. It may hard-prune outside-view or sub-threshold candidates, but it never proves semantic non-redundancy, human readability, design quality, or Production readiness.", "level.preflight_player_view_mechanism_effect"),
		Tool("level.predict_decision_zone_operator_applicability", "Before candidate construction, test a paired-entry operator against live Source supports, each route's actual first-continuation local axis, and a player-scale bounded comparison proxy.", "read", residentOnly, "required", "none", false, { "decision_zone_operator_applicability" }, "Read-only virtual geometry and projection proxy. It may reject incompatible downstream-axis or comparison-cost candidates, but it does not simulate candidate occlusion, prove pixel visibility, human comprehension, L2 quality, route utility, or authorize Production write.", "level.predict_decision_zone_operator_applicability"),
		Tool("level.preflight_decision_zone_composed_mechanism", "Before candidate construction, combine hard operator applicability with bounded approach-cost, transform-footprint, and calibrated cross-profile risk evidence for the paired-entry plus localized-continuation composition.", "read", residentOnly, "required", "none", false, { "decision_zone_composed_mechanism_preflight" }, "The v0.1 calibration contains only four paired L2 cells across two maps and two profiles. It can reject high-cost or structurally invalid candidates and conditionally admit one diagnostic construction, but it cannot auto-select a mechanism, prove human comprehension, predict route utility, or authorize Production write.", "level.preflight_decision_zone_composed_mechanism"),
		Tool("level.capture_observer_frame", "Publish one adjustable low-rate engine-internal preview frame for a read-only human observer.", "capture", residentOnly, "required", "none", true, { "observer_frame", "observer_frame_summary" }, "Session-ephemeral preview only. The observer has no command or input channel, capture failure is advisory, and formal evidence must use separate persisted artifacts.", "level.capture_observer_frame"),
		Tool("level.observe_design_state", "Compile the current session-owned objects, spatial operators, routes, and evaluation-only runtime metrics into one engine-native Level Design state view.", "capture", both, "required", "none", false, { "level_design_state" }, "Read-only state compilation. Hidden route checkpoints may be used only by the evaluator and are never exposed as Actor policy inputs.", "level.observe_design_state"),
		Tool("level.preview_spatial_operator", "Preview one deterministic semantic spatial operator without accepting caller-authored final transforms.", "capture", both, "required", "none", false, { "spatial_operator_preview" }, "The v0.1 kernel supports bounded reveal-occluder, span-between-anchors, and platform-ramp relationships. It resolves session-owned semantic selectors and derives position, rotation, and scale from anchors plus explicit constraints. No world mutation.", "level.preview_spatial_operator"),
		Tool("level.apply_spatial_operator", "Apply one deterministic semantic spatial operator as a session-only transaction.", "draftMutation", residentOnly, "required", "creates", false, { "spatial_operator_patch_spec", "baseline" }, "InteractiveResident only, explicit mutation consent, distinct session-owned subject/anchor selectors, bounded kernel-derived transform, no caller-authored final transform and no production save.", "level.apply_spatial_operator"),
		Tool("level.validate_spatial_relations", "Validate the current geometry against the spatial relationship declared by one deterministic operator.", "read", both, "required", "tests", false, { "spatial_relation_validation" }, "Reports position, rotation, and scale relation error from the same kernel used for preview/apply. Geometric relation evidence only; L0, L1, pixel visibility, gameplay value, and human visual meaning remain separate gates.", "level.validate_spatial_relations"),
		Tool("level.apply_session_patch", "Create and apply one bounded patch transaction to a session-owned target.", "draftMutation", residentOnly, "required", "creates", false, { "patch_spec" }, "Exact session-owned selector, bounded schema, explicit mutation consent, no production save. FormalCleanValidation rejects content mutation.", "level.apply_session_patch"),
		Tool("level.reset_checkpoint", "Reset dynamic traversal state while preserving the current working baseline.", "debugMutation", both, "required", "none", false, {}, "Dynamic test reset only; it must not roll back workingBaseline.", "level.reset_checkpoint"),
		Tool("level.compare_trials", "Compare pinned trials using compact metrics and evidence references.", "read", both, "required", "tests", false, { "trial_comparison" }, "Evidence comparison only; no state mutation or formal claim promotion.", "level.compare_trials"),
		Tool("level.evaluate_rollback_semantics", "Evaluate rollback identity and metric invariants inside the engine-owned resident session.", "read", both, "required", "tests", false, { "validation" }, "Exact patch-target restoration stays mandatory; causal failure identity uses assembly-level tolerance while exact contact part remains diagnostic.", "level.evaluate_rollback_semantics"),
		Tool("render.diagnose_roi_lighting_color", "Run the existing bounded RenderGraph ROI channel diagnosis and bind its engine-native evidence into the protocol-neutral Artifact Store.", "capture", both, "required", "none", true, { "render_diagnosis", "runtime_result", "capture_identity" }, "Request-scoped readback only; no world, render setting, asset, or production mutation. Render evidence identity is request/ROI/channel based, not Level assembly based.", "render.diagnose_roi_lighting_color"),
		Tool("vfx.get_context", "Build the existing engine-native VFX context bundle for one explicit .dxvfx source and bind it into the shared Artifact Store.", "read", both, "required", "none", true, { "vfx_context", "runtime_result", "capture_identity" }, "Read-only parsing and optional live projection evidence; no source or draft mutation. VFX identity is source-revision/emitter based, not Level assembly based.", "vfx.get_context"),
		Tool("vfx.apply_session_draft_patch", "Apply one bounded VFX parameter patch to a session-owned sidecar draft and preview it through the resident EffectsSystem.", "draftMutation", residentOnly, "required", "creates", false, { "patch_spec", "draft_asset", "draft_delta" }, "Writes only under the session-owned temporary VFX draft root, never overwrites Res/Effects, and tags preview particles for targeted cleanup.", "vfx.apply_session_draft_patch"),
		Tool("vfx.rollback_draft_revision", "Remove one session-owned VFX draft transaction, clear its tagged preview state, and preserve the original effect source.", "draftMutation", residentOnly, "required", "rolls_back", false, { "validation" }, "Rollback requires exact source hash preservation, draft removal, targeted preview cleanup, and zero transaction residue.", "vfx.rollback_draft_revision"),
		Tool("vfx.evaluate_rollback_semantics", "Evaluate VFX rollback invariants using source revision, emitter identity, draft absence, and targeted preview cleanup.", "read", both, "required", "tests", false, { "validation" }, "Source hash and emitter identity are hard conditions; live visual quality remains unknown without a separate capture/review.", "vfx.evaluate_rollback_semantics"),
		Tool("level.rollback_revision", "Roll back one session transaction to its parent working baseline.", "draftMutation", residentOnly, "required", "rolls_back", true, { "validation" }, "Semantic invariant verification is required; byte identity is not required. FormalCleanValidation rejects content mutation.", "level.rollback_revision"),
		Tool("level.close_session", "Restore root baseline, clean session-owned state, and verify zero residue.", "draftMutation", both, "required", "none", true, { "validation" }, "Always restore rootBaseline; persisted evidence survives but production state does not change.", "level.close_session")
	};
}

const AiAgentToolDescriptor* AiAgentToolRegistry::Find(const std::string& toolId) const {
	const auto found = std::find_if(mTools.begin(), mTools.end(), [&](const AiAgentToolDescriptor& descriptor) {
		return descriptor.toolId == toolId;
	});
	return found == mTools.end() ? nullptr : &*found;
}

std::string AiAgentToolRegistry::BuildCompactListJson() const {
	std::ostringstream out;
	out << "{\"registryVersion\":\"0.1\",\"registryIsSingleToolTruthSource\":true,\"toolCount\":" << mTools.size() << ",\"tools\":[";
	for (size_t i = 0; i < mTools.size(); ++i) {
		if (i != 0) out << ',';
		const AiAgentToolDescriptor& tool = mTools[i];
		out << "{\"toolId\":\"" << AiAgentToolEscapeJson(tool.toolId)
			<< "\",\"version\":\"" << AiAgentToolEscapeJson(tool.version)
			<< "\",\"domain\":\"" << AiAgentToolEscapeJson(tool.domain)
			<< "\",\"purpose\":\"" << AiAgentToolEscapeJson(tool.purpose)
			<< "\",\"accessClass\":\"" << AiAgentToolEscapeJson(tool.accessClass)
			<< "\",\"longRunning\":" << (tool.longRunning ? "true" : "false") << '}';
	}
	out << "]}";
	return out.str();
}

std::string AiAgentToolRegistry::BuildDescriptorJson(const AiAgentToolDescriptor& tool) const {
	std::ostringstream out;
	out << "{\"toolId\":\"" << AiAgentToolEscapeJson(tool.toolId)
		<< "\",\"version\":\"" << AiAgentToolEscapeJson(tool.version)
		<< "\",\"domain\":\"" << AiAgentToolEscapeJson(tool.domain)
		<< "\",\"purpose\":\"" << AiAgentToolEscapeJson(tool.purpose)
		<< "\",\"inputSchemaRef\":\"" << AiAgentToolEscapeJson(tool.inputSchemaRef)
		<< "\",\"outputSchemaRef\":\"" << AiAgentToolEscapeJson(tool.outputSchemaRef)
		<< "\",\"inputSchema\":" << (tool.inputSchemaJson.empty()
			? "{\"type\":\"object\",\"additionalProperties\":true}"
			: tool.inputSchemaJson)
		<< ",\"accessClass\":\"" << AiAgentToolEscapeJson(tool.accessClass)
		<< "\",\"supportedExecutionProfiles\":[";
	for (size_t i = 0; i < tool.supportedExecutionProfiles.size(); ++i) {
		if (i != 0) out << ',';
		out << '"' << AiAgentToolEscapeJson(tool.supportedExecutionProfiles[i]) << '"';
	}
	out << "],\"sessionRequirement\":\"" << AiAgentToolEscapeJson(tool.sessionRequirement)
		<< "\",\"transactionBehavior\":\"" << AiAgentToolEscapeJson(tool.transactionBehavior)
		<< "\",\"longRunning\":" << (tool.longRunning ? "true" : "false")
		<< ",\"artifactKinds\":[";
	for (size_t i = 0; i < tool.artifactKinds.size(); ++i) {
		if (i != 0) out << ',';
		out << '"' << AiAgentToolEscapeJson(tool.artifactKinds[i]) << '"';
	}
	out << "],\"safetyBoundary\":\"" << AiAgentToolEscapeJson(tool.safetyBoundary)
		<< "\",\"handlerBinding\":\"" << AiAgentToolEscapeJson(tool.handlerBinding) << "\"}";
	return out.str();
}

bool AiAgentToolRuntime::Initialize(const std::filesystem::path& endpointRoot) {
	Shutdown();
	mEndpointRoot = endpointRoot;
	mArtifactRoot = mEndpointRoot / "agent_tool_artifacts";
	mArtifactCatalogPath = mEndpointRoot / "agent_tool_artifact_catalog.jsonl";
	std::error_code error;
	std::filesystem::create_directories(IoPath(mArtifactRoot), error);
	if (error) return false;
	std::ofstream touch(
		IoPath(mArtifactCatalogPath),
		std::ios::binary | std::ios::app);
	mInitialized = static_cast<bool>(touch);
	return mInitialized;
}

void AiAgentToolRuntime::Shutdown() {
	mInitialized = false;
	mArtifactSequence = 0;
	mEndpointRoot.clear();
	mArtifactRoot.clear();
	mArtifactCatalogPath.clear();
	mArtifacts.clear();
	mSessions.clear();
	mTransactions.clear();
}

AiAgentToolHandlerResult AiAgentToolRuntime::ValidateRequest(const AiAgentToolRequest& request) const {
	if (!mInitialized) return ErrorResult(AiAgentToolStatus::Failed, "Gateway", "agent_tool_runtime_not_initialized", "Agent Tool Runtime is not initialized.", "after_state_change");
	if (request.protocolVersion != "0.1") return ErrorResult(AiAgentToolStatus::Failed, "Schema", "unsupported_protocol_version", "protocolVersion must equal 0.1.", "never");
	if (request.requestId.empty()) return ErrorResult(AiAgentToolStatus::Failed, "Schema", "request_id_required", "requestId is required.", "never");
	const AiAgentToolDescriptor* descriptor = mRegistry.Find(request.toolId);
	if (!descriptor) return ErrorResult(AiAgentToolStatus::Failed, "Registry", "tool_not_found", "The requested toolId is not registered.", "never");
	if (!request.toolVersion.empty() && request.toolVersion != descriptor->version) return ErrorResult(AiAgentToolStatus::Failed, "Registry", "tool_version_not_supported", "The requested toolVersion is not registered.", "never");
	if (!Contains(descriptor->supportedExecutionProfiles, request.executionProfile)) return ErrorResult(AiAgentToolStatus::SafetyBlocked, "Safety", "execution_profile_not_supported", "The tool does not support the requested executionProfile.", "never");
	if (request.invokeMode != "invokeAndWait" && request.invokeMode != "acceptAndTrack") return ErrorResult(AiAgentToolStatus::Failed, "Schema", "invoke_mode_invalid", "invokeMode must be invokeAndWait or acceptAndTrack.", "never");
	const auto session = mSessions.find(request.sessionId);
	const bool sessionOpen = session != mSessions.end() && session->second.status == "Open";
	if (descriptor->sessionRequirement == "required" && !sessionOpen) return ErrorResult(AiAgentToolStatus::Failed, "Gateway", "open_session_required", "The tool requires an Open sessionId.", "after_state_change");
	if (descriptor->sessionRequirement == "must_not_exist" && !request.sessionId.empty() && sessionOpen) return ErrorResult(AiAgentToolStatus::Failed, "Gateway", "session_already_open", "The requested sessionId is already Open.", "after_state_change");
	if (descriptor->sessionRequirement == "required" && sessionOpen &&
		descriptor->domain != "System" &&
		!Contains(session->second.enabledDomains, descriptor->domain)) {
		return ErrorResult(
			AiAgentToolStatus::SafetyBlocked,
			"Safety",
			"session_domain_not_enabled",
			"The Open session does not enable the requested tool domain.",
			"never");
	}
	if (descriptor->transactionBehavior == "rolls_back") {
		const auto transaction = mTransactions.find(request.transactionId);
		if (request.transactionId.empty() || transaction == mTransactions.end() || transaction->second.sessionId != request.sessionId) {
			return ErrorResult(AiAgentToolStatus::Failed, "Gateway", "session_transaction_required", "A transaction owned by the Open session is required.", "after_state_change");
		}
	}
	AiAgentToolHandlerResult ok;
	ok.status = AiAgentToolStatus::Completed;
	ok.resultAvailable = true;
	return ok;
}

AiAgentToolHandlerResult AiAgentToolRuntime::Invoke(const AiAgentToolRequest& request, const Handler& handler) {
	AiAgentToolHandlerResult validation = ValidateRequest(request);
	if (validation.status != AiAgentToolStatus::Completed || !validation.errorCode.empty()) return validation;
	const AiAgentToolDescriptor* descriptor = mRegistry.Find(request.toolId);
	if (!descriptor) return ErrorResult(AiAgentToolStatus::Failed, "Registry", "tool_not_found_after_validation", "Registry lookup changed during invocation.", "after_state_change");
	if (descriptor->handlerBinding == "registry.list_tools") {
		AiAgentToolHandlerResult result;
		result.status = AiAgentToolStatus::Completed;
		result.resultAvailable = true;
		result.outputSummaryJson = mRegistry.BuildCompactListJson();
		return result;
	}
	if (descriptor->handlerBinding == "registry.describe_tool") return handler(request, *descriptor);
	return handler(request, *descriptor);
}

std::string AiAgentToolRuntime::BuildCoreResultJson(
	const AiAgentToolRequest& request,
	const AiAgentToolHandlerResult& result) const {
	const AiAgentToolDescriptor* descriptor = mRegistry.Find(request.toolId);
	const std::string version = descriptor ? descriptor->version : (request.toolVersion.empty() ? "0.1" : request.toolVersion);
	const bool formal = request.executionProfile == "FormalCleanValidation";
	std::ostringstream out;
	out << "{\"type\":\"ai_agent_tool_result\",\"protocolVersion\":\"0.1\""
		<< ",\"requestId\":\"" << AiAgentToolEscapeJson(request.requestId) << "\""
		<< ",\"correlationId\":" << (request.correlationId.empty() ? "null" : ("\"" + AiAgentToolEscapeJson(request.correlationId) + "\""))
		<< ",\"toolId\":\"" << AiAgentToolEscapeJson(request.toolId) << "\""
		<< ",\"toolVersion\":\"" << AiAgentToolEscapeJson(version) << "\""
		<< ",\"status\":\"" << AiAgentToolStatusName(result.status) << "\""
		<< ",\"lifecycleRef\":\"agent-lifecycle:" << AiAgentToolEscapeJson(request.requestId) << "\""
		<< ",\"resultAvailable\":" << (result.resultAvailable ? "true" : "false")
		<< ",\"outputSummary\":" << (result.outputSummaryJson.empty() ? "null" : result.outputSummaryJson)
		<< ",\"artifactRefs\":[";
	for (size_t i = 0; i < result.artifactRefs.size(); ++i) {
		if (i != 0) out << ',';
		out << '"' << AiAgentToolEscapeJson(result.artifactRefs[i]) << '"';
	}
	out << "]"
		<< ",\"evidenceScope\":\"" << (formal ? "formal_candidate" : "interactive_observation") << "\""
		<< ",\"formalClaimEligible\":false";
	if (!result.errorCode.empty()) {
		out << ",\"error\":{\"domain\":\"" << AiAgentToolEscapeJson(result.errorDomain.empty() ? "Runtime" : result.errorDomain)
			<< "\",\"code\":\"" << AiAgentToolEscapeJson(result.errorCode)
			<< "\",\"message\":\"" << AiAgentToolEscapeJson(result.errorMessage)
			<< "\",\"retryDisposition\":\"" << AiAgentToolEscapeJson(result.retryDisposition.empty() ? "never" : result.retryDisposition) << "\"}";
	}
	else out << ",\"error\":null";
	out << '}';
	return out.str();
}

bool AiAgentToolRuntime::PersistTextArtifact(
	const AiAgentToolRequest& request,
	const std::string& resourceKind,
	const std::string& mediaType,
	const std::string& lifetime,
	const std::string& text,
	bool previewAvailable,
	AiAgentArtifactDescriptor& outDescriptor,
	std::string& outError) {
	if (!mInitialized || (lifetime != "session_ephemeral" && lifetime != "persisted_evidence")) {
		outError = "artifact_store_or_lifetime_invalid";
		return false;
	}
	const std::string sha = AiLdi6Sha256Text(text);
	const uint64_t sequence = ++mArtifactSequence;
	const std::string identity = request.requestId + "|" + resourceKind + "|" + std::to_string(sequence) + "|" + sha;
	const std::string artifactId = "artifact-" + AiLdi6Sha256Text(identity).substr(0, 24);
	const std::string extension =
		mediaType == "application/json"
		? ".json"
		: mediaType == "application/vnd.dx12-level"
			? ".dxlevel"
			: ".bin";
	const std::filesystem::path path = mArtifactRoot / (artifactId + extension);
	if (!WriteBytes(path, text, outError)) return false;
	AiAgentArtifactDescriptor descriptor;
	descriptor.artifactId = artifactId;
	descriptor.resourceKind = resourceKind;
	descriptor.mediaType = mediaType;
	descriptor.sha256 = sha;
	descriptor.byteSize = static_cast<uint64_t>(text.size());
	descriptor.availability = "ready";
	descriptor.lifetime = lifetime;
	descriptor.previewAvailable = previewAvailable;
	descriptor.createdByRequestId = request.requestId;
	descriptor.sessionId = request.sessionId;
	descriptor.endpointPath = path;
	if (!WriteArtifactCatalogRecord(descriptor, outError)) {
		std::error_code ignored;
		std::filesystem::remove(IoPath(path), ignored);
		return false;
	}
	mArtifacts[artifactId] = descriptor;
	if (AiAgentSessionRecord* session = FindSession(request.sessionId)) session->sessionArtifactIds.push_back(artifactId);
	outDescriptor = descriptor;
	return true;
}

bool AiAgentToolRuntime::ImportFileArtifact(
	const AiAgentToolRequest& request,
	const std::string& resourceKind,
	const std::string& mediaType,
	const std::string& lifetime,
	const std::filesystem::path& sourcePath,
	bool previewAvailable,
	AiAgentArtifactDescriptor& outDescriptor,
	std::string& outError) {
	std::string bytes;
	if (!ReadBytes(sourcePath, bytes, outError)) return false;
	if (!mInitialized || (lifetime != "session_ephemeral" && lifetime != "persisted_evidence")) {
		outError = "artifact_store_or_lifetime_invalid";
		return false;
	}
	const std::string sha = AiLdi6Sha256Text(bytes);
	const uint64_t sequence = ++mArtifactSequence;
	const std::string identity = request.requestId + "|" + resourceKind + "|" + std::to_string(sequence) + "|" + sha;
	const std::string artifactId = "artifact-" + AiLdi6Sha256Text(identity).substr(0, 24);
	std::string extension = sourcePath.extension().string();
	if (extension.empty() || extension.size() > 16) extension = ".bin";
	const std::filesystem::path path = mArtifactRoot / (artifactId + extension);
	if (!WriteBytes(path, bytes, outError)) return false;

	AiAgentArtifactDescriptor descriptor;
	descriptor.artifactId = artifactId;
	descriptor.resourceKind = resourceKind;
	descriptor.mediaType = mediaType;
	descriptor.sha256 = sha;
	descriptor.byteSize = static_cast<uint64_t>(bytes.size());
	descriptor.availability = "ready";
	descriptor.lifetime = lifetime;
	descriptor.previewAvailable = previewAvailable;
	descriptor.createdByRequestId = request.requestId;
	descriptor.sessionId = request.sessionId;
	descriptor.endpointPath = path;
	if (!WriteArtifactCatalogRecord(descriptor, outError)) {
		std::error_code ignored;
		std::filesystem::remove(IoPath(path), ignored);
		return false;
	}
	mArtifacts[artifactId] = descriptor;
	if (AiAgentSessionRecord* session = FindSession(request.sessionId)) session->sessionArtifactIds.push_back(artifactId);
	outDescriptor = descriptor;
	return true;
}

const AiAgentArtifactDescriptor* AiAgentToolRuntime::FindArtifact(const std::string& artifactId) const {
	const auto found = mArtifacts.find(artifactId);
	return found == mArtifacts.end() ? nullptr : &found->second;
}

bool AiAgentToolRuntime::ReleaseArtifact(
	const std::string& artifactId,
	const std::string& owningSessionId,
	std::string& outError) {
	const auto found = mArtifacts.find(artifactId);
	if (found == mArtifacts.end()) {
		outError = "artifact_not_found";
		return false;
	}
	AiAgentArtifactDescriptor& artifact = found->second;
	if (artifact.sessionId != owningSessionId || artifact.lifetime != "session_ephemeral") {
		outError = "artifact_not_owned_session_ephemeral";
		return false;
	}
	if (artifact.availability == "released") return true;
	if (artifact.availability != "ready") {
		outError = "artifact_not_releasable";
		return false;
	}
	std::error_code error;
	std::filesystem::remove(IoPath(artifact.endpointPath), error);
	if (error) {
		artifact.availability = "failed";
		outError = "artifact_release_failed";
		return false;
	}
	artifact.availability = "released";
	std::string catalogError;
	if (!WriteArtifactCatalogRecord(artifact, catalogError)) {
		outError = catalogError;
		return false;
	}
	return true;
}

bool AiAgentToolRuntime::WriteArtifactCatalogRecord(const AiAgentArtifactDescriptor& descriptor, std::string& outError) const {
	std::ofstream out(
		IoPath(mArtifactCatalogPath),
		std::ios::binary | std::ios::app);
	if (!out) {
		outError = "artifact_catalog_open_failed";
		return false;
	}
	out << "{\"type\":\"ai_agent_artifact_adapter_record\""
		<< ",\"artifactId\":\"" << AiAgentToolEscapeJson(descriptor.artifactId) << "\""
		<< ",\"resourceKind\":\"" << AiAgentToolEscapeJson(descriptor.resourceKind) << "\""
		<< ",\"mediaType\":\"" << AiAgentToolEscapeJson(descriptor.mediaType) << "\""
		<< ",\"sha256\":\"" << AiAgentToolEscapeJson(descriptor.sha256) << "\""
		<< ",\"byteSize\":" << descriptor.byteSize
		<< ",\"availability\":\"" << AiAgentToolEscapeJson(descriptor.availability) << "\""
		<< ",\"lifetime\":\"" << AiAgentToolEscapeJson(descriptor.lifetime) << "\""
		<< ",\"previewAvailable\":" << (descriptor.previewAvailable ? "true" : "false")
		<< ",\"createdByRequestId\":\"" << AiAgentToolEscapeJson(descriptor.createdByRequestId) << "\""
		<< ",\"sessionId\":" << (descriptor.sessionId.empty() ? "null" : ("\"" + AiAgentToolEscapeJson(descriptor.sessionId) + "\""))
		<< ",\"adapterKind\":\"JsonlCursorEndpoint\""
		<< ",\"localPath\":\"" << AiAgentToolEscapeJson(PathToUtf8(descriptor.endpointPath)) << "\"}\n";
	out.flush();
	if (!out.good()) {
		outError = "artifact_catalog_write_failed";
		return false;
	}
	return true;
}

bool AiAgentToolRuntime::OpenSession(const AiAgentSessionRecord& session, std::string& outError) {
	if (session.sessionId.empty() || session.status != "Open" || session.sessionKind.empty() ||
		session.enabledDomains.empty() || session.rootBaselineRef.empty() || session.workingBaselineRef.empty()) {
		outError = "invalid_session_record";
		return false;
	}
	if (mSessions.find(session.sessionId) != mSessions.end()) {
		outError = "session_already_registered";
		return false;
	}
	mSessions.emplace(session.sessionId, session);
	return true;
}

AiAgentSessionRecord* AiAgentToolRuntime::FindSession(const std::string& sessionId) {
	const auto found = mSessions.find(sessionId);
	return found == mSessions.end() ? nullptr : &found->second;
}

const AiAgentSessionRecord* AiAgentToolRuntime::FindSession(const std::string& sessionId) const {
	const auto found = mSessions.find(sessionId);
	return found == mSessions.end() ? nullptr : &found->second;
}

bool AiAgentToolRuntime::CloseSession(
	const std::string& sessionId,
	uint32_t sessionOwnedResidueCount,
	bool cleanupPassed,
	std::string& outError) {
	AiAgentSessionRecord* session = FindSession(sessionId);
	if (!session) {
		outError = "session_not_registered";
		return false;
	}
	session->sessionOwnedResidueCount = sessionOwnedResidueCount;
	session->status = cleanupPassed && sessionOwnedResidueCount == 0 ? "Closed" : "CleanupFailed";
	if (session->status == "Closed") ReleaseSessionEphemeralArtifacts(sessionId);
	else outError = "session_cleanup_failed";
	return session->status == "Closed";
}

bool AiAgentToolRuntime::CreateTransaction(const AiAgentTransactionRecord& transaction, std::string& outError) {
	AiAgentSessionRecord* session = FindSession(transaction.sessionId);
	if (!session || session->status != "Open") {
		outError = "transaction_requires_open_session";
		return false;
	}
	if (transaction.transactionId.empty() || mTransactions.find(transaction.transactionId) != mTransactions.end()) {
		outError = "transaction_id_invalid_or_duplicate";
		return false;
	}
	mTransactions.emplace(transaction.transactionId, transaction);
	session->activeTransactionId = transaction.transactionId;
	return true;
}

AiAgentTransactionRecord* AiAgentToolRuntime::FindTransaction(const std::string& transactionId) {
	const auto found = mTransactions.find(transactionId);
	return found == mTransactions.end() ? nullptr : &found->second;
}

const AiAgentTransactionRecord* AiAgentToolRuntime::FindTransaction(const std::string& transactionId) const {
	const auto found = mTransactions.find(transactionId);
	return found == mTransactions.end() ? nullptr : &found->second;
}

bool AiAgentToolRuntime::MarkTransactionRolledBack(
	const std::string& transactionId,
	uint32_t transactionResidueCount,
	const std::vector<std::string>& verificationArtifactRefs,
	std::string& outError) {
	AiAgentTransactionRecord* transaction = FindTransaction(transactionId);
	if (!transaction) {
		outError = "transaction_not_registered";
		return false;
	}
	transaction->transactionResidueCount = transactionResidueCount;
	transaction->verificationArtifactRefs = verificationArtifactRefs;
	transaction->status = transactionResidueCount == 0 ? "RolledBack" : "Failed";
	if (AiAgentSessionRecord* session = FindSession(transaction->sessionId)) {
		if (session->activeTransactionId == transactionId) session->activeTransactionId.clear();
	}
	if (transactionResidueCount != 0) outError = "transaction_rollback_residue_nonzero";
	return transactionResidueCount == 0;
}

void AiAgentToolRuntime::ReleaseSessionEphemeralArtifacts(const std::string& sessionId) {
	for (auto& entry : mArtifacts) {
		AiAgentArtifactDescriptor& artifact = entry.second;
		if (artifact.sessionId != sessionId || artifact.lifetime != "session_ephemeral" || artifact.availability != "ready") continue;
		std::error_code ignored;
		std::filesystem::remove(
			IoPath(artifact.endpointPath),
			ignored);
		artifact.availability = ignored ? "failed" : "released";
		// The JSONL endpoint is an adapter projection of artifact state. Append the
		// lifecycle transition so a cursor consumer never treats a released
		// session-only payload as still readable after close.
		std::string catalogError;
		WriteArtifactCatalogRecord(artifact, catalogError);
	}
}
