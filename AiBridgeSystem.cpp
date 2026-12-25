/*
Interview Review Notes / 面接レビュー注釈
JP: AI Bridge のライブ観測・コマンド入口です。デモではゲーム内 Editor 操作と結果フィードバックをここで接続します。
EN: AI Bridge live observation and command ingress. Demos use this path to connect in-game editor actions with feedback.
Focus: AI Bridge live command and observation path.
*/

#include "AiBridgeSystem.h"
#include "AiBridgeJsonlCursor.h"

#include <Windows.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
	// Process-wide identity allocation: two Bridge instances created in the same
	// millisecond must not share a producer namespace in one Host-owned journal.
	std::atomic<uint64_t> gDataProducerGeneration{ 0 };
	std::string WideToUtf8(const std::wstring& value) {
		if (value.empty()) {
			return {};
		}
		const int sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0, nullptr, nullptr);
		if (sizeNeeded <= 0) {
			return {};
		}
		std::string result(static_cast<size_t>(sizeNeeded), '\0');
		WideCharToMultiByte(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), result.data(), sizeNeeded, nullptr, nullptr);
		return result;
	}

	std::string ToLowerAscii(std::string value) {
		for (char& c : value) {
			if (c >= 'A' && c <= 'Z') {
				c = static_cast<char>(c - 'A' + 'a');
			}
		}
		return value;
	}

	std::string TrimAscii(const std::string& value) {
		size_t begin = 0;
		while (begin < value.size() && static_cast<unsigned char>(value[begin]) <= ' ') {
			++begin;
		}
		size_t end = value.size();
		while (end > begin && static_cast<unsigned char>(value[end - 1]) <= ' ') {
			--end;
		}
		return value.substr(begin, end - begin);
	}

	bool ExtractJsonString(const std::string& line, const char* key, std::string& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t colon = line.find(':', keyPos + quotedKey.size());
		if (colon == std::string::npos) {
			return false;
		}
		size_t quote = line.find('"', colon + 1);
		if (quote == std::string::npos) {
			return false;
		}
		std::string result;
		bool escaped = false;
		for (size_t i = quote + 1; i < line.size(); ++i) {
			const char c = line[i];
			if (escaped) {
				switch (c) {
				case 'n': result.push_back('\n'); break;
				case 'r': result.push_back('\r'); break;
				case 't': result.push_back('\t'); break;
				default: result.push_back(c); break;
				}
				escaped = false;
				continue;
			}
			if (c == '\\') {
				escaped = true;
				continue;
			}
			if (c == '"') {
				outValue = result;
				return true;
			}
			result.push_back(c);
		}
		return false;
	}

	bool ExtractJsonBool(const std::string& line, const char* key, bool& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t colon = line.find(':', keyPos + quotedKey.size());
		if (colon == std::string::npos) {
			return false;
		}
		size_t begin = colon + 1;
		while (begin < line.size() && static_cast<unsigned char>(line[begin]) <= ' ') {
			++begin;
		}
		const std::string tail = ToLowerAscii(line.substr(begin, 5));
		if (tail.rfind("true", 0) == 0 || tail.rfind("1", 0) == 0) {
			outValue = true;
			return true;
		}
		if (tail.rfind("false", 0) == 0 || tail.rfind("0", 0) == 0) {
			outValue = false;
			return true;
		}
		return false;
	}

	bool ExtractJsonFloat(const std::string& line, const char* key, float& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t colon = line.find(':', keyPos + quotedKey.size());
		if (colon == std::string::npos) {
			return false;
		}
		size_t begin = colon + 1;
		while (begin < line.size() && static_cast<unsigned char>(line[begin]) <= ' ') {
			++begin;
		}
		size_t end = begin;
		while (end < line.size()) {
			const char c = line[end];
			const bool numberChar =
				(c >= '0' && c <= '9') ||
				c == '-' ||
				c == '+' ||
				c == '.' ||
				c == 'e' ||
				c == 'E';
			if (!numberChar) {
				break;
			}
			++end;
		}
		if (end == begin) {
			return false;
		}
		std::istringstream stream(line.substr(begin, end - begin));
		float value = 0.0f;
		if (!(stream >> value)) {
			return false;
		}
		outValue = value;
		return true;
	}

	bool ExtractJsonUint32(const std::string& line, const char* key, uint32_t& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t colon = line.find(':', keyPos + quotedKey.size());
		if (colon == std::string::npos) {
			return false;
		}
		size_t begin = colon + 1;
		while (begin < line.size() && static_cast<unsigned char>(line[begin]) <= ' ') {
			++begin;
		}
		size_t end = begin;
		while (end < line.size() && line[end] >= '0' && line[end] <= '9') {
			++end;
		}
		if (end == begin) {
			return false;
		}
		std::istringstream stream(line.substr(begin, end - begin));
		uint64_t value = 0;
		if (!(stream >> value) || value > 0xffffffffull) {
			return false;
		}
		outValue = static_cast<uint32_t>(value);
		return true;
	}

	bool ExtractJsonFloatArray2(const std::string& line, const char* key, DirectX::XMFLOAT2& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t open = line.find('[', keyPos + quotedKey.size());
		size_t close = line.find(']', open == std::string::npos ? keyPos : open);
		if (open == std::string::npos || close == std::string::npos || close <= open) {
			return false;
		}
		std::string values = line.substr(open + 1, close - open - 1);
		std::replace(values.begin(), values.end(), ',', ' ');
		std::istringstream stream(values);
		float x = 0.0f;
		float y = 0.0f;
		if (!(stream >> x >> y)) {
			return false;
		}
		outValue = { x, y };
		return true;
	}

	bool ExtractJsonFloatArray3(const std::string& line, const char* key, DirectX::XMFLOAT3& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t open = line.find('[', keyPos + quotedKey.size());
		size_t close = line.find(']', open == std::string::npos ? keyPos : open);
		if (open == std::string::npos || close == std::string::npos || close <= open) {
			return false;
		}
		std::string values = line.substr(open + 1, close - open - 1);
		std::replace(values.begin(), values.end(), ',', ' ');
		std::istringstream stream(values);
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		if (!(stream >> x >> y >> z)) {
			return false;
		}
		outValue = { x, y, z };
		return true;
	}

	bool ExtractJsonFloatArray4(const std::string& line, const char* key, DirectX::XMFLOAT4& outValue) {
		const std::string quotedKey = std::string("\"") + key + "\"";
		size_t keyPos = line.find(quotedKey);
		if (keyPos == std::string::npos) {
			return false;
		}
		size_t open = line.find('[', keyPos + quotedKey.size());
		size_t close = line.find(']', open == std::string::npos ? keyPos : open);
		if (open == std::string::npos || close == std::string::npos || close <= open) {
			return false;
		}
		std::string values = line.substr(open + 1, close - open - 1);
		std::replace(values.begin(), values.end(), ',', ' ');
		std::istringstream stream(values);
		float x = 0.0f;
		float y = 0.0f;
		float z = 0.0f;
		float w = 1.0f;
		if (!(stream >> x >> y >> z)) {
			return false;
		}
		stream >> w;
		outValue = { x, y, z, w };
		return true;
	}

	uint64_t FileSizeOrZero(const std::wstring& path) {
		std::error_code ec;
		const uintmax_t size = std::filesystem::file_size(std::filesystem::path(path), ec);
		return ec ? 0ull : static_cast<uint64_t>(size);
	}

	uint64_t UnixMillisecondsNow() {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	}

	const char* BridgeCommandBaseAccessLevel(AiBridgeCommandType type) {
		switch (type) {
		case AiBridgeCommandType::Ping:
		case AiBridgeCommandType::EditorInspectSelection:
		case AiBridgeCommandType::AiNativeDescribe:
		case AiBridgeCommandType::AiNativeInvoke:
		case AiBridgeCommandType::AiNativePoll:
		case AiBridgeCommandType::AiNativeCancel:
			return "ReadOnly";
		case AiBridgeCommandType::EditorSetObserverCamera:
		case AiBridgeCommandType::RenderDiagnoseRoiLightingColor:
		case AiBridgeCommandType::SetRuntimeFrameFreeze:
			return "CaptureOnly";
		case AiBridgeCommandType::EditorVfxPreviewDraftTemporary:
			return "DraftPreview";
		case AiBridgeCommandType::EditorSpawnTemporaryPrimitive:
		case AiBridgeCommandType::EditorSelectEntity:
		case AiBridgeCommandType::EditorTranslateSelectedTemporary:
		case AiBridgeCommandType::EditorSetSelectedTemporaryTransform:
		case AiBridgeCommandType::EditorCreateTemporaryBox:
		case AiBridgeCommandType::EditorSetTemporaryObjectTransform:
		case AiBridgeCommandType::EditorSetCameraView:
		case AiBridgeCommandType::EditorInspectTemporaryObjects:
		case AiBridgeCommandType::EditorResetTemporaryObjects:
		case AiBridgeCommandType::IsekaiDraftOverworldNode:
		case AiBridgeCommandType::IsekaiDraftBuildingBlock:
		case AiBridgeCommandType::IsekaiClearDrafts:
			return "TemporarySceneMutation";
		case AiBridgeCommandType::Unknown:
			return "ProductionMutationBlocked";
		default:
			return "DebugMutationLocal";
		}
	}

	bool BridgeCommandRuntimeMutation(AiBridgeCommandType type) {
		switch (type) {
		case AiBridgeCommandType::Ping:
		case AiBridgeCommandType::EditorInspectSelection:
		case AiBridgeCommandType::AiNativeDescribe:
		case AiBridgeCommandType::AiNativeInvoke:
		case AiBridgeCommandType::AiNativePoll:
		case AiBridgeCommandType::AiNativeCancel:
		case AiBridgeCommandType::EditorSetObserverCamera:
		case AiBridgeCommandType::RenderDiagnoseRoiLightingColor:
		case AiBridgeCommandType::SetRuntimeFrameFreeze:
		case AiBridgeCommandType::Unknown:
			return false;
		default:
			return true;
		}
	}

	bool BridgeCommandRuntimeMutation(const AiBridgeCommand& command) {
		if (command.type == AiBridgeCommandType::AiNativeInvoke) {
			const std::string access = ToLowerAscii(command.requestedAccess);
			return access == "sessiondraft" || access == "productionmutation";
		}
		return BridgeCommandRuntimeMutation(command.type);
	}

	const char* BridgeCommandAccessLevel(const AiBridgeCommand& command) {
		if (command.type == AiBridgeCommandType::Unknown) {
			return "ProductionMutationBlocked";
		}
		if (BridgeCommandRuntimeMutation(command) && command.hasAllowMutation && !command.allowMutation) {
			return "ProductionMutationBlocked";
		}
		if (command.type == AiBridgeCommandType::AiNativeInvoke) {
			const std::string access = ToLowerAscii(command.requestedAccess);
			if (access == "captureonly") return "CaptureOnly";
			if (access == "sessiondraft") return "SessionDraft";
			if (access == "productionmutation") return "ProductionMutationBlocked";
			return "ReadOnly";
		}
		if (command.type == AiBridgeCommandType::EditorVfxPreviewDraftTemporary && !command.outputPath.empty()) {
			return "PersistentDraftWrite";
		}
		return BridgeCommandBaseAccessLevel(command.type);
	}

	bool BridgeCommandDebugMutation(AiBridgeCommandType type) {
		return std::string(BridgeCommandBaseAccessLevel(type)) == "DebugMutationLocal";
	}

	bool BridgeCommandDebugMutation(const AiBridgeCommand& command) {
		return command.type == AiBridgeCommandType::AiNativeInvoke
			? false
			: BridgeCommandDebugMutation(command.type);
	}

	bool ShouldSafetyBlockBridgeCommand(const AiBridgeCommand& command) {
		if (command.type == AiBridgeCommandType::AiNativeInvoke &&
			ToLowerAscii(command.requestedAccess) == "productionmutation") {
			return true;
		}
		return BridgeCommandRuntimeMutation(command) && command.hasAllowMutation && !command.allowMutation;
	}

	AiLifecycleRequestView BridgeLifecycleViewFromCommand(const AiBridgeCommand& command) {
		AiLifecycleRequestView view = {};
		view.commandId = command.lifecycleId;
		view.lifecycleSequence = command.lifecycleId;
		view.createdAtUnixMs = command.lifecycleCreatedAtUnixMs;
		view.timeoutBudgetMs = command.lifecycleTimeoutBudgetMs;
		view.timeoutAtUnixMs = command.lifecycleTimeoutAtUnixMs;
		view.requestId = command.requestId;
		view.correlationId = command.correlationId;
		view.domain = "Bridge";
		view.toolOrCommand = command.command;
		view.source = "AiBridgeSystem";
		view.accessLevel = BridgeCommandAccessLevel(command);
		view.runtimeMutation = BridgeCommandRuntimeMutation(command);
		view.debugMutationCommands = BridgeCommandDebugMutation(command);
		view.localFileBridge = true;
		return view;
	}

	std::vector<AiEvidenceRef> BridgeEvidenceRefsForCommand(const AiBridgeCommand& command, bool ok, const std::string& message) {
		std::vector<AiEvidenceRef> refs;
		AiEvidenceRef raw = {};
		raw.id = "bridge:evidence:raw:" + std::to_string(command.lifecycleId);
		raw.kind = "bridge_command_jsonl";
		raw.source = "AiBridgeSystem.commands.jsonl";
		raw.semanticLayer = "command_feedback";
		raw.inlineSummary = command.raw.empty() ? "{}" : command.raw;
		raw.inlineSummaryHash = AiEvidenceStableHash(raw.inlineSummary);
		refs.push_back(raw);

		AiEvidenceRef feedback = {};
		feedback.id = "bridge:evidence:feedback:" + std::to_string(command.lifecycleId);
		feedback.kind = ok ? "bridge_command_result" : "bridge_command_rejection";
		feedback.source = "AiBridgeSystem.results.jsonl";
		feedback.semanticLayer = (command.type == AiBridgeCommandType::EditorInspectSelection ||
			command.type == AiBridgeCommandType::EditorInspectTemporaryObjects)
			? "editor_selection"
			: "command_feedback";
		feedback.inlineSummary = "{\"ok\":" + std::string(ok ? "true" : "false") +
			",\"message\":\"" + AiEvidenceEscapeJson(message) + "\"}";
		feedback.inlineSummaryHash = AiEvidenceStableHash(feedback.inlineSummary);
		refs.push_back(feedback);
		return refs;
	}

	std::vector<AiResultRef> BridgeResultRefsForCommand(const AiBridgeCommand& command, bool ok, const std::string& message, bool safetyBlocked) {
		AiResultRef result = {};
		result.id = "bridge:result:" + std::to_string(command.lifecycleId);
	result.status = ok ? "Ok" : (safetyBlocked ? "SafetyBlocked" : "Rejected");
	result.payloadInlineSummary = "{\"requestId\":\"" + AiEvidenceEscapeJson(command.requestId) +
		"\",\"correlationId\":\"" + AiEvidenceEscapeJson(command.correlationId) +
		"\",\"accessLevel\":\"" + AiEvidenceEscapeJson(BridgeCommandAccessLevel(command)) +
		"\",\"ok\":" + std::string(ok ? "true" : "false") +
		",\"message\":\"" + AiEvidenceEscapeJson(message) + "\"}";
		result.payloadInlineSummaryHash = AiEvidenceStableHash(result.payloadInlineSummary);
		return { result };
	}

	std::vector<std::string> BridgeSemanticLayersForCommand(const AiBridgeCommand& command) {
		if (command.type == AiBridgeCommandType::EditorInspectSelection ||
			command.type == AiBridgeCommandType::EditorInspectTemporaryObjects) {
			return { "editor_selection", "system_state", "command_feedback" };
		}
		if (command.type == AiBridgeCommandType::EditorVfxPreviewDraftTemporary) {
			return { "vfx_parameter", "visual", "command_feedback" };
		}
		if (command.type == AiBridgeCommandType::IsekaiDraftOverworldNode ||
			command.type == AiBridgeCommandType::IsekaiDraftBuildingBlock ||
			command.type == AiBridgeCommandType::IsekaiClearDrafts) {
			return { "isekai_authoring", "temporary_scene_content", "command_feedback", "system_state" };
		}
		if (command.type == AiBridgeCommandType::EditorSetObserverCamera ||
			command.type == AiBridgeCommandType::EditorSetCameraView) {
			return { "visual", "camera_control", "command_feedback" };
		}
		if (command.type == AiBridgeCommandType::RenderDiagnoseRoiLightingColor) {
			return { "visual_evidence", "render_diagnosis", "command_feedback" };
		}
		if (command.type == AiBridgeCommandType::SetRuntimeFrameFreeze) {
			return { "system_state", "visual_evidence", "command_feedback" };
		}
		return { "command_feedback", "system_state" };
	}

	std::vector<AiAttributionItem> BridgeAttributionForCommand(const AiBridgeCommand& command, bool ok) {
		std::vector<AiAttributionItem> items;
		items.push_back({ "command_jsonl", "supported", "bridge command line was parsed with request/correlation fallback", { "bridge:evidence:raw:" + std::to_string(command.lifecycleId) } });
		items.push_back({ "bridge_feedback", ok ? "supported" : "blocked_or_rejected", "bridge result feedback was written without claiming production transport", { "bridge:evidence:feedback:" + std::to_string(command.lifecycleId) } });
		items.push_back({ "bridge_access_level", "supported", std::string("classified as ") + BridgeCommandAccessLevel(command), { "bridge:evidence:raw:" + std::to_string(command.lifecycleId), "bridge:evidence:feedback:" + std::to_string(command.lifecycleId) } });
		if (BridgeCommandRuntimeMutation(command)) {
			items.push_back({ "runtime_mutation_policy", command.hasAllowMutation && !command.allowMutation ? "blocked" : "local_demo_only", "mutation-capable bridge commands are local demo commands, not production transport", { "bridge:evidence:raw:" + std::to_string(command.lifecycleId) } });
		}
		return items;
	}

	AiSafetyDecision BridgeSafetyDecisionForCommand(const AiBridgeCommand& command, bool ok, bool safetyBlocked) {
		AiSafetyDecision decision = {};
		const std::string accessLevel = BridgeCommandAccessLevel(command);
		decision.localFileBridge = true;
		decision.runtimeMutation = BridgeCommandRuntimeMutation(command) && !safetyBlocked;
		decision.debugMutationCommands = BridgeCommandDebugMutation(command) && !safetyBlocked;
		if (safetyBlocked) {
			decision.decision = "safety_blocked_bridge_mutation";
			decision.reason = "allowMutation=false blocked " + accessLevel + " before Scene execution";
			decision.runtimeMutation = false;
			decision.debugMutationCommands = false;
		}
		else if (!ok) {
			decision.decision = command.type == AiBridgeCommandType::Unknown ? "rejected_unknown_bridge_command" : "bridge_command_rejected_feedback";
			decision.reason = command.type == AiBridgeCommandType::Unknown ? "unknown local bridge command" : "bridge command returned non-ok feedback";
		}
		else {
			if (accessLevel == "TemporarySceneMutation") {
				decision.decision = "allowed_temporary_scene_mutation_no_save";
				decision.reason = "temporary editor scene command completed without save/original asset overwrite";
			}
			else if (accessLevel == "DraftPreview") {
				decision.decision = "allowed_draft_preview_sidecar";
				decision.reason = "draft preview completed through sidecar/no original asset overwrite path";
			}
			else if (accessLevel == "DebugMutationLocal") {
				decision.decision = "allowed_debug_mutation_local";
				decision.reason = "local debug/demo command completed without production transport";
			}
			else {
				decision.decision = "allowed_read_only_or_capture";
				decision.reason = "read-only/capture bridge command completed";
			}
		}
		return decision;
	}

	bool AppendLine(const std::wstring& path, const std::string& line) {
		std::ofstream out{ std::filesystem::path(path), std::ios::out | std::ios::app | std::ios::binary };
		if (!out) {
			return false;
		}
		out << line;
		if (line.empty() || line.back() != '\n') {
			out << '\n';
		}
		return static_cast<bool>(out.flush());
	}

	// JP: ファイル bridge は JSONL を 1 行ずつ読むため、ここで小さな allowlist
	//     parser に落とします。未知 command は Unknown のまま Scene 側で拒否します。
	// EN: The file bridge consumes JSONL one line at a time. This parser maps
	//     only known commands; unknown commands stay Unknown and are rejected later.
	AiBridgeCommand ParseCommandLine(const std::string& line) {
		AiBridgeCommand command = {};
		command.raw = TrimAscii(line);
		ExtractJsonString(command.raw, "cmd", command.command);
		if (command.command.empty()) {
			ExtractJsonString(command.raw, "command", command.command);
		}
		ExtractJsonString(command.raw, "requestId", command.requestId);
		if (command.requestId.empty()) {
			ExtractJsonString(command.raw, "request_id", command.requestId);
		}
		ExtractJsonString(command.raw, "correlationId", command.correlationId);
		if (command.correlationId.empty()) {
			ExtractJsonString(command.raw, "correlation_id", command.correlationId);
		}
		ExtractJsonString(command.raw, "aiIntent", command.aiIntent);
		if (command.aiIntent.empty()) {
			ExtractJsonString(command.raw, "ai_intent", command.aiIntent);
		}
		if (command.aiIntent.empty()) {
			ExtractJsonString(command.raw, "intent", command.aiIntent);
		}
		ExtractJsonString(command.raw, "action", command.action);
		if (command.action.empty()) {
			ExtractJsonString(command.raw, "playerAction", command.action);
		}
		if (command.action.empty()) {
			ExtractJsonString(command.raw, "player_action", command.action);
		}
		ExtractJsonString(command.raw, "selector", command.selector);
		ExtractJsonString(command.raw, "sourcePath", command.sourcePath);
		if (command.sourcePath.empty()) {
			ExtractJsonString(command.raw, "source_path", command.sourcePath);
		}
		ExtractJsonString(command.raw, "outputPath", command.outputPath);
		if (command.outputPath.empty()) {
			ExtractJsonString(command.raw, "output_path", command.outputPath);
		}
		ExtractJsonString(command.raw, "profile", command.profile);
		ExtractJsonString(command.raw, "previewMode", command.editorPreviewMode);
		ExtractJsonString(command.raw, "userQuestion", command.userQuestion);
		if (command.userQuestion.empty()) {
			ExtractJsonString(command.raw, "user_question", command.userQuestion);
		}
		ExtractJsonString(command.raw, "draftKind", command.draftKind);
		if (command.draftKind.empty()) {
			ExtractJsonString(command.raw, "draft_kind", command.draftKind);
		}
		if (command.draftKind.empty()) {
			ExtractJsonString(command.raw, "kind", command.draftKind);
		}
		ExtractJsonString(command.raw, "displayName", command.displayName);
		if (command.displayName.empty()) {
			ExtractJsonString(command.raw, "display_name", command.displayName);
		}
		if (command.displayName.empty()) {
			ExtractJsonString(command.raw, "name", command.displayName);
		}
		ExtractJsonString(command.raw, "blockId", command.blockId);
		if (command.blockId.empty()) {
			ExtractJsonString(command.raw, "block_id", command.blockId);
		}
		ExtractJsonString(command.raw, "contractVersion", command.contractVersion);
		if (command.contractVersion.empty()) ExtractJsonString(command.raw, "contract_version", command.contractVersion);
		ExtractJsonString(command.raw, "capabilityId", command.capabilityId);
		if (command.capabilityId.empty()) ExtractJsonString(command.raw, "capability_id", command.capabilityId);
		ExtractJsonString(command.raw, "capabilityVersion", command.capabilityVersion);
		if (command.capabilityVersion.empty()) ExtractJsonString(command.raw, "capability_version", command.capabilityVersion);
		ExtractJsonString(command.raw, "method", command.method);
		ExtractJsonString(command.raw, "requestedAccess", command.requestedAccess);
		if (command.requestedAccess.empty()) ExtractJsonString(command.raw, "requested_access", command.requestedAccess);
		ExtractJsonString(command.raw, "sessionId", command.sessionId);
		if (command.sessionId.empty()) ExtractJsonString(command.raw, "session_id", command.sessionId);
		ExtractJsonString(command.raw, "transactionId", command.transactionId);
		if (command.transactionId.empty()) ExtractJsonString(command.raw, "transaction_id", command.transactionId);
		ExtractJsonString(command.raw, "payloadJson", command.payloadJson);
		if (command.payloadJson.empty()) ExtractJsonString(command.raw, "payload_json", command.payloadJson);
		const std::string normalized = ToLowerAscii(command.command);
		if (normalized == "ping") {
			command.type = AiBridgeCommandType::Ping;
		}
		else if (normalized == "kill_player") {
			command.type = AiBridgeCommandType::KillPlayer;
		}
		else if (normalized == "respawn_player") {
			command.type = AiBridgeCommandType::RespawnPlayer;
		}
		else if (normalized == "reset_combat") {
			command.type = AiBridgeCommandType::ResetCombat;
		}
		else if (normalized == "reload_combat_data") {
			command.type = AiBridgeCommandType::ReloadCombatData;
		}
		else if (normalized == "set_debug_ui_visible") {
			command.type = AiBridgeCommandType::SetDebugUiVisible;
		}
		else if (normalized == "teleport_player") {
			command.type = AiBridgeCommandType::TeleportPlayer;
		}
		else if (normalized == "set_player_input_intent" || normalized == "move_player_intent") {
			command.type = AiBridgeCommandType::SetPlayerInputIntent;
		}
		else if (normalized == "move_player_to_point" || normalized == "move_to_point") {
			command.type = AiBridgeCommandType::MovePlayerToPoint;
		}
		else if (normalized == "circle_player_anchor" || normalized == "circle_anchor") {
			command.type = AiBridgeCommandType::CirclePlayerAnchor;
		}
		else if (normalized == "clear_player_intent" || normalized == "clear_player_input_intent") {
			command.type = AiBridgeCommandType::ClearPlayerIntent;
		}
		else if (normalized == "perform_player_action" ||
			normalized == "player_action_intent" ||
			normalized == "tap_player_action") {
			command.type = AiBridgeCommandType::PerformPlayerAction;
		}
		else if (normalized == "set_editor_mode" || normalized == "editor_set_mode") {
			command.type = AiBridgeCommandType::SetEditorMode;
		}
		else if (normalized == "set_runtime_frame_freeze" ||
			normalized == "runtime_frame_freeze" ||
			normalized == "freeze_runtime_frame") {
			command.type = AiBridgeCommandType::SetRuntimeFrameFreeze;
		}
		else if (normalized == "editor_spawn_temporary_primitive" ||
			normalized == "editor_spawn_temp_primitive" ||
			normalized == "editor_spawn_temp_cube") {
			command.type = AiBridgeCommandType::EditorSpawnTemporaryPrimitive;
		}
		else if (normalized == "editor_create_temporary_box") {
			command.type = AiBridgeCommandType::EditorCreateTemporaryBox;
		}
		else if (normalized == "editor_select_entity") {
			command.type = AiBridgeCommandType::EditorSelectEntity;
		}
		else if (normalized == "editor_translate_selected_temporary" ||
			normalized == "editor_nudge_selected_temporary" ||
			normalized == "editor_move_selected_temporary") {
			command.type = AiBridgeCommandType::EditorTranslateSelectedTemporary;
		}
		else if (normalized == "editor_set_selected_temporary_transform" ||
			normalized == "editor_set_temp_transform" ||
			normalized == "editor_correct_temp_transform") {
			command.type = AiBridgeCommandType::EditorSetSelectedTemporaryTransform;
		}
		else if (normalized == "editor_set_temporary_object_transform") {
			command.type = AiBridgeCommandType::EditorSetTemporaryObjectTransform;
		}
		else if (normalized == "editor_inspect_selection") {
			command.type = AiBridgeCommandType::EditorInspectSelection;
		}
		else if (normalized == "editor_inspect_temporary_objects") {
			command.type = AiBridgeCommandType::EditorInspectTemporaryObjects;
		}
		else if (normalized == "editor_set_observer_camera" ||
			normalized == "editor_observer_camera" ||
			normalized == "editor_camera_view" ||
			normalized == "editor_frame_vfx_preview_camera") {
			command.type = AiBridgeCommandType::EditorSetObserverCamera;
		}
		else if (normalized == "editor_set_camera_view") {
			command.type = AiBridgeCommandType::EditorSetCameraView;
		}
		else if (normalized == "editor_reset_temporary_objects") {
			command.type = AiBridgeCommandType::EditorResetTemporaryObjects;
		}
		else if (normalized == "editor_vfx_preview_draft_temporary" ||
			normalized == "editor_vfx_preview_temp_draft" ||
			normalized == "editor_preview_vfx_draft") {
			command.type = AiBridgeCommandType::EditorVfxPreviewDraftTemporary;
		}
		else if (normalized == "isekai_draft_overworld_node" ||
			normalized == "isekai_add_overworld_node" ||
			normalized == "isekai_draft_poi" ||
			normalized == "isekai_draft_town") {
			command.type = AiBridgeCommandType::IsekaiDraftOverworldNode;
		}
		else if (normalized == "isekai_draft_building_block" ||
			normalized == "isekai_add_building_block" ||
			normalized == "isekai_draft_block") {
			command.type = AiBridgeCommandType::IsekaiDraftBuildingBlock;
		}
		else if (normalized == "isekai_clear_drafts" ||
			normalized == "isekai_reset_drafts" ||
			normalized == "isekai_clear_temporary_drafts") {
			command.type = AiBridgeCommandType::IsekaiClearDrafts;
		}
		else if (normalized == "render_diagnose_roi_lighting_color" ||
			normalized == "diagnose_roi_lighting_color" ||
			normalized == "render_diagnose_roi") {
			command.type = AiBridgeCommandType::RenderDiagnoseRoiLightingColor;
		}
		else if (normalized == "ai_native_describe" || normalized == "ainative_describe") {
			command.type = AiBridgeCommandType::AiNativeDescribe;
		}
		else if (normalized == "ai_native_invoke" || normalized == "ainative_invoke") {
			command.type = AiBridgeCommandType::AiNativeInvoke;
		}
		else if (normalized == "ai_native_poll" || normalized == "ainative_poll") {
			command.type = AiBridgeCommandType::AiNativePoll;
		}
		else if (normalized == "ai_native_cancel" || normalized == "ainative_cancel") {
			command.type = AiBridgeCommandType::AiNativeCancel;
		}
		ExtractJsonString(command.raw, "targetRequestId", command.targetRequestId);
		if (command.targetRequestId.empty()) ExtractJsonString(command.raw, "target_request_id", command.targetRequestId);
		bool value = false;
		if (ExtractJsonBool(command.raw, "value", value)) {
			command.boolValue = value;
			command.hasBoolValue = true;
		}
		if (ExtractJsonBool(command.raw, "reviveEnemies", value) || ExtractJsonBool(command.raw, "revive_enemies", value)) {
			command.reviveEnemies = value;
		}
		if (ExtractJsonBool(command.raw, "allowMutation", value) || ExtractJsonBool(command.raw, "allow_mutation", value)) {
			command.allowMutation = value;
			command.hasAllowMutation = true;
		}
		command.hasEntityId = ExtractJsonUint32(command.raw, "entityId", command.entityId) ||
			ExtractJsonUint32(command.raw, "entity_id", command.entityId);
		command.hasEmitterIndex = ExtractJsonUint32(command.raw, "emitterIndex", command.emitterIndex) ||
			ExtractJsonUint32(command.raw, "emitter_index", command.emitterIndex);
		command.hasRoi =
			(ExtractJsonUint32(command.raw, "roiX", command.roiX) ||
				ExtractJsonUint32(command.raw, "roi_x", command.roiX) ||
				ExtractJsonUint32(command.raw, "x", command.roiX)) &&
			(ExtractJsonUint32(command.raw, "roiY", command.roiY) ||
				ExtractJsonUint32(command.raw, "roi_y", command.roiY) ||
				ExtractJsonUint32(command.raw, "y", command.roiY)) &&
			(ExtractJsonUint32(command.raw, "roiWidth", command.roiWidth) ||
				ExtractJsonUint32(command.raw, "roi_width", command.roiWidth) ||
				ExtractJsonUint32(command.raw, "width", command.roiWidth)) &&
			(ExtractJsonUint32(command.raw, "roiHeight", command.roiHeight) ||
				ExtractJsonUint32(command.raw, "roi_height", command.roiHeight) ||
				ExtractJsonUint32(command.raw, "height", command.roiHeight));
		command.hasPosition = ExtractJsonFloatArray3(command.raw, "position", command.position);
		command.hasLookAt = ExtractJsonFloatArray3(command.raw, "lookAt", command.lookAt) ||
			ExtractJsonFloatArray3(command.raw, "look_at", command.lookAt);
		command.hasCameraPosition = ExtractJsonFloatArray3(command.raw, "cameraPosition", command.cameraPosition) ||
			ExtractJsonFloatArray3(command.raw, "camera_position", command.cameraPosition);
		command.hasViewDirection = ExtractJsonFloatArray3(command.raw, "viewDirection", command.viewDirection) ||
			ExtractJsonFloatArray3(command.raw, "view_direction", command.viewDirection);
		command.hasDeltaPosition = ExtractJsonFloatArray3(command.raw, "deltaPosition", command.deltaPosition) ||
			ExtractJsonFloatArray3(command.raw, "delta_position", command.deltaPosition) ||
			ExtractJsonFloatArray3(command.raw, "delta", command.deltaPosition);
		command.hasRotationEulerRadians = ExtractJsonFloatArray3(command.raw, "rotationEulerRadians", command.rotationEulerRadians) ||
			ExtractJsonFloatArray3(command.raw, "rotation_euler_radians", command.rotationEulerRadians) ||
			ExtractJsonFloatArray3(command.raw, "rotationEuler", command.rotationEulerRadians) ||
			ExtractJsonFloatArray3(command.raw, "rotation", command.rotationEulerRadians);
		command.hasScale = ExtractJsonFloatArray3(command.raw, "scale", command.scale);
		command.hasMoveAxis = ExtractJsonFloatArray2(command.raw, "moveAxis", command.moveAxis) ||
			ExtractJsonFloatArray2(command.raw, "move_axis", command.moveAxis);
		DirectX::XMFLOAT3 point3 = {};
		if (ExtractJsonFloatArray2(command.raw, "targetXZ", command.targetXZ) ||
			ExtractJsonFloatArray2(command.raw, "target_xz", command.targetXZ)) {
			command.hasTargetXZ = true;
		}
		else if (ExtractJsonFloatArray3(command.raw, "targetPosition", point3) ||
			ExtractJsonFloatArray3(command.raw, "target_position", point3) ||
			ExtractJsonFloatArray3(command.raw, "target", point3)) {
			command.targetXZ = { point3.x, point3.z };
			command.hasTargetXZ = true;
		}
		else if (ExtractJsonFloatArray2(command.raw, "target", command.targetXZ)) {
			command.hasTargetXZ = true;
		}
		if (ExtractJsonFloatArray2(command.raw, "anchorXZ", command.anchorXZ) ||
			ExtractJsonFloatArray2(command.raw, "anchor_xz", command.anchorXZ)) {
			command.hasAnchorXZ = true;
		}
		else if (ExtractJsonFloatArray3(command.raw, "anchorPosition", point3) ||
			ExtractJsonFloatArray3(command.raw, "anchor_position", point3) ||
			ExtractJsonFloatArray3(command.raw, "anchor", point3)) {
			command.anchorXZ = { point3.x, point3.z };
			command.hasAnchorXZ = true;
		}
		else if (ExtractJsonFloatArray2(command.raw, "anchor", command.anchorXZ)) {
			command.hasAnchorXZ = true;
		}
		if (ExtractJsonBool(command.raw, "sprint", value)) {
			command.sprint = value;
			command.hasSprint = true;
		}
		if (ExtractJsonBool(command.raw, "interactHeld", value)) {
			command.interactHeld = value;
			command.hasInteractHeld = true;
		}
		if (ExtractJsonBool(command.raw, "clockwise", value)) {
			command.clockwise = value;
			command.hasClockwise = true;
		}
		float durationSeconds = 0.0f;
		if (ExtractJsonFloat(command.raw, "durationSeconds", durationSeconds) ||
			ExtractJsonFloat(command.raw, "duration", durationSeconds)) {
			command.durationSeconds = durationSeconds;
			command.hasDurationSeconds = true;
		}
		float scalar = 0.0f;
		if (ExtractJsonFloat(command.raw, "radius", scalar)) {
			command.radius = scalar;
			command.hasRadius = true;
		}
		if (ExtractJsonFloat(command.raw, "distance", scalar) ||
			ExtractJsonFloat(command.raw, "orbitDistance", scalar) ||
			ExtractJsonFloat(command.raw, "orbit_distance", scalar)) {
			command.radius = scalar;
			command.hasRadius = true;
		}
		if (ExtractJsonFloat(command.raw, "stopDistance", scalar) ||
			ExtractJsonFloat(command.raw, "stop_distance", scalar)) {
			command.stopDistance = scalar;
			command.hasStopDistance = true;
		}
		if (ExtractJsonFloat(command.raw, "emissiveScale", scalar) ||
			ExtractJsonFloat(command.raw, "emissive_scale", scalar)) {
			command.emissiveScale = scalar;
			command.hasEmissiveScale = true;
		}
		if (ExtractJsonFloat(command.raw, "bloomScale", scalar) ||
			ExtractJsonFloat(command.raw, "bloom_scale", scalar)) {
			command.bloomScale = scalar;
			command.hasBloomScale = true;
		}
		if (ExtractJsonFloat(command.raw, "sizeScale", scalar) ||
			ExtractJsonFloat(command.raw, "size_scale", scalar)) {
			command.sizeScale = scalar;
			command.hasSizeScale = true;
		}
		if (ExtractJsonFloat(command.raw, "burstScale", scalar) ||
			ExtractJsonFloat(command.raw, "burst_scale", scalar)) {
			command.burstScale = scalar;
			command.hasBurstScale = true;
		}
		if (ExtractJsonString(command.raw, "shapeOverride", command.shapeOverride) ||
			ExtractJsonString(command.raw, "shape", command.shapeOverride) ||
			ExtractJsonString(command.raw, "particleShape", command.shapeOverride) ||
			ExtractJsonString(command.raw, "particle_shape", command.shapeOverride)) {
			command.hasShapeOverride = true;
		}
		if (ExtractJsonString(command.raw, "facingOverride", command.facingOverride) ||
			ExtractJsonString(command.raw, "facing", command.facingOverride) ||
			ExtractJsonString(command.raw, "facingMode", command.facingOverride) ||
			ExtractJsonString(command.raw, "facing_mode", command.facingOverride)) {
			command.hasFacingOverride = true;
		}
		if (ExtractJsonString(command.raw, "blendOverride", command.blendOverride) ||
			ExtractJsonString(command.raw, "blend", command.blendOverride) ||
			ExtractJsonString(command.raw, "blendMode", command.blendOverride) ||
			ExtractJsonString(command.raw, "blend_mode", command.blendOverride)) {
			command.hasBlendOverride = true;
		}
		if (ExtractJsonString(command.raw, "sortOverride", command.sortOverride) ||
			ExtractJsonString(command.raw, "sort", command.sortOverride) ||
			ExtractJsonString(command.raw, "sortMode", command.sortOverride) ||
			ExtractJsonString(command.raw, "sort_mode", command.sortOverride)) {
			command.hasSortOverride = true;
		}
		command.hasColorTint = ExtractJsonFloatArray4(command.raw, "colorTint", command.colorTint) ||
			ExtractJsonFloatArray4(command.raw, "color_tint", command.colorTint) ||
			ExtractJsonFloatArray4(command.raw, "particleColor", command.colorTint) ||
			ExtractJsonFloatArray4(command.raw, "particle_color", command.colorTint);
		if (ExtractJsonFloat(command.raw, "spawnRate", scalar) || ExtractJsonFloat(command.raw, "spawn_rate", scalar)) { command.spawnRate = scalar; command.hasSpawnRate = true; }
		if (ExtractJsonFloat(command.raw, "vfxDuration", scalar) || ExtractJsonFloat(command.raw, "vfx_duration", scalar)) { command.vfxDuration = scalar; command.hasVfxDuration = true; }
		if (ExtractJsonFloat(command.raw, "lifetimeMin", scalar) || ExtractJsonFloat(command.raw, "lifetime_min", scalar)) { command.lifetimeMin = scalar; command.hasLifetimeMin = true; }
		if (ExtractJsonFloat(command.raw, "lifetimeMax", scalar) || ExtractJsonFloat(command.raw, "lifetime_max", scalar)) { command.lifetimeMax = scalar; command.hasLifetimeMax = true; }
		if (ExtractJsonFloat(command.raw, "velocityMin", scalar) || ExtractJsonFloat(command.raw, "velocity_min", scalar)) { command.velocityMin = scalar; command.hasVelocityMin = true; }
		if (ExtractJsonFloat(command.raw, "velocityMax", scalar) || ExtractJsonFloat(command.raw, "velocity_max", scalar)) { command.velocityMax = scalar; command.hasVelocityMax = true; }
		if (ExtractJsonFloat(command.raw, "velocityConeDeg", scalar) || ExtractJsonFloat(command.raw, "velocity_cone_deg", scalar)) { command.velocityConeDeg = scalar; command.hasVelocityConeDeg = true; }
		if (ExtractJsonFloat(command.raw, "gravity", scalar)) { command.gravity = scalar; command.hasGravity = true; }
		if (ExtractJsonFloat(command.raw, "drag", scalar)) { command.drag = scalar; command.hasDrag = true; }
		if (ExtractJsonFloat(command.raw, "startSize", scalar) || ExtractJsonFloat(command.raw, "start_size", scalar)) { command.startSize = scalar; command.hasStartSize = true; }
		if (ExtractJsonFloat(command.raw, "endSize", scalar) || ExtractJsonFloat(command.raw, "end_size", scalar)) { command.endSize = scalar; command.hasEndSize = true; }
		if (ExtractJsonFloat(command.raw, "aspectRatio", scalar) || ExtractJsonFloat(command.raw, "aspect_ratio", scalar)) { command.aspectRatio = scalar; command.hasAspectRatio = true; }
		if (ExtractJsonFloat(command.raw, "angularVelocity", scalar) || ExtractJsonFloat(command.raw, "angular_velocity", scalar)) { command.angularVelocity = scalar; command.hasAngularVelocity = true; }
		if (ExtractJsonFloat(command.raw, "emissive", scalar)) { command.emissive = scalar; command.hasEmissive = true; }
		if (ExtractJsonFloat(command.raw, "bloom", scalar)) { command.bloom = scalar; command.hasBloom = true; }
		if (ExtractJsonFloat(command.raw, "softness", scalar)) { command.softness = scalar; command.hasSoftness = true; }
		if (ExtractJsonFloat(command.raw, "depthFade", scalar) || ExtractJsonFloat(command.raw, "depth_fade", scalar)) { command.depthFade = scalar; command.hasDepthFade = true; }
		if (ExtractJsonFloat(command.raw, "noiseScale", scalar) || ExtractJsonFloat(command.raw, "noise_scale", scalar)) { command.noiseScale = scalar; command.hasNoiseScale = true; }
		if (ExtractJsonFloat(command.raw, "dissolve", scalar) || ExtractJsonFloat(command.raw, "dissolveStrength", scalar)) { command.dissolve = scalar; command.hasDissolve = true; }
		if (ExtractJsonFloat(command.raw, "distortion", scalar) || ExtractJsonFloat(command.raw, "distortionStrength", scalar)) { command.distortion = scalar; command.hasDistortion = true; }
		command.hasBurstCount = ExtractJsonUint32(command.raw, "burstCount", command.burstCount) ||
			ExtractJsonUint32(command.raw, "burst_count", command.burstCount);
		command.hasAtlasColumns = ExtractJsonUint32(command.raw, "atlasColumns", command.atlasColumns) ||
			ExtractJsonUint32(command.raw, "atlas_columns", command.atlasColumns);
		command.hasAtlasRows = ExtractJsonUint32(command.raw, "atlasRows", command.atlasRows) ||
			ExtractJsonUint32(command.raw, "atlas_rows", command.atlasRows);
		command.hasAtlasFrameCount = ExtractJsonUint32(command.raw, "atlasFrameCount", command.atlasFrameCount) ||
			ExtractJsonUint32(command.raw, "atlas_frame_count", command.atlasFrameCount);
		if (ExtractJsonFloat(command.raw, "flipbookFps", scalar) || ExtractJsonFloat(command.raw, "flipbook_fps", scalar)) { command.flipbookFps = scalar; command.hasFlipbookFps = true; }
		if (ExtractJsonBool(command.raw, "flipbookRandomStart", value) || ExtractJsonBool(command.raw, "flipbook_random_start", value)) { command.flipbookRandomStart = value; command.hasFlipbookRandomStart = true; }
		if (ExtractJsonBool(command.raw, "twoSided", value) || ExtractJsonBool(command.raw, "two_sided", value)) { command.twoSided = value; command.hasTwoSided = true; }
		command.hasRibbonSegments = ExtractJsonUint32(command.raw, "ribbonSegments", command.ribbonSegments) ||
			ExtractJsonUint32(command.raw, "ribbon_segments", command.ribbonSegments);
		if (ExtractJsonFloat(command.raw, "ribbonLength", scalar) || ExtractJsonFloat(command.raw, "ribbon_length", scalar)) { command.ribbonLength = scalar; command.hasRibbonLength = true; }
		if (ExtractJsonFloat(command.raw, "ribbonTaper", scalar) || ExtractJsonFloat(command.raw, "ribbon_taper", scalar)) { command.ribbonTaper = scalar; command.hasRibbonTaper = true; }
		if (ExtractJsonFloat(command.raw, "ribbonArc", scalar) || ExtractJsonFloat(command.raw, "ribbon_arc", scalar)) { command.ribbonArc = scalar; command.hasRibbonArc = true; }
		if (ExtractJsonFloat(command.raw, "ribbonNoise", scalar) || ExtractJsonFloat(command.raw, "ribbon_noise", scalar)) { command.ribbonNoise = scalar; command.hasRibbonNoise = true; }
		if (ExtractJsonFloat(command.raw, "ribbonUvScale", scalar) || ExtractJsonFloat(command.raw, "ribbon_uv_scale", scalar)) { command.ribbonUvScale = scalar; command.hasRibbonUvScale = true; }
		if (ExtractJsonBool(command.raw, "beamMode", value) || ExtractJsonBool(command.raw, "beam_mode", value)) { command.beamMode = value; command.hasBeamMode = true; }
		if (ExtractJsonFloat(command.raw, "beamLength", scalar) || ExtractJsonFloat(command.raw, "beam_length", scalar)) { command.beamLength = scalar; command.hasBeamLength = true; }
		if (ExtractJsonFloat(command.raw, "beamTangentStrength", scalar) || ExtractJsonFloat(command.raw, "beam_tangent_strength", scalar)) { command.beamTangentStrength = scalar; command.hasBeamTangentStrength = true; }
		if (ExtractJsonFloat(command.raw, "beamEndpointJitter", scalar) || ExtractJsonFloat(command.raw, "beam_endpoint_jitter", scalar) || ExtractJsonFloat(command.raw, "beamJitter", scalar)) { command.beamEndpointJitter = scalar; command.hasBeamEndpointJitter = true; }
		if (ExtractJsonBool(command.raw, "curlNoise", value) || ExtractJsonBool(command.raw, "curl_noise", value)) { command.curlNoise = value; command.hasCurlNoise = true; }
		if (ExtractJsonBool(command.raw, "vortex", value)) { command.vortex = value; command.hasVortex = true; }
		if (ExtractJsonBool(command.raw, "dynamicMaterial", value) || ExtractJsonBool(command.raw, "dynamic_material", value)) { command.dynamicMaterial = value; command.hasDynamicMaterial = true; }
		if (ExtractJsonBool(command.raw, "orbit", value)) { command.orbit = value; command.hasOrbit = true; }
		if (ExtractJsonFloat(command.raw, "curlNoiseStrength", scalar) || ExtractJsonFloat(command.raw, "curl_noise_strength", scalar)) { command.curlNoiseStrength = scalar; command.hasCurlNoiseStrength = true; }
		if (ExtractJsonFloat(command.raw, "curlNoiseFrequency", scalar) || ExtractJsonFloat(command.raw, "curl_noise_frequency", scalar)) { command.curlNoiseFrequency = scalar; command.hasCurlNoiseFrequency = true; }
		if (ExtractJsonFloat(command.raw, "vortexStrength", scalar) || ExtractJsonFloat(command.raw, "vortex_strength", scalar)) { command.vortexStrength = scalar; command.hasVortexStrength = true; }
		if (ExtractJsonFloat(command.raw, "vortexRadius", scalar) || ExtractJsonFloat(command.raw, "vortex_radius", scalar)) { command.vortexRadius = scalar; command.hasVortexRadius = true; }
		if (ExtractJsonFloat(command.raw, "orbitStrength", scalar) || ExtractJsonFloat(command.raw, "orbit_strength", scalar)) { command.orbitStrength = scalar; command.hasOrbitStrength = true; }
		if (ExtractJsonFloat(command.raw, "dynamicMaterialScale", scalar) || ExtractJsonFloat(command.raw, "dynamic_material_scale", scalar)) { command.dynamicMaterialScale = scalar; command.hasDynamicMaterialScale = true; }
		command.hasVfxLocalOffset = ExtractJsonFloatArray3(command.raw, "vfxLocalOffset", command.vfxLocalOffset) ||
			ExtractJsonFloatArray3(command.raw, "vfx_local_offset", command.vfxLocalOffset) ||
			ExtractJsonFloatArray3(command.raw, "localOffset", command.vfxLocalOffset);
		command.hasVfxLocalJitter = ExtractJsonFloatArray3(command.raw, "vfxLocalJitter", command.vfxLocalJitter) ||
			ExtractJsonFloatArray3(command.raw, "vfx_local_jitter", command.vfxLocalJitter) ||
			ExtractJsonFloatArray3(command.raw, "localJitter", command.vfxLocalJitter);
		return command;
	}
}

