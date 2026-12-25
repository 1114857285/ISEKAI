#include "AiBoundDraftRuntimePreview.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace {
	// Medium cross-Brief capability fixtures can contain more relation-derived
	// primitives than the original compact Hero slices. Keep an explicit,
	// bounded budget instead of silently inheriting the former 64-object
	// example limit.
	constexpr size_t kMaxBoundBytes = 512 * 1024;
	constexpr size_t kMaxValidationBytes = 128 * 1024;
	constexpr size_t kMaxPersistentManifestBytes = 128 * 1024;
	constexpr size_t kMaxPersistentPayloadBytes = 128 * 1024;
	constexpr size_t kMaxPersistentPolicyBytes = 128 * 1024;
	constexpr size_t kMaxStringLength = 256;
	constexpr size_t kMaxPreviewObjects = 8;
	constexpr size_t kHeroPlayableObjectCount = 29;
	constexpr size_t kHero002MinimumPlayableObjectCount = 90;
	// HERO-002 v026 adds four bounded semantic-readability fixtures (reveal
	// occluder, route portals, and completion threshold) while preserving the
	// existing macro topology. Keep this cap aligned with the v026 static
	// package validator; it remains a Hero-specific safety bound.
	// Candidate C v028 adds one bounded portal articulation part while keeping
	// the same 21 major groups and macro topology. Leave one spare slot for a
	// second bounded relationship part without turning this into an unbounded
	// authoring loader.
	constexpr size_t kHero002MaximumPlayableObjectCount = 102;
	constexpr float kMaxAbsCoordinate = 100000.0f;
	constexpr float kMaxScale = 1000.0f;
	constexpr const char* kBoundPrefix = "AiNative/Outputs/drafts/draft_scene_semantic_binding/";
	constexpr const char* kValidationPrefix = "AiNative/Outputs/reports/draft_authoring_validation_v1/";
	constexpr const char* kPersistentDraftPrefix = "AiNative/Outputs/drafts/persistent_draft_scene/";
	constexpr const char* kHeroPlayablePrefix = "AiNative/Outputs/hero_levels/LDI_HERO_GRAYBOX_001/revisions/";
	constexpr const char* kHero002PlayablePrefix = "AiNative/Outputs/hero_levels/LDI_HERO_GRAYBOX_002/revisions/";
	constexpr const char* kLevelCapabilityFixturePrefix =
		"AiNative/Fixtures/LevelDesign/CapabilityV1/";
	constexpr const char* kLevelCapabilityContractPrefix =
		"AiNative/Knowledge/LevelDesign/capability_stack/v1/runtime_contracts/";
	constexpr const char* kLevelCurriculumContractPrefix =
		"AiNative/Knowledge/LevelDesign/curriculum/v1/runtime_contracts/";
	constexpr size_t kLevelCapabilityMinimumObjectCount = 8;
	// Medium graph-driven construction fixtures can include the authored scene
	// plus an L0-derived player start. Keep a bounded ceiling above the current
	// 142-object case without relaxing the independent byte, route, checkpoint,
	// or major-group limits.
	constexpr size_t kLevelCapabilityMaximumObjectCount = 192;
	constexpr size_t kLevelCapabilityMaximumMajorGroupCount = 32;

	struct JsonValue {
		enum class Type { Null, Bool, Number, String, Array, Object };
		Type type = Type::Null;
		bool boolean = false;
		double number = 0.0;
		std::string string;
		std::vector<JsonValue> array;
		std::map<std::string, JsonValue> object;

		const JsonValue* Find(const char* key) const {
			if (type != Type::Object || !key) return nullptr;
			const auto found = object.find(key);
			return found == object.end() ? nullptr : &found->second;
		}
	};

	class JsonParser {
	public:
		explicit JsonParser(const std::string& text) : mText(text) {}

		bool Parse(JsonValue* outValue, std::string* outError) {
			if (!outValue) return false;
			SkipSpace();
			if (!ParseValue(0, outValue)) {
				if (outError) *outError = mError.empty() ? "invalid_json" : mError;
				return false;
			}
			SkipSpace();
			if (mPos != mText.size()) {
				SetError("trailing_json_content");
				if (outError) *outError = mError;
				return false;
			}
			return true;
		}

	private:
		const std::string& mText;
		size_t mPos = 0;
		std::string mError;

		void SetError(const char* error) {
			if (mError.empty()) mError = std::string(error ? error : "invalid_json") + "_at_" + std::to_string(mPos);
		}
		void SkipSpace() {
			while (mPos < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPos]);
				if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
				++mPos;
			}
		}
		bool ConsumeLiteral(const char* literal) {
			const std::string value(literal ? literal : "");
			if (mText.compare(mPos, value.size(), value) != 0) return false;
			mPos += value.size();
			return true;
		}
		bool ParseValue(size_t depth, JsonValue* outValue) {
			if (depth > 32) { SetError("json_depth_exceeded"); return false; }
			SkipSpace();
			if (mPos >= mText.size()) { SetError("unexpected_json_end"); return false; }
			const char c = mText[mPos];
			if (c == '{') return ParseObject(depth + 1, outValue);
			if (c == '[') return ParseArray(depth + 1, outValue);
			if (c == '"') { outValue->type = JsonValue::Type::String; return ParseString(&outValue->string); }
			if (c == 't' && ConsumeLiteral("true")) { outValue->type = JsonValue::Type::Bool; outValue->boolean = true; return true; }
			if (c == 'f' && ConsumeLiteral("false")) { outValue->type = JsonValue::Type::Bool; outValue->boolean = false; return true; }
			if (c == 'n' && ConsumeLiteral("null")) { outValue->type = JsonValue::Type::Null; return true; }
			return ParseNumber(outValue);
		}
		bool ParseString(std::string* outString) {
			if (!outString || mPos >= mText.size() || mText[mPos] != '"') { SetError("expected_json_string"); return false; }
			++mPos;
			std::string value;
			while (mPos < mText.size()) {
				const unsigned char c = static_cast<unsigned char>(mText[mPos++]);
				if (c == '"') { *outString = std::move(value); return true; }
				if (c < 0x20) { SetError("json_control_character"); return false; }
				if (c != '\\') { value.push_back(static_cast<char>(c)); continue; }
				if (mPos >= mText.size()) { SetError("unterminated_json_escape"); return false; }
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
					if (mPos + 4 > mText.size()) { SetError("invalid_unicode_escape"); return false; }
					uint32_t codePoint = 0;
					for (int i = 0; i < 4; ++i) {
						const char h = mText[mPos++]; codePoint <<= 4;
						if (h >= '0' && h <= '9') codePoint |= static_cast<uint32_t>(h - '0');
						else if (h >= 'a' && h <= 'f') codePoint |= static_cast<uint32_t>(h - 'a' + 10);
						else if (h >= 'A' && h <= 'F') codePoint |= static_cast<uint32_t>(h - 'A' + 10);
						else { SetError("invalid_unicode_escape"); return false; }
					}
					if (codePoint <= 0x7f) value.push_back(static_cast<char>(codePoint));
					else if (codePoint <= 0x7ff) { value.push_back(static_cast<char>(0xc0 | ((codePoint >> 6) & 0x1f))); value.push_back(static_cast<char>(0x80 | (codePoint & 0x3f))); }
					else { value.push_back(static_cast<char>(0xe0 | ((codePoint >> 12) & 0x0f))); value.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3f))); value.push_back(static_cast<char>(0x80 | (codePoint & 0x3f))); }
					break;
				}
				default: SetError("unsupported_json_escape"); return false;
				}
			}
			SetError("unterminated_json_string"); return false;
		}
		bool ParseNumber(JsonValue* outValue) {
			const size_t begin = mPos;
			if (mPos < mText.size() && mText[mPos] == '-') ++mPos;
			if (mPos >= mText.size()) { SetError("invalid_json_number"); return false; }
			if (mText[mPos] == '0') ++mPos;
			else if (mText[mPos] >= '1' && mText[mPos] <= '9') while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos;
			else { SetError("invalid_json_number"); return false; }
			if (mPos < mText.size() && mText[mPos] == '.') { ++mPos; const size_t start = mPos; while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos; if (mPos == start) { SetError("invalid_json_fraction"); return false; } }
			if (mPos < mText.size() && (mText[mPos] == 'e' || mText[mPos] == 'E')) { ++mPos; if (mPos < mText.size() && (mText[mPos] == '+' || mText[mPos] == '-')) ++mPos; const size_t start = mPos; while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') ++mPos; if (mPos == start) { SetError("invalid_json_exponent"); return false; } }
			errno = 0;
			const std::string token = mText.substr(begin, mPos - begin);
			char* end = nullptr;
			const double number = std::strtod(token.c_str(), &end);
			if (!end || *end != '\0' || errno == ERANGE || !std::isfinite(number)) { SetError("invalid_json_number"); return false; }
			outValue->type = JsonValue::Type::Number; outValue->number = number; return true;
		}
		bool ParseArray(size_t depth, JsonValue* outValue) {
			++mPos; outValue->type = JsonValue::Type::Array; SkipSpace();
			if (mPos < mText.size() && mText[mPos] == ']') { ++mPos; return true; }
			while (mPos < mText.size()) {
				JsonValue item; if (!ParseValue(depth, &item)) return false; outValue->array.push_back(std::move(item));
				if (outValue->array.size() > 4096) { SetError("json_array_too_large"); return false; }
				SkipSpace(); if (mPos < mText.size() && mText[mPos] == ']') { ++mPos; return true; }
				if (mPos >= mText.size() || mText[mPos] != ',') { SetError("expected_array_comma"); return false; }
				++mPos;
			}
			SetError("unterminated_json_array"); return false;
		}
		bool ParseObject(size_t depth, JsonValue* outValue) {
			++mPos; outValue->type = JsonValue::Type::Object; SkipSpace();
			if (mPos < mText.size() && mText[mPos] == '}') { ++mPos; return true; }
			while (mPos < mText.size()) {
				SkipSpace(); std::string key; if (!ParseString(&key)) return false;
				if (outValue->object.find(key) != outValue->object.end()) { SetError("duplicate_json_key"); return false; }
				SkipSpace(); if (mPos >= mText.size() || mText[mPos] != ':') { SetError("expected_object_colon"); return false; }
				++mPos; JsonValue value; if (!ParseValue(depth, &value)) return false; outValue->object.emplace(std::move(key), std::move(value));
				SkipSpace(); if (mPos < mText.size() && mText[mPos] == '}') { ++mPos; return true; }
				if (mPos >= mText.size() || mText[mPos] != ',') { SetError("expected_object_comma"); return false; }
				++mPos;
			}
			SetError("unterminated_json_object"); return false;
		}
	};

	std::filesystem::path PreviewIoPath(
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

	bool ReadTextFile(const std::filesystem::path& path, size_t maxBytes, std::string* outText) {
		if (!outText) return false;
		const std::filesystem::path ioPath = PreviewIoPath(path);
		std::error_code ec;
		const uintmax_t size = std::filesystem::file_size(ioPath, ec);
		if (ec || size > maxBytes) return false;
		std::ifstream in(ioPath, std::ios::in | std::ios::binary);
		if (!in) return false;
		std::ostringstream text; text << in.rdbuf(); *outText = text.str(); return true;
	}

	uint32_t RotateLeft(uint32_t value, int shift) { return (value << shift) | (value >> (32 - shift)); }
	std::string Sha256Text(const std::string& text) {
		static constexpr uint32_t k[64] = {
			0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
		};
		uint32_t h[8] = {0x6a09e667u,0xbb67ae85u,0x3c6ef372u,0xa54ff53au,0x510e527fu,0x9b05688cu,0x1f83d9abu,0x5be0cd19u};
		std::vector<uint8_t> padded(text.begin(), text.end());
		const uint64_t bitLength = static_cast<uint64_t>(padded.size()) * 8ull;
		padded.push_back(0x80u); while ((padded.size() % 64) != 56) padded.push_back(0u);
		for (int i = 7; i >= 0; --i) padded.push_back(static_cast<uint8_t>((bitLength >> (i * 8)) & 0xffu));
		for (size_t offset = 0; offset < padded.size(); offset += 64) {
			uint32_t w[64] = {};
			for (size_t i = 0; i < 16; ++i) { const size_t p = offset + i * 4; w[i] = (static_cast<uint32_t>(padded[p]) << 24) | (static_cast<uint32_t>(padded[p+1]) << 16) | (static_cast<uint32_t>(padded[p+2]) << 8) | static_cast<uint32_t>(padded[p+3]); }
			for (size_t i = 16; i < 64; ++i) { const uint32_t s0=RotateLeft(w[i-15],25)^RotateLeft(w[i-15],14)^(w[i-15]>>3); const uint32_t s1=RotateLeft(w[i-2],15)^RotateLeft(w[i-2],13)^(w[i-2]>>10); w[i]=w[i-16]+s0+w[i-7]+s1; }
			uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
			for(size_t i=0;i<64;++i){const uint32_t s1=RotateLeft(e,26)^RotateLeft(e,21)^RotateLeft(e,7);const uint32_t ch=(e&f)^((~e)&g);const uint32_t t1=hh+s1+ch+k[i]+w[i];const uint32_t s0=RotateLeft(a,30)^RotateLeft(a,19)^RotateLeft(a,10);const uint32_t maj=(a&b)^(a&c)^(b&c);const uint32_t t2=s0+maj;hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;}
			h[0]+=a; h[1]+=b; h[2]+=c; h[3]+=d; h[4]+=e; h[5]+=f; h[6]+=g; h[7]+=hh;
		}
		std::ostringstream out; out<<std::uppercase<<std::hex<<std::setfill('0'); for(uint32_t value:h) out<<std::setw(8)<<value; return out.str();
	}

	std::string NormalizeRelativePath(std::string value) {
		std::replace(value.begin(), value.end(), '\\', '/');
		while (value.rfind("./", 0) == 0) value.erase(0, 2);
		return value;
	}
	bool EndsWithNoCase(const std::string& value, const char* suffix) {
		std::string a=value,b=suffix?suffix:""; std::transform(a.begin(),a.end(),a.begin(),::tolower); std::transform(b.begin(),b.end(),b.begin(),::tolower);
		return a.size()>=b.size() && a.compare(a.size()-b.size(),b.size(),b)==0;
	}
	bool IsSafeRelativePath(const std::string& input, const char* prefix, const char* suffix) {
		const std::string path=NormalizeRelativePath(input);
		return !path.empty() && path.find(':')==std::string::npos && path.find("..") == std::string::npos && path.front()!='/' && path.rfind(prefix,0)==0 && EndsWithNoCase(path,suffix);
	}
	bool GetString(const JsonValue& object,const char* key,std::string* out){const JsonValue* v=object.Find(key);if(!v||v->type!=JsonValue::Type::String||v->string.empty()||v->string.size()>kMaxStringLength)return false;if(out)*out=v->string;return true;}
	bool GetBool(const JsonValue& object,const char* key,bool* out){const JsonValue* v=object.Find(key);if(!v||v->type!=JsonValue::Type::Bool)return false;if(out)*out=v->boolean;return true;}
	bool GetNumber(const JsonValue& object,const char* key,double* out){const JsonValue* v=object.Find(key);if(!v||v->type!=JsonValue::Type::Number||!std::isfinite(v->number))return false;if(out)*out=v->number;return true;}
	bool GetVec3(const JsonValue& object,const char* key,DirectX::XMFLOAT3* out,bool positive){const JsonValue* v=object.Find(key);if(!v||v->type!=JsonValue::Type::Object||!out)return false;double x=0,y=0,z=0;if(!GetNumber(*v,"x",&x)||!GetNumber(*v,"y",&y)||!GetNumber(*v,"z",&z))return false;if(std::fabs(x)>kMaxAbsCoordinate||std::fabs(y)>kMaxAbsCoordinate||std::fabs(z)>kMaxAbsCoordinate)return false;if(positive&&(x<=0||y<=0||z<=0||x>kMaxScale||y>kMaxScale||z>kMaxScale))return false;*out={static_cast<float>(x),static_cast<float>(y),static_cast<float>(z)};return true;}
	bool EqualHash(std::string a,std::string b){std::transform(a.begin(),a.end(),a.begin(),::toupper);std::transform(b.begin(),b.end(),b.begin(),::toupper);return a==b;}
	bool IsStrictPathToken(const std::string& value) {
		if (value.empty() || value.size() > 64) return false;
		for (const unsigned char c : value) {
			if (!std::isalnum(c) && c != '_' && c != '-') return false;
		}
		return true;
	}
	bool HasLatestPathSegment(const std::string& value) {
		std::string normalized = NormalizeRelativePath(value);
		std::transform(normalized.begin(), normalized.end(), normalized.begin(), ::tolower);
		return normalized == "latest" || normalized.rfind("latest/", 0) == 0 ||
			normalized.find("/latest/") != std::string::npos ||
			(normalized.size() > 7 && normalized.compare(normalized.size() - 7, 7, "/latest") == 0);
	}
	bool FindManifestArtifactHash(const JsonValue& manifest, const char* artifactName, std::string* outHash) {
		const JsonValue* artifacts = manifest.Find("artifacts");
		if (!artifacts || artifacts->type != JsonValue::Type::Array || !artifactName || !outHash) return false;
		size_t matches = 0;
		std::string selectedHash;
		for (const JsonValue& item : artifacts->array) {
			if (item.type != JsonValue::Type::Object) return false;
			std::string path, hash;
			if (!GetString(item, "path", &path) || !GetString(item, "sha256", &hash)) return false;
			if (path == artifactName) { ++matches; selectedHash = hash; }
		}
		if (matches != 1 || selectedHash.size() != 64) return false;
		*outHash = selectedHash;
		return true;
	}
	bool ReadPinnedRevisionArtifact(
		const std::filesystem::path& revisionRoot,
		const JsonValue& manifest,
		const char* artifactName,
		size_t maxBytes,
		std::string* outText,
		std::string* outHash) {
		std::string expectedHash;
		if (!FindManifestArtifactHash(manifest, artifactName, &expectedHash)) return false;
		const std::filesystem::path path = (revisionRoot / artifactName).lexically_normal();
		if (path.parent_path() != revisionRoot || !ReadTextFile(path, maxBytes, outText)) return false;
		const std::string actualHash = Sha256Text(*outText);
		if (!EqualHash(actualHash, expectedHash)) return false;
		if (outHash) *outHash = actualHash;
		return true;
	}
	AiBoundDraftPreviewPlan Fail(AiBoundDraftPreviewPlan plan,const char* code,const char* message){plan.errorCode=code?code:"preview_plan_invalid";plan.message=message?message:"Preview plan rejected.";return plan;}
	AiHeroPlayableDraftPlan FailHero(AiHeroPlayableDraftPlan plan,const char* code,const char* message){plan.errorCode=code?code:"hero_playable_plan_invalid";plan.message=message?message:"Hero playable plan rejected.";return plan;}
	AiHeroLevelDesignIntentContract FailIntent(AiHeroLevelDesignIntentContract plan,const char* code,const char* message){plan.errorCode=code?code:"hero_intent_contract_invalid";plan.message=message?message:"Hero design-intent contract rejected.";return plan;}
	AiLevelExperienceStatefulContract FailExperienceContract(AiLevelExperienceStatefulContract plan,const char* code,const char* message){plan.errorCode=code?code:"level_experience_stateful_contract_invalid";plan.message=message?message:"Level experience/stateful contract rejected.";return plan;}
}

