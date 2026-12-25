#include "AiPrefabRuntimeResolver.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {
	constexpr size_t kMaxCommandBytes = 64 * 1024;
	constexpr size_t kMaxStringLength = 128;
	constexpr size_t kMaxArrayItems = 32;
	constexpr uint32_t kMaxCandidateLimit = 20;
	constexpr const char* kFormalCommandName = "resolve_prefab_validate_only";
	constexpr const char* kCatalogRelativePath = "Res/Prefabs/ai_prefab_semantic_catalog.v1.json";

	struct JsonValue {
		enum class Type { Null, Bool, Number, String, Array, Object };
		Type type = Type::Null;
		bool boolean = false;
		double number = 0.0;
		std::string string;
		std::vector<JsonValue> array;
		std::map<std::string, JsonValue> object;

		const JsonValue* Find(const char* key) const {
			if (type != Type::Object || !key) {
				return nullptr;
			}
			const auto found = object.find(key);
			return found == object.end() ? nullptr : &found->second;
		}
	};

	class JsonParser {
	public:
		explicit JsonParser(const std::string& text) : mText(text) {}

		bool Parse(JsonValue* outValue, std::string* outError) {
			if (!outValue) {
				return false;
			}
			SkipSpace();
			if (!ParseValue(0, outValue)) {
				if (outError) {
					*outError = mError.empty() ? "invalid_json" : mError;
				}
				return false;
			}
			SkipSpace();
			if (mPos != mText.size()) {
				SetError("trailing_json_content");
				if (outError) {
					*outError = mError;
				}
				return false;
			}
			return true;
		}

	private:
		const std::string& mText;
		size_t mPos = 0;
		std::string mError;

		void SetError(const char* error) {
			if (mError.empty()) {
				mError = std::string(error ? error : "invalid_json") + "_at_" + std::to_string(mPos);
			}
		}

		void SkipSpace() {
			while (mPos < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPos]);
				if (c != ' ' && c != '\t' && c != '\r' && c != '\n') {
					break;
				}
				++mPos;
			}
		}

		bool ParseValue(size_t depth, JsonValue* outValue) {
			if (depth > 32) {
				SetError("json_depth_exceeded");
				return false;
			}
			SkipSpace();
			if (mPos >= mText.size()) {
				SetError("unexpected_json_end");
				return false;
			}
			const char c = mText[mPos];
			if (c == '{') return ParseObject(depth + 1, outValue);
			if (c == '[') return ParseArray(depth + 1, outValue);
			if (c == '"') {
				outValue->type = JsonValue::Type::String;
				return ParseString(&outValue->string);
			}
			if (c == 't' && ConsumeLiteral("true")) {
				outValue->type = JsonValue::Type::Bool;
				outValue->boolean = true;
				return true;
			}
			if (c == 'f' && ConsumeLiteral("false")) {
				outValue->type = JsonValue::Type::Bool;
				outValue->boolean = false;
				return true;
			}
			if (c == 'n' && ConsumeLiteral("null")) {
				outValue->type = JsonValue::Type::Null;
				return true;
			}
			return ParseNumber(outValue);
		}

		bool ConsumeLiteral(const char* literal) {
			const std::string value(literal ? literal : "");
			if (mText.compare(mPos, value.size(), value) != 0) {
				return false;
			}
			mPos += value.size();
			return true;
		}

		bool ParseString(std::string* outString) {
			if (!outString || mPos >= mText.size() || mText[mPos] != '"') {
				SetError("expected_json_string");
				return false;
			}
			++mPos;
			std::string value;
			while (mPos < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPos++]);
				if (c == '"') {
					*outString = std::move(value);
					return true;
				}
				if (c < 0x20) {
					SetError("json_control_character");
					return false;
				}
				if (c != '\\') {
					value.push_back(static_cast<char>(c));
					continue;
				}
				if (mPos >= mText.size()) {
					SetError("unterminated_json_escape");
					return false;
				}
				const char escaped = mText[mPos++];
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
					if (mPos + 4 > mText.size()) {
						SetError("invalid_unicode_escape");
						return false;
					}
					uint32_t codePoint = 0;
					for (int i = 0; i < 4; ++i) {
						const char h = mText[mPos++];
						codePoint <<= 4;
						if (h >= '0' && h <= '9') codePoint |= static_cast<uint32_t>(h - '0');
						else if (h >= 'a' && h <= 'f') codePoint |= static_cast<uint32_t>(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F') codePoint |= static_cast<uint32_t>(h - 'A' + 10);
						else {
							SetError("invalid_unicode_escape");
							return false;
						}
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
				default:
					SetError("unsupported_json_escape");
					return false;
				}
			}
			SetError("unterminated_json_string");
			return false;
		}

		bool ParseNumber(JsonValue* outValue) {
			const size_t begin = mPos;
			if (mPos < mText.size() && mText[mPos] == '-') ++mPos;
			if (mPos >= mText.size()) {
				SetError("invalid_json_number");
				return false;
			}
			if (mText[mPos] == '0') ++mPos;
			else if (mText[mPos] >= '1' && mText[mPos] <= '9') {
				while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos;
			}
			else {
				SetError("invalid_json_number");
				return false;
			}
			if (mPos < mText.size() && mText[mPos] == '.') {
				++mPos;
				const size_t fractionBegin = mPos;
				while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos;
				if (mPos == fractionBegin) {
					SetError("invalid_json_fraction");
					return false;
				}
			}
			if (mPos < mText.size() && (mText[mPos] == 'e' || mText[mPos] == 'E')) {
				++mPos;
				if (mPos < mText.size() && (mText[mPos] == '+' || mText[mPos] == '-')) ++mPos;
				const size_t exponentBegin = mPos;
				while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos;
				if (mPos == exponentBegin) {
					SetError("invalid_json_exponent");
					return false;
				}
			}
			errno = 0;
			const std::string token = mText.substr(begin, mPos - begin);
			char* end = nullptr;
			const double number = std::strtod(token.c_str(), &end);
			if (!end || *end != '\0' || errno == ERANGE || !std::isfinite(number)) {
				SetError("non_finite_or_invalid_json_number");
				return false;
			}
			outValue->type = JsonValue::Type::Number;
			outValue->number = number;
			return true;
		}

		bool ParseArray(size_t depth, JsonValue* outValue) {
			++mPos;
			outValue->type = JsonValue::Type::Array;
			SkipSpace();
			if (mPos < mText.size() && mText[mPos] == ']') {
				++mPos;
				return true;
			}
			while (mPos < mText.size()) {
				JsonValue item;
				if (!ParseValue(depth, &item)) return false;
				outValue->array.push_back(std::move(item));
				if (outValue->array.size() > 4096) {
					SetError("json_array_too_large");
					return false;
				}
				SkipSpace();
				if (mPos < mText.size() && mText[mPos] == ']') {
					++mPos;
					return true;
				}
				if (mPos >= mText.size() || mText[mPos] != ',') {
					SetError("expected_json_array_comma");
					return false;
				}
				++mPos;
			}
			SetError("unterminated_json_array");
			return false;
		}

		bool ParseObject(size_t depth, JsonValue* outValue) {
			++mPos;
			outValue->type = JsonValue::Type::Object;
			SkipSpace();
			if (mPos < mText.size() && mText[mPos] == '}') {
				++mPos;
				return true;
			}
			while (mPos < mText.size()) {
				SkipSpace();
				std::string key;
				if (!ParseString(&key)) return false;
				if (outValue->object.find(key) != outValue->object.end()) {
					SetError("duplicate_json_key");
					return false;
				}
				SkipSpace();
				if (mPos >= mText.size() || mText[mPos] != ':') {
					SetError("expected_json_object_colon");
					return false;
				}
				++mPos;
				JsonValue value;
				if (!ParseValue(depth, &value)) return false;
				outValue->object.emplace(std::move(key), std::move(value));
				SkipSpace();
				if (mPos < mText.size() && mText[mPos] == '}') {
					++mPos;
					return true;
				}
				if (mPos >= mText.size() || mText[mPos] != ',') {
					SetError("expected_json_object_comma");
					return false;
				}
				++mPos;
			}
			SetError("unterminated_json_object");
			return false;
		}
	};

	struct Vec3 {
		double x = 0.0;
		double y = 0.0;
		double z = 0.0;
	};

	struct PrefabEntry {
		std::string semanticId;
		std::string prefabId;
		std::string prefabPath;
		std::vector<std::string> roles;
		std::vector<std::string> capabilities;
		int priority = 0;
		bool draftAllowed = false;
		std::vector<std::string> placementSurfaces;
		Vec3 minScale;
		Vec3 maxScale;
		std::string collisionIntent;
	};

	struct Catalog {
		std::string version;
		std::string sha256;
		std::vector<PrefabEntry> entries;
	};

	struct ResolutionRequest {
		std::string commandId;
		std::string correlationId;
		std::string catalogVersionExpected;
		std::string catalogSha256Expected;
		std::string role;
		std::vector<std::string> requiredCapabilities;
		std::vector<std::string> preferredCapabilities;
		std::vector<std::string> allowedSurfaces;
		std::string collisionIntent;
		bool hasMinimumScale = false;
		bool hasMaximumScale = false;
		Vec3 minimumScale;
		Vec3 maximumScale;
		uint32_t maxCandidates = 5;
		bool allowImplicitSelection = false;
	};

	struct CandidateEvaluation {
		const PrefabEntry* entry = nullptr;
		bool eligible = false;
		int preferredScore = 0;
		std::vector<std::string> matchedRoles;
		std::vector<std::string> matchedRequired;
		std::vector<std::string> matchedPreferred;
		std::vector<std::string> unmet;
	};

	std::string EscapeJson(const std::string& value) {
		std::string escaped;
		escaped.reserve(value.size() + 8);
		for (const unsigned char c : value) {
			switch (c) {
			case '"': escaped += "\\\""; break;
			case '\\': escaped += "\\\\"; break;
			case '\b': escaped += "\\b"; break;
			case '\f': escaped += "\\f"; break;
			case '\n': escaped += "\\n"; break;
			case '\r': escaped += "\\r"; break;
			case '\t': escaped += "\\t"; break;
			default:
				if (c < 0x20) {
					std::ostringstream code;
					code << "\\u" << std::uppercase << std::hex << std::setw(4) << std::setfill('0') << static_cast<unsigned int>(c);
					escaped += code.str();
				}
				else escaped.push_back(static_cast<char>(c));
				break;
			}
		}
		return escaped;
	}

	std::string JsonString(const std::string& value) {
		return "\"" + EscapeJson(value) + "\"";
	}

	std::string JsonStringArray(const std::vector<std::string>& values) {
		std::ostringstream out;
		out << '[';
		for (size_t i = 0; i < values.size(); ++i) {
			if (i != 0) out << ',';
			out << JsonString(values[i]);
		}
		out << ']';
		return out.str();
	}

	std::string ExtractQuotedFieldBestEffort(const std::string& json, const char* fieldName) {
		if (!fieldName) return {};
		const std::string key = std::string("\"") + fieldName + "\"";
		const size_t keyPos = json.find(key);
		if (keyPos == std::string::npos) return {};
		const size_t colon = json.find(':', keyPos + key.size());
		if (colon == std::string::npos) return {};
		const size_t quote = json.find('"', colon + 1);
		if (quote == std::string::npos) return {};
		std::string value;
		bool escaped = false;
		for (size_t i = quote + 1; i < json.size() && value.size() <= kMaxStringLength; ++i) {
			const char c = json[i];
			if (escaped) {
				value.push_back(c);
				escaped = false;
			}
			else if (c == '\\') escaped = true;
			else if (c == '"') return value;
			else value.push_back(c);
		}
		return {};
	}

	bool ReadTextFile(const std::filesystem::path& path, std::string* outText) {
		if (!outText) return false;
		std::ifstream in{ path, std::ios::in | std::ios::binary };
		if (!in) return false;
		std::ostringstream text;
		text << in.rdbuf();
		*outText = text.str();
		return true;
	}

	uint32_t RotateLeft(uint32_t value, int shift) {
		return (value << shift) | (value >> (32 - shift));
	}

	std::string Sha256Bytes(const std::vector<uint8_t>& data) {
		static constexpr uint32_t k[64] = {
			0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
			0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
			0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
			0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
			0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
			0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
			0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
			0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
		};
		uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
		std::vector<uint8_t> padded = data;
		const uint64_t bitLength = static_cast<uint64_t>(padded.size()) * 8ull;
		padded.push_back(0x80u);
		while ((padded.size() % 64) != 56) padded.push_back(0u);
		for (int i = 7; i >= 0; --i) padded.push_back(static_cast<uint8_t>((bitLength >> (i * 8)) & 0xffu));
		for (size_t offset = 0; offset < padded.size(); offset += 64) {
			uint32_t w[64] = {};
			for (size_t i = 0; i < 16; ++i) {
				const size_t p = offset + i * 4;
				w[i] = (static_cast<uint32_t>(padded[p]) << 24) | (static_cast<uint32_t>(padded[p + 1]) << 16) |
					(static_cast<uint32_t>(padded[p + 2]) << 8) | static_cast<uint32_t>(padded[p + 3]);
			}
			for (size_t i = 16; i < 64; ++i) {
				const uint32_t s0 = RotateLeft(w[i - 15], 25) ^ RotateLeft(w[i - 15], 14) ^ (w[i - 15] >> 3);
				const uint32_t s1 = RotateLeft(w[i - 2], 15) ^ RotateLeft(w[i - 2], 13) ^ (w[i - 2] >> 10);
				w[i] = w[i - 16] + s0 + w[i - 7] + s1;
			}
			uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
			for (size_t i = 0; i < 64; ++i) {
				const uint32_t s1 = RotateLeft(e, 26) ^ RotateLeft(e, 21) ^ RotateLeft(e, 7);
				const uint32_t ch = (e & f) ^ ((~e) & g);
				const uint32_t temp1 = hh + s1 + ch + k[i] + w[i];
				const uint32_t s0 = RotateLeft(a, 30) ^ RotateLeft(a, 19) ^ RotateLeft(a, 10);
				const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
				const uint32_t temp2 = s0 + maj;
				hh=g; g=f; f=e; e=d+temp1; d=c; c=b; b=a; a=temp1+temp2;
			}
			h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
		}
		std::ostringstream out;
		out << std::uppercase << std::hex << std::setfill('0');
		for (uint32_t value : h) out << std::setw(8) << value;
		return out.str();
	}

	std::string Sha256Text(const std::string& text) {
		return Sha256Bytes(std::vector<uint8_t>(text.begin(), text.end()));
	}

	bool HasOnlyKeys(const JsonValue& object, const std::set<std::string>& allowed, std::string* outUnknown) {
		if (object.type != JsonValue::Type::Object) return false;
		for (const auto& pair : object.object) {
			if (allowed.find(pair.first) == allowed.end()) {
				if (outUnknown) *outUnknown = pair.first;
				return false;
			}
		}
		return true;
	}

	bool GetString(const JsonValue& object, const char* key, std::string* outValue, bool required, std::string* outError) {
		const JsonValue* value = object.Find(key);
		if (!value) {
			if (required && outError) *outError = std::string("missing_") + key;
			return !required;
		}
		if (value->type != JsonValue::Type::String || value->string.size() > kMaxStringLength) {
			if (outError) *outError = std::string("invalid_") + key;
			return false;
		}
		if (outValue) *outValue = value->string;
		return true;
	}

	bool GetBool(const JsonValue& object, const char* key, bool* outValue, bool defaultValue, std::string* outError) {
		const JsonValue* value = object.Find(key);
		if (!value) {
			if (outValue) *outValue = defaultValue;
			return true;
		}
		if (value->type != JsonValue::Type::Bool) {
			if (outError) *outError = std::string("invalid_") + key;
			return false;
		}
		if (outValue) *outValue = value->boolean;
		return true;
	}

	bool GetStringArray(const JsonValue& object, const char* key, std::vector<std::string>* outValues, std::string* outError) {
		if (outValues) outValues->clear();
		const JsonValue* value = object.Find(key);
		if (!value) return true;
		if (value->type != JsonValue::Type::Array || value->array.size() > kMaxArrayItems) {
			if (outError) *outError = std::string("invalid_") + key;
			return false;
		}
		std::unordered_set<std::string> unique;
		for (const JsonValue& item : value->array) {
			if (item.type != JsonValue::Type::String || item.string.empty() || item.string.size() > kMaxStringLength || !unique.insert(item.string).second) {
				if (outError) *outError = std::string("invalid_") + key + "_item";
				return false;
			}
			if (outValues) outValues->push_back(item.string);
		}
		return true;
	}

	bool ParseVec3(const JsonValue* value, Vec3* outValue, std::string* outError, const char* label) {
		if (!value || value->type != JsonValue::Type::Object || value->object.size() != 3) {
			if (outError) *outError = std::string("invalid_") + label;
			return false;
		}
		const JsonValue* x = value->Find("x");
		const JsonValue* y = value->Find("y");
		const JsonValue* z = value->Find("z");
		if (!x || !y || !z || x->type != JsonValue::Type::Number || y->type != JsonValue::Type::Number || z->type != JsonValue::Type::Number ||
			!std::isfinite(x->number) || !std::isfinite(y->number) || !std::isfinite(z->number)) {
			if (outError) *outError = std::string("invalid_") + label;
			return false;
		}
		if (outValue) *outValue = { x->number, y->number, z->number };
		return true;
	}

	bool AllPositive(const Vec3& value) {
		return value.x > 0.0 && value.y > 0.0 && value.z > 0.0;
	}

	bool LessOrEqual(const Vec3& a, const Vec3& b) {
		return a.x <= b.x && a.y <= b.y && a.z <= b.z;
	}

	bool Contains(const std::vector<std::string>& values, const std::string& value) {
		return std::find(values.begin(), values.end(), value) != values.end();
	}

	bool IsSafeCatalogPath(const std::string& path) {
		if (path.empty() || path.size() > 260 || path.find(':') != std::string::npos || path.find("..") != std::string::npos) return false;
		if (path.front() == '/' || path.front() == '\\') return false;
		std::string normalized = path;
		std::replace(normalized.begin(), normalized.end(), '\\', '/');
		if (normalized.rfind("Res/Prefabs/", 0) != 0) return false;
		return normalized.size() > 9 && normalized.substr(normalized.size() - 9) == ".dxprefab";
	}

	bool ParseCatalog(const std::string& catalogText, const std::filesystem::path& projectRoot, Catalog* outCatalog, std::string* outError) {
		JsonValue root;
		std::string parseError;
		if (!JsonParser(catalogText).Parse(&root, &parseError) || root.type != JsonValue::Type::Object) {
			if (outError) *outError = "catalog_" + parseError;
			return false;
		}
		std::string schema;
		std::string version;
		std::string sourceRoot;
		if (!GetString(root, "schema", &schema, true, outError) || schema != "ai.native.prefab_semantic_catalog.v1" ||
			!GetString(root, "version", &version, true, outError) || version != "1.0" ||
			!GetString(root, "sourceRoot", &sourceRoot, true, outError) || sourceRoot != "Res/Prefabs") {
			if (outError && outError->empty()) *outError = "catalog_schema_or_version_invalid";
			return false;
		}
		const JsonValue* policy = root.Find("selectionPolicy");
		if (!policy || policy->type != JsonValue::Type::Object) {
			if (outError) *outError = "catalog_selection_policy_missing";
			return false;
		}
		std::string mode;
		bool implicitLatestForbidden = false;
		bool fallbackForbidden = true;
		bool productionMutationAllowed = true;
		bool runtimeInstantiationAllowed = true;
		if (!GetString(*policy, "mode", &mode, true, outError) || mode != "explicit_role_and_constraints" ||
			!GetBool(*policy, "implicitLatestForbidden", &implicitLatestForbidden, false, outError) || !implicitLatestForbidden ||
			!GetBool(*policy, "fallbackToUncataloguedPrefab", &fallbackForbidden, true, outError) || fallbackForbidden ||
			!GetBool(*policy, "productionMutationAllowed", &productionMutationAllowed, true, outError) || productionMutationAllowed ||
			!GetBool(*policy, "runtimeInstantiationAllowed", &runtimeInstantiationAllowed, true, outError) || runtimeInstantiationAllowed) {
			if (outError && outError->empty()) *outError = "catalog_selection_policy_invalid";
			return false;
		}
		const JsonValue* entries = root.Find("entries");
		if (!entries || entries->type != JsonValue::Type::Array || entries->array.empty() || entries->array.size() > 1024) {
			if (outError) *outError = "catalog_entries_invalid";
			return false;
		}
		std::unordered_set<std::string> semanticIds;
		std::unordered_set<std::string> prefabIds;
		std::unordered_set<std::string> prefabPaths;
		Catalog catalog;
		catalog.version = version;
		catalog.sha256 = Sha256Text(catalogText);
		for (const JsonValue& item : entries->array) {
			if (item.type != JsonValue::Type::Object) {
				if (outError) *outError = "catalog_entry_not_object";
				return false;
			}
			PrefabEntry entry;
			if (!GetString(item, "semanticId", &entry.semanticId, true, outError) || entry.semanticId.empty() ||
				!GetString(item, "prefabId", &entry.prefabId, true, outError) || entry.prefabId.empty() ||
				!GetString(item, "prefabPath", &entry.prefabPath, true, outError) || !IsSafeCatalogPath(entry.prefabPath) ||
				!GetStringArray(item, "roles", &entry.roles, outError) || entry.roles.empty() ||
				!GetStringArray(item, "capabilities", &entry.capabilities, outError)) {
				if (outError && outError->empty()) *outError = "catalog_entry_required_field_invalid";
				return false;
			}
			const JsonValue* priority = item.Find("priority");
			if (!priority || priority->type != JsonValue::Type::Number || priority->number < 0.0 || priority->number > 100000.0 || std::floor(priority->number) != priority->number) {
				if (outError) *outError = "catalog_entry_priority_invalid";
				return false;
			}
			entry.priority = static_cast<int>(priority->number);
			const JsonValue* constraints = item.Find("constraints");
			if (!constraints || constraints->type != JsonValue::Type::Object ||
				!GetBool(*constraints, "draftAllowed", &entry.draftAllowed, false, outError) ||
				!GetStringArray(*constraints, "placementSurfaces", &entry.placementSurfaces, outError) || entry.placementSurfaces.empty() ||
				!ParseVec3(constraints->Find("minScale"), &entry.minScale, outError, "catalog_min_scale") ||
				!ParseVec3(constraints->Find("maxScale"), &entry.maxScale, outError, "catalog_max_scale") ||
				!GetString(*constraints, "collisionIntent", &entry.collisionIntent, true, outError) ||
				!AllPositive(entry.minScale) || !AllPositive(entry.maxScale) || !LessOrEqual(entry.minScale, entry.maxScale)) {
				if (outError && outError->empty()) *outError = "catalog_entry_constraints_invalid";
				return false;
			}
			const JsonValue* sourceContract = item.Find("sourceContract");
			if (!sourceContract || sourceContract->type != JsonValue::Type::Object || !sourceContract->Find("prefabVersion") ||
				!sourceContract->Find("actorType") || !sourceContract->Find("primitiveKind")) {
				if (outError) *outError = "catalog_entry_source_contract_invalid";
				return false;
			}
			if (!semanticIds.insert(entry.semanticId).second || !prefabIds.insert(entry.prefabId).second || !prefabPaths.insert(entry.prefabPath).second) {
				if (outError) *outError = "catalog_duplicate_identifier";
				return false;
			}
			const std::filesystem::path sourcePath = (projectRoot / std::filesystem::path(entry.prefabPath)).lexically_normal();
			std::error_code ec;
			if (!std::filesystem::is_regular_file(sourcePath, ec) || ec) {
				if (outError) *outError = "catalog_source_prefab_missing";
				return false;
			}
			catalog.entries.push_back(std::move(entry));
		}
		if (outCatalog) *outCatalog = std::move(catalog);
		return true;
	}

	bool ParseRequest(const std::string& rawJson, ResolutionRequest* outRequest, std::string* outError) {
		if (rawJson.empty() || rawJson.size() > kMaxCommandBytes) {
			if (outError) *outError = "command_size_invalid";
			return false;
		}
		JsonValue root;
		std::string parseError;
		if (!JsonParser(rawJson).Parse(&root, &parseError) || root.type != JsonValue::Type::Object) {
			if (outError) *outError = parseError.empty() ? "invalid_command_json" : parseError;
			return false;
		}
		std::string unknown;
		const std::set<std::string> allowedTop = {"schema","commandId","correlationId","commandName","accessLevel","payload"};
		if (!HasOnlyKeys(root, allowedTop, &unknown)) {
			if (outError) *outError = "unknown_top_level_field:" + unknown;
			return false;
		}
		ResolutionRequest request;
		std::string schema;
		std::string commandName;
		std::string accessLevel;
		if (!GetString(root, "schema", &schema, true, outError) || schema != "ai.command.v1" ||
			!GetString(root, "commandId", &request.commandId, true, outError) || request.commandId.empty() ||
			!GetString(root, "correlationId", &request.correlationId, true, outError) || request.correlationId.empty() ||
			!GetString(root, "commandName", &commandName, true, outError) || commandName != kFormalCommandName ||
			!GetString(root, "accessLevel", &accessLevel, true, outError) || accessLevel != "read") {
			if (outError && outError->empty()) *outError = "formal_command_header_invalid";
			return false;
		}
		const JsonValue* payload = root.Find("payload");
		if (!payload || payload->type != JsonValue::Type::Object) {
			if (outError) *outError = "payload_missing_or_invalid";
			return false;
		}
		const std::set<std::string> allowedPayload = {"catalogVersionExpected","catalogSha256Expected","role","constraints","maxCandidates","allowImplicitSelection"};
		if (!HasOnlyKeys(*payload, allowedPayload, &unknown)) {
			if (outError) *outError = "unknown_payload_field:" + unknown;
			return false;
		}
		if (!GetString(*payload, "catalogVersionExpected", &request.catalogVersionExpected, true, outError) || request.catalogVersionExpected.empty() ||
			!GetString(*payload, "catalogSha256Expected", &request.catalogSha256Expected, false, outError) ||
			!GetString(*payload, "role", &request.role, true, outError) || request.role.empty() ||
			!GetBool(*payload, "allowImplicitSelection", &request.allowImplicitSelection, false, outError) || request.allowImplicitSelection) {
			if (outError && outError->empty()) *outError = request.allowImplicitSelection ? "implicit_selection_forbidden" : "payload_field_invalid";
			return false;
		}
		const JsonValue* maxCandidates = payload->Find("maxCandidates");
		if (maxCandidates) {
			if (maxCandidates->type != JsonValue::Type::Number || maxCandidates->number < 1.0 || maxCandidates->number > kMaxCandidateLimit || std::floor(maxCandidates->number) != maxCandidates->number) {
				if (outError) *outError = "invalid_maxCandidates";
				return false;
			}
			request.maxCandidates = static_cast<uint32_t>(maxCandidates->number);
		}
		const JsonValue* constraints = payload->Find("constraints");
		if (constraints) {
			if (constraints->type != JsonValue::Type::Object) {
				if (outError) *outError = "constraints_invalid";
				return false;
			}
			const std::set<std::string> allowedConstraints = {"requiredCapabilities","preferredCapabilities","allowedSurfaces","collisionIntent","minimumScale","maximumScale"};
			if (!HasOnlyKeys(*constraints, allowedConstraints, &unknown)) {
				if (outError) *outError = "unknown_constraint_field:" + unknown;
				return false;
			}
			if (!GetStringArray(*constraints, "requiredCapabilities", &request.requiredCapabilities, outError) ||
				!GetStringArray(*constraints, "preferredCapabilities", &request.preferredCapabilities, outError) ||
				!GetStringArray(*constraints, "allowedSurfaces", &request.allowedSurfaces, outError) ||
				!GetString(*constraints, "collisionIntent", &request.collisionIntent, false, outError)) {
				return false;
			}
			const JsonValue* minimumScale = constraints->Find("minimumScale");
			const JsonValue* maximumScale = constraints->Find("maximumScale");
			if (minimumScale) {
				request.hasMinimumScale = true;
				if (!ParseVec3(minimumScale, &request.minimumScale, outError, "minimumScale") || !AllPositive(request.minimumScale)) return false;
			}
			if (maximumScale) {
				request.hasMaximumScale = true;
				if (!ParseVec3(maximumScale, &request.maximumScale, outError, "maximumScale") || !AllPositive(request.maximumScale)) return false;
			}
			if (request.hasMinimumScale && request.hasMaximumScale && !LessOrEqual(request.minimumScale, request.maximumScale)) {
				if (outError) *outError = "scale_range_inverted";
				return false;
			}
		}
		if (outRequest) *outRequest = std::move(request);
		return true;
	}

	std::vector<CandidateEvaluation> EvaluateCandidates(const Catalog& catalog, const ResolutionRequest& request) {
		std::vector<CandidateEvaluation> evaluations;
		for (const PrefabEntry& entry : catalog.entries) {
			if (!Contains(entry.roles, request.role)) continue;
			CandidateEvaluation evaluation;
			evaluation.entry = &entry;
			evaluation.matchedRoles.push_back(request.role);
			if (!entry.draftAllowed) evaluation.unmet.push_back("draft_not_allowed");
			for (const std::string& required : request.requiredCapabilities) {
				if (Contains(entry.capabilities, required)) evaluation.matchedRequired.push_back(required);
				else evaluation.unmet.push_back("missing_required_capability:" + required);
			}
			for (const std::string& preferred : request.preferredCapabilities) {
				if (Contains(entry.capabilities, preferred)) {
					evaluation.matchedPreferred.push_back(preferred);
					++evaluation.preferredScore;
				}
			}
			if (!request.allowedSurfaces.empty()) {
				bool surfaceMatched = false;
				for (const std::string& surface : request.allowedSurfaces) {
					if (Contains(entry.placementSurfaces, surface)) {
						surfaceMatched = true;
						break;
					}
				}
				if (!surfaceMatched) evaluation.unmet.push_back("allowed_surface_not_supported");
			}
			if (!request.collisionIntent.empty() && entry.collisionIntent != request.collisionIntent) {
				evaluation.unmet.push_back("collision_intent_mismatch");
			}
			if (request.hasMinimumScale && (!LessOrEqual(entry.minScale, request.minimumScale) || !LessOrEqual(request.minimumScale, entry.maxScale))) {
				evaluation.unmet.push_back("minimum_scale_outside_catalog_range");
			}
			if (request.hasMaximumScale && (!LessOrEqual(entry.minScale, request.maximumScale) || !LessOrEqual(request.maximumScale, entry.maxScale))) {
				evaluation.unmet.push_back("maximum_scale_outside_catalog_range");
			}
			evaluation.eligible = evaluation.unmet.empty();
			evaluations.push_back(std::move(evaluation));
		}
		std::sort(evaluations.begin(), evaluations.end(), [](const CandidateEvaluation& a, const CandidateEvaluation& b) {
			if (a.eligible != b.eligible) return a.eligible > b.eligible;
			if (a.preferredScore != b.preferredScore) return a.preferredScore > b.preferredScore;
			if (a.entry->priority != b.entry->priority) return a.entry->priority > b.entry->priority;
			return a.entry->semanticId < b.entry->semanticId;
		});
		return evaluations;
	}

	std::string CandidateJson(const CandidateEvaluation& candidate) {
		std::ostringstream out;
		out << '{'
			<< "\"semanticId\":" << JsonString(candidate.entry->semanticId)
			<< ",\"prefabId\":" << JsonString(candidate.entry->prefabId)
			<< ",\"prefabPath\":" << JsonString(candidate.entry->prefabPath)
			<< ",\"score\":" << candidate.preferredScore
			<< ",\"matchedRoles\":" << JsonStringArray(candidate.matchedRoles)
			<< ",\"matchedRequiredConstraints\":" << JsonStringArray(candidate.matchedRequired)
			<< ",\"matchedPreferredConstraints\":" << JsonStringArray(candidate.matchedPreferred)
			<< ",\"unmetConstraints\":" << JsonStringArray(candidate.unmet)
			<< ",\"priority\":" << candidate.entry->priority
			<< ",\"selectionEligible\":" << (candidate.eligible ? "true" : "false")
			<< '}';
		return out.str();
	}

	std::string BuildResultJson(
		const AiPrefabRuntimeResolutionResult& result,
		const Catalog* catalog,
		const PrefabEntry* selected,
		const std::vector<CandidateEvaluation>& candidates,
		uint32_t maxCandidates,
		const std::vector<std::string>& reasons,
		bool catalogLoaded,
		bool resolverUsed) {
		std::ostringstream out;
		out << '{'
			<< "\"schema\":\"ai.command_result.v1\""
			<< ",\"commandId\":" << JsonString(result.commandId)
			<< ",\"correlationId\":" << JsonString(result.correlationId)
			<< ",\"commandName\":" << JsonString(result.commandName.empty() ? kFormalCommandName : result.commandName)
			<< ",\"executionStatus\":" << JsonString(result.executionStatus)
			<< ",\"resolutionVerdict\":" << JsonString(result.resolutionVerdict)
			<< ",\"selectedPrefab\":";
		if (selected) {
			out << '{'
				<< "\"semanticId\":" << JsonString(selected->semanticId)
				<< ",\"prefabId\":" << JsonString(selected->prefabId)
				<< ",\"prefabPath\":" << JsonString(selected->prefabPath)
				<< '}';
		}
		else out << "null";
		out << ",\"candidates\":[";
		const size_t count = (std::min)(candidates.size(), static_cast<size_t>(maxCandidates));
		for (size_t i = 0; i < count; ++i) {
			if (i != 0) out << ',';
			out << CandidateJson(candidates[i]);
		}
		out << ']'
			<< ",\"decisionReasons\":" << JsonStringArray(reasons)
			<< ",\"catalogLoadStatus\":" << JsonString(catalogLoaded ? "Loaded" : "Blocked")
			<< ",\"catalogVersion\":" << JsonString(catalog ? catalog->version : result.catalogVersion)
			<< ",\"catalogSha256\":" << JsonString(catalog ? catalog->sha256 : result.catalogSha256)
			<< ",\"catalogEntryCount\":" << (catalog ? catalog->entries.size() : result.catalogEntryCount)
			<< ",\"catalogSource\":\"canonical_project_catalog\""
			<< ",\"catalogLoadedByRuntime\":" << (catalogLoaded ? "true" : "false")
			<< ",\"formalCommandAdapterIntegrated\":true"
			<< ",\"runtimeResolverUsed\":" << (resolverUsed ? "true" : "false")
			<< ",\"prefabInstantiationPerformed\":false"
			<< ",\"sceneMutationObserved\":false"
			<< ",\"productionSceneModified\":false"
			<< ",\"evidenceRefs\":[\"commands.jsonl\",\"results.jsonl\",\"lifecycles.jsonl\",\"request_lifecycle_closes.jsonl\",\"prefab_resolver_trace.jsonl\",\"Res/Prefabs/ai_prefab_semantic_catalog.v1.json\"]"
			<< ",\"closedReason\":" << JsonString(result.closedReason)
			<< ",\"errorCode\":" << JsonString(result.errorCode)
			<< ",\"message\":" << JsonString(result.message)
			<< '}';
		return out.str();
	}

	std::string BuildTraceJson(const AiPrefabRuntimeResolutionResult& result, size_t candidateCount) {
		std::ostringstream out;
		out << '{'
			<< "\"schema\":\"ai.native.prefab_runtime_resolver.trace.v1\""
			<< ",\"commandId\":" << JsonString(result.commandId)
			<< ",\"correlationId\":" << JsonString(result.correlationId)
			<< ",\"commandName\":" << JsonString(result.commandName.empty() ? kFormalCommandName : result.commandName)
			<< ",\"executionStatus\":" << JsonString(result.executionStatus)
			<< ",\"resolutionVerdict\":" << JsonString(result.resolutionVerdict)
			<< ",\"candidateCount\":" << candidateCount
			<< ",\"catalogVersion\":" << JsonString(result.catalogVersion)
			<< ",\"catalogSha256\":" << JsonString(result.catalogSha256)
			<< ",\"runtimeResolverUsed\":true"
			<< ",\"prefabInstantiationPerformed\":false"
			<< ",\"sceneMutationObserved\":false"
			<< ",\"closedReason\":" << JsonString(result.closedReason)
			<< '}';
		return out.str();
	}
}