std::string AiBridgeEscapeJson(const std::string& value) {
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
			if (static_cast<unsigned char>(c) < 0x20) {
				escaped += ' ';
			}
			else {
				escaped += c;
			}
			break;
		}
	}
	return escaped;
}

bool AiBridgeSystem::Initialize(const AiBridgeConfig& config) {
	Shutdown();
	mLifecycleRegistry.Reset();
	mDataProducerGeneration = gDataProducerGeneration.fetch_add(1, std::memory_order_relaxed) + 1;
	mConfig = config;
	mObserveAccumulator = 0.0f;
	mObservationSequence = 0;
	mCommandSequence = 0;
	mLifecycleSequence = 0;
	mSessionId = static_cast<uint64_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	if (!mConfig.enabled) {
		return false;
	}
	if (mConfig.observeHz <= 0.0f) {
		mConfig.observeHz = 5.0f;
	}
	if (mConfig.directory.empty()) {
		mConfig.directory = L"Res/AiBridge";
	}
	std::error_code ec;
	std::filesystem::create_directories(std::filesystem::path(mConfig.directory), ec);
	mObservePath = (std::filesystem::path(mConfig.directory) / "observe.jsonl").wstring();
	mCommandsPath = (std::filesystem::path(mConfig.directory) / "commands.jsonl").wstring();
	mResultsPath = (std::filesystem::path(mConfig.directory) / "results.jsonl").wstring();
	mLifecyclePath = (std::filesystem::path(mConfig.directory) / "lifecycles.jsonl").wstring();
	mSessionPath = (std::filesystem::path(mConfig.directory) / "session.json").wstring();
	AiLifecycleRegistryConfig lifecycleConfig = {};
	lifecycleConfig.archiveDirectory = mConfig.directory;
	lifecycleConfig.lineType = "bridge_request_lifecycle";
	lifecycleConfig.legacySchema = "ai.bridge.request_lifecycle";
	lifecycleConfig.registrySchema = "ai.runtime.lifecycle_transition";
	lifecycleConfig.sessionId = mSessionId;
	lifecycleConfig.maxRecords = 128;
	lifecycleConfig.defaultTimeoutMs = 30000;
	mLifecycleRegistry.Configure(lifecycleConfig);
	mLifecycleController.Configure(mConfig.directory, mSessionId, lifecycleConfig.defaultTimeoutMs);
	{
		std::ofstream touch{ std::filesystem::path(mCommandsPath), std::ios::out | std::ios::app | std::ios::binary };
	}
	mCommandReadOffset = FileSizeOrZero(mCommandsPath);
	if (mConfig.commandsEnabled && !mCommandReader.Start([this] { return ReadCommandRows(); })) {
		std::printf("[AiBridgeCommandReader] worker_unavailable; keeping synchronous read\n");
	}
	{
		std::ofstream session{ std::filesystem::path(mSessionPath), std::ios::out | std::ios::trunc | std::ios::binary };
		if (session) {
			session
				<< "{\n"
				<< "  \"sessionId\":" << mSessionId << ",\n"
				<< "  \"bridge\":\"DX12_AI_BRIDGE\",\n"
				<< "  \"directory\":\"" << AiBridgeEscapeJson(WideToUtf8(mConfig.directory)) << "\",\n"
				<< "  \"lifecycle\":\"lifecycles.jsonl\",\n"
				<< "  \"observeHz\":" << mConfig.observeHz << ",\n"
				<< "  \"commandsEnabled\":" << (mConfig.commandsEnabled ? "true" : "false") << "\n"
				<< "}\n";
		}
	}
	AppendLine(mResultsPath,
		"{\"type\":\"session_start\",\"sessionId\":" + std::to_string(mSessionId) +
		",\"message\":\"AI bridge initialized\"}");
	if (!mObservationWriter.Start([path=mObservePath](const std::string& row) { return AppendLine(path,row); })) {
		std::printf("[AiBridgeObservationWriter] worker_unavailable; keeping synchronous append\n");
	}
	if (mConfig.log) {
		printf("[AiBridge] Enabled dir=%s observeHz=%.2f commands=%d\n",
			WideToUtf8(mConfig.directory).c_str(),
			mConfig.observeHz,
			mConfig.commandsEnabled ? 1 : 0);
	}
	return true;
}