AiBoundDraftPreviewPlan LoadAiBoundDraftTemporaryPreviewPlan(
	const std::filesystem::path& projectRoot,
	const std::string& boundDraftPath,
	const std::string& boundDraftSha256,
	const std::string& validationReportPath,
	const std::string& validationReportSha256) {
	AiBoundDraftPreviewPlan plan;
	plan.boundDraftPath=NormalizeRelativePath(boundDraftPath); plan.boundDraftSha256=boundDraftSha256;
	plan.validationReportPath=NormalizeRelativePath(validationReportPath); plan.validationReportSha256=validationReportSha256;
	if(!IsSafeRelativePath(plan.boundDraftPath,kBoundPrefix,"/bound_draft_scene.json")) return Fail(plan,"unsafe_bound_draft_path","boundDraftPath must reference an explicit canonical PR6-C bound sidecar.");
	if(!IsSafeRelativePath(plan.validationReportPath,kValidationPrefix,"/draft_authoring_validation.report.json")) return Fail(plan,"unsafe_validation_report_path","validationReportPath must reference an explicit canonical PR7 report.");
	if(boundDraftSha256.size()!=64||validationReportSha256.size()!=64) return Fail(plan,"missing_or_invalid_hash_pin","Both SHA-256 pins are required.");
	const auto boundFs=(projectRoot/std::filesystem::path(plan.boundDraftPath)).lexically_normal();
	const auto validationFs=(projectRoot/std::filesystem::path(plan.validationReportPath)).lexically_normal();
	std::string boundText,validationText;
	if(!ReadTextFile(boundFs,kMaxBoundBytes,&boundText)) return Fail(plan,"bound_draft_read_failed","Bound draft could not be read within the byte budget.");
	if(!ReadTextFile(validationFs,kMaxValidationBytes,&validationText)) return Fail(plan,"validation_report_read_failed","Validation report could not be read within the byte budget.");
	const std::string actualBoundHash=Sha256Text(boundText), actualValidationHash=Sha256Text(validationText);
	if(!EqualHash(actualBoundHash,boundDraftSha256)) return Fail(plan,"bound_draft_sha256_mismatch","Bound draft SHA-256 pin mismatch.");
	if(!EqualHash(actualValidationHash,validationReportSha256)) return Fail(plan,"validation_report_sha256_mismatch","Validation report SHA-256 pin mismatch.");
	plan.boundDraftSha256=actualBoundHash; plan.validationReportSha256=actualValidationHash;
	JsonValue validation; std::string parseError;
	if(!JsonParser(validationText).Parse(&validation,&parseError)||validation.type!=JsonValue::Type::Object) return Fail(plan,"invalid_validation_json",parseError.c_str());
	std::string text; bool flag=false; double count=0;
	if(!GetString(validation,"schema",&text)||text!="ai.native.draft_authoring_validation.report.v1"||!GetString(validation,"status",&text)||text!="Ready") return Fail(plan,"validation_not_ready","PR7 validation must be schema v1 with status Ready.");
	if(!GetNumber(validation,"potentialSolidAabbOverlapCount",&count)||count!=0.0) return Fail(plan,"validation_overlap_blocked","Potential solid AABB overlap requires review before preview.");
	if(!GetBool(validation,"productionSceneModified",&flag)||flag) return Fail(plan,"unsafe_validation_flags","PR7 must prove productionSceneModified=false.");
	if(!GetBool(validation,"prefabInstantiationPerformed",&flag)||flag) return Fail(plan,"unsafe_validation_flags","PR7 must prove prefabInstantiationPerformed=false.");
	JsonValue bound; parseError.clear();
	if(!JsonParser(boundText).Parse(&bound,&parseError)||bound.type!=JsonValue::Type::Object) return Fail(plan,"invalid_bound_json",parseError.c_str());
	if(!GetString(bound,"schema",&text)||text!="ai.native.bound_draft_scene.v1"||!GetString(bound,"bindingStatus",&text)||text!="Ready"||!GetString(bound,"draftSceneId",&plan.draftSceneId)) return Fail(plan,"bound_draft_not_ready","Bound sidecar schema/status/draftSceneId is invalid.");
	for(const char* key:{"draftOnly"}){if(!GetBool(bound,key,&flag)||!flag)return Fail(plan,"unsafe_bound_flags","Bound draft must be draftOnly=true.");}
	for(const char* key:{"prefabInstantiationPerformed","sceneMutationObserved","productionSceneModified"}){if(!GetBool(bound,key,&flag)||flag)return Fail(plan,"unsafe_bound_flags","Bound draft must prove no prior instantiation or scene mutation.");}
	const JsonValue* objects=bound.Find("objects");
	if(!objects||objects->type!=JsonValue::Type::Array||objects->array.empty()||objects->array.size()>kMaxPreviewObjects) return Fail(plan,"invalid_preview_object_count","Preview requires 1..8 bound objects.");
	std::unordered_set<std::string> ids;
	for(const JsonValue& item:objects->array){
		if(item.type!=JsonValue::Type::Object)return Fail(plan,"invalid_bound_object","Every bound object must be an object.");
		AiBoundDraftPreviewObject object; std::string source; bool temporary=false;
		if(!GetString(item,"draftObjectId",&object.draftObjectId)||!ids.insert(object.draftObjectId).second)return Fail(plan,"duplicate_or_missing_object_id","draftObjectId must be unique and non-empty.");
		if(!GetString(item,"source",&source)||source!="prefab_binding"||!GetBool(item,"temporary",&temporary)||!temporary)return Fail(plan,"unsafe_bound_object_flags","Every preview object must be a temporary prefab binding.");
		if(!GetVec3(item,"position",&object.position,false)||!GetVec3(item,"rotation",&object.rotationEulerRadians,false)||!GetVec3(item,"scale",&object.scale,true))return Fail(plan,"invalid_object_transform","Bound object transform is invalid or exceeds preview budgets.");
		const JsonValue* binding=item.Find("binding");
		if(!binding||binding->type!=JsonValue::Type::Object||!GetString(*binding,"semanticId",&object.semanticId)||!GetString(*binding,"prefabId",&object.prefabId)||!GetString(*binding,"prefabPath",&object.prefabPath))return Fail(plan,"invalid_prefab_binding","Bound object requires semanticId, prefabId, and prefabPath.");
		object.prefabPath=NormalizeRelativePath(object.prefabPath);
		if(!IsSafeRelativePath(object.prefabPath,"Res/Prefabs/",".dxprefab")||!std::filesystem::is_regular_file((projectRoot/std::filesystem::path(object.prefabPath)).lexically_normal()))return Fail(plan,"unsafe_or_missing_prefab_source","Bound Prefab source path is unsafe or missing.");
		plan.objects.push_back(std::move(object));
	}
	plan.valid=true; plan.message="Pinned PR6-C bound sidecar and PR7 Ready validation accepted for temporary preview."; return plan;
}

AiBoundDraftPreviewPlan LoadAiPersistedDraftTemporaryPreviewPlan(
	const std::filesystem::path& projectRoot,
	const std::string& manifestPath,
	const std::string& manifestSha256) {
	AiBoundDraftPreviewPlan plan;
	plan.sourceKind = "persistent_revision";
	plan.manifestPath = NormalizeRelativePath(manifestPath);
	plan.manifestSha256 = manifestSha256;
	if (!IsSafeRelativePath(plan.manifestPath, kPersistentDraftPrefix, "/manifest.json") ||
		HasLatestPathSegment(plan.manifestPath)) {
		return Fail(plan, "unsafe_persistent_manifest_path", "manifestPath must reference an explicit immutable revision manifest.");
	}
	if (manifestSha256.size() != 64) return Fail(plan, "missing_or_invalid_manifest_hash_pin", "manifestSha256 is required.");
	const std::filesystem::path manifestFs = (projectRoot / std::filesystem::path(plan.manifestPath)).lexically_normal();
	std::string manifestText;
	if (!ReadTextFile(manifestFs, kMaxPersistentManifestBytes, &manifestText)) return Fail(plan, "persistent_manifest_read_failed", "Manifest could not be read within the byte budget.");
	const std::string actualManifestHash = Sha256Text(manifestText);
	if (!EqualHash(actualManifestHash, manifestSha256)) return Fail(plan, "persistent_manifest_sha256_mismatch", "Manifest SHA-256 pin mismatch.");
	plan.manifestSha256 = actualManifestHash;
	JsonValue manifest; std::string parseError;
	if (!JsonParser(manifestText).Parse(&manifest, &parseError) || manifest.type != JsonValue::Type::Object) return Fail(plan, "invalid_persistent_manifest_json", parseError.c_str());
	std::string schema, reviewStatus; bool flag = false;
	if (!GetString(manifest, "schema", &schema) || schema != "ai.native.persistent_draft_scene.revision_manifest.v1" ||
		!GetString(manifest, "draftSceneId", &plan.draftSceneId) ||
		!GetString(manifest, "revisionId", &plan.revisionId) ||
		!IsStrictPathToken(plan.draftSceneId) || !IsStrictPathToken(plan.revisionId)) {
		return Fail(plan, "invalid_persistent_manifest_identity", "Manifest schema/draftSceneId/revisionId is invalid.");
	}
	if (!GetBool(manifest, "immutable", &flag) || !flag) return Fail(plan, "persistent_revision_not_immutable", "Manifest must declare immutable=true.");
	if (!GetBool(manifest, "productionSceneModified", &flag) || flag) return Fail(plan, "unsafe_persistent_manifest_flags", "Manifest must prove productionSceneModified=false.");
	if (!GetString(manifest, "reviewStatus", &reviewStatus) ||
		(reviewStatus != "pending_human_review" && reviewStatus != "approved")) {
		return Fail(plan, "invalid_persistent_review_status", "Review status must be pending_human_review or approved.");
	}
	const std::filesystem::path revisionRoot = manifestFs.parent_path();
	std::string payloadText, payloadHash, writeIntentText, writeIntentHash, reviewText, reviewHash,
		promotionText, promotionHash, boundSnapshotText, boundSnapshotHash, validationSnapshotText, validationSnapshotHash;
	if (!ReadPinnedRevisionArtifact(revisionRoot, manifest, "scene_payload.dxdraftlevel", kMaxPersistentPayloadBytes, &payloadText, &payloadHash) ||
		!ReadPinnedRevisionArtifact(revisionRoot, manifest, "write_intent.json", kMaxPersistentPolicyBytes, &writeIntentText, &writeIntentHash) ||
		!ReadPinnedRevisionArtifact(revisionRoot, manifest, "review_status.json", kMaxPersistentPolicyBytes, &reviewText, &reviewHash) ||
		!ReadPinnedRevisionArtifact(revisionRoot, manifest, "promotion_plan.json", kMaxPersistentPolicyBytes, &promotionText, &promotionHash) ||
		!ReadPinnedRevisionArtifact(revisionRoot, manifest, "bound_draft_scene.snapshot.json", kMaxBoundBytes, &boundSnapshotText, &boundSnapshotHash) ||
		!ReadPinnedRevisionArtifact(revisionRoot, manifest, "validation_report.snapshot.json", kMaxValidationBytes, &validationSnapshotText, &validationSnapshotHash)) {
		return Fail(plan, "persistent_artifact_hash_or_path_invalid", "Required revision artifact is missing, duplicated, outside the revision, or hash-mismatched.");
	}
	plan.payloadPath = NormalizeRelativePath((std::filesystem::path(plan.manifestPath).parent_path() / "scene_payload.dxdraftlevel").generic_string());
	plan.payloadSha256 = payloadHash;

	JsonValue writeIntent, review, promotion;
	if (!JsonParser(writeIntentText).Parse(&writeIntent, &parseError) || writeIntent.type != JsonValue::Type::Object ||
		!JsonParser(reviewText).Parse(&review, &parseError) || review.type != JsonValue::Type::Object ||
		!JsonParser(promotionText).Parse(&promotion, &parseError) || promotion.type != JsonValue::Type::Object) {
		return Fail(plan, "invalid_persistent_policy_json", "Write intent, review status, or promotion plan JSON is invalid.");
	}
	std::string text, inputBoundHash, inputValidationHash;
	if (!GetString(writeIntent, "schema", &text) || text != "ai.native.persistent_draft_scene.write_intent.v1" ||
		!GetString(writeIntent, "draftSceneId", &text) || text != plan.draftSceneId ||
		!GetString(writeIntent, "revisionId", &text) || text != plan.revisionId ||
		!GetString(writeIntent, "writeMode", &text) || text != "create_revision" ||
		!GetString(writeIntent, "canonicalOutputRoot", &text) || text != "AiNative/Outputs/drafts/persistent_draft_scene" ||
		!GetString(writeIntent, "payloadExtension", &text) || text != ".dxdraftlevel" ||
		!GetString(writeIntent, "inputBoundDraftSha256", &inputBoundHash) ||
		!GetString(writeIntent, "validationReportSha256", &inputValidationHash)) {
		return Fail(plan, "persistent_write_intent_mismatch", "Write intent identity, mode, root, extension, or source pins are invalid.");
	}
	for (const char* key : { "overwriteExisting", "productionMutationAllowed", "promotionRequested", "saveLevelReuseAllowed" }) {
		if (!GetBool(writeIntent, key, &flag) || flag) return Fail(plan, "unsafe_persistent_write_intent", "Write intent contains a forbidden mutation, overwrite, promotion, or SaveLevel flag.");
	}
	if (!GetBool(writeIntent, "atomicStagingRequired", &flag) || !flag ||
		!GetBool(writeIntent, "humanApprovalRequiredForPromotion", &flag) || !flag ||
		!EqualHash(inputBoundHash, boundSnapshotHash) || !EqualHash(inputValidationHash, validationSnapshotHash)) {
		return Fail(plan, "persistent_source_pin_or_staging_mismatch", "Write intent staging/approval/source snapshot pins are invalid.");
	}
	if (!GetString(review, "schema", &text) || text != "ai.native.persistent_draft_scene.review_status.v1" ||
		!GetString(review, "status", &text) || text != reviewStatus ||
		!GetBool(review, "approved", &flag) ||
		(reviewStatus == "pending_human_review" && flag) ||
		(reviewStatus == "approved" && !flag)) {
		return Fail(plan, "persistent_review_artifact_mismatch", "Review artifact disagrees with the manifest.");
	}
	if (!GetString(promotion, "schema", &text) || text != "ai.native.persistent_draft_scene.promotion_plan.v1" ||
		!GetBool(promotion, "available", &flag) || flag ||
		!GetBool(promotion, "requested", &flag) || flag ||
		!GetBool(promotion, "humanApprovalRequired", &flag) || !flag) {
		return Fail(plan, "unsafe_persistent_promotion_plan", "Promotion must remain unavailable, unrequested, and human-gated.");
	}

	std::istringstream in(payloadText);
	std::string token, payloadSchema, payloadDraftId, payloadRevisionId, sourceBoundHash;
	int version = 0; size_t objectCount = 0;
	if (!(in >> token >> version) || token != "DX12_DRAFT_LEVEL" || version != 1 ||
		!(in >> token >> payloadSchema) || token != "schema" || payloadSchema != "ai.native.persistent_draft_scene.payload.v1" ||
		!(in >> token >> payloadDraftId) || token != "draftSceneId" || payloadDraftId != plan.draftSceneId ||
		!(in >> token >> payloadRevisionId) || token != "revisionId" || payloadRevisionId != plan.revisionId ||
		!(in >> token >> sourceBoundHash) || token != "sourceBoundSha256" || !EqualHash(sourceBoundHash, inputBoundHash) ||
		!(in >> token >> objectCount) || token != "object_count" || objectCount == 0 || objectCount > kMaxPreviewObjects) {
		return Fail(plan, "invalid_persistent_payload_header", "DX12_DRAFT_LEVEL header, identity, source pin, or object count is invalid.");
	}
	std::unordered_set<std::string> ids;
	for (size_t i = 0; i < objectCount; ++i) {
		AiBoundDraftPreviewObject object; int temporary = 0;
		if (!(in >> token) || token != "object" ||
			!(in >> token >> object.draftObjectId) || token != "draftObjectId" || !IsStrictPathToken(object.draftObjectId) || !ids.insert(object.draftObjectId).second ||
			!(in >> token >> object.prefabId) || token != "prefabId" || object.prefabId.empty() || object.prefabId.size() > kMaxStringLength ||
			!(in >> token >> object.prefabPath) || token != "prefabPath" ||
			!(in >> token >> object.position.x >> object.position.y >> object.position.z) || token != "position" ||
			!(in >> token >> object.rotationEulerRadians.x >> object.rotationEulerRadians.y >> object.rotationEulerRadians.z) || token != "rotation" ||
			!(in >> token >> object.scale.x >> object.scale.y >> object.scale.z) || token != "scale" ||
			!(in >> token >> temporary) || token != "temporary" || temporary != 1 ||
			!(in >> token) || token != "end") {
			return Fail(plan, "invalid_persistent_payload_object", "Persisted object record is malformed, duplicated, or not temporary.");
		}
		const auto finite = [](float value) { return std::isfinite(value); };
		if (!finite(object.position.x) || !finite(object.position.y) || !finite(object.position.z) ||
			!finite(object.rotationEulerRadians.x) || !finite(object.rotationEulerRadians.y) || !finite(object.rotationEulerRadians.z) ||
			!finite(object.scale.x) || !finite(object.scale.y) || !finite(object.scale.z) ||
			std::fabs(object.position.x) > kMaxAbsCoordinate || std::fabs(object.position.y) > kMaxAbsCoordinate || std::fabs(object.position.z) > kMaxAbsCoordinate ||
			object.scale.x <= 0.0f || object.scale.y <= 0.0f || object.scale.z <= 0.0f ||
			object.scale.x > kMaxScale || object.scale.y > kMaxScale || object.scale.z > kMaxScale) {
			return Fail(plan, "invalid_persistent_payload_transform", "Persisted transform is non-finite or outside preview budgets.");
		}
		object.prefabPath = NormalizeRelativePath(object.prefabPath);
		if (!IsSafeRelativePath(object.prefabPath, "Res/Prefabs/", ".dxprefab") ||
			!std::filesystem::is_regular_file((projectRoot / std::filesystem::path(object.prefabPath)).lexically_normal())) {
			return Fail(plan, "unsafe_or_missing_persisted_prefab_source", "Persisted Prefab source is unsafe or missing.");
		}
		plan.objects.push_back(std::move(object));
	}
	if (in >> token) return Fail(plan, "trailing_persistent_payload_content", "Unexpected content follows the persisted object records.");
	plan.valid = true;
	plan.message = "Pinned immutable persistent draft manifest and payload accepted for temporary preview.";
	return plan;
}

