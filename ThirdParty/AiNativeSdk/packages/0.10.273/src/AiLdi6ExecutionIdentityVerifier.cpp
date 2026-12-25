#include "AiLdi6ExecutionIdentityVerifier.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <vector>

namespace {
	constexpr std::size_t kMaxManifestBytes = 1024 * 1024;
	constexpr std::size_t kMaxDecisionBytes = 256 * 1024;
	constexpr std::size_t kMaxInventoryBytes = 1024 * 1024;
	constexpr std::size_t kMaxRuntimeConfigBytes = 512 * 1024;
	constexpr std::size_t kMaxAcceptanceProfileBytes = 512 * 1024;
	constexpr std::size_t kMaxStringLength = 4096;

	std::filesystem::path VerificationIoPath(
		const std::filesystem::path& source) {
#if defined(_WIN32)
		std::error_code error;
		std::filesystem::path path = source.is_absolute()
			? source
			: std::filesystem::absolute(source, error);
		if (error) path = source;
		path = path.lexically_normal();
		const std::wstring wide = path.wstring();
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

	struct JsonValue {
		enum class Type { Null, Bool, Number, String, Array, Object };
		Type type = Type::Null;
		bool boolean = false;
		double number = 0.0;
		std::string string;
		std::vector<JsonValue> array;
		std::map<std::string, JsonValue> object;

		const JsonValue* Find(const char* key) const {
			if (type != Type::Object || key == nullptr) return nullptr;
			const auto found = object.find(key);
			return found == object.end() ? nullptr : &found->second;
		}
	};

	class JsonParser {
	public:
		explicit JsonParser(const std::string& text) : mText(text) {}

		bool Parse(JsonValue& outValue, std::string& outError) {
			SkipSpace();
			if (!ParseValue(0, outValue)) {
				outError = mError.empty() ? "invalid_json" : mError;
				return false;
			}
			SkipSpace();
			if (mPosition != mText.size()) {
				SetError("trailing_json_content");
				outError = mError;
				return false;
			}
			return true;
		}

	private:
		const std::string& mText;
		std::size_t mPosition = 0;
		std::string mError;

		void SetError(const char* reason) {
			if (mError.empty()) {
				mError = std::string(reason ? reason : "invalid_json") + "_at_" + std::to_string(mPosition);
			}
		}

		void SkipSpace() {
			while (mPosition < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPosition]);
				if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
				++mPosition;
			}
		}

		bool ConsumeLiteral(const char* literal) {
			const std::string value(literal ? literal : "");
			if (mText.compare(mPosition, value.size(), value) != 0) return false;
			mPosition += value.size();
			return true;
		}

		bool ParseValue(std::size_t depth, JsonValue& outValue) {
			if (depth > 40) { SetError("json_depth_exceeded"); return false; }
			SkipSpace();
			if (mPosition >= mText.size()) { SetError("unexpected_json_end"); return false; }
			const char c = mText[mPosition];
			if (c == '{') return ParseObject(depth + 1, outValue);
			if (c == '[') return ParseArray(depth + 1, outValue);
			if (c == '"') { outValue.type = JsonValue::Type::String; return ParseString(outValue.string); }
			if (c == 't' && ConsumeLiteral("true")) { outValue.type = JsonValue::Type::Bool; outValue.boolean = true; return true; }
			if (c == 'f' && ConsumeLiteral("false")) { outValue.type = JsonValue::Type::Bool; outValue.boolean = false; return true; }
			if (c == 'n' && ConsumeLiteral("null")) { outValue.type = JsonValue::Type::Null; return true; }
			return ParseNumber(outValue);
		}