void AiBridgeSystem::BindDataChangeJournal(AiDataChangeJournal* journal, uint64_t sessionId,
	AiDataTextEvidenceStore* textStore) {
	const std::string scope = "bridge:session:" + std::to_string(mSessionId)
		+ ":generation:" + std::to_string(mDataProducerGeneration);
	mLifecycleRegistry.BindDataChangeJournal(mConfig.enabled ? journal : nullptr, sessionId, scope.c_str(), textStore);
}

void AiBridgeSystem::Shutdown() {
	const auto reader=mCommandReader.Stop();
	if (reader.polls || reader.undeliveredRows) {
		std::printf("[AiBridgeCommandReader] session=%llu polls=%zu failures=%zu undeliveredRows=%zu maxReadMs=%.6f\n",
			static_cast<unsigned long long>(mSessionId),reader.polls,reader.failures,reader.undeliveredRows,reader.maxReadMs);
	}
	const auto observation=mObservationWriter.Stop();
	if (observation.written || observation.failed) {
		std::printf("[AiBridgeObservationWriter] session=%llu written=%zu failed=%zu producerWaits=%zu peakRecords=%zu peakBytes=%zu maxAppendMs=%.6f\n",
			static_cast<unsigned long long>(mSessionId),observation.written,observation.failed,observation.producerWaits,
			observation.peakRecords,observation.peakBytes,observation.maxAppendMs);
	}
	if (mConfig.enabled) {
		AppendLine(mResultsPath,
			"{\"type\":\"session_end\",\"sessionId\":" + std::to_string(mSessionId) + "}");
	}
	mConfig = {};
	mObservePath.clear();
	mCommandsPath.clear();
	mResultsPath.clear();
	mLifecyclePath.clear();
	mSessionPath.clear();
	mLifecycleRegistry.Reset();
	mLifecycleController.Reset();
	mCommandReadOffset = 0;
	mObserveAccumulator = 0.0f;
	mObservationSequence = 0;
	mCommandSequence = 0;
	mLifecycleSequence = 0;
}