AiHeroPlayableDraftPlan LoadAiHeroPlayableDraftPlan(
	const std::filesystem::path& projectRoot,
	const std::string& packagePath,
	const std::string& packageSha256,
	const std::string& validationReportPath,
	const std::string& validationReportSha256) {
	AiHeroPlayableDraftPlan plan;
	plan.packagePath = NormalizeRelativePath(packagePath);
	plan.packageSha256 = packageSha256;
	plan.validationReportPath = NormalizeRelativePath(validationReportPath);
	plan.validationReportSha256 = validationReportSha256;
	const bool isHero001Package =
		IsSafeRelativePath(plan.packagePath, kHeroPlayablePrefix, "/playable_level_package.json") ||
		IsSafeRelativePath(plan.packagePath, kHeroPlayablePrefix, "/playable_level_package_v002.json");
	const bool isHero002Package =
		IsSafeRelativePath(plan.packagePath, kHero002PlayablePrefix, "/playable_level_package.json");
	const bool isLevelCapabilityPackage =
		IsSafeRelativePath(
			plan.packagePath,
			kLevelCapabilityFixturePrefix,
			"/playable_level_package.json");
	const bool supportedPackageName =
		isHero001Package ||
		isHero002Package ||
		isLevelCapabilityPackage;
	if (!supportedPackageName || HasLatestPathSegment(plan.packagePath)) {
		return FailHero(plan, "unsafe_hero_package_path", "packagePath must reference the explicit bounded Hero revision package.");
	}
	const bool supportedValidationName =
		isHero002Package
		? IsSafeRelativePath(
			plan.validationReportPath,
			kHero002PlayablePrefix,
			"/static_validation.report.json")
		: (isLevelCapabilityPackage
			? IsSafeRelativePath(
				plan.validationReportPath,
				kLevelCapabilityFixturePrefix,
				"/static_validation.report.json")
			: (IsSafeRelativePath(
					plan.validationReportPath,
					kHeroPlayablePrefix,
					"/static_validation.report.json") ||
				IsSafeRelativePath(
					plan.validationReportPath,
					kHeroPlayablePrefix,
					"/visual_composition_preflight.report.json")));
	if (!supportedValidationName || HasLatestPathSegment(plan.validationReportPath)) {
		return FailHero(plan, "unsafe_hero_validation_path", "validationReportPath must reference the explicit bounded Hero revision validation.");
	}
	if (std::filesystem::path(plan.packagePath).parent_path() != std::filesystem::path(plan.validationReportPath).parent_path()) {
		return FailHero(plan, "hero_package_validation_revision_mismatch", "Package and validation must be pinned from the same Hero revision directory.");
	}
	if (packageSha256.size() != 64 || validationReportSha256.size() != 64) {
		return FailHero(plan, "missing_or_invalid_hero_hash_pin", "Both Hero SHA-256 pins are required.");
	}
	const auto packageFs = (projectRoot / std::filesystem::path(plan.packagePath)).lexically_normal();
	const auto validationFs = (projectRoot / std::filesystem::path(plan.validationReportPath)).lexically_normal();
	std::string packageText, validationText;
	if (!ReadTextFile(packageFs, kMaxBoundBytes, &packageText)) return FailHero(plan, "hero_package_read_failed", "Hero package could not be read within the byte budget.");
	if (!ReadTextFile(validationFs, kMaxValidationBytes, &validationText)) return FailHero(plan, "hero_validation_read_failed", "Hero validation could not be read within the byte budget.");
	const std::string actualPackageHash = Sha256Text(packageText);
	const std::string actualValidationHash = Sha256Text(validationText);
	if (!EqualHash(actualPackageHash, packageSha256)) return FailHero(plan, "hero_package_sha256_mismatch", "Hero package SHA-256 pin mismatch.");
	if (!EqualHash(actualValidationHash, validationReportSha256)) return FailHero(plan, "hero_validation_sha256_mismatch", "Hero validation SHA-256 pin mismatch.");
	plan.packageSha256 = actualPackageHash;
	plan.validationReportSha256 = actualValidationHash;

	JsonValue validation;
	std::string parseError;
	if (!JsonParser(validationText).Parse(&validation, &parseError) || validation.type != JsonValue::Type::Object) {
		return FailHero(plan, "invalid_hero_validation_json", parseError.c_str());
	}
	std::string text;
	bool flag = false;
	double count = 0.0;
	double validationRoleCount = 0.0;
	double validationGroupCount = 0.0;
	JsonValue legalPathRoot;
	bool legalPathRootLoaded = false;
	if (!GetString(validation, "schema", &text) || text != "ai.native.hero.static_validation.report.v1" ||
		!GetString(validation, "status", &text) || text != "ReadyForReleaseBuildPreflight" ||
		!GetNumber(validation, "failedCheckCount", &count) || count != 0.0 ||
		!GetNumber(validation, "logicalSceneRoleCount", &validationRoleCount) ||
		!GetNumber(validation, "majorDesignObjectGroupCount", &validationGroupCount) ||
		!GetBool(validation, "productionWriteAuthorized", &flag) || flag ||
		!GetBool(validation, "productionSceneModified", &flag) || flag ||
		!GetBool(validation, "runtimeValidationPerformed", &flag) || flag ||
		(isHero001Package && (validationRoleCount != static_cast<double>(kHeroPlayableObjectCount) || validationGroupCount != 11.0)) ||
		(isHero002Package && (validationRoleCount < static_cast<double>(kHero002MinimumPlayableObjectCount) ||
			validationRoleCount > static_cast<double>(kHero002MaximumPlayableObjectCount) ||
			validationRoleCount != std::floor(validationRoleCount) || validationGroupCount != 21.0)) ||
		(isLevelCapabilityPackage &&
			(validationRoleCount <
				static_cast<double>(kLevelCapabilityMinimumObjectCount) ||
				validationRoleCount >
				static_cast<double>(kLevelCapabilityMaximumObjectCount) ||
				validationRoleCount != std::floor(validationRoleCount) ||
				validationGroupCount < 1.0 ||
				validationGroupCount >
				static_cast<double>(kLevelCapabilityMaximumMajorGroupCount)))) {
		return FailHero(plan, "hero_static_validation_not_ready", "Hero static validation schema, counts, status, or safety flags are invalid.");
	}
	if (isHero002Package || isLevelCapabilityPackage) {
		if (!GetString(validation, "legalPathValidationRef", &plan.legalPathValidationPath) ||
			!GetString(validation, "legalPathValidationSha256", &plan.legalPathValidationSha256)) {
			return FailHero(plan, "hero_l0_legal_path_gate_missing", "Hero 002 requires a pinned L0 legal-path validation before Runtime instantiation.");
		}
		plan.legalPathValidationPath = NormalizeRelativePath(plan.legalPathValidationPath);
		const char* legalPathPrefix = isHero002Package
			? kHero002PlayablePrefix
			: kLevelCapabilityFixturePrefix;
		if (!IsSafeRelativePath(plan.legalPathValidationPath, legalPathPrefix, "/legal_path_validation.report.json") ||
			HasLatestPathSegment(plan.legalPathValidationPath) ||
			std::filesystem::path(plan.packagePath).parent_path() != std::filesystem::path(plan.legalPathValidationPath).parent_path() ||
			plan.legalPathValidationSha256.size() != 64) {
			return FailHero(plan, "unsafe_hero_l0_legal_path_gate", "Hero 002 L0 legal-path validation must be hash-pinned from the same immutable revision.");
		}
		const auto legalPathFs = (projectRoot / std::filesystem::path(plan.legalPathValidationPath)).lexically_normal();
		std::string legalPathText;
		if (!ReadTextFile(legalPathFs, kMaxValidationBytes, &legalPathText)) {
			return FailHero(plan, "hero_l0_legal_path_gate_read_failed", "Hero 002 L0 legal-path validation could not be read within the byte budget.");
		}
		const std::string actualLegalPathHash = Sha256Text(legalPathText);
		if (!EqualHash(actualLegalPathHash, plan.legalPathValidationSha256)) {
			return FailHero(plan, "hero_l0_legal_path_gate_sha256_mismatch", "Hero 002 L0 legal-path validation SHA-256 pin mismatch.");
		}
		parseError.clear();
		if (!JsonParser(legalPathText).Parse(&legalPathRoot, &parseError) ||
			legalPathRoot.type != JsonValue::Type::Object) {
			return FailHero(plan, "invalid_hero_l0_legal_path_gate_json", parseError.c_str());
		}
		legalPathRootLoaded = true;
		const JsonValue* gatePolicy = legalPathRoot.Find("gatePolicy");
		const JsonValue* boundary = legalPathRoot.Find("evidenceBoundary");
		bool l0Passed = false;
		bool runtimeLaunchAllowed = false;
		bool gameLaunched = true;
		bool runtimeValidationPerformed = true;
		if (!GetString(legalPathRoot, "schema", &text) || text != "ai.native.hero.legal_path_gate.v1" ||
			!GetString(legalPathRoot, "status", &text) || text != "Passed" ||
			!GetBool(legalPathRoot, "l0LegalPathGatePassed", &l0Passed) || !l0Passed ||
			!gatePolicy || gatePolicy->type != JsonValue::Type::Object ||
			!GetBool(*gatePolicy, "runtimeLaunchAllowed", &runtimeLaunchAllowed) || !runtimeLaunchAllowed ||
			!boundary || boundary->type != JsonValue::Type::Object ||
			!GetBool(*boundary, "gameLaunched", &gameLaunched) || gameLaunched ||
			!GetBool(*boundary, "runtimeValidationPerformed", &runtimeValidationPerformed) || runtimeValidationPerformed) {
			return FailHero(plan, "hero_l0_legal_path_gate_not_passed", "Hero 002 is blocked before Runtime until the deterministic package-level legal-path gate passes.");
		}
		plan.legalPathValidationSha256 = actualLegalPathHash;
	}

	JsonValue package;
	parseError.clear();
	if (!JsonParser(packageText).Parse(&package, &parseError) || package.type != JsonValue::Type::Object) {
		return FailHero(plan, "invalid_hero_package_json", parseError.c_str());
	}
	double packageRoleCount = 0.0;
	double packageGroupCount = 0.0;
	double packageTopLevelCount = 0.0;
	double packageCompositeCount = 0.0;
	if (!GetString(package, "schema", &text) || text != "ai.native.hero.playable_level_package.v1" ||
		!GetString(package, "status", &text) || text != "ReadyForStaticValidation" ||
		!GetString(package, "draftSceneId", &plan.draftSceneId) ||
			(isHero001Package && plan.draftSceneId != "LDI_HERO_GRAYBOX_001") ||
			(isHero002Package && plan.draftSceneId != "LDI_HERO_GRAYBOX_002") ||
			(isLevelCapabilityPackage &&
				(plan.draftSceneId.empty() ||
					plan.draftSceneId.size() > kMaxStringLength)) ||
		!GetString(package, "revisionId", &plan.revisionId) || !IsStrictPathToken(plan.revisionId) ||
		!GetNumber(package, "logicalSceneRoleCount", &packageRoleCount) ||
		!GetNumber(package, "majorDesignObjectGroupCount", &packageGroupCount) ||
		!GetNumber(package, "topLevelSessionOwnedEntityCount", &packageTopLevelCount) ||
		!GetNumber(package, "compositeInternalRenderPartCount", &packageCompositeCount) ||
		!GetNumber(package, "dynamicBodyCount", &count) || count != 0.0 ||
		!GetNumber(package, "productionTriggerCount", &count) || count != 0.0 ||
		!GetBool(package, "productionWriteAuthorized", &flag) || flag ||
		!GetBool(package, "productionSceneModified", &flag) || flag ||
		!GetBool(package, "completionLockedBeforeGoalConfirmation", &flag) || !flag ||
		(isHero001Package && (packageRoleCount != static_cast<double>(kHeroPlayableObjectCount) || packageGroupCount != 11.0 || packageTopLevelCount != static_cast<double>(kHeroPlayableObjectCount) || packageCompositeCount != 6.0)) ||
		(isHero002Package && (packageRoleCount < static_cast<double>(kHero002MinimumPlayableObjectCount) ||
			packageRoleCount > static_cast<double>(kHero002MaximumPlayableObjectCount) ||
			packageRoleCount != std::floor(packageRoleCount) || packageGroupCount != 21.0 ||
			packageTopLevelCount != packageRoleCount || packageCompositeCount != 0.0 ||
			validationRoleCount != packageRoleCount || validationGroupCount != packageGroupCount)) ||
		(isLevelCapabilityPackage &&
			(packageRoleCount <
				static_cast<double>(kLevelCapabilityMinimumObjectCount) ||
				packageRoleCount >
				static_cast<double>(kLevelCapabilityMaximumObjectCount) ||
				packageRoleCount != std::floor(packageRoleCount) ||
				packageGroupCount < 1.0 ||
				packageGroupCount >
				static_cast<double>(kLevelCapabilityMaximumMajorGroupCount) ||
				packageTopLevelCount != packageRoleCount ||
				packageCompositeCount != 0.0 ||
				validationRoleCount != packageRoleCount ||
				validationGroupCount != packageGroupCount))) {
		return FailHero(plan, "hero_package_not_ready", "Hero package identity, counts, status, or safety flags are invalid.");
	}
	if (isHero002Package) {
		std::string selectedCandidateId;
		bool macroTopologyPreserved = false;
		bool meaninglessSimplificationDetected = true;
		if (!GetString(package, "selectedCandidateId", &selectedCandidateId) || selectedCandidateId != "HERO-002-CANDIDATE-C" ||
			!GetBool(package, "macroTopologyPreserved", &macroTopologyPreserved) || !macroTopologyPreserved ||
			!GetBool(package, "meaninglessSimplificationDetected", &meaninglessSimplificationDetected) || meaninglessSimplificationDetected) {
			return FailHero(plan, "hero_002_candidate_identity_or_topology_invalid", "Hero 002 must remain the selected Candidate C without macro-topology simplification.");
		}
	}

	const std::set<std::string> allowedPrefabs = {
		"gameplay.anchor.player_start", "graybox.surface.plane", "graybox.block.cube",
		"graybox.marker.sphere", "graybox.marker.capsule",
		"primitive.ai_construction_cube", "primitive.ai_construction_sphere",
		"primitive.ai_construction_capsule", "primitive.ai_construction_cylinder",
		"primitive.ai_construction_cone",
		"hero.graybox.composite.low_interaction_console",
		"hero.graybox.composite.exit_frame_short_corridor"
	};
	const std::set<std::string> allowedColliderPolicies = {
		"temporary_static_support_surface", "temporary_static_wall", "temporary_static_boundary",
		"temporary_static_ramp", "temporary_static_goal_console_body",
		"temporary_static_completion_frame", "none_visual_only"
	};
	const std::set<std::string> expectedRoles = {
		"ROLE-PLAYER-START", "ROLE-ENTRY-SUPPORT", "ROLE-ENTRY-FRAME-LEFT", "ROLE-ENTRY-FRAME-RIGHT",
		"ROLE-ORIENTATION-SUPPORT", "ROLE-ORIENTATION-FRAME", "ROLE-TRANSITION-SUPPORT",
		"ROLE-TRANSITION-WALL-LEFT", "ROLE-TRANSITION-WALL-RIGHT", "ROLE-TRANSITION-FRAME-TOP",
		"ROLE-COURTYARD-SUPPORT", "ROLE-LANDMARK-SEPARATION-BOUNDARY", "ROLE-LANDMARK",
		"ROLE-LANDMARK-FIN-LEFT", "ROLE-LANDMARK-FIN-RIGHT", "ROLE-PRIMARY-SUPPORT",
		"ROLE-PRIMARY-OUTER-BOUNDARY", "ROLE-SECONDARY-SUPPORT", "ROLE-SECONDARY-RAMP",
		"ROLE-SECONDARY-OUTER-BOUNDARY", "ROLE-SECONDARY-REACQUISITION-FRAME",
		"ROLE-RECONVERGENCE-SUPPORT", "ROLE-RECONVERGENCE-FRAME", "ROLE-GOAL-PEDESTAL",
		"ROLE-GOAL-MARKER", "ROLE-COMPLETION-FRAME", "ROLE-COMPLETION-MARKER",
		"ROLE-PRIMARY-ENTRY-FRAME", "ROLE-SECONDARY-ENTRY-FRAME"
	};
	const JsonValue* objects = package.Find("objects");
	const size_t expectedObjectCount =
		(isHero002Package || isLevelCapabilityPackage)
		? static_cast<size_t>(packageRoleCount)
		: kHeroPlayableObjectCount;
	if (!objects || objects->type != JsonValue::Type::Array || objects->array.size() != expectedObjectCount) {
		return FailHero(plan, "invalid_hero_object_count", "Hero package object count does not match the selected bounded revision contract.");
	}
	std::unordered_set<std::string> objectIds, roleIds;
	std::set<std::string> actualMajorGroups;
	size_t compositeCount = 0;
	for (const JsonValue& item : objects->array) {
		if (item.type != JsonValue::Type::Object) return FailHero(plan, "invalid_hero_object", "Every Hero object must be an object.");
		AiHeroPlayableDraftObject object;
		if (!GetString(item, "objectId", &object.objectId) || !objectIds.insert(object.objectId).second ||
			!GetString(item, "sceneRoleId", &object.sceneRoleId) || !roleIds.insert(object.sceneRoleId).second ||
				(isHero001Package && expectedRoles.find(object.sceneRoleId) == expectedRoles.end()) ||
			!GetString(item, "majorObjectId", &object.majorObjectId) ||
			!GetString(item, "semanticRole", &object.semanticRole) ||
			!GetString(item, "designPurpose", &object.designPurpose) ||
			!GetString(item, "zoneId", &object.zoneId) ||
			!GetString(item, "prefabId", &object.prefabId) || allowedPrefabs.find(object.prefabId) == allowedPrefabs.end() ||
			!GetString(item, "visualCategory", &object.visualCategory) ||
			!GetString(item, "colliderPolicy", &object.colliderPolicy) || allowedColliderPolicies.find(object.colliderPolicy) == allowedColliderPolicies.end() ||
			!GetString(item, "supportRelationship", &object.supportRelationship) ||
			!GetString(item, "sessionOwnershipPolicy", &object.sessionOwnershipPolicy) || object.sessionOwnershipPolicy != "hero_session_owned_ephemeral_exact_cleanup") {
			return FailHero(plan, "invalid_hero_object_contract", "Hero object identity, role, prefab, collider, or ownership contract is invalid.");
		}
		if (!GetString(item, "sourceOperatorId", &object.sourceOperatorId)) {
			if (isHero002Package || isLevelCapabilityPackage) {
				return FailHero(
					plan,
					"hero_source_operator_missing",
					"Hero 002 objects must preserve their source spatial operator identity.");
			}
			object.sourceOperatorId = "legacy_unspecified";
		}
		const JsonValue* transform = item.Find("transform");
		if (!transform || transform->type != JsonValue::Type::Object ||
			!GetVec3(*transform, "position", &object.position, false) ||
			!GetVec3(*transform, "rotationEulerRadians", &object.rotationEulerRadians, false) ||
			!GetVec3(*transform, "scale", &object.scale, true)) {
			return FailHero(plan, "invalid_hero_object_transform", "Hero object transform is invalid or outside runtime budgets.");
		}
		actualMajorGroups.insert(object.majorObjectId);
		if (object.prefabId.rfind("hero.graybox.composite.", 0) == 0) ++compositeCount;
		plan.objects.push_back(std::move(object));
	}
	const JsonValue* routes = package.Find("routes");
	const bool routeCountValid =
		routes &&
		routes->type == JsonValue::Type::Array &&
		(isLevelCapabilityPackage
			? routes->array.size() >= 1 && routes->array.size() <= 4
			: routes->array.size() == 2);
	if (!routeCountValid) {
		return FailHero(
			plan,
			"invalid_hero_route_count",
			"Hero playable packages must expose exactly two bounded route plans.");
	}
	std::unordered_set<std::string> routeIds;
	for (const JsonValue& routeValue : routes->array) {
		if (routeValue.type != JsonValue::Type::Object) {
			return FailHero(plan, "invalid_hero_route", "Every Hero route must be an object.");
		}
		AiHeroPlayableRoutePlan route;
		double derivedWorldDistance = 0.0;
		if (!GetString(routeValue, "routeId", &route.routeId) ||
			!routeIds.insert(route.routeId).second ||
			!GetString(routeValue, "spatialIdentity", &route.spatialIdentity) ||
			!GetNumber(routeValue, "derivedWorldDistance", &derivedWorldDistance) ||
			derivedWorldDistance <= 0.0 || derivedWorldDistance > 2000.0) {
			return FailHero(
				plan,
				"invalid_hero_route_contract",
				"Hero route identity or derived distance is invalid.");
		}
		route.derivedWorldDistance = static_cast<float>(derivedWorldDistance);
		const JsonValue* checkpoints = routeValue.Find("checkpoints");
		if (!checkpoints || checkpoints->type != JsonValue::Type::Array ||
			checkpoints->array.size() < 2 || checkpoints->array.size() > 128) {
			return FailHero(
				plan,
				"invalid_hero_route_checkpoints",
				"Hero routes require a bounded checkpoint array.");
		}
		std::unordered_set<std::string> checkpointIds;
		for (const JsonValue& checkpointValue : checkpoints->array) {
			if (checkpointValue.type != JsonValue::Type::Object) {
				return FailHero(
					plan,
					"invalid_hero_route_checkpoint",
					"Every Hero route checkpoint must be an object.");
			}
			AiHeroPlayableRouteCheckpoint checkpoint;
			double x = 0.0;
			double y = 0.0;
			double z = 0.0;
			if (!GetString(checkpointValue, "checkpointId", &checkpoint.checkpointId) ||
				!checkpointIds.insert(checkpoint.checkpointId).second ||
				!GetString(checkpointValue, "evidenceRole", &checkpoint.evidenceRole) ||
				!GetNumber(checkpointValue, "x", &x) ||
				!GetNumber(checkpointValue, "y", &y) ||
				!GetNumber(checkpointValue, "z", &z) ||
				std::fabs(x) > kMaxAbsCoordinate ||
				std::fabs(y) > kMaxAbsCoordinate ||
				std::fabs(z) > kMaxAbsCoordinate) {
				return FailHero(
					plan,
					"invalid_hero_route_checkpoint_contract",
					"Hero route checkpoint identity or position is invalid.");
			}
			checkpoint.position = {
				static_cast<float>(x),
				static_cast<float>(y),
				static_cast<float>(z)
			};
			route.checkpoints.push_back(std::move(checkpoint));
		}
		plan.routes.push_back(std::move(route));
	}
	if (isHero002Package || isLevelCapabilityPackage) {
		if (!legalPathRootLoaded) {
			return FailHero(
				plan,
				"hero_l0_route_support_bindings_unavailable",
				"Hero 002 evaluator requires the already hash-pinned L0 route support bindings.");
		}
		const JsonValue* legalRoutes = legalPathRoot.Find("routes");
		if (!legalRoutes || legalRoutes->type != JsonValue::Type::Array) {
			return FailHero(
				plan,
				"hero_l0_route_support_bindings_missing",
				"Hero 002 L0 legal-path report must expose route checkpoint support identities.");
		}
		for (AiHeroPlayableRoutePlan& route : plan.routes) {
			const JsonValue* legalRoute = nullptr;
			for (const JsonValue& candidate : legalRoutes->array) {
				std::string candidateRouteId;
				if (candidate.type == JsonValue::Type::Object &&
					GetString(candidate, "routeId", &candidateRouteId) &&
					candidateRouteId == route.routeId) {
					legalRoute = &candidate;
					break;
				}
			}
			const JsonValue* legalCheckpoints =
				legalRoute ? legalRoute->Find("checkpoints") : nullptr;
			if (!legalCheckpoints ||
				legalCheckpoints->type != JsonValue::Type::Array) {
				return FailHero(
					plan,
					"hero_l0_route_support_route_missing",
					"Every package route must have a matching L0 route support record.");
			}
			for (AiHeroPlayableRouteCheckpoint& checkpoint : route.checkpoints) {
				const JsonValue* legalCheckpoint = nullptr;
				for (const JsonValue& candidate : legalCheckpoints->array) {
					std::string candidateCheckpointId;
					if (candidate.type == JsonValue::Type::Object &&
						GetString(
							candidate,
							"checkpointId",
							&candidateCheckpointId) &&
						candidateCheckpointId == checkpoint.checkpointId) {
						legalCheckpoint = &candidate;
						break;
					}
				}
				const JsonValue* supportIds =
					legalCheckpoint
					? legalCheckpoint->Find("supportObjectIds")
					: nullptr;
				if (!supportIds ||
					supportIds->type != JsonValue::Type::Array ||
					supportIds->array.empty() ||
					supportIds->array.size() > 16) {
					return FailHero(
						plan,
						"hero_l0_route_checkpoint_support_missing",
						"Every Hero 002 route checkpoint requires bounded support identities from L0.");
				}
				for (const JsonValue& supportId : supportIds->array) {
					if (supportId.type != JsonValue::Type::String ||
						supportId.string.empty() ||
						supportId.string.size() > kMaxStringLength ||
						objectIds.find(supportId.string) == objectIds.end()) {
						return FailHero(
							plan,
							"hero_l0_route_checkpoint_support_invalid",
							"L0 route checkpoint support identity must resolve to one package object.");
					}
					checkpoint.legalSupportObjectIds.push_back(
						supportId.string);
				}
			}
		}
	}
	if ((isHero001Package && (roleIds.size() != expectedRoles.size() || actualMajorGroups.size() != 11 || compositeCount != 2)) ||
		(isHero002Package && (roleIds.size() != expectedObjectCount || actualMajorGroups.size() != 21 || compositeCount != 0)) ||
		(isLevelCapabilityPackage &&
			(roleIds.size() != expectedObjectCount ||
				actualMajorGroups.size() !=
					static_cast<size_t>(packageGroupCount) ||
				compositeCount != 0))) {
		return FailHero(plan, "hero_role_group_or_composite_mismatch", "Hero role, major group, or composite counts do not match the frozen F1 plan.");
	}
	plan.valid = true;
	plan.message = isHero002Package
		? "Pinned selected Hero 002 Candidate C package, static validation, and L0 legal-path gate accepted for session-only playable instantiation."
		: (isLevelCapabilityPackage
			? "Pinned Level Capability fixture, static validation, and L0 legal-path gate accepted for session-only playable instantiation."
			: "Pinned bounded Hero F2 package and static validation accepted for session-only playable instantiation.");
	return plan;
}