		bool ParseString(std::string& outString) {
			if (mPosition >= mText.size() || mText[mPosition] != '"') { SetError("expected_json_string"); return false; }
			++mPosition;
			std::string value;
			while (mPosition < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPosition++]);
				if (c == '"') { outString = std::move(value); return true; }
				if (c < 0x20) { SetError("json_control_character"); return false; }
				if (c != '\\') { value.push_back(static_cast<char>(c)); continue; }
				if (mPosition >= mText.size()) { SetError("unterminated_json_escape"); return false; }
				const char escaped = mText[mPosition++];
				switch (escaped) {
				case '"': value.push_back('"'); break;
				case '\\': value.push_back('\\'); break;
				case '/': value.push_back('/'); break;
				case 'b': value.push_back('\b'); break;
				case 'f': value.push_back('\f'); break;
				case 'n': value.push_back('\n'); break;
				case 'r': value.push_back('\r'); break;
				case 't': value.push_back('\t'); break;
				case 'u': {
					if (mPosition + 4 > mText.size()) { SetError("invalid_unicode_escape"); return false; }
					std::uint32_t codePoint = 0;
					for (int index = 0; index < 4; ++index) {
						const char h = mText[mPosition++];
						codePoint <<= 4;
						if (h >= '0' && h <= '9') codePoint |= static_cast<std::uint32_t>(h - '0');
						else if (h >= 'a' && h <= 'f') codePoint |= static_cast<std::uint32_t>(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F') codePoint |= static_cast<std::uint32_t>(h - 'A' + 10);
						else { SetError("invalid_unicode_escape"); return false; }
					}
					if (codePoint <= 0x7f) value.push_back(static_cast<char>(codePoint));
					else if (codePoint <= 0x7ff) {
						value.push_back(static_cast<char>(0xc0 | ((codePoint >> 6) & 0x1f)));
						value.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
					}
					else {
						value.push_back(static_cast<char>(0xe0 | ((codePoint >> 12) & 0x0f)));
						value.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f)));
						value.push_back(static_cast<char>(0x80 | (codePoint & 0x3f)));
					}
					break;
				}
				default: SetError("unsupported_json_escape"); return false;
				}
			}
			SetError("unterminated_json_string");
			return false;
		}

		bool ParseNumber(JsonValue& outValue) {
			const std::size_t begin = mPosition;
			if (mPosition < mText.size() && mText[mPosition] == '-') ++mPosition;
			if (mPosition >= mText.size()) { SetError("invalid_json_number"); return false; }
			if (mText[mPosition] == '0') ++mPosition;
			else if (mText[mPosition] >= '1' && mText[mPosition] <= '9') {
				while (mPosition < mText.size() && mText[mPosition] >= '0' && mText[mPosition] <= '9') ++mPosition;
			}
			else { SetError("invalid_json_number"); return false; }
			if (mPosition < mText.size() && mText[mPosition] == '.') {
				++mPosition;
				const std::size_t fractionBegin = mPosition;
				while (mPosition < mText.size() && mText[mPosition] >= '0' && mText[mPosition] <= '9') ++mPosition;
				if (mPosition == fractionBegin) { SetError("invalid_json_fraction"); return false; }
			}
			if (mPosition < mText.size() && (mText[mPosition] == 'e' || mText[mPosition] == 'E')) {
				++mPosition;
				if (mPosition < mText.size() && (mText[mPosition] == '+' || mText[mPosition] == '-')) ++mPosition;
				const std::size_t exponentBegin = mPosition;
				while (mPosition < mText.size() && mText[mPosition] >= '0' && mText[mPosition] <= '9') ++mPosition;
				if (mPosition == exponentBegin) { SetError("invalid_json_exponent"); return false; }
			}
			errno = 0;
			const std::string token = mText.substr(begin, mPosition - begin);
			char* end = nullptr;
			const double value = std::strtod(token.c_str(), &end);
			if (!end || *end != '\0' || errno == ERANGE || !std::isfinite(value)) {
				SetError("invalid_json_number");
				return false;
			}
			outValue.type = JsonValue::Type::Number;
			outValue.number = value;
			return true;
		}

		bool ParseArray(std::size_t depth, JsonValue& outValue) {
			++mPosition;
			outValue.type = JsonValue::Type::Array;
			SkipSpace();
			if (mPosition < mText.size() && mText[mPosition] == ']') { ++mPosition; return true; }
			while (mPosition < mText.size()) {
				JsonValue item;
				if (!ParseValue(depth, item)) return false;
				outValue.array.push_back(std::move(item));
				if (outValue.array.size() > 4096) { SetError("json_array_too_large"); return false; }
				SkipSpace();
				if (mPosition < mText.size() && mText[mPosition] == ']') { ++mPosition; return true; }
				if (mPosition >= mText.size() || mText[mPosition] != ',') { SetError("expected_array_comma"); return false; }
				++mPosition;
			}
			SetError("unterminated_json_array");
			return false;
		}

		bool ParseObject(std::size_t depth, JsonValue& outValue) {
			++mPosition;
			outValue.type = JsonValue::Type::Object;
			SkipSpace();
			if (mPosition < mText.size() && mText[mPosition] == '}') { ++mPosition; return true; }
			while (mPosition < mText.size()) {
				SkipSpace();
				std::string key;
				if (!ParseString(key)) return false;
				if (outValue.object.find(key) != outValue.object.end()) { SetError("duplicate_json_key"); return false; }
				SkipSpace();
				if (mPosition >= mText.size() || mText[mPosition] != ':') { SetError("expected_object_colon"); return false; }
				++mPosition;
				JsonValue value;
				if (!ParseValue(depth, value)) return false;
				outValue.object.emplace(std::move(key), std::move(value));
				SkipSpace();
				if (mPosition < mText.size() && mText[mPosition] == '}') { ++mPosition; return true; }
				if (mPosition >= mText.size() || mText[mPosition] != ',') { SetError("expected_object_comma"); return false; }
				++mPosition;
			}
			SetError("unterminated_json_object");
			return false;
		}
	};

	std::string LowerAscii(std::string value) {
		std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
			return static_cast<char>(std::tolower(c));
		});
		return value;
	}

	bool EqualHash(const std::string& a, const std::string& b) {
		return AiLdi6IsLowerHexSha256(LowerAscii(a)) && LowerAscii(a) == LowerAscii(b);
	}

	bool IsSafeToken(const std::string& value) {
		if (value.empty() || value.size() > 160) return false;
		for (const unsigned char c : value) {
			if (!std::isalnum(c) && c != '-' && c != '_' && c != '.') return false;
		}
		return true;
	}

	std::string NormalizeRelativePath(std::string value) {
		std::replace(value.begin(), value.end(), '\\', '/');
		while (value.rfind("./", 0) == 0) value.erase(0, 2);
		return value;
	}

	bool HasLatestSegment(const std::string& value) {
		const std::string path = LowerAscii(NormalizeRelativePath(value));
		return path == "latest" || path.rfind("latest/", 0) == 0 ||
			path.find("/latest/") != std::string::npos ||
			(path.size() > 7 && path.compare(path.size() - 7, 7, "/latest") == 0);
	}

	bool IsSafeProjectRelativePath(const std::string& value) {
		const std::string path = NormalizeRelativePath(value);
		if (path.empty() || path.size() > 1024 || path.front() == '/' || path.find(':') != std::string::npos ||
			path.find("..") != std::string::npos || HasLatestSegment(path)) return false;
		return true;
	}

	bool PathWithinRoot(const std::filesystem::path& root, const std::filesystem::path& path) {
		const std::string rootText = LowerAscii(root.lexically_normal().generic_string());
		const std::string pathText = LowerAscii(path.lexically_normal().generic_string());
		return pathText == rootText ||
			(pathText.size() > rootText.size() && pathText.compare(0, rootText.size(), rootText) == 0 &&
			 pathText[rootText.size()] == '/');
	}

	bool ResolveProjectPath(
		const std::filesystem::path& projectRoot,
		const std::filesystem::path& relativeBase,
		const std::string& reference,
		std::filesystem::path& outPath) {
		if (!IsSafeProjectRelativePath(reference)) return false;
		const std::string normalized = NormalizeRelativePath(reference);
		const bool explicitlyProjectRelative = normalized.rfind("AiNative/", 0) == 0 ||
			normalized.rfind("x64/", 0) == 0 || normalized.find('/') != std::string::npos;
		outPath = (explicitlyProjectRelative
			? projectRoot / std::filesystem::path(normalized)
			: relativeBase / std::filesystem::path(normalized)).lexically_normal();
		return PathWithinRoot(projectRoot, outPath);
	}

	bool ReadTextFile(const std::filesystem::path& path, std::size_t maxBytes, std::string& outText) {
		std::error_code ec;
		const std::uintmax_t size = std::filesystem::file_size(path, ec);
		if (ec || size > maxBytes) return false;
		std::ifstream stream(path, std::ios::in | std::ios::binary);
		if (!stream) return false;
		std::ostringstream text;
		text << stream.rdbuf();
		outText = text.str();
		return static_cast<bool>(stream) || stream.eof();
	}

	bool ParseJsonFile(
		const std::filesystem::path& path,
		std::size_t maxBytes,
		JsonValue& outJson,
		std::string& outText,
		std::string& outReasonCode) {
		if (!ReadTextFile(path, maxBytes, outText)) {
			outReasonCode = "pinned_json_read_failed";
			return false;
		}
		std::string parseError;
		if (!JsonParser(outText).Parse(outJson, parseError) || outJson.type != JsonValue::Type::Object) {
			outReasonCode = "pinned_json_parse_failed_" + parseError;
			return false;
		}
		return true;
	}

	bool GetString(const JsonValue& object, const char* key, std::string& outValue, bool allowEmpty = false) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::String || value->string.size() > kMaxStringLength ||
			(!allowEmpty && value->string.empty())) return false;
		outValue = value->string;
		return true;
	}

	bool GetBool(const JsonValue& object, const char* key, bool& outValue) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Bool) return false;
		outValue = value->boolean;
		return true;
	}

	bool GetNumber(const JsonValue& object, const char* key, double& outValue) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Number || !std::isfinite(value->number)) return false;
		outValue = value->number;
		return true;
	}

	const JsonValue* GetObject(const JsonValue& object, const char* key) {
		const JsonValue* value = object.Find(key);
		return value && value->type == JsonValue::Type::Object ? value : nullptr;
	}

	const JsonValue* GetArray(const JsonValue& object, const char* key) {
		const JsonValue* value = object.Find(key);
		return value && value->type == JsonValue::Type::Array ? value : nullptr;
	}

	AiLdi6ExecutionIdentityVerificationResult Fail(const std::string& reasonCode) {
		AiLdi6ExecutionIdentityVerificationResult result;
		result.reasonCode = reasonCode;
		return result;
	}

	bool VerifyPinnedFile(
		const std::filesystem::path& projectRoot,
		const std::filesystem::path& relativeBase,
		const std::string& reference,
		const std::string& expectedSha256,
		std::filesystem::path& outPath,
		std::string& outReasonCode) {
		if (!AiLdi6IsLowerHexSha256(expectedSha256) ||
			!ResolveProjectPath(projectRoot, relativeBase, reference, outPath)) {
			outReasonCode = "pinned_file_reference_or_hash_invalid";
			return false;
		}
		std::string actualSha256;
		if (!AiLdi6ComputeFileSha256(outPath, actualSha256) || !EqualHash(actualSha256, expectedSha256)) {
			outReasonCode = "pinned_file_sha256_mismatch";
			return false;
		}
		return true;
	}

	bool LoadApprovedDecision(
		const std::filesystem::path& projectRoot,
		const std::string& reference,
		const std::string& sha256,
		const char* expectedScope,
		JsonValue& outDecision,
		std::string& outReasonCode) {
		std::filesystem::path path;
		if (!VerifyPinnedFile(projectRoot, projectRoot, reference, sha256, path, outReasonCode)) return false;
		std::string decisionText;
		if (!ParseJsonFile(path, kMaxDecisionBytes, outDecision, decisionText, outReasonCode)) return false;
		std::string value;
		if (!GetString(outDecision, "decision", value) || value != "approved" ||
			!GetString(outDecision, "decisionScope", value) || value != expectedScope) {
			outReasonCode = "approved_decision_scope_or_value_invalid";
			return false;
		}
		return true;
	}

	bool ReadStringArray(const JsonValue& object, const char* key, std::vector<std::string>& outValues) {
		const JsonValue* array = GetArray(object, key);
		if (!array || array->array.size() > 128) return false;
		for (const JsonValue& item : array->array) {
			if (item.type != JsonValue::Type::String || item.string.empty() || item.string.size() > kMaxStringLength) return false;
			outValues.push_back(item.string);
		}
		return true;
	}

	bool ReadFloat3(const JsonValue& object, const char* key, DirectX::XMFLOAT3& outValue) {
		const JsonValue* value = GetObject(object, key);
		double x = 0.0, y = 0.0, z = 0.0;
		if (!value || !GetNumber(*value, "x", x) || !GetNumber(*value, "y", y) || !GetNumber(*value, "z", z)) return false;
		outValue = { static_cast<float>(x), static_cast<float>(y), static_cast<float>(z) };
		return std::isfinite(outValue.x) && std::isfinite(outValue.y) && std::isfinite(outValue.z);
	}

	bool ReadPointArray(const JsonValue& object, const char* key, std::vector<DirectX::XMFLOAT3>& outPoints, bool required) {
		const JsonValue* array = GetArray(object, key);
		if (!array) return !required;
		if (array->array.empty() || array->array.size() > 64) return false;
		for (const JsonValue& item : array->array) {
			if (item.type != JsonValue::Type::Array || item.array.size() != 3) return false;
			DirectX::XMFLOAT3 point = {};
			float* values[3] = { &point.x, &point.y, &point.z };
			for (std::size_t index = 0; index < 3; ++index) {
				if (item.array[index].type != JsonValue::Type::Number || !std::isfinite(item.array[index].number)) return false;
				*values[index] = static_cast<float>(item.array[index].number);
			}
			outPoints.push_back(point);
		}
		return true;
	}

	std::string ComputeControlSubjectSetSha256(const JsonValue& subjects, std::string& outReasonCode) {
		std::ostringstream canonical;
		bool first = true;
		for (const JsonValue& subject : subjects.array) {
			std::string kind, id, artifactSha256, bindingSha256, objectSetSha256;
			if (subject.type != JsonValue::Type::Object || !GetString(subject, "subjectKind", kind)) {
				outReasonCode = "control_subject_set_entry_invalid";
				return {};
			}
			if (kind != "control") continue;
			if (!GetString(subject, "subjectId", id) || !GetString(subject, "subjectArtifactSha256", artifactSha256) ||
				!GetString(subject, "bindingDefinitionSha256", bindingSha256) ||
				!GetString(subject, "temporaryObjectSetSha256", objectSetSha256) ||
				!IsSafeToken(id) || !AiLdi6IsLowerHexSha256(artifactSha256) ||
				!AiLdi6IsLowerHexSha256(bindingSha256) || !AiLdi6IsLowerHexSha256(objectSetSha256)) {
				outReasonCode = "control_subject_set_entry_invalid";
				return {};
			}
			if (!first) canonical << '\n';
			first = false;
			canonical << id << '|' << artifactSha256 << '|' << bindingSha256 << '|' << objectSetSha256;
		}
		if (first) {
			outReasonCode = "control_subject_set_empty";
			return {};
		}
		return AiLdi6Sha256Text(canonical.str());
	}

	bool ReadPin(const JsonValue& pins, const char* name, std::string& outValue) {
		return GetString(pins, name, outValue);
	}

	bool VerifyInventoryAndSourceSet(
		const std::filesystem::path& projectRoot,
		const std::filesystem::path& sourceLockDirectory,
		const JsonValue& sourceLockPins,
		std::string& outSourceSetSha256,
		std::string& outReasonCode) {
		std::string inventoryRef, inventorySha256, expectedSourceSetSha256;
		if (!ReadPin(sourceLockPins, "runtimeAdapterInventoryRef", inventoryRef) ||
			!ReadPin(sourceLockPins, "runtimeAdapterInventorySha256", inventorySha256) ||
			!ReadPin(sourceLockPins, "runtimeAdapterSourceSetSha256", expectedSourceSetSha256)) {
			outReasonCode = "source_lock_inventory_pins_missing";
			return false;
		}
		std::filesystem::path inventoryPath;
		if (!VerifyPinnedFile(projectRoot, sourceLockDirectory, inventoryRef, inventorySha256, inventoryPath, outReasonCode)) return false;
		JsonValue inventory;
		std::string inventoryText;
		if (!ParseJsonFile(inventoryPath, kMaxInventoryBytes, inventory, inventoryText, outReasonCode)) return false;
		std::string declaredAggregate;
		const JsonValue* entries = GetArray(inventory, "sourceEntries");
		if (!GetString(inventory, "runtimeAdapterSourceSetSha256", declaredAggregate) ||
			!AiLdi6IsLowerHexSha256(declaredAggregate) || !entries || entries->array.empty() || entries->array.size() > 64) {
			outReasonCode = "source_inventory_content_invalid";
			return false;
		}
		std::ostringstream canonical;
		for (std::size_t index = 0; index < entries->array.size(); ++index) {
			const JsonValue& entry = entries->array[index];
			std::string sourceRef, sourceSha256;
			if (entry.type != JsonValue::Type::Object ||
				!GetString(entry, "path", sourceRef) || !GetString(entry, "sha256", sourceSha256) ||
				!IsSafeProjectRelativePath(sourceRef) || !AiLdi6IsLowerHexSha256(sourceSha256)) {
				outReasonCode = "source_inventory_entry_invalid";
				return false;
			}
			std::filesystem::path sourcePath;
			if (!ResolveProjectPath(projectRoot, projectRoot, sourceRef, sourcePath)) {
				outReasonCode = "source_inventory_path_invalid";
				return false;
			}
			std::string actualSourceSha256;
			if (!AiLdi6ComputeFileSha256(sourcePath, actualSourceSha256) || !EqualHash(actualSourceSha256, sourceSha256)) {
				outReasonCode = "source_inventory_file_sha256_mismatch";
				return false;
			}
			if (index != 0) canonical << '\n';
			canonical << NormalizeRelativePath(sourceRef) << '|' << LowerAscii(sourceSha256);
		}
		outSourceSetSha256 = AiLdi6Sha256Text(canonical.str());
		if (!EqualHash(outSourceSetSha256, declaredAggregate) || !EqualHash(outSourceSetSha256, expectedSourceSetSha256)) {
			outReasonCode = "source_set_aggregate_sha256_mismatch";
			return false;
		}
		return true;
	}

	bool ParseControlExecutionProfile(
		const JsonValue& profile,
		const std::string& expectedSchema,
		AiLdi6VerifiedControlExecutionProfile& outProfile,
		std::string& outReasonCode) {
		outProfile = {};
		std::string schema;
		const JsonValue* player = GetObject(profile, "playerControllerProfile");
		const JsonValue* stable = GetObject(profile, "stableSupport");
		const JsonValue* stall = GetObject(profile, "stall");
		const JsonValue* checkpoint = GetObject(profile, "checkpoint");
		const JsonValue* timeout = GetObject(profile, "timeout");
		const JsonValue* sampling = GetObject(profile, "sampling");
		const JsonValue* repetition = GetObject(profile, "repetition");
		double sampleFrequencyHz = 0.0;
		double samplingFixedTimeStepSeconds = 0.0;
		double repetitionFixedTimeStepSeconds = 0.0;
		double minimumSupportedSampleCount = 0.0;
		double desiredHorizontalSpeed = 0.0;
		double checkpointRadius = 0.0;
		if (!GetString(profile, "schema", schema) || schema != expectedSchema ||
			!player || !stable || !stall || !checkpoint || !timeout || !sampling || !repetition ||
			!GetNumber(*sampling, "sampleFrequencyHz", sampleFrequencyHz) ||
			!GetNumber(*sampling, "fixedTimeStepSeconds", samplingFixedTimeStepSeconds) ||
			!GetNumber(*repetition, "fixedTimeStepSeconds", repetitionFixedTimeStepSeconds) ||
			!GetNumber(*player, "desiredHorizontalSpeedMetersPerSecond", desiredHorizontalSpeed) ||
			!GetNumber(*checkpoint, "acceptanceRadiusMeters", checkpointRadius) ||
			!GetNumber(*stall, "stallDurationThresholdSeconds", outProfile.stallDurationSeconds) ||
			!GetNumber(*stall, "horizontalSpeedBelowMetersPerSecond", outProfile.stallSpeedThreshold) ||
			!GetNumber(*stall, "distanceProgressThresholdMeters", outProfile.stallProgressThreshold) ||
			!GetNumber(*timeout, "maximumRunDurationSeconds", outProfile.timeoutSeconds) ||
			!GetNumber(*stable, "minimumSupportedSampleCount", minimumSupportedSampleCount) ||
			!GetNumber(*stable, "minimumContinuousSupportDurationSeconds", outProfile.minimumContinuousSupportDuration) ||
			!GetBool(*stable, "supportBodyIdentityRequired", outProfile.supportBodyIdentityRequired) ||
			!GetBool(*stable, "activeContactRequired", outProfile.activeContactRequired)) {
			outReasonCode = "acceptance_profile_content_or_schema_invalid";
			return false;
		}
		if (sampleFrequencyHz <= 0.0 || sampleFrequencyHz > 1000.0 ||
			samplingFixedTimeStepSeconds <= 0.0 || repetitionFixedTimeStepSeconds <= 0.0 ||
			std::abs(samplingFixedTimeStepSeconds - repetitionFixedTimeStepSeconds) > 1.0e-9 ||
			desiredHorizontalSpeed <= 0.0 || checkpointRadius <= 0.0 ||
			outProfile.stallDurationSeconds <= 0.0 || outProfile.stallSpeedThreshold < 0.0 ||
			outProfile.stallProgressThreshold < 0.0 || outProfile.timeoutSeconds <= 0.0 ||
			minimumSupportedSampleCount < 1.0 || minimumSupportedSampleCount > 100000.0 ||
			std::floor(minimumSupportedSampleCount) != minimumSupportedSampleCount ||
			outProfile.minimumContinuousSupportDuration < 0.0) {
			outReasonCode = "acceptance_profile_threshold_out_of_range";
			return false;
		}
		outProfile.fixedTimeStepSeconds = samplingFixedTimeStepSeconds;
		outProfile.evidenceSampleIntervalSeconds = 1.0 / sampleFrequencyHz;
		outProfile.desiredHorizontalSpeed = static_cast<float>(desiredHorizontalSpeed);
		outProfile.checkpointRadius = static_cast<float>(checkpointRadius);
		outProfile.minimumSupportedSampleCount = static_cast<std::size_t>(minimumSupportedSampleCount);
		if (!(std::isfinite(outProfile.fixedTimeStepSeconds) &&
			std::isfinite(outProfile.evidenceSampleIntervalSeconds) &&
			outProfile.fixedTimeStepSeconds <= outProfile.evidenceSampleIntervalSeconds &&
			std::isfinite(outProfile.desiredHorizontalSpeed) &&
			std::isfinite(outProfile.checkpointRadius))) {
			outReasonCode = "acceptance_profile_derived_threshold_invalid";
			return false;
		}
		return true;
	}
}