bool AiBridgeSystem::TickObservationTimer(float deltaTime) {
	if (!mConfig.enabled) {
		return false;
	}
	const float interval = 1.0f / (std::max)(0.1f, mConfig.observeHz);
	mObserveAccumulator += (std::max)(0.0f, deltaTime);
	if (mObserveAccumulator < interval) {
		return false;
	}
	mObserveAccumulator = 0.0f;
	return true;
}

AiBridgeCommandReader::Rows AiBridgeSystem::ReadCommandRows() {
	AiBridgeCommandReader::Rows rows;
	// A failed file_size() used to look like a truncate. Also, getline could
	// consume an append beyond that size, then record the stale size on EOF:
	// the same capture request (or preview) would be executed a second time.
	std::error_code ec;
	const auto path=std::filesystem::path(mCommandsPath);
	const auto size=std::filesystem::file_size(path,ec);
	if (ec || size==mCommandReadOffset) return rows;
	std::ifstream in{path,std::ios::in|std::ios::binary};
	auto cursor=mCommandReadOffset;
	AiBridgeJsonl::ReadComplete(in,size,cursor,[&](const std::string& line) { rows.push_back(line); });
	mCommandReadOffset=cursor;
	return rows;
}

// Compatibility ingress only. The adapter's threading and lifecycle contract
// are unchanged: admission and all command effects are owned by the game thread.
std::vector<AiBridgeCommand> AiBridgeSystem::PollCommands() {
	std::vector<AiBridgeCommand> commands;
	if (!CommandsEnabled()) return commands;
	const auto rows=mCommandReader.Active() ? mCommandReader.Poll() : ReadCommandRows();
	for (const auto& line : rows) {
		const std::string trimmed = TrimAscii(line);
		if (trimmed.empty() || trimmed[0] == '#') {
			continue;
		}
		AiBridgeCommand command = ParseCommandLine(trimmed);
		command.lifecycleId = ++mLifecycleSequence;
		command.lifecycleCreatedAtUnixMs = UnixMillisecondsNow();
		command.lifecycleTimeoutBudgetMs = 30000;
		command.lifecycleTimeoutAtUnixMs = command.lifecycleCreatedAtUnixMs + command.lifecycleTimeoutBudgetMs;
		if (command.requestId.empty()) {
			command.requestId = "bridge_command_" + std::to_string(command.lifecycleId);
		}
		if (command.correlationId.empty()) {
			command.correlationId = "ai_bridge:" + std::to_string(mSessionId) + ":" + std::to_string(command.lifecycleId);
		}
		WriteLifecycleIngress(command);
		if (ShouldSafetyBlockBridgeCommand(command)) {
			WriteCommandSafetyBlocked(
				command,
				"bridge_mutation_forbidden_by_request_policy",
				"P6D SafetyBlocked: allowMutation=false blocked mutation-capable bridge command before Scene execution.");
			continue;
		}
		commands.push_back(command);
	}
	return commands;
}

