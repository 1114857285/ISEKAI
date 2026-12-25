/*
Interview Review Notes / 闈㈡帴銉儞銉ャ兗娉ㄩ噲
JP: AI Native Runtime 銇?Game DevTools Protocol 銇腑鏍搞仹銇欍€侫I 銇屻偛銉笺儬鍐呴儴銉囥兗銈裤倰瀹夊叏銇銈€銇熴倎銇鐣屻倰鏄庣ず銇椼伨銇欍€?EN: Core AI Native Runtime and Game DevTools Protocol code. It exposes safe read-oriented game data boundaries for AI review and tools.
Focus: AI Native Runtime host / Game DevTools Protocol.
*/

#include "AiRuntimeHost.h"
#include "AiDataChangeQueryParser.h"

#include "AiVfxContextBuilder.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cmath>
#include <iomanip>
#include <iterator>
#include <sstream>

namespace {
	const char* kAiSidecarRoiExtensionPrefix = "Res/AiBridge/Pipeline/sidecar_roi_bundle_extensions/";
	const char* kP3FeatureExtractionPrefix = "p3_feature_extraction";
	const char* kP3DefaultSourceStage = "PostProcessBeforeDebugUiCappedCrop";
	const char* kP3OptionalSourceStage = "PostDebugUiBackbufferCappedCrop";
	const char* kP3OutputKindSidecarJson = "sidecar_feature_json";
	const char* kP8RPlusRoiAttributionPrefix = "p8r_plus_roi_attribution";
	const char* kP8RPlusRoiOutputKindSidecarJson = "sidecar_roi_diagnosis_json";
	const char* kP8RPlusLightingColorPrefix = "p8r_plus_lighting_color_diagnosis";
	const char* kP8RPlusLightingColorOutputKindSidecarJson = "sidecar_lighting_color_diagnosis_json";
	const char* kP9IOcclusionDepthObjectIdPrefix = "p9i_occlusion_depth_objectid_probe";
	const char* kP9IOcclusionDepthObjectIdOutputKindSidecarJson = "sidecar_occlusion_probe_json";
	const char* kP9IScreenBoxProjectionTimingPrefix = "p9i_screenbox_projection_timing";
	constexpr size_t kP3FeatureDefaultWidth = 320;
	constexpr size_t kP3FeatureDefaultHeight = 180;
	constexpr size_t kP3FeatureMaxWidth = 960;
	constexpr size_t kP3FeatureMaxHeight = 540;
	constexpr size_t kP8RPlusRoiMaxWidth = 960;
	constexpr size_t kP8RPlusRoiMaxHeight = 540;

	int AccessRank(AiRuntimeAccessLevel value) {
		switch (value) {
		case AiRuntimeAccessLevel::ReadOnly: return 0;
		case AiRuntimeAccessLevel::CaptureOnly: return 1;
		case AiRuntimeAccessLevel::DebugMutation: return 2;
		case AiRuntimeAccessLevel::DraftAuthoring: return 3;
		default: return 0;
		}
	}

	std::string WideToUtf8(const std::wstring& value) {
		std::string result;
		result.reserve(value.size());
		for (const wchar_t c : value) {
			result.push_back(c >= 0 && c <= 0x7f ? static_cast<char>(c) : '?');
		}
		return result;
	}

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

	bool WriteSnapshotArchive(const std::filesystem::path& directory,uint64_t sessionId,const AiRuntimeSnapshot& snapshot) {
		std::error_code ec;
		std::filesystem::create_directories(directory,ec);
		if (ec) return false;
		std::ofstream out{directory/"snapshots.jsonl",std::ios::out|std::ios::app|std::ios::binary};
		if (!out) return false;
		out << "{\"type\":\"snapshot\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"frameId\":" << snapshot.frameId
			<< ",\"fixedTick\":" << snapshot.fixedTick
			<< ",\"timeSeconds\":" << snapshot.timeSeconds
			<< ",\"domain\":\"" << EscapeJson(snapshot.domain) << "\""
			<< ",\"summary\":" << (snapshot.summaryJson.empty() ? "{}" : snapshot.summaryJson)
			<< "}\n";
		out.close();
		return static_cast<bool>(out);
	}

	void AppendTraceEventFieldsJson(std::ostream& out, const AiRuntimeTraceEvent& eventData) {
		out << "\"frameId\":" << eventData.frameId
			<< ",\"fixedTick\":" << eventData.fixedTick
			<< ",\"timeSeconds\":" << eventData.timeSeconds
			<< ",\"phase\":\"" << EscapeJson(eventData.phase) << "\""
			<< ",\"system\":\"" << EscapeJson(eventData.system) << "\""
			<< ",\"entity\":\"" << EscapeJson(eventData.entity) << "\""
			<< ",\"event\":\"" << EscapeJson(eventData.event) << "\""
			<< ",\"reason\":\"" << EscapeJson(eventData.reason) << "\""
			<< ",\"correlationId\":\"" << EscapeJson(eventData.correlationId) << "\""
			<< ",\"data\":" << (eventData.dataJson.empty() ? "{}" : eventData.dataJson);
	}

	void AppendTraceEventJson(std::ostream& out, const AiRuntimeTraceEvent& eventData) {
		out << "{";
		AppendTraceEventFieldsJson(out, eventData);
		out << "}";
	}

	const char* AccessName(AiRuntimeAccessLevel access) {
		switch (access) {
		case AiRuntimeAccessLevel::ReadOnly: return "ReadOnly";
		case AiRuntimeAccessLevel::CaptureOnly: return "CaptureOnly";
		case AiRuntimeAccessLevel::DebugMutation: return "DebugMutation";
		case AiRuntimeAccessLevel::DraftAuthoring: return "DraftAuthoring";
		default: return "ReadOnly";
		}
	}

	const char* ResultStatusName(AiRuntimeResultStatus status) {
		switch (status) {
		case AiRuntimeResultStatus::Queued: return "Queued";
		case AiRuntimeResultStatus::Ok: return "Ok";
		case AiRuntimeResultStatus::Rejected: return "Rejected";
		case AiRuntimeResultStatus::Failed: return "Failed";
		default: return "Failed";
		}
	}

	void AppendCommandResultCoreJson(std::ostream& out, const AiRuntimeCommandResult& result) {
		out << "\"id\":" << result.id
			<< ",\"status\":\"" << ResultStatusName(result.status) << "\""
			<< ",\"requestId\":\"" << EscapeJson(result.requestId) << "\""
			<< ",\"correlationId\":\"" << EscapeJson(result.correlationId) << "\""
			<< ",\"domain\":\"" << EscapeJson(result.domain) << "\""
			<< ",\"tool\":\"" << EscapeJson(result.tool) << "\""
			<< ",\"message\":\"" << EscapeJson(result.message) << "\""
			<< ",\"errorCode\":\"" << EscapeJson(result.errorCode) << "\""
			<< ",\"artifactPath\":\"" << EscapeJson(result.artifactPath) << "\""
			<< ",\"payload\":" << (result.payloadJson.empty() ? "{}" : result.payloadJson)
			<< ",\"metrics\":" << (result.metricsJson.empty() ? "{}" : result.metricsJson);
	}

	const char* LifecycleStateName(AiRequestLifecycleState state) {
		return AiRequestLifecycleRegistry::StateName(state);
	}

	bool LifecycleStateIsTerminal(AiRequestLifecycleState state) {
		return AiRequestLifecycleRegistry::StateIsTerminal(state);
	}

	uint64_t UnixMillisecondsNow() {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	}

	void AppendLifecycleRecordJson(std::ostream& out, const AiRequestLifecycleRecord& record) {
		AiRequestLifecycleRegistry::AppendRecordJson(
			out,
			record,
			"request_lifecycle",
			"ai.runtime.request_lifecycle",
			"ai.runtime.lifecycle_transition",
			0);
	}

	bool ExtractJsonStringField(const std::string& json, const char* fieldName, std::string* outValue) {
		if (!fieldName || !outValue) {
			return false;
		}
		const std::string key = std::string("\"") + fieldName + "\"";
		size_t pos = json.find(key);
		if (pos == std::string::npos) {
			return false;
		}
		pos = json.find(':', pos + key.size());
		if (pos == std::string::npos) {
			return false;
		}
		pos = json.find('"', pos + 1);
		if (pos == std::string::npos) {
			return false;
		}
		++pos;
		std::string value;
		for (; pos < json.size(); ++pos) {
			const char c = json[pos];
			if (c == '"') {
				*outValue = value;
				return true;
			}
			if (c == '\\' && pos + 1 < json.size()) {
				const char escaped = json[++pos];
				switch (escaped) {
				case '"': value.push_back('"'); break;
				case '\\': value.push_back('\\'); break;
				case 'n': value.push_back('\n'); break;
				case 'r': value.push_back('\r'); break;
				case 't': value.push_back('\t'); break;
				default: value.push_back(escaped); break;
				}
				continue;
			}
			value.push_back(c);
		}
		return false;
	}

	std::string ExtractLifecycleRequestId(const AiRuntimeCommandRequest& request) {
		std::string requestId;
		if (!request.payloadJson.empty() && ExtractJsonStringField(request.payloadJson, "requestId", &requestId) && !requestId.empty()) {
			return requestId;
		}
		std::ostringstream fallback;
		fallback << "runtime_command_" << request.id;
		return fallback.str();
	}

	std::string ExtractLifecycleCorrelationId(const AiRuntimeCommandRequest& request) {
		std::string correlationId;
		if (!request.payloadJson.empty() && ExtractJsonStringField(request.payloadJson, "correlationId", &correlationId) && !correlationId.empty()) {
			return correlationId;
		}
		std::ostringstream fallback;
		fallback << "ai_runtime:" << request.id;
		return fallback.str();
	}

	bool ExtractJsonBoolField(const std::string& json, const char* fieldName, bool* outValue) {
		if (!fieldName || !outValue) {
			return false;
		}
		const std::string key = std::string("\"") + fieldName + "\"";
		size_t pos = json.find(key);
		if (pos == std::string::npos) {
			return false;
		}
		pos = json.find(':', pos + key.size());
		if (pos == std::string::npos) {
			return false;
		}
		++pos;
		while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r')) {
			++pos;
		}
		if (json.compare(pos, 4, "true") == 0) {
			*outValue = true;
			return true;
		}
		if (json.compare(pos, 5, "false") == 0) {
			*outValue = false;
			return true;
		}
		return false;
	}

	bool ExtractJsonSizeField(const std::string& json, const char* fieldName, size_t* outValue) {
		if (!fieldName || !outValue) {
			return false;
		}
		const std::string key = std::string("\"") + fieldName + "\"";
		size_t pos = json.find(key);
		if (pos == std::string::npos) {
			return false;
		}
		pos = json.find(':', pos + key.size());
		if (pos == std::string::npos) {
			return false;
		}
		++pos;
		while (pos < json.size() && (json[pos] == ' ' || json[pos] == '\t' || json[pos] == '\n' || json[pos] == '\r')) {
			++pos;
		}
		size_t end = pos;
		while (end < json.size() && json[end] >= '0' && json[end] <= '9') {
			++end;
		}
		if (end == pos) {
			return false;
		}
		*outValue = static_cast<size_t>(std::strtoull(json.substr(pos, end - pos).c_str(), nullptr, 10));
		return true;
	}

	bool JsonFieldContainsString(const std::string& json, const char* fieldName, const char* value) {
		if (!fieldName || !value) {
			return false;
		}
		const std::string key = std::string("\"") + fieldName + "\"";
		size_t pos = json.find(key);
		if (pos == std::string::npos) {
			return false;
		}
		pos = json.find('[', pos + key.size());
		if (pos == std::string::npos) {
			return false;
		}
		const size_t end = json.find(']', pos + 1);
		if (end == std::string::npos) {
			return false;
		}
		const std::string needle = std::string("\"") + value + "\"";
		return json.substr(pos, end - pos + 1).find(needle) != std::string::npos;
	}

	bool ReadTextFile(const std::filesystem::path& path, std::string* outText) {
		if (!outText) {
			return false;
		}
		std::ifstream in{ path, std::ios::in | std::ios::binary };
		if (!in) {
			return false;
		}
		std::ostringstream text;
		text << in.rdbuf();
		*outText = text.str();
		return true;
	}

	uint32_t RotateLeft(uint32_t value, int shift) {
		return (value << shift) | (value >> (32 - shift));
	}

	std::string BytesToUpperHex(const uint8_t* bytes, size_t byteCount) {
		std::ostringstream out;
		out << std::uppercase << std::hex << std::setfill('0');
		for (size_t i = 0; i < byteCount; ++i) {
			out << std::setw(2) << static_cast<unsigned int>(bytes[i]);
		}
		return out.str();
	}

	std::string Sha256Bytes(const std::vector<uint8_t>& data) {
		static constexpr uint32_t k[64] = {
			0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
			0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
			0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
			0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
			0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
			0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
			0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
			0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
		};
		uint32_t h[8] = {
			0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
			0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u
		};
		std::vector<uint8_t> padded = data;
		const uint64_t bitLength = static_cast<uint64_t>(padded.size()) * 8ull;
		padded.push_back(0x80u);
		while ((padded.size() % 64) != 56) {
			padded.push_back(0u);
		}
		for (int i = 7; i >= 0; --i) {
			padded.push_back(static_cast<uint8_t>((bitLength >> (i * 8)) & 0xffu));
		}

		for (size_t offset = 0; offset < padded.size(); offset += 64) {
			uint32_t w[64] = {};
			for (size_t i = 0; i < 16; ++i) {
				const size_t p = offset + i * 4;
				w[i] =
					(static_cast<uint32_t>(padded[p]) << 24) |
					(static_cast<uint32_t>(padded[p + 1]) << 16) |
					(static_cast<uint32_t>(padded[p + 2]) << 8) |
					static_cast<uint32_t>(padded[p + 3]);
			}
			for (size_t i = 16; i < 64; ++i) {
				const uint32_t s0 = RotateLeft(w[i - 15], 25) ^ RotateLeft(w[i - 15], 14) ^ (w[i - 15] >> 3);
				const uint32_t s1 = RotateLeft(w[i - 2], 15) ^ RotateLeft(w[i - 2], 13) ^ (w[i - 2] >> 10);
				w[i] = w[i - 16] + s0 + w[i - 7] + s1;
			}
			uint32_t a = h[0];
			uint32_t b = h[1];
			uint32_t c = h[2];
			uint32_t d = h[3];
			uint32_t e = h[4];
			uint32_t f = h[5];
			uint32_t g = h[6];
			uint32_t hh = h[7];
			for (size_t i = 0; i < 64; ++i) {
				const uint32_t s1 = RotateLeft(e, 26) ^ RotateLeft(e, 21) ^ RotateLeft(e, 7);
				const uint32_t ch = (e & f) ^ ((~e) & g);
				const uint32_t temp1 = hh + s1 + ch + k[i] + w[i];
				const uint32_t s0 = RotateLeft(a, 30) ^ RotateLeft(a, 19) ^ RotateLeft(a, 10);
				const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
				const uint32_t temp2 = s0 + maj;
				hh = g;
				g = f;
				f = e;
				e = d + temp1;
				d = c;
				c = b;
				b = a;
				a = temp1 + temp2;
			}
			h[0] += a;
			h[1] += b;
			h[2] += c;
			h[3] += d;
			h[4] += e;
			h[5] += f;
			h[6] += g;
			h[7] += hh;
		}

		uint8_t digest[32] = {};
		for (size_t i = 0; i < 8; ++i) {
			digest[i * 4 + 0] = static_cast<uint8_t>((h[i] >> 24) & 0xffu);
			digest[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xffu);
			digest[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xffu);
			digest[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xffu);
		}
		return BytesToUpperHex(digest, 32);
	}

	bool ComputeFileSha256(const std::filesystem::path& path, std::string* outSha256) {
		if (!outSha256) {
			return false;
		}
		std::ifstream in{ path, std::ios::in | std::ios::binary };
		if (!in) {
			return false;
		}
		std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		*outSha256 = Sha256Bytes(bytes);
		return true;
	}

	bool IsSafeProjectRelativeDxVfxPath(const std::string& path) {
		if (path.empty() || path.size() > 260) {
			return false;
		}
		if (path.find(':') != std::string::npos || path.find("..") != std::string::npos) {
			return false;
		}
		if (!path.empty() && (path[0] == '/' || path[0] == '\\')) {
			return false;
		}
		const std::string suffix = ".dxvfx";
		if (path.size() < suffix.size()) {
			return false;
		}
		const std::string tail = path.substr(path.size() - suffix.size());
		for (size_t i = 0; i < suffix.size(); ++i) {
			char c = tail[i];
			if (c >= 'A' && c <= 'Z') {
				c = static_cast<char>(c - 'A' + 'a');
			}
			if (c != suffix[i]) {
				return false;
			}
		}
		return true;
	}

	bool HasJsonExtension(const std::string& path) {
		const std::string suffix = ".json";
		if (path.size() < suffix.size()) {
			return false;
		}
		const std::string tail = path.substr(path.size() - suffix.size());
		for (size_t i = 0; i < suffix.size(); ++i) {
			char c = tail[i];
			if (c >= 'A' && c <= 'Z') {
				c = static_cast<char>(c - 'A' + 'a');
			}
			if (c != suffix[i]) {
				return false;
			}
		}
		return true;
	}

	bool IsSafeProjectRelativePath(const std::string& path) {
		if (path.empty() || path.size() > 320) {
			return false;
		}
		if (path.find(':') != std::string::npos || path.find("..") != std::string::npos) {
			return false;
		}
		if (!path.empty() && (path[0] == '/' || path[0] == '\\')) {
			return false;
		}
		return true;
	}

	std::string NormalizeProjectRelativePath(std::string path) {
		std::replace(path.begin(), path.end(), '\\', '/');
		return path;
	}

	bool StartsWithPath(const std::string& path, const char* prefix) {
		return path.compare(0, std::strlen(prefix), prefix) == 0;
	}

	bool IsSafeSidecarRoiExtensionPath(const std::string& path) {
		const std::string normalized = NormalizeProjectRelativePath(path);
		return IsSafeProjectRelativePath(normalized) &&
			HasJsonExtension(normalized) &&
			StartsWithPath(normalized, kAiSidecarRoiExtensionPrefix);
	}

	bool IsAllowedP3SourceStage(const std::string& sourceStage) {
		return sourceStage == kP3DefaultSourceStage || sourceStage == kP3OptionalSourceStage;
	}

	std::string SanitizeArtifactPathToken(const std::string& value) {
		std::string token;
		token.reserve((std::min)(value.size(), static_cast<size_t>(80)));
		for (const char c : value) {
			const bool alnum =
				(c >= '0' && c <= '9') ||
				(c >= 'A' && c <= 'Z') ||
				(c >= 'a' && c <= 'z');
			if (alnum || c == '_' || c == '-') {
				token.push_back(c);
			}
			else {
				token.push_back('_');
			}
			if (token.size() >= 80) {
				break;
			}
		}
		return token.empty() ? "request" : token;
	}

	std::filesystem::path ProjectRelativePathToFilesystemPath(const std::string& path) {
		return std::filesystem::path(NormalizeProjectRelativePath(path));
	}

	std::filesystem::path CanonicalArtifactHashPath(const std::string& artifactPath) {
		const std::filesystem::path path = ProjectRelativePathToFilesystemPath(artifactPath);
		std::error_code ec;
		if (std::filesystem::is_directory(path, ec)) {
			return path / "manifest.json";
		}
		return path;
	}

	bool ComputeCanonicalArtifactSha256(const std::string& artifactPath, std::string* outSha256) {
		if (!outSha256 || artifactPath.empty()) {
			return false;
		}
		outSha256->clear();
		return ComputeFileSha256(CanonicalArtifactHashPath(artifactPath), outSha256) && !outSha256->empty();
	}

	std::string RuntimeRequestIdFromResult(const AiRuntimeCommandResult& result) {
		if (!result.requestId.empty()) {
			return result.requestId;
		}
		std::string requestId;
		if (!result.payloadJson.empty() && ExtractJsonStringField(result.payloadJson, "requestId", &requestId) && !requestId.empty()) {
			return requestId;
		}
		std::ostringstream fallback;
		fallback << "runtime_command_" << result.id;
		return fallback.str();
	}

	std::string RuntimeCorrelationIdFromResult(const AiRuntimeCommandResult& result) {
		if (!result.correlationId.empty()) {
			return result.correlationId;
		}
		std::string correlationId;
		if (!result.payloadJson.empty() && ExtractJsonStringField(result.payloadJson, "correlationId", &correlationId) && !correlationId.empty()) {
			return correlationId;
		}
		std::ostringstream fallback;
		fallback << "ai_runtime:" << result.id;
		return fallback.str();
	}

	AiLifecycleState RuntimeFinalStateFromResult(const AiRuntimeCommandResult& result) {
		switch (result.status) {
		case AiRuntimeResultStatus::Ok: return AiLifecycleState::Completed;
		case AiRuntimeResultStatus::Rejected: return AiLifecycleState::Rejected;
		case AiRuntimeResultStatus::Failed: return AiLifecycleState::Failed;
		case AiRuntimeResultStatus::Queued:
		default: return AiLifecycleState::WaitingForEvidence;
		}
	}

	std::vector<std::string> RuntimeSemanticLayersForResult(const AiRuntimeCommandResult& result) {
		if (result.domain == "Runtime" && result.tool == "getDomainMaturity") {
			return { "protocol", "system_state", "domain_maturity" };
		}
		if (result.domain == "Diagnostics") {
			return { "trace_event", "system_state" };
		}
		if (result.domain == "VFX") {
			return { "vfx_parameter", "visual", "trace_event" };
		}
		if (result.domain == "Render") {
			return { "visual", "gpu_feature", "system_state" };
		}
		return { "system_state" };
	}

	std::vector<AiEvidenceRef> RuntimeEvidenceRefsForResult(const AiRuntimeCommandResult& result) {
		std::vector<AiEvidenceRef> refs;
		AiEvidenceRef payload = {};
		payload.id = "evidence:payload:" + std::to_string(result.id);
		payload.kind = "command_result_payload";
		payload.source = "AiRuntimeHost.PublishResultAndArchive";
		payload.semanticLayer = "system_state";
		payload.inlineSummary = result.payloadJson.empty() ? "{}" : result.payloadJson;
		payload.inlineSummaryHash = AiEvidenceStableHash(payload.inlineSummary);
		refs.push_back(payload);

		AiEvidenceRef metrics = {};
		metrics.id = "evidence:metrics:" + std::to_string(result.id);
		metrics.kind = "resultbus_metrics";
		metrics.source = "AiRuntimeHost.ResultBus";
		metrics.semanticLayer = "system_state";
		metrics.inlineSummary = result.metricsJson.empty() ? "{}" : result.metricsJson;
		metrics.inlineSummaryHash = AiEvidenceStableHash(metrics.inlineSummary);
		refs.push_back(metrics);

		if (!result.artifactPath.empty()) {
			AiEvidenceRef artifact = {};
			artifact.id = "evidence:artifact:" + std::to_string(result.id);
			artifact.kind = result.domain == "Render" ? "render_feature_sidecar" : (result.domain == "VFX" ? "vfx_context_sidecar" : "runtime_sidecar");
			artifact.source = "AiRuntimeHost.sidecar_artifact";
			artifact.semanticLayer = result.domain == "Render" ? "visual" : "system_state";
			artifact.artifactPath = result.artifactPath;
			ComputeCanonicalArtifactSha256(result.artifactPath, &artifact.artifactHash);
			refs.push_back(artifact);
		}
		return refs;
	}

	std::vector<AiResultRef> RuntimeResultRefsForResult(const AiRuntimeCommandResult& result) {
		AiResultRef ref = {};
		ref.id = "result:" + std::to_string(result.id);
		ref.status = ResultStatusName(result.status);
		ref.artifactPath = result.artifactPath;
		if (!result.artifactPath.empty()) {
			ComputeCanonicalArtifactSha256(result.artifactPath, &ref.artifactHash);
		}
		ref.payloadInlineSummary = result.payloadJson.empty() ? "{}" : result.payloadJson;
		ref.payloadInlineSummaryHash = AiEvidenceStableHash(ref.payloadInlineSummary);
		return { ref };
	}

	std::vector<AiArtifactRef> RuntimeArtifactRefsForResult(const AiRuntimeCommandResult& result) {
		if (result.artifactPath.empty()) {
			return {};
		}
		AiArtifactRef ref = {};
		ref.path = result.artifactPath;
		ref.kind = result.domain == "Render" && result.tool == "diagnoseRoiAttribution"
			? "sidecar_roi_diagnosis_json"
			: (result.domain == "Render" && result.tool == "diagnoseRoiLightingColor"
				? "sidecar_lighting_color_diagnosis_json"
				: (result.domain == "Render" && result.tool == "diagnoseRoiOcclusionDepthObjectId"
					? "sidecar_occlusion_probe_json"
					: (result.domain == "Render" ? "p3_feature_summary" : (result.domain == "VFX" ? "vfx_context_bundle" : "runtime_artifact"))));
		ComputeCanonicalArtifactSha256(result.artifactPath, &ref.hash);
		return { ref };
	}

	std::vector<AiAttributionItem> RuntimeAttributionForResult(const AiRuntimeCommandResult& result) {
		std::vector<AiAttributionItem> items;
		items.push_back({ "request_envelope", result.id != 0 ? "supported" : "partial", "command id/domain/tool were captured by AiRuntimeHost", { "evidence:payload:" + std::to_string(result.id) } });
		items.push_back({ "resultbus_metrics", result.metricsJson.empty() ? "partial" : "supported", "metricsJson is preserved as ResultBus evidence", { "evidence:metrics:" + std::to_string(result.id) } });
		if (result.domain == "Runtime" && result.tool == "getDomainMaturity") {
			items.push_back({ "domain_maturity_registry", result.artifactPath.empty() ? "inline_only" : "supported", "runtime domain maturity records describe descriptor/schema/adapter/live maturity", { "evidence:payload:" + std::to_string(result.id) } });
		}
		else if (result.domain == "VFX") {
			items.push_back({ "vfx_context", "supported", "VFX.getContext uses effect file parsing plus optional live bounds/projection fields", { "evidence:payload:" + std::to_string(result.id) } });
			items.push_back({ "visual_screen_truth", "partial", "runtime context is not a full human visual judgement", { "evidence:metrics:" + std::to_string(result.id) } });
		}
		else if (result.domain == "Render") {
			if (result.tool == "diagnoseRoiAttribution") {
				const bool objectHistogramAvailable =
					result.metricsJson.find("\"objectIdHistogramAvailable\":true") != std::string::npos;
				const bool materialHistogramAvailable =
					result.metricsJson.find("\"materialIdHistogramAvailable\":true") != std::string::npos;
				const bool roiReadbackPerformed =
					result.metricsJson.find("\"roiReadbackPerformed\":true") != std::string::npos;
				items.push_back({ "roi_payload_validation", result.status == AiRuntimeResultStatus::Ok ? "supported" : "partial", "Render.diagnoseRoiAttribution validates user-selected full-client ROI payload before any attribution claim", { "evidence:payload:" + std::to_string(result.id) } });
				items.push_back({
					"surface_attribution_histogram",
					(objectHistogramAvailable && materialHistogramAvailable && roiReadbackPerformed) ? "supported" : "missing",
					(objectHistogramAvailable && materialHistogramAvailable && roiReadbackPerformed)
						? "Bounded ObjectId/MaterialId ROI histograms were produced from live runtime readback."
						: "Object/material attribution requires bounded ObjectId/MaterialId ROI histograms before claims can be supported.",
					(objectHistogramAvailable && materialHistogramAvailable && roiReadbackPerformed) ? std::vector<std::string>{ "evidence:metrics:" + std::to_string(result.id) } : std::vector<std::string>{}
				});
			}
			else if (result.tool == "diagnoseRoiLightingColor") {
				const bool finalColorStatsAvailable =
					result.metricsJson.find("\"finalColorLuminanceStatsAvailable\":true") != std::string::npos;
				const bool depthStatsAvailable =
					result.metricsJson.find("\"depthStatsAvailable\":true") != std::string::npos;
				const bool materialContextAvailable =
					result.metricsJson.find("\"materialContextAvailable\":true") != std::string::npos;
				items.push_back({ "roi_lighting_color_payload_validation", result.status == AiRuntimeResultStatus::Ok ? "supported" : "partial", "Render.diagnoseRoiLightingColor validates user-selected full-client ROI and writes a conservative sidecar before any root-cause claim", { "evidence:payload:" + std::to_string(result.id) } });
				items.push_back({
					"lighting_color_root_cause_evidence",
					(finalColorStatsAvailable && depthStatsAvailable && materialContextAvailable) ? "supported" : "missing",
					(finalColorStatsAvailable && depthStatsAvailable && materialContextAvailable)
						? "Final color, depth, and material context were available for the selected ROI."
						: "Lighting/color diagnosis requires final color luminance, depth/normal, and material context before root-cause claims can be supported.",
					(finalColorStatsAvailable && depthStatsAvailable && materialContextAvailable) ? std::vector<std::string>{ "evidence:metrics:" + std::to_string(result.id) } : std::vector<std::string>{}
				});
			}
			else if (result.tool == "diagnoseRoiOcclusionDepthObjectId") {
				const bool depthStatsAvailable =
					result.metricsJson.find("\"depthStatsAvailable\":true") != std::string::npos;
				const bool objectHistogramAvailable =
					result.metricsJson.find("\"objectIdHistogramAvailable\":true") != std::string::npos;
				const bool materialHistogramAvailable =
					result.metricsJson.find("\"materialIdHistogramAvailable\":true") != std::string::npos;
				const bool targetDepthComparisonAvailable =
					result.metricsJson.find("\"targetVsSceneDepthComparisonAvailable\":true") != std::string::npos;
				items.push_back({ "roi_occlusion_payload_validation", result.status == AiRuntimeResultStatus::Ok ? "supported" : "partial", "Render.diagnoseRoiOcclusionDepthObjectId validates the request-scoped ROI source and writes a conservative sidecar before any true-occlusion claim", { "evidence:payload:" + std::to_string(result.id) } });
				items.push_back({
					"true_occlusion_depth_objectid_evidence",
					(depthStatsAvailable && objectHistogramAvailable && materialHistogramAvailable && targetDepthComparisonAvailable) ? "supported" : "missing",
					(depthStatsAvailable && objectHistogramAvailable && materialHistogramAvailable && targetDepthComparisonAvailable)
						? "Depth, ObjectId, MaterialId, and target-vs-scene depth evidence are available for the selected ROI."
						: "True occlusion needs same-request depth stats, object/material ID histograms, and target-vs-scene depth comparison before model/material attribution can be supported.",
					(depthStatsAvailable && objectHistogramAvailable && materialHistogramAvailable && targetDepthComparisonAvailable) ? std::vector<std::string>{ "evidence:metrics:" + std::to_string(result.id) } : std::vector<std::string>{}
				});
			}
			else {
				items.push_back({ "gpu_feature_summary", result.status == AiRuntimeResultStatus::Ok ? "supported" : "partial", "Render.getFeatureSummary exports bounded low-res/ROI feature evidence when requested", { "evidence:payload:" + std::to_string(result.id) } });
				items.push_back({ "material_shader_semantics", "unknown", "feature summary does not claim full material/shader intent", {} });
			}
		}
		else if (result.domain == "Diagnostics") {
			items.push_back({ "recent_trace_events", "supported", "diagnostics result comes from recent in-engine trace buffer", { "evidence:payload:" + std::to_string(result.id) } });
		}
		return items;
	}

	std::vector<std::string> RuntimeMissingEvidenceForResult(const AiRuntimeCommandResult& result) {
		std::vector<std::string> missing;
		if (!result.artifactPath.empty()) {
			std::string hash;
			if (!ComputeCanonicalArtifactSha256(result.artifactPath, &hash) || hash.empty()) {
				missing.push_back("artifact_hash_unavailable_for_" + result.artifactPath);
			}
		}
		if (result.domain == "Render" && result.metricsJson.find("\"p3FeatureArtifactValidated\":false") != std::string::npos) {
			missing.push_back("render_feature_artifact_validation_not_completed");
		}
		if (result.domain == "Render" && result.tool == "diagnoseRoiAttribution") {
			if (result.metricsJson.find("\"objectIdHistogramAvailable\":true") == std::string::npos) {
				missing.push_back("object_id_roi_histogram");
			}
			if (result.metricsJson.find("\"materialIdHistogramAvailable\":true") == std::string::npos) {
				missing.push_back("material_id_roi_histogram");
			}
			missing.push_back("prepost_final_luminance_delta");
		}
		if (result.domain == "Render" && result.tool == "diagnoseRoiLightingColor") {
			if (result.metricsJson.find("\"finalColorLuminanceStatsAvailable\":true") == std::string::npos) {
				missing.push_back("final_color_luminance_stats");
			}
			if (result.metricsJson.find("\"depthStatsAvailable\":true") == std::string::npos) {
				missing.push_back("depth_roi_stats");
			}
			if (result.metricsJson.find("\"normalStatsAvailable\":true") == std::string::npos) {
				missing.push_back("normal_roi_stats");
			}
			if (result.metricsJson.find("\"materialContextAvailable\":true") == std::string::npos) {
				missing.push_back("material_semantic_context");
			}
			missing.push_back("prepost_final_luminance_delta");
		}
		if (result.domain == "Render" && result.tool == "diagnoseRoiOcclusionDepthObjectId") {
			if (result.metricsJson.find("\"depthStatsAvailable\":true") == std::string::npos) {
				missing.push_back("depth_roi_stats");
			}
			if (result.metricsJson.find("\"objectIdHistogramAvailable\":true") == std::string::npos) {
				missing.push_back("object_id_roi_histogram");
			}
			if (result.metricsJson.find("\"materialIdHistogramAvailable\":true") == std::string::npos) {
				missing.push_back("material_id_roi_histogram");
			}
			if (result.metricsJson.find("\"targetVsSceneDepthComparisonAvailable\":true") == std::string::npos) {
				missing.push_back("target_vs_scene_depth_comparison");
			}
			if (result.metricsJson.find("\"fullClientCaptureRefAvailable\":true") == std::string::npos) {
				missing.push_back("full_client_capture_ref");
			}
		}
		if (result.domain == "Render" && result.tool != "diagnoseRoiAttribution" && result.tool != "diagnoseRoiLightingColor" && result.tool != "diagnoseRoiOcclusionDepthObjectId") {
			missing.push_back("material_shader_semantics_not_covered_by_lowres_feature_summary");
			missing.push_back("object_id_buffer_not_available_for_feature_attribution");
		}
		if (result.domain == "VFX") {
			missing.push_back("human_visual_acceptance_not_implied_by_context_payload");
		}
		if (result.status == AiRuntimeResultStatus::Rejected && result.errorCode.empty()) {
			missing.push_back("stable_error_code_missing");
		}
		return missing;
	}

	AiSafetyDecision RuntimeSafetyDecisionForResult(const AiRuntimeCommandResult& result) {
		AiSafetyDecision decision = {};
		if (result.status == AiRuntimeResultStatus::Rejected) {
			decision.decision = "rejected_by_runtime_policy";
			decision.reason = result.errorCode.empty() ? "runtime request rejected" : result.errorCode;
		}
		else if (result.status == AiRuntimeResultStatus::Failed) {
			decision.decision = "allowed_read_only_but_failed";
			decision.reason = result.errorCode.empty() ? "runtime request failed after validation" : result.errorCode;
		}
		else if (result.status == AiRuntimeResultStatus::Queued) {
			decision.decision = "waiting_for_evidence";
			decision.reason = "request queued or scheduled but no terminal evidence yet";
		}
		else {
			decision.decision = "allowed_read_only";
			decision.reason = "read-only runtime result completed";
		}
		return decision;
	}

	AiLifecycleRequestView RuntimeLifecycleViewFromResult(const AiRuntimeCommandResult& result) {
		AiLifecycleRequestView view = {};
		view.commandId = result.id;
		view.requestId = RuntimeRequestIdFromResult(result);
		view.correlationId = RuntimeCorrelationIdFromResult(result);
		view.domain = result.domain;
		view.toolOrCommand = result.tool;
		view.source = "AiRuntimeHost";
		view.accessLevel = "ReadOnly";
		return view;
	}

	// JP: read-only command validation 銇綔妤儭銉仹銇欍€傘亾銇撱仹 payload 銇悇 flag 銈?	//     銇汇仼銇勩仸銇嬨倝銆佷笅銇?validator 銇屻€岃ū鍙仹銇嶃倠 request 銇嬨€嶃倰鍒ゅ畾銇椼伨銇欍€?	// EN: Working state for read-only command validation. The validator expands
	//     payload flags here before deciding whether a request can pass the gate.
	struct AiReadOnlyCommandValidation {
		bool handled = false;
		bool valid = false;
		bool diagnosticsRecentEvents = false;
		bool dataChanges = false;
		AiDataChangeQuery dataChangeQuery;
		bool dataTextEvidence = false;
		AiDataTextReadQuery dataTextReadQuery;
		bool runtimeDomainMaturity = false;
		bool vfxContext = false;
		bool renderFeatureSummary = false;
		bool renderRoiAttribution = false;
		bool renderRoiLightingColor = false;
		bool renderRoiOcclusionDepthObjectId = false;
		bool unsupportedLiveDomain = false;
		std::string sourcePath;
		bool hasSidecarRoiExtensionPath = false;
		std::string sidecarRoiExtensionPath;
		std::string sidecarRoiErrorCode;
		std::string p3TaskProfile;
		bool p3DevMode = false;
		bool p3ExplicitRequest = false;
		bool p3RuntimeGpuExecutionRequested = false;
		bool p3AllowReadback = false;
		bool p3AllowCpuMapAfterFence = false;
		bool p3AllowWicWriterExecution = false;
		bool p3CpuMapRequested = false;
		bool p3WicWriteRequested = false;
		std::string p3RequestId;
		std::string p3PayloadDomain;
		std::string p3SourceStage = kP3DefaultSourceStage;
		std::string p3OutputKind;
		bool p3WantsLuminanceHistogram = false;
		bool p3WantsRoiBoundsPreview = false;
		size_t p3RequestedWidth = kP3FeatureDefaultWidth;
		size_t p3RequestedHeight = kP3FeatureDefaultHeight;
		std::string p8rRequestId;
		std::string p8rPayloadDomain;
		std::string p8rCoordinateSpace;
		std::string p8rOutputKind;
		bool p8rDevMode = false;
		bool p8rExplicitRequest = false;
		bool p8rAllowReadback = false;
		bool p8rAllowCpuMapAfterFence = false;
		bool p8rAllowWicWriterExecution = false;
		bool p8rCpuMapRequested = false;
		bool p8rWicWriteRequested = false;
		size_t p8rRoiX = 0;
		size_t p8rRoiY = 0;
		size_t p8rRoiWidth = 0;
		size_t p8rRoiHeight = 0;
		std::string p9iRoiSource;
		bool p9iRequireExactScreenBoxPrecision = false;
		std::string errorCode;
		std::string rejectionMessage;
		std::string rejectedPayloadJson;
		std::string rejectedMetricsJson;
	};

	std::string BuildRejectedP3MetricsJson() {
		return "{\"featureSummaryAvailable\":false"
			",\"p3FeatureExtractionRequested\":false"
			",\"p3FeatureExtractionAccepted\":false"
			",\"p3FeatureSkeletonPrepared\":false"
			",\"p3FeatureGpuExecutionPerformed\":false"
			",\"p3FeatureReadbackPerformed\":false"
			",\"p3FeatureCpuMapPerformed\":false"
			",\"p3FeatureArtifactValidated\":false"
			",\"visualFeatureRefCount\":0}";
	}

	std::string BuildRejectedP3PayloadJson(const std::string& errorCode) {
		std::ostringstream out;
		out << "{\"accepted\":false"
			<< ",\"status\":\"Rejected\""
			<< ",\"errorCode\":\"" << EscapeJson(errorCode) << "\""
			<< ",\"featureSummaryAvailable\":false"
			<< ",\"featureSummary\":null"
			<< ",\"visualFeatureRefs\":[]"
			<< ",\"metrics\":" << BuildRejectedP3MetricsJson()
			<< ",\"safety\":{"
			<< "\"defaultOff\":true"
			<< ",\"requestDriven\":true"
			<< ",\"devOnly\":true"
			<< ",\"gpuWorkSubmitted\":false"
			<< ",\"copyTextureRegionExecuted\":false"
			<< ",\"renderGraphCopyPerformed\":false"
			<< ",\"gpuReadbackPerformed\":false"
			<< ",\"cpuMapPerformed\":false"
			<< ",\"wicWriterCalled\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false"
			<< "}}";
		return out.str();
	}

	std::string BuildP3FeatureIdsJson(const AiReadOnlyCommandValidation& validation) {
		std::ostringstream out;
		out << "[";
		bool wrote = false;
		if (validation.p3WantsLuminanceHistogram) {
			out << "\"luminance_histogram_lowres\"";
			wrote = true;
		}
		if (validation.p3WantsRoiBoundsPreview) {
			out << (wrote ? "," : "") << "\"roi_bounds_lowres_preview\"";
		}
		out << "]";
		return out.str();
	}

	std::string BuildP3FeatureIdsJson(const AiRuntimeP3FeatureRequest& request) {
		std::ostringstream out;
		out << "[";
		bool wrote = false;
		if (request.wantsLuminanceHistogram) {
			out << "\"luminance_histogram_lowres\"";
			wrote = true;
		}
		if (request.wantsRoiBoundsPreview) {
			out << (wrote ? "," : "") << "\"roi_bounds_lowres_preview\"";
		}
		out << "]";
		return out.str();
	}

	std::string BuildP3LuminanceHistogramJson(const AiRuntimeP3LuminanceHistogramSummary& histogram) {
		std::ostringstream out;
		out << "{\"available\":" << (histogram.available ? "true" : "false");
		if (histogram.available) {
			out << ",\"sampleCount\":" << histogram.sampleCount
				<< ",\"bins\":[";
			for (size_t i = 0; i < 16; ++i) {
				if (i != 0) {
					out << ',';
				}
				out << histogram.bins[i];
			}
			out << "]"
				<< ",\"minLuminance\":" << histogram.minLuminance
				<< ",\"maxLuminance\":" << histogram.maxLuminance
				<< ",\"meanLuminance\":" << histogram.meanLuminance;
		}
		else {
			out << ",\"reason\":\"not_requested_or_unavailable\"";
		}
		out << "}";
		return out.str();
	}

	std::string BuildP3RoiBoundsPreviewJson(const AiRuntimeP3RoiBoundsPreviewSummary& roi) {
		std::ostringstream out;
		out << "{\"available\":" << (roi.available ? "true" : "false");
		if (roi.available) {
			out << ",\"rect\":{\"x\":" << roi.x
				<< ",\"y\":" << roi.y
				<< ",\"width\":" << roi.width
				<< ",\"height\":" << roi.height << "}"
				<< ",\"candidatePixels\":" << roi.candidatePixels
				<< ",\"threshold\":" << roi.threshold
				<< ",\"method\":\"" << EscapeJson(roi.method) << "\"";
		}
		else {
			out << ",\"reason\":\"not_requested_or_unavailable\"";
		}
		out << "}";
		return out.str();
	}

	std::string BuildP3RealFeatureSummaryObjectJson(
		const AiRuntimeP3FeatureRequest& request,
		const AiRuntimeP3FeatureExtractionSummary& summary) {
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p3_real_gpu_feature_summary\""
			<< ",\"version\":\"0.1\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"getFeatureSummary\""
			<< ",\"taskProfile\":\"" << EscapeJson(request.taskProfile) << "\""
			<< ",\"sourceStage\":\"" << EscapeJson(request.sourceStage) << "\""
			<< ",\"outputKind\":\"" << kP3OutputKindSidecarJson << "\""
			<< ",\"featureIds\":" << BuildP3FeatureIdsJson(request)
			<< ",\"requestedResolution\":{\"width\":" << request.requestedWidth
			<< ",\"height\":" << request.requestedHeight << "}"
			<< ",\"captureResolution\":{\"width\":" << summary.captureWidth
			<< ",\"height\":" << summary.captureHeight << "}"
			<< ",\"captureRect\":{\"x\":" << summary.cropX
			<< ",\"y\":" << summary.cropY
			<< ",\"width\":" << summary.captureWidth
			<< ",\"height\":" << summary.captureHeight << "}"
			<< ",\"readback\":{\"rowPitchBytes\":" << summary.rowPitchBytes
			<< ",\"byteSize\":" << summary.readbackBytes << "}"
			<< ",\"featureValues\":{"
			<< "\"luminance_histogram_lowres\":" << BuildP3LuminanceHistogramJson(summary.luminanceHistogram)
			<< ",\"roi_bounds_lowres_preview\":" << BuildP3RoiBoundsPreviewJson(summary.roiBoundsPreview)
			<< "}"
			<< ",\"visualFeatureRefs\":[]"
			<< ",\"metricsPreview\":{"
			<< "\"luminanceHistogramAvailable\":" << (summary.luminanceHistogram.available ? "true" : "false")
			<< ",\"roiFeatureSummaryAvailable\":" << (summary.roiBoundsPreview.available ? "true" : "false")
			<< ",\"emissiveCoverageAvailable\":false"
			<< ",\"alphaCoverageAvailable\":false"
			<< "}"
			<< ",\"runtimeExecution\":{"
			<< "\"requested\":true"
			<< ",\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"renderGraphCopyPerformed\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"gpuReadbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"wicWriterCalled\":false"
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue
			<< "}"
			<< ",\"safety\":{"
			<< "\"defaultOff\":true"
			<< ",\"requestDriven\":true"
			<< ",\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeFeatureRefs\":true"
			<< "}"
			<< ",\"limitations\":["
			<< "\"First P3 real GPU feature skeleton computes only low-res luminance histogram and ROI preview metadata.\""
			<< ",\"No PNG or canonical ROI image is written by this path.\""
			<< "]"
			<< "}";
		return out.str();
	}

	std::string BuildP3RealFeatureMetricsJson(
		const AiRuntimeP3FeatureRequest& request,
		const AiRuntimeP3FeatureExtractionSummary& summary,
		const bool artifactValidated = false,
		uint64_t featureJsonBytes = 0,
		const std::string& featureSummarySha256 = {}) {
		const size_t featureCount =
			(request.wantsLuminanceHistogram ? 1u : 0u) +
			(request.wantsRoiBoundsPreview ? 1u : 0u);
		std::ostringstream out;
		out << "{\"featureSummaryAvailable\":" << (summary.accepted ? "true" : "false")
			<< ",\"p3FeatureExtractionRequested\":true"
			<< ",\"p3FeatureExtractionAccepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"p3FeatureSkeletonPrepared\":true"
			<< ",\"p3FeatureRuntimeExecutionSkeletonPrepared\":true"
			<< ",\"p3FeatureGpuExecutionPerformed\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"p3FeatureReadbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"p3FeatureCpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"p3FeatureArtifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"p3FeatureRequestedWidth\":" << request.requestedWidth
			<< ",\"p3FeatureRequestedHeight\":" << request.requestedHeight
			<< ",\"p3FeatureResolutionWidth\":" << summary.captureWidth
			<< ",\"p3FeatureResolutionHeight\":" << summary.captureHeight
			<< ",\"p3FeatureReadbackBytes\":" << summary.readbackBytes
			<< ",\"p3FeatureFenceCompletedBeforeMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"p3FeatureRequestedFeatureCount\":" << featureCount
			<< ",\"p3FeatureSourceStage\":\"" << EscapeJson(request.sourceStage) << "\""
			<< ",\"p3FeatureLuminanceHistogramBins\":" << (summary.luminanceHistogram.available ? 16 : 0)
			<< ",\"p3FeatureRoiPreviewAvailable\":" << (summary.roiBoundsPreview.available ? "true" : "false")
			<< ",\"luminanceHistogramAvailable\":" << (summary.luminanceHistogram.available ? "true" : "false")
			<< ",\"roiFeatureSummaryAvailable\":" << (summary.roiBoundsPreview.available ? "true" : "false")
			<< ",\"emissiveCoverageAvailable\":false"
			<< ",\"alphaCoverageAvailable\":false"
			<< ",\"visualFeatureRefCount\":" << (artifactValidated ? 1 : 0)
			<< ",\"p3FeatureSummarySha256\":\"" << EscapeJson(featureSummarySha256) << "\""
			<< ",\"p3FeatureSummaryBytes\":" << featureJsonBytes
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeFeatureRefs\":true}";
		return out.str();
	}

	std::string BuildP3FeatureSummaryMetricsJson(
		const AiReadOnlyCommandValidation& validation,
		bool artifactValidated = false,
		uint64_t featureJsonBytes = 0,
		const std::string& featureSummarySha256 = {}) {
		const size_t featureCount =
			(validation.p3WantsLuminanceHistogram ? 1u : 0u) +
			(validation.p3WantsRoiBoundsPreview ? 1u : 0u);
		const bool runtimeSkeleton = validation.p3RuntimeGpuExecutionRequested;
		std::ostringstream out;
		out << "{\"featureSummaryAvailable\":true"
			<< ",\"p3FeatureExtractionRequested\":true"
			<< ",\"p3FeatureExtractionAccepted\":true"
			<< ",\"p3FeatureSkeletonPrepared\":true"
			<< ",\"p3FeatureRuntimeExecutionSkeletonPrepared\":" << (runtimeSkeleton ? "true" : "false")
			<< ",\"p3FeatureGpuExecutionPerformed\":false"
			<< ",\"p3FeatureReadbackPerformed\":false"
			<< ",\"p3FeatureCpuMapPerformed\":false"
			<< ",\"p3FeatureArtifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"p3FeatureRequestedWidth\":" << validation.p3RequestedWidth
			<< ",\"p3FeatureRequestedHeight\":" << validation.p3RequestedHeight
			<< ",\"p3FeatureResolutionWidth\":" << validation.p3RequestedWidth
			<< ",\"p3FeatureResolutionHeight\":" << validation.p3RequestedHeight
			<< ",\"p3FeatureReadbackBytes\":" << (runtimeSkeleton ? featureJsonBytes : 0)
			<< ",\"p3FeatureFenceCompletedBeforeMap\":false"
			<< ",\"p3FeatureRequestedFeatureCount\":" << featureCount
			<< ",\"p3FeatureSourceStage\":\"" << EscapeJson(validation.p3SourceStage) << "\""
			<< ",\"luminanceHistogramAvailable\":false"
			<< ",\"roiFeatureSummaryAvailable\":" << (validation.p3WantsRoiBoundsPreview ? "true" : "false")
			<< ",\"emissiveCoverageAvailable\":false"
			<< ",\"alphaCoverageAvailable\":false"
			<< ",\"visualFeatureRefCount\":" << (artifactValidated ? 1 : 0)
			<< ",\"p3FeatureSummarySha256\":\"" << EscapeJson(featureSummarySha256) << "\""
			<< ",\"noFakeFeatureRefs\":true}";
		return out.str();
	}

	std::string BuildP3FeatureSummaryObjectJson(const AiReadOnlyCommandValidation& validation) {
		const bool runtimeSkeleton = validation.p3RuntimeGpuExecutionRequested;
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"" << (runtimeSkeleton ? "ai.runtime.p3_runtime_feature_summary" : "ai.runtime.p3_minimal_feature_summary") << "\""
			<< ",\"version\":\"0.1\""
			<< ",\"status\":\"" << (runtimeSkeleton ? "RuntimeExecutionSkeletonPrepared" : "NoGpuSkeletonPrepared") << "\""
			<< ",\"requestId\":\"" << EscapeJson(validation.p3RequestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"getFeatureSummary\""
			<< ",\"taskProfile\":\"" << EscapeJson(validation.p3TaskProfile) << "\""
			<< ",\"sourceStage\":\"" << EscapeJson(validation.p3SourceStage) << "\""
			<< ",\"outputKind\":\"" << (runtimeSkeleton ? kP3OutputKindSidecarJson : "none") << "\""
			<< ",\"featureIds\":" << BuildP3FeatureIdsJson(validation)
			<< ",\"requestedResolution\":{\"width\":" << validation.p3RequestedWidth
			<< ",\"height\":" << validation.p3RequestedHeight << "}"
			<< ",\"featureValues\":{";
		bool wrote = false;
		if (validation.p3WantsLuminanceHistogram) {
			out << "\"luminance_histogram_lowres\":{\"available\":false,\"reason\":\"runtime_validation_required\"}";
			wrote = true;
		}
		if (validation.p3WantsRoiBoundsPreview) {
			out << (wrote ? "," : "")
				<< "\"roi_bounds_lowres_preview\":{\"available\":false,\"reason\":\"runtime_validation_required\"}";
		}
		out << "}"
			<< ",\"visualFeatureRefs\":[]"
			<< ",\"metricsPreview\":{"
			<< "\"luminanceHistogramAvailable\":false"
			<< ",\"roiFeatureSummaryAvailable\":" << (validation.p3WantsRoiBoundsPreview ? "true" : "false")
			<< ",\"emissiveCoverageAvailable\":false"
			<< ",\"alphaCoverageAvailable\":false"
			<< "}"
			<< ",\"runtimeExecution\":{"
			<< "\"requested\":" << (runtimeSkeleton ? "true" : "false")
			<< ",\"gpuWorkSubmitted\":false"
			<< ",\"copyTextureRegionExecuted\":false"
			<< ",\"renderGraphCopyPerformed\":false"
			<< ",\"gpuReadbackPerformed\":false"
			<< ",\"cpuMapPerformed\":false"
			<< ",\"fenceCompletedBeforeCpuMap\":false"
			<< ",\"wicWriterCalled\":false"
			<< "}"
			<< ",\"safety\":{"
			<< "\"defaultOff\":true"
			<< ",\"requestDriven\":true"
			<< ",\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeFeatureRefs\":true"
			<< "}"
			<< ",\"limitations\":["
			<< "\"This first P3 runtime skeleton writes a bounded sidecar feature JSON contract only.\""
			<< ",\"No GPU-derived feature values are claimed until controlled runtime validation is authorized.\""
			<< ",\"Full runtime validation requires a later P3 runtime validation entry gate.\""
			<< "]"
			<< "}";
		return out.str();
	}

	std::string BuildP3FeatureSummaryPayloadJson(
		const AiReadOnlyCommandValidation& validation,
		const std::string& featureSummaryPath = {},
		const std::string& featureSummarySha256 = {},
		uint64_t featureJsonBytes = 0) {
		const bool artifactValidated = !featureSummaryPath.empty() && !featureSummarySha256.empty();
		const bool runtimeSkeleton = validation.p3RuntimeGpuExecutionRequested;
		std::ostringstream out;
		out << "{\"accepted\":true"
			<< ",\"status\":\"" << (artifactValidated ? "FeatureSummaryJsonWritten" : "NoGpuSkeletonPrepared") << "\""
			<< ",\"featureSummaryAvailable\":true"
			<< ",\"visualFeatureRefs\":";
		if (artifactValidated) {
			out << "[{\"kind\":\"sidecar_feature_json\""
				<< ",\"path\":\"" << EscapeJson(featureSummaryPath) << "\""
				<< ",\"sha256\":\"" << EscapeJson(featureSummarySha256) << "\""
				<< ",\"canonicalReplacement\":false"
				<< ",\"sourceBundleMutation\":false"
				<< "}]";
		}
		else {
			out << "[]";
		}
		out << ",\"featureSummary\":" << BuildP3FeatureSummaryObjectJson(validation)
			<< ",\"metrics\":" << BuildP3FeatureSummaryMetricsJson(validation, artifactValidated, featureJsonBytes, featureSummarySha256)
			<< ",\"safety\":{"
			<< "\"defaultOff\":true"
			<< ",\"requestDriven\":true"
			<< ",\"devOnly\":true"
			<< ",\"gpuWorkSubmitted\":false"
			<< ",\"copyTextureRegionExecuted\":false"
			<< ",\"renderGraphCopyPerformed\":false"
			<< ",\"gpuReadbackPerformed\":false"
			<< ",\"cpuMapPerformed\":false"
			<< ",\"fenceCompletedBeforeCpuMap\":false"
			<< ",\"wicWriterCalled\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"cleanRebuild\":false"
			<< "}"
			<< ",\"limitations\":["
			<< (runtimeSkeleton
				? "\"Runtime skeleton request accepted, but this path does not submit GPU work until a later controlled validation rung runs inside the game.\""
				: "\"No GPU-derived luminance/emissive/alpha values are computed in this no-GPU skeleton.\"")
			<< ",\"Feature sidecar refs are emitted only when a real sidecar JSON artifact is written and hash-pinned.\""
			<< "]"
			<< "}";
		return out.str();
	}

	// JP: AI Runtime 銇竴鐣噸瑕併仾瀹夊叏 gate 銇с仚銆侱iagnostics/VFX/Render 銇?	//     read-only 绯?command 銇犮亼銈掕ū鍙仐銆乸ath traversal銆乮mplicit latest銆?	//     unbounded resolution銆乄IC 鏇搞亶杈笺伩銆佺洿鎺?CPU map 銈掋亾銇撱仹姝倎銇俱仚銆?	// EN: This is the main AI Runtime safety gate. Only read-only Diagnostics,
	//     VFX, and Render commands pass; path traversal, implicit latest, unbounded
	//     resolution, WIC writing, and direct CPU mapping are rejected here.
	std::string BuildRejectedP8RPlusRoiMetricsJson() {
		return "{\"roiAttributionRequested\":false"
			",\"roiAttributionAccepted\":false"
			",\"roiPayloadValidated\":false"
			",\"objectIdHistogramAvailable\":false"
			",\"materialIdHistogramAvailable\":false"
			",\"roiReadbackPerformed\":false"
			",\"fenceCompletedBeforeCpuMap\":false"
			",\"artifactValidated\":false"
			",\"sourceBundleMutation\":false"
			",\"canonicalRoiReplacement\":false"
			",\"runtimeMutation\":false"
			",\"noFakeFeatureRefs\":true}";
	}

	std::string BuildRejectedP8RPlusRoiPayloadJson(const std::string& errorCode) {
		std::ostringstream out;
		out << "{\"accepted\":false"
			<< ",\"status\":\"Rejected\""
			<< ",\"errorCode\":\"" << EscapeJson(errorCode) << "\""
			<< ",\"roiDiagnosis\":null"
			<< ",\"evidenceRefs\":[]"
			<< ",\"missingEvidence\":[\"valid_roi_payload\"]"
			<< ",\"metrics\":" << BuildRejectedP8RPlusRoiMetricsJson()
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP8RPlusRoiAttributionMetricsJson(
		const AiReadOnlyCommandValidation& validation,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		std::ostringstream out;
		out << "{\"roiAttributionRequested\":true"
			<< ",\"roiAttributionAccepted\":true"
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiX\":" << validation.p8rRoiX
			<< ",\"roiY\":" << validation.p8rRoiY
			<< ",\"roiWidth\":" << validation.p8rRoiWidth
			<< ",\"roiHeight\":" << validation.p8rRoiHeight
			<< ",\"roiSampleBudget\":" << (validation.p8rRoiWidth * validation.p8rRoiHeight)
			<< ",\"objectIdHistogramAvailable\":false"
			<< ",\"materialIdHistogramAvailable\":false"
			<< ",\"surfaceAttributionAvailable\":false"
			<< ",\"postProcessAttributionAvailable\":false"
			<< ",\"roiReadbackPerformed\":false"
			<< ",\"cpuMapPerformed\":false"
			<< ",\"fenceCompletedBeforeCpuMap\":false"
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeFeatureRefs\":true}";
		return out.str();
	}

	std::string BuildRoiProvenanceCapabilityJson(
		bool surfaceIdAvailable,
		bool finalColorAvailable,
		bool depthAvailable,
		bool normalAvailable,
		bool prepostDeltaAvailable,
		bool materialContextAvailable,
		bool targetDepthComparisonAvailable = false);
	std::string BuildRoiProcessPathMvpJson(
		bool surfaceIdAvailable,
		bool finalColorAvailable,
		bool depthAvailable,
		bool normalAvailable,
		bool prepostDeltaAvailable,
		bool materialContextAvailable,
		bool targetDepthComparisonAvailable = false);

	std::string BuildP8RPlusRoiAttributionDiagnosisJson(const AiReadOnlyCommandValidation& validation) {
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_roi_attribution_diagnosis\""
			<< ",\"version\":\"0.1\""
			<< ",\"status\":\"BlockedForRuntimeReadback\""
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiAttribution\""
			<< ",\"outputKind\":\"" << kP8RPlusRoiOutputKindSidecarJson << "\""
			<< ",\"roi\":{\"x\":" << validation.p8rRoiX
			<< ",\"y\":" << validation.p8rRoiY
			<< ",\"width\":" << validation.p8rRoiWidth
			<< ",\"height\":" << validation.p8rRoiHeight
			<< ",\"coordinateSpace\":\"" << EscapeJson(validation.p8rCoordinateSpace) << "\""
			<< ",\"source\":\"user_selected_roi\"}"
			<< ",\"surfaceAttribution\":{\"status\":\"blocked_until_id_readback_histogram\""
			<< ",\"dominantObject\":{\"status\":\"unknown\",\"reason\":\"object_id_roi_histogram_not_yet_implemented\"}"
			<< ",\"dominantMaterial\":{\"status\":\"unknown\",\"reason\":\"material_id_roi_histogram_not_yet_implemented\"}"
			<< ",\"objectIdHistogram\":{\"available\":false}"
			<< ",\"materialIdHistogram\":{\"available\":false}}"
			<< ",\"postProcessAttribution\":{\"status\":\"unknown\",\"reason\":\"prepost_final_delta_not_yet_sampled\"}"
			<< ",\"renderPassChain\":{\"available\":\"frame_level_static_only\",\"perPixelDrawCallProvenance\":false}"
			<< ",\"provenanceCapability\":" << BuildRoiProvenanceCapabilityJson(false, false, false, false, false, false)
			<< ",\"processPathMvp\":" << BuildRoiProcessPathMvpJson(false, false, false, false, false, false)
			<< ",\"frameConsistency\":{\"required\":true,\"validated\":false,\"reason\":\"fresh_runtime_run_required\"}"
			<< ",\"sampleCoverage\":{\"required\":true,\"sampleCount\":0,\"reason\":\"roi_readback_not_yet_performed\"}"
			<< ",\"diagnosisClaims\":["
			<< "{\"claim\":\"selected_roi_payload_validated\",\"support\":\"supported\",\"sourceKind\":\"runtime_request_payload\"},"
			<< "{\"claim\":\"dominant_object_or_material\",\"support\":\"missing\",\"sourceKind\":\"runtime_readback_required\"},"
			<< "{\"claim\":\"lighting_or_color_root_cause\",\"support\":\"missing\",\"sourceKind\":\"runtime_readback_required\"}]"
			<< ",\"missingEvidence\":[\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"fresh_frame_consistency_check\"]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_requires_runtime_readback_before_fix_attempt\"}"
			<< ",\"safety\":{\"readOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< ",\"limitations\":["
			<< "\"This skeleton connects the command lifecycle and sidecar shape only.\""
			<< ",\"It intentionally does not claim object/material attribution until ObjectId/MaterialId ROI readback histograms are implemented.\"]"
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusRoiAttributionPayloadJson(
		const AiReadOnlyCommandValidation& validation,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":true"
			<< ",\"status\":\"BlockedForRuntimeReadback\""
			<< ",\"errorCode\":\"p8r_plus_roi_readback_not_implemented\""
			<< ",\"roiDiagnosisAvailable\":true"
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_roi_diagnosis_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"runtime_command\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"roiDiagnosis\":" << BuildP8RPlusRoiAttributionDiagnosisJson(validation)
			<< ",\"metrics\":" << BuildP8RPlusRoiAttributionMetricsJson(validation, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"prepost_final_luminance_delta\"]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildRejectedP8RPlusLightingColorMetricsJson() {
		return "{\"lightingColorDiagnosisRequested\":false"
			",\"lightingColorDiagnosisAccepted\":false"
			",\"roiPayloadValidated\":false"
			",\"surfaceAttributionEvidenceRequired\":true"
			",\"finalColorLuminanceStatsAvailable\":false"
			",\"depthStatsAvailable\":false"
			",\"normalStatsAvailable\":false"
			",\"materialContextAvailable\":false"
			",\"prepostDeltaAvailable\":false"
			",\"artifactValidated\":false"
			",\"sourceBundleMutation\":false"
			",\"canonicalRoiReplacement\":false"
			",\"runtimeMutation\":false"
			",\"noFakeRefs\":true}";
	}

	std::string BuildRejectedP8RPlusLightingColorPayloadJson(const std::string& errorCode) {
		std::ostringstream out;
		out << "{\"accepted\":false"
			<< ",\"status\":\"Rejected\""
			<< ",\"errorCode\":\"" << EscapeJson(errorCode) << "\""
			<< ",\"lightingColorDiagnosis\":null"
			<< ",\"evidenceRefs\":[]"
			<< ",\"missingEvidence\":[\"valid_roi_payload\",\"surface_attribution\",\"final_color_luminance_stats\",\"depth_roi_stats\",\"normal_roi_stats\",\"material_semantic_context\"]"
			<< ",\"metrics\":" << BuildRejectedP8RPlusLightingColorMetricsJson()
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildRejectedP9IOcclusionDepthObjectIdMetricsJson() {
		return "{\"occlusionProbeRequested\":false"
			",\"occlusionProbeAccepted\":false"
			",\"roiPayloadValidated\":false"
			",\"roiSourceAccepted\":false"
			",\"depthStatsAvailable\":false"
			",\"objectIdHistogramAvailable\":false"
			",\"materialIdHistogramAvailable\":false"
			",\"targetVsSceneDepthComparisonAvailable\":false"
			",\"fullClientCaptureRefAvailable\":false"
			",\"trueOcclusionSupported\":false"
			",\"artifactValidated\":false"
			",\"sourceBundleMutation\":false"
			",\"canonicalRoiReplacement\":false"
			",\"runtimeMutation\":false"
			",\"noFakeRefs\":true}";
	}

	std::string BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(const std::string& errorCode) {
		std::ostringstream out;
		out << "{\"accepted\":false"
			<< ",\"status\":\"Rejected\""
			<< ",\"errorCode\":\"" << EscapeJson(errorCode) << "\""
			<< ",\"occlusionProbe\":null"
			<< ",\"evidenceRefs\":[]"
			<< ",\"missingEvidence\":[\"valid_roi_payload\",\"screen_box_runtime_binding\",\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]"
			<< ",\"metrics\":" << BuildRejectedP9IOcclusionDepthObjectIdMetricsJson()
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdMetricsJson(
		const AiReadOnlyCommandValidation& validation,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		std::ostringstream out;
		out << "{\"occlusionProbeRequested\":true"
			<< ",\"occlusionProbeAccepted\":true"
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiSourceAccepted\":" << (validation.p9iRoiSource == "p9i_latest_runtime_screenBox" ? "true" : "false")
			<< ",\"roiSource\":\"" << EscapeJson(validation.p9iRoiSource) << "\""
			<< ",\"requireExactScreenBoxPrecision\":" << (validation.p9iRequireExactScreenBoxPrecision ? "true" : "false")
			<< ",\"depthStatsAvailable\":false"
			<< ",\"objectIdHistogramAvailable\":false"
			<< ",\"materialIdHistogramAvailable\":false"
			<< ",\"targetVsSceneDepthComparisonAvailable\":false"
			<< ",\"fullClientCaptureRefAvailable\":false"
			<< ",\"trueOcclusionSupported\":false"
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeRefs\":true}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdDiagnosisJson(const AiReadOnlyCommandValidation& validation) {
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p9i_occlusion_depth_objectid_probe\""
			<< ",\"version\":\"0.1\""
			<< ",\"status\":\"BlockedForRuntimeDepthObjectIdProbe\""
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiOcclusionDepthObjectId\""
			<< ",\"outputKind\":\"" << kP9IOcclusionDepthObjectIdOutputKindSidecarJson << "\""
			<< ",\"userIntent\":\"roi_true_occlusion_question\""
			<< ",\"normalizedIntent\":{\"kind\":\"render_roi_true_occlusion_depth_objectid_probe\",\"safeAction\":\"read_only_capture_diagnosis\"}"
			<< ",\"domainAdapter\":{\"id\":\"p9i.render_occlusion_depth_objectid_probe\",\"access\":\"CaptureOnly\",\"runtimePath\":\"AiRuntimeHost.ProcessReadOnlyCommands\"}"
			<< ",\"roi\":{\"source\":\"" << EscapeJson(validation.p9iRoiSource) << "\""
			<< ",\"coordinateSpace\":\"" << EscapeJson(validation.p8rCoordinateSpace) << "\""
			<< ",\"requireExactScreenBoxPrecision\":" << (validation.p9iRequireExactScreenBoxPrecision ? "true" : "false")
			<< ",\"numericBoundsAvailable\":false"
			<< ",\"numericBoundsReason\":\"skeleton_uses_latest_runtime_screen_box_binding_contract_only\"}"
			<< ",\"requestedEvidence\":[\"final_color_roi_stats\",\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]"
			<< ",\"depthStats\":{\"available\":false,\"reason\":\"depth_roi_stats_not_yet_sampled_for_this_request\"}"
			<< ",\"objectIdHistogram\":{\"available\":false,\"reason\":\"object_id_roi_histogram_not_yet_sampled_for_this_request\"}"
			<< ",\"materialIdHistogram\":{\"available\":false,\"reason\":\"material_id_roi_histogram_not_yet_sampled_for_this_request\"}"
			<< ",\"targetVsSceneDepthComparison\":{\"available\":false,\"reason\":\"target_depth_vs_scene_depth_not_yet_computed\"}"
			<< ",\"fullClientCaptureRef\":{\"available\":false,\"reason\":\"future_runtime_proof_must_hash_pin_same_request_full_client_capture\"}"
			<< ",\"trueOcclusionVerdict\":{\"status\":\"blocked_with_missingEvidence\",\"support\":\"missing\",\"confidence\":0.0"
			<< ",\"missingEvidence\":[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]}"
			<< ",\"diagnosisClaims\":["
			<< "{\"claimId\":\"roi_source_contract_validated\",\"text\":\"The request is bound to the P9I runtime screenBox source and exact precision requirement.\",\"support\":\"supported\",\"confidence\":0.6,\"evidenceRefs\":[\"runtime_request_payload\"],\"missingEvidence\":[]},"
			<< "{\"claimId\":\"true_occlusion\",\"text\":\"True occlusion is not supported until depth/object/material and target-depth evidence are present for the same request.\",\"support\":\"missing\",\"confidence\":0.0,\"evidenceRefs\":[],\"missingEvidence\":[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\"]}]"
			<< ",\"missingEvidence\":[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]"
			<< ",\"evidenceRefs\":[]"
			<< ",\"resultRefs\":[]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_only_no_fix_attempt_before_true_occlusion_evidence\"}"
			<< ",\"safety\":{\"readOnly\":true,\"captureOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< ",\"closedReason\":\"skeleton_prepared_missing_runtime_depth_objectid_probe\""
			<< ",\"limitations\":[\"This skeleton validates command shape and sidecar contract only.\",\"It does not sample depth, ObjectId, MaterialId, or claim true occlusion yet.\"]"
			<< "}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdPayloadJson(
		const AiReadOnlyCommandValidation& validation,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":true"
			<< ",\"status\":\"BlockedForRuntimeDepthObjectIdProbe\""
			<< ",\"errorCode\":\"p9i_occlusion_depth_objectid_probe_not_implemented\""
			<< ",\"occlusionProbeAvailable\":true"
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_occlusion_probe_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"runtime_command\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"occlusionProbe\":" << BuildP9IOcclusionDepthObjectIdDiagnosisJson(validation)
			<< ",\"metrics\":" << BuildP9IOcclusionDepthObjectIdMetricsJson(validation, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP8RPlusScalarStatsJson(const AiRuntimeP8RPlusScalarStatsSummary& stats) {
		std::ostringstream out;
		out << "{\"available\":" << (stats.available ? "true" : "false")
			<< ",\"sampleCount\":" << stats.sampleCount
			<< ",\"validSampleCount\":" << stats.validSampleCount
			<< ",\"validPixelRatio\":" << stats.validPixelRatio
			<< ",\"minValue\":" << stats.minValue
			<< ",\"maxValue\":" << stats.maxValue
			<< ",\"meanValue\":" << stats.meanValue
			<< ",\"variance\":" << stats.variance
			<< ",\"sourceKind\":\"" << EscapeJson(stats.sourceKind) << "\""
			<< ",\"missingReason\":\"" << EscapeJson(stats.missingReason) << "\""
			<< ",\"histogramBins\":[";
		for (size_t i = 0; i < 16; ++i) {
			if (i != 0) {
				out << ',';
			}
			out << stats.histogramBins[i];
		}
		out << "]}";
		return out.str();
	}

	std::string BuildP8RPlusObjectMaskOnlyStatsJson(const AiRuntimeP8RPlusObjectMaskOnlyStatsSummary& mask) {
		std::ostringstream out;
		out << "{\"available\":" << (mask.available ? "true" : "false")
			<< ",\"dominantObjectId\":" << mask.dominantObjectId
			<< ",\"dominantMaterialId\":" << mask.dominantMaterialId
			<< ",\"sampleCount\":" << mask.sampleCount
			<< ",\"maskedSampleCount\":" << mask.maskedSampleCount
			<< ",\"excludedPixelCount\":" << mask.excludedPixelCount
			<< ",\"maskCoverage\":" << mask.maskCoverage
			<< ",\"sourceKind\":\"" << EscapeJson(mask.sourceKind) << "\""
			<< ",\"missingReason\":\"" << EscapeJson(mask.missingReason) << "\""
			<< ",\"maskRule\":\"objectId == dominantObjectId && materialId == dominantMaterialId\""
			<< ",\"excludedPixelReason\":\"background_or_other_surface\""
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"maskedFinalHdrLuminanceStats\":" << BuildP8RPlusScalarStatsJson(mask.maskedFinalHdrLuminanceStats)
			<< ",\"maskedPostprocessLuminanceStats\":" << BuildP8RPlusScalarStatsJson(mask.maskedPostprocessLuminanceStats)
			<< ",\"maskedDepthStats\":" << BuildP8RPlusScalarStatsJson(mask.maskedDepthStats)
			<< ",\"maskedNormalStats\":" << BuildP8RPlusScalarStatsJson(mask.maskedNormalStats)
			<< ",\"maskedPrepostDelta\":{\"available\":" << (mask.maskedPrepostDeltaAvailable ? "true" : "false")
			<< ",\"maskedPreToPostMeanDelta\":" << mask.maskedPreToPostMeanDelta
			<< ",\"interpretation\":\"" << EscapeJson(mask.interpretation) << "\""
			<< ",\"support\":\"" << (mask.maskedPrepostDeltaAvailable ? "supported" : "missing") << "\"}"
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusBloomChainContributionSampleJson(
		const AiRuntimeP8RPlusBloomChainContributionSampleSummary& sample) {
		std::ostringstream out;
		out << "{\"available\":" << (sample.available ? "true" : "false")
			<< ",\"sourceKind\":\"" << EscapeJson(sample.sourceKind) << "\""
			<< ",\"missingReason\":\"" << EscapeJson(sample.missingReason) << "\""
			<< ",\"bloomPyramidActive\":" << (sample.bloomPyramidActive ? "true" : "false")
			<< ",\"bloomLevelCount\":" << sample.bloomLevelCount
			<< ",\"sampledLevelCount\":" << sample.sampledLevelCount
			<< ",\"bloomChainEnergyPresent\":" << (sample.bloomChainEnergyPresent ? "true" : "false")
			<< ",\"maxLevelMeanLuminance\":" << sample.maxLevelMeanLuminance
			<< ",\"totalSampledMeanLuminance\":" << sample.totalSampledMeanLuminance
			<< ",\"exactFinalPixelContributionSupported\":" << (sample.exactFinalPixelContributionSupported ? "true" : "false")
			<< ",\"gatedNoBloomAblationSupported\":" << (sample.gatedNoBloomAblationSupported ? "true" : "false")
			<< ",\"supportLevel\":\"" << EscapeJson(sample.supportLevel) << "\""
			<< ",\"levels\":[";
		for (size_t i = 0; i < sample.levels.size(); ++i) {
			if (i != 0) {
				out << ',';
			}
			const AiRuntimeP8RPlusBloomChainLevelSampleSummary& level = sample.levels[i];
			out << "{\"available\":" << (level.available ? "true" : "false")
				<< ",\"levelIndex\":" << level.levelIndex
				<< ",\"levelWidth\":" << level.levelWidth
				<< ",\"levelHeight\":" << level.levelHeight
				<< ",\"scaledRoi\":{\"x\":" << level.roiX
				<< ",\"y\":" << level.roiY
				<< ",\"width\":" << level.roiWidth
				<< ",\"height\":" << level.roiHeight << "}"
				<< ",\"rowPitchBytes\":" << level.rowPitchBytes
				<< ",\"readbackBytes\":" << level.readbackBytes
				<< ",\"sourceKind\":\"" << EscapeJson(level.sourceKind) << "\""
				<< ",\"missingReason\":\"" << EscapeJson(level.missingReason) << "\""
				<< ",\"luminanceStats\":" << BuildP8RPlusScalarStatsJson(level.luminanceStats)
				<< "}";
		}
		out << "]"
			<< ",\"missingEvidence\":[";
		bool wroteMissing = false;
		auto appendMissing = [&](const char* value) {
			if (wroteMissing) {
				out << ',';
			}
			out << "\"" << value << "\"";
			wroteMissing = true;
		};
		if (!sample.available) appendMissing("bloom_pyramid_level_roi_readback");
		if (!sample.exactFinalPixelContributionSupported) appendMissing("postprocess_bloom_combine_weight_or_no_bloom_ablation");
		if (!sample.gatedNoBloomAblationSupported) appendMissing("gated_no_bloom_ablation");
		appendMissing("per_pixel_draw_call_history");
		out << "]"
			<< ",\"developerMeaning\":\"" << EscapeJson(sample.developerMeaning) << "\""
			<< ",\"overclaimGuard\":\"Bloom pyramid energy in the selected ROI can support a bloom-chain influence hypothesis, but exact final-pixel bloom contribution still requires combine-weight or gated no-bloom ablation evidence.\""
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusBloomTonemapContributionProbeJson(
		const AiRuntimeP8RPlusBloomTonemapContributionProbeSummary& probe) {
		std::ostringstream out;
		out << "{\"available\":" << (probe.available ? "true" : "false")
			<< ",\"sourceKind\":\"" << EscapeJson(probe.sourceKind) << "\""
			<< ",\"missingReason\":\"" << EscapeJson(probe.missingReason) << "\""
			<< ",\"settingsSnapshot\":{\"available\":" << (probe.settingsSnapshotAvailable ? "true" : "false")
			<< ",\"postLookProfile\":\"" << EscapeJson(probe.postLookProfile) << "\""
			<< ",\"postBloomEnabled\":" << (probe.postBloomEnabled ? "true" : "false")
			<< ",\"postBloomPyramid\":" << (probe.postBloomPyramid ? "true" : "false")
			<< ",\"postBloomQuality\":" << probe.postBloomQuality
			<< ",\"postBloomThreshold\":" << probe.postBloomThreshold
			<< ",\"postBloomSoftKnee\":" << probe.postBloomSoftKnee
			<< ",\"postBloomStrength\":" << probe.postBloomStrength
			<< ",\"postBloomRadius\":" << probe.postBloomRadius
			<< ",\"postToneExposure\":" << probe.postToneExposure
			<< ",\"postToneAces\":" << (probe.postToneAces ? "true" : "false")
			<< ",\"postColorContrast\":" << probe.postColorContrast
			<< ",\"postColorSaturation\":" << probe.postColorSaturation
			<< ",\"postColorVibrance\":" << probe.postColorVibrance
			<< ",\"postColorBlackPoint\":" << probe.postColorBlackPoint
			<< ",\"postOutputGamma\":" << probe.postOutputGamma << "}"
			<< ",\"bloomPyramidSnapshot\":{\"available\":" << (probe.bloomPyramidSnapshotAvailable ? "true" : "false")
			<< ",\"enabled\":" << (probe.bloomPyramidActive ? "true" : "false")
			<< ",\"levelCount\":" << probe.bloomLevelCount
			<< ",\"format\":\"" << EscapeJson(probe.bloomFormat) << "\"}"
			<< ",\"roiEvidence\":{\"fullRoiPreToPostMeanDelta\":" << probe.fullRoiPreToPostMeanDelta
			<< ",\"objectMaskPreToPostMeanDelta\":" << probe.objectMaskPreToPostMeanDelta
			<< ",\"postprocessOrTonemapBrighteningSupported\":" << (probe.postprocessOrTonemapBrighteningSupported ? "true" : "false")
			<< "}"
			<< ",\"supportLevel\":\"" << EscapeJson(probe.supportLevel) << "\""
			<< ",\"bloomSpecificContributionSupported\":" << (probe.bloomSpecificContributionSupported ? "true" : "false")
			<< ",\"toneMappingCurveSampleSupported\":" << (probe.toneMappingCurveSampleSupported ? "true" : "false")
			<< ",\"missingEvidence\":[";
		bool wroteMissing = false;
		auto appendMissing = [&](const char* value) {
			if (wroteMissing) {
				out << ',';
			}
			out << "\"" << value << "\"";
			wroteMissing = true;
		};
		if (!probe.bloomSpecificContributionSupported) appendMissing("bloom_chain_contribution_sample");
		if (!probe.toneMappingCurveSampleSupported) appendMissing("tone_mapping_curve_sample");
		appendMissing("per_pixel_draw_call_history");
		out << "]"
			<< ",\"developerMeaning\":\"" << EscapeJson(probe.developerMeaning) << "\""
			<< ",\"overclaimGuard\":\"Bloom-specific root cause is unsupported until request-scoped bloom contribution sample or gated no-bloom ablation evidence exists.\""
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusIdHistogramJson(const AiRuntimeP8RPlusIdHistogramSummary& histogram);

	std::string BuildRoiProvenanceCapabilityJson(
		const bool surfaceIdAvailable,
		const bool finalColorAvailable,
		const bool depthAvailable,
		const bool normalAvailable,
		const bool prepostDeltaAvailable,
		const bool materialContextAvailable,
		const bool targetDepthComparisonAvailable) {
		std::ostringstream out;
		out << "{"
			<< "\"mvpName\":\"bounded_roi_runtime_provenance\""
			<< ",\"isFullRenderDocReplacement\":false"
			<< ",\"perPixelDrawCallHistory\":false"
			<< ",\"shaderLineTrace\":false"
			<< ",\"surfaceIdAttribution\":\"" << (surfaceIdAvailable ? "supported" : "missing_or_zero_coverage") << "\""
			<< ",\"finalColorStats\":\"" << (finalColorAvailable ? "supported" : "missing") << "\""
			<< ",\"depthStats\":\"" << (depthAvailable ? "supported" : "missing") << "\""
			<< ",\"normalStats\":\"" << (normalAvailable ? "supported" : "missing") << "\""
			<< ",\"prepostDelta\":\"" << (prepostDeltaAvailable ? "supported" : "missing") << "\""
			<< ",\"materialSemanticContext\":\"" << (materialContextAvailable ? "partial_or_supported" : "missing") << "\""
			<< ",\"targetDepthComparison\":\"" << (targetDepthComparisonAvailable ? "partial" : "missing") << "\""
			<< ",\"renderPassChain\":\"frame_level_static_or_debug_dump_only\""
			<< ",\"canAnswer\":[";
		bool wrote = false;
		auto appendAnswer = [&](const char* value) {
			if (wrote) out << ',';
			out << "\"" << value << "\"";
			wrote = true;
		};
		appendAnswer("whether_the_roi_payload_was_bounded_and_explicit");
		if (surfaceIdAvailable) appendAnswer("dominant_opaque_object_material_id_coverage");
		if (finalColorAvailable) appendAnswer("final_color_luminance_distribution");
		if (depthAvailable) appendAnswer("roi_depth_distribution");
		if (targetDepthComparisonAvailable) appendAnswer("partial_target_vs_scene_depth_relation");
		out << "]"
			<< ",\"cannotAnswer\":["
			<< "\"full_pixel_draw_call_history\""
			<< ",\"shader_line_that_produced_pixel\""
			<< ",\"complete_transparent_or_particle_attribution\""
			<< ",\"complete_postprocess_causal_root_cause\""
			<< "]"
			<< ",\"developerSummary\":\"This report is a bounded runtime ROI evidence chain, not a full graphics debugger pixel history.\""
			<< "}";
		return out.str();
	}

	std::string BuildRoiProcessPathMvpJson(
		const bool surfaceIdAvailable,
		const bool finalColorAvailable,
		const bool depthAvailable,
		const bool normalAvailable,
		const bool prepostDeltaAvailable,
		const bool materialContextAvailable,
		const bool targetDepthComparisonAvailable) {
		std::ostringstream out;
		out << "["
			<< "{\"stage\":\"user_selected_roi\",\"support\":\"supported\",\"evidence\":\"runtime_request_payload\",\"note\":\"full_client_physical_pixels_bounded_roi\"}"
			<< ",{\"stage\":\"opaque_surface_id_buffer\",\"support\":\"" << (surfaceIdAvailable ? "supported" : "missing_or_zero_coverage") << "\",\"evidence\":\"object_id_material_id_roi_histograms\",\"note\":\"opaque_primitive_static_id_writer_path_only\"}"
			<< ",{\"stage\":\"final_hdr_color\",\"support\":\"" << (finalColorAvailable ? "supported" : "missing") << "\",\"evidence\":\"final_color_luminance_roi_stats\",\"note\":\"bounded_copy_readback_after_render_target\"}"
			<< ",{\"stage\":\"depth\",\"support\":\"" << (depthAvailable ? "supported" : "missing") << "\",\"evidence\":\"depth_roi_stats\",\"note\":\"currently_available_in_depth_objectid_probe_path_when_requested\"}"
			<< ",{\"stage\":\"normal\",\"support\":\"" << (normalAvailable ? "supported" : "missing") << "\",\"evidence\":\"normal_roi_stats\",\"note\":\"gbuffer_normal_roughness_roi_readback_when_same_request_buffer_is_available\"}"
			<< ",{\"stage\":\"material_semantics\",\"support\":\"" << (materialContextAvailable ? "partial_or_supported" : "missing") << "\",\"evidence\":\"material_id_to_runtime_metadata\",\"note\":\"id_histogram_exists_before_full_material_name_shader_mapping\"}"
			<< ",{\"stage\":\"prepost_delta\",\"support\":\"" << (prepostDeltaAvailable ? "supported" : "missing") << "\",\"evidence\":\"prepost_final_luminance_delta\",\"note\":\"not_yet_sampled\"}"
			<< ",{\"stage\":\"target_depth_relation\",\"support\":\"" << (targetDepthComparisonAvailable ? "partial" : "missing") << "\",\"evidence\":\"target_vs_scene_depth_comparison\",\"note\":\"requires_explicit_target_binding_for_confirmed_occlusion\"}"
			<< ",{\"stage\":\"postprocess_pass_chain\",\"support\":\"frame_level_only\",\"evidence\":\"render_pass_chain_static_summary\",\"note\":\"not_per_pixel_draw_call_or_shader_history\"}"
			<< "]";
		return out.str();
	}

	const char* DecodePrimitiveMaterialKindName(uint32_t materialId) {
		switch (materialId >= 0x1000u ? (materialId - 0x1000u) : 0xFFFFFFFFu) {
		case 0u: return "Cube";
		case 1u: return "Sphere";
		case 2u: return "Cylinder";
		case 3u: return "Capsule";
		case 4u: return "Cone";
		case 5u: return "Plane";
		default: return "UnknownPrimitiveKind";
		}
	}

	bool DecodeP8RPlusMaterialId(
		uint32_t materialId,
		std::string& encoding,
		std::string& decodedClass,
		uint32_t& decodedAssetId,
		uint32_t& decodedMaterialSlot) {
		encoding = "missing";
		decodedClass = "unknown";
		decodedAssetId = 0;
		decodedMaterialSlot = 0;
		if (materialId == 0) {
			encoding = "zero_clear_or_unattributed";
			decodedClass = "NoDominantMaterial";
			return false;
		}
		if ((materialId & 0x200000u) != 0u) {
			encoding = "static_model_material_slot";
			decodedClass = "StaticModel";
			decodedAssetId = ((materialId & ~0x200000u) >> 8) & 0xFFFFu;
			decodedMaterialSlot = materialId & 0xFFu;
			return true;
		}
		if (materialId >= 0x1000u) {
			encoding = "primitive_mesh_material_kind";
			decodedClass = DecodePrimitiveMaterialKindName(materialId);
			return true;
		}
		encoding = "nonzero_unknown_encoding";
		decodedClass = "UnknownRuntimeEncoding";
		return true;
	}

	std::string BuildP8RPlusStaticMaterialTextureBindingSummaryJson(
		const AiRuntimeP8RPlusStaticMaterialSlotMetadata* metadata) {
		if (!metadata || !metadata->available) {
			return "{\"available\":false,\"reason\":\"static_model_material_slot_metadata_not_available\"}";
		}
		std::ostringstream out;
		out << "{\"available\":true"
			<< ",\"baseColorTexturePath\":\"" << EscapeJson(metadata->baseColorTexturePath) << "\""
			<< ",\"normalTexturePath\":\"" << EscapeJson(metadata->normalTexturePath) << "\""
			<< ",\"roughnessTexturePath\":\"" << EscapeJson(metadata->roughnessTexturePath) << "\""
			<< ",\"metallicTexturePath\":\"" << EscapeJson(metadata->metallicTexturePath) << "\""
			<< ",\"aoTexturePath\":\"" << EscapeJson(metadata->aoTexturePath) << "\""
			<< ",\"emissiveTexturePath\":\"" << EscapeJson(metadata->emissiveTexturePath) << "\""
			<< ",\"lightingModel\":\"" << EscapeJson(metadata->lightingModel) << "\""
			<< ",\"shaderVariant\":\"" << EscapeJson(metadata->shaderVariant) << "\""
			<< ",\"hasBaseColorTexture\":" << (!metadata->baseColorTexturePath.empty() ? "true" : "false")
			<< ",\"hasNormalTexture\":" << (!metadata->normalTexturePath.empty() ? "true" : "false")
			<< ",\"hasRoughnessTexture\":" << (!metadata->roughnessTexturePath.empty() ? "true" : "false")
			<< ",\"hasMetallicTexture\":" << (!metadata->metallicTexturePath.empty() ? "true" : "false")
			<< ",\"hasAoTexture\":" << (!metadata->aoTexturePath.empty() ? "true" : "false")
			<< ",\"hasEmissiveTexture\":" << (!metadata->emissiveTexturePath.empty() ? "true" : "false")
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusRenderSubmissionMetadataLookupJson(
		uint32_t dominantObjectId,
		uint32_t dominantMaterialId,
		bool objectHistogram,
		bool materialHistogram,
		const AiRuntimeP8RPlusStaticMaterialSlotMetadata* staticMaterialMetadata = nullptr) {
		std::string encoding;
		std::string decodedClass;
		uint32_t decodedAssetId = 0;
		uint32_t decodedMaterialSlot = 0;
		const bool decoded = DecodeP8RPlusMaterialId(
			dominantMaterialId,
			encoding,
			decodedClass,
			decodedAssetId,
			decodedMaterialSlot);
		const bool objectNonZero = objectHistogram && dominantObjectId != 0;
		const bool materialNonZero = materialHistogram && dominantMaterialId != 0;

		const char* lookupStatus = "missing_or_zero";
		const char* renderObjectKind = "unknown";
		const char* renderPath = "unknown";
		const char* confidence = "none";
		const char* materialFamily = "unknown";
		const char* objectIdSource = "missing";
		const char* materialIdSource = "missing";
		const bool staticMetadataAvailable =
			encoding == "static_model_material_slot" &&
			staticMaterialMetadata &&
			staticMaterialMetadata->available;
		const std::string assetLookupStatus = encoding == "static_model_material_slot"
			? (staticMaterialMetadata ? staticMaterialMetadata->assetLookupStatus : "static_model_asset_record_not_attached")
			: "not_applicable";
		if (objectNonZero && materialNonZero && encoding == "primitive_mesh_material_kind") {
			lookupStatus = "supported_by_id_encoding";
			renderObjectKind = "PrimitiveMesh";
			renderPath = "PrimitiveRenderer.DrawIdTargets";
			confidence = "medium_high_for_render_path_and_primitive_kind";
			materialFamily = decodedClass.c_str();
			objectIdSource = "RenderSubmission.object.id";
			materialIdSource = "0x1000 + PrimitiveMeshKind";
		}
		else if (objectNonZero && materialNonZero && encoding == "static_model_material_slot") {
			lookupStatus = staticMetadataAvailable
				? "supported_static_model_asset_slot_metadata"
				: "partial_static_model_asset_slot";
			renderObjectKind = "StaticModel";
			renderPath = "PrimitiveRenderer.DrawIdTargets";
			confidence = staticMetadataAvailable
				? "medium_high_for_asset_slot_and_texture_bindings"
				: "medium_for_render_path_low_for_asset_name_until_asset_table_attached";
			materialFamily = "StaticModelMaterialSlot";
			objectIdSource = "RenderSubmission.object.id";
			materialIdSource = "0x200000 | (RenderAssetHandle.id << 8) | materialSlot";
		}
		else if (objectHistogram && materialHistogram) {
			lookupStatus = "histogram_available_but_unattributed";
			confidence = "low";
			objectIdSource = "ObjectId histogram";
			materialIdSource = "MaterialId histogram";
		}

		std::ostringstream out;
		out << "{\"available\":" << ((objectHistogram && materialHistogram) ? "true" : "false")
			<< ",\"lookupStatus\":\"" << lookupStatus << "\""
			<< ",\"sourceKind\":\"live_runtime_id_histogram_plus_engine_id_encoding\""
			<< ",\"dominantObjectId\":" << dominantObjectId
			<< ",\"dominantMaterialId\":" << dominantMaterialId
			<< ",\"renderObjectKind\":\"" << renderObjectKind << "\""
			<< ",\"renderPath\":\"" << renderPath << "\""
			<< ",\"objectIdSource\":\"" << objectIdSource << "\""
			<< ",\"materialIdSource\":\"" << materialIdSource << "\""
			<< ",\"assetLookupStatus\":\"" << EscapeJson(assetLookupStatus) << "\""
			<< ",\"materialEncoding\":\"" << encoding << "\""
			<< ",\"materialFamily\":\"" << materialFamily << "\""
			<< ",\"decodedClass\":\"" << decodedClass << "\""
			<< ",\"decodedAssetId\":" << decodedAssetId
			<< ",\"decodedMaterialSlot\":" << decodedMaterialSlot
			<< ",\"staticAssetId\":" << (staticMaterialMetadata ? staticMaterialMetadata->assetId : decodedAssetId)
			<< ",\"materialSlot\":" << (staticMaterialMetadata ? staticMaterialMetadata->materialSlot : decodedMaterialSlot)
			<< ",\"confidence\":\"" << confidence << "\""
			<< ",\"canNameConcreteAsset\":" << (staticMetadataAvailable ? "true" : "false")
			<< ",\"canNameConcreteMaterial\":" << ((encoding == "primitive_mesh_material_kind" || staticMetadataAvailable) ? "true" : "false")
			<< ",\"concreteMaterialName\":\"" << EscapeJson(staticMetadataAvailable
				? staticMaterialMetadata->materialSlotNameOrIndex
				: (encoding == "primitive_mesh_material_kind" ? decodedClass : "")) << "\""
			<< ",\"assetPathOrDebugLabel\":\"" << EscapeJson(staticMetadataAvailable ? staticMaterialMetadata->assetPathOrDebugLabel : "") << "\""
			<< ",\"materialSlotNameOrIndex\":\"" << EscapeJson(staticMetadataAvailable ? staticMaterialMetadata->materialSlotNameOrIndex : "") << "\""
			<< ",\"textureBindingSummary\":" << BuildP8RPlusStaticMaterialTextureBindingSummaryJson(staticMetadataAvailable ? staticMaterialMetadata : nullptr)
			<< ",\"missingMetadata\":[";
		bool wroteMissing = false;
		auto appendMissing = [&](const char* value) {
			if (wroteMissing) out << ',';
			out << "\"" << value << "\"";
			wroteMissing = true;
		};
		if (!decoded) {
			appendMissing("non_zero_material_id_encoding");
		}
		if (encoding != "primitive_mesh_material_kind" && !staticMetadataAvailable) {
			appendMissing("concrete_material_name");
		}
		if (!staticMetadataAvailable) {
			appendMissing("render_submission_debug_label");
			appendMissing("shader_variant_name");
			appendMissing("texture_bindings");
		}
		if (staticMaterialMetadata && !staticMaterialMetadata->missingMetadata.empty()) {
			appendMissing(staticMaterialMetadata->missingMetadata.c_str());
		}
		appendMissing("per_draw_call_history");
		out << "]"
			<< ",\"developerMeaning\":\"";
		if (encoding == "primitive_mesh_material_kind") {
			out << "This ROI is dominated by a primitive-mesh ID path. The material family can be named from the engine ID encoding, but this still is not per-pixel draw-call history.";
		}
		else if (encoding == "static_model_material_slot" && staticMetadataAvailable) {
			out << "This ROI is dominated by a static-model material slot ID. The runtime asset table can name the source asset, slot, shader variant, and texture binding summary for developer inspection.";
		}
		else if (encoding == "static_model_material_slot") {
			out << "This ROI is dominated by a static-model material slot ID. The asset id and material slot are decoded, but asset/material names need a render submission metadata table.";
		}
		else {
			out << "The ROI does not have a non-zero supported material encoding, so concrete render submission naming remains unavailable.";
		}
		out << "\""
			<< ",\"overclaimGuard\":\"This lookup decodes engine ID conventions and render path only. It does not prove exact shader lines, full material texture provenance, or transparent/postprocess ownership.\""
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusMaterialSemanticContextJson(
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		const bool objectHistogram = summary.objectIdHistogram.available;
		const bool materialHistogram = summary.materialIdHistogram.available;
		const uint32_t dominantObjectId = summary.objectIdHistogram.dominantId;
		const uint32_t dominantMaterialId = summary.materialIdHistogram.dominantId;
		const bool objectNonZero = objectHistogram && dominantObjectId != 0;
		const bool materialNonZero = materialHistogram && dominantMaterialId != 0;
		const double objectUnknownCoverage = summary.objectIdHistogram.sampleCount > 0
			? static_cast<double>(summary.objectIdHistogram.unknownIdCount) / static_cast<double>(summary.objectIdHistogram.sampleCount)
			: 0.0;
		const double materialUnknownCoverage = summary.materialIdHistogram.sampleCount > 0
			? static_cast<double>(summary.materialIdHistogram.unknownIdCount) / static_cast<double>(summary.materialIdHistogram.sampleCount)
			: 0.0;

		std::string materialEncoding;
		std::string decodedKind;
		uint32_t decodedAssetId = 0;
		uint32_t decodedSlot = 0;
		DecodeP8RPlusMaterialId(dominantMaterialId, materialEncoding, decodedKind, decodedAssetId, decodedSlot);

		const char* supportLevel = "missing";
		if (objectNonZero && materialNonZero) {
			supportLevel = "id_supported_metadata_partial";
		}
		else if (objectHistogram && materialHistogram) {
			supportLevel = "histogram_supported_but_zero_or_unattributed";
		}
		std::ostringstream out;
		out << "{"
			<< "\"available\":" << ((objectHistogram && materialHistogram) ? "true" : "false")
			<< ",\"supportLevel\":\"" << supportLevel << "\""
			<< ",\"sourceKind\":\"live_runtime_object_material_id_histogram\""
			<< ",\"metadataLookupLevel\":\"id_encoding_plus_render_path\""
			<< ",\"object\":{\"dominantId\":" << dominantObjectId
			<< ",\"dominantCoverage\":" << summary.objectIdHistogram.dominantCoverage
			<< ",\"unknownCoverage\":" << objectUnknownCoverage
			<< ",\"nonZeroAttribution\":" << (objectNonZero ? "true" : "false")
			<< ",\"meaning\":\"" << (objectNonZero
				? "dominant runtime render object id is present and can be linked to the ID writer path, but object display name/debug label still requires render submission metadata"
				: "dominant object id is zero; selected ROI is likely clear/background, terrain/postprocess, or a renderer without ID-pass coverage") << "\"}"
			<< ",\"material\":{\"dominantId\":" << dominantMaterialId
			<< ",\"dominantCoverage\":" << summary.materialIdHistogram.dominantCoverage
			<< ",\"unknownCoverage\":" << materialUnknownCoverage
			<< ",\"nonZeroAttribution\":" << (materialNonZero ? "true" : "false")
			<< ",\"encoding\":\"" << materialEncoding << "\""
			<< ",\"decodedKind\":\"" << decodedKind << "\""
			<< ",\"decodedAssetId\":" << decodedAssetId
			<< ",\"decodedMaterialSlot\":" << decodedSlot
			<< ",\"meaning\":\"" << (materialNonZero
				? "dominant material id can be classified by engine encoding and render path; shader/texture provenance is still partial"
				: "dominant material id is zero; do not blame a specific material until renderer ID coverage or ROI target binding is improved") << "\"}"
			<< ",\"renderSubmissionMetadataLookup\":" << BuildP8RPlusRenderSubmissionMetadataLookupJson(
				dominantObjectId,
				dominantMaterialId,
				objectHistogram,
				materialHistogram,
				&summary.staticMaterialSlotMetadata)
			<< ",\"limitations\":["
			<< "\"This is not full material/shader/texture provenance.\""
			<< ",\"It decodes runtime ID classes, render path, and primitive material family where supported.\""
			<< ",\"Transparent, particle, terrain, HUD, and postprocess attribution may remain unknown in this MVP.\""
			<< "]}";
		return out.str();
	}

	std::string BuildP8RPlusRendererIdCoverageSummaryJson(
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		const bool objectHistogram = summary.objectIdHistogram.available;
		const bool materialHistogram = summary.materialIdHistogram.available;
		const bool histogramsAvailable = objectHistogram && materialHistogram;
		const uint32_t dominantObjectId = summary.objectIdHistogram.dominantId;
		const uint32_t dominantMaterialId = summary.materialIdHistogram.dominantId;
		const bool objectNonZero = objectHistogram && dominantObjectId != 0;
		const bool materialNonZero = materialHistogram && dominantMaterialId != 0;
		const double objectZeroCoverage = summary.objectIdHistogram.sampleCount > 0
			? static_cast<double>(summary.objectIdHistogram.unknownIdCount) / static_cast<double>(summary.objectIdHistogram.sampleCount)
			: 0.0;
		const double materialZeroCoverage = summary.materialIdHistogram.sampleCount > 0
			? static_cast<double>(summary.materialIdHistogram.unknownIdCount) / static_cast<double>(summary.materialIdHistogram.sampleCount)
			: 0.0;
		const bool depthAvailable = summary.depthStatsAvailable || summary.depthStats.available;
		const double farDepthRatio = depthAvailable && summary.depthStats.validSampleCount > 0
			? static_cast<double>(summary.depthStats.histogramBins[15]) / static_cast<double>(summary.depthStats.validSampleCount)
			: 0.0;
		const bool zeroDominated = histogramsAvailable && objectZeroCoverage >= 0.95 && materialZeroCoverage >= 0.95;

		std::string materialEncoding;
		std::string decodedMaterialClass;
		uint32_t decodedAssetId = 0;
		uint32_t decodedMaterialSlot = 0;
		DecodeP8RPlusMaterialId(dominantMaterialId, materialEncoding, decodedMaterialClass, decodedAssetId, decodedMaterialSlot);

		const char* coverageState = "missing_id_histograms";
		const char* developerMeaning = "ObjectId/MaterialId histograms are missing, so this report cannot discuss renderer ID coverage.";
		if (objectNonZero && materialNonZero) {
			coverageState = "nonzero_runtime_ids_present";
			developerMeaning = "The ROI contains non-zero runtime ObjectId/MaterialId samples; decode the ID class before naming a concrete model or material.";
		}
		else if (zeroDominated && farDepthRatio > 0.50) {
			coverageState = "zero_ids_likely_background_far_depth_or_id_writer_gap";
			developerMeaning = "The ROI is dominated by zero ObjectId/MaterialId and far-depth samples; this usually points to sky/background/clear coverage or an area outside the current opaque ID writer path, not a proven material bug.";
		}
		else if (zeroDominated) {
			coverageState = "zero_ids_likely_unattributed_renderer_or_roi_binding_gap";
			developerMeaning = "The ROI has valid channel readback but ID coverage is all zero; inspect whether this renderer/path writes ObjectId/MaterialId before blaming a specific material.";
		}
		else if (histogramsAvailable) {
			coverageState = "mixed_or_partial_runtime_id_coverage";
			developerMeaning = "The ROI has partial runtime ID coverage; inspect topBins and zero coverage before making object/material claims.";
		}

		std::ostringstream out;
		out << "{\"available\":" << (histogramsAvailable ? "true" : "false")
			<< ",\"summaryKind\":\"renderer_id_coverage_and_material_metadata_lookup\""
			<< ",\"sourceKind\":\"derived_from_live_runtime_object_material_id_histograms_and_static_code_audit\""
			<< ",\"coverageState\":\"" << coverageState << "\""
			<< ",\"dominantObjectId\":" << dominantObjectId
			<< ",\"dominantMaterialId\":" << dominantMaterialId
			<< ",\"objectZeroCoverage\":" << objectZeroCoverage
			<< ",\"materialZeroCoverage\":" << materialZeroCoverage
			<< ",\"farDepthRatio\":" << farDepthRatio
			<< ",\"idWriterCoverage\":{\"knownSupportedPaths\":["
			<< "\"PrimitiveRenderer.DrawIdTargets primitive mesh ObjectId/MaterialId\""
			<< ",\"PrimitiveRenderer.DrawIdTargets static model material slot ObjectId/MaterialId\""
			<< "]"
			<< ",\"knownZeroOrWeakPaths\":["
			<< "\"GBuffer.ResolveFromForward bootstrap shader writes ObjectId/MaterialId as zero by design\""
			<< ",\"sky/background/far-depth clear regions have no surface owner in this MVP\""
			<< ",\"terrain, particles, HUD, transparent effects, and postprocess overlays may remain unattributed until their ID writer coverage is implemented\""
			<< "]"
			<< ",\"shaderEvidence\":[\"Res/primitive_id_ps.hlsl writes runtime ids\",\"Res/gbuffer_from_forward_ps.hlsl writes zero ids for bootstrap resolve\"]}"
			<< ",\"decodedMaterial\":{\"encoding\":\"" << materialEncoding << "\""
			<< ",\"class\":\"" << decodedMaterialClass << "\""
			<< ",\"assetId\":" << decodedAssetId
			<< ",\"materialSlot\":" << decodedMaterialSlot << "}"
			<< ",\"renderSubmissionMetadataLookup\":" << BuildP8RPlusRenderSubmissionMetadataLookupJson(
				dominantObjectId,
				dominantMaterialId,
				objectHistogram,
				materialHistogram,
				&summary.staticMaterialSlotMetadata)
			<< ",\"developerMeaning\":\"" << EscapeJson(developerMeaning) << "\""
			<< ",\"nextDebug\":[";
		bool wrote = false;
		auto append = [&](const char* value) {
			if (wrote) out << ',';
			out << "\"" << value << "\"";
			wrote = true;
		};
		if (zeroDominated) {
			append("verify_roi_binding_against_full_client_capture_and_depth_distribution");
			append("inspect_PrimitiveRenderer_DrawIdTargets_submission_coverage_for_selected_frame");
			append("add_or_validate_ID_writer_for_terrain_particles_hud_or_target_renderer_if_ROI_is_not_background");
		}
		else if (objectNonZero || materialNonZero) {
			append("inspect_renderSubmissionMetadataLookup_for_render_path_and_material_family");
			append("link_material_id_to_material_name_shader_texture_metadata");
		}
		else {
			append("collect_object_material_histograms_before_surface_claims");
		}
		append("keep_surface_attribution_separate_from_postprocess_luminance_delta");
		out << "],\"overclaimGuard\":\"This summary explains ID coverage and metadata gaps. It is not exact draw-call history, shader-line trace, or automatic material naming unless runtime metadata is attached.\"}";
		return out.str();
	}

	std::string BuildP8RPlusPrepostDeltaJson(const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		std::ostringstream out;
		if (!summary.prepostDeltaAvailable) {
			out << "{\"available\":false"
				<< ",\"support\":\"missing\""
				<< ",\"reason\":\"prepost_final_luminance_delta_not_yet_sampled\""
				<< ",\"requiredBuffers\":[\"pre_tonemap_or_pre_postprocess_hdr_color\",\"post_tonemap_or_postprocess_color\",\"final_color\"]"
				<< ",\"nextCapturePlan\":\"Capture same-request luminance before and after tone/bloom/postprocess to separate material/lighting from postprocess changes.\""
				<< ",\"overclaimGuard\":\"Do not attribute brightness differences to bloom, tone mapping, material, or light intensity until this delta is sampled.\""
				<< "}";
			return out.str();
		}

		const double hdrMean = summary.finalColorLuminanceStats.meanValue;
		const double postMean = summary.postProcessBackbufferLuminanceStats.meanValue;
		const double preToPostMeanDelta = postMean - hdrMean;
		const double absPreToPostMeanDelta = std::fabs(preToPostMeanDelta);
		const char* largestDeltaStage = absPreToPostMeanDelta > 0.10
			? "hdr_to_postprocess_backbuffer"
			: "no_large_mean_luminance_shift";
		const char* direction = preToPostMeanDelta > 0.10
			? "postprocess_or_tonemap_makes_roi_brighter"
			: (preToPostMeanDelta < -0.10
				? "postprocess_or_tonemap_makes_roi_darker"
				: "postprocess_delta_is_small");
		out << "{\"available\":true"
			<< ",\"support\":\"partial\""
			<< ",\"reason\":\"same_request_hdr_and_postprocess_backbuffer_luminance_sampled\""
			<< ",\"sourceKind\":\"live_runtime_same_request_hdr_to_backbuffer_luminance_delta\""
			<< ",\"preLuminanceStats\":" << BuildP8RPlusScalarStatsJson(summary.finalColorLuminanceStats)
			<< ",\"postLuminanceStats\":" << BuildP8RPlusScalarStatsJson(summary.postProcessBackbufferLuminanceStats)
			<< ",\"finalLuminanceStats\":" << BuildP8RPlusScalarStatsJson(summary.postProcessBackbufferLuminanceStats)
			<< ",\"preToPostMeanDelta\":" << preToPostMeanDelta
			<< ",\"postToFinalMeanDelta\":0"
			<< ",\"largestDeltaStage\":\"" << largestDeltaStage << "\""
			<< ",\"interpretation\":\"" << direction << "\""
			<< ",\"developerNote\":\"This compares the same ROI between HDR color before postprocess and the postprocess backbuffer. It narrows whether the suspicious brightness is already present before postprocess or amplified after it.\""
			<< ",\"missingEvidence\":[\"per_pass_lighting_contribution\",\"bloom_chain_contribution\",\"tone_mapping_curve_sample\",\"per_pixel_draw_call_history\"]"
			<< ",\"overclaimGuard\":\"This is a bounded luminance delta, not a complete shader or draw-call provenance trace.\""
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusPixelSourceProcessSummaryJson(
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		const bool surfaceIdsAvailable = summary.objectIdHistogram.available && summary.materialIdHistogram.available;
		const bool objectNonZero = summary.objectIdHistogram.available && summary.objectIdHistogram.dominantId != 0;
		const bool materialNonZero = summary.materialIdHistogram.available && summary.materialIdHistogram.dominantId != 0;
		const bool surfaceOwnerSupported = surfaceIdsAvailable && objectNonZero && materialNonZero;
		const bool hdrAvailable = summary.finalColorLuminanceStats.available;
		const bool postAvailable = summary.postProcessBackbufferLuminanceStats.available;
		const bool depthAvailable = summary.depthStatsAvailable || summary.depthStats.available;
		const bool normalAvailable = summary.normalStatsAvailable || summary.normalStats.available;
		const bool processSummaryAvailable =
			surfaceIdsAvailable ||
			hdrAvailable ||
			postAvailable ||
			depthAvailable ||
			normalAvailable ||
			summary.prepostDeltaAvailable;
		const double surfaceCoverage = surfaceIdsAvailable
			? (std::min)(summary.objectIdHistogram.dominantCoverage, summary.materialIdHistogram.dominantCoverage)
			: 0.0;
		const char* ownerSupport = surfaceOwnerSupported
			? "supported_id_coverage"
			: (surfaceIdsAvailable ? "histogram_available_but_owner_unknown_or_zero" : "missing");
		const char* answerClass = summary.prepostDeltaAvailable
			? "can_explain_roi_luminance_path_at_channel_level"
			: "can_explain_partial_roi_source_channels_only";

		std::ostringstream out;
		out << "{\"available\":" << (processSummaryAvailable ? "true" : "false")
			<< ",\"summaryKind\":\"bounded_roi_pixel_source_process_summary\""
			<< ",\"sourceKind\":\"derived_from_same_request_runtime_readbacks\""
			<< ",\"answerClass\":\"" << answerClass << "\""
			<< ",\"surfaceOwner\":{\"support\":\"" << ownerSupport << "\""
			<< ",\"dominantObjectId\":" << summary.objectIdHistogram.dominantId
			<< ",\"dominantMaterialId\":" << summary.materialIdHistogram.dominantId
			<< ",\"dominantCoverage\":" << surfaceCoverage
			<< ",\"objectCoverage\":" << summary.objectIdHistogram.dominantCoverage
			<< ",\"materialCoverage\":" << summary.materialIdHistogram.dominantCoverage
			<< ",\"renderSubmissionMetadataLookup\":" << BuildP8RPlusRenderSubmissionMetadataLookupJson(
				summary.objectIdHistogram.dominantId,
				summary.materialIdHistogram.dominantId,
				summary.objectIdHistogram.available,
				summary.materialIdHistogram.available,
				&summary.staticMaterialSlotMetadata)
			<< ",\"caveat\":\"Object/material IDs identify bounded runtime ID coverage, not a full draw call or shader-line history.\"}"
			<< ",\"channelEvidence\":{\"hdrColor\":\"" << (hdrAvailable ? "supported" : "missing") << "\""
			<< ",\"postProcessBackbuffer\":\"" << (postAvailable ? "supported" : "missing") << "\""
			<< ",\"prepostDelta\":\"" << (summary.prepostDeltaAvailable ? "partial" : "missing") << "\""
			<< ",\"depth\":\"" << (depthAvailable ? "supported" : "missing") << "\""
			<< ",\"normal\":\"" << (normalAvailable ? "supported" : "missing") << "\""
			<< ",\"materialSemanticContext\":\"" << (summary.materialContextAvailable ? "partial_or_supported" : "missing_or_zero") << "\"}"
			<< ",\"rendererIdCoverage\":" << BuildP8RPlusRendererIdCoverageSummaryJson(summary)
			<< ",\"processPath\":" << BuildRoiProcessPathMvpJson(surfaceIdsAvailable, hdrAvailable, depthAvailable, normalAvailable, summary.prepostDeltaAvailable, summary.materialContextAvailable)
			<< ",\"canAnswer\":[";
		bool wrote = false;
		auto append = [&](const char* value) {
			if (wrote) out << ',';
			out << "\"" << value << "\"";
			wrote = true;
		};
		append("whether_the_roi_request_was_bounded_and_runtime_backed");
		if (surfaceIdsAvailable) append("dominant_object_material_id_coverage_or_zero_gap");
		if (surfaceOwnerSupported) append("runtime_render_path_and_material_family_for_supported_id_encoding");
		if (hdrAvailable) append("hdr_luminance_distribution_before_postprocess");
		if (postAvailable) append("postprocess_backbuffer_luminance_distribution");
		if (summary.prepostDeltaAvailable) append("whether_postprocess_backbuffer_makes_the_roi_brighter_or_darker_at_mean_luminance_level");
		if (depthAvailable) append("roi_depth_distribution");
		if (normalAvailable) append("roi_normal_or_facing_distribution");
		out << "]"
			<< ",\"cannotAnswer\":["
			<< "\"exact_model_material_name_when_id_metadata_lookup_is_missing\""
			<< ",\"exact_draw_call_that_produced_each_pixel\""
			<< ",\"shader_line_that_caused_the_pixel_color\""
			<< ",\"complete_transparent_particle_or_hud_attribution\""
			<< ",\"automatic_material_light_or_shader_fix\""
			<< "]"
			<< ",\"developerReadableAnswer\":\"This ROI can now be explained as a bounded runtime channel chain: surface ID coverage, HDR color, postprocess/backbuffer color, depth, normal, and measured luminance delta where available. Use it to choose the next renderer/pass to inspect, not as a complete graphics debugger trace.\""
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusDeveloperDiagnosisSummaryJson(
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		const bool colorAvailable = summary.finalColorLuminanceStats.available;
		const bool postProcessColorAvailable = summary.postProcessBackbufferLuminanceStats.available;
		const bool depthAvailable = summary.depthStatsAvailable || summary.depthStats.available;
		const bool normalAvailable = summary.normalStatsAvailable || summary.normalStats.available;
		const bool objectNonZero = summary.objectIdHistogram.available && summary.objectIdHistogram.dominantId != 0;
		const bool materialNonZero = summary.materialIdHistogram.available && summary.materialIdHistogram.dominantId != 0;
		const double objectZeroCoverage = summary.objectIdHistogram.sampleCount > 0
			? static_cast<double>(summary.objectIdHistogram.unknownIdCount) / static_cast<double>(summary.objectIdHistogram.sampleCount)
			: 0.0;
		const double materialZeroCoverage = summary.materialIdHistogram.sampleCount > 0
			? static_cast<double>(summary.materialIdHistogram.unknownIdCount) / static_cast<double>(summary.materialIdHistogram.sampleCount)
			: 0.0;
		const double farDepthRatio = depthAvailable && summary.depthStats.validSampleCount > 0
			? static_cast<double>(summary.depthStats.histogramBins[15]) / static_cast<double>(summary.depthStats.validSampleCount)
			: 0.0;
		const bool hdrSpike = colorAvailable && summary.finalColorLuminanceStats.maxValue > 4.0;
		const bool broadBright = colorAvailable && summary.finalColorLuminanceStats.meanValue > 1.0;
		const double prepostMeanDelta = summary.prepostDeltaAvailable
			? summary.postProcessBackbufferLuminanceStats.meanValue - summary.finalColorLuminanceStats.meanValue
			: 0.0;
		const bool postProcessBrightens = summary.prepostDeltaAvailable && prepostMeanDelta > 0.10;
		const bool postProcessDarkens = summary.prepostDeltaAvailable && prepostMeanDelta < -0.10;
		const bool mostlyFarDepth = farDepthRatio > 0.50;
		const bool mostlyUpNormal = normalAvailable && summary.normalStats.meanValue > 0.90;
		const bool idCoverageWeak = (!objectNonZero || !materialNonZero || objectZeroCoverage > 0.50 || materialZeroCoverage > 0.50);

		std::string shortAnswer = "Runtime ROI evidence was captured, but this remains a bounded diagnosis rather than a full root-cause trace.";
		if (idCoverageWeak) {
			shortAnswer = "The ROI has live color/depth/normal stats, but ObjectId/MaterialId attribution is weak or zero; first inspect renderer ID coverage or ROI target binding before blaming a specific material.";
		}
		else if (hdrSpike || broadBright) {
			shortAnswer = "The ROI is runtime-backed and has strong surface IDs; brightness should next be separated into material/light versus postprocess using pre/post luminance delta.";
		}
		if (summary.prepostDeltaAvailable && !idCoverageWeak) {
			if (postProcessBrightens) {
				shortAnswer = "The ROI is already captured in the HDR buffer and becomes brighter after postprocess/backbuffer sampling; inspect tone mapping, bloom, exposure, and final composite before changing material assets.";
			}
			else if (postProcessDarkens) {
				shortAnswer = "The ROI becomes darker after postprocess/backbuffer sampling; inspect tone mapping, exposure, shadowing composite, and final color resolve before changing material assets.";
			}
			else {
				shortAnswer = "The ROI has similar HDR and postprocess/backbuffer luminance; the suspicious look is more likely in surface/material/light/depth context than in a large postprocess luminance shift.";
			}
		}

		std::ostringstream out;
		out << "{"
			<< "\"shortAnswer\":\"" << EscapeJson(shortAnswer) << "\""
			<< ",\"evidenceStrength\":\"";
		if (colorAvailable && depthAvailable && normalAvailable && !idCoverageWeak) {
			out << "medium_high_channel_stats_with_surface_ids";
		}
		else if (colorAvailable && depthAvailable && normalAvailable) {
			out << "medium_channel_stats_low_surface_attribution";
		}
		else if (colorAvailable) {
			out << "low_final_color_only";
		}
		else {
			out << "insufficient_runtime_evidence";
		}
		out << "\""
			<< ",\"signals\":{\"hdrSpike\":" << (hdrSpike ? "true" : "false")
			<< ",\"broadBrightRoi\":" << (broadBright ? "true" : "false")
			<< ",\"postProcessBackbufferStatsAvailable\":" << (postProcessColorAvailable ? "true" : "false")
			<< ",\"prepostDeltaAvailable\":" << (summary.prepostDeltaAvailable ? "true" : "false")
			<< ",\"prepostMeanDelta\":" << prepostMeanDelta
			<< ",\"postProcessBrightensRoi\":" << (postProcessBrightens ? "true" : "false")
			<< ",\"postProcessDarkensRoi\":" << (postProcessDarkens ? "true" : "false")
			<< ",\"mostlyFarDepth\":" << (mostlyFarDepth ? "true" : "false")
			<< ",\"mostlyUpFacingNormals\":" << (mostlyUpNormal ? "true" : "false")
			<< ",\"weakSurfaceAttribution\":" << (idCoverageWeak ? "true" : "false")
			<< ",\"objectZeroCoverage\":" << objectZeroCoverage
			<< ",\"materialZeroCoverage\":" << materialZeroCoverage
			<< ",\"farDepthRatio\":" << farDepthRatio << "}"
			<< ",\"likelyProblemAreas\":[";
		bool wrote = false;
		auto append = [&](const char* value) {
			if (wrote) out << ',';
			out << "\"" << value << "\"";
			wrote = true;
		};
		if (idCoverageWeak) append("renderer_id_pass_coverage_or_roi_binding");
		if (hdrSpike || broadBright) append("lighting_or_postprocess_brightness_chain");
		if (postProcessBrightens || postProcessDarkens) append("postprocess_or_tonemap_luminance_shift");
		if (mostlyFarDepth) append("sky_far_plane_background_or_depth_clear_coverage");
		if (mostlyUpNormal) append("flat_ground_or_upward_surface_normal_distribution");
		if (!summary.prepostDeltaAvailable) append("missing_prepost_luminance_delta");
		if (!wrote) append("no_single_supported_root_cause_yet");
		out << "]"
			<< ",\"nextInspectionTargets\":[";
		wrote = false;
		if (idCoverageWeak) append("GBuffer.ObjectId/MaterialId writer coverage for TerrainRenderer, StaticPbrRenderer, GltfPreviewRenderer, particles, HUD, and postprocess overlays");
		if (hdrSpike || broadBright) append("light intensity, emissive material parameters, bloom/tone mapping, and final HDR color pass");
		if (summary.prepostDeltaAvailable) append("HDR color versus postprocess backbuffer luminance delta direction and magnitude");
		if (depthAvailable) append("SSAO ViewDepth distribution and ROI target depth binding");
		if (normalAvailable) append("GBuffer.NormalRoughness normal direction and roughness interpretation");
		append("pre/post/final luminance delta capture");
			out << "]"
				<< ",\"plainLanguageLimit\":\"This can point to the next renderer/pass to inspect, but it cannot yet prove the exact shader line or complete pixel history.\""
				<< "}";
			return out.str();
		}

		std::string BuildP8RPlusLightingColorRootCauseClaimJson(
			const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
			const bool colorAvailable = summary.finalColorLuminanceStats.available;
			const bool depthAvailable = summary.depthStatsAvailable || summary.depthStats.available;
			const bool normalAvailable = summary.normalStatsAvailable || summary.normalStats.available;
			const bool materialContextAvailable = summary.materialContextAvailable;
			const bool hasPartialCausalSignals = colorAvailable && depthAvailable && normalAvailable;

			std::ostringstream out;
			out << "{\"claimId\":\"lighting_color_root_cause\""
				<< ",\"text\":\"Root-cause diagnosis is bounded by available runtime channels; supported channel evidence narrows the next renderer/pass to inspect, but it is not a full pixel history.\""
				<< ",\"support\":\"" << (hasPartialCausalSignals ? "partial" : "missing") << "\""
				<< ",\"confidence\":" << (hasPartialCausalSignals ? "0.35" : "0.0")
				<< ",\"evidenceRefs\":[";
			bool wrote = false;
			auto appendQuoted = [&](const char* value) {
				if (wrote) out << ',';
				out << "\"" << value << "\"";
				wrote = true;
			};
			if (colorAvailable) appendQuoted("live_runtime_final_color_readback");
			if (summary.prepostDeltaAvailable) appendQuoted("live_runtime_prepost_luminance_delta");
			if (depthAvailable) appendQuoted("live_runtime_depth_readback");
			if (normalAvailable) appendQuoted("live_runtime_normal_readback");
			if (materialContextAvailable) appendQuoted("live_runtime_object_material_id_histogram");
			out << "],\"missingEvidence\":[";
			wrote = false;
			if (!colorAvailable) appendQuoted("final_color_luminance_stats");
			if (!depthAvailable) appendQuoted("depth_roi_stats");
			if (!normalAvailable) appendQuoted("normal_roi_stats");
			if (!materialContextAvailable) appendQuoted("material_semantic_context");
			if (!summary.prepostDeltaAvailable) appendQuoted("prepost_final_luminance_delta");
			appendQuoted("full_material_name_shader_texture_lookup");
			appendQuoted("per_pass_lighting_and_postprocess_contribution");
			appendQuoted("per_pixel_draw_call_history");
			out << "]}";
			return out.str();
		}

		std::string BuildP8RPlusLightingColorMetricsJson(
			const AiReadOnlyCommandValidation& validation,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		std::ostringstream out;
		out << "{\"lightingColorDiagnosisRequested\":true"
			<< ",\"lightingColorDiagnosisAccepted\":true"
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiX\":" << validation.p8rRoiX
			<< ",\"roiY\":" << validation.p8rRoiY
			<< ",\"roiWidth\":" << validation.p8rRoiWidth
			<< ",\"roiHeight\":" << validation.p8rRoiHeight
			<< ",\"roiSampleBudget\":" << (validation.p8rRoiWidth * validation.p8rRoiHeight)
			<< ",\"surfaceAttributionEvidenceRequired\":true"
			<< ",\"surfaceAttributionAvailable\":false"
			<< ",\"finalColorLuminanceStatsAvailable\":false"
			<< ",\"depthStatsAvailable\":false"
			<< ",\"normalStatsAvailable\":false"
			<< ",\"materialContextAvailable\":false"
			<< ",\"prepostDeltaAvailable\":false"
			<< ",\"lightingColorRootCauseSupported\":false"
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeRefs\":true}";
		return out.str();
	}

	std::string BuildP8RPlusLightingColorMetricsJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		const bool histogramsAvailable = summary.objectIdHistogram.available && summary.materialIdHistogram.available;
		std::ostringstream out;
		out << "{\"lightingColorDiagnosisRequested\":true"
			<< ",\"lightingColorDiagnosisAccepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiX\":" << request.x
			<< ",\"roiY\":" << request.y
			<< ",\"roiWidth\":" << request.width
			<< ",\"roiHeight\":" << request.height
			<< ",\"roiSampleBudget\":" << (static_cast<uint64_t>(request.width) * static_cast<uint64_t>(request.height))
			<< ",\"surfaceAttributionEvidenceRequired\":true"
			<< ",\"surfaceAttributionAvailable\":" << (histogramsAvailable ? "true" : "false")
			<< ",\"finalColorLuminanceStatsAvailable\":" << (summary.finalColorLuminanceStats.available ? "true" : "false")
			<< ",\"finalColorLuminanceMean\":" << summary.finalColorLuminanceStats.meanValue
			<< ",\"finalColorLuminanceMin\":" << summary.finalColorLuminanceStats.minValue
			<< ",\"finalColorLuminanceMax\":" << summary.finalColorLuminanceStats.maxValue
			<< ",\"postProcessBackbufferStatsAvailable\":" << (summary.postProcessBackbufferLuminanceStats.available ? "true" : "false")
			<< ",\"postProcessBackbufferLuminanceMean\":" << summary.postProcessBackbufferLuminanceStats.meanValue
			<< ",\"prepostMeanDelta\":" << (summary.prepostDeltaAvailable
				? summary.postProcessBackbufferLuminanceStats.meanValue - summary.finalColorLuminanceStats.meanValue
				: 0.0)
			<< ",\"depthStatsAvailable\":" << (summary.depthStatsAvailable ? "true" : "false")
			<< ",\"normalStatsAvailable\":" << (summary.normalStatsAvailable ? "true" : "false")
			<< ",\"materialContextAvailable\":" << (summary.materialContextAvailable ? "true" : "false")
			<< ",\"prepostDeltaAvailable\":" << (summary.prepostDeltaAvailable ? "true" : "false")
			<< ",\"objectMaskOnlyStatsAvailable\":" << (summary.objectMaskOnlyStats.available ? "true" : "false")
			<< ",\"objectMaskCoverage\":" << summary.objectMaskOnlyStats.maskCoverage
			<< ",\"objectMaskDominantObjectId\":" << summary.objectMaskOnlyStats.dominantObjectId
			<< ",\"objectMaskDominantMaterialId\":" << summary.objectMaskOnlyStats.dominantMaterialId
			<< ",\"objectMaskMaskedSampleCount\":" << summary.objectMaskOnlyStats.maskedSampleCount
			<< ",\"objectMaskExcludedPixelCount\":" << summary.objectMaskOnlyStats.excludedPixelCount
			<< ",\"objectMaskPrepostDeltaAvailable\":" << (summary.objectMaskOnlyStats.maskedPrepostDeltaAvailable ? "true" : "false")
			<< ",\"objectMaskPrepostMeanDelta\":" << summary.objectMaskOnlyStats.maskedPreToPostMeanDelta
			<< ",\"bloomTonemapContributionProbeAvailable\":" << (summary.bloomTonemapContributionProbe.available ? "true" : "false")
			<< ",\"bloomPyramidActive\":" << (summary.bloomTonemapContributionProbe.bloomPyramidActive ? "true" : "false")
			<< ",\"bloomPyramidLevelCount\":" << summary.bloomTonemapContributionProbe.bloomLevelCount
			<< ",\"postToneExposure\":" << summary.bloomTonemapContributionProbe.postToneExposure
			<< ",\"postBloomStrength\":" << summary.bloomTonemapContributionProbe.postBloomStrength
			<< ",\"postprocessOrTonemapBrighteningSupported\":" << (summary.bloomTonemapContributionProbe.postprocessOrTonemapBrighteningSupported ? "true" : "false")
			<< ",\"bloomSpecificContributionSupported\":" << (summary.bloomTonemapContributionProbe.bloomSpecificContributionSupported ? "true" : "false")
			<< ",\"bloomChainContributionSampleAvailable\":" << (summary.bloomChainContributionSample.available ? "true" : "false")
			<< ",\"bloomChainSampledLevelCount\":" << summary.bloomChainContributionSample.sampledLevelCount
			<< ",\"bloomChainEnergyPresent\":" << (summary.bloomChainContributionSample.bloomChainEnergyPresent ? "true" : "false")
			<< ",\"bloomChainMaxLevelMeanLuminance\":" << summary.bloomChainContributionSample.maxLevelMeanLuminance
			<< ",\"exactFinalPixelBloomContributionSupported\":" << (summary.bloomChainContributionSample.exactFinalPixelContributionSupported ? "true" : "false")
			<< ",\"lightingColorRootCauseSupported\":" << (summary.lightingColorRootCauseSupported ? "true" : "false")
			<< ",\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeRefs\":true}";
		return out.str();
	}

	std::string BuildP8RPlusLightingColorDiagnosisJson(const AiReadOnlyCommandValidation& validation) {
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_lighting_color_diagnosis\""
			<< ",\"version\":\"0.1\""
			<< ",\"status\":\"BlockedForRuntimeLightingColorStats\""
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiLightingColor\""
			<< ",\"outputKind\":\"" << kP8RPlusLightingColorOutputKindSidecarJson << "\""
			<< ",\"userIntent\":\"roi_lighting_color_question\""
			<< ",\"normalizedIntent\":{\"kind\":\"render_roi_lighting_color_diagnosis\",\"safeAction\":\"read_only_diagnosis\"}"
			<< ",\"domainAdapter\":{\"id\":\"p8r_plus.render_lighting_color_diagnosis\",\"access\":\"CaptureOnly\",\"runtimePath\":\"AiRuntimeHost.ProcessReadOnlyCommands\"}"
			<< ",\"roi\":{\"x\":" << validation.p8rRoiX
			<< ",\"y\":" << validation.p8rRoiY
			<< ",\"width\":" << validation.p8rRoiWidth
			<< ",\"height\":" << validation.p8rRoiHeight
			<< ",\"coordinateSpace\":\"" << EscapeJson(validation.p8rCoordinateSpace) << "\""
			<< ",\"source\":\"user_selected_roi\"}"
			<< ",\"surfaceAttribution\":{\"status\":\"required_but_not_sampled_in_this_skeleton\""
			<< ",\"requiredEvidence\":[\"object_id_roi_histogram\",\"material_id_roi_histogram\"]"
			<< ",\"sourcePolicy\":\"reuse Render.diagnoseRoiAttribution non-zero ID evidence or collect in a later fused runtime implementation\"}"
			<< ",\"colorLuminanceStats\":{\"available\":false,\"reason\":\"final_color_luminance_roi_stats_not_yet_sampled\"}"
			<< ",\"prepostDelta\":{\"available\":false,\"reason\":\"prepost_final_luminance_delta_not_yet_sampled\"}"
			<< ",\"depthStats\":{\"available\":false,\"reason\":\"depth_roi_stats_not_yet_sampled\"}"
			<< ",\"normalStats\":{\"available\":false,\"reason\":\"normal_roi_stats_not_yet_sampled\"}"
			<< ",\"materialContext\":{\"available\":false,\"reason\":\"material_id_to_runtime_metadata_lookup_not_yet_implemented\"}"
			<< ",\"renderPassChain\":{\"available\":\"frame_level_static_or_debug_dump_only\",\"perPixelDrawCallProvenance\":false}"
			<< ",\"provenanceCapability\":" << BuildRoiProvenanceCapabilityJson(false, false, false, false, false, false)
			<< ",\"processPathMvp\":" << BuildRoiProcessPathMvpJson(false, false, false, false, false, false)
			<< ",\"diagnosisClaims\":["
			<< "{\"claimId\":\"roi_payload_validated\",\"text\":\"The selected ROI payload is bounded and explicit.\",\"support\":\"supported\",\"confidence\":0.7,\"evidenceRefs\":[\"runtime_request_payload\"],\"missingEvidence\":[]},"
			<< "{\"claimId\":\"surface_attribution_required\",\"text\":\"Lighting/color diagnosis requires non-zero surface attribution before object/material-specific conclusions.\",\"support\":\"missing\",\"confidence\":0.0,\"evidenceRefs\":[],\"missingEvidence\":[\"object_id_roi_histogram\",\"material_id_roi_histogram\"]},"
			<< "{\"claimId\":\"lighting_color_root_cause\",\"text\":\"No lighting or color root cause is supported by this skeleton alone.\",\"support\":\"missing\",\"confidence\":0.0,\"evidenceRefs\":[],\"missingEvidence\":[\"final_color_luminance_stats\",\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"material_semantic_context\"]}]"
			<< ",\"suspectedCauses\":[]"
			<< ",\"recommendedNextDebug\":[\"collect_request_scoped_final_color_luminance_stats\",\"collect_depth_normal_material_roi_stats\",\"compare_prepost_final_luminance_delta\"]"
			<< ",\"missingEvidence\":[\"surface_attribution\",\"final_color_luminance_stats\",\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"material_semantic_context\"]"
			<< ",\"evidenceRefs\":[]"
			<< ",\"resultRefs\":[]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_only_no_fix_attempt_before_runtime_stats\"}"
			<< ",\"safety\":{\"readOnly\":true,\"captureOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< ",\"closedReason\":\"skeleton_prepared_missing_runtime_lighting_color_stats\""
			<< ",\"limitations\":[\"This skeleton validates command shape and sidecar contract only.\",\"It does not diagnose lighting, material, shader, depth, normal, or post-process root cause yet.\"]"
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusLightingColorDiagnosisJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary) {
		const bool histogramsAvailable = summary.objectIdHistogram.available && summary.materialIdHistogram.available;
		const bool colorStatsAvailable = summary.finalColorLuminanceStats.available;
		const bool depthStatsAvailable = summary.depthStatsAvailable || summary.depthStats.available;
		const bool normalStatsAvailable = summary.normalStatsAvailable || summary.normalStats.available;
		const bool enoughForCautiousLightingColorFacts = histogramsAvailable && colorStatsAvailable;
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_lighting_color_diagnosis\""
			<< ",\"version\":\"0.3\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiLightingColor\""
			<< ",\"outputKind\":\"" << kP8RPlusLightingColorOutputKindSidecarJson << "\""
			<< ",\"userIntent\":\"roi_lighting_color_question\""
			<< ",\"normalizedIntent\":{\"kind\":\"render_roi_lighting_color_diagnosis\",\"safeAction\":\"read_only_diagnosis\"}"
			<< ",\"domainAdapter\":{\"id\":\"p8r_plus.render_lighting_color_channel_stats\",\"access\":\"CaptureOnly\",\"runtimePath\":\"Scene.P8RPlusRoiChannelStatsHook\"}"
			<< ",\"roi\":{\"x\":" << summary.x
			<< ",\"y\":" << summary.y
			<< ",\"width\":" << summary.width
			<< ",\"height\":" << summary.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace) << "\""
			<< ",\"source\":\"user_selected_roi\"}"
			<< ",\"surfaceAttribution\":{\"status\":\"" << (histogramsAvailable ? "id_histogram_available" : "missing_or_partial") << "\""
			<< ",\"objectIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.objectIdHistogram)
			<< ",\"materialIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.materialIdHistogram)
			<< "}"
			<< ",\"colorLuminanceStats\":" << BuildP8RPlusScalarStatsJson(summary.finalColorLuminanceStats)
			<< ",\"postProcessBackbufferLuminanceStats\":" << BuildP8RPlusScalarStatsJson(summary.postProcessBackbufferLuminanceStats)
			<< ",\"prepostDelta\":" << BuildP8RPlusPrepostDeltaJson(summary)
			<< ",\"depthStats\":" << BuildP8RPlusScalarStatsJson(summary.depthStats)
			<< ",\"normalStats\":" << BuildP8RPlusScalarStatsJson(summary.normalStats)
			<< ",\"objectMaskOnlyStats\":" << BuildP8RPlusObjectMaskOnlyStatsJson(summary.objectMaskOnlyStats)
			<< ",\"bloomTonemapContributionProbe\":" << BuildP8RPlusBloomTonemapContributionProbeJson(summary.bloomTonemapContributionProbe)
			<< ",\"bloomChainContributionSample\":" << BuildP8RPlusBloomChainContributionSampleJson(summary.bloomChainContributionSample)
			<< ",\"materialContext\":" << BuildP8RPlusMaterialSemanticContextJson(summary)
			<< ",\"rendererIdCoverageSummary\":" << BuildP8RPlusRendererIdCoverageSummaryJson(summary)
			<< ",\"runtimeExecution\":{\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue
			<< ",\"finalColorReadbackBytes\":" << summary.finalColorReadbackBytes
			<< ",\"finalColorRowPitchBytes\":" << summary.finalColorRowPitchBytes
			<< ",\"postProcessColorReadbackBytes\":" << summary.postProcessColorReadbackBytes
			<< ",\"postProcessColorRowPitchBytes\":" << summary.postProcessColorRowPitchBytes
			<< ",\"depthReadbackBytes\":" << summary.depthReadbackBytes
			<< ",\"depthRowPitchBytes\":" << summary.depthRowPitchBytes
			<< ",\"normalReadbackBytes\":" << summary.normalReadbackBytes
			<< ",\"normalRowPitchBytes\":" << summary.normalRowPitchBytes << "}"
			<< ",\"renderPassChain\":{\"available\":\"frame_level_static_or_debug_dump_only\",\"perPixelDrawCallProvenance\":false}"
			<< ",\"provenanceCapability\":" << BuildRoiProvenanceCapabilityJson(histogramsAvailable, colorStatsAvailable, depthStatsAvailable, normalStatsAvailable, summary.prepostDeltaAvailable, summary.materialContextAvailable)
			<< ",\"processPathMvp\":" << BuildRoiProcessPathMvpJson(histogramsAvailable, colorStatsAvailable, depthStatsAvailable, normalStatsAvailable, summary.prepostDeltaAvailable, summary.materialContextAvailable)
			<< ",\"pixelSourceProcessSummary\":" << BuildP8RPlusPixelSourceProcessSummaryJson(summary)
			<< ",\"developerDiagnosisSummary\":" << BuildP8RPlusDeveloperDiagnosisSummaryJson(summary)
			<< ",\"diagnosisClaims\":["
				<< "{\"claimId\":\"roi_payload_validated\",\"text\":\"The selected ROI payload is bounded and explicit.\",\"support\":\"supported\",\"confidence\":0.7,\"evidenceRefs\":[\"runtime_request_payload\"],\"missingEvidence\":[]},"
				<< "{\"claimId\":\"surface_attribution\",\"text\":\"The ROI has request-scoped ObjectId/MaterialId histogram evidence.\",\"support\":\"" << (histogramsAvailable ? "supported" : "missing") << "\",\"confidence\":" << (histogramsAvailable ? "0.6" : "0.0") << ",\"evidenceRefs\":[\"live_runtime_id_histogram_readback\"],\"missingEvidence\":" << (histogramsAvailable ? "[]" : "[\"object_id_roi_histogram\",\"material_id_roi_histogram\"]") << "},"
				<< "{\"claimId\":\"final_color_luminance_stats\",\"text\":\"The ROI has request-scoped final-color luminance statistics.\",\"support\":\"" << (colorStatsAvailable ? "supported" : "missing") << "\",\"confidence\":" << (colorStatsAvailable ? "0.65" : "0.0") << ",\"evidenceRefs\":[\"live_runtime_final_color_readback\"],\"missingEvidence\":" << (colorStatsAvailable ? "[]" : "[\"final_color_luminance_stats\"]") << "},"
				<< BuildP8RPlusLightingColorRootCauseClaimJson(summary) << "]"
				<< ",\"suspectedCauses\":[]"
			<< ",\"recommendedNextDebug\":[\"inspect_prepost_luminance_delta_direction\",\"collect_depth_normal_material_roi_stats\",\"link_material_id_to_runtime_metadata\",\"inspect_bloom_tonemap_exposure_if_postprocess_delta_is_large\"]"
			<< ",\"missingEvidence\":[";
		bool wroteMissing = false;
		auto appendMissing = [&](const char* value) {
			if (wroteMissing) {
				out << ',';
			}
			out << "\"" << value << "\"";
			wroteMissing = true;
		};
		if (!histogramsAvailable) appendMissing("surface_attribution");
		if (!colorStatsAvailable) appendMissing("final_color_luminance_stats");
		if (!summary.prepostDeltaAvailable) appendMissing("prepost_final_luminance_delta");
		if (!summary.depthStatsAvailable) appendMissing("depth_roi_stats");
		if (!summary.normalStatsAvailable) appendMissing("normal_roi_stats");
		if (!summary.materialContextAvailable) appendMissing("material_semantic_context");
		if (!summary.objectMaskOnlyStats.available) appendMissing("object_mask_only_roi_stats");
		if (!summary.bloomChainContributionSample.available) appendMissing("bloom_chain_contribution_sample");
		if (!summary.bloomChainContributionSample.exactFinalPixelContributionSupported) appendMissing("exact_final_pixel_bloom_contribution");
		out << "]"
			<< ",\"evidenceRefs\":[\"live_runtime_final_color_readback\",\"live_runtime_postprocess_backbuffer_readback\",\"live_runtime_object_material_id_readback\"]"
			<< ",\"resultRefs\":[]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_only_no_fix_attempt_before_full_runtime_stats\"}"
			<< ",\"safety\":{\"readOnly\":true,\"captureOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< ",\"closedReason\":\"" << (enoughForCautiousLightingColorFacts ? "runtime_channel_stats_partial_ready" : "runtime_channel_stats_incomplete") << "\""
			<< ",\"limitations\":[\"This skeleton provides request-scoped HDR color, postprocess backbuffer luminance, depth/normal, and surface ID evidence where available.\",\"It does not provide per-pixel draw-call history, shader-line trace, complete pass contribution, or automatic fixes.\"]"
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusLightingColorPayloadJson(
		const AiReadOnlyCommandValidation& validation,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":true"
			<< ",\"status\":\"BlockedForRuntimeLightingColorStats\""
			<< ",\"errorCode\":\"p8r_plus_lighting_color_stats_not_implemented\""
			<< ",\"lightingColorDiagnosisAvailable\":true"
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_lighting_color_diagnosis_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"runtime_command_skeleton\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"lightingColorDiagnosis\":" << BuildP8RPlusLightingColorDiagnosisJson(validation)
			<< ",\"metrics\":" << BuildP8RPlusLightingColorMetricsJson(validation, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[\"surface_attribution\",\"final_color_luminance_stats\",\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"material_semantic_context\"]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP8RPlusLightingColorPayloadJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"errorCode\":\"" << EscapeJson(summary.errorCode) << "\""
			<< ",\"lightingColorDiagnosisAvailable\":" << (summary.accepted ? "true" : "false")
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_lighting_color_diagnosis_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"live_runtime_readback\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"lightingColorDiagnosis\":" << BuildP8RPlusLightingColorDiagnosisJson(request, summary)
			<< ",\"metrics\":" << BuildP8RPlusLightingColorMetricsJson(request, summary, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[";
		bool wroteMissing = false;
		auto appendMissing = [&](const char* value) {
			if (wroteMissing) {
				out << ',';
			}
			out << "\"" << value << "\"";
			wroteMissing = true;
		};
		if (!summary.objectIdHistogram.available || !summary.materialIdHistogram.available) appendMissing("surface_attribution");
		if (!summary.finalColorLuminanceStats.available) appendMissing("final_color_luminance_stats");
		if (!summary.prepostDeltaAvailable) appendMissing("prepost_final_luminance_delta");
		if (!summary.depthStatsAvailable) appendMissing("depth_roi_stats");
		if (!summary.normalStatsAvailable) appendMissing("normal_roi_stats");
		if (!summary.materialContextAvailable) appendMissing("material_semantic_context");
		out << "]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"fixAttempt\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP8RPlusIdHistogramJson(const AiRuntimeP8RPlusIdHistogramSummary& histogram) {
		std::ostringstream out;
		out << "{\"available\":" << (histogram.available ? "true" : "false")
			<< ",\"sampleCount\":" << histogram.sampleCount
			<< ",\"unknownIdCount\":" << histogram.unknownIdCount
			<< ",\"dominantId\":" << histogram.dominantId
			<< ",\"dominantCount\":" << histogram.dominantCount
			<< ",\"dominantCoverage\":" << histogram.dominantCoverage
			<< ",\"topBins\":[";
		for (size_t i = 0; i < histogram.topBins.size(); ++i) {
			const AiRuntimeP8RPlusIdHistogramBin& bin = histogram.topBins[i];
			if (i != 0) {
				out << ',';
			}
			out << "{\"id\":" << bin.id
				<< ",\"count\":" << bin.count
				<< ",\"coverage\":" << bin.coverage
				<< "}";
		}
		out << "]}";
		return out.str();
	}

	std::string BuildP9IOcclusionTargetDepthComparisonJson(const AiRuntimeP9IOcclusionTargetDepthComparisonSummary& comparison) {
		std::ostringstream out;
		out << "{\"available\":" << (comparison.available ? "true" : "false")
			<< ",\"inferredTargetObjectId\":" << comparison.inferredTargetObjectId
			<< ",\"targetSampleCount\":" << comparison.targetSampleCount
			<< ",\"sceneSampleCount\":" << comparison.sceneSampleCount
			<< ",\"targetMeanDepth\":" << comparison.targetMeanDepth
			<< ",\"sceneMeanDepth\":" << comparison.sceneMeanDepth
			<< ",\"targetCoverage\":" << comparison.targetCoverage
			<< ",\"meanDepthDelta\":" << comparison.meanDepthDelta
			<< ",\"support\":\"" << EscapeJson(comparison.support) << "\""
			<< ",\"missingReason\":\"" << EscapeJson(comparison.missingReason) << "\""
			<< "}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdMetricsJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		std::ostringstream out;
		out << "{\"occlusionProbeRequested\":true"
			<< ",\"occlusionProbeAccepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiSourceAccepted\":true"
			<< ",\"roiSource\":\"p9i_latest_runtime_screenBox\""
			<< ",\"roiX\":" << request.x
			<< ",\"roiY\":" << request.y
			<< ",\"roiWidth\":" << request.width
			<< ",\"roiHeight\":" << request.height
			<< ",\"roiSampleBudget\":" << (static_cast<uint64_t>(request.width) * static_cast<uint64_t>(request.height))
			<< ",\"depthStatsAvailable\":" << (summary.depthStats.available ? "true" : "false")
			<< ",\"objectIdHistogramAvailable\":" << (summary.objectIdHistogram.available ? "true" : "false")
			<< ",\"materialIdHistogramAvailable\":" << (summary.materialIdHistogram.available ? "true" : "false")
			<< ",\"targetVsSceneDepthComparisonAvailable\":" << (summary.targetVsSceneDepthComparison.available ? "true" : "false")
			<< ",\"fullClientCaptureRefAvailable\":false"
			<< ",\"trueOcclusionSupported\":" << (summary.trueOcclusionSupported ? "true" : "false")
			<< ",\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeRefs\":true}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdDiagnosisJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary) {
		const bool evidenceAvailable =
			summary.depthStats.available &&
			summary.objectIdHistogram.available &&
			summary.materialIdHistogram.available &&
			summary.targetVsSceneDepthComparison.available;
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p9i_occlusion_depth_objectid_probe\""
			<< ",\"version\":\"0.2\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiOcclusionDepthObjectId\""
			<< ",\"outputKind\":\"" << kP9IOcclusionDepthObjectIdOutputKindSidecarJson << "\""
			<< ",\"userIntent\":\"roi_true_occlusion_question\""
			<< ",\"normalizedIntent\":{\"kind\":\"render_roi_true_occlusion_depth_objectid_probe\",\"safeAction\":\"read_only_capture_diagnosis\"}"
			<< ",\"domainAdapter\":{\"id\":\"p9i.render_occlusion_depth_objectid_readback\",\"access\":\"CaptureOnly\",\"runtimePath\":\"Scene.P9IOcclusionDepthObjectIdHook\"}"
			<< ",\"roi\":{\"source\":\"p9i_latest_runtime_screenBox\""
			<< ",\"x\":" << request.x
			<< ",\"y\":" << request.y
			<< ",\"width\":" << request.width
			<< ",\"height\":" << request.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace) << "\""
			<< ",\"requireExactScreenBoxPrecision\":true"
			<< ",\"numericBoundsAvailable\":true}"
			<< ",\"requestedEvidence\":[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\",\"full_client_capture_ref\"]"
			<< ",\"depthStats\":" << BuildP8RPlusScalarStatsJson(summary.depthStats)
			<< ",\"objectIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.objectIdHistogram)
			<< ",\"materialIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.materialIdHistogram)
			<< ",\"targetVsSceneDepthComparison\":" << BuildP9IOcclusionTargetDepthComparisonJson(summary.targetVsSceneDepthComparison)
			<< ",\"fullClientCaptureRef\":{\"available\":false,\"reason\":\"same_request_full_client_capture_not_yet_written_in_this_skeleton\"}"
			<< ",\"trueOcclusionVerdict\":{\"status\":\"blocked_with_missingEvidence\",\"support\":\"partial\",\"confidence\":0.0"
			<< ",\"reason\":\"same-request depth/object/material evidence can be sampled, but explicit target binding and full-client capture ref are still required before a true-occlusion claim\""
			<< ",\"missingEvidence\":[\"explicit_target_object_binding\",\"full_client_capture_ref\"]}"
			<< ",\"provenanceCapability\":" << BuildRoiProvenanceCapabilityJson(summary.objectIdHistogram.available && summary.materialIdHistogram.available, false, summary.depthStats.available, false, false, summary.materialIdHistogram.available, summary.targetVsSceneDepthComparison.available)
			<< ",\"processPathMvp\":" << BuildRoiProcessPathMvpJson(summary.objectIdHistogram.available && summary.materialIdHistogram.available, false, summary.depthStats.available, false, false, summary.materialIdHistogram.available, summary.targetVsSceneDepthComparison.available)
			<< ",\"diagnosisClaims\":["
			<< "{\"claimId\":\"roi_source_contract_validated\",\"text\":\"The request is bound to the latest runtime screenBox ROI.\",\"support\":\"supported\",\"confidence\":0.7,\"evidenceRefs\":[\"runtime_screen_box_roi\"],\"missingEvidence\":[]},"
			<< "{\"claimId\":\"depth_object_material_evidence\",\"text\":\"Depth, ObjectId, MaterialId, and target-vs-scene comparison were sampled for the same request.\",\"support\":\"" << (evidenceAvailable ? "supported" : "missing") << "\",\"confidence\":" << (evidenceAvailable ? "0.65" : "0.0") << ",\"evidenceRefs\":[\"live_runtime_readback\"],\"missingEvidence\":" << (evidenceAvailable ? "[]" : "[\"depth_roi_stats\",\"object_id_roi_histogram\",\"material_id_roi_histogram\",\"target_vs_scene_depth_comparison\"]") << "},"
			<< "{\"claimId\":\"true_occlusion\",\"text\":\"Concrete true occlusion is still blocked until target binding and full-client capture evidence are present.\",\"support\":\"partial\",\"confidence\":0.0,\"evidenceRefs\":[],\"missingEvidence\":[\"explicit_target_object_binding\",\"full_client_capture_ref\"]}]"
			<< ",\"missingEvidence\":[\"explicit_target_object_binding\",\"full_client_capture_ref\"]"
			<< ",\"evidenceRefs\":[\"live_runtime_depth_readback\",\"live_runtime_object_id_readback\",\"live_runtime_material_id_readback\"]"
			<< ",\"resultRefs\":[]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_only_no_fix_attempt_before_supported_true_occlusion_verdict\"}"
			<< ",\"readback\":{\"objectIdRowPitchBytes\":" << summary.objectIdRowPitchBytes
			<< ",\"materialIdRowPitchBytes\":" << summary.materialIdRowPitchBytes
			<< ",\"depthRowPitchBytes\":" << summary.depthRowPitchBytes
			<< ",\"objectIdReadbackBytes\":" << summary.objectIdReadbackBytes
			<< ",\"materialIdReadbackBytes\":" << summary.materialIdReadbackBytes
			<< ",\"depthReadbackBytes\":" << summary.depthReadbackBytes
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false") << "}"
			<< ",\"safety\":{\"readOnly\":true,\"captureOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"fixAttempt\":false,\"noFakeRefs\":true}"
			<< ",\"closedReason\":\"runtime_depth_objectid_probe_partial_ready\""
			<< ",\"limitations\":[\"This skeleton provides bounded same-request depth/ObjectId/MaterialId ROI evidence.\",\"It still blocks concrete true-occlusion claims until explicit target binding and same-request full-client capture refs are implemented.\"]"
			<< "}";
		return out.str();
	}

	std::string BuildP9IOcclusionDepthObjectIdPayloadJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"errorCode\":\"" << EscapeJson(summary.errorCode) << "\""
			<< ",\"occlusionProbeAvailable\":" << (summary.accepted ? "true" : "false")
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_occlusion_probe_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"live_runtime_readback\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"occlusionProbe\":" << BuildP9IOcclusionDepthObjectIdDiagnosisJson(request, summary)
			<< ",\"metrics\":" << BuildP9IOcclusionDepthObjectIdMetricsJson(request, summary, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[\"explicit_target_object_binding\",\"full_client_capture_ref\"]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"fixAttempt\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	std::string BuildP8RPlusRoiAttributionDiagnosisJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusRoiAttributionSummary& summary) {
		const bool histogramsAvailable = summary.objectIdHistogram.available && summary.materialIdHistogram.available;
		const bool objectSupported = summary.objectIdHistogram.available && summary.objectIdHistogram.dominantId != 0;
		const bool materialSupported = summary.materialIdHistogram.available && summary.materialIdHistogram.dominantId != 0;
		std::ostringstream out;
		out << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_roi_attribution_diagnosis\""
			<< ",\"version\":\"0.2\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiAttribution\""
			<< ",\"outputKind\":\"" << kP8RPlusRoiOutputKindSidecarJson << "\""
			<< ",\"roi\":{\"x\":" << summary.x
			<< ",\"y\":" << summary.y
			<< ",\"width\":" << summary.width
			<< ",\"height\":" << summary.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace) << "\""
			<< ",\"source\":\"user_selected_roi\"}"
			<< ",\"surfaceAttribution\":{\"status\":\"" << (histogramsAvailable ? "id_histogram_available" : "partial_or_unknown") << "\""
			<< ",\"dominantObject\":{\"status\":\"" << (objectSupported ? "supported" : "unknown")
			<< "\",\"id\":" << summary.objectIdHistogram.dominantId
			<< ",\"coverage\":" << summary.objectIdHistogram.dominantCoverage
			<< ",\"reason\":\"" << (objectSupported ? "object_id_roi_histogram" : "zero_or_missing_object_id_histogram") << "\"}"
			<< ",\"dominantMaterial\":{\"status\":\"" << (materialSupported ? "supported" : "unknown")
			<< "\",\"id\":" << summary.materialIdHistogram.dominantId
			<< ",\"coverage\":" << summary.materialIdHistogram.dominantCoverage
			<< ",\"reason\":\"" << (materialSupported ? "material_id_roi_histogram" : "zero_or_missing_material_id_histogram") << "\"}"
			<< ",\"objectIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.objectIdHistogram)
			<< ",\"materialIdHistogram\":" << BuildP8RPlusIdHistogramJson(summary.materialIdHistogram)
			<< "}"
			<< ",\"readback\":{\"rowPitchBytes\":" << summary.rowPitchBytes
			<< ",\"byteSizePerBuffer\":" << summary.readbackBytesPerBuffer
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false") << "}"
			<< ",\"postProcessAttribution\":{\"status\":\"unknown\",\"reason\":\"prepost_final_delta_not_yet_sampled\"}"
			<< ",\"renderPassChain\":{\"available\":\"frame_level_static_only\",\"perPixelDrawCallProvenance\":false}"
			<< ",\"provenanceCapability\":" << BuildRoiProvenanceCapabilityJson(histogramsAvailable, false, false, false, false, materialSupported)
			<< ",\"processPathMvp\":" << BuildRoiProcessPathMvpJson(histogramsAvailable, false, false, false, false, materialSupported)
			<< ",\"frameConsistency\":{\"required\":true,\"validated\":" << (summary.accepted ? "true" : "false") << "}"
			<< ",\"sampleCoverage\":{\"required\":true,\"sampleCount\":" << summary.objectIdHistogram.sampleCount
			<< ",\"expectedSampleCount\":" << (static_cast<uint64_t>(summary.width) * static_cast<uint64_t>(summary.height)) << "}"
			<< ",\"diagnosisClaims\":["
			<< "{\"claim\":\"selected_roi_payload_validated\",\"support\":\"supported\",\"sourceKind\":\"runtime_request_payload\"},"
			<< "{\"claim\":\"object_id_histogram\",\"support\":\"" << (summary.objectIdHistogram.available ? "supported" : "missing") << "\",\"sourceKind\":\"live_runtime_readback\"},"
			<< "{\"claim\":\"material_id_histogram\",\"support\":\"" << (summary.materialIdHistogram.available ? "supported" : "missing") << "\",\"sourceKind\":\"live_runtime_readback\"},"
			<< "{\"claim\":\"lighting_or_color_root_cause\",\"support\":\"missing\",\"sourceKind\":\"requires_prepost_depth_normal_or_material_analysis\"}]"
			<< ",\"missingEvidence\":[\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"transparent_or_particle_attribution\",\"full_material_shader_semantics\"]"
			<< ",\"safeActionOrDraft\":{\"status\":\"not_proposed\",\"reason\":\"diagnosis_only_no_fix_attempt_in_p8r_plus_histogram_skeleton\"}"
			<< ",\"safety\":{\"readOnly\":true,\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"originalAssetOverwrite\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< ",\"limitations\":["
			<< "\"This MVP identifies dominant opaque ObjectId/MaterialId coverage in a bounded ROI.\""
			<< ",\"It does not provide transparent, particle, GLTF, full material shader, or per-pixel draw-call provenance.\""
			<< ",\"Lighting/color root-cause analysis still requires pre/post/final color, depth, normal, and material semantic evidence.\""
			<< "]"
			<< "}";
		return out.str();
	}

	std::string BuildP8RPlusRoiAttributionMetricsJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusRoiAttributionSummary& summary,
		const bool artifactValidated = false,
		const uint64_t diagnosisJsonBytes = 0,
		const std::string& diagnosisSha256 = {}) {
		std::ostringstream out;
		out << "{\"roiAttributionRequested\":true"
			<< ",\"roiAttributionAccepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"roiPayloadValidated\":true"
			<< ",\"roiX\":" << request.x
			<< ",\"roiY\":" << request.y
			<< ",\"roiWidth\":" << request.width
			<< ",\"roiHeight\":" << request.height
			<< ",\"roiSampleBudget\":" << (static_cast<uint64_t>(request.width) * static_cast<uint64_t>(request.height))
			<< ",\"objectIdHistogramAvailable\":" << (summary.objectIdHistogram.available ? "true" : "false")
			<< ",\"materialIdHistogramAvailable\":" << (summary.materialIdHistogram.available ? "true" : "false")
			<< ",\"objectIdDominantId\":" << summary.objectIdHistogram.dominantId
			<< ",\"objectIdDominantCoverage\":" << summary.objectIdHistogram.dominantCoverage
			<< ",\"materialIdDominantId\":" << summary.materialIdHistogram.dominantId
			<< ",\"materialIdDominantCoverage\":" << summary.materialIdHistogram.dominantCoverage
			<< ",\"surfaceAttributionAvailable\":" << ((summary.objectIdHistogram.available && summary.materialIdHistogram.available) ? "true" : "false")
			<< ",\"postProcessAttributionAvailable\":false"
			<< ",\"roiReadbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"artifactValidated\":" << (artifactValidated ? "true" : "false")
			<< ",\"diagnosisJsonBytes\":" << diagnosisJsonBytes
			<< ",\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"noFakeFeatureRefs\":true}";
		return out.str();
	}

	std::string BuildP8RPlusRoiAttributionPayloadJson(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusRoiAttributionSummary& summary,
		const std::string& diagnosisPath,
		const std::string& diagnosisSha256,
		const uint64_t diagnosisJsonBytes) {
		std::ostringstream out;
		out << "{\"accepted\":" << (summary.accepted ? "true" : "false")
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"errorCode\":\"" << EscapeJson(summary.errorCode) << "\""
			<< ",\"roiDiagnosisAvailable\":" << (summary.accepted ? "true" : "false")
			<< ",\"evidenceRefs\":[{\"kind\":\"sidecar_roi_diagnosis_json\""
			<< ",\"path\":\"" << EscapeJson(diagnosisPath) << "\""
			<< ",\"sha256\":\"" << EscapeJson(diagnosisSha256) << "\""
			<< ",\"originKind\":\"live_runtime_readback\""
			<< ",\"storageKind\":\"sidecar_artifact\""
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false}]"
			<< ",\"roiDiagnosis\":" << BuildP8RPlusRoiAttributionDiagnosisJson(request, summary)
			<< ",\"metrics\":" << BuildP8RPlusRoiAttributionMetricsJson(request, summary, true, diagnosisJsonBytes, diagnosisSha256)
			<< ",\"missingEvidence\":[\"prepost_final_luminance_delta\",\"depth_roi_stats\",\"normal_roi_stats\",\"transparent_or_particle_attribution\"]"
			<< ",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true"
			<< ",\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false,\"noFakeRefs\":true}}";
		return out.str();
	}

	AiReadOnlyCommandValidation ValidateReadOnlyCommandRequest(const AiRuntimeCommandRequest& request) {
		AiReadOnlyCommandValidation validation;
		validation.diagnosticsRecentEvents = request.domain == "Diagnostics" && request.tool == "getRecentEvents";
		validation.dataChanges = request.domain == "Data" && request.tool == "getChanges";
		validation.dataTextEvidence = request.domain == "Data" && request.tool == "getTextEvidence";
		validation.runtimeDomainMaturity = request.domain == "Runtime" && request.tool == "getDomainMaturity";
		validation.vfxContext = request.domain == "VFX" && request.tool == "getContext";
		validation.renderFeatureSummary = request.domain == "Render" && request.tool == "getFeatureSummary";
		validation.renderRoiAttribution = request.domain == "Render" && request.tool == "diagnoseRoiAttribution";
		validation.renderRoiLightingColor = request.domain == "Render" && request.tool == "diagnoseRoiLightingColor";
		validation.renderRoiOcclusionDepthObjectId = request.domain == "Render" && request.tool == "diagnoseRoiOcclusionDepthObjectId";
		validation.unsupportedLiveDomain = request.domain == "Gameplay" && request.tool == "getLiveState";
		validation.handled = validation.diagnosticsRecentEvents || validation.dataChanges || validation.dataTextEvidence || validation.runtimeDomainMaturity || validation.vfxContext || validation.renderFeatureSummary || validation.renderRoiAttribution || validation.renderRoiLightingColor || validation.renderRoiOcclusionDepthObjectId || validation.unsupportedLiveDomain;
		if (!validation.handled) {
			return validation;
		}

		if (validation.unsupportedLiveDomain) {
			validation.errorCode = "domain_not_live_query_ready";
			validation.rejectionMessage = "Gameplay.getLiveState is registered/planned evidence, but this live command is not P6D-ready yet.";
			validation.rejectedPayloadJson = "{\"schema\":\"ai.runtime.unsupported_live_domain_result\""
				",\"domain\":\"Gameplay\""
				",\"tool\":\"getLiveState\""
				",\"maturityReason\":\"descriptor/schema/adapter evidence exists, but no first-class live command handler is implemented\""
				",\"recommendedNextStep\":\"promote Gameplay domain from adapter-proof to live-query-ready through a separate gate\"}";
			validation.rejectedMetricsJson = "{\"domainLiveReady\":false"
				",\"domainMaturityReasonAvailable\":true"
				",\"sourceBundleMutation\":false"
				",\"canonicalRoiReplacement\":false"
				",\"runtimeMutation\":false"
				",\"noImplicitLatest\":true"
				",\"boundedScans\":true}";
			return validation;
		}

		const bool accessAllowed =
			request.requestedAccess == AiRuntimeAccessLevel::ReadOnly ||
			((validation.renderRoiAttribution || validation.renderRoiLightingColor || validation.renderRoiOcclusionDepthObjectId) && request.requestedAccess == AiRuntimeAccessLevel::CaptureOnly);
		if (!accessAllowed) {
			validation.errorCode = "access_not_read_only";
			validation.rejectionMessage = request.domain + "." + request.tool + " only allows ReadOnly/CaptureOnly access.";
			validation.rejectedPayloadJson = validation.vfxContext
				? "{\"context\":null}"
				: (validation.renderFeatureSummary ? BuildRejectedP3PayloadJson(validation.errorCode) : (validation.renderRoiOcclusionDepthObjectId ? BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(validation.errorCode) : (validation.renderRoiLightingColor ? BuildRejectedP8RPlusLightingColorPayloadJson(validation.errorCode) : (validation.renderRoiAttribution ? BuildRejectedP8RPlusRoiPayloadJson(validation.errorCode) : (validation.runtimeDomainMaturity ? "{\"records\":[]}" : "{\"events\":[]}")))));
			validation.rejectedMetricsJson = validation.vfxContext
				? "{\"contextBuilt\":false,\"emitterCount\":0,\"parameterCount\":0,\"warningCount\":0,\"errorCount\":0}"
				: (validation.renderFeatureSummary ? BuildRejectedP3MetricsJson() : (validation.renderRoiOcclusionDepthObjectId ? BuildRejectedP9IOcclusionDepthObjectIdMetricsJson() : (validation.renderRoiLightingColor ? BuildRejectedP8RPlusLightingColorMetricsJson() : (validation.renderRoiAttribution ? BuildRejectedP8RPlusRoiMetricsJson() : (validation.runtimeDomainMaturity ? "{\"domainCount\":0,\"domainMaturityAvailable\":false}" : "{\"eventCount\":0}")))));
			return validation;
		}

		if (validation.dataChanges) {
			if (!AiParseDataChangeQueryJson(request.payloadJson, validation.dataChangeQuery, validation.errorCode)) {
				validation.rejectionMessage = "Data.getChanges requires a bounded exact-selector query: " + validation.errorCode;
				validation.rejectedPayloadJson = "{\"status\":\"rejected\",\"events\":[],\"completeEngineCoverage\":false}";
				validation.rejectedMetricsJson = "{\"dataChangeQueryAvailable\":false,\"eventCount\":0}";
				return validation;
			}
			validation.valid = true;
			return validation;
		}
		if (validation.dataTextEvidence) {
			if (!AiParseDataTextEvidenceReadJson(request.payloadJson, validation.dataTextReadQuery, validation.errorCode)) {
				validation.rejectionMessage = "Data.getTextEvidence requires one current-session evidence id and a bounded read: " + validation.errorCode;
				validation.rejectedPayloadJson = "{\"status\":\"rejected\",\"available\":false}";
				validation.rejectedMetricsJson = "{\"textEvidenceAvailable\":false}";
				return validation;
			}
			validation.valid = true;
			return validation;
		}
		if (validation.vfxContext) {
			if (!ExtractJsonStringField(request.payloadJson, "sourcePath", &validation.sourcePath)) {
				validation.errorCode = "missing_source_path";
				validation.rejectionMessage = "VFX.getContext requires payload.sourcePath.";
				validation.rejectedPayloadJson = "{\"context\":null}";
				validation.rejectedMetricsJson = "{\"contextBuilt\":false,\"emitterCount\":0,\"parameterCount\":0,\"warningCount\":0,\"errorCount\":0}";
				return validation;
			}
			if (!IsSafeProjectRelativeDxVfxPath(validation.sourcePath)) {
				validation.errorCode = "unsafe_vfx_source_path";
				validation.rejectionMessage = "VFX.getContext sourcePath must be a project-relative .dxvfx path without drive, root, or parent traversal.";
				validation.rejectedPayloadJson = "{\"sourcePath\":\"" + EscapeJson(validation.sourcePath) + "\",\"context\":null}";
				validation.rejectedMetricsJson = "{\"contextBuilt\":false,\"emitterCount\":0,\"parameterCount\":0,\"warningCount\":0,\"errorCount\":0}";
				return validation;
			}
			if (ExtractJsonStringField(request.payloadJson, "sidecarRoiExtensionPath", &validation.sidecarRoiExtensionPath)) {
				validation.hasSidecarRoiExtensionPath = true;
				validation.sidecarRoiExtensionPath = NormalizeProjectRelativePath(validation.sidecarRoiExtensionPath);
				if (!IsSafeSidecarRoiExtensionPath(validation.sidecarRoiExtensionPath)) {
					validation.sidecarRoiErrorCode = "unsafe_sidecar_roi_extension_path";
				}
			}
		}

		if (validation.renderFeatureSummary) {
			if (!ExtractJsonStringField(request.payloadJson, "requestId", &validation.p3RequestId) ||
				validation.p3RequestId.empty()) {
				validation.errorCode = "p3_feature_missing_request_id";
				validation.rejectionMessage = "Render.getFeatureSummary requires payload.requestId.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "domain", &validation.p3PayloadDomain) ||
				validation.p3PayloadDomain != "Render") {
				validation.errorCode = "p3_feature_invalid_payload_domain";
				validation.rejectionMessage = "Render.getFeatureSummary requires payload.domain=Render.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "taskProfile", &validation.p3TaskProfile) ||
				validation.p3TaskProfile.empty()) {
				validation.errorCode = "p3_feature_missing_task_profile";
				validation.rejectionMessage = "Render.getFeatureSummary requires payload.taskProfile.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "devMode", &validation.p3DevMode) || !validation.p3DevMode) {
				validation.errorCode = "p3_feature_requires_dev_mode";
				validation.rejectionMessage = "Render.getFeatureSummary requires payload.devMode=true.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "explicitRequest", &validation.p3ExplicitRequest) || !validation.p3ExplicitRequest) {
				validation.errorCode = "p3_feature_requires_explicit_request";
				validation.rejectionMessage = "Render.getFeatureSummary requires payload.explicitRequest=true.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}

			ExtractJsonBoolField(request.payloadJson, "runtimeGpuExecutionRequested", &validation.p3RuntimeGpuExecutionRequested);
			ExtractJsonBoolField(request.payloadJson, "allowReadback", &validation.p3AllowReadback);
			ExtractJsonBoolField(request.payloadJson, "allowCpuMapAfterFence", &validation.p3AllowCpuMapAfterFence);
			ExtractJsonBoolField(request.payloadJson, "allowWicWriterExecution", &validation.p3AllowWicWriterExecution);
			ExtractJsonBoolField(request.payloadJson, "cpuMapRequested", &validation.p3CpuMapRequested);
			ExtractJsonBoolField(request.payloadJson, "wicWriteRequested", &validation.p3WicWriteRequested);
			if (ExtractJsonStringField(request.payloadJson, "sourceStage", &validation.p3SourceStage)) {
				validation.p3SourceStage = NormalizeProjectRelativePath(validation.p3SourceStage);
			}
			else {
				validation.p3SourceStage = kP3DefaultSourceStage;
			}
			if (!IsAllowedP3SourceStage(validation.p3SourceStage)) {
				validation.errorCode = "p3_feature_invalid_source_stage";
				validation.rejectionMessage = "Render.getFeatureSummary sourceStage must be PostProcessBeforeDebugUiCappedCrop or PostDebugUiBackbufferCappedCrop.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			ExtractJsonStringField(request.payloadJson, "outputKind", &validation.p3OutputKind);
			if (validation.p3RuntimeGpuExecutionRequested) {
				if (!validation.p3AllowReadback || !validation.p3AllowCpuMapAfterFence) {
					validation.errorCode = "p3_feature_runtime_execution_requires_readback_contract";
					validation.rejectionMessage = "Render.getFeatureSummary runtime execution skeleton requires allowReadback=true and allowCpuMapAfterFence=true.";
					validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
					validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
					return validation;
				}
				if (validation.p3AllowWicWriterExecution || validation.p3WicWriteRequested) {
					validation.errorCode = "p3_feature_wic_writer_forbidden";
					validation.rejectionMessage = "Render.getFeatureSummary P3 feature JSON skeleton forbids WIC writer execution.";
					validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
					validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
					return validation;
				}
				if (validation.p3OutputKind != kP3OutputKindSidecarJson) {
					validation.errorCode = "p3_feature_output_kind_must_be_sidecar_json";
					validation.rejectionMessage = "Render.getFeatureSummary runtime execution skeleton only allows outputKind=sidecar_feature_json.";
					validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
					validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
					return validation;
				}
			}
			else if (validation.p3CpuMapRequested || validation.p3WicWriteRequested || validation.p3AllowReadback || validation.p3AllowCpuMapAfterFence || validation.p3AllowWicWriterExecution) {
				validation.errorCode = "p3_feature_runtime_flags_require_runtime_execution_request";
				validation.rejectionMessage = "Render.getFeatureSummary no-GPU skeleton rejects readback, CPU Map, and WIC flags unless runtimeGpuExecutionRequested=true.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
			if (validation.p3CpuMapRequested) {
				validation.errorCode = "p3_feature_direct_cpu_map_request_forbidden";
				validation.rejectionMessage = "Render.getFeatureSummary requires CPU Map to remain behind fence-gated runtime code, not a direct command payload side effect.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}

			ExtractJsonSizeField(request.payloadJson, "requestedWidth", &validation.p3RequestedWidth);
			ExtractJsonSizeField(request.payloadJson, "requestedHeight", &validation.p3RequestedHeight);
			if (validation.p3RequestedWidth == 0 || validation.p3RequestedHeight == 0 ||
				validation.p3RequestedWidth > kP3FeatureMaxWidth ||
				validation.p3RequestedHeight > kP3FeatureMaxHeight) {
				validation.errorCode = "p3_feature_resolution_exceeds_cap";
				validation.rejectionMessage = "Render.getFeatureSummary requires bounded low-resolution dimensions no larger than 960x540.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}

			validation.p3WantsLuminanceHistogram = JsonFieldContainsString(request.payloadJson, "featureIds", "luminance_histogram_lowres");
			validation.p3WantsRoiBoundsPreview = JsonFieldContainsString(request.payloadJson, "featureIds", "roi_bounds_lowres_preview");
			if (!validation.p3WantsLuminanceHistogram && !validation.p3WantsRoiBoundsPreview) {
				validation.errorCode = "p3_feature_ids_missing_or_unsupported";
				validation.rejectionMessage = "Render.getFeatureSummary first skeleton supports luminance_histogram_lowres and roi_bounds_lowres_preview only.";
				validation.rejectedPayloadJson = BuildRejectedP3PayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP3MetricsJson();
				return validation;
			}
		}

		if (validation.renderRoiAttribution || validation.renderRoiLightingColor) {
			const bool isLightingColor = validation.renderRoiLightingColor;
			const char* roiToolName = isLightingColor ? "Render.diagnoseRoiLightingColor" : "Render.diagnoseRoiAttribution";
			const char* expectedOutputKind = isLightingColor ? kP8RPlusLightingColorOutputKindSidecarJson : kP8RPlusRoiOutputKindSidecarJson;
			const auto assignP8RPlusRejected = [&validation, isLightingColor]() {
				validation.rejectedPayloadJson = isLightingColor
					? BuildRejectedP8RPlusLightingColorPayloadJson(validation.errorCode)
					: BuildRejectedP8RPlusRoiPayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = isLightingColor
					? BuildRejectedP8RPlusLightingColorMetricsJson()
					: BuildRejectedP8RPlusRoiMetricsJson();
				};
			if (!ExtractJsonStringField(request.payloadJson, "requestId", &validation.p8rRequestId) ||
				validation.p8rRequestId.empty()) {
				validation.errorCode = "p8r_plus_roi_missing_request_id";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.requestId.";
				assignP8RPlusRejected();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "domain", &validation.p8rPayloadDomain) ||
				validation.p8rPayloadDomain != "Render") {
				validation.errorCode = "p8r_plus_roi_invalid_payload_domain";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.domain=Render.";
				assignP8RPlusRejected();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "devMode", &validation.p8rDevMode) || !validation.p8rDevMode) {
				validation.errorCode = "p8r_plus_roi_requires_dev_mode";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.devMode=true.";
				assignP8RPlusRejected();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "explicitRequest", &validation.p8rExplicitRequest) || !validation.p8rExplicitRequest) {
				validation.errorCode = "p8r_plus_roi_requires_explicit_request";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.explicitRequest=true.";
				assignP8RPlusRejected();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "coordinateSpace", &validation.p8rCoordinateSpace) ||
				validation.p8rCoordinateSpace != "full_client_physical_pixels") {
				validation.errorCode = "p8r_plus_roi_coordinate_space_must_be_full_client";
				validation.rejectionMessage = std::string(roiToolName) + " requires roi.coordinateSpace=full_client_physical_pixels.";
				assignP8RPlusRejected();
				return validation;
			}
			if (!ExtractJsonSizeField(request.payloadJson, "x", &validation.p8rRoiX) ||
				!ExtractJsonSizeField(request.payloadJson, "y", &validation.p8rRoiY) ||
				!ExtractJsonSizeField(request.payloadJson, "width", &validation.p8rRoiWidth) ||
				!ExtractJsonSizeField(request.payloadJson, "height", &validation.p8rRoiHeight) ||
				validation.p8rRoiWidth == 0 ||
				validation.p8rRoiHeight == 0 ||
				validation.p8rRoiWidth > kP8RPlusRoiMaxWidth ||
				validation.p8rRoiHeight > kP8RPlusRoiMaxHeight) {
				validation.errorCode = "p8r_plus_roi_invalid_or_unbounded_roi";
				validation.rejectionMessage = std::string(roiToolName) + " requires bounded roi x/y/width/height no larger than 960x540.";
				assignP8RPlusRejected();
				return validation;
			}
			ExtractJsonBoolField(request.payloadJson, "allowReadback", &validation.p8rAllowReadback);
			ExtractJsonBoolField(request.payloadJson, "allowCpuMapAfterFence", &validation.p8rAllowCpuMapAfterFence);
			ExtractJsonBoolField(request.payloadJson, "allowWicWriterExecution", &validation.p8rAllowWicWriterExecution);
			ExtractJsonBoolField(request.payloadJson, "cpuMapRequested", &validation.p8rCpuMapRequested);
			ExtractJsonBoolField(request.payloadJson, "wicWriteRequested", &validation.p8rWicWriteRequested);
			ExtractJsonStringField(request.payloadJson, "outputKind", &validation.p8rOutputKind);
			if (!validation.p8rAllowReadback || !validation.p8rAllowCpuMapAfterFence) {
				validation.errorCode = "p8r_plus_roi_requires_readback_contract";
				validation.rejectionMessage = std::string(roiToolName) + " requires allowReadback=true and allowCpuMapAfterFence=true.";
				assignP8RPlusRejected();
				return validation;
			}
			if (validation.p8rAllowWicWriterExecution || validation.p8rWicWriteRequested) {
				validation.errorCode = "p8r_plus_roi_wic_writer_forbidden";
				validation.rejectionMessage = std::string(roiToolName) + " forbids WIC writer execution.";
				assignP8RPlusRejected();
				return validation;
			}
			if (validation.p8rCpuMapRequested) {
				validation.errorCode = "p8r_plus_roi_direct_cpu_map_request_forbidden";
				validation.rejectionMessage = std::string(roiToolName) + " requires CPU map to stay behind fence-gated runtime code.";
				assignP8RPlusRejected();
				return validation;
			}
			if (validation.p8rOutputKind != expectedOutputKind) {
				validation.errorCode = isLightingColor ? "p8r_plus_lighting_color_output_kind_must_be_sidecar_json" : "p8r_plus_roi_output_kind_must_be_sidecar_json";
				validation.rejectionMessage = std::string(roiToolName) + " requires outputKind=" + expectedOutputKind + ".";
				assignP8RPlusRejected();
				return validation;
			}
		}

		if (validation.renderRoiOcclusionDepthObjectId) {
			const char* roiToolName = "Render.diagnoseRoiOcclusionDepthObjectId";
			const auto assignP9IRejected = [&validation]() {
				validation.rejectedPayloadJson = BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(validation.errorCode);
				validation.rejectedMetricsJson = BuildRejectedP9IOcclusionDepthObjectIdMetricsJson();
				};
			if (!ExtractJsonStringField(request.payloadJson, "requestId", &validation.p8rRequestId) ||
				validation.p8rRequestId.empty()) {
				validation.errorCode = "p9i_occlusion_probe_missing_request_id";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.requestId.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "domain", &validation.p8rPayloadDomain) ||
				validation.p8rPayloadDomain != "Render") {
				validation.errorCode = "p9i_occlusion_probe_invalid_payload_domain";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.domain=Render.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "devMode", &validation.p8rDevMode) || !validation.p8rDevMode) {
				validation.errorCode = "p9i_occlusion_probe_requires_dev_mode";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.devMode=true.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "explicitRequest", &validation.p8rExplicitRequest) || !validation.p8rExplicitRequest) {
				validation.errorCode = "p9i_occlusion_probe_requires_explicit_request";
				validation.rejectionMessage = std::string(roiToolName) + " requires payload.explicitRequest=true.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "source", &validation.p9iRoiSource) ||
				validation.p9iRoiSource != "p9i_latest_runtime_screenBox") {
				validation.errorCode = "p9i_occlusion_probe_roi_source_must_be_latest_runtime_screen_box";
				validation.rejectionMessage = std::string(roiToolName) + " requires roi.source=p9i_latest_runtime_screenBox.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonStringField(request.payloadJson, "coordinateSpace", &validation.p8rCoordinateSpace) ||
				validation.p8rCoordinateSpace != "full_client_physical_pixels") {
				validation.errorCode = "p9i_occlusion_probe_coordinate_space_must_be_full_client";
				validation.rejectionMessage = std::string(roiToolName) + " requires roi.coordinateSpace=full_client_physical_pixels.";
				assignP9IRejected();
				return validation;
			}
			if (!ExtractJsonBoolField(request.payloadJson, "requireExactScreenBoxPrecision", &validation.p9iRequireExactScreenBoxPrecision) ||
				!validation.p9iRequireExactScreenBoxPrecision) {
				validation.errorCode = "p9i_occlusion_probe_requires_exact_screen_box_precision";
				validation.rejectionMessage = std::string(roiToolName) + " requires roi.requireExactScreenBoxPrecision=true.";
				assignP9IRejected();
				return validation;
			}
			ExtractJsonBoolField(request.payloadJson, "allowWicWriterExecution", &validation.p8rAllowWicWriterExecution);
			ExtractJsonBoolField(request.payloadJson, "cpuMapRequested", &validation.p8rCpuMapRequested);
			ExtractJsonBoolField(request.payloadJson, "wicWriteRequested", &validation.p8rWicWriteRequested);
			ExtractJsonStringField(request.payloadJson, "outputKind", &validation.p8rOutputKind);
			if (validation.p8rAllowWicWriterExecution || validation.p8rWicWriteRequested) {
				validation.errorCode = "p9i_occlusion_probe_wic_writer_forbidden";
				validation.rejectionMessage = std::string(roiToolName) + " forbids WIC writer execution.";
				assignP9IRejected();
				return validation;
			}
			if (validation.p8rCpuMapRequested) {
				validation.errorCode = "p9i_occlusion_probe_direct_cpu_map_request_forbidden";
				validation.rejectionMessage = std::string(roiToolName) + " requires CPU map to stay behind later fence-gated runtime code.";
				assignP9IRejected();
				return validation;
			}
			if (validation.p8rOutputKind != kP9IOcclusionDepthObjectIdOutputKindSidecarJson) {
				validation.errorCode = "p9i_occlusion_probe_output_kind_must_be_sidecar_json";
				validation.rejectionMessage = std::string(roiToolName) + " requires outputKind=sidecar_occlusion_probe_json.";
				assignP9IRejected();
				return validation;
			}
		}

		validation.valid = true;
		return validation;
	}

	void MarkSidecarFailure(AiVfxSidecarRoiEvidence& evidence, const char* errorCode, const char* message) {
		evidence.supplementalAvailable = false;
		evidence.semantic = false;
		evidence.heuristicFallback = false;
		evidence.hashPinned = false;
		evidence.sourceBundleMutation = false;
		evidence.canonicalRoiReplacement = false;
		evidence.copyIntoSourceBundle = false;
		evidence.errorCode = errorCode ? errorCode : "sidecar_roi_unavailable";
		evidence.message = message ? message : "Sidecar ROI evidence is unavailable.";
	}

	bool ExtractAndVerifyProjectFileHash(
		const std::string& json,
		const char* pathField,
		const char* hashField,
		std::string* outPath,
		std::string* outHash) {
		std::string path;
		std::string expectedHash;
		if (!ExtractJsonStringField(json, pathField, &path) || !ExtractJsonStringField(json, hashField, &expectedHash)) {
			return false;
		}
		path = NormalizeProjectRelativePath(path);
		if (!IsSafeProjectRelativePath(path)) {
			return false;
		}
		std::string actualHash;
		if (!ComputeFileSha256(ProjectRelativePathToFilesystemPath(path), &actualHash) || actualHash != expectedHash) {
			return false;
		}
		if (outPath) {
			*outPath = path;
		}
		if (outHash) {
			*outHash = actualHash;
		}
		return true;
	}

	AiVfxSidecarRoiEvidence BuildSidecarRoiEvidence(const AiReadOnlyCommandValidation& validation) {
		AiVfxSidecarRoiEvidence evidence = {};
		if (!validation.hasSidecarRoiExtensionPath) {
			return evidence;
		}
		evidence.requested = true;
		evidence.extensionPath = validation.sidecarRoiExtensionPath;
		if (!validation.sidecarRoiErrorCode.empty()) {
			MarkSidecarFailure(evidence, validation.sidecarRoiErrorCode.c_str(), "sidecarRoiExtensionPath is not an explicit safe project-relative sidecar extension JSON path.");
			return evidence;
		}

		const std::filesystem::path extensionFsPath = ProjectRelativePathToFilesystemPath(evidence.extensionPath);
		std::string extensionJson;
		if (!ReadTextFile(extensionFsPath, &extensionJson)) {
			MarkSidecarFailure(evidence, "sidecar_roi_extension_missing", "Sidecar ROI extension JSON could not be read.");
			return evidence;
		}
		if (!ComputeFileSha256(extensionFsPath, &evidence.extensionSha256)) {
			MarkSidecarFailure(evidence, "sidecar_roi_extension_hash_failed", "Sidecar ROI extension JSON hash could not be computed.");
			return evidence;
		}

		bool sourceBundleMutation = false;
		bool canonicalRoiReplacement = true;
		bool copyIntoSourceBundle = true;
		ExtractJsonBoolField(extensionJson, "sourceBundleMutation", &sourceBundleMutation);
		ExtractJsonBoolField(extensionJson, "canonicalRoiReplacement", &canonicalRoiReplacement);
		ExtractJsonBoolField(extensionJson, "copyIntoSourceBundle", &copyIntoSourceBundle);
		evidence.sourceBundleMutation = sourceBundleMutation;
		evidence.canonicalRoiReplacement = canonicalRoiReplacement;
		evidence.copyIntoSourceBundle = copyIntoSourceBundle;
		if (sourceBundleMutation || canonicalRoiReplacement || copyIntoSourceBundle) {
			MarkSidecarFailure(evidence, "sidecar_roi_extension_unsafe_flags", "Sidecar ROI extension does not preserve supplemental-only/no-mutation flags.");
			return evidence;
		}

		if (!ExtractAndVerifyProjectFileHash(extensionJson, "sourceFinalColorPath", "sourceFinalColorSha256", &evidence.sourceFinalColorPath, &evidence.sourceFinalColorSha256) ||
			!ExtractAndVerifyProjectFileHash(extensionJson, "canonicalRoiPath", "canonicalRoiSha256", &evidence.canonicalRoiPath, &evidence.canonicalRoiSha256) ||
			!ExtractAndVerifyProjectFileHash(extensionJson, "roiPath", "roiSha256", &evidence.sidecarRoiPath, &evidence.sidecarRoiSha256)) {
			MarkSidecarFailure(evidence, "sidecar_roi_hash_validation_failed", "Sidecar ROI extension referenced files failed path or SHA256 validation.");
			return evidence;
		}

		ExtractJsonStringField(extensionJson, "sourceBundlePath", &evidence.sourceBundlePath);
		evidence.sourceBundlePath = NormalizeProjectRelativePath(evidence.sourceBundlePath);
		ExtractJsonStringField(extensionJson, "candidateId", &evidence.candidateId);
		ExtractJsonStringField(extensionJson, "candidateSource", &evidence.candidateSource);
		if (evidence.candidateSource.empty()) {
			ExtractJsonStringField(extensionJson, "source", &evidence.candidateSource);
		}
		ExtractJsonSizeField(extensionJson, "width", &evidence.sidecarRoiWidth);
		ExtractJsonSizeField(extensionJson, "height", &evidence.sidecarRoiHeight);
		ExtractJsonBoolField(extensionJson, "roiArtifactSemantic", &evidence.semantic);
		ExtractJsonBoolField(extensionJson, "roiArtifactHeuristicFallback", &evidence.heuristicFallback);

		evidence.supplementalAvailable = true;
		evidence.hashPinned = true;
		evidence.errorCode.clear();
		evidence.message = "Sidecar ROI extension validated as explicit supplemental evidence.";
		return evidence;
	}

	std::string BuildVfxContextBundleArtifactPath(const AiRuntimeConfig& config, uint64_t sessionId, uint64_t requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + "vfx_context/" + std::to_string(sessionId) + "/" + std::to_string(requestId);
	}

	std::string BuildP3FeatureExtractionArtifactPath(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const std::string& requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + kP3FeatureExtractionPrefix + "/" +
			std::to_string(sessionId) + "/" + SanitizeArtifactPathToken(requestId);
	}

	std::string BuildP8RPlusRoiAttributionArtifactPath(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const std::string& requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + kP8RPlusRoiAttributionPrefix + "/" +
			std::to_string(sessionId) + "/" + SanitizeArtifactPathToken(requestId);
	}

	std::string BuildP8RPlusLightingColorArtifactPath(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const std::string& requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + kP8RPlusLightingColorPrefix + "/" +
			std::to_string(sessionId) + "/" + SanitizeArtifactPathToken(requestId);
	}

	std::string BuildP9IOcclusionDepthObjectIdArtifactPath(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const std::string& requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + kP9IOcclusionDepthObjectIdPrefix + "/" +
			std::to_string(sessionId) + "/" + SanitizeArtifactPathToken(requestId);
	}

	std::string BuildP9IScreenBoxProjectionTimingArtifactPath(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const std::string& requestId) {
		std::string base = WideToUtf8(config.artifactDirectory);
		std::replace(base.begin(), base.end(), '\\', '/');
		if (!base.empty() && base.back() != '/') {
			base.push_back('/');
		}
		return base + kP9IScreenBoxProjectionTimingPrefix + "/" +
			std::to_string(sessionId) + "/" + SanitizeArtifactPathToken(requestId);
	}

	bool WriteTextArtifactFile(const std::filesystem::path& path, const std::string& text, std::string* errorMessage) {
		std::ofstream out{ path, std::ios::out | std::ios::binary };
		if (!out) {
			if (errorMessage) {
				*errorMessage = "Unable to open AI runtime artifact file for writing.";
			}
			return false;
		}
		out << text;
		if (!out) {
			if (errorMessage) {
				*errorMessage = "Unable to finish writing AI runtime artifact file.";
			}
			return false;
		}
		return true;
	}

	// JP: no-GPU / skeleton 娈甸殠銇с倐 sidecar artifact 銈掓浉銇嶃€乻chema 銇?hash 銈?	//     鍥哄畾銇椼伨銇欍€傘亾銈屻伀銈堛倞寰屾銇?real GPU 瀹熻銇ㄥ悓銇?result 褰㈢姸銇ц渚°仹銇嶃伨銇欍€?	// EN: Even in the no-GPU/skeleton stage we write sidecar artifacts with fixed
	//     schema and hashes. Later real GPU execution can reuse the same result shape.
	bool ExportP3FeatureSummaryArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeCommandRequest& request,
		const AiReadOnlyCommandValidation& validation,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P3 feature summary result pointer is null.";
			}
			return false;
		}

		const std::string safeRequestId = SanitizeArtifactPathToken(validation.p3RequestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP3FeatureExtractionPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P3 feature extraction artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP3FeatureExtractionArtifactPath(config, sessionId, validation.p3RequestId);
		const std::string featureSummaryJson = BuildP3FeatureSummaryObjectJson(validation) + "\n";
		const std::filesystem::path featureSummaryFile = bundleDirectory / "feature_summary.json";
		if (!WriteTextArtifactFile(featureSummaryFile, featureSummaryJson, errorMessage)) {
			return false;
		}
		std::string featureSummarySha256;
		if (!ComputeFileSha256(featureSummaryFile, &featureSummarySha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P3 feature summary artifact.";
			}
			return false;
		}
		const uint64_t featureJsonBytes = static_cast<uint64_t>(featureSummaryJson.size());

		result->status = AiRuntimeResultStatus::Ok;
		result->requestId = validation.p3RequestId;
		result->correlationId = ExtractLifecycleCorrelationId(request);
		result->message = "Prepared P3 minimal runtime execution skeleton sidecar feature JSON.";
		result->errorCode.clear();
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP3FeatureSummaryPayloadJson(
			validation,
			artifactPath + "/feature_summary.json",
			featureSummarySha256,
			featureJsonBytes);
		result->metricsJson = BuildP3FeatureSummaryMetricsJson(
			validation,
			true,
			featureJsonBytes,
			featureSummarySha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p3_feature_extraction_bundle\""
			<< ",\"version\":\"0.1\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(validation.p3RequestId) << "\""
			<< ",\"commandRequestId\":" << request.id
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"getFeatureSummary\""
			<< ",\"artifactKind\":\"p3_minimal_runtime_execution_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"files\":{\"featureSummary\":\"feature_summary.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"featureSummarySha256\":\"" << EscapeJson(featureSummarySha256) << "\"}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	// JP: real GPU readback 寰屻伄 feature summary 銈?sidecar JSON 銇ㄣ仐銇︿繚瀛樸仐銇俱仚銆?	//     PNG 銇с伅銇亸鏁板€ょ壒寰淬倰杩斻仚銇撱仺銇с€丄I 銇敾闈綔鍝併倰銉囥兗銈裤仺銇椼仸妞滆銇с亶銇俱仚銆?	// EN: After real GPU readback, feature summary is stored as sidecar JSON.
	//     Returning numeric features lets AI validate visuals as data, not only as screenshots.
	bool ExportP8RPlusRoiAttributionSkeletonArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeCommandRequest& request,
		const AiReadOnlyCommandValidation& validation,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P8R+ ROI attribution result pointer is null.";
			}
			return false;
		}

		const std::string safeRequestId = SanitizeArtifactPathToken(validation.p8rRequestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP8RPlusRoiAttributionPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P8R+ ROI attribution artifact directory.";
			}
			return false;
		}

		const std::string artifactPath =
			WideToUtf8(config.artifactDirectory) + "/" +
			kP8RPlusRoiAttributionPrefix + "/" +
			std::to_string(sessionId) + "/" +
			safeRequestId;
		const std::string diagnosisJson = BuildP8RPlusRoiAttributionDiagnosisJson(validation) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "roi_diagnosis.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P8R+ ROI diagnosis artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = AiRuntimeResultStatus::Ok;
		result->requestId = validation.p8rRequestId;
		result->correlationId = ExtractLifecycleCorrelationId(request);
		result->message = "Prepared P8R+ ROI attribution command skeleton sidecar; runtime readback remains blocked.";
		result->errorCode.clear();
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP8RPlusRoiAttributionPayloadJson(
			validation,
			artifactPath + "/roi_diagnosis.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP8RPlusRoiAttributionMetricsJson(
			validation,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_roi_attribution_bundle\""
			<< ",\"version\":\"0.1\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"commandRequestId\":" << request.id
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiAttribution\""
			<< ",\"artifactKind\":\"p8r_plus_roi_attribution_runtime_command_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"BlockedForRuntimeReadback\""
			<< ",\"files\":{\"diagnosis\":\"roi_diagnosis.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"objectMaterialAttributionClaimed\":false}"
			<< ",\"nextMinimalUnblocker\":\"Implement bounded ObjectId/MaterialId ROI readback histograms before Accepted attribution verdict.\""
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP8RPlusLightingColorSkeletonArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeCommandRequest& request,
		const AiReadOnlyCommandValidation& validation,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P8R+ lighting/color diagnosis result pointer is null.";
			}
			return false;
		}

		const std::string safeRequestId = SanitizeArtifactPathToken(validation.p8rRequestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP8RPlusLightingColorPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P8R+ lighting/color diagnosis artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP8RPlusLightingColorArtifactPath(config, sessionId, validation.p8rRequestId);
		const std::string diagnosisJson = BuildP8RPlusLightingColorDiagnosisJson(validation) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "lighting_color_diagnosis.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P8R+ lighting/color diagnosis artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = AiRuntimeResultStatus::Ok;
		result->requestId = validation.p8rRequestId;
		result->correlationId = ExtractLifecycleCorrelationId(request);
		result->message = "Prepared P8R+ lighting/color diagnosis command skeleton sidecar; runtime channel stats remain missing.";
		result->errorCode.clear();
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP8RPlusLightingColorPayloadJson(
			validation,
			artifactPath + "/lighting_color_diagnosis.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP8RPlusLightingColorMetricsJson(
			validation,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_lighting_color_diagnosis_bundle\""
			<< ",\"version\":\"0.1\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"commandRequestId\":" << request.id
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiLightingColor\""
			<< ",\"artifactKind\":\"p8r_plus_lighting_color_diagnosis_runtime_command_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"BlockedForRuntimeLightingColorStats\""
			<< ",\"files\":{\"diagnosis\":\"lighting_color_diagnosis.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"fixAttempt\":false,\"lightingColorRootCauseClaimed\":false}"
			<< ",\"nextMinimalUnblocker\":\"Implement request-scoped final color/depth/normal/material ROI stats before supported lighting/color root-cause verdict.\""
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP9IOcclusionDepthObjectIdSkeletonArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeCommandRequest& request,
		const AiReadOnlyCommandValidation& validation,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P9I occlusion depth/objectId probe result pointer is null.";
			}
			return false;
		}

		const std::string safeRequestId = SanitizeArtifactPathToken(validation.p8rRequestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP9IOcclusionDepthObjectIdPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P9I occlusion depth/objectId probe artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP9IOcclusionDepthObjectIdArtifactPath(config, sessionId, validation.p8rRequestId);
		const std::string diagnosisJson = BuildP9IOcclusionDepthObjectIdDiagnosisJson(validation) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "occlusion_probe.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P9I occlusion probe artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = AiRuntimeResultStatus::Ok;
		result->requestId = validation.p8rRequestId;
		result->correlationId = ExtractLifecycleCorrelationId(request);
		result->message = "Prepared P9I occlusion depth/objectId probe command skeleton sidecar; runtime depth/objectId sampling remains missing.";
		result->errorCode.clear();
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP9IOcclusionDepthObjectIdPayloadJson(
			validation,
			artifactPath + "/occlusion_probe.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP9IOcclusionDepthObjectIdMetricsJson(
			validation,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p9i_occlusion_depth_objectid_probe_bundle\""
			<< ",\"version\":\"0.1\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(validation.p8rRequestId) << "\""
			<< ",\"commandRequestId\":" << request.id
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiOcclusionDepthObjectId\""
			<< ",\"artifactKind\":\"p9i_occlusion_depth_objectid_probe_runtime_command_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"BlockedForRuntimeDepthObjectIdProbe\""
			<< ",\"files\":{\"diagnosis\":\"occlusion_probe.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"roi\":{\"source\":\"" << EscapeJson(validation.p9iRoiSource)
			<< "\",\"coordinateSpace\":\"" << EscapeJson(validation.p8rCoordinateSpace)
			<< "\",\"requireExactScreenBoxPrecision\":" << (validation.p9iRequireExactScreenBoxPrecision ? "true" : "false") << "}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"fixAttempt\":false,\"trueOcclusionClaimed\":false}"
			<< ",\"nextMinimalUnblocker\":\"Implement same-request depth stats, ObjectId/MaterialId histograms, target-vs-scene depth comparison, and full-client capture ref before supported true-occlusion verdict.\""
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP8RPlusRoiAttributionRuntimeArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusRoiAttributionSummary& summary,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P8R+ ROI attribution result pointer is null.";
			}
			return false;
		}
		const std::string safeRequestId = SanitizeArtifactPathToken(request.requestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP8RPlusRoiAttributionPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P8R+ ROI attribution runtime artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP8RPlusRoiAttributionArtifactPath(config, sessionId, request.requestId);
		const std::string diagnosisJson = BuildP8RPlusRoiAttributionDiagnosisJson(request, summary) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "roi_diagnosis.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P8R+ ROI runtime diagnosis artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = summary.accepted ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
		result->requestId = request.requestId;
		result->correlationId = request.correlationId;
		result->message = summary.message.empty()
			? "Completed P8R+ bounded ObjectId/MaterialId ROI histogram readback sidecar JSON."
			: summary.message;
		result->errorCode = summary.accepted ? "" : summary.errorCode;
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP8RPlusRoiAttributionPayloadJson(
			request,
			summary,
			artifactPath + "/roi_diagnosis.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP8RPlusRoiAttributionMetricsJson(
			request,
			summary,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_roi_attribution_bundle\""
			<< ",\"version\":\"0.2\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"commandRequestId\":" << request.commandId
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiAttribution\""
			<< ",\"artifactKind\":\"p8r_plus_id_histogram_readback_runtime_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"files\":{\"diagnosis\":\"roi_diagnosis.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"roi\":{\"x\":" << request.x
			<< ",\"y\":" << request.y
			<< ",\"width\":" << request.width
			<< ",\"height\":" << request.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace) << "\"}"
			<< ",\"runtimeExecution\":{\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue << "}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"transparentAttributionClaimed\":false,\"fullMaterialShaderSemanticsClaimed\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP8RPlusLightingColorChannelStatsRuntimeArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P8R+ lighting/color channel stats result pointer is null.";
			}
			return false;
		}
		const std::string safeRequestId = SanitizeArtifactPathToken(request.requestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP8RPlusLightingColorPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P8R+ lighting/color channel stats artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP8RPlusLightingColorArtifactPath(config, sessionId, request.requestId);
		const std::string diagnosisJson = BuildP8RPlusLightingColorDiagnosisJson(request, summary) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "lighting_color_diagnosis.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P8R+ lighting/color channel stats artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = summary.accepted ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
		result->requestId = request.requestId;
		result->correlationId = request.correlationId;
		result->message = summary.message.empty()
			? "Completed P8R+ bounded final-color luminance and surface-ID channel stats sidecar JSON."
			: summary.message;
		result->errorCode = summary.accepted ? "" : summary.errorCode;
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP8RPlusLightingColorPayloadJson(
			request,
			summary,
			artifactPath + "/lighting_color_diagnosis.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP8RPlusLightingColorMetricsJson(
			request,
			summary,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p8r_plus_lighting_color_diagnosis_bundle\""
			<< ",\"version\":\"0.2\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"commandRequestId\":" << request.commandId
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiLightingColor\""
			<< ",\"artifactKind\":\"p8r_plus_lighting_color_channel_stats_runtime_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"files\":{\"diagnosis\":\"lighting_color_diagnosis.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"roi\":{\"x\":" << request.x
			<< ",\"y\":" << request.y
			<< ",\"width\":" << request.width
			<< ",\"height\":" << request.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace) << "\"}"
			<< ",\"runtimeExecution\":{\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue << "}"
			<< ",\"channelStats\":{\"finalColorLuminance\":" << (summary.finalColorLuminanceStats.available ? "true" : "false")
			<< ",\"objectIdHistogram\":" << (summary.objectIdHistogram.available ? "true" : "false")
			<< ",\"materialIdHistogram\":" << (summary.materialIdHistogram.available ? "true" : "false")
			<< ",\"depthStats\":" << (summary.depthStatsAvailable ? "true" : "false")
			<< ",\"normalStats\":" << (summary.normalStatsAvailable ? "true" : "false")
			<< ",\"prepostDelta\":" << (summary.prepostDeltaAvailable ? "true" : "false") << "}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"fixAttempt\":false,\"lightingColorRootCauseClaimed\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP9IOcclusionDepthObjectIdRuntimeArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P9I occlusion depth/objectId result pointer is null.";
			}
			return false;
		}
		const std::string safeRequestId = SanitizeArtifactPathToken(request.requestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP9IOcclusionDepthObjectIdPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P9I occlusion depth/objectId artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP9IOcclusionDepthObjectIdArtifactPath(config, sessionId, request.requestId);
		const std::string diagnosisJson = BuildP9IOcclusionDepthObjectIdDiagnosisJson(request, summary) + "\n";
		const std::filesystem::path diagnosisFile = bundleDirectory / "occlusion_probe.json";
		if (!WriteTextArtifactFile(diagnosisFile, diagnosisJson, errorMessage)) {
			return false;
		}
		std::string diagnosisSha256;
		if (!ComputeFileSha256(diagnosisFile, &diagnosisSha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P9I occlusion depth/objectId artifact.";
			}
			return false;
		}
		const uint64_t diagnosisJsonBytes = static_cast<uint64_t>(diagnosisJson.size());

		result->status = summary.accepted ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
		result->requestId = request.requestId;
		result->correlationId = request.correlationId;
		result->message = summary.message.empty()
			? "Completed P9I bounded depth/ObjectId/MaterialId ROI readback sidecar JSON; true occlusion remains gated."
			: summary.message;
		result->errorCode = summary.accepted ? "" : summary.errorCode;
		result->artifactPath = artifactPath;
		result->payloadJson = BuildP9IOcclusionDepthObjectIdPayloadJson(
			request,
			summary,
			artifactPath + "/occlusion_probe.json",
			diagnosisSha256,
			diagnosisJsonBytes);
		result->metricsJson = BuildP9IOcclusionDepthObjectIdMetricsJson(
			request,
			summary,
			true,
			diagnosisJsonBytes,
			diagnosisSha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p9i_occlusion_depth_objectid_probe_bundle\""
			<< ",\"version\":\"0.2\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"commandRequestId\":" << request.commandId
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"diagnoseRoiOcclusionDepthObjectId\""
			<< ",\"artifactKind\":\"p9i_depth_objectid_true_occlusion_readback_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"status\":\"" << EscapeJson(summary.status) << "\""
			<< ",\"files\":{\"diagnosis\":\"occlusion_probe.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"diagnosisSha256\":\"" << EscapeJson(diagnosisSha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"roi\":{\"source\":\"p9i_latest_runtime_screenBox\""
			<< ",\"x\":" << request.x
			<< ",\"y\":" << request.y
			<< ",\"width\":" << request.width
			<< ",\"height\":" << request.height
			<< ",\"coordinateSpace\":\"" << EscapeJson(request.coordinateSpace)
			<< "\",\"requireExactScreenBoxPrecision\":true}"
			<< ",\"runtimeExecution\":{\"gpuWorkSubmitted\":" << (summary.gpuWorkSubmitted ? "true" : "false")
			<< ",\"copyTextureRegionExecuted\":" << (summary.copyTextureRegionExecuted ? "true" : "false")
			<< ",\"readbackPerformed\":" << (summary.readbackPerformed ? "true" : "false")
			<< ",\"cpuMapPerformed\":" << (summary.cpuMapPerformed ? "true" : "false")
			<< ",\"fenceCompletedBeforeCpuMap\":" << (summary.fenceCompletedBeforeMap ? "true" : "false")
			<< ",\"submittedFenceValue\":" << summary.submittedFenceValue
			<< ",\"completedFenceValue\":" << summary.completedFenceValue << "}"
			<< ",\"evidence\":{\"depthStats\":" << (summary.depthStats.available ? "true" : "false")
			<< ",\"objectIdHistogram\":" << (summary.objectIdHistogram.available ? "true" : "false")
			<< ",\"materialIdHistogram\":" << (summary.materialIdHistogram.available ? "true" : "false")
			<< ",\"targetVsSceneDepthComparison\":" << (summary.targetVsSceneDepthComparison.available ? "true" : "false")
			<< ",\"fullClientCaptureRef\":false"
			<< ",\"trueOcclusionClaimed\":false}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false,\"fixAttempt\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}

	bool ExportP3RealFeatureSummaryArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeP3FeatureRequest& request,
		const AiRuntimeP3FeatureExtractionSummary& summary,
		AiRuntimeCommandResult* result,
		std::string* errorMessage) {
		if (!result) {
			if (errorMessage) {
				*errorMessage = "P3 real feature summary result pointer is null.";
			}
			return false;
		}
		const std::string safeRequestId = SanitizeArtifactPathToken(request.requestId);
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			kP3FeatureExtractionPrefix /
			std::to_string(sessionId) /
			safeRequestId;

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create P3 real feature extraction artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildP3FeatureExtractionArtifactPath(config, sessionId, request.requestId);
		const std::string featureSummaryJson = BuildP3RealFeatureSummaryObjectJson(request, summary) + "\n";
		const std::filesystem::path featureSummaryFile = bundleDirectory / "feature_summary.json";
		if (!WriteTextArtifactFile(featureSummaryFile, featureSummaryJson, errorMessage)) {
			return false;
		}
		std::string featureSummarySha256;
		if (!ComputeFileSha256(featureSummaryFile, &featureSummarySha256)) {
			if (errorMessage) {
				*errorMessage = "Unable to hash P3 real feature summary artifact.";
			}
			return false;
		}
		const uint64_t featureJsonBytes = static_cast<uint64_t>(featureSummaryJson.size());

		result->status = summary.accepted ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
		result->message = summary.message.empty()
			? "Completed P3 minimal real GPU feature extraction sidecar JSON."
			: summary.message;
		result->errorCode = summary.accepted ? "" : summary.errorCode;
		result->artifactPath = artifactPath;
		result->payloadJson = "{\"accepted\":" + std::string(summary.accepted ? "true" : "false") +
			",\"status\":\"" + EscapeJson(summary.status) + "\"" +
			",\"errorCode\":\"" + EscapeJson(summary.errorCode) + "\"" +
			",\"featureSummaryAvailable\":" + std::string(summary.accepted ? "true" : "false") +
			",\"visualFeatureRefs\":[{\"kind\":\"sidecar_feature_json\",\"path\":\"" +
			EscapeJson(artifactPath + "/feature_summary.json") +
			"\",\"sha256\":\"" + EscapeJson(featureSummarySha256) +
			"\",\"canonicalReplacement\":false,\"sourceBundleMutation\":false}]" +
			",\"featureSummary\":" + BuildP3RealFeatureSummaryObjectJson(request, summary) +
			",\"metrics\":" + BuildP3RealFeatureMetricsJson(request, summary, true, featureJsonBytes, featureSummarySha256) +
			",\"safety\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"gpuWorkSubmitted\":" +
			std::string(summary.gpuWorkSubmitted ? "true" : "false") +
			",\"copyTextureRegionExecuted\":" + std::string(summary.copyTextureRegionExecuted ? "true" : "false") +
			",\"renderGraphCopyPerformed\":" + std::string(summary.copyTextureRegionExecuted ? "true" : "false") +
			",\"gpuReadbackPerformed\":" + std::string(summary.readbackPerformed ? "true" : "false") +
			",\"cpuMapPerformed\":" + std::string(summary.cpuMapPerformed ? "true" : "false") +
			",\"fenceCompletedBeforeCpuMap\":" + std::string(summary.fenceCompletedBeforeMap ? "true" : "false") +
			",\"wicWriterCalled\":false,\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false,\"cleanRebuild\":false}}";
		result->metricsJson = BuildP3RealFeatureMetricsJson(
			request,
			summary,
			true,
			featureJsonBytes,
			featureSummarySha256);

		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, *result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		std::string resultSha256;
		ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.runtime.p3_feature_extraction_bundle\""
			<< ",\"version\":\"0.2\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":\"" << EscapeJson(request.requestId) << "\""
			<< ",\"commandRequestId\":" << request.commandId
			<< ",\"domain\":\"Render\""
			<< ",\"tool\":\"getFeatureSummary\""
			<< ",\"artifactKind\":\"p3_minimal_real_gpu_feature_extraction_skeleton\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"sourceStage\":\"" << EscapeJson(request.sourceStage) << "\""
			<< ",\"files\":{\"featureSummary\":\"feature_summary.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
			<< ",\"hashes\":{\"featureSummarySha256\":\"" << EscapeJson(featureSummarySha256)
			<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
			<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"wicWriter\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		result->payloadJson = result->payloadJson;
		return true;
	}

	bool ExportVfxContextBundleArtifact(
		const AiRuntimeConfig& config,
		uint64_t sessionId,
		const AiRuntimeCommandRequest& request,
		const std::string& sourcePath,
		const AiVfxContextBuildResult& build,
		const AiRuntimeCommandResult& result,
		std::string* errorMessage) {
		const std::filesystem::path bundleDirectory =
			std::filesystem::path(config.artifactDirectory) /
			"vfx_context" /
			std::to_string(sessionId) /
			std::to_string(request.id);

		std::error_code ec;
		std::filesystem::create_directories(bundleDirectory, ec);
		if (ec) {
			if (errorMessage) {
				*errorMessage = "Unable to create VFX context bundle artifact directory.";
			}
			return false;
		}

		const std::string artifactPath = BuildVfxContextBundleArtifactPath(config, sessionId, request.id);
		std::ostringstream manifest;
		manifest << "{"
			<< "\"schema\":\"ai.vfx.context_bundle\""
			<< ",\"version\":\"0.1\""
			<< ",\"sessionId\":" << sessionId
			<< ",\"requestId\":" << request.id
			<< ",\"createdAtFrame\":0"
			<< ",\"domain\":\"VFX\""
			<< ",\"tool\":\"getContext\""
			<< ",\"sourcePath\":\"" << EscapeJson(sourcePath) << "\""
			<< ",\"access\":\"ReadOnly\""
			<< ",\"artifactKind\":\"cpu_only_vfx_context\""
			<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
			<< ",\"files\":{\"manifest\":\"manifest.json\",\"context\":\"context.json\",\"result\":\"result.json\"}"
			<< ",\"metrics\":" << (result.metricsJson.empty() ? "{}" : result.metricsJson)
			<< ",\"limits\":{\"directoryScan\":false,\"assetWrite\":false,\"draftWrite\":false,\"gpuReadback\":false,\"finalColor\":false,\"replayCompare\":false}"
			<< "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "context.json", build.contextJson + "\n", errorMessage)) {
			return false;
		}
		std::ostringstream resultJson;
		resultJson << "{";
		AppendCommandResultCoreJson(resultJson, result);
		resultJson << "}\n";
		if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
			return false;
		}
		if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
			return false;
		}
		return true;
	}
}

bool AiRuntimeHost::Initialize(const AiRuntimeConfig& config) {
	StopWorldSnapshotArchive();
	mConfig = config;
	mSessionId = static_cast<uint64_t>(
		std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	mNextCommandId = 1;
	mCaptureAccumulator = 0.0f;
	mCapabilities.clear();
	mSchemas.clear();
	mSnapshots.clear();
	mTraceEvents.clear();
	mCommands.clear();
	mResults.clear();
	mLifecycleRegistry.Reset();
	mDataJournal.Reset();
	mTextEvidenceStore.Reset();
	mDomainMaturityRegistry.Reset();
	if (!mConfig.enabled) {
		return false;
	}
	if (mConfig.observeHz <= 0.0f) {
		mConfig.observeHz = 5.0f;
	}
	if (mConfig.artifactDirectory.empty()) {
		mConfig.artifactDirectory = L"Res/AiBridge/Pipeline";
	}
	AiLifecycleRegistryConfig lifecycleConfig = {};
	lifecycleConfig.archiveDirectory = mConfig.artifactDirectory;
	lifecycleConfig.lineType = "request_lifecycle";
	lifecycleConfig.legacySchema = "ai.runtime.request_lifecycle";
	lifecycleConfig.registrySchema = "ai.runtime.lifecycle_transition";
	lifecycleConfig.sessionId = mSessionId;
	lifecycleConfig.maxRecords = mMaxLifecycleRecords;
	lifecycleConfig.defaultTimeoutMs = mConfig.lifecycleDefaultTimeoutMs;
	mLifecycleRegistry.Configure(lifecycleConfig);
	mDataJournal.Configure(mConfig.dataChanges);
	if (mConfig.dataChanges.enabled) {
		std::error_code pathError;
		const auto root = std::filesystem::absolute(mConfig.artifactDirectory, pathError);
		if (!pathError) mTextEvidenceStore.Configure(root, mSessionId);
	}
	mLifecycleRegistry.BindDataChangeJournal(&mDataJournal, mSessionId, "runtime_host", &mTextEvidenceStore);
	mLifecycleController.Configure(mConfig.artifactDirectory, mSessionId, mConfig.lifecycleDefaultTimeoutMs);
	// JP: schema registry 銇€孉I 銇屼綍銈掑懠銇广倠銇嬨€嶃倰鑷鏄庛仚銈嬨仧銈併伄鍙板赋銇с仚銆?	//     transport 瀹熻銈堛倞鍏堛伀 registry 銈掑浐銈併倠銇撱仺銇с€侀潰鎺ユ檪銇倐瀹夊叏澧冪晫銈?	//     銈炽兗銉変笂銇ц鏄庛仹銇嶃伨銇欍€?	// EN: The schema registry is the self-describing ledger of what AI may call.
	//     We stabilize it before any transport implementation so the safety model
	//     is visible in code and review artifacts.
	auto appendJsonStringArray = [](std::ostream& out, const char* const* items, size_t count) {
		out << '[';
		for (size_t i = 0; i < count; ++i) {
			if (i != 0) {
				out << ',';
			}
			out << '"' << EscapeJson(items[i] ? items[i] : "") << '"';
		}
		out << ']';
	};
	// JP: Game DevTools domain descriptor 銇?Runtime/World/Render/VFX 銇仼銈?	//     涓€銇ゃ仛銇よ鏄庛仐銇俱仚銆傜従娈甸殠銇с伅 read-only/default-safe 銈掓槑绀恒仐銆?	//     HTTP/WebSocket/MCP transport 銇?false 銇伨銇俱伀銇椼伨銇欍€?	// EN: Game DevTools domain descriptors explain each domain such as Runtime,
	//     World, Render, and VFX. They stay read-only/default-safe here, with
	//     HTTP/WebSocket/MCP transports explicitly false.
	auto registerGameDevToolsDomainDescriptor = [&](
		const char* domain,
		const char* const* commands,
		size_t commandCount,
		const char* const* events,
		size_t eventCount,
		const char* safetySummary,
		const char* implementationState) {
		std::ostringstream descriptor;
		descriptor << "{"
			<< "\"schema\":\"game.devtools.domain_descriptor\""
			<< ",\"version\":\"0.1.0\""
			<< ",\"name\":\"" << EscapeJson(domain ? domain : "") << "\""
			<< ",\"commands\":";
		appendJsonStringArray(descriptor, commands, commandCount);
		descriptor << ",\"events\":";
		appendJsonStringArray(descriptor, events, eventCount);
		descriptor << ",\"access\":\"ReadOnly\""
			<< ",\"implementationState\":\"" << EscapeJson(implementationState ? implementationState : "planned_read_only") << "\""
			<< ",\"safetySummary\":\"" << EscapeJson(safetySummary ? safetySummary : "") << "\""
			<< ",\"safety\":{"
			<< "\"readOnly\":true"
			<< ",\"defaultOff\":true"
			<< ",\"requestDriven\":true"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false"
			<< ",\"boundedScans\":true"
			<< ",\"noImplicitLatest\":true"
			<< ",\"transport\":{\"http\":false,\"webSocket\":false,\"mcp\":false}"
			<< "}"
			<< "}";
		RegisterSchema({
			std::string("game.devtools.domain_descriptor.") + (domain ? domain : "Unknown"),
			domain ? domain : "Runtime",
			"0.1.0",
			"ReadOnly",
			std::string("Game DevTools Protocol read-only domain descriptor for ") + (domain ? domain : "Unknown") + ".",
			descriptor.str()
			});
	};
	// JP: command/result boundary descriptor 銇€宺equest 銇屻仼銇嗗叆銈娿€乺esult 銇?	//     銇┿亞杩斻倠銇嬨€嶃倰 domain 銇斻仺銇浐瀹氥仐銇俱仚銆傘亾銈屻伀銈堛倞 Agent 鍋淬伅
	//     artifactRef銆乻table error code銆丷esultBus metrics 銈掑悓銇樺舰銇ф壉銇堛伨銇欍€?	// EN: Command/result boundary descriptors fix the request/result contract per
	//     domain. Agents can then handle artifact refs, stable error codes, and
	//     ResultBus metrics consistently.
	auto registerGameDevToolsCommandResultBoundary = [&](
		const char* domain,
		const char* method,
		const char* access,
		const char* implementationState,
		const char* const* metrics,
		size_t metricCount) {
		static const char* stableErrorCodes[] = {
			"ok",
			"protocol_invalid_domain",
			"protocol_invalid_method",
			"protocol_access_denied",
			"protocol_params_invalid",
			"protocol_artifact_path_invalid",
			"protocol_artifact_hash_missing",
			"protocol_artifact_hash_mismatch",
			"protocol_implicit_latest_forbidden",
			"protocol_unbounded_scan_forbidden",
			"protocol_mutation_forbidden",
			"protocol_transport_forbidden",
			"protocol_not_implemented",
			"protocol_runtime_unavailable",
			"protocol_internal_error"
		};
		std::ostringstream descriptor;
		descriptor << "{"
			<< "\"schema\":\"game.devtools.command_result_boundary\""
			<< ",\"version\":\"0.1.0\""
			<< ",\"domain\":\"" << EscapeJson(domain ? domain : "") << "\""
			<< ",\"method\":\"" << EscapeJson(method ? method : "") << "\""
			<< ",\"access\":\"" << EscapeJson(access ? access : "ReadOnly") << "\""
			<< ",\"implementationState\":\"" << EscapeJson(implementationState ? implementationState : "planned_read_only") << "\""
			<< ",\"requestEnvelope\":\"game.devtools.command.request\""
			<< ",\"resultEnvelope\":\"game.devtools.command.result\""
			<< ",\"compatibleRequest\":\"ai.runtime.command.request\""
			<< ",\"compatibleResult\":\"ai.runtime.command.result\""
			<< ",\"correlationIdRequired\":true"
			<< ",\"requestIdRequiredForArtifacts\":true"
			<< ",\"artifactRefRules\":{"
			<< "\"projectRelativePathOnly\":true"
			<< ",\"allowedRoot\":\"Res/AiBridge/Pipeline\""
			<< ",\"sha256RequiredWhenArtifactExists\":true"
			<< ",\"noImplicitLatest\":true"
			<< ",\"canonicalReplacement\":false"
			<< ",\"sourceMutation\":false"
			<< ",\"runtimeMutation\":false"
			<< "}"
			<< ",\"stableErrorCodes\":";
		appendJsonStringArray(descriptor, stableErrorCodes, std::size(stableErrorCodes));
		descriptor << ",\"resultBusMetrics\":";
		appendJsonStringArray(descriptor, metrics, metricCount);
		descriptor << ",\"failureShape\":{"
			<< "\"status\":[\"Rejected\",\"Failed\"]"
			<< ",\"errorCode\":\"protocol_*\""
			<< ",\"artifactRefs\":[]"
			<< ",\"safety\":{\"sourceBundleMutation\":false,\"canonicalRoiReplacement\":false,\"runtimeMutation\":false,\"debugMutationCommands\":false,\"noFakeRefs\":true}"
			<< "}"
			<< ",\"safety\":{"
			<< "\"schemaOnly\":true"
			<< ",\"readOnly\":true"
			<< ",\"defaultSafe\":true"
			<< ",\"sourceBundleMutation\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"debugMutationCommands\":false"
			<< ",\"boundedScans\":true"
			<< ",\"noImplicitLatest\":true"
			<< ",\"transport\":{\"http\":false,\"webSocket\":false,\"mcp\":false}"
			<< "}"
			<< "}";
		RegisterSchema({
			std::string("game.devtools.command_result_boundary.") + (method ? method : "Unknown"),
			domain ? domain : "Runtime",
			"0.1.0",
			access ? access : "ReadOnly",
			std::string("Game DevTools Protocol schema-only command/result boundary descriptor for ") + (method ? method : "Unknown") + ".",
			descriptor.str()
			});
	};
	// JP: capability 銇潰鎺ユ檪銇€屻仼銇?domain 銈?AI 銇岃銈併倠銇嬨€嶃倰涓€鐩仹绀恒仚涓€瑕с仹銇欍€?	//     銇撱亾銇亗銈嬨倐銇伅 read-oriented 銇с€佸疅琛屻倓 mutation 銇垾 gate 銇屽繀瑕併仹銇欍€?	// EN: Capabilities are the interview-readable list of domains AI can inspect.
	//     These entries are read-oriented; execution and mutation require separate gates.
	RegisterCapability({ "Runtime", "getSession", "read", "Return the current AI runtime session and enabled domains." });
	RegisterCapability({ "Runtime", "getCapabilities", "read", "Return registered AI runtime domains, tools, and safety levels." });
	RegisterCapability({ "Runtime", "getSchemas", "read", "Return registered AI runtime schema descriptors." });
	RegisterCapability({ "Runtime", "getDomainMaturity", "read", "Return domain maturity levels, live coverage, unsupported claims, and evidence refs." });
	RegisterCapability({ "World", "getSnapshot", "read", "Return a reduced CPU-only world summary snapshot." });
	RegisterCapability({ "ECS", "queryEntities", "read", "Return bounded entity-query descriptor metadata without exposing mutable ECS storage." });
	RegisterCapability({ "Render", "getFrameSummary", "read", "Return reduced frame submission and pass timing counters." });
	RegisterCapability({ "Render", "getFeatureSummary", "read", "Return a default-off P3 feature request/result skeleton or explicit sidecar feature JSON artifact." });
	RegisterCapability({ "Render", "diagnoseRoiAttribution", "capture", "Validate a user-selected full-client ROI and write a P8R+ diagnosis sidecar; object/material attribution remains blocked until ID readback histograms are implemented." });
	RegisterCapability({ "Render", "diagnoseRoiLightingColor", "capture", "Validate a user-selected full-client ROI lighting/color question and write a conservative P8R+ sidecar; root-cause claims remain blocked until channel-specific runtime stats are implemented." });
	RegisterCapability({ "Render", "diagnoseRoiOcclusionDepthObjectId", "capture", "Validate a P9I runtime screenBox ROI source and write a conservative occlusion probe sidecar; true occlusion remains blocked until depth/object/material runtime evidence is implemented." });
	RegisterCapability({ "Gameplay", "getPlayerState", "read", "Return reduced player transform, movement, and action state." });
	RegisterCapability({ "Gameplay", "getActionState", "read", "Return reduced player action/action phase state without gameplay mutation." });
	RegisterCapability({ "VFX", "getContext", "read", "Return CPU-only VFX system, emitter, material, module, curve, and parameter context." });
	RegisterCapability({ "Trace", "getRecentEvents", "read", "Return a bounded recent event timeline for AI diagnostics." });
	RegisterCapability({ "Data", "getArtifactCatalog", "read", "Return bounded hash-pinned artifact catalog metadata under Res/AiBridge/Pipeline." });
	RegisterCapability({ "Data", "getChanges", "read", "Query bounded registered native write-boundary changes with explicit coverage, loss and unknown history; not all-engine monitoring." });
	RegisterCapability({ "Data", "getTextEvidence", "read", "Read complete verified text referenced by a current-session data event; no arbitrary paths or partial output." });
	RegisterCapability({ "Diagnostics", "getRecentEvents", "read", "Return recent trace events through a read-only command/result loop." });
	RegisterCapability({ "Diagnostics", "getLastResult", "read", "Return the latest command or capture result." });
	RegisterSchema({
		"ai.native.data_changes.query.v1", "Data", "2.0.0", "ReadOnly",
		"Strict flat exact-selector query for explicit native writes; no arbitrary field evaluation or paths.",
		"{\"type\":\"object\",\"additionalProperties\":false,\"properties\":{"
		"\"epoch\":{\"type\":\"integer\",\"minimum\":0},\"afterSequence\":{\"type\":\"integer\",\"minimum\":0},"
		"\"limit\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":128,\"default\":32},"
		"\"sessionId\":{\"type\":\"integer\",\"minimum\":0},"
		"\"provider\":{\"type\":\"string\",\"maxLength\":128},\"domain\":{\"type\":\"string\",\"maxLength\":128},"
		"\"objectId\":{\"type\":\"string\",\"maxLength\":128},\"field\":{\"type\":\"string\",\"maxLength\":128},"
		"\"stage\":{\"type\":\"string\",\"maxLength\":128},\"requestId\":{\"type\":\"string\",\"maxLength\":128},"
		"\"correlationId\":{\"type\":\"string\",\"maxLength\":128},\"operationId\":{\"type\":\"string\",\"maxLength\":128}},"
		"\"x-native-limits\":{\"payloadBytes\":4096,\"selectorUtf8Bytes\":128,\"uint64Only\":true}}"
	});
	RegisterSchema({
		"ai.native.data_changes.v2", "Data", "2.0.0", "ReadOnly",
		"Actual write-boundary old/new values and context; absence and loss are explicit, not successful checks.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"status\",\"enabled\",\"epoch\",\"coverage\",\"events\",\"historyGap\",\"lostEvents\",\"budgets\"],"
		"\"properties\":{\"schema\":{\"const\":\"ai.native.data_changes.v2\"},"
		"\"status\":{\"enum\":[\"recorded\",\"not_recorded\",\"uncovered\",\"unknown\"]},"
		"\"coverage\":{\"type\":\"array\"},\"events\":{\"type\":\"array\",\"maxItems\":128},"
		"\"historyGap\":{\"type\":\"boolean\"},\"lostEvents\":{\"type\":\"integer\"}}}"
	});
	RegisterSchema({
		"ai.native.data_text_evidence.read.v1", "Data", "2.0.0", "ReadOnly",
		"Strict bounded current-session evidence handle; paths and implicit latest are forbidden.",
		"{\"type\":\"object\",\"additionalProperties\":false,\"required\":[\"evidenceId\"],\"properties\":{"
		"\"evidenceId\":{\"type\":\"string\",\"maxLength\":128},\"maxBytes\":{\"type\":\"integer\",\"minimum\":1,\"maximum\":262144,\"default\":262144}}}"
	});
	RegisterSchema({
		"ai.native.text_evidence_read.v1", "Data", "2.0.0", "ReadOnly",
		"Full verified UTF-8 text, unavailable on expiry, missing bytes, tamper or read budget failure.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"status\",\"reason\",\"reference\",\"text\"],\"properties\":{"
		"\"schema\":{\"const\":\"ai.native.text_evidence_read.v1\"},\"status\":{\"enum\":[\"available\",\"unavailable\"]},"
		"\"reason\":{\"type\":\"string\"},\"reference\":{\"type\":\"object\"},\"text\":{\"type\":\"string\"}}}"
	});
	RegisterSchema({
		"ai.runtime.session",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Session archive descriptor for the in-engine AI Native Runtime fallback output.",
		"{\"type\":\"object\",\"required\":[\"sessionId\",\"runtime\",\"role\",\"artifactDirectory\",\"observeHz\",\"maxAccess\",\"capabilities\"],\"properties\":{\"sessionId\":{\"type\":\"integer\"},\"runtime\":{\"const\":\"AiRuntimeHost\"},\"role\":{\"type\":\"string\"},\"artifactDirectory\":{\"type\":\"string\"},\"observeHz\":{\"type\":\"number\"},\"maxAccess\":{\"type\":\"string\"},\"capabilities\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"domain\",\"name\",\"access\"],\"properties\":{\"domain\":{\"type\":\"string\"},\"name\":{\"type\":\"string\"},\"access\":{\"type\":\"string\"},\"description\":{\"type\":\"string\"}}}}}}"
		});
	RegisterSchema({
		"ai.runtime.snapshot.world",
		"World",
		"0.1.0",
		"ReadOnly",
		"Reduced CPU-only world summary snapshot used for AI diagnostics.",
		"{\"type\":\"object\",\"required\":[\"runtime\",\"world\",\"render\",\"player\"],\"properties\":{\"runtime\":{\"type\":\"object\"},\"world\":{\"type\":\"object\"},\"render\":{\"type\":\"object\"},\"player\":{\"type\":\"object\",\"required\":[\"entity\",\"alive\",\"position\",\"velocity\",\"grounded\",\"movementMode\",\"action\",\"actionPhase\",\"dodgeDirection\"]}}}"
		});
	RegisterSchema({
		"ai.runtime.trace.event",
		"Trace",
		"0.1.0",
		"ReadOnly",
		"Bounded trace event archive shape for session, snapshot, and gameplay diagnostics.",
		"{\"type\":\"object\",\"required\":[\"type\",\"sessionId\",\"frameId\",\"fixedTick\",\"timeSeconds\",\"phase\",\"system\",\"event\",\"reason\",\"correlationId\",\"data\"],\"properties\":{\"type\":{\"const\":\"trace_event\"},\"sessionId\":{\"type\":\"integer\"},\"frameId\":{\"type\":\"integer\"},\"fixedTick\":{\"type\":\"integer\"},\"timeSeconds\":{\"type\":\"number\"},\"phase\":{\"type\":\"string\"},\"system\":{\"type\":\"string\"},\"entity\":{\"type\":\"string\"},\"event\":{\"type\":\"string\"},\"reason\":{\"type\":\"string\"},\"correlationId\":{\"type\":\"string\"},\"data\":{\"type\":\"object\"}}}"
		});
	RegisterSchema({
		"ai.runtime.command.request",
		"Command",
		"0.1.0",
		"CaptureOnly",
		"Command queue request envelope. P0 only records the descriptor; execution remains safety-gated.",
		"{\"type\":\"object\",\"required\":[\"id\",\"domain\",\"tool\",\"payload\",\"requestedAccess\",\"requiresHumanApproval\"],\"properties\":{\"id\":{\"type\":\"integer\"},\"domain\":{\"type\":\"string\"},\"tool\":{\"type\":\"string\"},\"payload\":{\"type\":\"object\"},\"requestedAccess\":{\"enum\":[\"ReadOnly\",\"CaptureOnly\",\"DebugMutation\",\"DraftAuthoring\"]},\"requiresHumanApproval\":{\"type\":\"boolean\"}}}"
		});
	RegisterSchema({
		"ai.runtime.command.result",
		"Result",
		"0.1.0",
		"ReadOnly",
		"Result bus envelope for command, capture, validation, and replay outcomes.",
		"{\"type\":\"object\",\"required\":[\"id\",\"status\",\"domain\",\"tool\",\"message\"],\"properties\":{\"id\":{\"type\":\"integer\"},\"status\":{\"enum\":[\"Queued\",\"Ok\",\"Rejected\",\"Failed\"]},\"domain\":{\"type\":\"string\"},\"tool\":{\"type\":\"string\"},\"message\":{\"type\":\"string\"},\"errorCode\":{\"type\":\"string\",\"description\":\"Stable machine-readable result code. Known P0 values include access_not_read_only, missing_source_path, unsafe_vfx_source_path, vfx_context_build_failed, unsupported_tool, and vfx_context_bundle_write_failed.\"},\"artifactPath\":{\"type\":\"string\"},\"payload\":{\"type\":\"object\"},\"metrics\":{\"type\":\"object\"}}}"
		});
	RegisterSchema({
		"ai.runtime.request_lifecycle",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Unified request lifecycle record for AI runtime ingress, safety decisions, result archival, and future bridge feedback correlation.",
		"{\"type\":\"object\",\"required\":[\"sequence\",\"commandId\",\"requestId\",\"correlationId\",\"domain\",\"toolOrCommand\",\"state\",\"createdAtUnixMs\",\"updatedAtUnixMs\",\"timeoutPolicy\",\"safetyDecision\"],\"properties\":{\"sequence\":{\"type\":\"integer\"},\"commandId\":{\"type\":\"integer\"},\"requestId\":{\"type\":\"string\"},\"correlationId\":{\"type\":\"string\"},\"taskType\":{\"type\":\"string\"},\"domain\":{\"type\":\"string\"},\"toolOrCommand\":{\"type\":\"string\"},\"source\":{\"type\":\"string\"},\"accessLevel\":{\"enum\":[\"ReadOnly\",\"CaptureOnly\",\"DebugMutation\",\"DraftAuthoring\"]},\"state\":{\"enum\":[\"Created\",\"Ingressed\",\"Validated\",\"Rejected\",\"Scheduled\",\"Executing\",\"WaitingForEvidence\",\"EvidenceReady\",\"CommandDecoded\",\"SafetyBlocked\",\"AppliedAsDraft\",\"Completed\",\"Failed\",\"TimedOut\",\"RolledBack\"]},\"stateReason\":{\"type\":\"string\"},\"createdAtUnixMs\":{\"type\":\"integer\"},\"updatedAtUnixMs\":{\"type\":\"integer\"},\"timeoutPolicy\":{\"type\":\"object\",\"required\":[\"policy\",\"budgetMs\",\"deadlineUnixMs\",\"stale\",\"recoveryHint\"],\"properties\":{\"policy\":{\"type\":\"string\"},\"budgetMs\":{\"type\":\"integer\"},\"deadlineUnixMs\":{\"type\":\"integer\"},\"stale\":{\"type\":\"boolean\"},\"recoveryHint\":{\"type\":\"string\"}}},\"safetyDecision\":{\"type\":\"string\"},\"humanApprovalRequired\":{\"type\":\"boolean\"},\"resultStatus\":{\"enum\":[\"\",\"Queued\",\"Ok\",\"Rejected\",\"Failed\",\"TimedOut\"]},\"errorCode\":{\"type\":\"string\"},\"artifactPath\":{\"type\":\"string\"},\"safety\":{\"type\":\"object\",\"properties\":{\"sourceBundleMutation\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"canonicalRoiReplacement\":{\"const\":false},\"debugMutationCommands\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.runtime.domain_maturity_registry",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Domain maturity registry that separates descriptor/schema/proof/live-query/live-command/draft/mutation maturity per AI Native Runtime domain.",
		R"json({"type":"object","required":["schema","version","sessionId","domainCount","records"],"properties":{"schema":{"const":"ai.runtime.domain_maturity_registry"},"version":{"type":"string"},"sessionId":{"type":"integer"},"domainCount":{"type":"integer"},"records":{"type":"array","items":{"type":"object","required":["domain","maturityLevel","readMaturity","writeMaturity","authoringMaturity","supportedTools","unsupportedClaims","evidenceRefs","safety"],"properties":{"domain":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics","Bridge"]},"maturityLevel":{"type":"integer","minimum":0,"maximum":6},"maturityName":{"enum":["descriptor-only","schema-ready","adapter-proof-ready","snapshot-query-ready","live-command-ready","draft-authoring-ready","live-mutation-ready"]},"readMaturity":{"type":"string"},"writeMaturity":{"type":"string"},"authoringMaturity":{"type":"string"},"supportsRead":{"type":"boolean"},"supportsLiveQuery":{"type":"boolean"},"supportsCommand":{"type":"boolean"},"supportsDraftAuthoring":{"type":"boolean"},"supportsLiveMutation":{"type":"boolean"},"transportExposure":{"type":"string"},"productionRemoteAllowed":{"const":false},"supportedTools":{"type":"array","items":{"type":"string"}},"unsupportedClaims":{"type":"array","items":{"type":"string"}},"evidenceRefs":{"type":"array","items":{"type":"string"}},"safety":{"type":"object","required":["sourceBundleMutation","canonicalRoiReplacement","debugMutationCommands","remoteProductionMutation","noImplicitLatest","boundedScans"],"properties":{"sourceBundleMutation":{"const":false},"canonicalRoiReplacement":{"const":false},"debugMutationCommands":{"const":false},"remoteProductionMutation":{"const":false},"noImplicitLatest":{"const":true},"boundedScans":{"const":true}}}}}}})json"
		});
	RegisterSchema({
		"game.devtools.domain_descriptor",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Domain descriptor shape for the in-engine Game DevTools Protocol registry. This is schema-only and does not start transport.",
		R"json({"type":"object","required":["schema","version","name","commands","events","access","implementationState","safety"],"properties":{"schema":{"const":"game.devtools.domain_descriptor"},"version":{"type":"string"},"name":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics"]},"commands":{"type":"array","items":{"type":"string"}},"events":{"type":"array","items":{"type":"string"}},"access":{"enum":["ReadOnly"]},"implementationState":{"enum":["runtime_available","adapter_proof_ready","planned_read_only"]},"safetySummary":{"type":"string"},"safety":{"type":"object","required":["readOnly","defaultOff","requestDriven","sourceBundleMutation","runtimeMutation","debugMutationCommands","boundedScans","noImplicitLatest","transport"],"properties":{"readOnly":{"const":true},"defaultOff":{"const":true},"requestDriven":{"const":true},"sourceBundleMutation":{"const":false},"runtimeMutation":{"const":false},"debugMutationCommands":{"const":false},"boundedScans":{"const":true},"noImplicitLatest":{"const":true},"transport":{"type":"object","required":["http","webSocket","mcp"],"properties":{"http":{"const":false},"webSocket":{"const":false},"mcp":{"const":false}}}}}}})json"
		});
	RegisterSchema({
		"game.devtools.artifact_ref",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Hash-pinned project-relative artifact reference used by Game DevTools Protocol results.",
		R"json({"type":"object","required":["kind","path","sha256","canonicalReplacement","sourceMutation","runtimeMutation"],"properties":{"kind":{"enum":["context","snapshot","trace","sidecar_feature_json","sidecar_roi_diagnosis_json","sidecar_lighting_color_diagnosis_json","sidecar_occlusion_probe_json","draft_validation","demo_package","schema_registry","stage_gate","validation_report"]},"path":{"type":"string","description":"Project-relative path only; absolute paths, parent traversal, and implicit latest are forbidden."},"sha256":{"type":"string","minLength":64,"maxLength":64},"canonicalReplacement":{"const":false},"sourceMutation":{"const":false},"runtimeMutation":{"const":false},"noImplicitLatest":{"const":true}}})json"
		});
	RegisterSchema({
		"game.devtools.command.request",
		"Runtime",
		"0.1.0",
		"CaptureOnly",
		"Game DevTools Protocol command request envelope compatible with ai.runtime.command.request; transport remains in-engine/file-backed only.",
		R"json({"type":"object","required":["id","domain","method","params","access","correlationId","safety"],"properties":{"id":{"type":"integer","description":"Monotonic per-session request id."},"domain":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics"]},"method":{"type":"string","description":"Domain-scoped method such as Render.getFeatureSummary."},"params":{"type":"object","description":"Explicit method parameters; artifact-producing commands must include requestId and bounded output rules."},"requestId":{"type":"string","description":"Optional artifact-scoped id for sidecar outputs and fresh artifact validation."},"access":{"enum":["ReadOnly","CaptureOnly","DraftAuthoring","DebugMutation"]},"correlationId":{"type":"string"},"artifactRefs":{"type":"array","items":{"$ref":"game.devtools.artifact_ref"}},"safety":{"type":"object","required":["defaultOff","requestDriven","sourceBundleMutation","runtimeMutation","debugMutationCommands","boundedScans","noImplicitLatest"],"properties":{"defaultOff":{"const":true},"requestDriven":{"const":true},"sourceBundleMutation":{"const":false},"runtimeMutation":{"const":false},"debugMutationCommands":{"const":false},"boundedScans":{"const":true},"noImplicitLatest":{"const":true},"http":{"const":false},"webSocket":{"const":false},"mcp":{"const":false}}}}})json"
		});
	RegisterSchema({
		"game.devtools.command.result",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Game DevTools Protocol command result envelope compatible with ai.runtime.command.result and existing ResultBus metrics.",
		R"json({"type":"object","required":["id","status","domain","method","message","errorCode","artifactRefs","metrics","safety"],"properties":{"id":{"type":"integer"},"status":{"enum":["Queued","Ok","Rejected","Failed"]},"domain":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics"]},"method":{"type":"string"},"message":{"type":"string"},"errorCode":{"type":"string","description":"Stable machine-readable error code; empty when status is Ok."},"correlationId":{"type":"string"},"requestId":{"type":"string"},"artifactRefs":{"type":"array","items":{"$ref":"game.devtools.artifact_ref"}},"metrics":{"type":"object","description":"ResultBus-compatible metrics object."},"safety":{"type":"object","required":["sourceBundleMutation","canonicalRoiReplacement","runtimeMutation","debugMutationCommands","noFakeRefs"],"properties":{"sourceBundleMutation":{"const":false},"canonicalRoiReplacement":{"const":false},"runtimeMutation":{"const":false},"debugMutationCommands":{"const":false},"noFakeRefs":{"const":true},"http":{"const":false},"webSocket":{"const":false},"mcp":{"const":false}}}}})json"
		});
	RegisterSchema({
		"game.devtools.command_result_boundary",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Schema-only command/result boundary descriptor for declared Game DevTools Protocol methods. It documents envelopes, error codes, ResultBus metrics, artifact refs, and safety without adding transport or command execution.",
		R"json({"type":"object","required":["schema","version","domain","method","access","requestEnvelope","resultEnvelope","compatibleRequest","compatibleResult","stableErrorCodes","resultBusMetrics","artifactRefRules","failureShape","safety"],"properties":{"schema":{"const":"game.devtools.command_result_boundary"},"version":{"type":"string"},"domain":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics"]},"method":{"type":"string"},"access":{"enum":["ReadOnly","CaptureOnly"]},"implementationState":{"enum":["runtime_available","adapter_proof_ready","planned_read_only"]},"requestEnvelope":{"const":"game.devtools.command.request"},"resultEnvelope":{"const":"game.devtools.command.result"},"compatibleRequest":{"const":"ai.runtime.command.request"},"compatibleResult":{"const":"ai.runtime.command.result"},"correlationIdRequired":{"const":true},"requestIdRequiredForArtifacts":{"const":true},"artifactRefRules":{"type":"object","required":["projectRelativePathOnly","allowedRoot","sha256RequiredWhenArtifactExists","noImplicitLatest","canonicalReplacement","sourceMutation","runtimeMutation"],"properties":{"projectRelativePathOnly":{"const":true},"allowedRoot":{"const":"Res/AiBridge/Pipeline"},"sha256RequiredWhenArtifactExists":{"const":true},"noImplicitLatest":{"const":true},"canonicalReplacement":{"const":false},"sourceMutation":{"const":false},"runtimeMutation":{"const":false}}},"stableErrorCodes":{"type":"array","items":{"type":"string"}},"resultBusMetrics":{"type":"array","items":{"type":"string"}},"failureShape":{"type":"object"},"safety":{"type":"object","required":["schemaOnly","readOnly","defaultSafe","sourceBundleMutation","runtimeMutation","canonicalRoiReplacement","debugMutationCommands","boundedScans","noImplicitLatest","transport"],"properties":{"schemaOnly":{"const":true},"readOnly":{"const":true},"defaultSafe":{"const":true},"sourceBundleMutation":{"const":false},"runtimeMutation":{"const":false},"canonicalRoiReplacement":{"const":false},"debugMutationCommands":{"const":false},"boundedScans":{"const":true},"noImplicitLatest":{"const":true},"transport":{"type":"object","required":["http","webSocket","mcp"],"properties":{"http":{"const":false},"webSocket":{"const":false},"mcp":{"const":false}}}}}}})json"
		});
	RegisterSchema({
		"game.devtools.stable_error_code",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Stable Game DevTools Protocol error code descriptor. Codes are schema metadata only and do not add execution paths.",
		R"json({"type":"object","required":["code","status","stable","message"],"properties":{"code":{"enum":["ok","protocol_invalid_domain","protocol_invalid_method","protocol_access_denied","protocol_params_invalid","protocol_artifact_path_invalid","protocol_artifact_hash_missing","protocol_artifact_hash_mismatch","protocol_implicit_latest_forbidden","protocol_unbounded_scan_forbidden","protocol_mutation_forbidden","protocol_transport_forbidden","protocol_not_implemented","protocol_runtime_unavailable","protocol_internal_error"]},"status":{"enum":["Ok","Rejected","Failed"]},"stable":{"const":true},"message":{"type":"string"}}})json"
		});
	RegisterSchema({
		"game.devtools.resultbus_metrics_map",
		"Runtime",
		"0.1.0",
		"ReadOnly",
		"Per-domain ResultBus metric names expected by Game DevTools command/result boundaries.",
		R"json({"type":"object","required":["domain","metrics","sourceBundleMutation","runtimeMutation"],"properties":{"domain":{"enum":["Runtime","World","ECS","Gameplay","Animation","Physics","Render","VFX","Trace","Data","Diagnostics"]},"metrics":{"type":"array","items":{"type":"string"}},"sourceBundleMutation":{"const":false},"runtimeMutation":{"const":false},"canonicalRoiReplacement":{"const":false},"noFakeRefs":{"const":true}}})json"
		});
	const char* runtimeCommands[] = { "Runtime.getSession", "Runtime.getCapabilities", "Runtime.getSchemas" };
	const char* runtimeEvents[] = { "Runtime.sessionStarted", "Runtime.artifactWritten" };
	registerGameDevToolsDomainDescriptor("Runtime", runtimeCommands, std::size(runtimeCommands), runtimeEvents, std::size(runtimeEvents), "read-only metadata", "runtime_available");
	const char* runtimeMetrics[] = { "sessionIdAvailable", "capabilityCount", "schemaCount", "sourceBundleMutation", "runtimeMutation" };
	registerGameDevToolsCommandResultBoundary("Runtime", "Runtime.getSession", "ReadOnly", "runtime_available", runtimeMetrics, std::size(runtimeMetrics));
	registerGameDevToolsCommandResultBoundary("Runtime", "Runtime.getCapabilities", "ReadOnly", "runtime_available", runtimeMetrics, std::size(runtimeMetrics));
	registerGameDevToolsCommandResultBoundary("Runtime", "Runtime.getSchemas", "ReadOnly", "runtime_available", runtimeMetrics, std::size(runtimeMetrics));
	const char* worldCommands[] = { "World.getSnapshot" };
	const char* worldEvents[] = { "World.snapshotPublished" };
	registerGameDevToolsDomainDescriptor("World", worldCommands, std::size(worldCommands), worldEvents, std::size(worldEvents), "bounded snapshot, no entity mutation", "runtime_available");
	const char* worldMetrics[] = { "snapshotAvailable", "frameId", "entityCount", "renderableCount", "boundedSnapshot" };
	registerGameDevToolsCommandResultBoundary("World", "World.getSnapshot", "ReadOnly", "runtime_available", worldMetrics, std::size(worldMetrics));
	const char* ecsCommands[] = { "ECS.queryEntities" };
	const char* ecsEvents[] = { "ECS.snapshotIndexed" };
	registerGameDevToolsDomainDescriptor("ECS", ecsCommands, std::size(ecsCommands), ecsEvents, std::size(ecsEvents), "planned bounded entity query, no mutable ECS storage exposure", "planned_read_only");
	const char* ecsMetrics[] = { "entityQueryAvailable", "boundedEntityCount", "componentSummaryAvailable", "ecsMutation" };
	registerGameDevToolsCommandResultBoundary("ECS", "ECS.queryEntities", "ReadOnly", "planned_read_only", ecsMetrics, std::size(ecsMetrics));
	const char* traceCommands[] = { "Trace.getRecentEvents" };
	const char* traceEvents[] = { "Trace.event" };
	registerGameDevToolsDomainDescriptor("Trace", traceCommands, std::size(traceCommands), traceEvents, std::size(traceEvents), "bounded tail, no unbounded scans", "runtime_available");
	const char* traceMetrics[] = { "eventCount", "maxEventCount", "boundedTail", "noUnboundedScan" };
	registerGameDevToolsCommandResultBoundary("Trace", "Trace.getRecentEvents", "ReadOnly", "runtime_available", traceMetrics, std::size(traceMetrics));
	const char* renderCommands[] = { "Render.getFeatureSummary", "Render.diagnoseRoiAttribution", "Render.diagnoseRoiLightingColor", "Render.diagnoseRoiOcclusionDepthObjectId" };
	const char* renderEvents[] = { "Render.featureSummaryWritten", "Render.roiAttributionDiagnosisWritten", "Render.lightingColorDiagnosisWritten", "Render.occlusionDepthObjectIdProbeWritten" };
	registerGameDevToolsDomainDescriptor("Render", renderCommands, std::size(renderCommands), renderEvents, std::size(renderEvents), "default-off/request-driven/capped GPU readback only after gate", "runtime_available");
	const char* renderMetrics[] = { "featureSummaryAvailable", "p3FeatureArtifactValidated", "p3FeatureGpuExecutionPerformed", "noFakeFeatureRefs" };
	registerGameDevToolsCommandResultBoundary("Render", "Render.getFeatureSummary", "CaptureOnly", "runtime_available", renderMetrics, std::size(renderMetrics));
	const char* renderRoiMetrics[] = { "roiAttributionAccepted", "roiPayloadValidated", "objectIdHistogramAvailable", "materialIdHistogramAvailable", "roiReadbackPerformed", "noFakeFeatureRefs" };
	registerGameDevToolsCommandResultBoundary("Render", "Render.diagnoseRoiAttribution", "CaptureOnly", "runtime_available_skeleton", renderRoiMetrics, std::size(renderRoiMetrics));
	const char* renderLightingColorMetrics[] = { "lightingColorDiagnosisAccepted", "roiPayloadValidated", "finalColorLuminanceStatsAvailable", "depthStatsAvailable", "normalStatsAvailable", "materialContextAvailable", "lightingColorRootCauseSupported", "noFakeFeatureRefs" };
	registerGameDevToolsCommandResultBoundary("Render", "Render.diagnoseRoiLightingColor", "CaptureOnly", "runtime_available_skeleton", renderLightingColorMetrics, std::size(renderLightingColorMetrics));
	const char* renderOcclusionMetrics[] = { "occlusionProbeAccepted", "roiPayloadValidated", "roiSourceAccepted", "depthStatsAvailable", "objectIdHistogramAvailable", "materialIdHistogramAvailable", "targetVsSceneDepthComparisonAvailable", "trueOcclusionSupported", "noFakeFeatureRefs" };
	registerGameDevToolsCommandResultBoundary("Render", "Render.diagnoseRoiOcclusionDepthObjectId", "CaptureOnly", "runtime_available_skeleton", renderOcclusionMetrics, std::size(renderOcclusionMetrics));
	const char* vfxCommands[] = { "VFX.getContext", "VFX.validateDraftPatch" };
	const char* vfxEvents[] = { "VFX.contextWritten" };
	registerGameDevToolsDomainDescriptor("VFX", vfxCommands, std::size(vfxCommands), vfxEvents, std::size(vfxEvents), "draft-only writes behind validation, no original asset overwrite", "runtime_available");
	const char* vfxMetrics[] = { "contextAvailable", "emitterCount", "sidecarRoiSupplementalAvailable", "draftValidationAvailable", "originalAssetOverwrite" };
	registerGameDevToolsCommandResultBoundary("VFX", "VFX.getContext", "ReadOnly", "runtime_available", vfxMetrics, std::size(vfxMetrics));
	registerGameDevToolsCommandResultBoundary("VFX", "VFX.validateDraftPatch", "ReadOnly", "runtime_available", vfxMetrics, std::size(vfxMetrics));
	const char* gameplayCommands[] = { "Gameplay.getPlayerState", "Gameplay.getActionState" };
	const char* gameplayEvents[] = { "Gameplay.actionChanged" };
	registerGameDevToolsDomainDescriptor("Gameplay", gameplayCommands, std::size(gameplayCommands), gameplayEvents, std::size(gameplayEvents), "planned read-only gameplay state, no command execution or gameplay mutation", "planned_read_only");
	const char* gameplayMetrics[] = { "playerStateAvailable", "actionStateAvailable", "actionPhaseAvailable", "gameplayMutation" };
	registerGameDevToolsCommandResultBoundary("Gameplay", "Gameplay.getPlayerState", "ReadOnly", "planned_read_only", gameplayMetrics, std::size(gameplayMetrics));
	registerGameDevToolsCommandResultBoundary("Gameplay", "Gameplay.getActionState", "ReadOnly", "planned_read_only", gameplayMetrics, std::size(gameplayMetrics));
	const char* combatCommands[] = { "Combat.getActionChain" };
	const char* combatEvents[] = { "Combat.actionChanged" };
	registerGameDevToolsDomainDescriptor("Combat", combatCommands, std::size(combatCommands), combatEvents, std::size(combatEvents), "read-only proof from existing snapshots/events", "adapter_proof_ready");
	const char* combatMetrics[] = { "actionChainAvailable", "transitionCount", "hitReactDurationFrames", "readOnlyAdapter" };
	registerGameDevToolsCommandResultBoundary("Combat", "Combat.getActionChain", "ReadOnly", "adapter_proof_ready", combatMetrics, std::size(combatMetrics));
	const char* physicsCommands[] = { "Physics.getBodySummary" };
	const char* physicsEvents[] = { "Physics.contactSummary" };
	registerGameDevToolsDomainDescriptor("Physics", physicsCommands, std::size(physicsCommands), physicsEvents, std::size(physicsEvents), "read-only proof from existing snapshots/events", "adapter_proof_ready");
	const char* physicsMetrics[] = { "bodySummaryAvailable", "rigidBodyCount", "colliderCount", "groundedRatio", "readOnlyAdapter" };
	registerGameDevToolsCommandResultBoundary("Physics", "Physics.getBodySummary", "ReadOnly", "adapter_proof_ready", physicsMetrics, std::size(physicsMetrics));
	const char* animationCommands[] = { "Animation.getPoseSummary" };
	const char* animationEvents[] = { "Animation.stateChanged" };
	registerGameDevToolsDomainDescriptor("Animation", animationCommands, std::size(animationCommands), animationEvents, std::size(animationEvents), "planned read-only domain, no pose mutation", "planned_read_only");
	const char* animationMetrics[] = { "poseSummaryAvailable", "stateNameAvailable", "plannedReadOnly", "poseMutation" };
	registerGameDevToolsCommandResultBoundary("Animation", "Animation.getPoseSummary", "ReadOnly", "planned_read_only", animationMetrics, std::size(animationMetrics));
	const char* dataCommands[] = { "Data.getArtifactCatalog", "Data.getChanges", "Data.getTextEvidence" };
	const char* dataEvents[] = { "Data.artifactIndexed" };
	registerGameDevToolsDomainDescriptor("Data", dataCommands, std::size(dataCommands), dataEvents, std::size(dataEvents), "planned bounded hash-pinned artifact catalog, no implicit latest", "planned_read_only");
	const char* dataMetrics[] = { "artifactCatalogAvailable", "artifactRefCount", "hashPinnedArtifactCount", "implicitLatestRejected" };
	registerGameDevToolsCommandResultBoundary("Data", "Data.getArtifactCatalog", "ReadOnly", "planned_read_only", dataMetrics, std::size(dataMetrics));
	const char* dataChangeMetrics[] = { "dataChangeQueryAvailable", "eventCount", "completeEngineCoverage", "runtimeMutation" };
	registerGameDevToolsCommandResultBoundary("Data", "Data.getChanges", "ReadOnly", "runtime_available", dataChangeMetrics, std::size(dataChangeMetrics));
	const char* textEvidenceMetrics[] = { "textEvidenceAvailable", "runtimeMutation" };
	registerGameDevToolsCommandResultBoundary("Data", "Data.getTextEvidence", "ReadOnly", "runtime_available", textEvidenceMetrics, std::size(textEvidenceMetrics));
	const char* diagnosticsCommands[] = { "Diagnostics.getRecentEvents", "Diagnostics.getHealth" };
	const char* diagnosticsEvents[] = { "Diagnostics.warning" };
	registerGameDevToolsDomainDescriptor("Diagnostics", diagnosticsCommands, std::size(diagnosticsCommands), diagnosticsEvents, std::size(diagnosticsEvents), "bounded diagnostics only", "runtime_available");
	const char* diagnosticsMetrics[] = { "healthAvailable", "warningCount", "recentEventCount", "boundedDiagnostics" };
	registerGameDevToolsCommandResultBoundary("Diagnostics", "Diagnostics.getRecentEvents", "ReadOnly", "runtime_available", diagnosticsMetrics, std::size(diagnosticsMetrics));
	registerGameDevToolsCommandResultBoundary("Diagnostics", "Diagnostics.getHealth", "ReadOnly", "runtime_available", diagnosticsMetrics, std::size(diagnosticsMetrics));
	RegisterSchema({
		"ai.runtime.p3_minimal_feature_request",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Default-off request contract for the no-GPU P3 feature request/result skeleton.",
		"{\"type\":\"object\",\"required\":[\"requestId\",\"domain\",\"taskProfile\",\"featureIds\",\"devMode\",\"explicitRequest\"],\"properties\":{\"requestId\":{\"type\":\"string\"},\"domain\":{\"enum\":[\"VFX\",\"Render\",\"Diagnostics\"]},\"taskProfile\":{\"type\":\"string\"},\"featureIds\":{\"type\":\"array\",\"items\":{\"enum\":[\"luminance_histogram_lowres\",\"roi_bounds_lowres_preview\"]}},\"devMode\":{\"const\":true},\"explicitRequest\":{\"const\":true},\"requestedWidth\":{\"type\":\"integer\",\"default\":320,\"maximum\":960},\"requestedHeight\":{\"type\":\"integer\",\"default\":180,\"maximum\":540},\"runtimeGpuExecutionRequested\":{\"const\":false},\"cpuMapRequested\":{\"const\":false},\"wicWriteRequested\":{\"const\":false}}}"
		});
	RegisterSchema({
		"ai.runtime.p3_minimal_feature_result",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Result contract for the first no-GPU/default-off P3 feature extraction skeleton.",
		"{\"type\":\"object\",\"required\":[\"accepted\",\"status\",\"featureSummaryAvailable\",\"metrics\",\"safety\"],\"properties\":{\"accepted\":{\"type\":\"boolean\"},\"status\":{\"enum\":[\"Rejected\",\"NoGpuSkeletonPrepared\",\"BlockedForRuntimeExecutionGate\"]},\"errorCode\":{\"type\":\"string\"},\"featureSummaryAvailable\":{\"type\":\"boolean\"},\"featureSummary\":{\"type\":[\"object\",\"null\"]},\"visualFeatureRefs\":{\"type\":\"array\"},\"metrics\":{\"type\":\"object\",\"required\":[\"p3FeatureExtractionRequested\",\"p3FeatureExtractionAccepted\",\"p3FeatureSkeletonPrepared\",\"p3FeatureGpuExecutionPerformed\",\"p3FeatureReadbackPerformed\",\"p3FeatureCpuMapPerformed\",\"p3FeatureArtifactValidated\"]},\"safety\":{\"type\":\"object\",\"required\":[\"defaultOff\",\"requestDriven\",\"devOnly\",\"gpuWorkSubmitted\",\"copyTextureRegionExecuted\",\"cpuMapPerformed\",\"wicWriterCalled\",\"sourceBundleMutation\",\"runtimeMutation\"]}}}"
		});
	RegisterSchema({
		"ai.runtime.p3_runtime_feature_request",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Explicit request contract for the first P3 minimal runtime execution skeleton sidecar feature JSON.",
		"{\"type\":\"object\",\"required\":[\"requestId\",\"domain\",\"taskProfile\",\"featureIds\",\"devMode\",\"explicitRequest\",\"runtimeGpuExecutionRequested\",\"allowReadback\",\"allowCpuMapAfterFence\",\"outputKind\"],\"properties\":{\"requestId\":{\"type\":\"string\"},\"domain\":{\"enum\":[\"Render\"]},\"taskProfile\":{\"type\":\"string\"},\"featureIds\":{\"type\":\"array\",\"items\":{\"enum\":[\"luminance_histogram_lowres\",\"roi_bounds_lowres_preview\"]}},\"sourceStage\":{\"enum\":[\"PostProcessBeforeDebugUiCappedCrop\",\"PostDebugUiBackbufferCappedCrop\"]},\"requestedWidth\":{\"type\":\"integer\",\"default\":320,\"maximum\":960},\"requestedHeight\":{\"type\":\"integer\",\"default\":180,\"maximum\":540},\"devMode\":{\"const\":true},\"explicitRequest\":{\"const\":true},\"runtimeGpuExecutionRequested\":{\"const\":true},\"allowReadback\":{\"const\":true},\"allowCpuMapAfterFence\":{\"const\":true},\"allowWicWriterExecution\":{\"const\":false},\"cpuMapRequested\":{\"const\":false},\"wicWriteRequested\":{\"const\":false},\"outputKind\":{\"const\":\"sidecar_feature_json\"}}}"
		});
	RegisterSchema({
		"ai.runtime.p3_runtime_feature_result",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Result contract for the first P3 minimal runtime execution skeleton sidecar feature JSON.",
		"{\"type\":\"object\",\"required\":[\"accepted\",\"status\",\"featureSummaryAvailable\",\"visualFeatureRefs\",\"metrics\",\"safety\"],\"properties\":{\"accepted\":{\"type\":\"boolean\"},\"status\":{\"enum\":[\"Rejected\",\"NoGpuSkeletonPrepared\",\"FeatureSummaryJsonWritten\",\"Failed\"]},\"errorCode\":{\"type\":\"string\"},\"featureSummaryAvailable\":{\"type\":\"boolean\"},\"featureSummary\":{\"type\":[\"object\",\"null\"]},\"visualFeatureRefs\":{\"type\":\"array\"},\"metrics\":{\"type\":\"object\",\"required\":[\"p3FeatureExtractionRequested\",\"p3FeatureExtractionAccepted\",\"p3FeatureSkeletonPrepared\",\"p3FeatureRuntimeExecutionSkeletonPrepared\",\"p3FeatureGpuExecutionPerformed\",\"p3FeatureReadbackPerformed\",\"p3FeatureCpuMapPerformed\",\"p3FeatureArtifactValidated\",\"p3FeatureResolutionWidth\",\"p3FeatureResolutionHeight\",\"p3FeatureReadbackBytes\",\"p3FeatureFenceCompletedBeforeMap\"]},\"safety\":{\"type\":\"object\",\"required\":[\"defaultOff\",\"requestDriven\",\"devOnly\",\"gpuWorkSubmitted\",\"copyTextureRegionExecuted\",\"gpuReadbackPerformed\",\"cpuMapPerformed\",\"wicWriterCalled\",\"sourceBundleMutation\",\"canonicalRoiReplacement\",\"runtimeMutation\",\"cleanRebuild\"]}}}"
		});
	RegisterSchema({
		"ai.runtime.p8r_plus_roi_attribution_request",
		"Render",
		"0.1.0",
		"CaptureOnly",
		"Explicit full-client ROI diagnosis request. First skeleton validates payload and writes a blocked sidecar until ObjectId/MaterialId ROI readback histograms are implemented.",
		R"json({"type":"object","required":["requestId","domain","roi","coordinateSpace","devMode","explicitRequest","allowReadback","allowCpuMapAfterFence","outputKind"],"properties":{"requestId":{"type":"string"},"correlationId":{"type":"string"},"domain":{"const":"Render"},"tool":{"const":"diagnoseRoiAttribution"},"roi":{"type":"object","required":["x","y","width","height"],"properties":{"x":{"type":"integer","minimum":0},"y":{"type":"integer","minimum":0},"width":{"type":"integer","minimum":1,"maximum":960},"height":{"type":"integer","minimum":1,"maximum":540}}},"coordinateSpace":{"const":"full_client_physical_pixels"},"devMode":{"const":true},"explicitRequest":{"const":true},"allowReadback":{"const":true},"allowCpuMapAfterFence":{"const":true},"allowWicWriterExecution":{"const":false},"cpuMapRequested":{"const":false},"wicWriteRequested":{"const":false},"outputKind":{"const":"sidecar_roi_diagnosis_json"}}})json"
		});
	RegisterSchema({
		"ai.runtime.p8r_plus_roi_attribution_result",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Sidecar ROI diagnosis result. Skeleton status is BlockedForRuntimeReadback and must not claim object/material support without ID histograms.",
		R"json({"type":"object","required":["accepted","status","roiDiagnosisAvailable","evidenceRefs","missingEvidence","metrics","safety"],"properties":{"accepted":{"type":"boolean"},"status":{"enum":["Rejected","BlockedForRuntimeReadback","RoiDiagnosisJsonWritten","Failed"]},"errorCode":{"type":"string"},"roiDiagnosisAvailable":{"type":"boolean"},"evidenceRefs":{"type":"array"},"roiDiagnosis":{"type":["object","null"]},"missingEvidence":{"type":"array","items":{"enum":["valid_roi_payload","object_id_roi_histogram","material_id_roi_histogram","prepost_final_luminance_delta","depth_roi_stats","normal_roi_stats","fresh_frame_consistency_check"]}},"metrics":{"type":"object","required":["roiAttributionRequested","roiAttributionAccepted","roiPayloadValidated","objectIdHistogramAvailable","materialIdHistogramAvailable","roiReadbackPerformed","fenceCompletedBeforeCpuMap","artifactValidated"]},"safety":{"type":"object","required":["defaultOff","requestDriven","devOnly","sourceBundleMutation","canonicalRoiReplacement","runtimeMutation","debugMutationCommands","noFakeRefs"]}}})json"
		});
	RegisterSchema({
		"ai.runtime.p8r_plus_lighting_color_diagnosis_request",
		"Render",
		"0.1.0",
		"CaptureOnly",
		"Explicit full-client ROI lighting/color diagnosis request. First skeleton validates payload and writes a blocked sidecar until final color/depth/normal/material ROI stats are implemented.",
		R"json({"type":"object","required":["requestId","domain","roi","coordinateSpace","devMode","explicitRequest","allowReadback","allowCpuMapAfterFence","outputKind"],"properties":{"requestId":{"type":"string"},"correlationId":{"type":"string"},"domain":{"const":"Render"},"tool":{"const":"diagnoseRoiLightingColor"},"question":{"type":"string"},"roi":{"type":"object","required":["x","y","width","height"],"properties":{"x":{"type":"integer","minimum":0},"y":{"type":"integer","minimum":0},"width":{"type":"integer","minimum":1,"maximum":960},"height":{"type":"integer","minimum":1,"maximum":540}}},"coordinateSpace":{"const":"full_client_physical_pixels"},"devMode":{"const":true},"explicitRequest":{"const":true},"allowReadback":{"const":true},"allowCpuMapAfterFence":{"const":true},"allowWicWriterExecution":{"const":false},"cpuMapRequested":{"const":false},"wicWriteRequested":{"const":false},"outputKind":{"const":"sidecar_lighting_color_diagnosis_json"}}})json"
		});
	RegisterSchema({
		"ai.runtime.p8r_plus_lighting_color_diagnosis_result",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Sidecar lighting/color diagnosis result. Skeleton status is BlockedForRuntimeLightingColorStats and must not claim root-cause support without channel-specific runtime stats.",
		R"json({"type":"object","required":["accepted","status","lightingColorDiagnosisAvailable","evidenceRefs","missingEvidence","metrics","safety"],"properties":{"accepted":{"type":"boolean"},"status":{"enum":["Rejected","BlockedForRuntimeLightingColorStats","LightingColorDiagnosisSkeletonWritten","LightingColorChannelStatsJsonWritten","Failed"]},"errorCode":{"type":"string"},"lightingColorDiagnosisAvailable":{"type":"boolean"},"evidenceRefs":{"type":"array"},"lightingColorDiagnosis":{"type":["object","null"]},"missingEvidence":{"type":"array","items":{"enum":["valid_roi_payload","final_color_luminance_stats","prepost_final_luminance_delta","depth_roi_stats","normal_roi_stats","material_semantic_context","object_mask_only_roi_stats","fresh_frame_consistency_check"]}},"metrics":{"type":"object","required":["lightingColorDiagnosisRequested","lightingColorDiagnosisAccepted","roiPayloadValidated","finalColorLuminanceStatsAvailable","depthStatsAvailable","normalStatsAvailable","materialContextAvailable","lightingColorRootCauseSupported","artifactValidated"]},"safety":{"type":"object","required":["defaultOff","requestDriven","devOnly","sourceBundleMutation","canonicalRoiReplacement","runtimeMutation","debugMutationCommands","noFakeRefs","fixAttempt"]}}})json"
		});
	RegisterSchema({
		"ai.runtime.p9i_occlusion_depth_objectid_probe_request",
		"Render",
		"0.1.0",
		"CaptureOnly",
		"Explicit P9I runtime screenBox true-occlusion probe request. Skeleton validates ROI source and writes a blocked sidecar until depth/ObjectId/MaterialId evidence is implemented.",
		R"json({"type":"object","required":["requestId","domain","tool","roi","devMode","explicitRequest","outputKind"],"properties":{"requestId":{"type":"string"},"correlationId":{"type":"string"},"domain":{"const":"Render"},"tool":{"const":"diagnoseRoiOcclusionDepthObjectId"},"taskProfile":{"const":"p9i_true_occlusion_probe_skeleton"},"roi":{"type":"object","required":["source","coordinateSpace","requireExactScreenBoxPrecision"],"properties":{"source":{"const":"p9i_latest_runtime_screenBox"},"coordinateSpace":{"const":"full_client_physical_pixels"},"requireExactScreenBoxPrecision":{"const":true}}},"requestedEvidence":{"type":"array","items":{"enum":["final_color_roi_stats","depth_roi_stats","object_id_roi_histogram","material_id_roi_histogram","target_vs_scene_depth_comparison","full_client_capture_ref"]}},"devMode":{"const":true},"explicitRequest":{"const":true},"allowWicWriterExecution":{"const":false},"cpuMapRequested":{"const":false},"wicWriteRequested":{"const":false},"outputKind":{"const":"sidecar_occlusion_probe_json"}}})json"
		});
	RegisterSchema({
		"ai.runtime.p9i_occlusion_depth_objectid_probe_result",
		"Render",
		"0.1.0",
		"ReadOnly",
		"Sidecar true-occlusion probe result. Skeleton status is BlockedForRuntimeDepthObjectIdProbe and must not claim true occlusion without depth/object/material evidence.",
		R"json({"type":"object","required":["accepted","status","occlusionProbeAvailable","evidenceRefs","missingEvidence","metrics","safety"],"properties":{"accepted":{"type":"boolean"},"status":{"enum":["Rejected","BlockedForRuntimeDepthObjectIdProbe","OcclusionDepthObjectIdProbeSkeletonWritten","OcclusionDepthObjectIdProbeJsonWritten","Failed"]},"errorCode":{"type":"string"},"occlusionProbeAvailable":{"type":"boolean"},"evidenceRefs":{"type":"array"},"occlusionProbe":{"type":["object","null"]},"missingEvidence":{"type":"array","items":{"enum":["valid_roi_payload","screen_box_runtime_binding","depth_roi_stats","object_id_roi_histogram","material_id_roi_histogram","target_vs_scene_depth_comparison","full_client_capture_ref"]}},"metrics":{"type":"object","required":["occlusionProbeRequested","occlusionProbeAccepted","roiPayloadValidated","roiSourceAccepted","depthStatsAvailable","objectIdHistogramAvailable","materialIdHistogramAvailable","targetVsSceneDepthComparisonAvailable","trueOcclusionSupported","artifactValidated"]},"safety":{"type":"object","required":["defaultOff","requestDriven","devOnly","sourceBundleMutation","canonicalRoiReplacement","runtimeMutation","debugMutationCommands","noFakeRefs"]}}})json"
		});
	RegisterSchema({
		"ai.vfx.parameter",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"VFX parameter descriptor for AI-readable tuning context. P0 records the shape only; P1 will populate it from .dxvfx assets.",
		"{\"type\":\"object\",\"required\":[\"name\",\"path\",\"type\",\"range\",\"default\",\"unit\",\"visualEffect\",\"risk\",\"related\"],\"properties\":{\"name\":{\"type\":\"string\"},\"path\":{\"type\":\"string\"},\"type\":{\"enum\":[\"float\",\"int\",\"bool\",\"color\",\"vec2\",\"vec3\",\"enum\",\"curve\",\"texture\",\"path\"]},\"range\":{\"type\":\"object\",\"properties\":{\"min\":{\"type\":\"number\"},\"max\":{\"type\":\"number\"},\"enumValues\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}},\"default\":{},\"unit\":{\"type\":\"string\"},\"visualEffect\":{\"type\":\"string\"},\"risk\":{\"enum\":[\"low\",\"medium\",\"high\"]},\"related\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}}"
		});
	RegisterSchema({
		"ai.vfx.context",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"CPU-only VFX context shape derived from .dxvfx VfxSystemDesc/VfxEmitterDesc data. P0 can export this context through the read-only VFX.getContext bundle writer.",
		"{\"type\":\"object\",\"required\":[\"sourcePath\",\"system\",\"emitters\",\"parameters\",\"importReport\",\"runtimeSummary\",\"limitations\"],\"properties\":{\"sourcePath\":{\"type\":\"string\"},\"system\":{\"type\":\"object\",\"required\":[\"name\",\"duration\",\"emitterCount\"],\"properties\":{\"name\":{\"type\":\"string\"},\"duration\":{\"type\":\"number\"},\"emitterCount\":{\"type\":\"integer\"}}},\"emitters\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"index\",\"name\",\"shape\",\"blendMode\",\"facingMode\",\"sortMode\",\"spawn\",\"motion\",\"size\",\"material\",\"modules\",\"curves\"],\"properties\":{\"index\":{\"type\":\"integer\"},\"name\":{\"type\":\"string\"},\"shape\":{\"type\":\"string\"},\"blendMode\":{\"type\":\"string\"},\"facingMode\":{\"type\":\"string\"},\"sortMode\":{\"type\":\"string\"},\"spawn\":{\"type\":\"object\"},\"motion\":{\"type\":\"object\"},\"size\":{\"type\":\"object\"},\"placement\":{\"type\":\"object\"},\"material\":{\"type\":\"object\"},\"modules\":{\"type\":\"object\"},\"curves\":{\"type\":\"object\"}}}},\"parameters\":{\"type\":\"array\",\"items\":{\"$ref\":\"ai.vfx.parameter\"}},\"importReport\":{\"type\":\"object\"},\"runtimeSummary\":{\"type\":\"object\"},\"limitations\":{\"type\":\"array\",\"items\":{\"type\":\"string\"}}}}"
		});
	RegisterSchema({
		"ai.vfx.context_bundle",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"CPU-only VFX context bundle artifact descriptor for manifest/context/result file export.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"sessionId\",\"requestId\",\"domain\",\"tool\",\"sourcePath\",\"access\",\"artifactKind\",\"files\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.context_bundle\"},\"version\":{\"type\":\"string\"},\"sessionId\":{\"type\":\"integer\"},\"requestId\":{\"type\":\"integer\"},\"createdAtFrame\":{\"type\":\"integer\"},\"domain\":{\"const\":\"VFX\"},\"tool\":{\"const\":\"getContext\"},\"sourcePath\":{\"type\":\"string\"},\"access\":{\"const\":\"ReadOnly\"},\"artifactKind\":{\"const\":\"cpu_only_vfx_context\"},\"artifactPath\":{\"type\":\"string\"},\"files\":{\"type\":\"object\",\"required\":[\"manifest\",\"context\",\"result\"],\"properties\":{\"manifest\":{\"type\":\"string\"},\"context\":{\"type\":\"string\"},\"result\":{\"type\":\"string\"}}},\"metrics\":{\"type\":\"object\",\"properties\":{\"contextBuilt\":{\"type\":\"boolean\"},\"emitterCount\":{\"type\":\"integer\"},\"parameterCount\":{\"type\":\"integer\"},\"warningCount\":{\"type\":\"integer\"},\"errorCount\":{\"type\":\"integer\"}}},\"limits\":{\"type\":\"object\",\"required\":[\"directoryScan\",\"assetWrite\",\"draftWrite\",\"gpuReadback\",\"finalColor\",\"replayCompare\"],\"properties\":{\"directoryScan\":{\"const\":false},\"assetWrite\":{\"const\":false},\"draftWrite\":{\"const\":false},\"gpuReadback\":{\"const\":false},\"finalColor\":{\"const\":false},\"replayCompare\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.context_bundle.validation_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 validation result for a CPU-only VFX.getContext bundle artifact. It validates manifest/context/result consistency before patch validation, dry-run, or future draft writer work.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"bundlePath\",\"checks\",\"nextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.context_bundle.validation_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ok\",\"Rejected\",\"Blocked\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 values include vfx_context_bundle_not_found and vfx_context_bundle_invalid.\"},\"bundlePath\":{\"type\":\"string\"},\"manifestPath\":{\"type\":\"string\"},\"contextPath\":{\"type\":\"string\"},\"resultPath\":{\"type\":\"string\"},\"sourcePath\":{\"type\":\"string\"},\"emitterCount\":{\"type\":\"integer\"},\"parameterCount\":{\"type\":\"integer\"},\"checks\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"name\",\"ok\",\"message\"],\"properties\":{\"name\":{\"type\":\"string\"},\"ok\":{\"type\":\"boolean\"},\"message\":{\"type\":\"string\"}}}},\"nextStep\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.patch.draft",
		"VFX",
		"0.1.0",
		"DraftAuthoring",
		"Path-based VFX patch proposal that may only save draft artifacts after validation and human approval.",
		"{\"type\":\"object\",\"required\":[\"target\",\"patch\",\"reason\",\"expectedVisualChange\",\"requiresHumanApproval\"],\"properties\":{\"target\":{\"type\":\"string\"},\"patch\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"path\",\"op\",\"value\"],\"properties\":{\"path\":{\"type\":\"string\"},\"op\":{\"enum\":[\"set\",\"add\",\"multiply\",\"clamp\"]},\"value\":{}}}},\"reason\":{\"type\":\"string\"},\"expectedVisualChange\":{\"type\":\"string\"},\"requiresHumanApproval\":{\"const\":true},\"saveMode\":{\"enum\":[\"draftOnly\"]}}}"
		});
	RegisterSchema({
		"ai.vfx.patch.validation_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 validation result for path-based VFX patch proposals. It validates context paths, authoring ranges, draft-only intent, and human approval before any future draft save path.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"target\",\"validatedPatchCount\",\"rejectedPatchCount\",\"patches\",\"requiresHumanApproval\",\"saveMode\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.patch.validation_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ok\",\"Rejected\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 values include unknown_vfx_parameter_path, invalid_vfx_emitter_index, invalid_vfx_patch_op, invalid_vfx_patch_value, vfx_patch_range_violation, and vfx_patch_requires_draft_only.\"},\"target\":{\"type\":\"string\"},\"sourcePath\":{\"type\":\"string\"},\"validatedPatchCount\":{\"type\":\"integer\"},\"rejectedPatchCount\":{\"type\":\"integer\"},\"errors\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"errorCode\":{\"type\":\"string\"},\"message\":{\"type\":\"string\"}}}},\"patches\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"path\",\"op\",\"status\"],\"properties\":{\"path\":{\"type\":\"string\"},\"op\":{\"enum\":[\"set\",\"add\",\"multiply\",\"clamp\"]},\"status\":{\"enum\":[\"Ok\",\"Rejected\"]},\"errorCode\":{\"type\":\"string\"},\"message\":{\"type\":\"string\"},\"value\":{},\"currentValue\":{\"type\":\"number\"},\"proposedValue\":{\"type\":\"number\"},\"range\":{\"type\":\"object\",\"required\":[\"min\",\"max\"],\"properties\":{\"min\":{\"type\":\"number\"},\"max\":{\"type\":\"number\"}}},\"risk\":{\"enum\":[\"low\",\"medium\",\"high\"]}}}},\"requiresHumanApproval\":{\"const\":true},\"saveMode\":{\"const\":\"draftOnly\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.patch.draft_save_gate_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 gate result that decides whether a validated VFX patch may enter a future draft-only save path. This gate does not write .dxvfx files.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"target\",\"draftPath\",\"validatedPatchCount\",\"rejectedPatchCount\",\"requiresHumanApproval\",\"allowedNextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.patch.draft_save_gate_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ready\",\"Rejected\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 values include vfx_draft_gate_validation_not_ok, vfx_draft_gate_no_valid_patch, vfx_draft_gate_requires_human_approval, vfx_draft_gate_requires_draft_only, vfx_draft_gate_limits_not_read_only, vfx_draft_gate_unsafe_target_path, vfx_draft_gate_unsafe_draft_path, and vfx_draft_gate_target_equals_draft.\"},\"target\":{\"type\":\"string\"},\"draftPath\":{\"type\":\"string\"},\"validatedPatchCount\":{\"type\":\"integer\"},\"rejectedPatchCount\":{\"type\":\"integer\"},\"errors\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"errorCode\":{\"type\":\"string\"},\"message\":{\"type\":\"string\"}}}},\"requiresHumanApproval\":{\"const\":true},\"allowedNextStep\":{\"enum\":[\"manual_or_future_runtime_draft_save\",\"fix_validation_result_or_draft_path\"]},\"sourceValidationResult\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.real_context_dry_run_ready_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 readiness result that decides whether a real VFX.getContext bundle and patch proposal are ready to enter the validation plus draft gate dry-run chain.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"contextPath\",\"patchPath\",\"runDryRunRequested\",\"dryRunAttempted\",\"checks\",\"nextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.real_context_dry_run_ready_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ready\",\"Blocked\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 value: ai_vfx_real_context_dry_run_not_ready.\"},\"contextPath\":{\"type\":\"string\"},\"patchPath\":{\"type\":\"string\"},\"contextSourcePath\":{\"type\":\"string\"},\"patchTarget\":{\"type\":\"string\"},\"emitterCount\":{\"type\":\"integer\"},\"parameterCount\":{\"type\":\"integer\"},\"runDryRunRequested\":{\"type\":\"boolean\"},\"dryRunAttempted\":{\"type\":\"boolean\"},\"dryRunExitCode\":{\"type\":[\"integer\",\"null\"]},\"contextValidationReport\":{\"type\":\"string\"},\"validationReport\":{\"type\":\"string\"},\"gateReport\":{\"type\":\"string\"},\"checks\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"name\",\"ok\",\"message\"],\"properties\":{\"name\":{\"type\":\"string\"},\"ok\":{\"type\":\"boolean\"},\"message\":{\"type\":\"string\"}}}},\"actions\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"status\":{\"type\":\"string\"},\"message\":{\"type\":\"string\"}}}},\"nextStep\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.p1_preflight_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 preflight summary that aggregates P0 self-test validation, VFX context bundle validation, readiness, and optional dry-run reports before any future draft writer work.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"runDryRunRequested\",\"pipelineDir\",\"patchPath\",\"childReports\",\"checks\",\"nextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.p1_preflight_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ready\",\"Blocked\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 value: ai_vfx_p1_preflight_not_ready.\"},\"runDryRunRequested\":{\"type\":\"boolean\"},\"skipP0SelfTest\":{\"type\":\"boolean\"},\"pipelineDir\":{\"type\":\"string\"},\"contextPath\":{\"type\":\"string\"},\"patchPath\":{\"type\":\"string\"},\"childReports\":{\"type\":\"object\",\"properties\":{\"p0SelfTest\":{\"type\":\"string\"},\"contextValidation\":{\"type\":\"string\"},\"readiness\":{\"type\":\"string\"},\"patchValidation\":{\"type\":\"string\"},\"draftGate\":{\"type\":\"string\"}}},\"checks\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"name\",\"ok\",\"message\"],\"properties\":{\"name\":{\"type\":\"string\"},\"ok\":{\"type\":\"boolean\"},\"message\":{\"type\":\"string\"}}}},\"nextStep\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\",\"externalIngress\",\"msbuild\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false},\"externalIngress\":{\"const\":false},\"msbuild\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.writer_entry_gate_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Read-only P1 gate result that decides whether the actual draft-only writer implementation may begin. This gate never writes draft assets.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"authorizesWriterImplementation\",\"authorizesDraftWrite\",\"preflightPath\",\"checks\",\"nextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.writer_entry_gate_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ready\",\"Blocked\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 value: ai_vfx_writer_entry_gate_not_ready.\"},\"authorizesWriterImplementation\":{\"type\":\"boolean\"},\"authorizesDraftWrite\":{\"const\":false},\"preflightPath\":{\"type\":\"string\"},\"contextPath\":{\"type\":\"string\"},\"target\":{\"type\":\"string\"},\"draftPath\":{\"type\":\"string\"},\"childReports\":{\"type\":\"object\",\"properties\":{\"contextValidation\":{\"type\":\"string\"},\"readiness\":{\"type\":\"string\"},\"patchValidation\":{\"type\":\"string\"},\"draftGate\":{\"type\":\"string\"}}},\"checks\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"name\",\"ok\",\"message\"],\"properties\":{\"name\":{\"type\":\"string\"},\"ok\":{\"type\":\"boolean\"},\"message\":{\"type\":\"string\"}}}},\"nextStep\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\",\"externalIngress\",\"msbuild\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false},\"externalIngress\":{\"const\":false},\"msbuild\":{\"const\":false}}}}}"
		});
	RegisterSchema({
		"ai.vfx.synthetic_minimal_demo_result",
		"VFX",
		"0.1.0",
		"ReadOnly",
		"Offline synthetic P1 minimal demo result for context bundle validation, patch validation, draft gate, and preflight wiring. It is a demo artifact only and never authorizes actual draft writes.",
		"{\"type\":\"object\",\"required\":[\"schema\",\"version\",\"status\",\"synthetic\",\"authorizesDraftWrite\",\"sourcePath\",\"patchPath\",\"syntheticBundlePath\",\"preflightReport\",\"childReports\",\"checks\",\"nextStep\",\"limits\"],\"properties\":{\"schema\":{\"const\":\"ai.vfx.synthetic_minimal_demo_result\"},\"version\":{\"type\":\"string\"},\"status\":{\"enum\":[\"Ready\",\"Blocked\"]},\"errorCode\":{\"type\":\"string\",\"description\":\"Known P1 value: ai_vfx_synthetic_minimal_demo_not_ready.\"},\"synthetic\":{\"const\":true},\"authorizesDraftWrite\":{\"const\":false},\"sourcePath\":{\"type\":\"string\"},\"patchPath\":{\"type\":\"string\"},\"syntheticBundlePath\":{\"type\":\"string\"},\"syntheticContextPath\":{\"type\":\"string\"},\"syntheticBundleIgnoredByLatestLookup\":{\"const\":true},\"preflightReport\":{\"type\":\"string\"},\"childReports\":{\"type\":\"object\",\"properties\":{\"contextValidation\":{\"type\":\"string\"},\"readiness\":{\"type\":\"string\"},\"patchValidation\":{\"type\":\"string\"},\"draftGate\":{\"type\":\"string\"}}},\"checks\":{\"type\":\"array\",\"items\":{\"type\":\"object\",\"required\":[\"name\",\"ok\",\"message\"],\"properties\":{\"name\":{\"type\":\"string\"},\"ok\":{\"type\":\"boolean\"},\"message\":{\"type\":\"string\"}}}},\"nextStep\":{\"type\":\"string\"},\"limits\":{\"type\":\"object\",\"required\":[\"readOnly\",\"draftWrite\",\"originalAssetWrite\",\"runtimeMutation\",\"replayCompare\",\"gpuReadback\",\"externalIngress\",\"msbuild\",\"syntheticOnly\"],\"properties\":{\"readOnly\":{\"const\":true},\"draftWrite\":{\"const\":false},\"originalAssetWrite\":{\"const\":false},\"runtimeMutation\":{\"const\":false},\"replayCompare\":{\"const\":false},\"gpuReadback\":{\"const\":false},\"externalIngress\":{\"const\":false},\"msbuild\":{\"const\":false},\"syntheticOnly\":{\"const\":true}}}}}"
		});
	if (mConfig.log) {
		printf("[AiRuntimeHost] Enabled session=%llu observeHz=%.2f\n",
			static_cast<unsigned long long>(mSessionId),
			mConfig.observeHz);
	}
	RegisterCoreDomainMaturity();
	ExportSessionArchive();
	ExportSchemaRegistryArchive();
	ExportDomainMaturityRegistryArchive();
	std::error_code snapshotPathError;
	const auto archiveRoot=std::filesystem::absolute(mConfig.artifactDirectory,snapshotPathError);
	if (snapshotPathError || !mSnapshotArchiveWriter.Start([this,archiveRoot,sessionId=mSessionId](const SnapshotArchiveRecord& record) {
		const auto& snapshot=record.snapshot;
		bool written=false;
		try { written=WriteSnapshotArchive(archiveRoot,sessionId,snapshot); } catch (...) {}
		std::lock_guard lock(mSnapshotArchiveCompletionMutex);
		mSnapshotArchiveCompleted[mSnapshotArchiveCompletedCount++]={snapshot.frameId,snapshot.fixedTick,snapshot.timeSeconds,written};
		return written;
	})) {
		std::printf("[AiRuntimeSnapshotArchive] worker_unavailable; keeping synchronous append\n");
	}
	AiRuntimeTraceEvent startEvent = {};
	startEvent.timeSeconds = 0.0;
	startEvent.phase = "Startup";
	startEvent.system = "AiRuntimeHost";
	startEvent.event = "session_start";
	startEvent.reason = "DX12_AI_RUNTIME enabled";
	startEvent.dataJson = "{\"archiveFallback\":true}";
	PublishTraceEvent(startEvent);
	return true;
}

bool AiRuntimeHost::TickCaptureTimer(float deltaTime) {
	if (!mConfig.enabled) {
		return false;
	}
	const float interval = 1.0f / (std::max)(0.1f, mConfig.observeHz);
	mCaptureAccumulator += (std::max)(0.0f, deltaTime);
	if (mCaptureAccumulator < interval) {
		return false;
	}
	mCaptureAccumulator = 0.0f;
	return true;
}

bool AiRuntimeComputeEvidenceFileSha256(const std::string& path, std::string& hash) {
	hash.clear();
	return ComputeFileSha256(std::filesystem::u8path(path), &hash);
}

void AiRuntimeHost::Shutdown() {
	StopWorldSnapshotArchive();
	mConfig = {};
	mSessionId = 0;
	mNextCommandId = 1;
	mCaptureAccumulator = 0.0f;
	mCapabilities.clear();
	mSchemas.clear();
	mSnapshots.clear();
	mTraceEvents.clear();
	mCommands.clear();
	mResults.clear();
	mLifecycleRegistry.Reset();
	mDataJournal.Reset();
	mTextEvidenceStore.Reset();
	mLifecycleController.Reset();
	mDomainMaturityRegistry.Reset();
}

void AiRuntimeHost::RegisterCapability(const AiRuntimeCapability& capability) {
	if (!mConfig.enabled) {
		return;
	}
	const auto duplicate = std::find_if(mCapabilities.begin(), mCapabilities.end(),
		[&](const AiRuntimeCapability& item) {
			return item.domain == capability.domain && item.name == capability.name;
		});
	if (duplicate != mCapabilities.end()) {
		*duplicate = capability;
		return;
	}
	mCapabilities.push_back(capability);
}

void AiRuntimeHost::RegisterSchema(const AiRuntimeSchemaDescriptor& schema) {
	if (!mConfig.enabled) {
		return;
	}
	const auto duplicate = std::find_if(mSchemas.begin(), mSchemas.end(),
		[&](const AiRuntimeSchemaDescriptor& item) {
			return item.name == schema.name && item.version == schema.version;
		});
	if (duplicate != mSchemas.end()) {
		*duplicate = schema;
		return;
	}
	mSchemas.push_back(schema);
}

void AiRuntimeHost::RegisterDomainMaturity(const AiDomainMaturityRecord& record) {
	if (!mConfig.enabled) {
		return;
	}
	mDomainMaturityRegistry.Register(record);
}

const std::vector<AiDomainMaturityRecord>& AiRuntimeHost::GetDomainMaturityRecords() const {
	return mDomainMaturityRegistry.GetRecords();
}

void AiRuntimeHost::RegisterCoreDomainMaturity() {
	if (!mConfig.enabled) {
		return;
	}

	auto makeRecord = [](const char* domain, AiDomainMaturityLevel level) {
		AiDomainMaturityRecord record = {};
		record.domain = domain ? domain : "";
		record.maturityLevel = level;
		record.readMaturity = "not-live-query-ready";
		record.writeMaturity = "blocked";
		record.authoringMaturity = "none";
		record.transportExposure = "in-engine-file-backed";
		record.productionRemoteAllowed = false;
		record.lastValidatedAt = "20260603_p6c_registry";
		record.unsupportedClaims = {
			"not fully unified AI-governed runtime state machine",
			"not all domains are live-queryable",
			"not production remote MCP/HTTP/WebSocket transport",
			"no implicit latest artifact selection",
			"no source/original/canonical asset mutation"
		};
		return record;
	};
	auto addCommonEvidence = [](AiDomainMaturityRecord& record) {
		record.evidenceRefs.push_back("AiNative/Outputs/reports/p6b_lifecycle_registry_stage_gate_review/20260603_002014/p6b_lifecycle_registry_stage_gate_review.report.json");
		record.evidenceRefs.push_back("AiNative/Outputs/reports/p6b_unified_lifecycle_index_refresh/20260603_002727/p6_unified_lifecycle_index.json");
		record.evidenceRefs.push_back("AiNative/Docs/external_review/AI_NATIVE_RUNTIME_EXTERNAL_REVIEW_CN.md");
	};

	AiDomainMaturityRecord runtime = makeRecord("Runtime", AiDomainMaturityLevel::SnapshotQueryReady);
	runtime.schemaAvailable = true;
	runtime.snapshotQueryAvailable = true;
	runtime.liveQueryAvailable = true;
	runtime.supportsRead = true;
	runtime.supportsLiveQuery = true;
	runtime.readMaturity = "live-query-ready-for-runtime-metadata";
	runtime.supportedTools = { "Runtime.getSession", "Runtime.getCapabilities", "Runtime.getSchemas", "Runtime.getDomainMaturity" };
	addCommonEvidence(runtime);
	RegisterDomainMaturity(runtime);

	AiDomainMaturityRecord world = makeRecord("World", AiDomainMaturityLevel::AdapterProofReady);
	world.schemaAvailable = true;
	world.adapterProofAvailable = true;
	world.snapshotQueryAvailable = true;
	world.supportsRead = true;
	world.readMaturity = "snapshot-and-adapter-proof-ready";
	world.supportedTools = { "World.getSnapshot", "World.getSummary" };
	world.evidenceRefs = { "Res/AiBridge/Pipeline/adapter_coverage_stage_gate_review/20260601_022122/adapter_coverage_stage_gate_review.report.json" };
	addCommonEvidence(world);
	RegisterDomainMaturity(world);

	AiDomainMaturityRecord ecs = makeRecord("ECS", AiDomainMaturityLevel::SchemaReady);
	ecs.schemaAvailable = true;
	ecs.supportsRead = true;
	ecs.readMaturity = "schema-ready-bounded-query-declared";
	ecs.supportedTools = { "ECS.queryEntities" };
	addCommonEvidence(ecs);
	RegisterDomainMaturity(ecs);

	AiDomainMaturityRecord gameplay = makeRecord("Gameplay", AiDomainMaturityLevel::AdapterProofReady);
	gameplay.schemaAvailable = true;
	gameplay.adapterProofAvailable = true;
	gameplay.supportsRead = true;
	gameplay.readMaturity = "adapter-proof-ready";
	gameplay.supportedTools = { "Gameplay.getPlayerState", "Gameplay.getActionState" };
	gameplay.evidenceRefs = { "Res/AiBridge/Pipeline/adapter_coverage_stage_gate_review/20260601_022122/adapter_coverage_stage_gate_review.report.json" };
	addCommonEvidence(gameplay);
	RegisterDomainMaturity(gameplay);

	AiDomainMaturityRecord animation = makeRecord("Animation", AiDomainMaturityLevel::AdapterProofReady);
	animation.schemaAvailable = true;
	animation.adapterProofAvailable = true;
	animation.supportsRead = true;
	animation.readMaturity = "adapter-proof-ready";
	animation.supportedTools = { "Animation.getPoseSummary" };
	animation.evidenceRefs = { "Res/AiBridge/Pipeline/adapter_coverage_stage_gate_review/20260601_022122/adapter_coverage_stage_gate_review.report.json" };
	addCommonEvidence(animation);
	RegisterDomainMaturity(animation);

	AiDomainMaturityRecord physics = makeRecord("Physics", AiDomainMaturityLevel::AdapterProofReady);
	physics.schemaAvailable = true;
	physics.adapterProofAvailable = true;
	physics.supportsRead = true;
	physics.readMaturity = "adapter-proof-ready";
	physics.supportedTools = { "Physics.getGroundingSummary" };
	physics.evidenceRefs = { "Res/AiBridge/Pipeline/physics_adapter_proof/20260531_031249/physics_adapter_proof.report.json" };
	addCommonEvidence(physics);
	RegisterDomainMaturity(physics);

	AiDomainMaturityRecord render = makeRecord("Render", AiDomainMaturityLevel::LiveCommandReady);
	render.schemaAvailable = true;
	render.adapterProofAvailable = true;
	render.snapshotQueryAvailable = true;
	render.liveQueryAvailable = true;
	render.liveCommandAvailable = true;
	render.supportsRead = true;
	render.supportsLiveQuery = true;
	render.readMaturity = "live-command-ready-for-request-driven-feature-summary-roi-attribution-lighting-color-and-occlusion-probe-skeletons";
	render.supportedTools = { "Render.getFrameSummary", "Render.getFeatureSummary", "Render.diagnoseRoiAttribution", "Render.diagnoseRoiLightingColor", "Render.diagnoseRoiOcclusionDepthObjectId" };
	render.unsupportedClaims.push_back("Render.diagnoseRoiAttribution is command/sidecar-skeleton only until ObjectId/MaterialId ROI readback histograms are implemented.");
	render.unsupportedClaims.push_back("Render.diagnoseRoiLightingColor is command/sidecar-skeleton only until final color, depth, normal, and material ROI stats are implemented.");
	render.unsupportedClaims.push_back("Render.diagnoseRoiOcclusionDepthObjectId is command/sidecar-skeleton only until same-request depth/object/material and target-vs-scene evidence are implemented.");
	render.unsupportedClaims.push_back("Full per-pixel draw-call provenance and transparent/particle attribution are not supported in the current MVP.");
	render.evidenceRefs = { "Res/AiBridge/Pipeline/p3_real_gpu_controlled_runtime_validation/20260531_063737/p3_real_gpu_controlled_runtime_validation.report.json" };
	addCommonEvidence(render);
	RegisterDomainMaturity(render);

	AiDomainMaturityRecord vfx = makeRecord("VFX", AiDomainMaturityLevel::DraftAuthoringReady);
	vfx.schemaAvailable = true;
	vfx.adapterProofAvailable = true;
	vfx.snapshotQueryAvailable = true;
	vfx.liveQueryAvailable = true;
	vfx.liveCommandAvailable = true;
	vfx.draftAuthoringAvailable = true;
	vfx.supportsRead = true;
	vfx.supportsLiveQuery = true;
	vfx.supportsDraftAuthoring = true;
	vfx.readMaturity = "live-context-query-ready";
	vfx.authoringMaturity = "draft-only-sidecar-authoring-ready";
	vfx.supportedTools = { "VFX.getContext", "VFX.patchDraft.validate", "VFX.draftOnlyPreview" };
	vfx.unsupportedClaims.push_back("draft authoring never overwrites original .dxvfx assets");
	vfx.evidenceRefs = { "Res/AiBridge/Pipeline/p2_4_stage_gate_review/20260531_023909/p2_4_stage_gate_review.report.json" };
	addCommonEvidence(vfx);
	RegisterDomainMaturity(vfx);

	AiDomainMaturityRecord trace = makeRecord("Trace", AiDomainMaturityLevel::SnapshotQueryReady);
	trace.schemaAvailable = true;
	trace.adapterProofAvailable = true;
	trace.snapshotQueryAvailable = true;
	trace.supportsRead = true;
	trace.readMaturity = "bounded-trace-archive-ready";
	trace.supportedTools = { "Trace.getRecentEvents" };
	addCommonEvidence(trace);
	RegisterDomainMaturity(trace);

	AiDomainMaturityRecord data = makeRecord("Data", AiDomainMaturityLevel::SchemaReady);
	data.schemaAvailable = true;
	data.supportsRead = true;
	data.readMaturity = "source-query-ready-request-lifecycle-journal-runtime-verification-pending";
	data.supportedTools = { "Data.getChanges", "Data.getTextEvidence" };
	data.unsupportedClaims.push_back("Data.getArtifactCatalog remains descriptor-only in this host");
	data.unsupportedClaims.push_back("change capture covers explicit registered writes only, not all memory or render pixels");
	addCommonEvidence(data);
	RegisterDomainMaturity(data);

	AiDomainMaturityRecord diagnostics = makeRecord("Diagnostics", AiDomainMaturityLevel::LiveCommandReady);
	diagnostics.schemaAvailable = true;
	diagnostics.snapshotQueryAvailable = true;
	diagnostics.liveQueryAvailable = true;
	diagnostics.liveCommandAvailable = true;
	diagnostics.supportsRead = true;
	diagnostics.supportsLiveQuery = true;
	diagnostics.readMaturity = "live-command-ready-for-recent-events";
	diagnostics.supportedTools = { "Diagnostics.getRecentEvents", "Diagnostics.getLastResult" };
	addCommonEvidence(diagnostics);
	RegisterDomainMaturity(diagnostics);

	AiDomainMaturityRecord bridge = makeRecord("Bridge", AiDomainMaturityLevel::LiveMutationReady);
	bridge.schemaAvailable = true;
	bridge.adapterProofAvailable = true;
	bridge.liveCommandAvailable = true;
	bridge.liveMutationAvailable = true;
	bridge.supportsCommand = true;
	bridge.supportsLiveMutation = true;
	bridge.readMaturity = "feedback-observation-ready";
	bridge.writeMaturity = "local-dev-only-command-bridge-ready";
	bridge.transportExposure = "local-file-bridge-only";
	bridge.supportedTools = { "AiBridge.ping", "AiBridge.setDebugUiVisible", "AiBridge.playerIntent", "AiBridge.editorPreviewPrimitive" };
	bridge.unsupportedClaims.push_back("not production remote mutation");
	bridge.unsupportedClaims.push_back("not MCP live command execution");
	bridge.evidenceRefs = { "AiNative/Docs/skills/ai_native_runtime_editor_debugging_skill.md" };
	addCommonEvidence(bridge);
	RegisterDomainMaturity(bridge);
}

bool AiRuntimeHost::ExportDomainMaturityRegistryArchive() const {
	if (!mConfig.enabled) {
		return false;
	}
	return mDomainMaturityRegistry.ExportJson(mConfig.artifactDirectory, mSessionId);
}

bool AiRuntimeHost::ExportSessionArchive() const {
	if (!mConfig.enabled) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(mConfig.artifactDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		if (mConfig.log) {
			printf("[AiRuntimeHost] Failed to create artifact directory.\n");
		}
		return false;
	}
	std::ofstream out{ directory / "session.json", std::ios::out | std::ios::trunc | std::ios::binary };
	if (!out) {
		return false;
	}
	out << "{\n"
		<< "  \"sessionId\":" << mSessionId << ",\n"
		<< "  \"runtime\":\"AiRuntimeHost\",\n"
		<< "  \"role\":\"in-engine AI Native Runtime archive/fallback\",\n"
		<< "  \"artifactDirectory\":\"" << EscapeJson(WideToUtf8(mConfig.artifactDirectory)) << "\",\n"
		<< "  \"observeHz\":" << mConfig.observeHz << ",\n"
		<< "  \"selfTest\":" << (mConfig.selfTest ? "true" : "false") << ",\n"
		<< "  \"selfTestVfxPath\":\"" << EscapeJson(mConfig.selfTestVfxPath) << "\",\n"
		<< "  \"selfTestSidecarRoiExtensionPath\":\"" << EscapeJson(mConfig.selfTestSidecarRoiExtensionPath) << "\",\n"
		<< "  \"selfTestP3FeatureRequest\":" << (mConfig.selfTestP3FeatureRequest ? "true" : "false") << ",\n"
		<< "  \"selfTestP3FeatureRequestId\":\"" << EscapeJson(mConfig.selfTestP3FeatureRequestId) << "\",\n"
		<< "  \"selfTestP3FeatureSourceStage\":\"" << EscapeJson(mConfig.selfTestP3FeatureSourceStage) << "\",\n"
		<< "  \"selfTestP3FeatureWidth\":" << mConfig.selfTestP3FeatureWidth << ",\n"
		<< "  \"selfTestP3FeatureHeight\":" << mConfig.selfTestP3FeatureHeight << ",\n"
		<< "  \"selfTestP8RPlusRoiAttributionRequest\":" << (mConfig.selfTestP8RPlusRoiAttributionRequest ? "true" : "false") << ",\n"
		<< "  \"selfTestP8RPlusRoiAttributionRequestId\":\"" << EscapeJson(mConfig.selfTestP8RPlusRoiAttributionRequestId) << "\",\n"
		<< "  \"selfTestP8RPlusRoiX\":" << mConfig.selfTestP8RPlusRoiX << ",\n"
		<< "  \"selfTestP8RPlusRoiY\":" << mConfig.selfTestP8RPlusRoiY << ",\n"
		<< "  \"selfTestP8RPlusRoiWidth\":" << mConfig.selfTestP8RPlusRoiWidth << ",\n"
		<< "  \"selfTestP8RPlusRoiHeight\":" << mConfig.selfTestP8RPlusRoiHeight << ",\n"
		<< "  \"selfTestP8RPlusIdAttributionTarget\":" << (mConfig.selfTestP8RPlusIdAttributionTarget ? "true" : "false") << ",\n"
		<< "  \"selfTestP8RPlusStaticModelTarget\":" << (mConfig.selfTestP8RPlusStaticModelTarget ? "true" : "false") << ",\n"
		<< "  \"maxAccess\":\"" << AccessName(mConfig.maxAccess) << "\",\n"
		<< "  \"capabilities\":[\n";
	for (size_t i = 0; i < mCapabilities.size(); ++i) {
		const AiRuntimeCapability& capability = mCapabilities[i];
		out << "    {"
			<< "\"domain\":\"" << EscapeJson(capability.domain) << "\","
			<< "\"name\":\"" << EscapeJson(capability.name) << "\","
			<< "\"access\":\"" << EscapeJson(capability.access) << "\","
			<< "\"description\":\"" << EscapeJson(capability.description) << "\""
			<< "}";
		if (i + 1 < mCapabilities.size()) {
			out << ',';
		}
		out << '\n';
	}
	out << "  ]\n"
		<< "}\n";
	return true;
}

bool AiRuntimeHost::ExportSchemaRegistryArchive() const {
	if (!mConfig.enabled) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(mConfig.artifactDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	std::ofstream out{ directory / "schemas.json", std::ios::out | std::ios::trunc | std::ios::binary };
	if (!out) {
		return false;
	}
	out << "{\n"
		<< "  \"sessionId\":" << mSessionId << ",\n"
		<< "  \"runtime\":\"AiRuntimeHost\",\n"
		<< "  \"role\":\"schema registry archive/fallback\",\n"
		<< "  \"schemas\":[\n";
	for (size_t i = 0; i < mSchemas.size(); ++i) {
		const AiRuntimeSchemaDescriptor& schema = mSchemas[i];
		out << "    {"
			<< "\"name\":\"" << EscapeJson(schema.name) << "\","
			<< "\"domain\":\"" << EscapeJson(schema.domain) << "\","
			<< "\"version\":\"" << EscapeJson(schema.version) << "\","
			<< "\"access\":\"" << EscapeJson(schema.access) << "\","
			<< "\"description\":\"" << EscapeJson(schema.description) << "\","
			<< "\"schema\":" << (schema.schemaJson.empty() ? "{}" : schema.schemaJson)
			<< "}";
		if (i + 1 < mSchemas.size()) {
			out << ',';
		}
		out << '\n';
	}
	out << "  ]\n"
		<< "}\n";
	return true;
}

bool AiRuntimeHost::QueueWorldSnapshotArchive(AiRuntimeSnapshot&& snapshot) {
	if (!mConfig.enabled) return false;
	PollWorldSnapshotArchive();
	SnapshotArchiveRecord record{std::move(snapshot)};
	if (mSnapshotArchiveWriter.Push(record)) return true;
	// The worker could not start. Preserve the original append and report its
	// actual result; Push leaves the owned snapshot intact on rejection.
	const auto& pending=record.snapshot;
	bool written=false;
	try { written=WriteSnapshotArchive(mConfig.artifactDirectory,mSessionId,pending); } catch (...) {}
	PublishWorldSnapshotArchiveCompletion({pending.frameId,pending.fixedTick,pending.timeSeconds,written});
	return written;
}

std::size_t AiRuntimeHost::PollWorldSnapshotArchive() {
	std::array<SnapshotArchiveCompletion,SnapshotArchiveWriter::MaxRecords+1> completed;
	std::size_t count=0;
	{
		std::lock_guard lock(mSnapshotArchiveCompletionMutex);
		count=std::exchange(mSnapshotArchiveCompletedCount,0);
		if (!count) return 0;
		std::copy_n(mSnapshotArchiveCompleted.begin(),count,completed.begin());
	}
	for (std::size_t i=0;i<count;++i) PublishWorldSnapshotArchiveCompletion(completed[i]);
	return count;
}

void AiRuntimeHost::PublishWorldSnapshotArchiveCompletion(const SnapshotArchiveCompletion& completion) {
	AiRuntimeTraceEvent eventData={};
	eventData.frameId=completion.frameId;
	eventData.fixedTick=completion.fixedTick;
	eventData.timeSeconds=completion.timeSeconds;
	eventData.phase="PostUpdate";
	eventData.system="AiRuntimeHost";
	eventData.event=completion.written ? "snapshot_written" : "snapshot_archive_failed";
	eventData.reason=completion.written ? "low_frequency_world_summary" : "world_summary_append_failed";
	eventData.correlationId="snapshot:"+std::to_string(completion.frameId);
	eventData.dataJson="{\"domain\":\"World\",\"archive\":\"snapshots.jsonl\"}";
	PublishTraceEvent(eventData);
}

void AiRuntimeHost::StopWorldSnapshotArchive() {
	const auto stats=mSnapshotArchiveWriter.Stop();
	PollWorldSnapshotArchive();
	if (stats.written || stats.failed) {
		std::printf("[AiRuntimeSnapshotArchive] session=%llu written=%zu failed=%zu producerWaits=%zu peakRecords=%zu peakBytes=%zu maxAppendMs=%.6f\n",
			static_cast<unsigned long long>(mSessionId),stats.written,stats.failed,stats.producerWaits,stats.peakRecords,stats.peakBytes,stats.maxAppendMs);
	}
}

bool AiRuntimeHost::ExportTraceArchive(const AiRuntimeTraceEvent& eventData) const {
	if (!mConfig.enabled) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(mConfig.artifactDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	std::ofstream out{ directory / "events.jsonl", std::ios::out | std::ios::app | std::ios::binary };
	if (!out) {
		return false;
	}
	out << "{\"type\":\"trace_event\""
		<< ",\"sessionId\":" << mSessionId
		<< ",";
	AppendTraceEventFieldsJson(out, eventData);
	out << "}\n";
	return true;
}

bool AiRuntimeHost::ExportResultArchive(const AiRuntimeCommandResult& result) const {
	if (!mConfig.enabled) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(mConfig.artifactDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	std::ofstream out{ directory / "results.jsonl", std::ios::out | std::ios::app | std::ios::binary };
	if (!out) {
		return false;
	}
	out << "{\"type\":\"command_result\""
		<< ",\"sessionId\":" << mSessionId
		<< ",";
	AppendCommandResultCoreJson(out, result);
	out << "}\n";
	return true;
}

bool AiRuntimeHost::ExportLifecycleArchive(const AiRequestLifecycleRecord& record) const {
	if (!mConfig.enabled) {
		return false;
	}
	return mLifecycleRegistry.ExportRecord(record);
}

void AiRuntimeHost::PublishSnapshot(const AiRuntimeSnapshot& snapshot) {
	if (!mConfig.enabled) {
		return;
	}
	mSnapshots.push_back(snapshot);
	while (mSnapshots.size() > mMaxSnapshots) {
		mSnapshots.pop_front();
	}
}

std::vector<AiRuntimeSnapshot> AiRuntimeHost::ConsumeSnapshots() {
	std::vector<AiRuntimeSnapshot> out;
	out.reserve(mSnapshots.size());
	while (!mSnapshots.empty()) {
		out.push_back(mSnapshots.front());
		mSnapshots.pop_front();
	}
	return out;
}

void AiRuntimeHost::PushTraceEvent(const AiRuntimeTraceEvent& eventData) {
	if (!mConfig.enabled) {
		return;
	}
	mTraceEvents.push_back(eventData);
	while (mTraceEvents.size() > mMaxTraceEvents) {
		mTraceEvents.pop_front();
	}
}

void AiRuntimeHost::PublishTraceEvent(const AiRuntimeTraceEvent& eventData) {
	PushTraceEvent(eventData);
	ExportTraceArchive(eventData);
}

std::vector<AiRuntimeTraceEvent> AiRuntimeHost::GetRecentTraceEvents(size_t maxCount) const {
	std::vector<AiRuntimeTraceEvent> out;
	if (maxCount == 0 || mTraceEvents.empty()) {
		return out;
	}
	const size_t count = (std::min)(maxCount, mTraceEvents.size());
	out.reserve(count);
	const size_t first = mTraceEvents.size() - count;
	for (size_t i = first; i < mTraceEvents.size(); ++i) {
		out.push_back(mTraceEvents[i]);
	}
	return out;
}

std::vector<AiRequestLifecycleRecord> AiRuntimeHost::GetRecentLifecycleRecords(size_t maxCount) const {
	return mLifecycleRegistry.GetRecent(maxCount);
}

AiDataChangeQueryResult AiRuntimeHost::GetDataChanges(const AiDataChangeQuery& query) const {
	return mDataJournal.Query(query);
}

AiDataChangeJournal* AiRuntimeHost::GetNativeDataJournal() {
	return mConfig.enabled ? &mDataJournal : nullptr;
}

AiDataTextEvidenceStore* AiRuntimeHost::GetNativeTextEvidenceStore() {
	return mConfig.enabled ? &mTextEvidenceStore : nullptr;
}

AiDataTextReadResult AiRuntimeHost::GetDataTextEvidence(const std::string& id, size_t maxBytes) const {
	return mTextEvidenceStore.Read(id, maxBytes);
}

size_t AiRuntimeHost::MarkStaleLifecycleRecords(uint64_t nowUnixMs) {
	if (!mConfig.enabled) {
		return 0;
	}
	return mLifecycleRegistry.MarkStale(nowUnixMs);
}

AiRequestLifecycleRecord* AiRuntimeHost::FindLifecycleRecord(uint64_t commandId) {
	return mLifecycleRegistry.FindByCommandId(commandId);
}

void AiRuntimeHost::TrimLifecycleRecords() {
	mLifecycleRegistry.Trim();
}

void AiRuntimeHost::ApplyLifecycleTimeoutPolicy(AiRequestLifecycleRecord& record) const {
	mLifecycleRegistry.ApplyTimeoutPolicy(record);
}

void AiRuntimeHost::RecordLifecycleIngress(const AiRuntimeCommandRequest& request) {
	if (!mConfig.enabled) {
		return;
	}
	AiRequestLifecycleRecord* existing = FindLifecycleRecord(request.id);
	AiRequestLifecycleRecord record = {};
	if (existing) {
		record = *existing;
	} else {
		record.sequence = mLifecycleRegistry.AllocateSequence();
		record.commandId = request.id;
		record.createdAtUnixMs = UnixMillisecondsNow();
	}
	record.requestId = ExtractLifecycleRequestId(request);
	record.correlationId = ExtractLifecycleCorrelationId(request);
	record.taskType = request.domain + "." + request.tool;
	record.domain = request.domain;
	record.toolOrCommand = request.tool;
	record.source = "AiRuntimeHost";
	record.accessLevel = AccessName(request.requestedAccess);
	record.state = AiRequestLifecycleState::Ingressed;
	record.stateReason = "accepted_by_enqueue_access_guard";
	record.updatedAtUnixMs = UnixMillisecondsNow();
	record.safetyDecision = request.requiresHumanApproval ? "accepted_requires_human_approval" : "accepted_without_human_approval";
	record.humanApprovalRequired = request.requiresHumanApproval;
	record.resultStatus.clear();
	record.errorCode.clear();
	record.artifactPath.clear();
	ApplyLifecycleTimeoutPolicy(record);
	mLifecycleRegistry.UpsertByCommandId(record);
	ExportLifecycleArchive(record);
}

void AiRuntimeHost::RecordLifecycleRejectedIngress(const AiRuntimeCommandRequest& request, const std::string& errorCode, const std::string& reason) {
	if (!mConfig.enabled) {
		return;
	}
	AiRequestLifecycleRecord record = {};
	record.sequence = mLifecycleRegistry.AllocateSequence();
	record.commandId = request.id;
	record.requestId = ExtractLifecycleRequestId(request);
	record.correlationId = ExtractLifecycleCorrelationId(request);
	record.taskType = request.domain + "." + request.tool;
	record.domain = request.domain;
	record.toolOrCommand = request.tool;
	record.source = "AiRuntimeHost";
	record.accessLevel = AccessName(request.requestedAccess);
	record.state = AiRequestLifecycleState::SafetyBlocked;
	record.stateReason = reason;
	record.createdAtUnixMs = UnixMillisecondsNow();
	record.updatedAtUnixMs = record.createdAtUnixMs;
	record.safetyDecision = "blocked_by_enqueue_access_guard";
	record.humanApprovalRequired = request.requiresHumanApproval;
	record.resultStatus = "Rejected";
	record.errorCode = errorCode;
	record.recoveryHint = "lower_access_level_or_request_human_approval";
	ApplyLifecycleTimeoutPolicy(record);
	mLifecycleRegistry.UpsertByCommandId(record);
	ExportLifecycleArchive(record);
}

void AiRuntimeHost::RecordLifecycleResult(const AiRuntimeCommandResult& result) {
	if (!mConfig.enabled) {
		return;
	}
	AiRequestLifecycleRecord* existing = FindLifecycleRecord(result.id);
	AiRequestLifecycleRecord record = {};
	if (existing) {
		record = *existing;
	} else {
		record.sequence = mLifecycleRegistry.AllocateSequence();
		record.commandId = result.id;
		if (!result.requestId.empty()) {
			record.requestId = result.requestId;
		} else {
			std::ostringstream fallback;
			fallback << "runtime_command_" << result.id;
			record.requestId = fallback.str();
		}
		if (!result.correlationId.empty()) {
			record.correlationId = result.correlationId;
		} else {
			std::ostringstream correlation;
			correlation << "ai_runtime:" << result.id;
			record.correlationId = correlation.str();
		}
		record.taskType = result.domain + "." + result.tool;
		record.domain = result.domain;
		record.toolOrCommand = result.tool;
		record.source = "AiRuntimeHost";
		record.accessLevel = "ReadOnly";
		record.createdAtUnixMs = UnixMillisecondsNow();
	}
	switch (result.status) {
	case AiRuntimeResultStatus::Queued:
		record.state = AiRequestLifecycleState::Scheduled;
		record.safetyDecision = "queued_by_runtime";
		break;
	case AiRuntimeResultStatus::Ok:
		record.state = AiRequestLifecycleState::Completed;
		record.safetyDecision = "completed_within_policy";
		break;
	case AiRuntimeResultStatus::Rejected:
		record.state = AiRequestLifecycleState::Rejected;
		record.safetyDecision = "blocked_by_runtime_validation";
		break;
	case AiRuntimeResultStatus::Failed:
	default:
		record.state = AiRequestLifecycleState::Failed;
		record.safetyDecision = "failed_after_runtime_acceptance";
		break;
	}
	record.resultStatus = ResultStatusName(result.status);
	record.stateReason = !result.errorCode.empty() ? result.errorCode : result.message;
	record.errorCode = result.errorCode;
	record.artifactPath = result.artifactPath;
	record.domain = result.domain;
	record.toolOrCommand = result.tool;
	if (record.taskType.empty()) {
		record.taskType = result.domain + "." + result.tool;
	}
	record.updatedAtUnixMs = UnixMillisecondsNow();
	ApplyLifecycleTimeoutPolicy(record);
	mLifecycleRegistry.UpsertByCommandId(record);
	ExportLifecycleArchive(record);
}

// JP: command enqueue 銇叆鍙ｃ伄鏈€寰屻伄 guard 銇с仚銆俛ccess rank 銇?human approval 銈?//     銇撱亾銇х⒑瑾嶃仐銆佽ū鍙仌銈屻仾銇?command 銇?queue 銇叆銈屻伨銇涖倱銆?// EN: Command enqueue is the final ingress guard. Access rank and human approval
//     are checked before anything reaches the runtime queue.
bool AiRuntimeHost::EnqueueCommand(const AiRuntimeCommandRequest& request, std::string* rejectionReason) {
	if (!mConfig.enabled) {
		if (rejectionReason) {
			*rejectionReason = "AI runtime host is disabled.";
		}
		return false;
	}
	if (!IsAccessAllowed(request.requestedAccess)) {
		AiRuntimeCommandRequest rejected = request;
		if (rejected.id == 0) {
			rejected.id = mNextCommandId++;
		}
		RecordLifecycleRejectedIngress(
			rejected,
			"access_denied",
			"Requested access exceeds AiRuntimeHost safety level.");
		if (rejectionReason) {
			*rejectionReason = "Requested access exceeds AiRuntimeHost safety level.";
		}
		return false;
	}
	AiRuntimeCommandRequest queued = request;
	if (queued.id == 0) {
		queued.id = mNextCommandId++;
	}
	mCommands.push_back(queued);
	RecordLifecycleIngress(queued);
	return true;
}

std::vector<AiRuntimeCommandRequest> AiRuntimeHost::ConsumeCommandQueue() {
	std::vector<AiRuntimeCommandRequest> out;
	out.reserve(mCommands.size());
	while (!mCommands.empty()) {
		out.push_back(mCommands.front());
		mCommands.pop_front();
	}
	return out;
}

// JP: Scene 鍋淬伄 Render loop 銇?P3 request 銈?1 浠躲仩銇戝畨鍏ㄣ伀鍙栥倞鍑恒仚銇熴倎銇彛銇с仚銆?//     command handler 銇?GPU 瀹熻銈掑垎銇戙倠銇撱仺銇с€乿alidation 銇?frame timing 銈掔鐞嗐仐銇俱仚銆?// EN: Scene consumes at most one P3 request through this boundary. Separating
//     command handling from GPU execution keeps validation and frame timing explicit.
bool AiRuntimeHost::TryConsumeP3RuntimeFeatureRequest(AiRuntimeP3FeatureRequest* outRequest) {
	if (!mConfig.enabled || !outRequest) {
		return false;
	}
	std::deque<AiRuntimeCommandRequest> deferred;
	bool found = false;
	while (!mCommands.empty()) {
		const AiRuntimeCommandRequest request = mCommands.front();
		mCommands.pop_front();
		if (!found && request.domain == "Render" && request.tool == "getFeatureSummary") {
			const AiReadOnlyCommandValidation validation = ValidateReadOnlyCommandRequest(request);
			if (!validation.handled || !validation.valid) {
				AiRuntimeCommandResult result = {};
				result.id = request.id;
				result.domain = request.domain;
				result.tool = request.tool;
				result.status = AiRuntimeResultStatus::Rejected;
				result.message = validation.rejectionMessage;
				result.errorCode = validation.errorCode;
				result.payloadJson = validation.rejectedPayloadJson.empty() ? "{}" : validation.rejectedPayloadJson;
				result.metricsJson = validation.rejectedMetricsJson.empty() ? "{}" : validation.rejectedMetricsJson;
				PublishResultAndArchive(result);
				found = true;
				continue;
			}
			if (validation.p3RuntimeGpuExecutionRequested) {
				outRequest->commandId = request.id;
				outRequest->requestId = validation.p3RequestId;
				outRequest->correlationId = ExtractLifecycleCorrelationId(request);
				outRequest->taskProfile = validation.p3TaskProfile;
				outRequest->sourceStage = validation.p3SourceStage;
				outRequest->wantsLuminanceHistogram = validation.p3WantsLuminanceHistogram;
				outRequest->wantsRoiBoundsPreview = validation.p3WantsRoiBoundsPreview;
				outRequest->requestedWidth = static_cast<uint32_t>(validation.p3RequestedWidth);
				outRequest->requestedHeight = static_cast<uint32_t>(validation.p3RequestedHeight);
				found = true;
				continue;
			}
		}
		deferred.push_back(request);
	}
	mCommands.swap(deferred);
	return found && !outRequest->requestId.empty();
}

bool AiRuntimeHost::TryConsumeP8RPlusRoiAttributionRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest) {
	if (!mConfig.enabled || !outRequest) {
		return false;
	}
	std::deque<AiRuntimeCommandRequest> deferred;
	bool found = false;
	while (!mCommands.empty()) {
		const AiRuntimeCommandRequest request = mCommands.front();
		mCommands.pop_front();
		if (!found && request.domain == "Render" && request.tool == "diagnoseRoiAttribution") {
			const AiReadOnlyCommandValidation validation = ValidateReadOnlyCommandRequest(request);
			if (!validation.handled || !validation.valid) {
				AiRuntimeCommandResult result = {};
				result.id = request.id;
				result.domain = request.domain;
				result.tool = request.tool;
				result.status = AiRuntimeResultStatus::Rejected;
				result.message = validation.rejectionMessage;
				result.errorCode = validation.errorCode;
				result.payloadJson = validation.rejectedPayloadJson.empty() ? "{}" : validation.rejectedPayloadJson;
				result.metricsJson = validation.rejectedMetricsJson.empty() ? "{}" : validation.rejectedMetricsJson;
				PublishResultAndArchive(result);
				found = true;
				continue;
			}
			outRequest->commandId = request.id;
			outRequest->requestId = validation.p8rRequestId;
			outRequest->correlationId = ExtractLifecycleCorrelationId(request);
			outRequest->x = static_cast<uint32_t>(validation.p8rRoiX);
			outRequest->y = static_cast<uint32_t>(validation.p8rRoiY);
			outRequest->width = static_cast<uint32_t>(validation.p8rRoiWidth);
			outRequest->height = static_cast<uint32_t>(validation.p8rRoiHeight);
			outRequest->coordinateSpace = validation.p8rCoordinateSpace;
			found = true;
			continue;
		}
		deferred.push_back(request);
	}
	mCommands.swap(deferred);
	return found && !outRequest->requestId.empty();
}

bool AiRuntimeHost::TryConsumeP8RPlusLightingColorRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest) {
	if (!mConfig.enabled || !outRequest) {
		return false;
	}
	std::deque<AiRuntimeCommandRequest> deferred;
	bool found = false;
	while (!mCommands.empty()) {
		const AiRuntimeCommandRequest request = mCommands.front();
		mCommands.pop_front();
		if (!found && request.domain == "Render" && request.tool == "diagnoseRoiLightingColor") {
			const AiReadOnlyCommandValidation validation = ValidateReadOnlyCommandRequest(request);
			if (!validation.handled || !validation.valid) {
				AiRuntimeCommandResult result = {};
				result.id = request.id;
				result.domain = request.domain;
				result.tool = request.tool;
				result.status = AiRuntimeResultStatus::Rejected;
				result.message = validation.rejectionMessage;
				result.errorCode = validation.errorCode;
				result.payloadJson = validation.rejectedPayloadJson.empty() ? "{}" : validation.rejectedPayloadJson;
				result.metricsJson = validation.rejectedMetricsJson.empty() ? "{}" : validation.rejectedMetricsJson;
				PublishResultAndArchive(result);
				found = true;
				continue;
			}
			outRequest->commandId = request.id;
			outRequest->requestId = validation.p8rRequestId;
			outRequest->correlationId = ExtractLifecycleCorrelationId(request);
			outRequest->x = static_cast<uint32_t>(validation.p8rRoiX);
			outRequest->y = static_cast<uint32_t>(validation.p8rRoiY);
			outRequest->width = static_cast<uint32_t>(validation.p8rRoiWidth);
			outRequest->height = static_cast<uint32_t>(validation.p8rRoiHeight);
			outRequest->coordinateSpace = validation.p8rCoordinateSpace;
			found = true;
			continue;
		}
		deferred.push_back(request);
	}
	mCommands.swap(deferred);
	return found && !outRequest->requestId.empty();
}

bool AiRuntimeHost::TryConsumeP9IOcclusionDepthObjectIdRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest) {
	if (!mConfig.enabled || !outRequest) {
		return false;
	}
	std::deque<AiRuntimeCommandRequest> deferred;
	bool found = false;
	while (!mCommands.empty()) {
		const AiRuntimeCommandRequest request = mCommands.front();
		mCommands.pop_front();
		if (!found && request.domain == "Render" && request.tool == "diagnoseRoiOcclusionDepthObjectId") {
			const AiReadOnlyCommandValidation validation = ValidateReadOnlyCommandRequest(request);
			if (!validation.handled || !validation.valid) {
				AiRuntimeCommandResult result = {};
				result.id = request.id;
				result.domain = request.domain;
				result.tool = request.tool;
				result.status = AiRuntimeResultStatus::Rejected;
				result.message = validation.rejectionMessage;
				result.errorCode = validation.errorCode;
				result.payloadJson = validation.rejectedPayloadJson.empty() ? "{}" : validation.rejectedPayloadJson;
				result.metricsJson = validation.rejectedMetricsJson.empty() ? "{}" : validation.rejectedMetricsJson;
				PublishResultAndArchive(result);
				found = true;
				continue;
			}
			outRequest->commandId = request.id;
			outRequest->requestId = validation.p8rRequestId;
			outRequest->correlationId = ExtractLifecycleCorrelationId(request);
			outRequest->coordinateSpace = validation.p8rCoordinateSpace;
			found = true;
			continue;
		}
		deferred.push_back(request);
	}
	mCommands.swap(deferred);
	return found && !outRequest->requestId.empty();
}

bool AiRuntimeHost::PublishP3FeatureExtractionResult(
	const AiRuntimeP3FeatureRequest& request,
	const AiRuntimeP3FeatureExtractionSummary& summary,
	std::string* errorMessage) {
	if (!mConfig.enabled) {
		return false;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "getFeatureSummary";
		if (!ExportP3RealFeatureSummaryArtifact(mConfig, mSessionId, request, summary, &result, errorMessage)) {
			AiRuntimeP3FeatureExtractionSummary failed = summary;
			failed.accepted = false;
			failed.status = "Failed";
		if (failed.errorCode.empty()) {
			failed.errorCode = "p3_real_feature_summary_artifact_write_failed";
		}
		failed.message = errorMessage && !errorMessage->empty()
			? *errorMessage
			: "P3 real feature summary artifact export failed.";
		result.status = AiRuntimeResultStatus::Failed;
		result.message = failed.message;
		result.errorCode = failed.errorCode;
		result.payloadJson = BuildRejectedP3PayloadJson(failed.errorCode);
		result.metricsJson = "{\"featureSummaryAvailable\":false"
			",\"p3FeatureExtractionRequested\":true"
			",\"p3FeatureExtractionAccepted\":false"
			",\"p3FeatureGpuExecutionPerformed\":false"
			",\"p3FeatureReadbackPerformed\":false"
			",\"p3FeatureCpuMapPerformed\":false"
			",\"p3FeatureArtifactValidated\":false"
			",\"sourceBundleMutation\":false"
			",\"canonicalRoiReplacement\":false"
			",\"runtimeMutation\":false"
			",\"noFakeFeatureRefs\":true}";
		PublishResultAndArchive(result);
			return false;
		}
	PublishResultAndArchive(result);
	return true;
}

void AiRuntimeHost::PublishP3FeatureExtractionFailure(
	const AiRuntimeP3FeatureRequest& request,
	const std::string& errorCode,
	const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "getFeatureSummary";
	result.status = AiRuntimeResultStatus::Failed;
	result.message = message;
	result.errorCode = errorCode.empty() ? "p3_feature_extraction_failed" : errorCode;
	result.payloadJson = BuildRejectedP3PayloadJson(result.errorCode);
	result.metricsJson = "{\"featureSummaryAvailable\":false"
		",\"p3FeatureExtractionRequested\":true"
		",\"p3FeatureExtractionAccepted\":false"
		",\"p3FeatureGpuExecutionPerformed\":false"
		",\"p3FeatureReadbackPerformed\":false"
		",\"p3FeatureCpuMapPerformed\":false"
		",\"p3FeatureArtifactValidated\":false"
		",\"sourceBundleMutation\":false"
		",\"canonicalRoiReplacement\":false"
		",\"runtimeMutation\":false"
		",\"noFakeFeatureRefs\":true}";
	PublishResultAndArchive(result);
}

bool AiRuntimeHost::PublishP8RPlusRoiAttributionResult(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const AiRuntimeP8RPlusRoiAttributionSummary& summary,
	std::string* errorMessage) {
	if (!mConfig.enabled) {
		return false;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiAttribution";
	if (!ExportP8RPlusRoiAttributionRuntimeArtifact(mConfig, mSessionId, request, summary, &result, errorMessage)) {
		AiRuntimeP8RPlusRoiAttributionSummary failed = summary;
		failed.accepted = false;
		failed.status = "Failed";
		if (failed.errorCode.empty()) {
			failed.errorCode = "p8r_plus_roi_attribution_artifact_write_failed";
		}
		failed.message = errorMessage && !errorMessage->empty()
			? *errorMessage
			: "P8R+ ROI attribution artifact export failed.";
		result.status = AiRuntimeResultStatus::Failed;
		result.message = failed.message;
		result.errorCode = failed.errorCode;
		result.payloadJson = BuildRejectedP8RPlusRoiPayloadJson(failed.errorCode);
		result.metricsJson = BuildRejectedP8RPlusRoiMetricsJson();
		PublishResultAndArchive(result);
		return false;
	}
	PublishResultAndArchive(result);
	return true;
}

void AiRuntimeHost::PublishP8RPlusRoiAttributionFailure(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const std::string& errorCode,
	const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiAttribution";
	result.status = AiRuntimeResultStatus::Failed;
	result.message = message;
	result.errorCode = errorCode.empty() ? "p8r_plus_roi_attribution_failed" : errorCode;
	result.payloadJson = BuildRejectedP8RPlusRoiPayloadJson(result.errorCode);
	result.metricsJson = BuildRejectedP8RPlusRoiMetricsJson();
	PublishResultAndArchive(result);
}

bool AiRuntimeHost::PublishP8RPlusLightingColorChannelStatsResult(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const AiRuntimeP8RPlusLightingColorChannelSummary& summary,
	std::string* errorMessage) {
	if (!mConfig.enabled) {
		return false;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiLightingColor";
	if (!ExportP8RPlusLightingColorChannelStatsRuntimeArtifact(mConfig, mSessionId, request, summary, &result, errorMessage)) {
		AiRuntimeP8RPlusLightingColorChannelSummary failed = summary;
		failed.accepted = false;
		failed.status = "Failed";
		if (failed.errorCode.empty()) {
			failed.errorCode = "p8r_plus_lighting_color_channel_stats_artifact_write_failed";
		}
		failed.message = errorMessage && !errorMessage->empty()
			? *errorMessage
			: "P8R+ lighting/color channel stats artifact export failed.";
		result.status = AiRuntimeResultStatus::Failed;
		result.message = failed.message;
		result.errorCode = failed.errorCode;
		result.payloadJson = BuildRejectedP8RPlusLightingColorPayloadJson(failed.errorCode);
		result.metricsJson = BuildRejectedP8RPlusLightingColorMetricsJson();
		PublishResultAndArchive(result);
		return false;
	}
	PublishResultAndArchive(result);
	return true;
}

void AiRuntimeHost::PublishP8RPlusLightingColorChannelStatsFailure(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const std::string& errorCode,
	const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiLightingColor";
	result.status = AiRuntimeResultStatus::Failed;
	result.message = message;
	result.errorCode = errorCode.empty() ? "p8r_plus_lighting_color_channel_stats_failed" : errorCode;
	result.payloadJson = BuildRejectedP8RPlusLightingColorPayloadJson(result.errorCode);
	result.metricsJson = BuildRejectedP8RPlusLightingColorMetricsJson();
	PublishResultAndArchive(result);
}

bool AiRuntimeHost::PublishP9IOcclusionDepthObjectIdResult(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary,
	std::string* errorMessage) {
	if (!mConfig.enabled) {
		return false;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiOcclusionDepthObjectId";
	if (!ExportP9IOcclusionDepthObjectIdRuntimeArtifact(mConfig, mSessionId, request, summary, &result, errorMessage)) {
		AiRuntimeP9IOcclusionDepthObjectIdSummary failed = summary;
		failed.accepted = false;
		failed.status = "Failed";
		if (failed.errorCode.empty()) {
			failed.errorCode = "p9i_occlusion_depth_objectid_artifact_write_failed";
		}
		failed.message = errorMessage && !errorMessage->empty()
			? *errorMessage
			: "P9I occlusion depth/objectId artifact export failed.";
		result.status = AiRuntimeResultStatus::Failed;
		result.message = failed.message;
		result.errorCode = failed.errorCode;
		result.payloadJson = BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(failed.errorCode);
		result.metricsJson = BuildRejectedP9IOcclusionDepthObjectIdMetricsJson();
		PublishResultAndArchive(result);
		return false;
	}
	PublishResultAndArchive(result);
	return true;
}

void AiRuntimeHost::PublishP9IOcclusionDepthObjectIdFailure(
	const AiRuntimeP8RPlusRoiAttributionRequest& request,
	const std::string& errorCode,
	const std::string& message) {
	if (!mConfig.enabled) {
		return;
	}
	AiRuntimeCommandResult result = {};
	result.id = request.commandId;
	result.requestId = request.requestId;
	result.correlationId = request.correlationId;
	result.domain = "Render";
	result.tool = "diagnoseRoiOcclusionDepthObjectId";
	result.status = AiRuntimeResultStatus::Failed;
	result.message = message;
	result.errorCode = errorCode.empty() ? "p9i_occlusion_depth_objectid_failed" : errorCode;
	result.payloadJson = BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(result.errorCode);
	result.metricsJson = BuildRejectedP9IOcclusionDepthObjectIdMetricsJson();
	PublishResultAndArchive(result);
}

bool AiRuntimeHost::ExportP9IScreenBoxProjectionTimingArtifact(
	const std::string& requestId,
	const std::string& timingJson,
	std::string* artifactPathOut,
	std::string* errorMessage) const {
	if (!mConfig.enabled) {
		if (errorMessage) {
			*errorMessage = "AI Runtime is disabled.";
		}
		return false;
	}
	const std::string safeRequestId = SanitizeArtifactPathToken(requestId.empty()
		? "p9i_screenbox_projection_timing"
		: requestId);
	const std::filesystem::path bundleDirectory =
		std::filesystem::path(mConfig.artifactDirectory) /
		kP9IScreenBoxProjectionTimingPrefix /
		std::to_string(mSessionId) /
		safeRequestId;

	std::error_code ec;
	std::filesystem::create_directories(bundleDirectory, ec);
	if (ec) {
		if (errorMessage) {
			*errorMessage = "Unable to create P9I screen-box timing artifact directory.";
		}
		return false;
	}

	const std::filesystem::path timingFile = bundleDirectory / "screenbox_timing.json";
	const std::string timingText = timingJson.empty() || timingJson.back() == '\n'
		? timingJson
		: timingJson + "\n";
	if (!WriteTextArtifactFile(timingFile, timingText, errorMessage)) {
		return false;
	}
	std::string timingSha256;
	if (!ComputeFileSha256(timingFile, &timingSha256)) {
		if (errorMessage) {
			*errorMessage = "Unable to hash P9I screen-box timing artifact.";
		}
		return false;
	}

	const std::string artifactPath = BuildP9IScreenBoxProjectionTimingArtifactPath(mConfig, mSessionId, safeRequestId);
	std::ostringstream resultJson;
	resultJson << "{"
		<< "\"schema\":\"ai.runtime.p9i_screenbox_projection_timing.result.v1\""
		<< ",\"status\":\"ScreenBoxProjectionTimingJsonWritten\""
		<< ",\"requestId\":\"" << EscapeJson(safeRequestId) << "\""
		<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
		<< ",\"screenboxTimingPath\":\"" << EscapeJson(artifactPath + "/screenbox_timing.json") << "\""
		<< ",\"screenboxTimingSha256\":\"" << EscapeJson(timingSha256) << "\""
		<< ",\"claimBoundary\":{\"trueOcclusionClaimed\":false,\"concreteOccluderAttributionClaimed\":false}"
		<< "}\n";
	if (!WriteTextArtifactFile(bundleDirectory / "result.json", resultJson.str(), errorMessage)) {
		return false;
	}
	std::string resultSha256;
	ComputeFileSha256(bundleDirectory / "result.json", &resultSha256);

	std::ostringstream manifest;
	manifest << "{"
		<< "\"schema\":\"ai.runtime.p9i_screenbox_projection_timing_bundle\""
		<< ",\"version\":\"0.1\""
		<< ",\"sessionId\":" << mSessionId
		<< ",\"requestId\":\"" << EscapeJson(safeRequestId) << "\""
		<< ",\"artifactKind\":\"p9i_screenbox_projection_timing_instrumentation_skeleton\""
		<< ",\"artifactPath\":\"" << EscapeJson(artifactPath) << "\""
		<< ",\"files\":{\"screenboxTiming\":\"screenbox_timing.json\",\"result\":\"result.json\",\"manifest\":\"manifest.json\"}"
		<< ",\"hashes\":{\"screenboxTimingSha256\":\"" << EscapeJson(timingSha256)
		<< "\",\"resultSha256\":\"" << EscapeJson(resultSha256) << "\"}"
		<< ",\"limits\":{\"defaultOff\":true,\"requestDriven\":true,\"devOnly\":true,\"canonicalRoiReplacement\":false,\"sourceBundleMutation\":false,\"runtimeMutation\":false,\"trueOcclusionClaimed\":false}"
		<< "}\n";
	if (!WriteTextArtifactFile(bundleDirectory / "manifest.json", manifest.str(), errorMessage)) {
		return false;
	}
	if (artifactPathOut) {
		*artifactPathOut = artifactPath;
	}
	return true;
}

size_t AiRuntimeHost::ProcessReadOnlyCommands(
	size_t maxTraceEvents,
	const EffectsLiveBoundsSnapshot* vfxLiveBoundsSnapshot,
	const AiVfxProjectionContext* vfxProjectionContext) {
	if (!mConfig.enabled || mCommands.empty()) {
		return 0;
	}
	size_t processed = 0;
	std::deque<AiRuntimeCommandRequest> deferred;
	while (!mCommands.empty()) {
		const AiRuntimeCommandRequest request = mCommands.front();
		mCommands.pop_front();
		const AiReadOnlyCommandValidation validation = ValidateReadOnlyCommandRequest(request);
		if (!validation.handled) {
			deferred.push_back(request);
			continue;
		}

		AiRuntimeCommandResult result = {};
		result.id = request.id;
		result.domain = request.domain;
		result.tool = request.tool;
		if (!validation.valid) {
			result.status = AiRuntimeResultStatus::Rejected;
			result.message = validation.rejectionMessage;
			result.errorCode = validation.errorCode;
			result.payloadJson = validation.rejectedPayloadJson.empty() ? "{}" : validation.rejectedPayloadJson;
			result.metricsJson = validation.rejectedMetricsJson.empty() ? "{}" : validation.rejectedMetricsJson;
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.dataChanges) {
			const auto changes = GetDataChanges(validation.dataChangeQuery);
			result.status = AiRuntimeResultStatus::Ok;
			result.message = "Returned scoped data changes; inspect status, coverage and continuity before drawing conclusions.";
			result.payloadJson = changes.ToJson();
			result.metricsJson = "{\"dataChangeQueryAvailable\":true,\"eventCount\":" + std::to_string(changes.events.size())
				+ ",\"completeEngineCoverage\":false,\"runtimeMutation\":false}";
			PublishResultAndArchive(result);
			++processed;
			continue;
		}
		if (validation.dataTextEvidence) {
			const auto evidence = GetDataTextEvidence(validation.dataTextReadQuery.evidenceId, validation.dataTextReadQuery.maxBytes);
			result.status = AiRuntimeResultStatus::Ok;
			result.message = "Returned verified text evidence lookup; inspect available and reason, not just command completion.";
			result.payloadJson = evidence.ToJson();
			result.metricsJson = std::string("{\"textEvidenceAvailable\":") + (evidence.status == "available" ? "true" : "false")
				+ ",\"runtimeMutation\":false}";
			PublishResultAndArchive(result);
			++processed;
			continue;
		}
		if (validation.runtimeDomainMaturity) {
			const bool archiveWritten = ExportDomainMaturityRegistryArchive();
			result.status = archiveWritten ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
			result.message = archiveWritten
				? "Returned AI runtime domain maturity registry."
				: "Domain maturity registry export failed.";
			result.errorCode = archiveWritten ? "" : "domain_maturity_registry_export_failed";
			result.artifactPath = archiveWritten ? "Res/AiBridge/Pipeline/domain_maturity_registry.json" : "";
			std::ostringstream payload;
			payload << "{\"schema\":\"ai.runtime.domain_maturity_result\""
				<< ",\"status\":\"" << (archiveWritten ? "Ok" : "Failed") << "\""
				<< ",\"artifactPath\":\"" << EscapeJson(result.artifactPath) << "\""
				<< ",\"domainCount\":" << mDomainMaturityRegistry.GetRecords().size()
				<< ",\"records\":" << mDomainMaturityRegistry.BuildRecordsJson()
				<< ",\"limitations\":["
				<< "\"This registry describes current domain maturity; it does not enable new transports or mutation paths.\","
				<< "\"Production remote MCP/HTTP/WebSocket command execution remains disabled.\""
				<< "]"
				<< "}";
			result.payloadJson = payload.str();
			result.metricsJson = "{\"domainMaturityAvailable\":" + std::string(archiveWritten ? "true" : "false")
				+ ",\"domainCount\":" + std::to_string(mDomainMaturityRegistry.GetRecords().size())
				+ ",\"productionRemoteAllowed\":false"
				+ ",\"sourceBundleMutation\":false"
				+ ",\"canonicalRoiReplacement\":false"
				+ ",\"runtimeMutation\":false"
				+ ",\"noImplicitLatest\":true"
				+ ",\"boundedScans\":true}";
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.vfxContext) {
			const AiVfxSidecarRoiEvidence sidecarRoiEvidence = BuildSidecarRoiEvidence(validation);
			const AiVfxContextBuildResult build = BuildAiVfxContextSummaryJsonFromFile(validation.sourcePath.c_str(), vfxLiveBoundsSnapshot, vfxProjectionContext, &sidecarRoiEvidence);
			result.status = build.ok ? AiRuntimeResultStatus::Ok : AiRuntimeResultStatus::Failed;
			result.message = build.message;
			result.errorCode = build.ok ? "" : "vfx_context_build_failed";
			result.payloadJson = build.ok
				? "{\"context\":" + build.contextJson + "}"
				: "{\"sourcePath\":\"" + EscapeJson(build.sourcePath) + "\",\"context\":null}";
			result.metricsJson = "{\"contextBuilt\":" + std::string(build.ok ? "true" : "false")
				+ ",\"emitterCount\":" + std::to_string(build.emitterCount)
				+ ",\"parameterCount\":" + std::to_string(build.parameterCount)
				+ ",\"warningCount\":" + std::to_string(build.warningCount)
				+ ",\"errorCount\":" + std::to_string(build.errorCount)
				+ ",\"liveBoundsAvailable\":" + std::string(build.liveBoundsAvailable ? "true" : "false")
				+ ",\"liveBoundsEmitterCount\":" + std::to_string(build.liveBoundsEmitterCount)
				+ ",\"liveBoundsActiveParticles\":" + std::to_string(build.liveBoundsActiveParticles)
				+ ",\"liveBoundsSequence\":" + std::to_string(build.liveBoundsSequence)
				+ ",\"projectedBoundsAvailable\":" + std::string(build.projectedBoundsAvailable ? "true" : "false")
				+ ",\"projectedBoundsEmitterCount\":" + std::to_string(build.projectedBoundsEmitterCount)
				+ ",\"projectedBoundsProjectedEmitterCount\":" + std::to_string(build.projectedBoundsProjectedEmitterCount)
				+ ",\"sidecarRoiSupplementalAvailable\":" + std::string(build.sidecarRoiSupplementalAvailable ? "true" : "false")
				+ ",\"sidecarRoiSemantic\":" + std::string(build.sidecarRoiSemantic ? "true" : "false")
				+ ",\"sidecarRoiHeuristicFallback\":" + std::string(build.sidecarRoiHeuristicFallback ? "true" : "false")
				+ ",\"sidecarRoiHashPinned\":" + std::string(build.sidecarRoiHashPinned ? "true" : "false")
				+ ",\"sidecarRoiErrorCode\":\"" + EscapeJson(build.sidecarRoiErrorCode) + "\""
				+ ",\"sourceBundleMutation\":" + std::string(build.sidecarRoiSourceBundleMutation ? "true" : "false")
				+ ",\"canonicalRoiReplacement\":" + std::string(build.sidecarRoiCanonicalReplacement ? "true" : "false")
				+ "}";
			if (build.ok) {
				AiRuntimeCommandResult artifactResult = result;
				artifactResult.artifactPath = BuildVfxContextBundleArtifactPath(mConfig, mSessionId, request.id);
				artifactResult.payloadJson = "{\"contextPath\":\"context.json\"}";
				std::string artifactError;
				if (ExportVfxContextBundleArtifact(mConfig, mSessionId, request, validation.sourcePath, build, artifactResult, &artifactError)) {
					result = artifactResult;
				}
				else {
					result.status = AiRuntimeResultStatus::Failed;
					result.message = artifactError.empty() ? "VFX context bundle export failed." : artifactError;
					result.errorCode = "vfx_context_bundle_write_failed";
					result.artifactPath = artifactResult.artifactPath;
					result.payloadJson = "{\"sourcePath\":\"" + EscapeJson(build.sourcePath) + "\",\"context\":null}";
				}
			}
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.renderRoiOcclusionDepthObjectId) {
			std::string artifactError;
			if (!ExportP9IOcclusionDepthObjectIdSkeletonArtifact(mConfig, mSessionId, request, validation, &result, &artifactError)) {
				result.status = AiRuntimeResultStatus::Failed;
				result.message = artifactError.empty() ? "P9I occlusion depth/objectId probe skeleton artifact export failed." : artifactError;
				result.errorCode = "p9i_occlusion_depth_objectid_probe_artifact_write_failed";
				result.payloadJson = BuildRejectedP9IOcclusionDepthObjectIdPayloadJson(result.errorCode);
				result.metricsJson = BuildRejectedP9IOcclusionDepthObjectIdMetricsJson();
			}
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.renderRoiLightingColor) {
			std::string artifactError;
			if (!ExportP8RPlusLightingColorSkeletonArtifact(mConfig, mSessionId, request, validation, &result, &artifactError)) {
				result.status = AiRuntimeResultStatus::Failed;
				result.message = artifactError.empty() ? "P8R+ lighting/color diagnosis skeleton artifact export failed." : artifactError;
				result.errorCode = "p8r_plus_lighting_color_diagnosis_artifact_write_failed";
				result.payloadJson = BuildRejectedP8RPlusLightingColorPayloadJson(result.errorCode);
				result.metricsJson = BuildRejectedP8RPlusLightingColorMetricsJson();
			}
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.renderRoiAttribution) {
			std::string artifactError;
			if (!ExportP8RPlusRoiAttributionSkeletonArtifact(mConfig, mSessionId, request, validation, &result, &artifactError)) {
				result.status = AiRuntimeResultStatus::Failed;
				result.message = artifactError.empty() ? "P8R+ ROI attribution skeleton artifact export failed." : artifactError;
				result.errorCode = "p8r_plus_roi_attribution_artifact_write_failed";
				result.payloadJson = BuildRejectedP8RPlusRoiPayloadJson(result.errorCode);
				result.metricsJson = BuildRejectedP8RPlusRoiMetricsJson();
			}
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		if (validation.renderFeatureSummary) {
			result.status = AiRuntimeResultStatus::Ok;
			result.message = validation.p3RuntimeGpuExecutionRequested
				? "Prepared P3 minimal runtime execution skeleton sidecar feature JSON."
				: "Prepared P3 no-GPU feature request/result skeleton summary.";
			if (validation.p3RuntimeGpuExecutionRequested) {
				std::string artifactError;
				if (!ExportP3FeatureSummaryArtifact(mConfig, mSessionId, request, validation, &result, &artifactError)) {
					result.status = AiRuntimeResultStatus::Failed;
					result.message = artifactError.empty() ? "P3 feature summary artifact export failed." : artifactError;
					result.errorCode = "p3_feature_summary_artifact_write_failed";
					result.payloadJson = BuildRejectedP3PayloadJson(result.errorCode);
					result.metricsJson = BuildRejectedP3MetricsJson();
				}
			}
			else {
				result.payloadJson = BuildP3FeatureSummaryPayloadJson(validation);
				result.metricsJson = BuildP3FeatureSummaryMetricsJson(validation);
			}
			PublishResultAndArchive(result);
			++processed;
			continue;
		}

		const std::vector<AiRuntimeTraceEvent> events = GetRecentTraceEvents(maxTraceEvents);
		std::ostringstream payload;
		payload << "{\"events\":[";
		for (size_t i = 0; i < events.size(); ++i) {
			AppendTraceEventJson(payload, events[i]);
			if (i + 1 < events.size()) {
				payload << ',';
			}
		}
		payload << "]}";

		result.status = AiRuntimeResultStatus::Ok;
		result.message = "Returned recent AI runtime trace events.";
		result.payloadJson = payload.str();
		result.metricsJson = "{\"eventCount\":" + std::to_string(events.size()) + "}";
		PublishResultAndArchive(result);
		++processed;
	}
	mCommands.swap(deferred);
	return processed;
}

size_t AiRuntimeHost::ProcessReadOnlyDiagnosticCommands(
	size_t maxTraceEvents,
	const EffectsLiveBoundsSnapshot* vfxLiveBoundsSnapshot,
	const AiVfxProjectionContext* vfxProjectionContext) {
	return ProcessReadOnlyCommands(maxTraceEvents, vfxLiveBoundsSnapshot, vfxProjectionContext);
}

void AiRuntimeHost::PublishResult(const AiRuntimeCommandResult& result) {
	if (!mConfig.enabled) {
		return;
	}
	mResults.push_back(result);
	while (mResults.size() > mMaxResults) {
		mResults.pop_front();
	}
}

void AiRuntimeHost::PublishResultAndArchive(const AiRuntimeCommandResult& result) {
	AiRuntimeCommandResult enriched = result;
	if (const AiRequestLifecycleRecord* record = FindLifecycleRecord(result.id)) {
		if (enriched.requestId.empty()) {
			enriched.requestId = record->requestId;
		}
		if (enriched.correlationId.empty()) {
			enriched.correlationId = record->correlationId;
		}
	}
	RecordLifecycleResult(enriched);
	PublishResult(enriched);
	ExportResultArchive(enriched);
	AiLifecycleRequestView view = RuntimeLifecycleViewFromResult(enriched);
	if (const AiRequestLifecycleRecord* record = FindLifecycleRecord(enriched.id)) {
		view.lifecycleSequence = record->sequence;
		view.createdAtUnixMs = record->createdAtUnixMs;
		view.timeoutBudgetMs = record->timeoutBudgetMs;
		view.timeoutAtUnixMs = record->timeoutAtUnixMs;
		view.requestId = record->requestId;
		view.correlationId = record->correlationId;
		view.domain = record->domain;
		view.toolOrCommand = record->toolOrCommand;
		view.source = record->source;
		view.accessLevel = record->accessLevel.empty() ? view.accessLevel : record->accessLevel;
		view.humanApprovalRequired = record->humanApprovalRequired;
		view.runtimeMutation = record->runtimeMutation;
		view.debugMutationCommands = record->debugMutationCommands;
		view.localFileBridge = record->localFileBridge;
	}
	mLifecycleController.CloseRequest(
		view,
		RuntimeFinalStateFromResult(enriched),
		enriched.message,
		ResultStatusName(enriched.status),
		enriched.errorCode,
		RuntimeSemanticLayersForResult(enriched),
		RuntimeEvidenceRefsForResult(enriched),
		RuntimeResultRefsForResult(enriched),
		RuntimeArtifactRefsForResult(enriched),
		RuntimeAttributionForResult(enriched),
		RuntimeMissingEvidenceForResult(enriched),
		RuntimeSafetyDecisionForResult(enriched));
}

std::vector<AiRuntimeCommandResult> AiRuntimeHost::ConsumeResults() {
	std::vector<AiRuntimeCommandResult> out;
	out.reserve(mResults.size());
	while (!mResults.empty()) {
		out.push_back(mResults.front());
		mResults.pop_front();
	}
	return out;
}

bool AiRuntimeHost::IsAccessAllowed(AiRuntimeAccessLevel requested) const {
	return AccessRank(requested) <= AccessRank(mConfig.maxAccess);
}