std::string AiLdi6Sha256Text(const std::string& text) {
	static constexpr std::uint32_t k[64] = {
		0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
		0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
		0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
		0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
		0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
		0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
		0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
		0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
	};
	auto rotateLeft = [](std::uint32_t value, int shift) {
		return (value << shift) | (value >> (32 - shift));
	};
	std::uint32_t h[8] = { 0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u };
	std::vector<std::uint8_t> padded(text.begin(), text.end());
	const std::uint64_t bitLength = static_cast<std::uint64_t>(padded.size()) * 8ull;
	padded.push_back(0x80u);
	while ((padded.size() % 64) != 56) padded.push_back(0u);
	for (int index = 7; index >= 0; --index) padded.push_back(static_cast<std::uint8_t>((bitLength >> (index * 8)) & 0xffu));
	for (std::size_t offset = 0; offset < padded.size(); offset += 64) {
		std::uint32_t words[64] = {};
		for (std::size_t index = 0; index < 16; ++index) {
			const std::size_t position = offset + index * 4;
			words[index] = (static_cast<std::uint32_t>(padded[position]) << 24) |
				(static_cast<std::uint32_t>(padded[position + 1]) << 16) |
				(static_cast<std::uint32_t>(padded[position + 2]) << 8) |
				static_cast<std::uint32_t>(padded[position + 3]);
		}
		for (std::size_t index = 16; index < 64; ++index) {
			const std::uint32_t s0 = rotateLeft(words[index - 15], 25) ^ rotateLeft(words[index - 15], 14) ^ (words[index - 15] >> 3);
			const std::uint32_t s1 = rotateLeft(words[index - 2], 15) ^ rotateLeft(words[index - 2], 13) ^ (words[index - 2] >> 10);
			words[index] = words[index - 16] + s0 + words[index - 7] + s1;
		}
		std::uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
		for (std::size_t index = 0; index < 64; ++index) {
			const std::uint32_t s1 = rotateLeft(e,26)^rotateLeft(e,21)^rotateLeft(e,7);
			const std::uint32_t choose = (e&f)^((~e)&g);
			const std::uint32_t t1 = hh+s1+choose+k[index]+words[index];
			const std::uint32_t s0 = rotateLeft(a,30)^rotateLeft(a,19)^rotateLeft(a,10);
			const std::uint32_t majority = (a&b)^(a&c)^(b&c);
			const std::uint32_t t2 = s0+majority;
			hh=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
		}
		h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
	}
	std::ostringstream output;
	output << std::nouppercase << std::hex << std::setfill('0');
	for (const std::uint32_t value : h) output << std::setw(8) << value;
	return output.str();
}