void AiBridgeSystem::WriteObservationJson(std::string jsonLine) {
	if (!mConfig.enabled) {
		return;
	}
	++mObservationSequence;
	if (!mObservationWriter.Push(jsonLine)) AppendLine(mObservePath, jsonLine);
}

// JP: AI が「命令を出しただけ」で止まらないよう、すべての bridge command は
//     results.jsonl に feedback を残します。Object Editor の閉ループ demo はここを読みます。
// EN: Every bridge command writes feedback so the AI does not merely fire and forget.
//     The Object Editor closed-loop demo reads these results.
void AiBridgeSystem::WriteCommandResult(const AiBridgeCommand& command, bool ok, const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	++mCommandSequence;
	std::ostringstream out;
	out << "{\"type\":\"command_result\""
		<< ",\"sequence\":" << mCommandSequence
		<< ",\"cmd\":\"" << AiBridgeEscapeJson(command.command) << "\""
		<< ",\"accessLevel\":\"" << AiBridgeEscapeJson(BridgeCommandAccessLevel(command)) << "\""
		<< ",\"requestId\":\"" << AiBridgeEscapeJson(command.requestId) << "\""
		<< ",\"correlationId\":\"" << AiBridgeEscapeJson(command.correlationId) << "\""
		<< ",\"ok\":" << (ok ? "true" : "false")
		<< ",\"message\":\"" << AiBridgeEscapeJson(message) << "\"}";
	AppendLine(mResultsPath, out.str());
	WriteLifecycleResult(command, ok, message);
	const bool unknown = command.type == AiBridgeCommandType::Unknown;
	mLifecycleController.CloseRequest(
		BridgeLifecycleViewFromCommand(command),
		ok ? AiLifecycleState::Completed : (unknown ? AiLifecycleState::SafetyBlocked : AiLifecycleState::Rejected),
		message,
		ok ? "Ok" : "Rejected",
		ok ? "" : (unknown ? "bridge_unknown_command" : "bridge_command_rejected"),
		BridgeSemanticLayersForCommand(command),
		BridgeEvidenceRefsForCommand(command, ok, message),
		BridgeResultRefsForCommand(command, ok, message, unknown),
		{},
		BridgeAttributionForCommand(command, ok),
		ok ? std::vector<std::string>{} : std::vector<std::string>{ "scene_level_success_evidence_not_available" },
		BridgeSafetyDecisionForCommand(command, ok, unknown));
}