AiHeroLevelDesignIntentContract LoadAiHeroLevelDesignIntentContract(
	const std::filesystem::path& projectRoot,
	const std::string& contractPath,
	const std::string& contractSha256) {
	AiHeroLevelDesignIntentContract contract;
	contract.contractPath = NormalizeRelativePath(contractPath);
	contract.contractSha256 = contractSha256;
	if (!IsSafeRelativePath(
		contract.contractPath,
		"AiNative/Knowledge/LevelDesign/hero002/",
		".json") ||
		HasLatestPathSegment(contract.contractPath)) {
		return FailIntent(
			contract,
			"unsafe_hero_intent_contract_path",
			"Hero design-intent contract must be an explicit project-relative Hero002 knowledge JSON.");
	}
	if (contractSha256.size() != 64) {
		return FailIntent(
			contract,
			"missing_or_invalid_hero_intent_hash_pin",
			"Hero design-intent contract requires one SHA-256 pin.");
	}
	const std::filesystem::path contractFs =
		(projectRoot / std::filesystem::path(contract.contractPath)).lexically_normal();
	std::string contractText;
	if (!ReadTextFile(contractFs, kMaxBoundBytes, &contractText)) {
		return FailIntent(
			contract,
			"hero_intent_contract_read_failed",
			"Hero design-intent contract could not be read within the byte budget.");
	}
	const std::string actualHash = Sha256Text(contractText);
	if (!EqualHash(actualHash, contractSha256)) {
		return FailIntent(
			contract,
			"hero_intent_contract_sha256_mismatch",
			"Hero design-intent contract SHA-256 pin mismatch.");
	}
	contract.contractSha256 = actualHash;

	JsonValue root;
	std::string parseError;
	if (!JsonParser(contractText).Parse(&root, &parseError) ||
		root.type != JsonValue::Type::Object) {
		return FailIntent(
			contract,
			"invalid_hero_intent_contract_json",
			parseError.c_str());
	}
	std::string schema;
	if (!GetString(root, "schema", &schema) ||
		(schema != "ai.native.level_design.intent_contract.v0.2" &&
			schema != "ai.native.level_design.intent_contract.v0.3" &&
			schema != "ai.native.level_design.intent_contract.v0.4") ||
		!GetString(root, "contractId", &contract.contractId)) {
		return FailIntent(
			contract,
			"unsupported_hero_intent_contract_schema",
			"Hero route evaluation requires intent contract schema v0.2/v0.3/v0.4 and one stable contractId.");
	}

	const JsonValue* identity = root.Find("routeIdentityEvaluationContract");
	double number = 0.0;
	if (!identity || identity->type != JsonValue::Type::Object ||
		!GetNumber(*identity, "corridorRadiusMeters", &number) ||
		number < 2.0 || number > 12.0) {
		return FailIntent(
			contract,
			"invalid_route_identity_corridor_contract",
			"Route identity contract requires a bounded corridorRadiusMeters.");
	}
	contract.routeIdentity.corridorRadiusMeters = static_cast<float>(number);
	if (schema == "ai.native.level_design.intent_contract.v0.3" ||
		schema == "ai.native.level_design.intent_contract.v0.4") {
		if (!GetString(
				*identity,
				"identityGranularity",
				&contract.routeIdentity.identityGranularity) ||
			contract.routeIdentity.identityGranularity !=
				"route_specific_centerline_or_declared_l0_support" ||
			!GetBool(
				*identity,
				"declaredSupportEnvelopeEnabled",
				&contract.routeIdentity.declaredSupportEnvelopeEnabled) ||
			!contract.routeIdentity.declaredSupportEnvelopeEnabled ||
			!GetString(
				*identity,
				"supportBindingSource",
				&contract.routeIdentity.supportBindingSource) ||
			contract.routeIdentity.supportBindingSource !=
				"hash_pinned_l0_legal_path_checkpoint_support") {
			return FailIntent(
				contract,
				"invalid_route_support_envelope_contract",
				"Intent v0.3 requires evaluator-only route support envelopes bound to the hash-pinned L0 checkpoint supports.");
		}
	}
	if (!GetNumber(*identity, "verticalToleranceMeters", &number) ||
		number < 0.5 || number > 8.0) {
		return FailIntent(
			contract,
			"invalid_route_identity_vertical_contract",
			"Route identity contract requires a bounded verticalToleranceMeters.");
	}
	contract.routeIdentity.verticalToleranceMeters = static_cast<float>(number);
	if (!GetNumber(*identity, "entryConsecutiveSamples", &number) ||
		number < 1.0 || number > 12.0) {
		return FailIntent(contract, "invalid_route_entry_hysteresis", "Route entry hysteresis is outside the bounded sample budget.");
	}
	contract.routeIdentity.entryConsecutiveSamples = static_cast<uint32_t>(number);
	if (!GetNumber(*identity, "entryProgressMaximum", &number) ||
		number < 0.2 || number > 0.9) {
		return FailIntent(contract, "invalid_route_entry_progress_maximum", "Route entry progress maximum is outside the bounded range.");
	}
	contract.routeIdentity.entryProgressMaximum = static_cast<float>(number);
	if (!GetNumber(*identity, "commitmentConsecutiveSamples", &number) ||
		number < 1.0 || number > 16.0) {
		return FailIntent(contract, "invalid_route_commitment_hysteresis", "Route commitment hysteresis is outside the bounded sample budget.");
	}
	contract.routeIdentity.commitmentConsecutiveSamples = static_cast<uint32_t>(number);
	if (!GetNumber(*identity, "exitConsecutiveSamples", &number) ||
		number < 1.0 || number > 16.0) {
		return FailIntent(contract, "invalid_route_exit_hysteresis", "Route exit hysteresis is outside the bounded sample budget.");
	}
	contract.routeIdentity.exitConsecutiveSamples = static_cast<uint32_t>(number);
	if (!GetNumber(*identity, "commitmentProgressMinimum", &number) ||
		number < 0.02 || number > 0.8) {
		return FailIntent(contract, "invalid_route_commitment_progress", "Route commitment progress threshold is outside the bounded range.");
	}
	contract.routeIdentity.commitmentProgressMinimum = static_cast<float>(number);
	if (!GetNumber(*identity, "reconvergenceRadiusMeters", &number) ||
		number < 2.0 || number > 12.0) {
		return FailIntent(contract, "invalid_route_reconvergence_radius", "Route reconvergence radius is outside the bounded range.");
	}
	contract.routeIdentity.reconvergenceRadiusMeters = static_cast<float>(number);
	if (!GetNumber(*identity, "meaningfulProgressDelta", &number) ||
		number < 0.005 || number > 0.25) {
		return FailIntent(contract, "invalid_route_progress_delta", "Route meaningful progress delta is outside the bounded range.");
	}
	contract.routeIdentity.meaningfulProgressDelta = static_cast<float>(number);
	contract.routeIdentity.valid = true;

	const auto readStringArray = [](const JsonValue& owner, const char* key, std::vector<std::string>& out) {
		const JsonValue* values = owner.Find(key);
		if (!values || values->type != JsonValue::Type::Array || values->array.size() > 32) return false;
		for (const JsonValue& value : values->array) {
			if (value.type != JsonValue::Type::String ||
				value.string.empty() ||
				value.string.size() > kMaxStringLength) return false;
			out.push_back(value.string);
		}
		return true;
	};

	const JsonValue* utilities = root.Find("routeUtilityContracts");
	if (!utilities || utilities->type != JsonValue::Type::Array ||
		utilities->array.size() != 2) {
		return FailIntent(
			contract,
			"invalid_route_utility_contract_count",
			"Hero002 requires exactly two route utility contracts.");
	}
	std::unordered_set<std::string> utilityRouteIds;
	for (const JsonValue& value : utilities->array) {
		if (value.type != JsonValue::Type::Object) {
			return FailIntent(contract, "invalid_route_utility_contract", "Every route utility contract must be an object.");
		}
		AiHeroRouteUtilityContract utility;
		if (!GetString(value, "routeId", &utility.routeId) ||
			!utilityRouteIds.insert(utility.routeId).second ||
			!GetString(value, "role", &utility.role) ||
			!GetString(value, "advantageHypothesis", &utility.advantageHypothesis) ||
			!GetString(value, "costHypothesis", &utility.costHypothesis) ||
			!GetString(value, "uniqueValueHypothesis", &utility.uniqueValueHypothesis) ||
			!GetString(value, "removalImpactHypothesis", &utility.removalImpactHypothesis) ||
			!readStringArray(value, "intendedPlayerProfiles", utility.intendedPlayerProfiles) ||
			!readStringArray(value, "requiredUniqueMilestones", utility.requiredUniqueMilestones) ||
			utility.requiredUniqueMilestones.empty()) {
			return FailIntent(
				contract,
				"invalid_route_utility_fields",
				"Route utility identity, hypotheses, profiles, and unique milestones are required.");
		}
		contract.routeUtilities.push_back(std::move(utility));
	}
	if (utilityRouteIds.find("ROUTE-PRIMARY") == utilityRouteIds.end() ||
		utilityRouteIds.find("ROUTE-SECONDARY") == utilityRouteIds.end()) {
		return FailIntent(
			contract,
			"hero_route_utility_identity_mismatch",
			"Hero002 utility contracts must bind Primary and Secondary routes.");
	}

	if (schema == "ai.native.level_design.intent_contract.v0.4") {
		const JsonValue* affordance =
			root.Find("routeChoiceAffordanceEvaluationContract");
		bool evaluationOnly = false;
		bool actorPolicyInput = true;
		if (!affordance ||
			affordance->type != JsonValue::Type::Object ||
			!GetBool(
				*affordance,
				"evaluationOnly",
				&evaluationOnly) ||
			!evaluationOnly ||
			!GetBool(
				*affordance,
				"actorPolicyInput",
				&actorPolicyInput) ||
			actorPolicyInput ||
			!GetString(
				*affordance,
				"evaluationWindow",
				&contract.routeChoiceAffordance.evaluationWindow) ||
			contract.routeChoiceAffordance.evaluationWindow !=
				"before_first_route_commitment") {
			return FailIntent(
				contract,
				"invalid_route_choice_affordance_contract",
				"Intent v0.4 requires one evaluator-only pre-commitment route-choice affordance contract.");
		}
		const JsonValue* routeBindings = affordance->Find("routes");
		if (!routeBindings ||
			routeBindings->type != JsonValue::Type::Array ||
			routeBindings->array.size() != 2) {
			return FailIntent(
				contract,
				"invalid_route_choice_affordance_route_count",
				"Route-choice affordance evaluation requires exactly two route bindings.");
		}
		std::unordered_set<std::string> affordanceRouteIds;
		std::unordered_set<std::string> affordanceObjectIds;
		for (const JsonValue& value : routeBindings->array) {
			AiHeroRouteChoiceAffordanceBinding binding;
			if (value.type != JsonValue::Type::Object ||
				!GetString(value, "routeId", &binding.routeId) ||
				!affordanceRouteIds.insert(binding.routeId).second ||
				!readStringArray(
					value,
					"cueObjectIds",
					binding.cueObjectIds) ||
				binding.cueObjectIds.empty() ||
				!GetNumber(
					value,
					"completeComponentCount",
					&number) ||
				number < 1.0 ||
				number > binding.cueObjectIds.size()) {
				return FailIntent(
					contract,
					"invalid_route_choice_affordance_binding",
					"Every route-choice affordance binding requires a unique route, bounded cue Object IDs, and complete-component threshold.");
			}
			binding.completeComponentCount =
				static_cast<uint32_t>(number);
			for (const std::string& objectId : binding.cueObjectIds) {
				if (!affordanceObjectIds.insert(objectId).second) {
					return FailIntent(
						contract,
						"ambiguous_route_choice_affordance_object",
						"A route-choice affordance Object ID may belong to only one route.");
				}
			}
			contract.routeChoiceAffordance.routes.push_back(
				std::move(binding));
		}
		if (affordanceRouteIds.find("ROUTE-PRIMARY") ==
				affordanceRouteIds.end() ||
			affordanceRouteIds.find("ROUTE-SECONDARY") ==
				affordanceRouteIds.end()) {
			return FailIntent(
				contract,
				"route_choice_affordance_identity_mismatch",
				"Route-choice affordance contract must bind Primary and Secondary routes.");
		}
		contract.routeChoiceAffordance.valid = true;
	}

	const JsonValue* constraints = root.Find("statefulAccessConstraints");
	if (!constraints || constraints->type != JsonValue::Type::Array ||
		constraints->array.empty() || constraints->array.size() > 16) {
		return FailIntent(
			contract,
			"invalid_stateful_access_constraint_count",
			"Hero002 requires a bounded non-empty stateful access constraint set.");
	}
	std::unordered_set<std::string> constraintIds;
	for (const JsonValue& value : constraints->array) {
		if (value.type != JsonValue::Type::Object) {
			return FailIntent(contract, "invalid_stateful_access_constraint", "Every stateful access constraint must be an object.");
		}
		AiHeroStatefulAccessConstraint constraint;
		if (!GetString(value, "constraintId", &constraint.constraintId) ||
			!constraintIds.insert(constraint.constraintId).second ||
			!GetString(value, "gateKind", &constraint.gateKind) ||
			!GetString(value, "fromBeat", &constraint.fromBeat) ||
			!GetString(value, "toBeat", &constraint.toBeat) ||
			!GetString(value, "routeId", &constraint.routeId) ||
			!GetString(value, "requiredStateToken", &constraint.requiredStateToken) ||
			!GetString(value, "unlockEvent", &constraint.unlockEvent) ||
			!GetString(value, "allowedDirection", &constraint.allowedDirection) ||
			!GetString(value, "runtimeInstantiation", &constraint.runtimeInstantiation) ||
			!GetBool(value, "consumesStateToken", &constraint.consumesStateToken) ||
			!GetBool(value, "physicalBarrierInstantiated", &constraint.physicalBarrierInstantiated)) {
			return FailIntent(
				contract,
				"invalid_stateful_access_constraint_fields",
				"Stateful access constraints require stable graph, state, direction, and runtime fields.");
		}
		if (constraint.gateKind != "state_conditional" &&
			constraint.gateKind != "key_lock" &&
			constraint.gateKind != "one_way" &&
			constraint.gateKind != "side_locked") {
			return FailIntent(
				contract,
				"unsupported_stateful_access_gate_kind",
				"Stateful access gate kind is outside the bounded vocabulary.");
		}
		contract.statefulAccessConstraints.push_back(std::move(constraint));
	}

	contract.valid = true;
	contract.message =
		"Pinned Hero002 route identity, route-choice affordance, utility, and stateful access contract accepted as evaluator-only context.";
	return contract;
}