bool AiLdi6ComputeFileSha256(const std::filesystem::path& path, std::string& outSha256) {
	std::ifstream stream(
		VerificationIoPath(path),
		std::ios::in | std::ios::binary);
	if (!stream) return false;
	const std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
	if (!stream.eof() && !stream) return false;
	outSha256 = AiLdi6Sha256Text(bytes);
	return true;
}

bool AiLdi6IsLowerHexSha256(const std::string& value) {
	if (value.size() != 64) return false;
	for (const char c : value) {
		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
	}
	return true;
}

AiLdi6ExecutionIdentityVerificationResult AiLdi6VerifyExecutionIdentity(
	const AiLdi6ExecutionIdentityVerificationRequest& request) {
	std::error_code ec;
	const std::filesystem::path projectRoot = std::filesystem::weakly_canonical(request.projectRoot, ec);
	if (ec || projectRoot.empty() || !AiLdi6IsLowerHexSha256(request.manifestSha256)) {
		return Fail("execution_identity_request_invalid");
	}
	std::filesystem::path manifestPath;
	std::string reasonCode;
	if (!VerifyPinnedFile(projectRoot, projectRoot, request.manifestRef, request.manifestSha256, manifestPath, reasonCode)) {
		return Fail("execution_identity_manifest_" + reasonCode);
	}
	JsonValue manifest;
	std::string manifestText;
	if (!ParseJsonFile(manifestPath, kMaxManifestBytes, manifest, manifestText, reasonCode)) {
		return Fail("execution_identity_manifest_" + reasonCode);
	}
	std::string schema, manifestKind, runIdentityId, testRunId, exactEvidenceDirectory;
	bool immutable = false;
	if (!GetString(manifest, "schema", schema) || schema != "ai.native.level_design.ldi6a.execution_identity.v1" ||
		!GetString(manifest, "manifestKind", manifestKind) || manifestKind != "executionIdentityManifest" ||
		!GetString(manifest, "runIdentityId", runIdentityId) || runIdentityId.rfind("LDI6A-EXEC-", 0) != 0 || !IsSafeToken(runIdentityId) ||
		!GetString(manifest, "testRunId", testRunId) || !IsSafeToken(testRunId) ||
		!GetString(manifest, "exactEvidenceDirectory", exactEvidenceDirectory) ||
		!GetBool(manifest, "immutable", immutable) || !immutable) {
		return Fail("execution_identity_manifest_identity_invalid");
	}
	const std::string normalizedEvidenceDirectory = NormalizeRelativePath(exactEvidenceDirectory);
	const std::string evidencePrefix = "AiNative/Outputs/reports/level_design_gameplay_traversal_runtime_v1/";
	if (!IsSafeProjectRelativePath(normalizedEvidenceDirectory) || normalizedEvidenceDirectory.rfind(evidencePrefix, 0) != 0 ||
		normalizedEvidenceDirectory.substr(evidencePrefix.size()) != testRunId) {
		return Fail("execution_identity_exact_evidence_directory_invalid");
	}
	const std::filesystem::path exactEvidencePath = (projectRoot / std::filesystem::path(normalizedEvidenceDirectory)).lexically_normal();
	if (!PathWithinRoot(projectRoot, exactEvidencePath) || std::filesystem::exists(exactEvidencePath, ec)) {
		return Fail(ec ? "execution_identity_evidence_directory_probe_failed" : "execution_identity_existing_evidence_directory_rejected");
	}

	std::string sourceLockRef, sourceLockSha256, sourceReviewRef, sourceReviewSha256, firstRuntimeRef, firstRuntimeSha256;
	if (!GetString(manifest, "sourceLockManifestRef", sourceLockRef) ||
		!GetString(manifest, "sourceLockManifestSha256", sourceLockSha256) ||
		!GetString(manifest, "sourceReviewApprovedDecisionRef", sourceReviewRef) ||
		!GetString(manifest, "sourceReviewApprovedDecisionSha256", sourceReviewSha256) ||
		!GetString(manifest, "firstRuntimeExecutionApprovedDecisionRef", firstRuntimeRef) ||
		!GetString(manifest, "firstRuntimeExecutionApprovedDecisionSha256", firstRuntimeSha256)) {
		return Fail("execution_identity_required_approval_pins_missing");
	}
	std::filesystem::path sourceLockPath;
	if (!VerifyPinnedFile(projectRoot, projectRoot, sourceLockRef, sourceLockSha256, sourceLockPath, reasonCode)) {
		return Fail("execution_identity_source_lock_" + reasonCode);
	}
	JsonValue sourceLock;
	std::string sourceLockText;
	if (!ParseJsonFile(sourceLockPath, kMaxManifestBytes, sourceLock, sourceLockText, reasonCode)) {
		return Fail("execution_identity_source_lock_" + reasonCode);
	}
	std::string value;
	bool flag = false;
	if (!GetString(sourceLock, "manifestKind", value) || value != "sourceLockManifest" ||
		!GetBool(sourceLock, "immutable", flag) || !flag ||
		!GetBool(sourceLock, "authorizesRuntimeExecution", flag) || flag ||
		!GetBool(sourceLock, "authorizesRuntimeEvidenceWrite", flag) || flag) {
		return Fail("execution_identity_source_lock_lifecycle_invalid");
	}
	const JsonValue* executionPins = GetObject(manifest, "pins");
	const JsonValue* sourceLockPins = GetObject(sourceLock, "pins");
	const JsonValue* authorization = GetObject(manifest, "authorizationState");
	const JsonValue* humanDecisionContract = GetObject(sourceLock, "futureHumanDecisionContract");
	if (!executionPins || !sourceLockPins || !authorization || !humanDecisionContract) {
		return Fail("execution_identity_required_objects_missing");
	}
	std::string sourceReviewApprovedDecisionScope;
	std::string firstRuntimeApprovedDecisionScope;
	if (!GetString(*humanDecisionContract, "sourceReviewApprovedDecisionScope", sourceReviewApprovedDecisionScope) ||
		!GetString(*humanDecisionContract, "firstRuntimeApprovedDecisionScope", firstRuntimeApprovedDecisionScope) ||
		sourceReviewApprovedDecisionScope == "ldi_6a_runtime_adapter_execution_gate_source_human_review" ||
		sourceReviewApprovedDecisionScope == "ldi_6a_controls_execution_source_final_human_review") {
		return Fail("execution_identity_source_lock_human_decision_scope_contract_invalid");
	}
	JsonValue sourceReviewDecision;
	JsonValue firstRuntimeDecision;
	if (!LoadApprovedDecision(projectRoot, sourceReviewRef, sourceReviewSha256,
		sourceReviewApprovedDecisionScope.c_str(), sourceReviewDecision, reasonCode)) {
		return Fail("execution_identity_source_review_" + reasonCode);
	}
	if (!LoadApprovedDecision(projectRoot, firstRuntimeRef, firstRuntimeSha256,
		firstRuntimeApprovedDecisionScope.c_str(), firstRuntimeDecision, reasonCode)) {
		return Fail("execution_identity_first_runtime_" + reasonCode);
	}

	std::string computedSourceSetSha256;
	if (!VerifyInventoryAndSourceSet(projectRoot, sourceLockPath.parent_path(), *sourceLockPins, computedSourceSetSha256, reasonCode)) {
		return Fail("execution_identity_" + reasonCode);
	}

	for (const char* pinName : {
		"runtimeBuildRef", "runtimeBuildSha256", "runtimeExecutableRef", "runtimeExecutableSha256",
		"runtimeAdapterSourceSetSha256", "runtimeConfigRef", "runtimeConfigSha256", "temporaryBindingPlanSha256",
		"controlSubjectSetSha256", "acceptanceProfilesRef", "acceptanceProfilesSha256" }) {
		std::string executionValue, sourceValue;
		if (!ReadPin(*executionPins, pinName, executionValue) || !ReadPin(*sourceLockPins, pinName, sourceValue) || executionValue != sourceValue) {
			return Fail(std::string("execution_identity_pin_mismatch_") + pinName);
		}
	}
	std::string sourceSetSha256;
	if (!ReadPin(*executionPins, "runtimeAdapterSourceSetSha256", sourceSetSha256) ||
		!EqualHash(sourceSetSha256, computedSourceSetSha256)) {
		return Fail("execution_identity_source_set_pin_mismatch");
	}
	std::string runnerSourceSetSha256;
	const bool runnerSourceSetPinRequired = ReadPin(*sourceLockPins, "runnerSourceSetSha256", runnerSourceSetSha256);
	if (runnerSourceSetPinRequired) {
		std::string executionRunnerSourceSetSha256;
		if (!ReadPin(*executionPins, "runnerSourceSetSha256", executionRunnerSourceSetSha256) ||
			!EqualHash(executionRunnerSourceSetSha256, runnerSourceSetSha256)) {
			return Fail("execution_identity_runner_source_set_pin_mismatch");
		}
	}
	for (const std::pair<const char*, const char*> pin : {
		std::pair<const char*, const char*>{"runtimeBuildRef", "runtimeBuildSha256"},
		{"runtimeExecutableRef", "runtimeExecutableSha256"} }) {
		std::string reference, sha256;
		std::filesystem::path verifiedPath;
		if (!ReadPin(*executionPins, pin.first, reference) || !ReadPin(*executionPins, pin.second, sha256) ||
			!VerifyPinnedFile(projectRoot, projectRoot, reference, sha256, verifiedPath, reasonCode)) {
			return Fail(std::string("execution_identity_") + pin.first + "_verification_failed");
		}
	}
	std::string runtimeConfigRef, runtimeConfigSha256;
	std::filesystem::path runtimeConfigPath;
	if (!ReadPin(*executionPins, "runtimeConfigRef", runtimeConfigRef) ||
		!ReadPin(*executionPins, "runtimeConfigSha256", runtimeConfigSha256) ||
		!VerifyPinnedFile(projectRoot, sourceLockPath.parent_path(), runtimeConfigRef, runtimeConfigSha256, runtimeConfigPath, reasonCode)) {
		return Fail("execution_identity_runtime_config_verification_failed");
	}
	std::string expectedRuntimeConfigSchema;
	JsonValue runtimeConfig;
	std::string runtimeConfigText;
	if (!ReadPin(*sourceLockPins, "runtimeConfigSchema", expectedRuntimeConfigSchema) ||
		!ParseJsonFile(runtimeConfigPath, kMaxRuntimeConfigBytes, runtimeConfig, runtimeConfigText, reasonCode) ||
		!GetString(runtimeConfig, "schema", value) ||
		value != expectedRuntimeConfigSchema) {
		return Fail("execution_identity_runtime_config_content_invalid");
	}
	std::string acceptanceProfilesRef, acceptanceProfilesSha256, expectedAcceptanceProfilesSchema;
	std::filesystem::path acceptanceProfilesPath;
	if (!ReadPin(*executionPins, "acceptanceProfilesRef", acceptanceProfilesRef) ||
		!ReadPin(*executionPins, "acceptanceProfilesSha256", acceptanceProfilesSha256) ||
		!ReadPin(*sourceLockPins, "acceptanceProfilesSchema", expectedAcceptanceProfilesSchema) ||
		!VerifyPinnedFile(projectRoot, projectRoot, acceptanceProfilesRef, acceptanceProfilesSha256,
			acceptanceProfilesPath, reasonCode)) {
		return Fail("execution_identity_acceptance_profile_verification_failed");
	}
	JsonValue acceptanceProfiles;
	std::string acceptanceProfilesText;
	AiLdi6VerifiedControlExecutionProfile controlExecutionProfile;
	if (!ParseJsonFile(acceptanceProfilesPath, kMaxAcceptanceProfileBytes, acceptanceProfiles,
		acceptanceProfilesText, reasonCode) ||
		!ParseControlExecutionProfile(acceptanceProfiles, expectedAcceptanceProfilesSchema,
			controlExecutionProfile, reasonCode)) {
		return Fail("execution_identity_" + reasonCode);
	}

	bool runtimeAdapterExecutionAuthorized = false;
	bool runtimeEvidenceWriteAuthorized = false;
	bool runtimeValidationAuthorized = false;
	bool firstRuntimeExecutionAuthorized = false;
	bool controlsExecutionAuthorized = false;
	bool realCasesExecutionAuthorized = false;
	bool productionWriteAuthorized = false;
	if (!GetBool(*authorization, "runtimeAdapterExecutionAuthorized", runtimeAdapterExecutionAuthorized) || !runtimeAdapterExecutionAuthorized ||
		!GetBool(*authorization, "runtimeEvidenceWriteAuthorized", runtimeEvidenceWriteAuthorized) || !runtimeEvidenceWriteAuthorized ||
		!GetBool(*authorization, "runtimeValidationAuthorized", runtimeValidationAuthorized) || !runtimeValidationAuthorized ||
		!GetBool(*authorization, "firstRuntimeExecutionAuthorized", firstRuntimeExecutionAuthorized) || !firstRuntimeExecutionAuthorized ||
		!GetBool(*authorization, "controlsExecutionAuthorized", controlsExecutionAuthorized) || !controlsExecutionAuthorized ||
		!GetBool(*authorization, "realCasesExecutionAuthorized", realCasesExecutionAuthorized) || realCasesExecutionAuthorized ||
		!GetBool(*authorization, "productionWriteAuthorized", productionWriteAuthorized) || productionWriteAuthorized) {
		return Fail("execution_identity_authorization_state_invalid");
	}

	const JsonValue* executionSubjects = GetArray(manifest, "subjectBindings");
	const JsonValue* sourceSubjects = GetArray(sourceLock, "subjectBindings");
	if (!executionSubjects || !sourceSubjects || executionSubjects->array.empty() || executionSubjects->array.size() > 12) {
		return Fail("execution_identity_subject_bindings_invalid");
	}
	std::vector<AiLdi6ExecutionSubjectBinding> subjectBindings;
	std::set<std::string> subjectKeys;
	for (const JsonValue& subject : executionSubjects->array) {
		AiLdi6ExecutionSubjectBinding binding;
		if (subject.type != JsonValue::Type::Object ||
			!GetString(subject, "subjectKind", binding.subjectKind) ||
			!GetString(subject, "subjectId", binding.subjectId) ||
			!GetString(subject, "subjectArtifactRef", binding.subjectArtifactRef) ||
			!GetString(subject, "subjectArtifactSha256", binding.subjectArtifactSha256) ||
			!GetString(subject, "subjectContainerRef", binding.subjectContainerRef) ||
			!GetString(subject, "subjectContainerSha256", binding.subjectContainerSha256) ||
			!GetString(subject, "sourceSceneArtifactRef", binding.sourceSceneArtifactRef) ||
			!GetString(subject, "sourceSceneArtifactSha256", binding.sourceSceneArtifactSha256) ||
			!GetString(subject, "bindingDefinitionSha256", binding.bindingDefinitionSha256) ||
			!GetString(subject, "frozenSourceSceneSha256", binding.frozenSourceSceneSha256) ||
			!GetString(subject, "temporaryObjectSetSha256", binding.temporaryObjectSetSha256) ||
			(binding.subjectKind != "control" && binding.subjectKind != "real_case") ||
			!IsSafeToken(binding.subjectId) || !AiLdi6IsLowerHexSha256(binding.subjectArtifactSha256) ||
			!AiLdi6IsLowerHexSha256(binding.subjectContainerSha256) ||
			!AiLdi6IsLowerHexSha256(binding.sourceSceneArtifactSha256) ||
			!AiLdi6IsLowerHexSha256(binding.bindingDefinitionSha256) ||
			!AiLdi6IsLowerHexSha256(binding.frozenSourceSceneSha256) ||
			!AiLdi6IsLowerHexSha256(binding.temporaryObjectSetSha256)) {
			return Fail("execution_identity_subject_binding_content_invalid");
		}
		std::filesystem::path verifiedSubjectContainerPath;
		const std::size_t subjectFragment = binding.subjectArtifactRef.find('#');
		const std::string subjectArtifactContainerRef = subjectFragment == std::string::npos
			? binding.subjectArtifactRef
			: binding.subjectArtifactRef.substr(0, subjectFragment);
		if (NormalizeRelativePath(subjectArtifactContainerRef) != NormalizeRelativePath(binding.subjectContainerRef)) {
			return Fail("execution_identity_subject_artifact_container_mismatch");
		}
		if (!VerifyPinnedFile(projectRoot, projectRoot,
			binding.subjectContainerRef, binding.subjectContainerSha256,
			verifiedSubjectContainerPath, reasonCode)) {
			return Fail("execution_identity_subject_container_verification_failed");
		}
		std::filesystem::path verifiedSourceScenePath;
		if (!VerifyPinnedFile(projectRoot, projectRoot,
			binding.sourceSceneArtifactRef, binding.sourceSceneArtifactSha256,
			verifiedSourceScenePath, reasonCode) ||
			!EqualHash(binding.sourceSceneArtifactSha256, binding.frozenSourceSceneSha256)) {
			return Fail("execution_identity_actual_source_scene_verification_failed");
		}
		if (binding.subjectKind == "real_case" && !realCasesExecutionAuthorized) {
			return Fail("execution_identity_contains_unauthorized_real_case_subject");
		}
		const std::string key = binding.subjectKind + "|" + binding.subjectId;
		if (!subjectKeys.insert(key).second) return Fail("execution_identity_duplicate_subject_binding");
		bool matchedSourceBinding = false;
		for (const JsonValue& sourceSubject : sourceSubjects->array) {
			if (sourceSubject.type != JsonValue::Type::Object) continue;
			std::string sourceKind, sourceId, sourceRef, sourceSha256;
			std::string sourceContainerRef, sourceContainerSha256;
			std::string sourceSceneArtifactRef, sourceSceneArtifactSha256;
			std::string sourceBindingDefinitionSha256, sourceTemporaryObjectSetSha256;
			if (!GetString(sourceSubject, "subjectKind", sourceKind) || !GetString(sourceSubject, "subjectId", sourceId) ||
				sourceKind != binding.subjectKind || sourceId != binding.subjectId) continue;
			if (!GetString(sourceSubject, "subjectArtifactRef", sourceRef) ||
				!GetString(sourceSubject, "subjectArtifactSha256", sourceSha256) ||
				!GetString(sourceSubject, "subjectContainerRef", sourceContainerRef) ||
				!GetString(sourceSubject, "subjectContainerSha256", sourceContainerSha256) ||
				!GetString(sourceSubject, "sourceSceneArtifactRef", sourceSceneArtifactRef) ||
				!GetString(sourceSubject, "sourceSceneArtifactSha256", sourceSceneArtifactSha256) ||
				!GetString(sourceSubject, "bindingDefinitionSha256", sourceBindingDefinitionSha256) ||
				!GetString(sourceSubject, "temporaryObjectSetSha256", sourceTemporaryObjectSetSha256) ||
				sourceRef != binding.subjectArtifactRef || !EqualHash(sourceSha256, binding.subjectArtifactSha256) ||
				sourceContainerRef != binding.subjectContainerRef ||
				!EqualHash(sourceContainerSha256, binding.subjectContainerSha256) ||
				sourceSceneArtifactRef != binding.sourceSceneArtifactRef ||
				!EqualHash(sourceSceneArtifactSha256, binding.sourceSceneArtifactSha256) ||
				!EqualHash(sourceBindingDefinitionSha256, binding.bindingDefinitionSha256) ||
				!EqualHash(sourceTemporaryObjectSetSha256, binding.temporaryObjectSetSha256)) {
				return Fail("execution_identity_subject_binding_source_lock_mismatch");
			}
			matchedSourceBinding = true;
			break;
		}
		if (!matchedSourceBinding) return Fail("execution_identity_subject_not_in_source_lock");
		subjectBindings.push_back(std::move(binding));
	}
	if (subjectBindings.empty() ||
		std::none_of(subjectBindings.begin(), subjectBindings.end(), [](const AiLdi6ExecutionSubjectBinding& binding) {
			return binding.subjectKind == "control";
		})) {
		return Fail("execution_identity_no_control_subject_authorized");
	}

	const std::string controlSubjectSetSha256 = ComputeControlSubjectSetSha256(*sourceSubjects, reasonCode);
	std::string executionControlSubjectSetSha256;
	if (controlSubjectSetSha256.empty() ||
		!ReadPin(*executionPins, "controlSubjectSetSha256", executionControlSubjectSetSha256) ||
		!EqualHash(controlSubjectSetSha256, executionControlSubjectSetSha256)) {
		return Fail("execution_identity_control_subject_set_pin_mismatch");
	}

	std::string reviewedSourceLockRef, reviewedSourceLockSha256, reviewedSourceSetSha256, reviewedRuntimeConfigSha256;
	bool sourceHumanReviewed = false;
	if (!GetBool(sourceReviewDecision, "runtimeAdapterSourceHumanReviewed", sourceHumanReviewed) || !sourceHumanReviewed ||
		!GetString(sourceReviewDecision, "reviewedSourceLockManifestRef", reviewedSourceLockRef) ||
		!GetString(sourceReviewDecision, "reviewedSourceLockManifestSha256", reviewedSourceLockSha256) ||
		!GetString(sourceReviewDecision, "reviewedRuntimeAdapterSourceSetSha256", reviewedSourceSetSha256) ||
		!GetString(sourceReviewDecision, "reviewedRuntimeConfigSha256", reviewedRuntimeConfigSha256) ||
		NormalizeRelativePath(reviewedSourceLockRef) != NormalizeRelativePath(sourceLockRef) ||
		!EqualHash(reviewedSourceLockSha256, sourceLockSha256) ||
		!EqualHash(reviewedSourceSetSha256, sourceSetSha256) ||
		!EqualHash(reviewedRuntimeConfigSha256, runtimeConfigSha256)) {
		return Fail("execution_identity_source_review_decision_not_bound_to_current_source_lock");
	}
	if (runnerSourceSetPinRequired) {
		std::string reviewedRunnerSourceSetSha256;
		bool bootstrapDiagnosticsSourceHumanReviewed = false;
		if (!GetBool(sourceReviewDecision, "bootstrapDiagnosticsSourceHumanReviewed", bootstrapDiagnosticsSourceHumanReviewed) ||
			!bootstrapDiagnosticsSourceHumanReviewed ||
			!GetString(sourceReviewDecision, "reviewedRunnerSourceSetSha256", reviewedRunnerSourceSetSha256) ||
			!EqualHash(reviewedRunnerSourceSetSha256, runnerSourceSetSha256)) {
			return Fail("execution_identity_source_review_decision_not_bound_to_current_runner_source_set");
		}
	}

	std::string approvedSourceLockSha256, approvedSourceReviewDecisionSha256, approvedControlSubjectSetSha256;
	if (!GetString(firstRuntimeDecision, "approvedSourceLockManifestSha256", approvedSourceLockSha256) ||
		!GetString(firstRuntimeDecision, "approvedSourceReviewDecisionSha256", approvedSourceReviewDecisionSha256) ||
		!GetString(firstRuntimeDecision, "approvedControlSubjectSetSha256", approvedControlSubjectSetSha256) ||
		!EqualHash(approvedSourceLockSha256, sourceLockSha256) ||
		!EqualHash(approvedSourceReviewDecisionSha256, sourceReviewSha256) ||
		!EqualHash(approvedControlSubjectSetSha256, controlSubjectSetSha256)) {
		return Fail("execution_identity_first_runtime_decision_not_bound_to_current_source_review");
	}
	for (const std::pair<const char*, bool> expected : {
		std::pair<const char*, bool>{"runtimeAdapterExecutionAuthorized", true},
		{"runtimeEvidenceWriteAuthorized", true}, {"runtimeValidationAuthorized", true},
		{"firstRuntimeExecutionAuthorized", true}, {"controlsExecutionAuthorized", true},
		{"realCasesExecutionAuthorized", false}, {"productionWriteAuthorized", false} }) {
		bool decisionValue = false;
		bool manifestValue = false;
		if (!GetBool(firstRuntimeDecision, expected.first, decisionValue) || decisionValue != expected.second ||
			!GetBool(*authorization, expected.first, manifestValue) || manifestValue != decisionValue) {
			return Fail(std::string("execution_identity_authorization_not_exactly_approved_") + expected.first);
		}
	}

	AiLdi6ExecutionIdentityVerificationResult result;
	result.verified = true;
	result.reasonCode = "execution_identity_verified_controls_only";
	result.context.verified = true;
	result.context.runtimeAdapterExecutionAuthorized = runtimeAdapterExecutionAuthorized;
	result.context.runtimeEvidenceWriteAuthorized = runtimeEvidenceWriteAuthorized;
	result.context.runtimeValidationAuthorized = runtimeValidationAuthorized;
	result.context.firstRuntimeExecutionAuthorized = firstRuntimeExecutionAuthorized;
	result.context.controlsExecutionAuthorized = controlsExecutionAuthorized;
	result.context.realCasesExecutionAuthorized = realCasesExecutionAuthorized;
	result.context.productionWriteAuthorized = productionWriteAuthorized;
	result.context.projectRoot = projectRoot;
	result.context.runIdentityId = runIdentityId;
	result.context.runIdentityManifestRef = NormalizeRelativePath(request.manifestRef);
	result.context.runIdentityManifestSha256 = LowerAscii(request.manifestSha256);
	result.context.sourceLockManifestRef = NormalizeRelativePath(sourceLockRef);
	result.context.sourceLockManifestSha256 = LowerAscii(sourceLockSha256);
	result.context.sourceReviewApprovedDecisionRef = NormalizeRelativePath(sourceReviewRef);
	result.context.sourceReviewApprovedDecisionSha256 = LowerAscii(sourceReviewSha256);
	result.context.firstRuntimeExecutionApprovedDecisionRef = NormalizeRelativePath(firstRuntimeRef);
	result.context.firstRuntimeExecutionApprovedDecisionSha256 = LowerAscii(firstRuntimeSha256);
	result.context.runtimeAdapterSourceSetSha256 = LowerAscii(sourceSetSha256);
	result.context.runnerSourceSetSha256 = LowerAscii(runnerSourceSetSha256);
	result.context.runtimeConfigRef = NormalizeRelativePath(runtimeConfigRef);
	result.context.runtimeConfigSha256 = LowerAscii(runtimeConfigSha256);
	result.context.acceptanceProfilesRef = NormalizeRelativePath(acceptanceProfilesRef);
	result.context.acceptanceProfilesSha256 = LowerAscii(acceptanceProfilesSha256);
	result.context.controlExecutionProfile = controlExecutionProfile;
	result.context.testRunId = testRunId;
	result.context.exactEvidenceDirectory = normalizedEvidenceDirectory;
	result.context.subjectBindings = std::move(subjectBindings);
	return result;
}