void AiBridgeSystem::WriteCommandSafetyBlocked(const AiBridgeCommand& command, const std::string& errorCode, const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	++mCommandSequence;
	std::ostringstream out;
	out << "{\"type\":\"command_result\""
		<< ",\"sequence\":" << mCommandSequence
		<< ",\"cmd\":\"" << AiBridgeEscapeJson(command.command) << "\""
		<< ",\"accessLevel\":\"" << AiBridgeEscapeJson(BridgeCommandAccessLevel(command)) << "\""
		<< ",\"requestId\":\"" << AiBridgeEscapeJson(command.requestId) << "\""
		<< ",\"correlationId\":\"" << AiBridgeEscapeJson(command.correlationId) << "\""
		<< ",\"ok\":false"
		<< ",\"status\":\"SafetyBlocked\""
		<< ",\"errorCode\":\"" << AiBridgeEscapeJson(errorCode) << "\""
		<< ",\"message\":\"" << AiBridgeEscapeJson(message) << "\"}";
	AppendLine(mResultsPath, out.str());
	WriteLifecycleResult(command, false, message);
	mLifecycleController.CloseRequest(
		BridgeLifecycleViewFromCommand(command),
		AiLifecycleState::SafetyBlocked,
		message,
		"SafetyBlocked",
		errorCode,
		BridgeSemanticLayersForCommand(command),
		BridgeEvidenceRefsForCommand(command, false, message),
		BridgeResultRefsForCommand(command, false, message, true),
		{},
		BridgeAttributionForCommand(command, false),
		{ "scene_execution_not_attempted_by_policy" },
		BridgeSafetyDecisionForCommand(command, false, true));
}