AiPrefabRuntimeResolutionResult ExecuteAiPrefabValidateOnlyCommand(
	const std::string& rawJson,
	const std::filesystem::path& projectRoot) {
	AiPrefabRuntimeResolutionResult result;
	result.recognized = true;
	result.commandName = kFormalCommandName;
	result.commandId = ExtractQuotedFieldBestEffort(rawJson, "commandId");
	result.correlationId = ExtractQuotedFieldBestEffort(rawJson, "correlationId");
	result.executionStatus = "Rejected";
	result.resolutionVerdict = "Blocked";
	result.closedReason = "runtime_ingress_rejected";

	ResolutionRequest request;
	std::string requestError;
	if (!ParseRequest(rawJson, &request, &requestError)) {
		if (!request.commandId.empty()) result.commandId = request.commandId;
		if (!request.correlationId.empty()) result.correlationId = request.correlationId;
		result.errorCode = requestError.empty() ? "invalid_formal_command" : requestError;
		result.message = "Formal validate-only prefab resolution request was rejected before catalog resolution.";
		result.resultJson = BuildResultJson(result, nullptr, nullptr, {}, 0, { result.errorCode }, false, false);
		result.traceJson = BuildTraceJson(result, 0);
		return result;
	}

	result.commandId = request.commandId;
	result.correlationId = request.correlationId;
	const std::filesystem::path catalogPath = (projectRoot / std::filesystem::path(kCatalogRelativePath)).lexically_normal();
	std::string catalogText;
	Catalog catalog;
	std::string catalogError;
	if (!ReadTextFile(catalogPath, &catalogText) || !ParseCatalog(catalogText, projectRoot, &catalog, &catalogError)) {
		result.executionStatus = "Failed";
		result.errorCode = catalogError.empty() ? "runtime_catalog_load_failed" : catalogError;
		result.message = "Canonical prefab semantic catalog could not be loaded or validated by the runtime resolver.";
		result.closedReason = "runtime_catalog_blocked";
		result.resultJson = BuildResultJson(result, nullptr, nullptr, {}, request.maxCandidates, { result.errorCode }, false, true);
		result.traceJson = BuildTraceJson(result, 0);
		return result;
	}

	result.catalogVersion = catalog.version;
	result.catalogSha256 = catalog.sha256;
	result.catalogEntryCount = static_cast<uint32_t>(catalog.entries.size());
	std::vector<std::string> reasons;
	std::vector<CandidateEvaluation> candidates;
	const PrefabEntry* selected = nullptr;
	result.executionStatus = "Completed";

	if (request.catalogVersionExpected != catalog.version) {
		result.resolutionVerdict = "Blocked";
		result.errorCode = "catalog_version_mismatch";
		result.message = "Runtime catalog version does not match catalogVersionExpected.";
		result.closedReason = "catalog_version_mismatch";
		reasons.push_back(result.errorCode);
	}
	else if (!request.catalogSha256Expected.empty() && request.catalogSha256Expected != catalog.sha256) {
		result.resolutionVerdict = "Blocked";
		result.errorCode = "catalog_sha256_mismatch";
		result.message = "Runtime catalog hash does not match catalogSha256Expected.";
		result.closedReason = "catalog_sha256_mismatch";
		reasons.push_back(result.errorCode);
	}
	else {
		candidates = EvaluateCandidates(catalog, request);
		std::vector<const CandidateEvaluation*> eligible;
		for (const CandidateEvaluation& candidate : candidates) {
			if (candidate.eligible) eligible.push_back(&candidate);
		}
		if (eligible.empty()) {
			result.resolutionVerdict = "Blocked";
			result.errorCode = "no_eligible_prefab_candidate";
			result.message = "No cataloged draft-eligible prefab satisfies the explicit role and constraints.";
			result.closedReason = "no_candidate_matches_constraints";
			reasons.push_back(result.errorCode);
		}
		else if (eligible.size() == 1) {
			selected = eligible.front()->entry;
			result.resolutionVerdict = "Selected";
			result.message = "Exactly one cataloged prefab satisfies the explicit role and constraints.";
			result.closedReason = "unique_candidate_selected";
			reasons.push_back("unique_eligible_candidate");
		}
		else {
			const int topScore = eligible[0]->preferredScore;
			const bool uniquePreferredWinner = topScore > 0 && eligible.size() > 1 && topScore > eligible[1]->preferredScore;
			if (uniquePreferredWinner) {
				selected = eligible.front()->entry;
				result.resolutionVerdict = "Selected";
				result.message = "One candidate uniquely satisfies more explicit preferred capabilities.";
				result.closedReason = "unique_preferred_capability_candidate_selected";
				reasons.push_back("unique_preferred_capability_score");
			}
			else {
				result.resolutionVerdict = "NeedsReview";
				result.message = "Multiple candidates remain eligible; priority is used only for stable ordering and does not authorize implicit selection.";
				result.closedReason = "ambiguous_candidates_require_review";
				reasons.push_back("multiple_equally_eligible_candidates");
				reasons.push_back("implicit_priority_selection_forbidden");
			}
		}
	}

	result.resultJson = BuildResultJson(result, &catalog, selected, candidates, request.maxCandidates, reasons, true, true);
	result.traceJson = BuildTraceJson(result, candidates.size());
	return result;
}