bool AiLdi6LoadVerifiedControlDefinition(
	const AiLdi6VerifiedExecutionContext& context,
	const std::string& controlId,
	AiLdi6VerifiedControlDefinition& outDefinition,
	std::string& outReasonCode) {
	outDefinition = {};
	outReasonCode.clear();
	if (!context.verified || !IsSafeToken(controlId) || context.realCasesExecutionAuthorized ||
		!context.controlsExecutionAuthorized || context.productionWriteAuthorized) {
		outReasonCode = "verified_control_definition_context_invalid";
		return false;
	}
	const auto bindingIt = std::find_if(
		context.subjectBindings.begin(), context.subjectBindings.end(),
		[&controlId](const AiLdi6ExecutionSubjectBinding& binding) {
			return binding.subjectKind == "control" && binding.subjectId == controlId;
		});
	if (bindingIt == context.subjectBindings.end()) {
		outReasonCode = "verified_control_subject_not_bound";
		return false;
	}
	const AiLdi6ExecutionSubjectBinding& binding = *bindingIt;

	std::filesystem::path sourceLockPath;
	if (!ResolveProjectPath(context.projectRoot, context.projectRoot, context.sourceLockManifestRef, sourceLockPath)) {
		outReasonCode = "verified_control_source_lock_path_invalid";
		return false;
	}
	std::filesystem::path runtimeConfigPath;
	if (!VerifyPinnedFile(context.projectRoot, sourceLockPath.parent_path(), context.runtimeConfigRef,
		context.runtimeConfigSha256, runtimeConfigPath, outReasonCode)) {
		outReasonCode = "verified_control_runtime_config_" + outReasonCode;
		return false;
	}
	JsonValue runtimeConfig;
	std::string runtimeConfigText;
	if (!ParseJsonFile(runtimeConfigPath, kMaxRuntimeConfigBytes, runtimeConfig, runtimeConfigText, outReasonCode)) return false;
	const JsonValue* definitions = GetArray(runtimeConfig, "controlTemporaryBindingDefinitions");
	const JsonValue* selectedDefinition = nullptr;
	if (!definitions) {
		outReasonCode = "verified_control_binding_definitions_missing";
		return false;
	}
	for (const JsonValue& definition : definitions->array) {
		std::string id;
		if (definition.type == JsonValue::Type::Object && GetString(definition, "controlId", id) && id == controlId) {
			selectedDefinition = &definition;
			break;
		}
	}
	if (!selectedDefinition ||
		!GetString(*selectedDefinition, "bindingDefinitionSha256", outDefinition.bindingDefinitionSha256) ||
		!GetString(*selectedDefinition, "temporaryObjectSetSha256", outDefinition.temporaryObjectSetSha256) ||
		!EqualHash(outDefinition.bindingDefinitionSha256, binding.bindingDefinitionSha256) ||
		!EqualHash(outDefinition.temporaryObjectSetSha256, binding.temporaryObjectSetSha256)) {
		outReasonCode = "verified_control_binding_definition_not_pinned";
		return false;
	}
	const JsonValue* objects = GetArray(*selectedDefinition, "objects");
	if (!objects || objects->array.empty() || objects->array.size() > 64) {
		outReasonCode = "verified_control_binding_objects_invalid";
		return false;
	}
	for (const JsonValue& object : objects->array) {
		AiLdi6VerifiedControlObject output;
		if (object.type != JsonValue::Type::Object ||
			!GetString(object, "temporaryObjectId", output.temporaryObjectId) ||
			!GetString(object, "objectRoleId", output.objectRoleId) ||
			!GetString(object, "sourceRoleId", output.sourceRoleId) ||
			!GetString(object, "objectClass", output.objectClass) ||
			!GetString(object, "colliderPolicy", output.colliderPolicy) ||
			!GetString(object, "sourceTransformSha256", output.sourceTransformSha256) ||
			!ReadFloat3(object, "position", output.position) ||
			!ReadFloat3(object, "rotationEulerRadians", output.rotationEulerRadians) ||
			!ReadFloat3(object, "scale", output.scale) ||
			!AiLdi6IsLowerHexSha256(output.sourceTransformSha256)) {
			outReasonCode = "verified_control_binding_object_invalid";
			return false;
		}
		outDefinition.objects.push_back(std::move(output));
	}

	std::filesystem::path fixturePath;
	if (!VerifyPinnedFile(context.projectRoot, context.projectRoot, binding.subjectContainerRef,
		binding.subjectContainerSha256, fixturePath, outReasonCode)) {
		outReasonCode = "verified_control_fixture_container_" + outReasonCode;
		return false;
	}
	JsonValue fixtureContainer;
	std::string fixtureText;
	if (!ParseJsonFile(fixturePath, kMaxInventoryBytes, fixtureContainer, fixtureText, outReasonCode)) return false;
	const JsonValue* fixtures = GetArray(fixtureContainer, "fixtures");
	const JsonValue* selectedFixture = nullptr;
	if (fixtures) {
		for (const JsonValue& fixture : fixtures->array) {
			std::string id;
			if (fixture.type == JsonValue::Type::Object && GetString(fixture, "controlId", id) && id == controlId) {
				selectedFixture = &fixture;
				break;
			}
		}
	}
	if (!selectedFixture || !GetString(*selectedFixture, "fixtureSha256", outDefinition.fixtureSha256) ||
		!EqualHash(outDefinition.fixtureSha256, binding.subjectArtifactSha256)) {
		outReasonCode = "verified_control_fixture_hash_not_bound";
		return false;
	}
	const JsonValue* fixtureDefinition = GetObject(*selectedFixture, "fixtureDefinition");
	const JsonValue* oracle = GetObject(*selectedFixture, "oracle");
	std::string fixtureControlId, oracleControlId, oracleFixtureSha256;
	if (!fixtureDefinition || !oracle || !GetString(*fixtureDefinition, "controlId", fixtureControlId) ||
		!GetString(*oracle, "controlId", oracleControlId) || !GetString(*oracle, "fixtureSha256", oracleFixtureSha256) ||
		fixtureControlId != controlId || oracleControlId != controlId || !EqualHash(oracleFixtureSha256, outDefinition.fixtureSha256)) {
		outReasonCode = "verified_control_fixture_oracle_self_binding_invalid";
		return false;
	}
	if (!ReadPointArray(*fixtureDefinition, "controllerPath", outDefinition.controllerPath, false)) {
		outReasonCode = "verified_control_controller_path_invalid";
		return false;
	}
	(void)ReadStringArray(*fixtureDefinition, "orderedCheckpointIds", outDefinition.declaredCheckpointOrder);
	if (outDefinition.declaredCheckpointOrder.empty()) {
		(void)ReadStringArray(*fixtureDefinition, "declaredOrder", outDefinition.declaredCheckpointOrder);
	}
	(void)ReadStringArray(*fixtureDefinition, "controllerPathCheckpointOrder", outDefinition.emittedCheckpointOrder);
	if (outDefinition.emittedCheckpointOrder.empty()) outDefinition.emittedCheckpointOrder = outDefinition.declaredCheckpointOrder;
	if (outDefinition.declaredCheckpointOrder.empty() && !outDefinition.controllerPath.empty()) {
		for (std::size_t index = 0; index < outDefinition.controllerPath.size(); ++index) {
			outDefinition.declaredCheckpointOrder.push_back(controlId + ".route.point_" + std::to_string(index));
		}
		outDefinition.emittedCheckpointOrder = outDefinition.declaredCheckpointOrder;
	}
	const JsonValue* expectedStates = GetObject(*oracle, "expectedDomainStates");
	const JsonValue* nonTarget = GetObject(*oracle, "nonTargetDomainRequirements");
	if (!expectedStates) {
		outReasonCode = "verified_control_oracle_expected_states_missing";
		return false;
	}
	for (const auto& pair : expectedStates->object) {
		if (pair.second.type != JsonValue::Type::String) {
			outReasonCode = "verified_control_oracle_state_invalid";
			return false;
		}
		outDefinition.expectedDomainStates.emplace_back(pair.first, pair.second.string);
	}
	if (nonTarget) {
		for (const auto& pair : nonTarget->object) {
			if (pair.second.type != JsonValue::Type::String) {
				outReasonCode = "verified_control_oracle_non_target_invalid";
				return false;
			}
			outDefinition.nonTargetDomainRequirements.emplace_back(pair.first, pair.second.string);
		}
	}
	if (!ReadStringArray(*oracle, "expectedReasonCodes", outDefinition.expectedReasonCodes) ||
		!ReadStringArray(*oracle, "requiredEvidenceTypes", outDefinition.requiredEvidenceTypes) ||
		!ReadStringArray(*oracle, "forbiddenFailureReasons", outDefinition.forbiddenFailureReasons)) {
		outReasonCode = "verified_control_oracle_arrays_invalid";
		return false;
	}
	std::string cleanupExpectation;
	if (GetString(*oracle, "cleanupExpectation", cleanupExpectation)) {
		outDefinition.cleanupMustPassWithZeroResidue = cleanupExpectation == "teardown_passed_zero_residue";
	}
	outDefinition.controlId = controlId;
	outDefinition.sourceSceneSha256 = binding.frozenSourceSceneSha256;
	outReasonCode = "verified_control_definition_loaded_from_pinned_context";
	return true;
}