void AiBridgeSystem::WriteLifecycleIngress(const AiBridgeCommand& command) {
	if (!mConfig.enabled) {
		return;
	}
	const uint64_t now = command.lifecycleCreatedAtUnixMs != 0 ? command.lifecycleCreatedAtUnixMs : UnixMillisecondsNow();
	const uint64_t timeoutBudgetMs = command.lifecycleTimeoutBudgetMs != 0 ? command.lifecycleTimeoutBudgetMs : 30000;
	const uint64_t timeoutAtUnixMs = command.lifecycleTimeoutAtUnixMs != 0 ? command.lifecycleTimeoutAtUnixMs : now + timeoutBudgetMs;
	const char* accessLevel = BridgeCommandAccessLevel(command);
	const bool runtimeMutation = BridgeCommandRuntimeMutation(command);
	const bool debugMutation = BridgeCommandDebugMutation(command);
	AiLifecycleRecord record = {};
	record.sequence = command.lifecycleId;
	record.commandId = command.lifecycleId;
	record.requestId = command.requestId;
	record.correlationId = command.correlationId;
	record.taskType = "Bridge." + (command.command.empty() ? std::string("unknown") : command.command);
	record.domain = "Bridge";
	record.toolOrCommand = command.command;
	record.source = "AiBridgeSystem";
	record.accessLevel = accessLevel;
	record.state = AiLifecycleState::Ingressed;
	record.stateReason = "polled_from_commands_jsonl";
	record.createdAtUnixMs = now;
	record.updatedAtUnixMs = now;
	record.timeoutPolicy = "bounded_default_30s";
	record.timeoutBudgetMs = timeoutBudgetMs;
	record.timeoutAtUnixMs = timeoutAtUnixMs;
	record.stale = false;
	record.recoveryHint = "write_result_or_mark_timeout_in_lifecycle_aggregator";
	record.safetyDecision = "bridge_command_polled_local_file_ingress";
	record.humanApprovalRequired = false;
	record.runtimeMutation = runtimeMutation;
	record.debugMutationCommands = debugMutation;
	record.noSave = true;
	record.localFileBridge = true;
	mLifecycleRegistry.UpsertByCommandId(record);
	mLifecycleRegistry.ExportRecord(record);
}