AiLevelExperienceStatefulContract LoadAiLevelExperienceStatefulContract(
	const std::filesystem::path& projectRoot,
	const std::string& contractPath,
	const std::string& contractSha256) {
	AiLevelExperienceStatefulContract contract;
	contract.contractPath = NormalizeRelativePath(contractPath);
	contract.contractSha256 = contractSha256;
	if ((!IsSafeRelativePath(
			 contract.contractPath,
			 kLevelCapabilityContractPrefix,
			 ".json") &&
		 !IsSafeRelativePath(
			 contract.contractPath,
			 kLevelCurriculumContractPrefix,
			 ".json")) ||
		HasLatestPathSegment(contract.contractPath)) {
		return FailExperienceContract(
			contract,
			"unsafe_level_experience_contract_path",
			"Experience/stateful contract must be an explicit project-relative Capability Stack or Curriculum v1 runtime-contract JSON.");
	}
	if (contractSha256.size() != 64) {
		return FailExperienceContract(
			contract,
			"missing_or_invalid_level_experience_contract_hash_pin",
			"Experience/stateful contract requires one SHA-256 pin.");
	}
	const std::filesystem::path contractFs =
		(projectRoot / std::filesystem::path(contract.contractPath)).lexically_normal();
	std::string contractText;
	if (!ReadTextFile(contractFs, kMaxBoundBytes, &contractText)) {
		return FailExperienceContract(
			contract,
			"level_experience_contract_read_failed",
			"Experience/stateful contract could not be read within the byte budget.");
	}
	const std::string actualHash = Sha256Text(contractText);
	if (!EqualHash(actualHash, contractSha256)) {
		return FailExperienceContract(
			contract,
			"level_experience_contract_sha256_mismatch",
			"Experience/stateful contract SHA-256 pin mismatch.");
	}
	contract.contractSha256 = actualHash;

	JsonValue root;
	std::string parseError;
	if (!JsonParser(contractText).Parse(&root, &parseError) ||
		root.type != JsonValue::Type::Object) {
		return FailExperienceContract(
			contract,
			"invalid_level_experience_contract_json",
			parseError.c_str());
	}
	std::string schema;
	if (!GetString(root, "schema", &schema) ||
		(schema != "ai.native.level_design.experience_stateful_contract.v0.1" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.2" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.3" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.4" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.5" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.6" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.7" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.8" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.9" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.10" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.11" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.12" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.13" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.14" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.15" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.16" &&
			schema != "ai.native.level_design.experience_stateful_contract.v0.17") ||
		!GetString(root, "contractId", &contract.contractId) ||
		!GetBool(root, "productionWriteAuthorized", &contract.productionWriteAuthorized) ||
		contract.productionWriteAuthorized ||
		!GetBool(
			root,
			"contractConformanceEqualsDesignQuality",
			&contract.contractConformanceEqualsDesignQuality) ||
		contract.contractConformanceEqualsDesignQuality) {
		return FailExperienceContract(
			contract,
			"unsupported_level_experience_contract_schema_or_boundary",
			"Contract v0.1-v0.17 requires a stable contractId, productionWriteAuthorized=false, and contractConformanceEqualsDesignQuality=false.");
	}

	const auto readStringArray = [](
		const JsonValue& owner,
		const char* key,
		std::vector<std::string>& out) {
		const JsonValue* array = owner.Find(key);
		if (!array || array->type != JsonValue::Type::Array ||
			array->array.empty()) {
			return false;
		}
		out.clear();
		for (const JsonValue& value : array->array) {
			if (value.type != JsonValue::Type::String ||
				value.string.empty()) {
				return false;
			}
			out.push_back(value.string);
		}
		return true;
	};

	const JsonValue* threatShelter = root.Find("threatRelativeShelter");
	if (threatShelter && threatShelter->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool evaluationOnly = false;
		bool actorPolicyInput = true;
		bool sessionOwnedOccludersOnly = false;
		bool gameplayDamageSimulated = true;
		bool staticGeometryEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*threatShelter, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"threat_relative_shelter_enabled_missing",
				"threatRelativeShelter.enabled is required.");
		}
		contract.threatRelativeShelter.enabled = enabled;
		if (enabled) {
			const JsonValue* routes = threatShelter->Find("routeBindings");
			if ((schema !=
					"ai.native.level_design.experience_stateful_contract.v0.15" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.17") ||
				!GetBool(*threatShelter, "evaluationOnly", &evaluationOnly) ||
				!evaluationOnly ||
				!GetBool(*threatShelter, "actorPolicyInput", &actorPolicyInput) ||
				actorPolicyInput ||
				!GetString(
					*threatShelter,
					"threatSourceObjectId",
					&contract.threatRelativeShelter.threatSourceObjectId) ||
				!GetString(
					*threatShelter,
					"threatStateKind",
					&contract.threatRelativeShelter.threatStateKind) ||
				contract.threatRelativeShelter.threatStateKind !=
					"line_of_fire" ||
				!GetBool(
					*threatShelter,
					"sessionOwnedOccludersOnly",
					&sessionOwnedOccludersOnly) ||
				!sessionOwnedOccludersOnly ||
				!GetBool(
					*threatShelter,
					"gameplayDamageSimulated",
					&gameplayDamageSimulated) ||
				gameplayDamageSimulated ||
				!GetBool(
					*threatShelter,
					"staticGeometryEvidenceSufficient",
					&staticGeometryEvidenceSufficient) ||
				staticGeometryEvidenceSufficient ||
				!routes || routes->type != JsonValue::Type::Array ||
				routes->array.empty()) {
				return FailExperienceContract(
					contract,
					"invalid_threat_relative_shelter_boundary",
					"Threat-relative shelter requires v0.15-v0.17, one public source binding, evaluator-only policy, session-owned occluders, no simulated damage, and at least one route binding.");
			}
			if (!GetNumber(
					*threatShelter,
					"threatOriginHeightOffsetMeters",
					&number) || number < -2.0 || number > 4.0) {
				return FailExperienceContract(contract, "invalid_threat_origin_height", "Threat origin height offset is outside the bounded range.");
			}
			contract.threatRelativeShelter.threatOriginHeightOffsetMeters =
				static_cast<float>(number);
			if (!GetNumber(*threatShelter, "lowerBodyHeightMeters", &number) ||
				number < 0.2 || number > 0.8) {
				return FailExperienceContract(contract, "invalid_threat_lower_body_height", "Lower-body sample height is outside the bounded range.");
			}
			contract.threatRelativeShelter.lowerBodyHeightMeters =
				static_cast<float>(number);
			if (!GetNumber(*threatShelter, "torsoHeightMeters", &number) ||
				number < 0.8 || number > 1.4) {
				return FailExperienceContract(contract, "invalid_threat_torso_height", "Torso sample height is outside the bounded range.");
			}
			contract.threatRelativeShelter.torsoHeightMeters =
				static_cast<float>(number);
			if (!GetNumber(*threatShelter, "headHeightMeters", &number) ||
				number < 1.4 || number > 2.1) {
				return FailExperienceContract(contract, "invalid_threat_head_height", "Head sample height is outside the bounded range.");
			}
			contract.threatRelativeShelter.headHeightMeters =
				static_cast<float>(number);
			if (!GetNumber(*threatShelter, "maximumThreatRangeMeters", &number) ||
				number < 5.0 || number > 200.0) {
				return FailExperienceContract(contract, "invalid_threat_range", "Maximum threat range is outside the bounded range.");
			}
			contract.threatRelativeShelter.maximumThreatRangeMeters =
				static_cast<float>(number);
			if (!GetNumber(*threatShelter, "minimumSampleSeparationMeters", &number) ||
				number < 0.25 || number > 4.0) {
				return FailExperienceContract(contract, "invalid_threat_sample_separation", "Threat sample separation is outside the bounded range.");
			}
			contract.threatRelativeShelter.minimumSampleSeparationMeters =
				static_cast<float>(number);
			std::unordered_set<std::string> routeIds;
			for (const JsonValue& value : routes->array) {
				AiLevelThreatRelativeShelterRouteBinding binding;
				if (value.type != JsonValue::Type::Object ||
					!GetString(value, "routeId", &binding.routeId) ||
					!GetString(
						value,
						"relationshipHypothesis",
						&binding.relationshipHypothesis) ||
					(binding.relationshipHypothesis != "sheltered" &&
					 binding.relationshipHypothesis != "exposed" &&
					 binding.relationshipHypothesis != "unknown") ||
					!routeIds.insert(binding.routeId).second) {
					return FailExperienceContract(
						contract,
						"invalid_threat_route_binding",
						"Threat-relative route bindings require unique route IDs and one bounded relationship hypothesis.");
				}
				contract.threatRelativeShelter.routes.push_back(
					std::move(binding));
			}
			contract.threatRelativeShelter.evaluationOnly = true;
			contract.threatRelativeShelter.actorPolicyInput = false;
			contract.threatRelativeShelter.sessionOwnedOccludersOnly = true;
			contract.threatRelativeShelter.gameplayDamageSimulated = false;
			contract.threatRelativeShelter.staticGeometryEvidenceSufficient = false;
			contract.threatRelativeShelter.valid = true;
		}
	}

	const JsonValue* publicThreatChoice = root.Find("publicThreatChoice");
	if (publicThreatChoice &&
		publicThreatChoice->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = false;
		bool publicVisualEvidenceOnly = false;
		bool hiddenRouteIdentityConsumed = true;
		bool hiddenObjectTransformsConsumed = true;
		bool threatEvaluatorResultsConsumed = true;
		bool controlTreatmentRequired = false;
		bool staticGeometryEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*publicThreatChoice, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"public_threat_choice_enabled_missing",
				"publicThreatChoice.enabled is required.");
		}
		contract.publicThreatChoice.enabled = enabled;
		if (enabled) {
			if ((schema !=
					"ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.17") ||
				!contract.threatRelativeShelter.valid ||
				!GetBool(
					*publicThreatChoice,
					"actorPolicyInput",
					&actorPolicyInput) ||
				!actorPolicyInput ||
				!GetString(
					*publicThreatChoice,
					"decisionPhase",
					&contract.publicThreatChoice.decisionPhase) ||
				contract.publicThreatChoice.decisionPhase !=
					"first_decision" ||
				!GetString(
					*publicThreatChoice,
					"threatSourceObjectId",
					&contract.publicThreatChoice.threatSourceObjectId) ||
				contract.publicThreatChoice.threatSourceObjectId !=
					contract.threatRelativeShelter.threatSourceObjectId ||
				!GetString(
					*publicThreatChoice,
					"threatSourceSemanticRole",
					&contract.publicThreatChoice.threatSourceSemanticRole) ||
				contract.publicThreatChoice.threatSourceSemanticRole.find(
					"threat_source") == std::string::npos ||
				!GetString(
					*publicThreatChoice,
					"sensorModel",
					&contract.publicThreatChoice.sensorModel) ||
				contract.publicThreatChoice.sensorModel !=
					"visible_source_observed_entry_local_trajectory_raycast") {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_choice_binding",
					"Public threat choice requires v0.16-v0.17, the same public source as the evaluator-only shelter contract, first-decision scope, and the bounded visible-source local trajectory sensor model.");
			}
			if (!GetNumber(
					*publicThreatChoice,
					"maximumThreatObservationDistanceMeters",
					&number) ||
				number < 20.0 || number > 180.0) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_observation_distance",
					"Public threat observation distance is outside the bounded range.");
			}
			contract.publicThreatChoice
				.maximumThreatObservationDistanceMeters =
					static_cast<float>(number);
			if (!GetNumber(
					*publicThreatChoice,
					"candidateLookaheadDistanceMeters",
					&number) ||
				number < 2.0 || number > 12.0) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_candidate_lookahead",
					"Public threat candidate lookahead is outside the bounded range.");
			}
			contract.publicThreatChoice.candidateLookaheadDistanceMeters =
				static_cast<float>(number);
			if (!GetNumber(
					*publicThreatChoice,
					"candidateLongitudinalSampleCount",
					&number) ||
				number < 2.0 || number > 5.0 ||
				std::floor(number) != number) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_candidate_sample_count",
					"Public threat candidate sample count must be an integer between two and five.");
			}
			contract.publicThreatChoice.candidateLongitudinalSampleCount =
				static_cast<uint32_t>(number);
			if (!GetNumber(
					*publicThreatChoice,
					"bodyHeightMeters",
					&number) ||
				number < 0.5 || number > 2.0) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_body_height",
					"Public threat body height is outside the bounded range.");
			}
			contract.publicThreatChoice.bodyHeightMeters =
				static_cast<float>(number);
			if (!GetNumber(
					*publicThreatChoice,
					"minimumExposureRatioDelta",
					&number) ||
				number < 0.05 || number > 0.75) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_minimum_delta",
					"Public threat exposure delta is outside the bounded range.");
			}
			contract.publicThreatChoice.minimumExposureRatioDelta =
				static_cast<float>(number);
			if (!GetNumber(
					*publicThreatChoice,
					"threatPreferenceWeight",
					&number) ||
				number < 1.0 || number > 12.0) {
				return FailExperienceContract(
					contract,
					"invalid_public_threat_preference_weight",
					"Public threat preference weight is outside the bounded range.");
			}
			contract.publicThreatChoice.threatPreferenceWeight =
				static_cast<float>(number);
			if (!GetBool(
					*publicThreatChoice,
					"publicVisualEvidenceOnly",
					&publicVisualEvidenceOnly) ||
				!publicVisualEvidenceOnly ||
				!GetBool(
					*publicThreatChoice,
					"hiddenRouteIdentityConsumed",
					&hiddenRouteIdentityConsumed) ||
				hiddenRouteIdentityConsumed ||
				!GetBool(
					*publicThreatChoice,
					"hiddenObjectTransformsConsumed",
					&hiddenObjectTransformsConsumed) ||
				hiddenObjectTransformsConsumed ||
				!GetBool(
					*publicThreatChoice,
					"threatEvaluatorResultsConsumed",
					&threatEvaluatorResultsConsumed) ||
				threatEvaluatorResultsConsumed ||
				!GetBool(
					*publicThreatChoice,
					"controlTreatmentRequired",
					&controlTreatmentRequired) ||
				!controlTreatmentRequired ||
				!GetBool(
					*publicThreatChoice,
					"staticGeometryEvidenceSufficient",
					&staticGeometryEvidenceSufficient) ||
				staticGeometryEvidenceSufficient) {
				return FailExperienceContract(
					contract,
					"public_threat_choice_proxy_guard_missing",
					"Public threat choice requires visible evidence only, no hidden route or Transform input, no evaluator-result leakage, an explicit control/treatment condition, and fresh Runtime physics rather than static geometry sufficiency.");
			}
			contract.publicThreatChoice.actorPolicyInput = true;
			contract.publicThreatChoice.publicVisualEvidenceOnly = true;
			contract.publicThreatChoice.hiddenRouteIdentityConsumed = false;
			contract.publicThreatChoice.hiddenObjectTransformsConsumed = false;
			contract.publicThreatChoice.threatEvaluatorResultsConsumed = false;
			contract.publicThreatChoice.controlTreatmentRequired = true;
			contract.publicThreatChoice.staticGeometryEvidenceSufficient = false;
			contract.publicThreatChoice.valid = true;
		}
	}

	const JsonValue* threatExposureOutcome =
		root.Find("threatExposureOutcome");
	if (threatExposureOutcome &&
		threatExposureOutcome->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = true;
		bool shadowActiveComparisonRequired = false;
		bool sessionOnly = false;
		bool combatBaselineRestoreRequired = false;
		bool hiddenRouteIdentityConsumedForApplication = true;
		bool staticGeometryEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*threatExposureOutcome, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"threat_exposure_outcome_enabled_missing",
				"threatExposureOutcome.enabled is required.");
		}
		contract.threatExposureOutcome.enabled = enabled;
		if (enabled) {
			if (schema !=
					"ai.native.level_design.experience_stateful_contract.v0.17" ||
				!contract.publicThreatChoice.valid ||
				!GetBool(
					*threatExposureOutcome,
					"actorPolicyInput",
					&actorPolicyInput) ||
				actorPolicyInput ||
				!GetString(
					*threatExposureOutcome,
					"applicationPhase",
					&contract.threatExposureOutcome.applicationPhase) ||
				contract.threatExposureOutcome.applicationPhase !=
					"first_committed_route" ||
				!GetString(
					*threatExposureOutcome,
					"outcomeKind",
					&contract.threatExposureOutcome.outcomeKind) ||
				contract.threatExposureOutcome.outcomeKind !=
					"gameplay_combat_damage") {
				return FailExperienceContract(
					contract,
					"invalid_threat_exposure_outcome_binding",
					"Threat exposure outcome requires v0.17, the public threat choice source, first-committed-route scope, evaluator-only policy, and gameplay combat damage.");
			}
			if (!GetNumber(
					*threatExposureOutcome,
					"bodyHeightMeters",
					&number) ||
				number < 0.5 || number > 2.0) {
				return FailExperienceContract(contract, "invalid_threat_outcome_body_height", "Threat outcome body height is outside the bounded range.");
			}
			contract.threatExposureOutcome.bodyHeightMeters =
				static_cast<float>(number);
			if (!GetNumber(
					*threatExposureOutcome,
					"minimumSampleSeparationMeters",
					&number) ||
				number < 0.5 || number > 4.0) {
				return FailExperienceContract(contract, "invalid_threat_outcome_sample_separation", "Threat outcome sample separation is outside the bounded range.");
			}
			contract.threatExposureOutcome.minimumSampleSeparationMeters =
				static_cast<float>(number);
			if (!GetNumber(
					*threatExposureOutcome,
					"damagePerDirectExposureSample",
					&number) ||
				number <= 0.0 || number > 10.0) {
				return FailExperienceContract(contract, "invalid_threat_outcome_damage_per_sample", "Threat outcome damage per sample is outside the bounded range.");
			}
			contract.threatExposureOutcome.damagePerDirectExposureSample =
				static_cast<float>(number);
			if (!GetNumber(
					*threatExposureOutcome,
					"maximumCumulativeDamage",
					&number) ||
				number < 5.0 || number > 60.0) {
				return FailExperienceContract(contract, "invalid_threat_outcome_damage_cap", "Threat outcome cumulative damage cap is outside the bounded range.");
			}
			contract.threatExposureOutcome.maximumCumulativeDamage =
				static_cast<float>(number);
			if (!GetBool(
					*threatExposureOutcome,
					"shadowActiveComparisonRequired",
					&shadowActiveComparisonRequired) ||
				!shadowActiveComparisonRequired ||
				!GetBool(
					*threatExposureOutcome,
					"sessionOnly",
					&sessionOnly) ||
				!sessionOnly ||
				!GetBool(
					*threatExposureOutcome,
					"combatBaselineRestoreRequired",
					&combatBaselineRestoreRequired) ||
				!combatBaselineRestoreRequired ||
				!GetBool(
					*threatExposureOutcome,
					"hiddenRouteIdentityConsumedForApplication",
					&hiddenRouteIdentityConsumedForApplication) ||
				hiddenRouteIdentityConsumedForApplication ||
				!GetBool(
					*threatExposureOutcome,
					"staticGeometryEvidenceSufficient",
					&staticGeometryEvidenceSufficient) ||
				staticGeometryEvidenceSufficient) {
				return FailExperienceContract(
					contract,
					"threat_exposure_outcome_safety_guard_missing",
					"Threat outcome requires shadow/active comparison, session-only mutation, combat baseline restoration, no route-id application leak, and fresh Runtime evidence.");
			}
			contract.threatExposureOutcome.actorPolicyInput = false;
			contract.threatExposureOutcome.shadowActiveComparisonRequired = true;
			contract.threatExposureOutcome.sessionOnly = true;
			contract.threatExposureOutcome.combatBaselineRestoreRequired = true;
			contract.threatExposureOutcome.hiddenRouteIdentityConsumedForApplication = false;
			contract.threatExposureOutcome.staticGeometryEvidenceSufficient = false;
			contract.threatExposureOutcome.valid = true;
		}
	}

	const JsonValue* information = root.Find("informationValue");
	if (information && information->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool evaluationOnly = false;
		bool actorPolicyInput = true;
		bool markerOnlyEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*information, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"information_value_enabled_missing",
				"informationValue.enabled is required.");
		}
		contract.informationValue.enabled = enabled;
		if (enabled) {
			if (!GetBool(*information, "evaluationOnly", &evaluationOnly) ||
				!evaluationOnly ||
				!GetBool(*information, "actorPolicyInput", &actorPolicyInput) ||
				actorPolicyInput ||
				!GetString(*information, "sourceViewObjectId", &contract.informationValue.sourceViewObjectId) ||
				!GetString(*information, "observationViewObjectId", &contract.informationValue.observationViewObjectId) ||
				!GetString(*information, "informationTargetObjectId", &contract.informationValue.informationTargetObjectId) ||
				!GetString(*information, "requiredOccluderObjectId", &contract.informationValue.requiredOccluderObjectId) ||
				!GetNumber(*information, "eyeHeightMeters", &number) ||
				number < 1.0 || number > 2.2) {
				return FailExperienceContract(
					contract,
					"invalid_information_value_binding",
					"Enabled information value requires evaluator-only exact object bindings and a bounded eye height.");
			}
			const JsonValue* boundOccluders =
				information->Find("boundOccluderObjectIds");
			if (boundOccluders) {
				if (!readStringArray(
						*information,
						"boundOccluderObjectIds",
						contract.informationValue.boundOccluderObjectIds) ||
					contract.informationValue.boundOccluderObjectIds.size() > 8) {
					return FailExperienceContract(
						contract,
						"invalid_information_occluder_group",
						"boundOccluderObjectIds must contain one to eight exact object ids.");
				}
				std::unordered_set<std::string> uniqueOccluders;
				for (const std::string& objectId :
					contract.informationValue.boundOccluderObjectIds) {
					if (!uniqueOccluders.insert(objectId).second) {
						return FailExperienceContract(
							contract,
							"duplicate_information_occluder_group_member",
							"Every bound information occluder member must be unique.");
					}
				}
				if (contract.informationValue.boundOccluderObjectIds.empty() ||
					contract.informationValue.boundOccluderObjectIds.front() !=
						contract.informationValue.requiredOccluderObjectId) {
					return FailExperienceContract(
						contract,
						"primary_information_occluder_not_first_group_member",
						"The legacy primary requiredOccluderObjectId must remain the first boundOccluderObjectIds member so physical and GPU diagnostic identity stay aligned.");
				}
			}
			else {
				contract.informationValue.boundOccluderObjectIds = {
					contract.informationValue.requiredOccluderObjectId
				};
			}
			contract.informationValue.eyeHeightMeters = static_cast<float>(number);
			if (!GetNumber(*information, "sourceMaximumVisibleAreaRatio", &number) ||
				number < 0.0 || number > 0.05) {
				return FailExperienceContract(contract, "invalid_information_source_visibility_threshold", "Source visible-area threshold is outside the bounded range.");
			}
			contract.informationValue.sourceMaximumVisibleAreaRatio = static_cast<float>(number);
			if (!GetNumber(*information, "observationMinimumVisibleAreaRatio", &number) ||
				number <= 0.0 || number > 0.25) {
				return FailExperienceContract(contract, "invalid_information_observation_visibility_threshold", "Observation visible-area threshold is outside the bounded range.");
			}
			contract.informationValue.observationMinimumVisibleAreaRatio = static_cast<float>(number);
			if (!GetNumber(*information, "viewpointToleranceMeters", &number) ||
				number < 0.25 || number > 4.0) {
				return FailExperienceContract(contract, "invalid_information_viewpoint_tolerance", "Information viewpoint tolerance is outside the bounded range.");
			}
			contract.informationValue.viewpointToleranceMeters = static_cast<float>(number);
			if (!GetBool(*information, "sourceRequiresBoundOccluder", &contract.informationValue.sourceRequiresBoundOccluder) ||
				!contract.informationValue.sourceRequiresBoundOccluder ||
				!GetBool(*information, "observationRequiresClearLineOfSight", &contract.informationValue.observationRequiresClearLineOfSight) ||
				!contract.informationValue.observationRequiresClearLineOfSight ||
				!GetBool(*information, "markerOnlyEvidenceSufficient", &markerOnlyEvidenceSufficient) ||
				markerOnlyEvidenceSufficient) {
				return FailExperienceContract(
					contract,
					"information_value_proxy_guard_missing",
					"Information value requires a bound source occluder, clear observation sightline, and markerOnlyEvidenceSufficient=false.");
			}
			contract.informationValue.evaluationOnly = true;
			contract.informationValue.actorPolicyInput = false;
			contract.informationValue.markerOnlyEvidenceSufficient = false;
			contract.informationValue.valid = true;
		}
	}

	const JsonValue* consequence = root.Find("informationConsequence");
	if (consequence && consequence->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = false;
		bool hiddenTargetCoordinatesConsumed = true;
		bool staticVisibilityEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*consequence, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"information_consequence_enabled_missing",
				"informationConsequence.enabled is required.");
		}
		contract.informationConsequence.enabled = enabled;
		if (enabled) {
			if ((schema != "ai.native.level_design.experience_stateful_contract.v0.2" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.3" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.4" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.5" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.6" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.7" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.8" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.9" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.10" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.11" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.15" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.17") ||
				!contract.informationValue.valid ||
				!GetBool(*consequence, "actorPolicyInput", &actorPolicyInput) ||
				!actorPolicyInput ||
				!GetString(*consequence, "cueObjectId", &contract.informationConsequence.cueObjectId) ||
				!GetString(*consequence, "sourceStartObjectId", &contract.informationConsequence.sourceStartObjectId) ||
				!GetString(*consequence, "observationStartObjectId", &contract.informationConsequence.observationStartObjectId) ||
				!GetString(*consequence, "effectKind", &contract.informationConsequence.effectKind) ||
				(contract.informationConsequence.effectKind !=
						"visibility_gated_approach" &&
				 contract.informationConsequence.effectKind !=
						"visibility_gated_downstream_choice") ||
				!GetNumber(*consequence, "maximumDecisionSteps", &number) ||
				number < 3.0 || number > 40.0) {
				return FailExperienceContract(
					contract,
					"invalid_information_consequence_binding",
					"Enabled information consequence requires a valid information-value contract, exact cue/start bindings, one supported effect kind, and a bounded step budget.");
			}
			contract.informationConsequence.maximumDecisionSteps =
				static_cast<uint32_t>(number);
			if (!GetNumber(*consequence, "targetReachRadiusMeters", &number) ||
				number < 1.0 || number > 5.0) {
				return FailExperienceContract(
					contract,
					"invalid_information_consequence_reach_radius",
					"Information-consequence target reach radius is outside the bounded range.");
			}
			contract.informationConsequence.targetReachRadiusMeters =
				static_cast<float>(number);
			if (!GetNumber(*consequence, "minimumTreatmentProgressMeters", &number) ||
				number < 0.25 || number > 10.0) {
				return FailExperienceContract(
					contract,
					"invalid_information_consequence_progress_threshold",
					"Information-consequence progress threshold is outside the bounded range.");
			}
			contract.informationConsequence.minimumTreatmentProgressMeters =
				static_cast<float>(number);
			if (contract.informationConsequence.effectKind ==
				"visibility_gated_downstream_choice") {
				bool sameDecisionStartRequired = false;
				const JsonValue* entries =
					consequence->Find("downstreamRouteEntries");
				if ((schema !=
						"ai.native.level_design.experience_stateful_contract.v0.6" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.7" &&
					 schema !=
							"ai.native.level_design.experience_stateful_contract.v0.8" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.9" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.10" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.11" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.15" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.16" &&
					 schema !=
						"ai.native.level_design.experience_stateful_contract.v0.17") ||
					!GetString(
						*consequence,
						"sharedDecisionStartObjectId",
						&contract.informationConsequence
							.sharedDecisionStartObjectId) ||
					!GetString(
						*consequence,
						"intendedPayoffRouteId",
						&contract.informationConsequence
							.intendedPayoffRouteId) ||
					!GetBool(
						*consequence,
						"sameDecisionStartRequired",
						&sameDecisionStartRequired) ||
					!sameDecisionStartRequired ||
					!GetNumber(
						*consequence,
						"routeCommitmentRadiusMeters",
						&number) ||
					number < 1.0 || number > 10.0 ||
					!entries ||
					entries->type != JsonValue::Type::Array ||
					entries->array.size() != 2) {
					return FailExperienceContract(
						contract,
						"invalid_downstream_choice_consequence_binding",
						"Downstream-choice consequence requires v0.6, one shared decision start, exactly two route entries, one intended payoff route, and a bounded commitment radius.");
				}
				contract.informationConsequence
					.routeCommitmentRadiusMeters =
						static_cast<float>(number);
				contract.informationConsequence
					.sameDecisionStartRequired = true;
				const JsonValue* guidanceKind =
					consequence->Find("decisionGuidanceKind");
				const JsonValue* visibleSignalMeaning =
					consequence->Find("visibleSignalMeaning");
				const JsonValue* meaningWithoutCue =
					consequence->Find(
						"visibleSignalMeaningAvailableWithoutCue");
				if (guidanceKind &&
					!GetString(
						*consequence,
						"decisionGuidanceKind",
						&contract.informationConsequence
							.decisionGuidanceKind)) {
					return FailExperienceContract(
						contract,
						"invalid_information_decision_guidance_kind",
						"decisionGuidanceKind must be a string when present.");
				}
				if (visibleSignalMeaning &&
					!GetString(
						*consequence,
						"visibleSignalMeaning",
						&contract.informationConsequence
							.visibleSignalMeaning)) {
					return FailExperienceContract(
						contract,
						"invalid_visible_signal_meaning",
						"visibleSignalMeaning must be a string when present.");
				}
				if (meaningWithoutCue &&
					!GetBool(
						*consequence,
						"visibleSignalMeaningAvailableWithoutCue",
						&contract.informationConsequence
							.visibleSignalMeaningAvailableWithoutCue)) {
					return FailExperienceContract(
						contract,
						"invalid_visible_signal_meaning_boundary",
						"visibleSignalMeaningAvailableWithoutCue must be boolean when present.");
				}
				const bool semanticGuidance =
					contract.informationConsequence
						.decisionGuidanceKind ==
					"visible_signal_route_semantic";
				if ((!semanticGuidance &&
					 contract.informationConsequence
							.decisionGuidanceKind !=
						"remembered_target_bearing") ||
					(semanticGuidance &&
					 (contract.informationConsequence
							.visibleSignalMeaning.empty() ||
					  contract.informationConsequence
							.visibleSignalMeaningAvailableWithoutCue))) {
					return FailExperienceContract(
						contract,
						"invalid_visible_signal_route_semantic_contract",
						"Visible route-semantic guidance requires a non-empty meaning that remains unavailable until the cue is freshly observed.");
				}
				std::unordered_set<std::string> routeIds;
				std::unordered_set<std::string> objectIds;
				bool intendedRouteFound = false;
				for (const JsonValue& entry : entries->array) {
					AiLevelJourneyRouteEntryBinding binding;
					if (entry.type != JsonValue::Type::Object ||
						!GetString(entry, "routeId", &binding.routeId) ||
						!GetString(entry, "objectId", &binding.objectId) ||
						!routeIds.insert(binding.routeId).second ||
						!objectIds.insert(binding.objectId).second) {
						return FailExperienceContract(
							contract,
							"invalid_downstream_choice_route_entry",
							"Downstream-choice route entries require unique route and object identities.");
					}
					intendedRouteFound =
						intendedRouteFound ||
						binding.routeId ==
							contract.informationConsequence
								.intendedPayoffRouteId;
					contract.informationConsequence
						.downstreamRouteEntries.push_back(
							std::move(binding));
				}
				if (!intendedRouteFound) {
					return FailExperienceContract(
						contract,
						"downstream_choice_payoff_route_missing",
						"The intended payoff route must be one of the two downstream route entries.");
				}
				const JsonValue* outcome =
					consequence->Find("downstreamOutcome");
				if (schema ==
						"ai.native.level_design.experience_stateful_contract.v0.7" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.8" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.9" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.10" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.11" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.15" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.16" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.17") {
					const bool supportCrossSectionTrigger =
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.8" ||
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.9" ||
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.10" ||
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.15" ||
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.16" ||
						schema ==
							"ai.native.level_design.experience_stateful_contract.v0.17";
					bool outcomeEnabled = false;
					bool evaluationOnly = false;
					bool actorPolicyInput = true;
					bool activeCompletes = false;
					bool inactiveWrongBranch = false;
					bool visibleAfterCommitment = false;
					bool hiddenStateConsumed = true;
					bool staticSelectionSufficient = true;
					if (!outcome ||
						outcome->type != JsonValue::Type::Object ||
						!GetBool(*outcome, "enabled", &outcomeEnabled) ||
						!outcomeEnabled ||
						!GetBool(*outcome, "evaluationOnly", &evaluationOnly) ||
						!evaluationOnly ||
						!GetBool(*outcome, "actorPolicyInput", &actorPolicyInput) ||
						actorPolicyInput ||
						!GetString(
							*outcome,
							"outcomeKind",
							&contract.informationConsequence
								.downstreamOutcome.outcomeKind) ||
						contract.informationConsequence.downstreamOutcome
								.outcomeKind !=
							"state_conditioned_route_terminal" ||
						!GetString(
							*outcome,
							"activeRouteId",
							&contract.informationConsequence
								.downstreamOutcome.activeRouteId) ||
						contract.informationConsequence.downstreamOutcome
								.activeRouteId !=
							contract.informationConsequence
								.intendedPayoffRouteId ||
						!GetNumber(
							*outcome,
							"maximumOutcomeSteps",
							&number) ||
						number < 20.0 || number > 180.0) {
						return FailExperienceContract(
							contract,
							"invalid_route_utility_outcome_binding",
							"Contract v0.7-v0.8 requires one evaluator-only state-conditioned route-terminal outcome whose active route matches the observed payoff route.");
					}
					contract.informationConsequence.downstreamOutcome
						.maximumOutcomeSteps =
							static_cast<uint32_t>(number);
					const JsonValue* decisionRoutePhase =
						outcome->Find("decisionRoutePhase");
					if (decisionRoutePhase &&
						!GetString(
							*outcome,
							"decisionRoutePhase",
							&contract.informationConsequence
								.downstreamOutcome.decisionRoutePhase)) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_decision_phase_invalid",
							"decisionRoutePhase must be a string when present.");
					}
					const JsonValue* publicSignal =
						outcome->Find("publicPrecommitmentSignal");
					if (publicSignal &&
						!GetBool(
							*outcome,
							"publicPrecommitmentSignal",
							&contract.informationConsequence
								.downstreamOutcome.publicPrecommitmentSignal)) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_public_signal_invalid",
							"publicPrecommitmentSignal must be boolean when present.");
					}
					const AiLevelRouteUtilityOutcomeContract& parsedOutcome =
						contract.informationConsequence.downstreamOutcome;
					if ((parsedOutcome.decisionRoutePhase != "first_decision" &&
						 parsedOutcome.decisionRoutePhase != "second_decision") ||
						(parsedOutcome.publicPrecommitmentSignal &&
						 parsedOutcome.decisionRoutePhase != "first_decision")) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_decision_phase_unsupported",
							"Route outcome must target first_decision or second_decision; public precommitment signals are currently bounded to first_decision.");
					}
					if (!GetNumber(
							*outcome,
							"terminalReachRadiusMeters",
							&number) ||
						number < 1.0 || number > 5.0 ||
						!GetBool(
							*outcome,
							"activeTerminalCompletesObjective",
							&activeCompletes) ||
						!activeCompletes ||
						!GetBool(
							*outcome,
							"inactiveTerminalIsWrongBranch",
							&inactiveWrongBranch) ||
						!inactiveWrongBranch ||
						!GetBool(
							*outcome,
							"terminalStateVisibleOnlyAfterCommitment",
							&visibleAfterCommitment) ||
						!visibleAfterCommitment ||
						!GetBool(
							*outcome,
							"hiddenOutcomeStateConsumedBeforeCommitment",
							&hiddenStateConsumed) ||
						hiddenStateConsumed ||
						!GetBool(
							*outcome,
							"staticRouteSelectionSufficient",
							&staticSelectionSufficient) ||
						staticSelectionSufficient) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_proxy_guard_missing",
							"Route-terminal outcome requires bounded physical reach, active completion, inactive wrong-branch feedback, post-commitment visible state, no hidden state input, and staticRouteSelectionSufficient=false.");
					}
					contract.informationConsequence.downstreamOutcome
						.terminalReachRadiusMeters =
							static_cast<float>(number);
					if (supportCrossSectionTrigger) {
						if (!GetString(
								*outcome,
								"terminalTriggerKind",
								&contract.informationConsequence
									.downstreamOutcome
									.terminalTriggerKind) ||
							contract.informationConsequence
									.downstreamOutcome
									.terminalTriggerKind !=
								"bound_support_cross_section" ||
							!GetNumber(
								*outcome,
								"terminalLongitudinalHalfDepthMeters",
								&number) ||
							number < 1.0 || number > 8.0) {
							return FailExperienceContract(
								contract,
								"route_utility_outcome_cross_section_invalid",
								"Contract v0.8 requires a bounded support-cross-section terminal trigger.");
						}
						contract.informationConsequence.downstreamOutcome
							.terminalLongitudinalHalfDepthMeters =
								static_cast<float>(number);
						if (!GetNumber(
								*outcome,
								"supportEdgeInsetMeters",
								&number) ||
							number < 0.0 || number > 1.0) {
							return FailExperienceContract(
								contract,
								"route_utility_outcome_support_inset_invalid",
								"Contract v0.8 support edge inset is outside the bounded range.");
						}
						contract.informationConsequence.downstreamOutcome
							.supportEdgeInsetMeters =
								static_cast<float>(number);
						if (!GetNumber(
								*outcome,
								"maximumVerticalOffsetMeters",
								&number) ||
							number < 1.0 || number > 5.0) {
							return FailExperienceContract(
								contract,
								"route_utility_outcome_vertical_tolerance_invalid",
								"Contract v0.8 vertical tolerance is outside the bounded range.");
						}
						contract.informationConsequence.downstreamOutcome
							.maximumVerticalOffsetMeters =
								static_cast<float>(number);
					}
					else {
						contract.informationConsequence.downstreamOutcome
							.terminalTriggerKind = "point_radius";
					}
					const JsonValue* terminals =
						outcome->Find("terminals");
					if (!terminals ||
						terminals->type != JsonValue::Type::Array ||
						terminals->array.size() != 2) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_terminals_invalid",
							"Exactly two route-terminal bindings are required.");
					}
					std::unordered_set<std::string> terminalRouteIds;
					std::unordered_set<std::string> terminalObjectIds;
					std::unordered_set<std::string> terminalSupportObjectIds;
					uint32_t activeTerminalCount = 0;
					for (const JsonValue& value : terminals->array) {
						AiLevelRouteOutcomeTerminalBinding binding;
						if (value.type != JsonValue::Type::Object ||
							!GetString(value, "routeId", &binding.routeId) ||
							!GetString(value, "objectId", &binding.objectId) ||
							(supportCrossSectionTrigger &&
							 (!GetString(
								  value,
								  "supportObjectId",
								  &binding.supportObjectId) ||
							  !terminalSupportObjectIds
								   .insert(binding.supportObjectId)
								   .second)) ||
							!GetString(
								value,
								"expectedState",
								&binding.expectedState) ||
							(binding.expectedState != "active" &&
							 binding.expectedState != "inactive") ||
							!terminalRouteIds.insert(binding.routeId).second ||
							!terminalObjectIds.insert(binding.objectId).second ||
							routeIds.find(binding.routeId) == routeIds.end()) {
							return FailExperienceContract(
								contract,
								"route_utility_outcome_terminal_invalid",
								"Each terminal requires one unique downstream route, one unique object, active or inactive expected state, and v0.8 also requires one unique bound support object.");
						}
						if (binding.expectedState == "active") {
							++activeTerminalCount;
							if (binding.routeId !=
								contract.informationConsequence
									.downstreamOutcome.activeRouteId) {
								return FailExperienceContract(
									contract,
									"route_utility_outcome_active_terminal_mismatch",
									"The active terminal must belong to activeRouteId.");
							}
						}
						contract.informationConsequence.downstreamOutcome
							.terminals.push_back(std::move(binding));
					}
					if (activeTerminalCount != 1) {
						return FailExperienceContract(
							contract,
							"route_utility_outcome_active_terminal_count_invalid",
							"Exactly one route terminal must be active in one bounded world state.");
					}
					contract.informationConsequence.downstreamOutcome
						.enabled = true;
					contract.informationConsequence.downstreamOutcome
						.evaluationOnly = true;
					contract.informationConsequence.downstreamOutcome
						.actorPolicyInput = false;
					contract.informationConsequence.downstreamOutcome
						.activeTerminalCompletesObjective = true;
					contract.informationConsequence.downstreamOutcome
						.inactiveTerminalIsWrongBranch = true;
					contract.informationConsequence.downstreamOutcome
						.terminalStateVisibleOnlyAfterCommitment = true;
					contract.informationConsequence.downstreamOutcome
						.hiddenOutcomeStateConsumedBeforeCommitment = false;
					contract.informationConsequence.downstreamOutcome
						.staticRouteSelectionSufficient = false;
					contract.informationConsequence.downstreamOutcome.valid =
						true;
				}
				if (schema ==
					"ai.native.level_design.experience_stateful_contract.v0.10") {
					const JsonValue* gate =
						consequence->Find("downstreamGate");
					bool enabled = false;
					bool graphAuthored = false;
					bool actorPolicyInput = true;
					bool stateAvailableOnlyAtGate = false;
					bool hiddenRouteAssignmentConsumed = true;
					bool directPhysicalProbeRequired = false;
					bool actorEncounterReportedSeparately = false;
					bool staticGeometryEvidenceSufficient = true;
					if (!gate ||
						gate->type != JsonValue::Type::Object ||
						!GetBool(*gate, "enabled", &enabled) ||
						!enabled ||
						!GetBool(
							*gate,
							"graphAuthored",
							&graphAuthored) ||
						!graphAuthored ||
						!GetBool(
							*gate,
							"actorPolicyInput",
							&actorPolicyInput) ||
						actorPolicyInput ||
						!GetString(
							*gate,
							"approachSupportObjectId",
							&contract.informationConsequence
								.downstreamGate
								.approachSupportObjectId) ||
						!GetString(
							*gate,
							"egressSupportObjectId",
							&contract.informationConsequence
								.downstreamGate
								.egressSupportObjectId) ||
						!GetString(
							*gate,
							"negativeWingObjectId",
							&contract.informationConsequence
								.downstreamGate
								.negativeWingObjectId) ||
						!GetString(
							*gate,
							"positiveWingObjectId",
							&contract.informationConsequence
								.downstreamGate
								.positiveWingObjectId) ||
						!GetString(
							*gate,
							"negativePostObjectId",
							&contract.informationConsequence
								.downstreamGate
								.negativePostObjectId) ||
						!GetString(
							*gate,
							"positivePostObjectId",
							&contract.informationConsequence
								.downstreamGate
								.positivePostObjectId) ||
						!GetString(
							*gate,
							"lintelObjectId",
							&contract.informationConsequence
								.downstreamGate
								.lintelObjectId) ||
						!GetString(
							*gate,
							"continuationCueObjectId",
							&contract.informationConsequence
								.downstreamGate
								.continuationCueObjectId) ||
						!GetNumber(
							*gate,
							"openingWidthMeters",
							&number) ||
						number < 2.4 || number > 8.0) {
						return FailExperienceContract(
							contract,
							"invalid_player_readable_downstream_gate_binding",
							"Contract v0.10 requires one Graph-authored downstream gate with exact approach, egress, wing, post, lintel, cue and bounded opening bindings.");
					}
					contract.informationConsequence.downstreamGate
						.openingWidthMeters =
							static_cast<float>(number);
					if (!GetNumber(
							*gate,
							"barrierOverlapMeters",
							&number) ||
						number < 0.05 || number > 0.50 ||
						!GetString(
							*gate,
							"lockedFeedbackSemantic",
							&contract.informationConsequence
								.downstreamGate
								.lockedFeedbackSemantic) ||
						!GetString(
							*gate,
							"clearedFeedbackSemantic",
							&contract.informationConsequence
								.downstreamGate
								.clearedFeedbackSemantic) ||
						!GetBool(
							*gate,
							"actorStateAvailableOnlyAtGate",
							&stateAvailableOnlyAtGate) ||
						!stateAvailableOnlyAtGate ||
						!GetBool(
							*gate,
							"hiddenRouteAssignmentConsumed",
							&hiddenRouteAssignmentConsumed) ||
						hiddenRouteAssignmentConsumed ||
						!GetBool(
							*gate,
							"directPhysicalProbeRequired",
							&directPhysicalProbeRequired) ||
						!directPhysicalProbeRequired ||
						!GetBool(
							*gate,
							"actorEncounterReportedSeparately",
							&actorEncounterReportedSeparately) ||
						!actorEncounterReportedSeparately ||
						!GetBool(
							*gate,
							"staticGeometryEvidenceSufficient",
							&staticGeometryEvidenceSufficient) ||
						staticGeometryEvidenceSufficient) {
						return FailExperienceContract(
							contract,
							"player_readable_downstream_gate_guard_missing",
							"The downstream gate requires bounded overlap, visible state semantics, at-gate disclosure only, no hidden route assignment, direct physics evidence, separate Actor encounter reporting, and staticGeometryEvidenceSufficient=false.");
					}
					contract.informationConsequence.downstreamGate
						.barrierOverlapMeters =
							static_cast<float>(number);
					contract.informationConsequence.downstreamGate
						.enabled = true;
					contract.informationConsequence.downstreamGate
						.graphAuthored = true;
					contract.informationConsequence.downstreamGate
						.actorPolicyInput = false;
					contract.informationConsequence.downstreamGate
						.actorStateAvailableOnlyAtGate = true;
					contract.informationConsequence.downstreamGate
						.hiddenRouteAssignmentConsumed = false;
					contract.informationConsequence.downstreamGate
						.directPhysicalProbeRequired = true;
					contract.informationConsequence.downstreamGate
						.actorEncounterReportedSeparately = true;
					contract.informationConsequence.downstreamGate
						.staticGeometryEvidenceSufficient = false;
					contract.informationConsequence.downstreamGate.valid =
						true;
				}
			}
			if (!GetBool(
					*consequence,
					"hiddenTargetCoordinatesConsumed",
					&hiddenTargetCoordinatesConsumed) ||
				hiddenTargetCoordinatesConsumed ||
				!GetBool(
					*consequence,
					"staticVisibilityEvidenceSufficient",
					&staticVisibilityEvidenceSufficient) ||
				staticVisibilityEvidenceSufficient ||
				contract.informationConsequence.cueObjectId !=
					contract.informationValue.informationTargetObjectId ||
				contract.informationConsequence.sourceStartObjectId !=
					contract.informationValue.sourceViewObjectId ||
				contract.informationConsequence.observationStartObjectId !=
					contract.informationValue.observationViewObjectId) {
				return FailExperienceContract(
					contract,
					"information_consequence_proxy_guard_missing",
					"Information consequence must reuse the information-value cue/viewpoint bindings, keep hidden coordinates out of policy input, and reject static visibility as sufficient behavior evidence.");
			}
			contract.informationConsequence.actorPolicyInput = true;
			contract.informationConsequence.hiddenTargetCoordinatesConsumed = false;
			contract.informationConsequence.staticVisibilityEvidenceSufficient = false;
			contract.informationConsequence.valid = true;
		}
	}

	const JsonValue* stateful = root.Find("statefulInteraction");
	if (stateful && stateful->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool staticSequenceEvidenceSufficient = true;
		double number = 0.0;
		if (!GetBool(*stateful, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"stateful_interaction_enabled_missing",
				"statefulInteraction.enabled is required.");
		}
		contract.statefulInteraction.enabled = enabled;
		if (enabled) {
			if (!GetString(*stateful, "keyObjectId", &contract.statefulInteraction.keyObjectId) ||
				!GetString(*stateful, "gateBarrierObjectId", &contract.statefulInteraction.gateBarrierObjectId) ||
				!GetString(*stateful, "preGateAnchorObjectId", &contract.statefulInteraction.preGateAnchorObjectId) ||
				!GetString(*stateful, "postGateAnchorObjectId", &contract.statefulInteraction.postGateAnchorObjectId) ||
				!GetString(*stateful, "goalObjectId", &contract.statefulInteraction.goalObjectId) ||
				!GetString(*stateful, "stateToken", &contract.statefulInteraction.stateToken) ||
				!GetNumber(*stateful, "pickupRadiusMeters", &number) ||
				number < 0.5 || number > 4.0) {
				return FailExperienceContract(
					contract,
					"invalid_stateful_interaction_binding",
					"Enabled stateful interaction requires exact key/gate/anchor/goal bindings and bounded pickup radius.");
			}
			contract.statefulInteraction.pickupRadiusMeters = static_cast<float>(number);
			if (!GetNumber(*stateful, "unlockRadiusMeters", &number) ||
				number < 0.5 || number > 5.0) {
				return FailExperienceContract(contract, "invalid_stateful_unlock_radius", "Unlock radius is outside the bounded range.");
			}
			contract.statefulInteraction.unlockRadiusMeters = static_cast<float>(number);
			if (!GetNumber(*stateful, "goalRadiusMeters", &number) ||
				number < 0.5 || number > 4.0) {
				return FailExperienceContract(contract, "invalid_stateful_goal_radius", "Goal radius is outside the bounded range.");
			}
			contract.statefulInteraction.goalRadiusMeters = static_cast<float>(number);
			if (!GetNumber(*stateful, "minimumBlockedDistanceMeters", &number) ||
				number < 0.1 || number > 3.0) {
				return FailExperienceContract(contract, "invalid_stateful_blocked_distance", "Blocked-distance threshold is outside the bounded range.");
			}
			contract.statefulInteraction.minimumBlockedDistanceMeters = static_cast<float>(number);
			if (!GetNumber(*stateful, "minimumGoalBeyondGateMeters", &number) ||
				number < 1.0 || number > 20.0) {
				return FailExperienceContract(contract, "invalid_stateful_goal_separation", "Goal-beyond-gate distance is outside the bounded range.");
			}
			contract.statefulInteraction.minimumGoalBeyondGateMeters = static_cast<float>(number);
			if (!GetBool(*stateful, "consumesStateToken", &contract.statefulInteraction.consumesStateToken) ||
				!GetBool(*stateful, "physicalBarrierRequired", &contract.statefulInteraction.physicalBarrierRequired) ||
				!contract.statefulInteraction.physicalBarrierRequired ||
				!GetBool(*stateful, "staticSequenceEvidenceSufficient", &staticSequenceEvidenceSufficient) ||
				staticSequenceEvidenceSufficient) {
				return FailExperienceContract(
					contract,
					"stateful_interaction_proxy_guard_missing",
					"Stateful interaction requires a physical barrier and staticSequenceEvidenceSufficient=false.");
			}
			contract.statefulInteraction.staticSequenceEvidenceSufficient = false;
			contract.statefulInteraction.valid = true;
		}
	}

	const JsonValue* topology = root.Find("statefulTopology");
	if (topology && topology->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool noKeyGoalMustRemainUnreachable = false;
		bool keyTreatmentGoalMustBecomeReachable = false;
		bool uninterruptedTreatmentTraversalRequired = false;
		bool staticGraphOrderSufficient = true;
		if (!GetBool(*topology, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"stateful_topology_enabled_missing",
				"statefulTopology.enabled is required.");
		}
		contract.statefulTopology.enabled = enabled;
		if (enabled) {
			if ((schema != "ai.native.level_design.experience_stateful_contract.v0.2" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.3" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.4" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.5" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.6" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.7" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.8" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.9" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.10" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.11" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.15" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.17") ||
				!contract.statefulInteraction.valid ||
				!GetString(*topology, "routeId", &contract.statefulTopology.routeId) ||
				!readStringArray(
					*topology,
					"controlCheckpointSequence",
					contract.statefulTopology.controlCheckpointSequence) ||
				!readStringArray(
					*topology,
					"treatmentCheckpointSequence",
					contract.statefulTopology.treatmentCheckpointSequence) ||
				!GetString(*topology, "keyCheckpointId", &contract.statefulTopology.keyCheckpointId) ||
				!GetString(*topology, "gateCheckpointId", &contract.statefulTopology.gateCheckpointId) ||
				!GetString(*topology, "postGateCheckpointId", &contract.statefulTopology.postGateCheckpointId) ||
				!GetString(*topology, "goalCheckpointId", &contract.statefulTopology.goalCheckpointId) ||
				!GetBool(
					*topology,
					"noKeyGoalMustRemainUnreachable",
					&noKeyGoalMustRemainUnreachable) ||
				!noKeyGoalMustRemainUnreachable ||
				!GetBool(
					*topology,
					"keyTreatmentGoalMustBecomeReachable",
					&keyTreatmentGoalMustBecomeReachable) ||
				!keyTreatmentGoalMustBecomeReachable ||
				!GetBool(
					*topology,
					"uninterruptedTreatmentTraversalRequired",
					&uninterruptedTreatmentTraversalRequired) ||
				!uninterruptedTreatmentTraversalRequired ||
				!GetBool(
					*topology,
					"staticGraphOrderSufficient",
					&staticGraphOrderSufficient) ||
				staticGraphOrderSufficient) {
				return FailExperienceContract(
					contract,
					"invalid_stateful_topology_binding",
					"Enabled stateful topology requires v0.2, a valid physical stateful interaction, explicit control/treatment checkpoint sequences, and runtime reachability guards.");
			}
			if (std::find(
					contract.statefulTopology.treatmentCheckpointSequence.begin(),
					contract.statefulTopology.treatmentCheckpointSequence.end(),
					contract.statefulTopology.keyCheckpointId) ==
					contract.statefulTopology.treatmentCheckpointSequence.end() ||
				std::find(
					contract.statefulTopology.treatmentCheckpointSequence.begin(),
					contract.statefulTopology.treatmentCheckpointSequence.end(),
					contract.statefulTopology.goalCheckpointId) ==
					contract.statefulTopology.treatmentCheckpointSequence.end() ||
				std::find(
					contract.statefulTopology.controlCheckpointSequence.begin(),
					contract.statefulTopology.controlCheckpointSequence.end(),
					contract.statefulTopology.postGateCheckpointId) ==
					contract.statefulTopology.controlCheckpointSequence.end()) {
				return FailExperienceContract(
					contract,
					"stateful_topology_sequence_missing_required_checkpoint",
					"Stateful topology sequences must contain the treatment key/goal and the control post-gate attempt.");
			}
			contract.statefulTopology.noKeyGoalMustRemainUnreachable = true;
			contract.statefulTopology.keyTreatmentGoalMustBecomeReachable = true;
			contract.statefulTopology.uninterruptedTreatmentTraversalRequired = true;
			contract.statefulTopology.staticGraphOrderSufficient = false;
			contract.statefulTopology.valid = true;
		}
	}

	const JsonValue* decisionPresentation =
		root.Find("decisionZonePresentation");
	if (decisionPresentation &&
		decisionPresentation->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool evaluationOnly = false;
		bool actorPolicyInput = true;
		bool staticGeometryEvidenceSufficient = true;
		bool humanReadabilityClaimed = true;
		double number = 0.0;
		if (!GetBool(
				*decisionPresentation,
				"enabled",
				&enabled)) {
			return FailExperienceContract(
				contract,
				"decision_zone_presentation_enabled_missing",
				"decisionZonePresentation.enabled is required.");
		}
		contract.decisionZonePresentation.enabled = enabled;
		if (enabled) {
			if ((schema !=
					"ai.native.level_design.experience_stateful_contract.v0.4" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.5" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.6" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.7" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.8" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.9" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.10" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.11" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.12" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.13" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.14" &&
					schema !=
						"ai.native.level_design.experience_stateful_contract.v0.15" &&
				schema !=
					"ai.native.level_design.experience_stateful_contract.v0.16" &&
				schema !=
					"ai.native.level_design.experience_stateful_contract.v0.17") ||
				!GetBool(
					*decisionPresentation,
					"evaluationOnly",
					&evaluationOnly) ||
				!evaluationOnly ||
				!GetBool(
					*decisionPresentation,
					"actorPolicyInput",
					&actorPolicyInput) ||
				actorPolicyInput ||
				!GetString(
					*decisionPresentation,
					"evaluationWindow",
					&contract.decisionZonePresentation
						.evaluationWindow) ||
				contract.decisionZonePresentation.evaluationWindow !=
					"before_first_route_commitment" ||
				!GetString(
					*decisionPresentation,
					"decisionObjectId",
					&contract.decisionZonePresentation
						.decisionObjectId)) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_presentation_boundary",
					"Enabled decision-zone presentation requires v0.4, evaluator-only pre-commitment sampling, and one exact decision Object ID.");
			}
			const JsonValue* routeBindings =
				decisionPresentation->Find("routes");
			if (!routeBindings ||
				routeBindings->type != JsonValue::Type::Array ||
				routeBindings->array.size() < 2 ||
				routeBindings->array.size() > 4) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_presentation_route_count",
					"Decision-zone presentation requires two to four bounded route bindings.");
			}
			std::unordered_set<std::string> routeIds;
			std::unordered_set<std::string> cueObjectIds;
			for (const JsonValue& value : routeBindings->array) {
				AiLevelDecisionZonePresentationRouteBinding binding;
				if (value.type != JsonValue::Type::Object ||
					!GetString(
						value,
						"routeId",
						&binding.routeId) ||
					!routeIds.insert(binding.routeId).second ||
					!readStringArray(
						value,
						"cueObjectIds",
						binding.cueObjectIds) ||
					binding.cueObjectIds.size() > 8 ||
					!GetNumber(
						value,
						"completeComponentCount",
						&number) ||
					number < 1.0 ||
					number > binding.cueObjectIds.size()) {
					return FailExperienceContract(
						contract,
						"invalid_decision_zone_presentation_binding",
						"Every presentation route requires a unique route ID, one to eight cue Object IDs, and a bounded complete-component threshold.");
				}
				binding.completeComponentCount =
					static_cast<uint32_t>(number);
				for (const std::string& objectId :
					binding.cueObjectIds) {
					if (!cueObjectIds.insert(objectId).second) {
						return FailExperienceContract(
							contract,
							"ambiguous_decision_zone_presentation_cue",
							"A presentation cue Object ID may belong to only one route.");
					}
				}
				contract.decisionZonePresentation.routes.push_back(
					std::move(binding));
			}
			if (!GetNumber(
					*decisionPresentation,
					"naturalComparisonMaximumSeconds",
					&number) ||
				number < 1.0 || number > 10.0) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_comparison_seconds",
					"Natural comparison time must remain within the bounded one-to-ten second calibration range.");
			}
			contract.decisionZonePresentation
				.naturalComparisonMaximumSeconds =
				static_cast<float>(number);
			if (!GetNumber(
					*decisionPresentation,
					"naturalComparisonMaximumYawSweepRadians",
					&number) ||
				number < 0.35 || number > 3.2) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_comparison_yaw",
					"Natural comparison yaw sweep must remain within the bounded calibration range.");
			}
			contract.decisionZonePresentation
				.naturalComparisonMaximumYawSweepRadians =
				static_cast<float>(number);
			if (!GetNumber(
					*decisionPresentation,
					"naturalComparisonMaximumPlayerTranslationMeters",
					&number) ||
				number < 0.25 || number > 5.0) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_comparison_translation",
					"Natural comparison player translation must remain within the bounded calibration range.");
			}
			contract.decisionZonePresentation
				.naturalComparisonMaximumPlayerTranslationMeters =
				static_cast<float>(number);
			if (!GetBool(
					*decisionPresentation,
					"staticGeometryEvidenceSufficient",
					&staticGeometryEvidenceSufficient) ||
				staticGeometryEvidenceSufficient ||
				!GetBool(
					*decisionPresentation,
					"humanReadabilityClaimed",
					&humanReadabilityClaimed) ||
				humanReadabilityClaimed) {
				return FailExperienceContract(
					contract,
					"decision_zone_presentation_proxy_guard_missing",
					"Decision-zone presentation must reject static geometry as sufficient evidence and must not claim human readability.");
			}
			contract.decisionZonePresentation.evaluationOnly = true;
			contract.decisionZonePresentation.actorPolicyInput = false;
			contract.decisionZonePresentation
				.staticGeometryEvidenceSufficient = false;
			contract.decisionZonePresentation
				.humanReadabilityClaimed = false;
			contract.decisionZonePresentation.valid = true;
		}
	}

	const JsonValue* experienceContrast =
		root.Find("decisionZoneExperienceContrast");
	if (experienceContrast &&
		experienceContrast->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool evaluationOnly = false;
		bool actorPolicyInput = true;
		bool observationPayoffRequiresIndependentEvidence = false;
		bool staticGeometryEvidenceSufficient = true;
		bool humanReadabilityClaimed = true;
		bool routeUtilityClaimed = true;
		bool preservedTopology = false;
		double number = 0.0;
		if (!GetBool(*experienceContrast, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"decision_zone_experience_contrast_enabled_missing",
				"decisionZoneExperienceContrast.enabled is required.");
		}
		contract.decisionZoneExperienceContrast.enabled = enabled;
		if (enabled) {
			std::string requestedComparisonMode;
			const bool currentEntryContinuationMode =
				GetString(
					*experienceContrast,
					"comparisonMode",
					&requestedComparisonMode) &&
				requestedComparisonMode ==
					"current_route_entry_continuation";
			if (currentEntryContinuationMode) {
				contract.decisionZoneExperienceContrast.comparisonMode =
					requestedComparisonMode;
			}
			if ((schema !=
					"ai.native.level_design.experience_stateful_contract.v0.5" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.6" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.7" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.8" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.9" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.10" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.11" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.12" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.13" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.14" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.15" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.17") ||
				!GetBool(
					*experienceContrast,
					"evaluationOnly",
					&evaluationOnly) ||
				!evaluationOnly ||
				!GetBool(
					*experienceContrast,
					"actorPolicyInput",
					&actorPolicyInput) ||
				actorPolicyInput ||
				!GetString(
					*experienceContrast,
					"evaluationWindow",
					&contract.decisionZoneExperienceContrast
						.evaluationWindow) ||
				contract.decisionZoneExperienceContrast.evaluationWindow !=
					"before_first_route_commitment" ||
				!GetString(
					*experienceContrast,
					"decisionObjectId",
					&contract.decisionZoneExperienceContrast
						.decisionObjectId) ||
				(requestedComparisonMode.size() > 0 &&
				 !currentEntryContinuationMode)) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_experience_contrast_boundary",
				"Enabled experience contrast requires v0.5-v0.14 evaluator-only pre-commitment sampling; when present, comparisonMode must be current_route_entry_continuation.");
			}
			const JsonValue* routes =
				experienceContrast->Find("routes");
			if (!routes ||
				routes->type != JsonValue::Type::Array ||
				routes->array.size() != 2) {
				return FailExperienceContract(
					contract,
					"invalid_decision_zone_experience_contrast_route_count",
					"Experience contrast v0.1 requires exactly two bounded route bindings.");
			}
			std::unordered_set<std::string> routeIds;
			std::unordered_set<std::string> boundObjectIds;
			for (const JsonValue& value : routes->array) {
				AiLevelDecisionZoneExperienceContrastRouteBinding binding;
				bool routePreservedTopology = false;
				if (value.type != JsonValue::Type::Object ||
					!GetString(value, "routeId", &binding.routeId) ||
					!routeIds.insert(binding.routeId).second ||
					!GetString(
						value,
						"entryObjectId",
						&binding.entryObjectId) ||
					!boundObjectIds.insert(binding.entryObjectId).second ||
					!readStringArray(
						value,
						"firstContinuationObjectIds",
						binding.firstContinuationObjectIds) ||
					binding.firstContinuationObjectIds.size() > 4 ||
					!GetString(
						value,
						"costIntent",
						&binding.costIntent) ||
					!GetString(
						value,
						"experienceIntent",
						&binding.experienceIntent) ||
					!GetString(
						value,
						"uniquePayoffHypothesis",
						&binding.uniquePayoffHypothesis) ||
					!GetString(
						value,
						"commitmentBoundary",
						&binding.commitmentBoundary) ||
					binding.commitmentBoundary != "entry_support" ||
					!GetString(
						value,
						"commitmentBoundaryObjectId",
						&binding.commitmentBoundaryObjectId) ||
					binding.commitmentBoundaryObjectId !=
						binding.entryObjectId ||
					!GetBool(
						value,
						"preservedTopology",
						&routePreservedTopology) ||
					!routePreservedTopology) {
					return FailExperienceContract(
						contract,
						"invalid_decision_zone_experience_contrast_route",
						"Each experience route requires one unique entry, one to four first continuations, bounded intent text, and an entry-support commitment boundary.");
				}
				for (const std::string& objectId :
					binding.firstContinuationObjectIds) {
					if (!boundObjectIds.insert(objectId).second) {
						return FailExperienceContract(
							contract,
							"ambiguous_decision_zone_experience_contrast_object",
							"Experience-contrast entry and continuation bindings must be unique across routes.");
					}
				}
				binding.preservedTopology = true;
				contract.decisionZoneExperienceContrast.routes.push_back(
					std::move(binding));
			}
			bool legacyTransferValid = true;
			if (!currentEntryContinuationMode) {
				legacyTransferValid =
					GetNumber(
						*experienceContrast,
						"nominalLengthTransferMeters",
						&number) &&
					number >= 2.0 && number <= 6.0;
				if (legacyTransferValid) {
					contract.decisionZoneExperienceContrast
						.nominalLengthTransferMeters =
							static_cast<float>(number);
				}
				auto readPositiveLength =
					[&](const char* key, float& destination) {
						double length = 0.0;
						if (!GetNumber(
								*experienceContrast,
								key,
								&length) ||
							length <= 0.0 || length > 100.0) {
							return false;
						}
						destination = static_cast<float>(length);
						return true;
					};
				legacyTransferValid = legacyTransferValid &&
					readPositiveLength(
						"sourcePreAscentLengthMeters",
						contract.decisionZoneExperienceContrast
							.sourcePreAscentLengthMeters) &&
					readPositiveLength(
						"revisedPreAscentLengthMeters",
						contract.decisionZoneExperienceContrast
							.revisedPreAscentLengthMeters) &&
					readPositiveLength(
						"sourceCostTransferTargetLengthMeters",
						contract.decisionZoneExperienceContrast
							.sourceCostTransferTargetLengthMeters) &&
					readPositiveLength(
						"revisedCostTransferTargetLengthMeters",
						contract.decisionZoneExperienceContrast
							.revisedCostTransferTargetLengthMeters);
				legacyTransferValid = legacyTransferValid &&
					std::fabs(
						contract.decisionZoneExperienceContrast
							.sourcePreAscentLengthMeters -
						contract.decisionZoneExperienceContrast
							.revisedPreAscentLengthMeters -
						contract.decisionZoneExperienceContrast
							.nominalLengthTransferMeters) <= 0.001f &&
					std::fabs(
						contract.decisionZoneExperienceContrast
							.revisedCostTransferTargetLengthMeters -
						contract.decisionZoneExperienceContrast
							.sourceCostTransferTargetLengthMeters -
						contract.decisionZoneExperienceContrast
							.nominalLengthTransferMeters) <= 0.001f;
			}
			if (!legacyTransferValid ||
				!GetBool(
					*experienceContrast,
					"observationPayoffRequiresIndependentEvidence",
					&observationPayoffRequiresIndependentEvidence) ||
				!observationPayoffRequiresIndependentEvidence ||
				!GetBool(
					*experienceContrast,
					"staticGeometryEvidenceSufficient",
					&staticGeometryEvidenceSufficient) ||
				staticGeometryEvidenceSufficient ||
				!GetBool(
					*experienceContrast,
					"humanReadabilityClaimed",
					&humanReadabilityClaimed) ||
				humanReadabilityClaimed ||
				!GetBool(
					*experienceContrast,
					"routeUtilityClaimed",
					&routeUtilityClaimed) ||
				routeUtilityClaimed ||
				!GetBool(
					*experienceContrast,
					"preservedTopology",
					&preservedTopology) ||
				!preservedTopology) {
				return FailExperienceContract(
					contract,
					"decision_zone_experience_contrast_proxy_guard_missing",
					currentEntryContinuationMode
					? "Current route-entry contrast must reject static geometry, readability, and utility proxy claims."
					: "Legacy experience contrast requires an exact nominal cost transfer and must reject static geometry, readability, and utility proxy claims.");
			}
			contract.decisionZoneExperienceContrast
				.observationPayoffRequiresIndependentEvidence = true;
			contract.decisionZoneExperienceContrast
				.staticGeometryEvidenceSufficient = false;
			contract.decisionZoneExperienceContrast
				.humanReadabilityClaimed = false;
			contract.decisionZoneExperienceContrast
				.routeUtilityClaimed = false;
			contract.decisionZoneExperienceContrast
				.preservedTopology = true;
			contract.decisionZoneExperienceContrast.evaluationOnly = true;
			contract.decisionZoneExperienceContrast.actorPolicyInput = false;
			contract.decisionZoneExperienceContrast.valid = true;
		}
	}

	const JsonValue* journey = root.Find("continuousJourney");
	if (journey && journey->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = false;
		bool firstDecisionRequired = false;
		bool statefulReturnRequired = false;
		bool secondDecisionRequired = false;
		bool wholeLevelCompletionRequired = false;
		bool visibleSemanticCuesOnly = false;
		bool hiddenObjectCoordinatesConsumed = true;
		bool evaluatorMilestonesConsumedByActor = true;
		bool staticGraphOrderSufficient = true;
		double number = 0.0;
		if (!GetBool(*journey, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"continuous_journey_enabled_missing",
				"continuousJourney.enabled is required.");
		}
		contract.continuousJourney.enabled = enabled;
		if (enabled) {
			const bool structureFlexibleJourney =
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.11" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.12" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.13" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.14" ||
					schema ==
						"ai.native.level_design.experience_stateful_contract.v0.15" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.16" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.17";
			// The second-decision flag controls which bindings must be parsed below.
			// Read it before the bindings for every supported schema.  Previously
			// v0.3-v0.10 read this flag only after binding validation, so a truthful
			// secondDecisionRequired=true contract silently skipped its IDs and left
			// an invalid partially populated Runtime contract.
			if (!GetBool(
					*journey,
					"secondDecisionRequired",
					&secondDecisionRequired)) {
				return FailExperienceContract(
					contract,
					"continuous_journey_second_decision_flag_missing",
					"continuousJourney.secondDecisionRequired is required before structure bindings are parsed.");
			}
			const auto readRouteEntries =
				[](
					const JsonValue& owner,
					const char* key,
					std::vector<AiLevelJourneyRouteEntryBinding>& out) {
					const JsonValue* entries = owner.Find(key);
					if (!entries ||
						entries->type != JsonValue::Type::Array ||
						entries->array.size() < 2) {
						return false;
					}
					out.clear();
					std::unordered_set<std::string> routeIds;
					std::unordered_set<std::string> objectIds;
					for (const JsonValue& entry : entries->array) {
						AiLevelJourneyRouteEntryBinding binding;
						if (entry.type != JsonValue::Type::Object ||
							!GetString(entry, "routeId", &binding.routeId) ||
							!GetString(entry, "objectId", &binding.objectId) ||
							!routeIds.insert(binding.routeId).second ||
							!objectIds.insert(binding.objectId).second) {
							return false;
						}
						out.push_back(std::move(binding));
					}
					return true;
				};
			if (structureFlexibleJourney) {
				if (!GetBool(
						*journey,
						"informationValueRequired",
						&contract.continuousJourney
							.informationValueRequired)) {
					return FailExperienceContract(
						contract,
						"continuous_journey_structure_flags_missing",
						"Journey v0.11 requires explicit information-value and second-decision structure flags.");
				}
			}
			if ((schema != "ai.native.level_design.experience_stateful_contract.v0.3" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.4" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.5" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.6" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.7" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.8" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.9" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.10" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.11" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.12" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.13" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.14" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.15" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.16" &&
				 schema != "ai.native.level_design.experience_stateful_contract.v0.17") ||
				(contract.continuousJourney.informationValueRequired &&
				 !contract.informationValue.valid) ||
				!contract.statefulInteraction.valid ||
				!GetBool(*journey, "actorPolicyInput", &actorPolicyInput) ||
				!actorPolicyInput ||
				!GetString(*journey, "startObjectId", &contract.continuousJourney.startObjectId) ||
				!GetString(*journey, "firstDecisionObjectId", &contract.continuousJourney.firstDecisionObjectId) ||
				!readRouteEntries(
					*journey,
					"firstDecisionRouteEntries",
					contract.continuousJourney.firstDecisionRouteEntries) ||
				!GetString(*journey, "firstReconvergenceObjectId", &contract.continuousJourney.firstReconvergenceObjectId) ||
				(contract.continuousJourney.informationValueRequired &&
				 !GetString(*journey, "requiredInformationTargetObjectId", &contract.continuousJourney.requiredInformationTargetObjectId)) ||
				(secondDecisionRequired &&
				 (!GetString(*journey, "secondDecisionObjectId", &contract.continuousJourney.secondDecisionObjectId) ||
				  !readRouteEntries(
					  *journey,
					  "secondDecisionRouteEntries",
					  contract.continuousJourney.secondDecisionRouteEntries))) ||
				!GetString(*journey, "finalReconvergenceObjectId", &contract.continuousJourney.finalReconvergenceObjectId) ||
				!GetString(*journey, "wholeLevelGoalObjectId", &contract.continuousJourney.wholeLevelGoalObjectId) ||
				!readStringArray(
					*journey,
					"completionObjectIds",
					contract.continuousJourney.completionObjectIds) ||
				!GetNumber(*journey, "maximumJourneySteps", &number) ||
				number < 80.0 || number > 1200.0) {
				return FailExperienceContract(
					contract,
					"invalid_continuous_journey_binding",
					"Enabled continuous journey requires declared structure bindings, physical stateful access, final completion bindings, and a bounded step budget.");
			}
			if (structureFlexibleJourney && !secondDecisionRequired &&
				(journey->Find("secondDecisionObjectId") ||
				 journey->Find("secondDecisionRouteEntries"))) {
				return FailExperienceContract(
					contract,
					"continuous_journey_unused_second_decision_binding",
					"Journey v0.11 must omit second-decision bindings when secondDecisionRequired=false.");
			}
			contract.continuousJourney.maximumJourneySteps =
				static_cast<uint32_t>(number);
			if (!GetNumber(*journey, "decisionReachRadiusMeters", &number) ||
				number < 2.0 || number > 15.0) {
				return FailExperienceContract(contract, "invalid_journey_decision_radius", "Journey decision radius is outside the bounded range.");
			}
			contract.continuousJourney.decisionReachRadiusMeters =
				static_cast<float>(number);
			if (!GetNumber(*journey, "routeCommitmentRadiusMeters", &number) ||
				number < 1.0 || number > 10.0) {
				return FailExperienceContract(contract, "invalid_journey_commitment_radius", "Journey route-commitment radius is outside the bounded range.");
			}
			contract.continuousJourney.routeCommitmentRadiusMeters =
				static_cast<float>(number);
			if (!GetNumber(*journey, "reconvergenceReachRadiusMeters", &number) ||
				number < 2.0 || number > 15.0) {
				return FailExperienceContract(contract, "invalid_journey_reconvergence_radius", "Journey reconvergence radius is outside the bounded range.");
			}
			contract.continuousJourney.reconvergenceReachRadiusMeters =
				static_cast<float>(number);
			if (schema ==
					"ai.native.level_design.experience_stateful_contract.v0.9" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.10" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.11" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.12" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.13" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.14" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.15" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.16" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.17") {
				bool supportIdentityRequired = false;
				if (!GetNumber(
						*journey,
						"reconvergenceMaximumVerticalOffsetMeters",
						&number) ||
					number < 0.25 || number > 3.0 ||
					!GetBool(
						*journey,
						"reconvergenceSupportIdentityRequired",
						&supportIdentityRequired) ||
					!supportIdentityRequired) {
					return FailExperienceContract(
						contract,
						"invalid_journey_reconvergence_vertical_offset",
						"Journey v0.9 requires a bounded reconvergence vertical offset and exact stable support-object identity.");
				}
				contract.continuousJourney
					.reconvergenceMaximumVerticalOffsetMeters =
						static_cast<float>(number);
				contract.continuousJourney
					.reconvergenceSupportIdentityRequired = true;
			}
			if (schema ==
				"ai.native.level_design.experience_stateful_contract.v0.14") {
				bool completionRequired = false;
				bool completionConsumedByActor = true;
				bool reconvergenceRequiresCompletion = false;
				const JsonValue* completionBindings =
					journey->Find("firstRouteCompletionBindings");
				if (!GetBool(
						*journey,
						"firstRouteCompletionRequired",
						&completionRequired) ||
					!completionRequired ||
					!GetNumber(
						*journey,
						"firstRouteCompletionReachRadiusMeters",
						&number) ||
					number < 1.0 || number > 6.0 ||
					!completionBindings ||
					completionBindings->type != JsonValue::Type::Array ||
					completionBindings->array.size() !=
						contract.continuousJourney
							.firstDecisionRouteEntries.size()) {
					return FailExperienceContract(
						contract,
						"invalid_first_route_completion_contract",
						"Journey v0.14 requires one evaluator-owned completion support per first-decision route and a bounded reach radius.");
				}
				contract.continuousJourney
					.firstRouteCompletionReachRadiusMeters =
						static_cast<float>(number);
				if (!GetNumber(
						*journey,
						"firstRouteMinimumTravelMetersAfterCommitment",
						&number) ||
					number < 3.0 || number > 120.0 ||
					!GetBool(
						*journey,
						"firstRouteCompletionEvidenceConsumedByActor",
						&completionConsumedByActor) ||
					completionConsumedByActor ||
					!GetBool(
						*journey,
						"reconvergenceRequiresRouteCompletion",
						&reconvergenceRequiresCompletion) ||
					!reconvergenceRequiresCompletion) {
					return FailExperienceContract(
						contract,
						"first_route_completion_proxy_guard_missing",
						"Journey v0.14 must require meaningful post-commitment travel, keep completion identities out of Actor input, and reject reconvergence before route completion.");
				}
				contract.continuousJourney
					.firstRouteMinimumTravelMetersAfterCommitment =
						static_cast<float>(number);
				std::unordered_set<std::string> completionRouteIds;
				std::unordered_set<std::string> completionObjectIds;
				for (const JsonValue& value : completionBindings->array) {
					AiLevelJourneyRouteCompletionBinding binding;
					if (value.type != JsonValue::Type::Object ||
						!GetString(value, "routeId", &binding.routeId) ||
						!GetString(value, "objectId", &binding.objectId) ||
						!completionRouteIds.insert(binding.routeId).second ||
						!completionObjectIds.insert(binding.objectId).second) {
						return FailExperienceContract(
							contract,
							"invalid_first_route_completion_binding",
							"Every first-route completion binding requires unique route and support object identities.");
					}
					const auto route = std::find_if(
						contract.continuousJourney
							.firstDecisionRouteEntries.begin(),
						contract.continuousJourney
							.firstDecisionRouteEntries.end(),
						[&](const AiLevelJourneyRouteEntryBinding& entry) {
							return entry.routeId == binding.routeId;
						});
					if (route == contract.continuousJourney
							.firstDecisionRouteEntries.end()) {
						return FailExperienceContract(
							contract,
							"first_route_completion_route_unknown",
							"Every first-route completion route must match one first-decision route entry.");
					}
					contract.continuousJourney
						.firstRouteCompletionBindings.push_back(
							std::move(binding));
				}
				contract.continuousJourney
					.firstRouteCompletionRequired = true;
				contract.continuousJourney
					.firstRouteCompletionEvidenceConsumedByActor = false;
				contract.continuousJourney
					.reconvergenceRequiresRouteCompletion = true;
			}
			if (!GetNumber(*journey, "wholeLevelGoalRadiusMeters", &number) ||
				number < 1.0 || number > 6.0) {
				return FailExperienceContract(contract, "invalid_journey_goal_radius", "Journey whole-level goal radius is outside the bounded range.");
			}
			contract.continuousJourney.wholeLevelGoalRadiusMeters =
				static_cast<float>(number);
			const JsonValue* informationRewardRoute =
				journey->Find("informationRewardRouteId");
			const JsonValue* informationRewardExclusive =
				journey->Find(
					"informationRewardExclusiveBeforeFirstReconvergence");
			if ((informationRewardRoute && !informationRewardExclusive) ||
				(!informationRewardRoute && informationRewardExclusive)) {
				return FailExperienceContract(
					contract,
					"continuous_journey_information_reward_contract_incomplete",
					"informationRewardRouteId and informationRewardExclusiveBeforeFirstReconvergence must be supplied together.");
			}
			if (informationRewardRoute) {
				bool exclusive = false;
				if (!GetString(
						*journey,
						"informationRewardRouteId",
						&contract.continuousJourney
							.informationRewardRouteId) ||
					!GetBool(
						*journey,
						"informationRewardExclusiveBeforeFirstReconvergence",
						&exclusive) ||
					!exclusive) {
					return FailExperienceContract(
						contract,
						"continuous_journey_information_reward_contract_invalid",
						"The optional information reward contract requires a non-empty route ID and exclusive-before-reconvergence=true.");
				}
				const auto matchingRoute = std::find_if(
					contract.continuousJourney
						.firstDecisionRouteEntries.begin(),
					contract.continuousJourney
						.firstDecisionRouteEntries.end(),
					[&](const AiLevelJourneyRouteEntryBinding& entry) {
						return entry.routeId ==
							contract.continuousJourney
								.informationRewardRouteId;
					});
				if (matchingRoute ==
					contract.continuousJourney
						.firstDecisionRouteEntries.end()) {
					return FailExperienceContract(
						contract,
						"continuous_journey_information_reward_route_unknown",
						"The information reward route must name one first-decision route.");
				}
				contract.continuousJourney
					.informationRewardExclusiveBeforeFirstReconvergence =
					true;
			}
			if (!GetBool(*journey, "firstDecisionRequired", &firstDecisionRequired) ||
				!firstDecisionRequired ||
				!GetBool(*journey, "statefulReturnRequired", &statefulReturnRequired) ||
				!statefulReturnRequired ||
				!GetBool(*journey, "secondDecisionRequired", &secondDecisionRequired) ||
				(!structureFlexibleJourney && !secondDecisionRequired) ||
				!GetBool(*journey, "wholeLevelCompletionRequired", &wholeLevelCompletionRequired) ||
				!wholeLevelCompletionRequired ||
				!GetBool(*journey, "visibleSemanticCuesOnly", &visibleSemanticCuesOnly) ||
				!visibleSemanticCuesOnly ||
				!GetBool(*journey, "hiddenObjectCoordinatesConsumed", &hiddenObjectCoordinatesConsumed) ||
				hiddenObjectCoordinatesConsumed ||
				!GetBool(*journey, "evaluatorMilestonesConsumedByActor", &evaluatorMilestonesConsumedByActor) ||
				evaluatorMilestonesConsumedByActor ||
				!GetBool(*journey, "staticGraphOrderSufficient", &staticGraphOrderSufficient) ||
				staticGraphOrderSufficient ||
				(contract.continuousJourney.informationValueRequired &&
				 contract.continuousJourney.requiredInformationTargetObjectId !=
					 contract.informationValue.informationTargetObjectId)) {
				return FailExperienceContract(
					contract,
					"continuous_journey_proxy_guard_missing",
					"Continuous journey requires its declared decisions, physical stateful return, whole-level completion, visible semantic cues only, no hidden/evaluator coordinates in Actor input, and staticGraphOrderSufficient=false.");
			}
			contract.continuousJourney.actorPolicyInput = true;
			contract.continuousJourney.firstDecisionRequired = true;
			contract.continuousJourney.statefulReturnRequired = true;
			contract.continuousJourney.secondDecisionRequired =
				secondDecisionRequired;
			contract.continuousJourney.wholeLevelCompletionRequired = true;
			contract.continuousJourney.visibleSemanticCuesOnly = true;
			contract.continuousJourney.hiddenObjectCoordinatesConsumed = false;
			contract.continuousJourney.evaluatorMilestonesConsumedByActor = false;
			contract.continuousJourney.staticGraphOrderSufficient = false;
			contract.continuousJourney.valid = true;
		}
	}

	const JsonValue* directionalAffordance =
		root.Find("directionalAffordance");
	if (directionalAffordance &&
		directionalAffordance->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = false;
		bool visibleEvidenceOnly = false;
		bool hiddenObjectCoordinatesConsumed = true;
		bool staticGraphOrderSufficient = true;
		double maximumGuidanceDistance = 0.0;
		if (!GetBool(*directionalAffordance, "enabled", &enabled)) {
			return FailExperienceContract(
				contract,
				"directional_affordance_enabled_missing",
				"directionalAffordance.enabled is required.");
		}
		contract.directionalAffordance.enabled = enabled;
		if (enabled) {
			const JsonValue* routes =
				directionalAffordance->Find("routes");
			const bool directionalAffordanceSchemaSupported =
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.12" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.13" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.14" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.15" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.16" ||
				schema ==
					"ai.native.level_design.experience_stateful_contract.v0.17";
			if (!directionalAffordanceSchemaSupported ||
				!contract.continuousJourney.valid ||
				!GetBool(
					*directionalAffordance,
					"actorPolicyInput",
					&actorPolicyInput) ||
				!actorPolicyInput ||
				!GetBool(
					*directionalAffordance,
					"visibleEvidenceOnly",
					&visibleEvidenceOnly) ||
				!visibleEvidenceOnly ||
				!GetBool(
					*directionalAffordance,
					"hiddenObjectCoordinatesConsumed",
					&hiddenObjectCoordinatesConsumed) ||
				hiddenObjectCoordinatesConsumed ||
				!GetBool(
					*directionalAffordance,
					"staticGraphOrderSufficient",
					&staticGraphOrderSufficient) ||
				staticGraphOrderSufficient ||
				!GetString(
					*directionalAffordance,
					"decisionObjectId",
					&contract.directionalAffordance.decisionObjectId) ||
				!GetNumber(
					*directionalAffordance,
					"maximumGuidanceDistanceMeters",
					&maximumGuidanceDistance) ||
				maximumGuidanceDistance < 2.0 ||
				maximumGuidanceDistance > 24.0 ||
				!routes || routes->type != JsonValue::Type::Array ||
				routes->array.size() !=
					contract.continuousJourney
						.firstDecisionRouteEntries.size()) {
				return FailExperienceContract(
					contract,
					"invalid_directional_affordance_contract",
					"Directional affordance v0.12-v0.17 requires current visual evidence only, no hidden coordinates, the journey first decision, one binding per first-decision route, and a bounded guidance distance.");
			}
			std::unordered_set<std::string> routeIds;
			std::unordered_set<std::string> entryIds;
			std::unordered_set<std::string> cueIds;
			std::unordered_set<std::string> continuationIds;
			contract.directionalAffordance.routes.clear();
			for (const JsonValue& value : routes->array) {
				AiLevelDirectionalAffordanceRouteBinding binding;
				if (value.type != JsonValue::Type::Object ||
					!GetString(value, "routeId", &binding.routeId) ||
					!GetString(value, "entryObjectId", &binding.entryObjectId) ||
					!GetString(value, "directionCueObjectId", &binding.directionCueObjectId) ||
					!GetString(value, "continuationSupportObjectId", &binding.continuationSupportObjectId) ||
					!routeIds.insert(binding.routeId).second ||
					!entryIds.insert(binding.entryObjectId).second ||
					!cueIds.insert(binding.directionCueObjectId).second ||
					!continuationIds.insert(
						binding.continuationSupportObjectId).second) {
					return FailExperienceContract(
						contract,
						"invalid_directional_affordance_route_binding",
						"Directional route bindings require unique route, entry, cue, and continuation-support identities.");
				}
				const auto journeyEntry = std::find_if(
					contract.continuousJourney.firstDecisionRouteEntries.begin(),
					contract.continuousJourney.firstDecisionRouteEntries.end(),
					[&](const AiLevelJourneyRouteEntryBinding& candidate) {
						return candidate.routeId == binding.routeId &&
							candidate.objectId == binding.entryObjectId;
					});
				if (journeyEntry ==
					contract.continuousJourney.firstDecisionRouteEntries.end()) {
					return FailExperienceContract(
						contract,
						"directional_affordance_journey_route_mismatch",
						"Each directional affordance route must match one journey first-decision route and entry object.");
				}
				contract.directionalAffordance.routes.push_back(
					std::move(binding));
			}
			if (contract.directionalAffordance.decisionObjectId !=
				contract.continuousJourney.firstDecisionObjectId) {
				return FailExperienceContract(
					contract,
					"directional_affordance_decision_mismatch",
					"Directional affordance must bind the journey first decision.");
			}
			contract.directionalAffordance.actorPolicyInput = true;
			contract.directionalAffordance.visibleEvidenceOnly = true;
			contract.directionalAffordance.hiddenObjectCoordinatesConsumed = false;
			contract.directionalAffordance.staticGraphOrderSufficient = false;
			contract.directionalAffordance.maximumGuidanceDistanceMeters =
				static_cast<float>(maximumGuidanceDistance);
			contract.directionalAffordance.valid = true;
		}
	}

	const JsonValue* routeContinuationAffordance =
		root.Find("routeContinuationAffordance");
	if (routeContinuationAffordance &&
		routeContinuationAffordance->type == JsonValue::Type::Object) {
		bool enabled = false;
		bool actorPolicyInput = false;
		bool visibleEvidenceOnly = false;
		bool hiddenObjectCoordinatesConsumed = true;
		bool staticGraphOrderSufficient = true;
		double maximumGuidanceDistance = 0.0;
		double maximumRecentObservationAgeSteps = 0.0;
		if (!GetBool(
				*routeContinuationAffordance,
				"enabled",
				&enabled)) {
			return FailExperienceContract(
				contract,
				"route_continuation_affordance_enabled_missing",
				"routeContinuationAffordance.enabled is required.");
		}
		contract.routeContinuationAffordance.enabled = enabled;
		if (enabled) {
			const JsonValue* routes =
				routeContinuationAffordance->Find("routes");
			if ((schema !=
					"ai.native.level_design.experience_stateful_contract.v0.13" &&
				 schema !=
					"ai.native.level_design.experience_stateful_contract.v0.14") ||
				!contract.continuousJourney.valid ||
				!GetBool(
					*routeContinuationAffordance,
					"actorPolicyInput",
					&actorPolicyInput) ||
				!actorPolicyInput ||
				!GetBool(
					*routeContinuationAffordance,
					"visibleEvidenceOnly",
					&visibleEvidenceOnly) ||
				!visibleEvidenceOnly ||
				!GetBool(
					*routeContinuationAffordance,
					"hiddenObjectCoordinatesConsumed",
					&hiddenObjectCoordinatesConsumed) ||
				hiddenObjectCoordinatesConsumed ||
				!GetBool(
					*routeContinuationAffordance,
					"staticGraphOrderSufficient",
					&staticGraphOrderSufficient) ||
				staticGraphOrderSufficient ||
				!GetNumber(
					*routeContinuationAffordance,
					"maximumGuidanceDistanceMeters",
					&maximumGuidanceDistance) ||
				maximumGuidanceDistance < 2.0 ||
				maximumGuidanceDistance > 24.0 ||
				!GetNumber(
					*routeContinuationAffordance,
					"maximumRecentObservationAgeSteps",
					&maximumRecentObservationAgeSteps) ||
				maximumRecentObservationAgeSteps < 1.0 ||
				maximumRecentObservationAgeSteps > 48.0 ||
				!routes || routes->type != JsonValue::Type::Array ||
				routes->array.empty()) {
				return FailExperienceContract(
					contract,
					"invalid_route_continuation_affordance_contract",
					"Route-continuation affordance v0.13-v0.14 requires current visual evidence only, no hidden coordinates or static route order, one or more committed-route bindings, and bounded distance and memory age.");
			}
			std::unordered_set<std::string> cueIds;
			std::unordered_set<std::string> continuationIds;
			contract.routeContinuationAffordance.routes.clear();
			for (const JsonValue& value : routes->array) {
				AiLevelRouteContinuationAffordanceBinding binding;
				if (value.type != JsonValue::Type::Object ||
					!GetString(value, "routeId", &binding.routeId) ||
					!GetString(
						value,
						"directionCueObjectId",
						&binding.directionCueObjectId) ||
					!GetString(
						value,
						"continuationSupportObjectId",
						&binding.continuationSupportObjectId) ||
					!cueIds.insert(binding.directionCueObjectId).second ||
					!continuationIds.insert(
						binding.continuationSupportObjectId).second) {
					return FailExperienceContract(
						contract,
						"invalid_route_continuation_affordance_binding",
						"Route-continuation bindings require a route and unique cue and continuation-support identities.");
				}
				const auto journeyEntry = std::find_if(
					contract.continuousJourney.firstDecisionRouteEntries.begin(),
					contract.continuousJourney.firstDecisionRouteEntries.end(),
					[&](const AiLevelJourneyRouteEntryBinding& candidate) {
						return candidate.routeId == binding.routeId;
					});
				if (journeyEntry ==
					contract.continuousJourney.firstDecisionRouteEntries.end()) {
					return FailExperienceContract(
						contract,
						"route_continuation_affordance_route_mismatch",
						"Each route-continuation affordance must bind one journey first-decision route.");
				}
				contract.routeContinuationAffordance.routes.push_back(
					std::move(binding));
			}
			contract.routeContinuationAffordance.actorPolicyInput = true;
			contract.routeContinuationAffordance.visibleEvidenceOnly = true;
			contract.routeContinuationAffordance
				.hiddenObjectCoordinatesConsumed = false;
			contract.routeContinuationAffordance.staticGraphOrderSufficient =
				false;
			contract.routeContinuationAffordance.maximumGuidanceDistanceMeters =
				static_cast<float>(maximumGuidanceDistance);
			contract.routeContinuationAffordance
				.maximumRecentObservationAgeSteps =
				static_cast<uint32_t>(maximumRecentObservationAgeSteps);
			contract.routeContinuationAffordance.valid = true;
		}
	}

	if (contract.decisionZonePresentation.valid) {
		if (!contract.continuousJourney.valid ||
			contract.decisionZonePresentation.decisionObjectId !=
				contract.continuousJourney.firstDecisionObjectId) {
			return FailExperienceContract(
				contract,
				"decision_zone_presentation_journey_binding_mismatch",
				"Decision-zone presentation must bind the same first decision used by the continuous journey.");
		}
		std::unordered_set<std::string> journeyRouteIds;
		for (const AiLevelJourneyRouteEntryBinding& entry :
			contract.continuousJourney.firstDecisionRouteEntries) {
			journeyRouteIds.insert(entry.routeId);
		}
		for (const AiLevelDecisionZonePresentationRouteBinding& route :
			contract.decisionZonePresentation.routes) {
			if (journeyRouteIds.find(route.routeId) ==
				journeyRouteIds.end()) {
				return FailExperienceContract(
					contract,
					"decision_zone_presentation_route_identity_mismatch",
					"Every presentation route must match one first-decision journey route.");
			}
		}
	}
	if (contract.decisionZoneExperienceContrast.valid) {
		if (!contract.continuousJourney.valid ||
			contract.decisionZoneExperienceContrast.decisionObjectId !=
				contract.continuousJourney.firstDecisionObjectId) {
			return FailExperienceContract(
				contract,
				"decision_zone_experience_contrast_journey_binding_mismatch",
				"Decision-zone experience contrast must bind the same first decision used by the continuous journey.");
		}
		std::unordered_map<std::string, std::string> journeyEntries;
		for (const AiLevelJourneyRouteEntryBinding& entry :
			contract.continuousJourney.firstDecisionRouteEntries) {
			journeyEntries[entry.routeId] = entry.objectId;
		}
		for (
			const AiLevelDecisionZoneExperienceContrastRouteBinding& route :
			contract.decisionZoneExperienceContrast.routes) {
			const auto found = journeyEntries.find(route.routeId);
			if (found == journeyEntries.end() ||
				found->second != route.entryObjectId) {
				return FailExperienceContract(
					contract,
					"decision_zone_experience_contrast_route_identity_mismatch",
					"Every experience-contrast route and entry must exactly match one first-decision Journey binding.");
			}
		}
	}

	if (!contract.informationValue.valid &&
		!contract.statefulInteraction.valid) {
		return FailExperienceContract(
			contract,
			"level_experience_contract_has_no_enabled_capability",
			"At least one information-value or stateful-interaction capability must be enabled.");
	}
	contract.valid = true;
	contract.message =
		"Pinned Capability Stack experience/stateful contract accepted as bounded Runtime validation context; passing it does not prove general design quality.";
	return contract;
}