void AiBridgeSystem::WriteLifecycleResult(const AiBridgeCommand& command, bool ok, const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	const uint64_t now = UnixMillisecondsNow();
	const uint64_t createdAt = command.lifecycleCreatedAtUnixMs != 0 ? command.lifecycleCreatedAtUnixMs : now;
	const uint64_t timeoutBudgetMs = command.lifecycleTimeoutBudgetMs != 0 ? command.lifecycleTimeoutBudgetMs : 30000;
	const uint64_t timeoutAtUnixMs = command.lifecycleTimeoutAtUnixMs != 0 ? command.lifecycleTimeoutAtUnixMs : createdAt + timeoutBudgetMs;
	const char* accessLevel = BridgeCommandAccessLevel(command);
	const bool runtimeMutation = BridgeCommandRuntimeMutation(command);
	const bool debugMutation = BridgeCommandDebugMutation(command);
	const bool unknown = command.type == AiBridgeCommandType::Unknown;
	const bool safetyBlocked = unknown || message.find("SafetyBlocked") != std::string::npos;
	AiLifecycleRecord record = {};
	AiLifecycleRecord* existing = mLifecycleRegistry.FindByCommandId(command.lifecycleId);
	if (existing) {
		record = *existing;
	}
	record.sequence = command.lifecycleId;
	record.commandId = command.lifecycleId;
	record.requestId = command.requestId;
	record.correlationId = command.correlationId;
	record.taskType = "Bridge." + (command.command.empty() ? std::string("unknown") : command.command);
	record.domain = "Bridge";
	record.toolOrCommand = command.command;
	record.source = "AiBridgeSystem";
	record.accessLevel = accessLevel;
	record.state = ok ? AiLifecycleState::Completed : (safetyBlocked ? AiLifecycleState::SafetyBlocked : AiLifecycleState::Rejected);
	record.stateReason = message;
	record.createdAtUnixMs = createdAt;
	record.updatedAtUnixMs = now;
	record.timeoutPolicy = "bounded_default_30s";
	record.timeoutBudgetMs = timeoutBudgetMs;
	record.timeoutAtUnixMs = timeoutAtUnixMs;
	record.stale = false;
	record.recoveryHint = "terminal_state_no_retry_required";
	record.safetyDecision = ok ? "bridge_command_completed_feedback" : (safetyBlocked ? "blocked_bridge_command_before_scene_execution" : "bridge_command_rejected_feedback");
	record.humanApprovalRequired = false;
	record.resultStatus = ok ? "Ok" : "Rejected";
	record.errorCode = ok ? "" : (safetyBlocked ? (unknown ? "bridge_unknown_command" : "bridge_mutation_forbidden_by_request_policy") : "bridge_command_rejected");
	record.runtimeMutation = runtimeMutation && !safetyBlocked;
	record.debugMutationCommands = debugMutation && !safetyBlocked;
	record.noSave = true;
	record.localFileBridge = true;
	mLifecycleRegistry.UpsertByCommandId(record);
	mLifecycleRegistry.ExportRecord(record);
}

void AiBridgeSystem::WriteEventJson(const std::string& jsonLine) {
	if (!mConfig.enabled) {
		return;
	}
	AppendLine(mResultsPath, jsonLine);
}
