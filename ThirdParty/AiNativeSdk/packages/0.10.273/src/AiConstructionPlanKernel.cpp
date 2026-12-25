#include "AiConstructionPlanKernel.h"
#include "AiNativeAssetInteraction.h"
#include "AiNativeRoomAppearance.h"
#include "AiNativeDecoratedDraft.h"
#include "AiNativeRoomBounceBinding.h"
#include "AiConstructionFinishBinding.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <map>
#include <queue>
#include <set>
#include <sstream>
#include <utility>
#include <stdexcept>
#include <tuple>

namespace {
	constexpr std::size_t kMaximumPayloadBytes = 256 * 1024;
	constexpr std::size_t kMaximumParts = kAiConstructionMaximumParts;
	constexpr std::size_t kMaximumStringLength = 96;
	constexpr float kMaximumCoordinate = 10000.0f;
	constexpr float kMaximumPartSize = 64.0f;
	// Unscoped building eaves extend each horizontal wall dimension by this
	// amount. Boundary subdivision reserves it without weakening the part cap.
	constexpr float kBuildingTrimHorizontalExtent = 0.08f;
	constexpr float kMaximumOffset = 256.0f;
	constexpr float kEpsilon = 0.0005f;

	struct JsonValue {
		enum class Type { Null, Bool, Number, String, Array, Object };
		Type type = Type::Null;
		bool boolean = false;
		double number = 0.0;
		std::string string;
		std::vector<JsonValue> array;
		std::map<std::string, JsonValue> object;
		std::size_t sourceBegin = 0, sourceEnd = 0;

		const JsonValue* Find(const char* key) const {
			if (type != Type::Object || !key) return nullptr;
			const auto found = object.find(key);
			return found == object.end() ? nullptr : &found->second;
		}
	};

	class JsonParser {
	public:
		explicit JsonParser(const std::string& text, std::size_t stringLimit = kMaximumStringLength) : mText(text), mStringLimit(stringLimit) {}

		bool Parse(JsonValue& out, std::string& error) {
			SkipSpace();
			if (!ParseValue(0, out)) {
				error = mError.empty() ? "construction_plan_json_invalid" : mError;
				return false;
			}
			SkipSpace();
			if (mPosition != mText.size()) {
				error = "construction_plan_json_trailing_data";
				return false;
			}
			return true;
		}

	private:
		bool ParseValue(std::size_t depth, JsonValue& out) {
			if (depth > 32) return Fail("construction_plan_json_too_deep");
			SkipSpace();
			if (mPosition >= mText.size()) return Fail("construction_plan_json_unexpected_end");
			const char c = mText[mPosition];
			if (c == '{') return ParseObject(depth + 1, out);
			if (c == '[') return ParseArray(depth + 1, out);
			if (c == '"') {
				out.type = JsonValue::Type::String;
				return ParseString(out.string);
			}
			if (c == 't' && ConsumeLiteral("true")) {
				out.type = JsonValue::Type::Bool; out.boolean = true; return true;
			}
			if (c == 'f' && ConsumeLiteral("false")) {
				out.type = JsonValue::Type::Bool; out.boolean = false; return true;
			}
			if (c == 'n' && ConsumeLiteral("null")) {
				out.type = JsonValue::Type::Null; return true;
			}
			return ParseNumber(out);
		}

		bool ParseObject(std::size_t depth, JsonValue& out) {
			++mPosition;
			out.type = JsonValue::Type::Object;
			SkipSpace();
			if (ConsumeChar('}')) return true;
			while (mPosition < mText.size()) {
				std::string key;
				if (!ParseString(key)) return false;
				SkipSpace();
				if (!ConsumeChar(':')) return Fail("construction_plan_json_expected_colon");
				JsonValue value;
				value.sourceBegin = mPosition;
				if (!ParseValue(depth, value)) return false;
				value.sourceEnd = mPosition;
				if (!out.object.emplace(std::move(key), std::move(value)).second) {
					return Fail("construction_plan_json_duplicate_key");
				}
				SkipSpace();
				if (ConsumeChar('}')) return true;
				if (!ConsumeChar(',')) return Fail("construction_plan_json_expected_comma");
				SkipSpace();
			}
			return Fail("construction_plan_json_unterminated_object");
		}

		bool ParseArray(std::size_t depth, JsonValue& out) {
			++mPosition;
			out.type = JsonValue::Type::Array;
			SkipSpace();
			if (ConsumeChar(']')) return true;
			while (mPosition < mText.size()) {
				JsonValue value;
				value.sourceBegin = mPosition;
				if (!ParseValue(depth, value)) return false;
				value.sourceEnd = mPosition;
				out.array.push_back(std::move(value));
				SkipSpace();
				if (ConsumeChar(']')) return true;
				if (!ConsumeChar(',')) return Fail("construction_plan_json_expected_comma");
				SkipSpace();
			}
			return Fail("construction_plan_json_unterminated_array");
		}

		bool ParseHex4(unsigned& value) {
			value = 0;
			for (int i = 0; i < 4; ++i) {
				if (mPosition >= mText.size()) return Fail("construction_plan_json_invalid_unicode_escape");
				const unsigned char c = static_cast<unsigned char>(mText[mPosition++]);
				const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
				if (digit < 0) return Fail("construction_plan_json_invalid_unicode_escape");
				value = value * 16 + static_cast<unsigned>(digit);
			}
			return true;
		}

		bool ParseString(std::string& out) {
			if (!ConsumeChar('"')) return Fail("construction_plan_json_expected_string");
			out.clear();
			while (mPosition < mText.size()) {
				const char c = mText[mPosition++];
				if (c == '"') return out.size() <= mStringLimit || Fail("construction_plan_string_too_long");
				if (static_cast<unsigned char>(c) < 0x20) return Fail("construction_plan_string_control_character");
				if (c != '\\') { out.push_back(c); continue; }
				if (mPosition >= mText.size()) return Fail("construction_plan_json_invalid_escape");
				const char escaped = mText[mPosition++];
				switch (escaped) {
				case '"': out.push_back('"'); break;
				case '\\': out.push_back('\\'); break;
				case '/': out.push_back('/'); break;
				case 'b': out.push_back('\b'); break;
				case 'f': out.push_back('\f'); break;
				case 'n': out.push_back('\n'); break;
				case 'r': out.push_back('\r'); break;
				case 't': out.push_back('\t'); break;
				case 'u': {
					// RFC 8259 strings: PowerShell 5.1 may escape even ASCII '>'.
					// Decode before identity comparison and the existing UTF-8 byte budget.
					unsigned cp = 0;
					if (!ParseHex4(cp)) return false;
					if (cp >= 0xD800 && cp <= 0xDBFF) {
						if (!ConsumeChar('\\') || !ConsumeChar('u')) return Fail("construction_plan_json_invalid_surrogate");
						unsigned low = 0; if (!ParseHex4(low)) return false;
						if (low < 0xDC00 || low > 0xDFFF) return Fail("construction_plan_json_invalid_surrogate");
						cp = 0x10000 + ((cp - 0xD800) << 10) + low - 0xDC00;
					} else if (cp >= 0xDC00 && cp <= 0xDFFF) return Fail("construction_plan_json_invalid_surrogate");
					if (cp <= 0x7F) out.push_back(static_cast<char>(cp));
					else {
						if (cp > 0xFFFF) out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
						if (cp > 0x7FF) out.push_back(static_cast<char>((cp > 0xFFFF ? 0x80 : 0xE0) | ((cp >> 12) & 0x3F)));
						out.push_back(static_cast<char>((cp > 0x7FF ? 0x80 : 0xC0) | ((cp >> 6) & 0x3F)));
						out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
					}
					break;
				}
				default: return Fail("construction_plan_json_unsupported_escape");
				}
			}
			return Fail("construction_plan_json_unterminated_string");
		}

		bool ParseNumber(JsonValue& out) {
			const char* begin = mText.c_str() + mPosition;
			char* end = nullptr;
			const double number = std::strtod(begin, &end);
			if (end == begin || !std::isfinite(number)) return Fail("construction_plan_json_invalid_number");
			mPosition += static_cast<std::size_t>(end - begin);
			out.type = JsonValue::Type::Number;
			out.number = number;
			return true;
		}

		bool ConsumeLiteral(const char* literal) {
			const std::size_t length = std::char_traits<char>::length(literal);
			if (mText.compare(mPosition, length, literal) != 0) return false;
			mPosition += length;
			return true;
		}

		bool ConsumeChar(char expected) {
			if (mPosition >= mText.size() || mText[mPosition] != expected) return false;
			++mPosition;
			return true;
		}

		void SkipSpace() {
			while (mPosition < mText.size() && std::isspace(static_cast<unsigned char>(mText[mPosition]))) ++mPosition;
		}

		bool Fail(const char* error) {
			mError = error ? error : "construction_plan_json_invalid";
			return false;
		}

		const std::string& mText;
		std::size_t mStringLimit = kMaximumStringLength;
		std::size_t mPosition = 0;
		std::string mError;
	};

	struct SourcePart {
		std::string partId;
		std::string anchorPartId;
		std::string relation;
		std::string semanticRole;
		std::string colorRole;
		std::string primitiveKind = "cube";
		AiConstructionMeshReference mesh;
		AiConstructionFinishBinding architecturalFinish;
		std::string collisionPolicy = "solid";
		std::string traversalRole;
		std::string modelFace;
		std::string targetPartId;
		DirectX::XMFLOAT3 targetOffset = {};
		DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };
		DirectX::XMFLOAT3 offset = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT3 rotation = { 0.0f, 0.0f, 0.0f };
		float gap = 0.0f;
	};

	struct SourceSpatialContract {
		std::string contractId;
		std::string relation;
		std::string fromPartId;
		std::string toPartId;
		float maximumGap = 0.25f;
		float maximumHeightDelta = 0.05f;
		float minimumLateralOverlap = 0.50f;
	};

	struct SourceTopologyContract {
		std::string contractId;
		std::string relation;
		std::vector<std::string> partIds;
		float maximumGap = 0.25f;
		float maximumHeightDelta = 0.05f;
		float minimumLateralOverlap = 0.50f;
	};

	struct SourceBoundaryProgram {
		std::string programId;
		std::string relation;
		std::vector<std::string> supportPartIds;
		std::string partIdPrefix;
		std::string semanticRole = "closed_boundary";
		std::string colorRole = "structural_wall";
		std::string collisionPolicy = "solid";
		float wallHeight = 3.0f;
		float wallThickness = 0.4f;
		float minimumWallHeight = 2.4f;
	};

	struct SourceBoundaryPortal {
		std::string portalId;
		std::string boundaryProgramId;
		std::string supportPartId;
		std::string edge;
		float openingWidth = 0.0f;
	};

	struct BoundaryEdge {
		bool vertical = false;
		float fixed = 0.0f;
		float start = 0.0f;
		float end = 0.0f;
		float insideX = 0.0f;
		float insideZ = 0.0f;
		float floorTop = 0.0f;
		std::string supportPartId;
	};

	struct OrderedBoundaryResult {
		std::vector<BoundaryEdge> edges;
		std::uint32_t loopCount = 0;
		std::uint32_t duplicateEdgeCount = 0;
		bool closed = false;
	};

	AiConstructionPlanCompileResult Reject(const std::string& code, const std::string& message) {
		AiConstructionPlanCompileResult result;
		result.errorCode = code;
		result.message = message;
		return result;
	}

	bool GetBool(const JsonValue& object, const char* key, bool& out) {
        const auto* value=object.Find(key);
        if(!value || value->type!=JsonValue::Type::Bool)return false;
        out=value->boolean;return true;
    }
	bool GetString(const JsonValue& object, const char* key, std::string& out, bool required = true) {
		const JsonValue* value = object.Find(key);
		if (!value) return !required;
		if (value->type != JsonValue::Type::String || value->string.empty() || value->string.size() > kMaximumStringLength) return false;
		out = value->string;
		return true;
	}

	bool GetNumber(const JsonValue& object, const char* key, float& out, bool required = true) {
		const JsonValue* value = object.Find(key);
		if (!value) return !required;
		if (value->type != JsonValue::Type::Number || !std::isfinite(value->number)) return false;
		out = static_cast<float>(value->number);
		return true;
	}

	bool GetFloat3(const JsonValue& object, const char* key, DirectX::XMFLOAT3& out, bool required = true) {
		const JsonValue* value = object.Find(key);
		if (!value) return !required;
		if (value->type != JsonValue::Type::Array || value->array.size() != 3) return false;
		float values[3] = {};
		for (std::size_t i = 0; i < 3; ++i) {
			if (value->array[i].type != JsonValue::Type::Number || !std::isfinite(value->array[i].number)) return false;
			values[i] = static_cast<float>(value->array[i].number);
		}
		out = { values[0], values[1], values[2] };
		return true;
	}

	bool GetStringArray(const JsonValue& object, const char* key, std::vector<std::string>& out) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Array || value->array.empty() || value->array.size() > kMaximumParts) return false;
		std::set<std::string> unique;
		for (const JsonValue& item : value->array) {
			if (item.type != JsonValue::Type::String || item.string.empty() || item.string.size() > kMaximumStringLength ||
				!unique.insert(item.string).second) return false;
			out.push_back(item.string);
		}
		return true;
	}

	bool InRange(const DirectX::XMFLOAT3& value, float maximum) {
		return std::fabs(value.x) <= maximum && std::fabs(value.y) <= maximum && std::fabs(value.z) <= maximum;
	}

	bool PositiveSize(const DirectX::XMFLOAT3& value) {
		return value.x >= 0.05f && value.y >= 0.05f && value.z >= 0.05f &&
			value.x <= kMaximumPartSize && value.y <= kMaximumPartSize && value.z <= kMaximumPartSize;
	}

	DirectX::XMFLOAT4 ResolveColor(const std::string& role, bool* recognized = nullptr) {
		if (recognized) *recognized = true;
		if (role == "walkable_floor") return { 0.28f, 0.58f, 0.34f, 1.0f };
		if (role == "structural_wall") return { 0.52f, 0.58f, 0.68f, 1.0f };
		if (role == "overhead_roof") return { 0.58f, 0.20f, 0.16f, 1.0f };
		if (role == "portal_threshold") return { 0.92f, 0.58f, 0.16f, 1.0f };
		if (role == "prop_wood") return { 0.48f, 0.28f, 0.13f, 1.0f };
		if (role == "interactable") return { 0.62f, 0.30f, 0.78f, 1.0f };
		if (role == "landmark") return { 0.92f, 0.78f, 0.18f, 1.0f };
		if (role == "character_skin") return { 0.86f, 0.62f, 0.47f, 1.0f };
		if (role == "character_cloth") return { 0.18f, 0.38f, 0.78f, 1.0f };
		if (role == "character_hair") return { 0.12f, 0.08f, 0.05f, 1.0f };
		if (role == "metal") return { 0.62f, 0.67f, 0.72f, 1.0f };
		if (recognized) *recognized = false;
		return { 0.72f, 0.72f, 0.72f, 1.0f };
	}

	DirectX::XMFLOAT3 Add(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	bool RotationIsZero(const DirectX::XMFLOAT3& rotation) {
		return std::fabs(rotation.x) <= kEpsilon && std::fabs(rotation.y) <= kEpsilon && std::fabs(rotation.z) <= kEpsilon;
	}

	float IntervalGap(const float aMinimum, const float aMaximum, const float bMinimum, const float bMaximum) {
		return std::max(0.0f, std::max(aMinimum, bMinimum) - std::min(aMaximum, bMaximum));
	}

	float IntervalOverlap(const float aMinimum, const float aMaximum, const float bMinimum, const float bMaximum) {
		return std::max(0.0f, std::min(aMaximum, bMaximum) - std::max(aMinimum, bMinimum));
	}

	AiConstructionSpatialContractResult EvaluateWalkableConnection(
		const SourceSpatialContract& contract,
		const AiConstructionResolvedPart& from,
		const AiConstructionResolvedPart& to) {
		AiConstructionSpatialContractResult evaluation;
		evaluation.contractId = contract.contractId;
		evaluation.relation = contract.relation;
		evaluation.fromPartId = contract.fromPartId;
		evaluation.toPartId = contract.toPartId;
		evaluation.maximumGap = contract.maximumGap;
		evaluation.maximumHeightDelta = contract.maximumHeightDelta;
		evaluation.minimumLateralOverlap = contract.minimumLateralOverlap;
		if (!RotationIsZero(from.rotationEulerRadians) || !RotationIsZero(to.rotationEulerRadians)) {
			evaluation.reasonCode = "construction_spatial_contract_rotated_part_unsupported";
			return evaluation;
		}
		const float fromMinX = from.position.x - from.size.x * 0.5f;
		const float fromMaxX = from.position.x + from.size.x * 0.5f;
		const float fromMinZ = from.position.z - from.size.z * 0.5f;
		const float fromMaxZ = from.position.z + from.size.z * 0.5f;
		const float toMinX = to.position.x - to.size.x * 0.5f;
		const float toMaxX = to.position.x + to.size.x * 0.5f;
		const float toMinZ = to.position.z - to.size.z * 0.5f;
		const float toMaxZ = to.position.z + to.size.z * 0.5f;
		const float xGap = IntervalGap(fromMinX, fromMaxX, toMinX, toMaxX);
		const float zGap = IntervalGap(fromMinZ, fromMaxZ, toMinZ, toMaxZ);
		const float xOverlap = IntervalOverlap(fromMinX, fromMaxX, toMinX, toMaxX);
		const float zOverlap = IntervalOverlap(fromMinZ, fromMaxZ, toMinZ, toMaxZ);
		evaluation.measuredHorizontalGap = xGap > 0.0f && zGap > 0.0f
			? std::sqrt(xGap * xGap + zGap * zGap)
			: std::max(xGap, zGap);
		evaluation.measuredHeightDelta = std::fabs(
			(from.position.y + from.size.y * 0.5f) -
			(to.position.y + to.size.y * 0.5f));
		const bool connectedAcrossX = xGap <= contract.maximumGap + kEpsilon &&
			zOverlap + kEpsilon >= contract.minimumLateralOverlap;
		const bool connectedAcrossZ = zGap <= contract.maximumGap + kEpsilon &&
			xOverlap + kEpsilon >= contract.minimumLateralOverlap;
		evaluation.measuredLateralOverlap = connectedAcrossX
			? zOverlap
			: xOverlap;
		if (evaluation.measuredHeightDelta > contract.maximumHeightDelta + kEpsilon) {
			evaluation.reasonCode = "construction_spatial_contract_height_mismatch";
			return evaluation;
		}
		if (!connectedAcrossX && !connectedAcrossZ) {
			evaluation.reasonCode = evaluation.measuredHorizontalGap > contract.maximumGap + kEpsilon
				? "construction_spatial_contract_gap_exceeded"
				: "construction_spatial_contract_lateral_overlap_insufficient";
			return evaluation;
		}
		evaluation.satisfied = true;
		evaluation.reasonCode = "satisfied";
		return evaluation;
	}

	bool NearlyEqual(const float a, const float b) {
		return std::fabs(a - b) <= kEpsilon;
	}

	void SortUniqueCoordinates(std::vector<float>& values) {
		std::sort(values.begin(), values.end());
		values.erase(std::unique(values.begin(), values.end(), [](const float a, const float b) {
			return NearlyEqual(a, b);
		}), values.end());
	}

	bool EdgeMergeCompatible(const BoundaryEdge& a, const BoundaryEdge& b) {
		return a.vertical == b.vertical && NearlyEqual(a.fixed, b.fixed) &&
			NearlyEqual(a.insideX, b.insideX) && NearlyEqual(a.insideZ, b.insideZ) &&
			NearlyEqual(a.floorTop, b.floorTop) &&
			NearlyEqual(a.end, b.start);
	}

	DirectX::XMFLOAT3 DirectedBoundaryEndpoint(const BoundaryEdge& edge, const bool start) {
		if (edge.vertical) {
			// Keep the walkable union on the left of the directed boundary. The
			// west side therefore runs south and the east side runs north.
			const bool reverse = edge.insideX > 0.0f;
			const float coordinate = reverse
				? (start ? edge.end : edge.start)
				: (start ? edge.start : edge.end);
			return { edge.fixed, edge.floorTop, coordinate };
		}
		// The south side runs east and the north side runs west.
		const bool reverse = edge.insideZ < 0.0f;
		const float coordinate = reverse
			? (start ? edge.end : edge.start)
			: (start ? edge.start : edge.end);
		return { coordinate, edge.floorTop, edge.fixed };
	}

	bool BoundaryEndpointsEqual(const BoundaryEdge& first, const BoundaryEdge& second) {
		const DirectX::XMFLOAT3 firstStart = DirectedBoundaryEndpoint(first, true);
		const DirectX::XMFLOAT3 firstEnd = DirectedBoundaryEndpoint(first, false);
		const DirectX::XMFLOAT3 secondStart = DirectedBoundaryEndpoint(second, true);
		const DirectX::XMFLOAT3 secondEnd = DirectedBoundaryEndpoint(second, false);
		const auto equal = [](const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
			return NearlyEqual(a.x, b.x) && NearlyEqual(a.y, b.y) && NearlyEqual(a.z, b.z);
		};
		return (equal(firstStart, secondStart) && equal(firstEnd, secondEnd)) ||
			(equal(firstStart, secondEnd) && equal(firstEnd, secondStart));
	}

	OrderedBoundaryResult OrderBoundaryRing(const std::vector<BoundaryEdge>& input) {
		OrderedBoundaryResult result;
		if (input.empty()) return result;
		for (std::size_t first = 0; first < input.size(); ++first) {
			if (NearlyEqual(input[first].start, input[first].end)) {
				++result.duplicateEdgeCount;
			}
			for (std::size_t second = first + 1; second < input.size(); ++second) {
				if (BoundaryEndpointsEqual(input[first], input[second])) {
					++result.duplicateEdgeCount;
				}
			}
		}
		if (result.duplicateEdgeCount != 0) return result;

		std::vector<bool> consumed(input.size(), false);
		while (true) {
			std::size_t seed = input.size();
			for (std::size_t index = 0; index < input.size(); ++index) {
				if (!consumed[index]) { seed = index; break; }
			}
			if (seed == input.size()) break;
			++result.loopCount;
			const DirectX::XMFLOAT3 loopStart = DirectedBoundaryEndpoint(input[seed], true);
			std::size_t currentIndex = seed;
			while (true) {
				if (consumed[currentIndex]) {
					result.closed = false;
					return result;
				}
				consumed[currentIndex] = true;
				result.edges.push_back(input[currentIndex]);
				const DirectX::XMFLOAT3 currentEnd = DirectedBoundaryEndpoint(input[currentIndex], false);
				if (NearlyEqual(currentEnd.x, loopStart.x) &&
					NearlyEqual(currentEnd.y, loopStart.y) &&
					NearlyEqual(currentEnd.z, loopStart.z)) {
					break;
				}
				std::size_t nextIndex = input.size();
			for (std::size_t candidate = 0; candidate < input.size(); ++candidate) {
				if (consumed[candidate]) continue;
				const DirectX::XMFLOAT3 candidateStart = DirectedBoundaryEndpoint(input[candidate], true);
				if (!NearlyEqual(currentEnd.x, candidateStart.x) ||
					!NearlyEqual(currentEnd.y, candidateStart.y) ||
					!NearlyEqual(currentEnd.z, candidateStart.z)) continue;
				if (nextIndex != input.size()) {
					// A vertex with two outgoing choices is not a deterministic
					// boundary ring; do not guess which wall is the entrance.
					result.closed = false;
					return result;
				}
				nextIndex = candidate;
			}
			if (nextIndex == input.size()) {
				result.closed = false;
				return result;
			}
			currentIndex = nextIndex;
			}
		}
		result.closed = result.loopCount == 1 && result.edges.size() == input.size();
		return result;
	}

	bool BoundaryEdgeMatchesPortal(const BoundaryEdge& edge, const SourceBoundaryPortal& portal) {
		if (edge.supportPartId != portal.supportPartId) return false;
		if (portal.edge == "positive_x") return edge.vertical && edge.insideX < 0.0f;
		if (portal.edge == "negative_x") return edge.vertical && edge.insideX > 0.0f;
		if (portal.edge == "positive_z") return !edge.vertical && edge.insideZ < 0.0f;
		if (portal.edge == "negative_z") return !edge.vertical && edge.insideZ > 0.0f;
		return false;
	}

	BoundaryEdge SliceBoundaryEdge(
		const BoundaryEdge& source,
		const float start,
		const float end) {
		BoundaryEdge slice = source;
		slice.start = start;
		slice.end = end;
		return slice;
	}

	bool AppendBoundedBoundaryInterval(const BoundaryEdge& source,
		const float maximumLength, const std::size_t maximumCount,
		std::vector<BoundaryEdge>& output) {
		const double length = static_cast<double>(source.end) - source.start;
		if (!std::isfinite(length) || length <= 0.0 ||
			!std::isfinite(maximumLength) || maximumLength <= 0.0f) return false;
		// Preserve the exact source floats for every already-bounded interval.
		if (length <= maximumLength) {
			if (output.size() >= maximumCount) return false;
			output.push_back(source);
			return true;
		}
		const double countValue = std::ceil(length / maximumLength);
		if (!std::isfinite(countValue) || countValue > maximumCount ||
			countValue > maximumCount - output.size()) return false;
		const bool reverse = source.vertical ? source.insideX > 0.0f : source.insideZ < 0.0f;
		const std::size_t available = maximumCount - output.size();
		// Equal thirds can round one represented child just beyond the exact
		// cap after a valid world translation. Test each complete candidate
		// before appending, then use the smallest representable bounded count.
		for (std::size_t count = static_cast<std::size_t>(countValue); count <= available; ++count) {
			std::vector<BoundaryEdge> candidate;
			candidate.reserve(count);
			bool representable = true;
			float previousPhysicalEnd = source.start;
			for (std::size_t index = 0; index < count; ++index) {
				const float start = index == 0 ? source.start : static_cast<float>(source.start + length * index / count);
				const float end = index + 1 == count ? source.end : static_cast<float>(source.start + length * (index + 1) / count);
				const float size = end - start, center = (start + end) * 0.5f;
				const float physicalStart = center - size * 0.5f, physicalEnd = center + size * 0.5f;
				if (!std::isfinite(start) || !std::isfinite(end) || size < 0.05f || size > maximumLength ||
					std::fabs(physicalStart - start) > kEpsilon || std::fabs(physicalEnd - end) > kEpsilon ||
					std::fabs(physicalStart - previousPhysicalEnd) > kEpsilon) { representable = false; break; }
				previousPhysicalEnd = physicalEnd;
				candidate.push_back(SliceBoundaryEdge(source, start, end));
			}
			if (!representable) continue;
			if (reverse) std::reverse(candidate.begin(), candidate.end());
			output.insert(output.end(), candidate.begin(), candidate.end());
			return true;
		}
		return false;
	}

	std::vector<BoundaryEdge> DeriveWalkableUnionBoundary(
		const std::vector<const AiConstructionResolvedPart*>& supports,
		std::uint32_t& outInteriorHoleCount) {
		outInteriorHoleCount = 0;
		std::vector<float> xs;
		std::vector<float> zs;
		for (const AiConstructionResolvedPart* part : supports) {
			xs.push_back(part->position.x - part->size.x * 0.5f);
			xs.push_back(part->position.x + part->size.x * 0.5f);
			zs.push_back(part->position.z - part->size.z * 0.5f);
			zs.push_back(part->position.z + part->size.z * 0.5f);
		}
		SortUniqueCoordinates(xs);
		SortUniqueCoordinates(zs);
		if (xs.size() < 2 || zs.size() < 2) return {};

		const std::size_t xCells = xs.size() - 1;
		const std::size_t zCells = zs.size() - 1;
		std::vector<int> owners(xCells * zCells, -1);
		auto ownerAt = [&](const std::size_t x, const std::size_t z) -> int& {
			return owners[z * xCells + x];
		};
		for (std::size_t z = 0; z < zCells; ++z) {
			for (std::size_t x = 0; x < xCells; ++x) {
				const float centerX = (xs[x] + xs[x + 1]) * 0.5f;
				const float centerZ = (zs[z] + zs[z + 1]) * 0.5f;
				for (std::size_t index = 0; index < supports.size(); ++index) {
					const AiConstructionResolvedPart& part = *supports[index];
					if (centerX >= part.position.x - part.size.x * 0.5f - kEpsilon &&
						centerX <= part.position.x + part.size.x * 0.5f + kEpsilon &&
						centerZ >= part.position.z - part.size.z * 0.5f - kEpsilon &&
						centerZ <= part.position.z + part.size.z * 0.5f + kEpsilon) {
						ownerAt(x, z) = static_cast<int>(index);
						break;
					}
				}
			}
		}
		std::vector<bool> exteriorEmpty(xCells * zCells, false);
		std::queue<std::pair<std::size_t, std::size_t>> frontier;
		auto enqueueExterior = [&](const std::size_t x, const std::size_t z) {
			const std::size_t index = z * xCells + x;
			if (owners[index] < 0 && !exteriorEmpty[index]) {
				exteriorEmpty[index] = true;
				frontier.push({ x, z });
			}
		};
		for (std::size_t x = 0; x < xCells; ++x) {
			enqueueExterior(x, 0);
			enqueueExterior(x, zCells - 1);
		}
		for (std::size_t z = 0; z < zCells; ++z) {
			enqueueExterior(0, z);
			enqueueExterior(xCells - 1, z);
		}
		while (!frontier.empty()) {
			const auto current = frontier.front();
			frontier.pop();
			if (current.first > 0) enqueueExterior(current.first - 1, current.second);
			if (current.first + 1 < xCells) enqueueExterior(current.first + 1, current.second);
			if (current.second > 0) enqueueExterior(current.first, current.second - 1);
			if (current.second + 1 < zCells) enqueueExterior(current.first, current.second + 1);
		}
		std::vector<bool> countedHole(xCells * zCells, false);
		for (std::size_t z = 0; z < zCells; ++z) {
			for (std::size_t x = 0; x < xCells; ++x) {
				const std::size_t index = z * xCells + x;
				if (owners[index] >= 0 || exteriorEmpty[index] || countedHole[index]) continue;
				++outInteriorHoleCount;
				countedHole[index] = true;
				frontier.push({ x, z });
				while (!frontier.empty()) {
					const auto current = frontier.front();
					frontier.pop();
					auto enqueueHole = [&](const std::size_t nx, const std::size_t nz) {
						const std::size_t ni = nz * xCells + nx;
						if (owners[ni] < 0 && !exteriorEmpty[ni] && !countedHole[ni]) {
							countedHole[ni] = true;
							frontier.push({ nx, nz });
						}
					};
					if (current.first > 0) enqueueHole(current.first - 1, current.second);
					if (current.first + 1 < xCells) enqueueHole(current.first + 1, current.second);
					if (current.second > 0) enqueueHole(current.first, current.second - 1);
					if (current.second + 1 < zCells) enqueueHole(current.first, current.second + 1);
				}
			}
		}

		std::vector<BoundaryEdge> atomic;
		for (std::size_t z = 0; z < zCells; ++z) {
			for (std::size_t x = 0; x < xCells; ++x) {
				const int owner = ownerAt(x, z);
				if (owner < 0) continue;
				const AiConstructionResolvedPart& support = *supports[static_cast<std::size_t>(owner)];
				const float floorTop = support.position.y + support.size.y * 0.5f;
				if (x == 0 || ownerAt(x - 1, z) < 0) atomic.push_back({ true, xs[x], zs[z], zs[z + 1], 1.0f, 0.0f, floorTop, support.partId });
				if (x + 1 == xCells || ownerAt(x + 1, z) < 0) atomic.push_back({ true, xs[x + 1], zs[z], zs[z + 1], -1.0f, 0.0f, floorTop, support.partId });
				if (z == 0 || ownerAt(x, z - 1) < 0) atomic.push_back({ false, zs[z], xs[x], xs[x + 1], 0.0f, 1.0f, floorTop, support.partId });
				if (z + 1 == zCells || ownerAt(x, z + 1) < 0) atomic.push_back({ false, zs[z + 1], xs[x], xs[x + 1], 0.0f, -1.0f, floorTop, support.partId });
			}
		}
		std::sort(atomic.begin(), atomic.end(), [](const BoundaryEdge& a, const BoundaryEdge& b) {
			if (a.vertical != b.vertical) return a.vertical < b.vertical;
			if (!NearlyEqual(a.fixed, b.fixed)) return a.fixed < b.fixed;
			if (!NearlyEqual(a.insideX, b.insideX)) return a.insideX < b.insideX;
			if (!NearlyEqual(a.insideZ, b.insideZ)) return a.insideZ < b.insideZ;
			return a.start < b.start;
		});
		std::vector<BoundaryEdge> merged;
		for (const BoundaryEdge& edge : atomic) {
			if (!merged.empty() && EdgeMergeCompatible(merged.back(), edge)) merged.back().end = edge.end;
			else merged.push_back(edge);
		}
		return merged;
	}

	AiConstructionTopologyConnectionResult BuildTopologyConnectionProbe(
		const AiConstructionResolvedPart& from,
		const AiConstructionResolvedPart& to) {
		AiConstructionTopologyConnectionResult probe;
		probe.fromPartId = from.partId;
		probe.toPartId = to.partId;
		const float fromMinX = from.position.x - from.size.x * 0.5f;
		const float fromMaxX = from.position.x + from.size.x * 0.5f;
		const float fromMinZ = from.position.z - from.size.z * 0.5f;
		const float fromMaxZ = from.position.z + from.size.z * 0.5f;
		const float toMinX = to.position.x - to.size.x * 0.5f;
		const float toMaxX = to.position.x + to.size.x * 0.5f;
		const float toMinZ = to.position.z - to.size.z * 0.5f;
		const float toMaxZ = to.position.z + to.size.z * 0.5f;
		const float xGap = IntervalGap(fromMinX, fromMaxX, toMinX, toMaxX);
		const float zGap = IntervalGap(fromMinZ, fromMaxZ, toMinZ, toMaxZ);
		const float xOverlapMin = std::max(fromMinX, toMinX);
		const float xOverlapMax = std::min(fromMaxX, toMaxX);
		const float zOverlapMin = std::max(fromMinZ, toMinZ);
		const float zOverlapMax = std::min(fromMaxZ, toMaxZ);
		const float xOverlap = std::max(0.0f, xOverlapMax - xOverlapMin);
		const float zOverlap = std::max(0.0f, zOverlapMax - zOverlapMin);
		const float probeY = std::max(
			from.position.y + from.size.y * 0.5f,
			to.position.y + to.size.y * 0.5f) + 0.5f;
		const float inset = 0.10f;
		if ((xGap > zGap + kEpsilon || xOverlap <= zOverlap) && zOverlapMax >= zOverlapMin) {
			const bool towardPositive = to.position.x >= from.position.x;
			const float fromEdge = towardPositive ? fromMaxX : fromMinX;
			const float toEdge = towardPositive ? toMinX : toMaxX;
			const float seamX = (fromEdge + toEdge) * 0.5f;
			const float z = (zOverlapMin + zOverlapMax) * 0.5f;
			probe.seamProbe = { seamX, probeY, z };
			probe.fromProbe = { fromEdge + (towardPositive ? -inset : inset), probeY, z };
			probe.toProbe = { toEdge + (towardPositive ? inset : -inset), probeY, z };
		}
		else {
			const bool towardPositive = to.position.z >= from.position.z;
			const float fromEdge = towardPositive ? fromMaxZ : fromMinZ;
			const float toEdge = towardPositive ? toMinZ : toMaxZ;
			const float seamZ = (fromEdge + toEdge) * 0.5f;
			const float x = (xOverlapMin + xOverlapMax) * 0.5f;
			probe.seamProbe = { x, probeY, seamZ };
			probe.fromProbe = { x, probeY, fromEdge + (towardPositive ? -inset : inset) };
			probe.toProbe = { x, probeY, toEdge + (towardPositive ? inset : -inset) };
		}
	return probe;
	}
#include "AiModelingToolkit.inl"
	AiConstructionPlanCompileResult CompileConstructionRoot(const JsonValue& root,
		const AiConstructionPlanCompileOptions& options,
		const AiConstructionPlanCompileResult* nativeBase = nullptr,
		const AiConstructionNativeFinishSources* nativeFinishSources = nullptr,
		std::size_t maximumResolvedParts = kMaximumParts);
#include "AiModelAssetInstances.inl"
#include "AiBuildingAssembly.inl"

// One complete asset group and a central circulation cross. This bounded
// policy deliberately reuses the asset compiler, bounds and placement solver.
// It is not a room packer and cannot certify multi-person gameplay capacity.
bool ResolveSpaceUsageBudget(const JsonValue& root, const JsonValue& spec,
	SourcePart& floor, AiConstructionPlanCompileResult& result,
	const AiConstructionPlanCompileOptions& options, std::string& error) {
	auto fail=[&](const std::string& message){error=floor.partId+": "+message;return false;};
	AiConstructionSpaceUsageBudget budget; float places=0,lanes=0;
	if(result.planKind!="level_blockout" || floor.traversalRole!="support" || floor.collisionPolicy!="solid" ||
		!RotationIsZero(floor.rotation) || floor.size.x!=0 || floor.size.z!=0 ||
		!ModelKeys(spec,{"assetInstanceId","standingPlaces","circulationLanes"}) ||
		!GetString(spec,"assetInstanceId",budget.instanceId) || !GetNumber(spec,"standingPlaces",places) ||
		!GetNumber(spec,"circulationLanes",lanes) || places<1 || places>8 || places!=std::floor(places) ||
		lanes<1 || lanes>2 || lanes!=std::floor(lanes))
		return fail("axis-aligned solid support, size [0,thickness,0], one asset, 1..8 standingPlaces and 1..2 circulationLanes required; no dimension override");
	if(!std::isfinite(options.calibratedCapsuleRadius) || !std::isfinite(options.calibratedSkinWidth) ||
		!std::isfinite(options.calibratedCameraRadius) || options.calibratedCapsuleRadius<=0 ||
		options.calibratedSkinWidth<=0 || options.calibratedCameraRadius<0 || options.calibratedCameraRadius>4)
		return fail("invalid project calibration");
	const auto* instances=root.Find("assetInstances");const auto* definitions=root.Find("modelAssets");
	if(!instances || instances->type!=JsonValue::Type::Array || instances->array.size()>32 ||
		!definitions || definitions->type!=JsonValue::Type::Array || definitions->array.size()>16)
		return fail("bounded assetInstances and modelAssets required");
	const JsonValue* selected=nullptr; unsigned onFloor=0,identityCount=0;
	for(const auto& instance:instances->array){std::string id,support;
		if(!GetString(instance,"instanceId",id) || !GetString(instance,"supportPartId",support))return fail("malformed asset instance");
		if(support==floor.partId)++onFloor;
		if(id==budget.instanceId){selected=&instance;++identityCount;}
	}
	std::string support,id,version,placement;float scale=1;
	if(!selected || identityCount!=1 || onFloor!=1 || !GetString(*selected,"supportPartId",support) || support!=floor.partId ||
		!GetString(*selected,"assetId",id) || !GetString(*selected,"version",version) ||
		!GetString(*selected,"placement",placement) || placement!="automatic_room" ||
		!GetNumber(*selected,"uniformScale",scale,false) || !std::isfinite(scale) || scale<.05f || scale>20)
		return fail("exactly one automatic_room asset instance on this support required");
	const JsonValue* definition=nullptr;unsigned matches=0;
	for(const auto& item:definitions->array){std::string assetId;if(!GetString(item,"assetId",assetId))return fail("malformed asset definition");
		if(assetId==id){definition=&item;++matches;}}
	std::string actualVersion,kind;
	if(!definition || matches!=1 || !GetString(*definition,"version",actualVersion) || version!=actualVersion)
		return fail("asset version unresolved");
	const auto* modelPlan=definition->Find("plan");
	if(!modelPlan || !GetString(*modelPlan,"planKind",kind) || kind!="compound_model" ||
		modelPlan->Find("modelAssets") || modelPlan->Find("assetInstances"))return fail("non-nested compound model required");
	auto model=CompileConstructionRoot(*modelPlan,options);
	if(!model.valid)return fail("asset compile failed: "+model.errorCode);
	ModelBounds bounds;for(const auto& part:model.parts)ModelPartBounds(bounds,part,{},DirectX::XMMatrixIdentity());
	budget.assetFootprint=ModelScale(ModelSub(bounds.max,bounds.min),scale);
	budget.supportPartId=floor.partId;budget.standingPlaces=unsigned(places);budget.circulationLanes=unsigned(lanes);
	budget.standingDiameter=2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth);
	budget.circulationWidth=std::max(1.0f,lanes*budget.standingDiameter+2*options.calibratedCameraRadius);
	budget.perimeterMargin=options.calibratedCapsuleRadius+options.calibratedSkinWidth+.01f;
	// Reserve a standing strip along the asset's canonical X axis. Actual use
	// still comes from useCorridors; reservation is not a seating/actor claim.
	const float width=std::max(budget.assetFootprint.x,places*budget.standingDiameter);
	auto roundUp=[](float value){return std::ceil(value/.25f)*.25f;};
	floor.size.x=roundUp(2*(width+budget.perimeterMargin)+budget.circulationWidth);
	floor.size.z=roundUp(2*(budget.assetFootprint.z+budget.perimeterMargin)+budget.circulationWidth);
	if(!PositiveSize(floor.size))return fail("derived room exceeds bounded dimensions");
	budget.derivedFloorSize=floor.size;result.spaceUsageBudgets.push_back(budget);return true;
}

AiConstructionPlanCompileResult CompileConstructionRoot(
	const JsonValue& root,
	const AiConstructionPlanCompileOptions& options,
	const AiConstructionPlanCompileResult* nativeBase,
	const AiConstructionNativeFinishSources* nativeFinishSources,
	std::size_t maximumResolvedParts) {

	AiConstructionPlanCompileResult result;
	if (!GetString(root, "planId", result.planId) ||
		!GetString(root, "planKind", result.planKind) ||
		!GetString(root, "themeId", result.themeId) ||
		!GetString(root, "boundaryMode", result.boundaryMode, false) ||
		!GetFloat3(root, "origin", result.origin)) {
		return Reject("construction_plan_header_invalid", "planId, planKind, themeId and origin float3 are required.");
	}
	if (result.planKind != "level_blockout" && result.planKind != "compound_model") {
		return Reject("construction_plan_kind_unsupported", "planKind must be level_blockout or compound_model.");
	}
	if ((root.Find("modelOperations") || root.Find("modelTransform") || root.Find("modelChecks")) &&
		(result.planKind != "compound_model" || root.Find("spatialContracts") || root.Find("topologyContracts") || root.Find("boundaryPrograms"))) {
		return Reject("model_toolkit_scope_invalid", "Model toolkit is compound-only and cannot replace map topology contracts.");
	}
	if (!InRange(result.origin, kMaximumCoordinate)) {
		return Reject("construction_plan_origin_out_of_range", "origin exceeds the bounded world-coordinate range.");
	}
	if (!result.boundaryMode.empty() && result.boundaryMode != "open" && result.boundaryMode != "closed") {
		return Reject("construction_plan_boundary_mode_invalid", "boundaryMode must be open or closed when present.");
	}
	if (options.calibratedCapsuleRadius <= 0.0f || options.calibratedCapsuleRadius > 4.0f ||
		options.calibratedCapsuleHeight <= options.calibratedCapsuleRadius * 2.0f || options.calibratedCapsuleHeight > 8.0f ||
		options.calibratedStepHeight < 0.0f || options.calibratedStepHeight > 4.0f ||
		options.calibratedSkinWidth < 0.0f || options.calibratedSkinWidth > 0.5f ||
		options.calibratedMaximumWalkableGap < 0.0f || options.calibratedMaximumWalkableGap > 1.0f) {
		return Reject("construction_topology_calibration_invalid", "Topology preflight requires bounded project player calibration values.");
	}

	const JsonValue* partsJson = root.Find("parts");
	if (!partsJson || partsJson->type != JsonValue::Type::Array || (!nativeBase && partsJson->array.empty()) || partsJson->array.size() > maximumResolvedParts) {
		return Reject("construction_plan_parts_invalid", "parts must contain 1..128 bounded primitive definitions.");
	}

	std::vector<SourcePart> sourceParts;
	std::set<std::string> ids;
	if (nativeBase) {
		if (!nativeBase->valid || !nativeFinishSources || nativeBase->parts.empty() ||
			nativeBase->parts.size() + partsJson->array.size() > maximumResolvedParts)
			return Reject("composed_structure_part_budget_exceeded", "Native structure and additions share the unchanged 128-part total budget.");
		result.parts = nativeBase->parts;
		result.verticalStructureEvidenceJson = nativeBase->verticalStructureEvidenceJson;
		result.partitionedWorldEvidenceJson = nativeBase->partitionedWorldEvidenceJson;
		result.worldTopologyContract = nativeBase->worldTopologyContract;
		result.verticalStructureBindings = nativeBase->verticalStructureBindings;
		result.relationValidationCount = nativeBase->relationValidationCount;
		for (const auto& part : result.parts) ids.insert(part.partId);
	}
	for (const JsonValue& partJson : partsJson->array) {
		if (partJson.type != JsonValue::Type::Object) {
			return Reject("construction_plan_part_invalid", "Every part must be a JSON object.");
		}
		SourcePart part;
		if (!GetString(partJson, "partId", part.partId) ||
			!GetString(partJson, "relation", part.relation) ||
			!GetString(partJson, "semanticRole", part.semanticRole) ||
			!GetString(partJson, "colorRole", part.colorRole) ||
			!GetFloat3(partJson, "size", part.size) ||
			!GetString(partJson, "anchorPartId", part.anchorPartId, false) ||
			!GetString(partJson, "primitiveKind", part.primitiveKind, false) ||
			!GetString(partJson, "collisionPolicy", part.collisionPolicy, false) ||
			!GetString(partJson, "traversalRole", part.traversalRole, false) ||
			!GetFloat3(partJson, "offset", part.offset, false) ||
			!GetFloat3(partJson, "rotationEulerRadians", part.rotation, false) ||
			!GetNumber(partJson, "gap", part.gap, false)) {
			return Reject("construction_plan_part_fields_invalid", "A part contains a missing or malformed field.");
		}
		if (!ids.insert(part.partId).second) {
			return Reject("construction_plan_part_id_duplicate", "partId values must be unique.");
		}
		if (const auto* finish = partJson.Find("architecturalFinish")) {
			if (finish->type != JsonValue::Type::Object || finish->object.size() != 2 ||
				!GetString(*finish, "surface", part.architecturalFinish.surface) ||
				!GetString(*finish, "sourcePartId", part.architecturalFinish.sourcePartId) ||
				(part.architecturalFinish.surface != "wall" && part.architecturalFinish.surface != "floor" && part.architecturalFinish.surface != "ceiling") ||
				part.architecturalFinish.sourcePartId.empty() || part.architecturalFinish.sourcePartId == part.partId ||
				part.semanticRole != "architectural_finish" || part.primitiveKind != "static_mesh" ||
				part.collisionPolicy != "visual_only" || part.traversalRole != "none" || part.relation != "offset_from")
				return Reject("construction_finish_binding_invalid", "Part '" + part.partId + "': explicit finishes require a wall/floor/ceiling source binding on a visual-only anchored static mesh.");
		}
		bool knownColor = false;
		ResolveColor(part.colorRole, &knownColor);
		if (result.planKind == "compound_model" && !knownColor) {
			return Reject("model_color_role_unknown", "Unknown model colorRole '" + part.colorRole +
				"' on part '" + part.partId + "'. Use the published model palette; no silent gray fallback.");
		}
		if (IsModelRelation(part.relation)) {
			if (result.planKind != "compound_model" || part.traversalRole == "support" ||
				!GetString(partJson, "modelFace", part.modelFace, false) ||
				!GetString(partJson, "targetPartId", part.targetPartId, false) ||
				!GetFloat3(partJson, "targetOffset", part.targetOffset, false) || !InRange(part.targetOffset, kMaximumOffset))
				return Reject("model_relation_fields_invalid", "Model relations require compound_model, bounded local fields, and no walkable support claim.");
			if ((part.relation != "model_surface_attach" && partJson.Find("modelFace")) ||
				(part.relation != "model_fit_between" && (partJson.Find("targetPartId") || partJson.Find("targetOffset"))))
				return Reject("model_relation_fields_invalid", "Model face/endpoint fields must match the selected relation.");
		} else if (partJson.Find("modelFace") || partJson.Find("targetPartId") || partJson.Find("targetOffset")) {
			return Reject("model_relation_required", "Local model fields require a matching model relation.");
		}
		if (part.primitiveKind == "static_mesh") {
			if(!options.allowStaticMeshInstances) return Reject("construction_mesh_binding_required", "Adapter must opt in to session.editor.draft 1.5 static mesh binding.");
			const auto* mesh = partJson.Find("mesh");
			std::string schema;
			if (!mesh || mesh->object.size() != 6 || !GetString(*mesh,"schema",schema) || schema != "static_mesh.v1" ||
				!GetString(*mesh,"assetId",part.mesh.assetId) || !GetString(*mesh,"path",part.mesh.path) ||
				!GetString(*mesh,"sha256",part.mesh.sha256) || !GetFloat3(*mesh,"boundsMin",part.mesh.boundsMin) ||
				!GetFloat3(*mesh,"boundsMax",part.mesh.boundsMax))
				return Reject("construction_mesh_reference_invalid", "static_mesh requires hash-pinned static_mesh.v1 metadata.");
			const auto& path=part.mesh.path;
			if (path.size()<5 || path.substr(path.size()-4)!=".glb" || path.front()=='/' ||
				path.find("..")!=std::string::npos || path.find(':')!=std::string::npos || path.find('\\')!=std::string::npos ||
				part.mesh.sha256.size()!=64 || !std::all_of(part.mesh.sha256.begin(),part.mesh.sha256.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))
				return Reject("construction_mesh_identity_invalid", "Local relative GLB path and lowercase SHA-256 required.");
			const auto& lo=part.mesh.boundsMin; const auto& hi=part.mesh.boundsMax;
			if (!PositiveSize(part.size) || !InRange(lo,kMaximumPartSize) || !InRange(hi,kMaximumPartSize) ||
				std::fabs(hi.x-lo.x-part.size.x)>kEpsilon || std::fabs(hi.y-lo.y-part.size.y)>kEpsilon || std::fabs(hi.z-lo.z-part.size.z)>kEpsilon ||
				!((part.collisionPolicy=="solid" && part.traversalRole=="obstacle") ||
				  (part.collisionPolicy=="visual_only" && part.traversalRole=="none")) || part.relation=="seed")
				return Reject("construction_mesh_proxy_invalid", "Unscaled meshes require solid/obstacle or visual_only/none, actual bounds, and an earlier anchor; meshes cannot grant walkable support.");
		} else if (part.primitiveKind != "cube" || partJson.Find("mesh")) {
			return Reject("construction_plan_primitive_unsupported", "Only cube and explicit static_mesh.v1 are supported; mesh metadata on cube cannot be ignored.");
		}
		if (part.collisionPolicy != "solid" && part.collisionPolicy != "visual_only") {
			return Reject("construction_plan_collision_policy_invalid", "collisionPolicy must be solid or visual_only.");
		}
		if (!part.traversalRole.empty() && part.traversalRole != "support" &&
			part.traversalRole != "obstacle" && part.traversalRole != "none") {
			return Reject("construction_traversal_role_invalid", "traversalRole must be support, obstacle or none.");
		}
		if (result.planKind == "level_blockout" && result.boundaryMode == "closed" &&
			(part.relation == "synthesize_closed_boundary_from_walkable_union" ||
				partJson.Find("worldStart") != nullptr || partJson.Find("worldEnd") != nullptr ||
				partJson.Find("finalWorldStart") != nullptr || partJson.Find("finalWorldEnd") != nullptr)) {
			return Reject("construction_boundary_caller_authored_wall_forbidden", "Closed level boundary walls must be derived from the walkable union; callers may not submit final wall geometry.");
		}
		if(const auto* budget=partJson.Find("usageBudget")) {
			std::string reason;
			if(!ResolveSpaceUsageBudget(root,*budget,part,result,options,reason))
				return Reject("space_usage_budget_invalid",reason);
		}
		if (!PositiveSize(part.size) || !InRange(part.offset, kMaximumOffset) || !InRange(part.rotation, 6.283186f) || part.gap < 0.0f || part.gap > 8.0f) {
			return Reject("construction_plan_part_bounds_invalid", "Part size, offset, rotation or gap exceeds bounded limits.");
		}
		const bool linearPattern = part.relation == "model_linear_array";
		const bool radialPattern = part.relation == "model_radial_array";
		if (linearPattern || radialPattern) {
			// Public model operators own repetition. Callers provide a local
			// pattern center and dimensions, never per-copy world transforms.
			if (result.planKind != "compound_model" || part.anchorPartId.empty() ||
				!RotationIsZero(part.rotation)) {
				return Reject("construction_model_pattern_scope_invalid", "Model arrays require compound_model, an earlier axis-aligned anchor and no caller rotation.");
			}
			float countValue = 0.0f;
			if (!GetNumber(partJson, "patternCount", countValue) ||
				countValue != std::floor(countValue) || countValue < (linearPattern ? 2.0f : 3.0f) || countValue > 64.0f) {
				return Reject("construction_model_pattern_count_invalid", "Linear/radial arrays require 2/3..64 integral copies.");
			}
			const auto count = static_cast<std::size_t>(countValue);
			if (sourceParts.size() + count > maximumResolvedParts) {
				return Reject("construction_model_pattern_budget_exceeded", "Expanded model exceeds the shared resolved-part budget.");
			}
			std::string axis;
			float radius = 0.0f, phase = 0.0f;
			if (linearPattern) {
				if (!GetString(partJson, "patternAxis", axis) || (axis != "x" && axis != "y" && axis != "z") ||
					partJson.Find("patternRadius") || partJson.Find("patternPhaseRadians")) {
					return Reject("construction_model_pattern_axis_invalid", "Linear arrays require x/y/z and cannot contain radial fields.");
				}
			} else {
				if (!GetNumber(partJson, "patternRadius", radius) || !GetNumber(partJson, "patternPhaseRadians", phase, false) ||
					radius <= part.size.z * 0.5f || radius > 64.0f || std::abs(phase) > 6.283186f ||
					part.collisionPolicy != "visual_only" || part.gap != 0.0f || partJson.Find("patternAxis")) {
					return Reject("construction_model_pattern_radius_invalid", "Radial arrays are Y-up visual-only models; radius must exceed half depth and be <=64m. No linear gap/axis.");
				}
			}
			for (std::size_t i = 0; i < count; ++i) {
				SourcePart instance = part;
				instance.partId = part.partId + "." + std::to_string(i);
				if (instance.partId.size() > kMaximumStringLength || !ids.insert(instance.partId).second) {
					return Reject("construction_model_pattern_id_conflict", "Generated model part identity is too long or already declared.");
				}
				if (linearPattern) {
					const float dimension = axis == "x" ? part.size.x : (axis == "y" ? part.size.y : part.size.z);
					const float shift = (static_cast<float>(i) - (countValue - 1.0f) * 0.5f) * (dimension + part.gap);
					if (axis == "x") instance.offset.x += shift;
					else if (axis == "y") instance.offset.y += shift;
					else instance.offset.z += shift;
				} else {
					const float angle = phase + 6.28318530718f * static_cast<float>(i) / countValue;
					instance.offset.x += radius * std::sin(angle);
					instance.offset.z += radius * std::cos(angle);
					instance.rotation.y = std::remainder(angle, 6.28318530718f);
				}
				if (!InRange(instance.offset, kMaximumOffset)) {
					return Reject("construction_model_pattern_extent_invalid", "Expanded model offsets exceed the construction envelope.");
				}
				sourceParts.push_back(std::move(instance));
			}
		} else {
			if (partJson.Find("patternCount") || partJson.Find("patternAxis") ||
				partJson.Find("patternRadius") || partJson.Find("patternPhaseRadians")) {
				return Reject("construction_model_pattern_relation_required", "Pattern parameters require an explicit model array relation.");
			}
			sourceParts.push_back(std::move(part));
		}
		if (sourceParts.size() > maximumResolvedParts) {
			return Reject("construction_model_pattern_budget_exceeded", "Expanded model exceeds the shared resolved-part budget.");
		}
	}

	std::vector<SourceSpatialContract> sourceSpatialContracts;
	const JsonValue* spatialContractsJson = root.Find("spatialContracts");
	if (spatialContractsJson) {
		if (spatialContractsJson->type != JsonValue::Type::Array ||
			spatialContractsJson->array.empty() ||
			spatialContractsJson->array.size() > kMaximumParts) {
			return Reject("construction_spatial_contracts_invalid", "spatialContracts must contain 1..128 declared relations when present.");
		}
		std::set<std::string> contractIds;
		for (const JsonValue& contractJson : spatialContractsJson->array) {
			if (contractJson.type != JsonValue::Type::Object) {
				return Reject("construction_spatial_contract_invalid", "Every spatial contract must be a JSON object.");
			}
			SourceSpatialContract contract;
			if (!GetString(contractJson, "contractId", contract.contractId) ||
				!GetString(contractJson, "relation", contract.relation) ||
				!GetString(contractJson, "fromPartId", contract.fromPartId) ||
				!GetString(contractJson, "toPartId", contract.toPartId) ||
				!GetNumber(contractJson, "maxGap", contract.maximumGap, false) ||
				!GetNumber(contractJson, "maxHeightDelta", contract.maximumHeightDelta, false) ||
				!GetNumber(contractJson, "minLateralOverlap", contract.minimumLateralOverlap, false)) {
				return Reject("construction_spatial_contract_fields_invalid", "A spatial contract contains a missing or malformed field.");
			}
			if (!contractIds.insert(contract.contractId).second) {
				return Reject("construction_spatial_contract_id_duplicate", "spatial contract ids must be unique.");
			}
			if (contract.relation != "walkable_connected") {
				return Reject("construction_spatial_contract_relation_unsupported", "Construction Plan V1 currently verifies walkable_connected contracts.");
			}
			if (contract.fromPartId == contract.toPartId ||
				contract.maximumGap < 0.0f || contract.maximumGap > 8.0f ||
				contract.maximumHeightDelta < 0.0f || contract.maximumHeightDelta > 4.0f ||
				contract.minimumLateralOverlap < 0.05f || contract.minimumLateralOverlap > kMaximumPartSize) {
				return Reject("construction_spatial_contract_bounds_invalid", "A spatial contract uses invalid endpoints or tolerances.");
			}
			sourceSpatialContracts.push_back(std::move(contract));
		}
	}

	std::vector<SourceTopologyContract> sourceTopologyContracts;
	const JsonValue* topologyContractsJson = root.Find("topologyContracts");
	if (topologyContractsJson) {
		if (topologyContractsJson->type != JsonValue::Type::Array || topologyContractsJson->array.empty() ||
			topologyContractsJson->array.size() > kMaximumParts) {
			return Reject("construction_topology_contracts_invalid", "topologyContracts must contain 1..128 contracts when present.");
		}
		std::set<std::string> topologyIds;
		for (const JsonValue& contractJson : topologyContractsJson->array) {
			if (contractJson.type != JsonValue::Type::Object) {
				return Reject("construction_topology_contract_invalid", "Every topology contract must be a JSON object.");
			}
			SourceTopologyContract contract;
			if (!GetString(contractJson, "contractId", contract.contractId) ||
				!GetString(contractJson, "relation", contract.relation) ||
				!GetStringArray(contractJson, "partIds", contract.partIds) ||
				!GetNumber(contractJson, "maxGap", contract.maximumGap, false) ||
				!GetNumber(contractJson, "maxHeightDelta", contract.maximumHeightDelta, false) ||
				!GetNumber(contractJson, "minLateralOverlap", contract.minimumLateralOverlap, false)) {
				return Reject("construction_topology_contract_fields_invalid", "A topology contract contains a missing or malformed field.");
			}
			if (!topologyIds.insert(contract.contractId).second) {
				return Reject("construction_topology_contract_id_duplicate", "topology contract ids must be unique.");
			}
			if (contract.relation != "walkable_surface_set_connected") {
				return Reject("construction_topology_contract_relation_unsupported", "Construction Plan topology currently verifies walkable_surface_set_connected.");
			}
			if (contract.partIds.empty() || contract.maximumGap < 0.0f || contract.maximumGap > 8.0f ||
				contract.maximumHeightDelta < 0.0f || contract.maximumHeightDelta > 4.0f ||
				contract.minimumLateralOverlap < 0.05f || contract.minimumLateralOverlap > kMaximumPartSize) {
				return Reject("construction_topology_contract_bounds_invalid", "A topology contract uses invalid parts or tolerances.");
			}
			sourceTopologyContracts.push_back(std::move(contract));
		}
	}

	std::vector<SourceBoundaryProgram> sourceBoundaryPrograms;
	const JsonValue* boundaryProgramsJson = root.Find("boundaryPrograms");
	if (boundaryProgramsJson) {
		if (boundaryProgramsJson->type != JsonValue::Type::Array || boundaryProgramsJson->array.empty() ||
			boundaryProgramsJson->array.size() > 8) {
			return Reject("construction_boundary_programs_invalid", "boundaryPrograms must contain 1..8 programs when present.");
		}
		std::set<std::string> programIds;
		for (const JsonValue& programJson : boundaryProgramsJson->array) {
			if (programJson.type != JsonValue::Type::Object) {
				return Reject("construction_boundary_program_invalid", "Every boundary program must be a JSON object.");
			}
			SourceBoundaryProgram program;
			if (!GetString(programJson, "programId", program.programId) ||
				!GetString(programJson, "relation", program.relation) ||
				!GetStringArray(programJson, "supportPartIds", program.supportPartIds) ||
				!GetString(programJson, "partIdPrefix", program.partIdPrefix) ||
				!GetString(programJson, "semanticRole", program.semanticRole, false) ||
				!GetString(programJson, "colorRole", program.colorRole, false) ||
				!GetString(programJson, "collisionPolicy", program.collisionPolicy, false) ||
				!GetNumber(programJson, "wallHeight", program.wallHeight, false) ||
				!GetNumber(programJson, "wallThickness", program.wallThickness, false) ||
				!GetNumber(programJson, "minimumWallHeight", program.minimumWallHeight, false)) {
				return Reject("construction_boundary_program_fields_invalid", "A boundary program contains a missing or malformed field.");
			}
			if (!programIds.insert(program.programId).second) {
				return Reject("construction_boundary_program_id_duplicate", "boundary program ids must be unique.");
			}
			if (program.relation != "synthesize_closed_boundary_from_walkable_union") {
				return Reject("construction_boundary_program_relation_unsupported", "Only synthesize_closed_boundary_from_walkable_union is supported.");
			}
			if (program.supportPartIds.size() < 1 || program.wallHeight < 0.5f || program.wallHeight > kMaximumPartSize ||
				program.wallThickness < 0.05f || program.wallThickness > 4.0f ||
				program.minimumWallHeight < 0.5f || program.minimumWallHeight > program.wallHeight ||
				program.collisionPolicy != "solid") {
				return Reject("construction_boundary_program_bounds_invalid", "A closed boundary requires bounded solid walls and support parts.");
			}
			sourceBoundaryPrograms.push_back(std::move(program));
		}
	}

	std::vector<SourceBoundaryPortal> sourceBoundaryPortals;
	const JsonValue* portalsJson = root.Find("portals");
	if (portalsJson) {
		if (portalsJson->type != JsonValue::Type::Array || portalsJson->array.size() > 32) {
			return Reject("construction_portals_invalid", "portals must contain 0..32 design-level boundary openings.");
		}
		std::set<std::string> portalIds;
		std::set<std::string> portalEdgeKeys;
		for (const JsonValue& portalJson : portalsJson->array) {
			if (portalJson.type != JsonValue::Type::Object) {
				return Reject("construction_portal_invalid", "Every portal opening must be a JSON object.");
			}
			SourceBoundaryPortal portal;
			if (!GetString(portalJson, "portalId", portal.portalId) ||
				!GetString(portalJson, "boundaryProgramId", portal.boundaryProgramId) ||
				!GetString(portalJson, "supportPartId", portal.supportPartId) ||
				!GetString(portalJson, "edge", portal.edge) ||
				!GetNumber(portalJson, "openingWidth", portal.openingWidth)) {
				return Reject("construction_portal_fields_invalid", "A portal opening requires portalId, boundaryProgramId, supportPartId, edge and openingWidth.");
			}
			if (!portalIds.insert(portal.portalId).second) {
				return Reject("construction_portal_id_duplicate", "portal ids must be unique.");
			}
			if (portal.edge != "positive_x" && portal.edge != "negative_x" &&
				portal.edge != "positive_z" && portal.edge != "negative_z") {
				return Reject("construction_portal_edge_invalid", "A portal edge must be positive_x, negative_x, positive_z or negative_z.");
			}
			if (portal.openingWidth < 0.10f || portal.openingWidth > kMaximumPartSize) {
				return Reject("construction_portal_width_invalid", "Portal opening width must be within the bounded construction range.");
			}
			const std::string edgeKey = portal.boundaryProgramId + "\n" + portal.supportPartId + "\n" + portal.edge;
			if (!portalEdgeKeys.insert(edgeKey).second) {
				return Reject("construction_portal_edge_duplicate", "A boundary side may contain at most one derived portal opening in V1.");
			}
			sourceBoundaryPortals.push_back(std::move(portal));
		}
	}

	std::set<std::string> declaredSupports;
	for (const auto& topology : sourceTopologyContracts) {
		if (topology.relation == "walkable_surface_set_connected")
			declaredSupports.insert(topology.partIds.begin(), topology.partIds.end());
	}
	std::map<std::string, std::size_t> resolvedById;
	for (std::size_t i = 0; i < result.parts.size(); ++i) resolvedById.emplace(result.parts[i].partId, i);
	std::uint32_t seedCount = 0;
	for (const SourcePart& source : sourceParts) {
		AiConstructionResolvedPart resolved;
		resolved.partId = source.partId;
		resolved.anchorPartId = source.anchorPartId;
		resolved.relation = source.relation;
		resolved.semanticRole = source.semanticRole;
		resolved.colorRole = source.colorRole;
		resolved.primitiveKind = source.primitiveKind;
		resolved.mesh = source.mesh;
		resolved.architecturalFinish = source.architecturalFinish;
		resolved.collisionPolicy = source.collisionPolicy;
		resolved.size = source.size;
		resolved.rotationEulerRadians = source.rotation;
		resolved.color = ResolveColor(source.colorRole);
		resolved.colliderRequested = source.collisionPolicy == "solid";
		const bool declaredSupport = declaredSupports.count(source.partId) != 0;
		resolved.traversalRole = source.traversalRole.empty()
			? (resolved.colliderRequested ? (declaredSupport ? "support" : "obstacle") : "none")
			: source.traversalRole;
		if ((resolved.traversalRole == "none") != !resolved.colliderRequested ||
			(declaredSupport && resolved.traversalRole != "support") ||
			(resolved.traversalRole == "support" && !RotationIsZero(source.rotation))) {
			return Reject("construction_traversal_role_conflict", "Support requires a solid axis-aligned Box; whole-map floors must be support, visual-only parts must be none.");
		}

		if (source.relation == "seed") {
			if (!source.anchorPartId.empty()) return Reject("construction_plan_seed_has_anchor", "The seed part cannot reference an anchor.");
			++seedCount;
			resolved.position = Add(result.origin, source.offset);
			resolved.relationSatisfied = true;
		}
		else {
			const auto anchorIndex = resolvedById.find(source.anchorPartId);
			if (source.anchorPartId.empty() || anchorIndex == resolvedById.end()) {
				return Reject("construction_plan_anchor_unresolved", "Every non-seed part must reference an earlier part in the same plan.");
			}
			const AiConstructionResolvedPart& anchor = result.parts[anchorIndex->second];
			const bool modelPattern = source.relation == "model_linear_array" || source.relation == "model_radial_array";
			if (modelPattern && !RotationIsZero(anchor.rotationEulerRadians)) {
				return Reject("construction_model_pattern_anchor_rotated", "Model array V1 uses an axis-aligned anchor; rotated local frames are not yet supported.");
			}
			if (!modelPattern && !IsModelRelation(source.relation) && source.relation != "offset_from" && (!RotationIsZero(anchor.rotationEulerRadians) || !RotationIsZero(source.rotation))) {
				return Reject("construction_plan_rotated_face_relation_unsupported", "Face relations require axis-aligned parts; use offset_from for rotated model parts.");
			}
			DirectX::XMFLOAT3 position = Add(anchor.position, source.offset);
			if (IsModelRelation(source.relation)) {
				std::string error;
				if (!ResolveModelRelation(source, anchor, result.parts, resolvedById, resolved, error))
					return Reject("model_relation_unsatisfied", source.partId + ": " + error);
				position = resolved.position;
			}
			else if (source.relation == "attach_positive_x") position.x += (anchor.size.x + source.size.x) * 0.5f + source.gap;
			else if (source.relation == "attach_negative_x") position.x -= (anchor.size.x + source.size.x) * 0.5f + source.gap;
			else if (source.relation == "support_on_top") position.y += (anchor.size.y + source.size.y) * 0.5f + source.gap;
			else if (source.relation == "attach_below") position.y -= (anchor.size.y + source.size.y) * 0.5f + source.gap;
			else if (source.relation == "attach_positive_z") position.z += (anchor.size.z + source.size.z) * 0.5f + source.gap;
			else if (source.relation == "attach_negative_z") position.z -= (anchor.size.z + source.size.z) * 0.5f + source.gap;
			else if (source.relation != "offset_from" && !modelPattern) {
				return Reject("construction_plan_relation_unsupported", "A part uses an unsupported construction relation.");
			}
			resolved.position = position;
			resolved.relationSatisfied = true;
		}

		if (!InRange(resolved.position, kMaximumCoordinate)) {
			return Reject("construction_plan_resolved_position_out_of_range", "A resolved part exceeds the bounded world-coordinate range.");
		}
		resolvedById.emplace(resolved.partId, result.parts.size());
		result.parts.push_back(std::move(resolved));
		++result.relationValidationCount;
	}

	if (seedCount != (nativeBase ? 0u : 1u)) {
		return Reject("construction_plan_seed_count_invalid", "A bounded Construction Plan requires exactly one seed part.");
	}
	if (nativeBase) {
		std::string error, failedPart;
		if (!AiValidateConstructionFinishBindings(result.parts, error, &failedPart, nativeFinishSources))
			return Reject(error, "Part '" + failedPart + "': finish must attach to its typed native structure source.");
		result.boundaryMode = "layered_closed_unverified";
		result.valid = true;
		result.allRelationsSatisfied = result.relationValidationCount == result.parts.size();
		// Deliberately bypass legacy 2D whole-map proof, NOT its authority gate.
		// All topology/spatial counts and satisfaction flags remain false/zero.
		result.message = "Construction only: native vertical structure plus relation-derived additions; whole-map topology and traversal remain unverified.";
		return result;
	}
	{
		std::string error;
		if (!ApplyModelToolkit(root, result, error)) return Reject("model_toolkit_invalid", error);
	}
	if (!sourceBoundaryPortals.empty()) {
		if (result.boundaryMode != "closed") {
			return Reject("construction_portal_requires_closed_boundary", "A Portal opening is only valid on a synthesized closed boundary.");
		}
		for (const SourceBoundaryPortal& portal : sourceBoundaryPortals) {
			const auto programIt = std::find_if(sourceBoundaryPrograms.begin(), sourceBoundaryPrograms.end(),
				[&portal](const SourceBoundaryProgram& program) { return program.programId == portal.boundaryProgramId; });
			if (programIt == sourceBoundaryPrograms.end()) {
				return Reject("construction_portal_boundary_program_unresolved", "A Portal opening must bind an existing boundary synthesis program.");
			}
			if (std::find(programIt->supportPartIds.begin(), programIt->supportPartIds.end(), portal.supportPartId) ==
				programIt->supportPartIds.end()) {
				return Reject("construction_portal_support_unresolved", "A Portal opening must bind a support surface owned by its boundary program.");
			}
			if (options.requireTopologyPreflightForLevelBlockout &&
				portal.openingWidth + kEpsilon < 2.0f * (options.calibratedCapsuleRadius + options.calibratedSkinWidth)) {
				return Reject("construction_portal_width_below_calibration", "A Portal opening must admit the calibrated player capsule plus skin width.");
			}
		}
	}
	if (options.requireTopologyPreflightForLevelBlockout && result.planKind == "level_blockout") {
		if (result.boundaryMode.empty()) {
			return Reject("stable_construction_boundary_mode_required", "Stable level construction requires an explicit open or closed boundaryMode.");
		}
		if (sourceTopologyContracts.empty()) {
			return Reject("stable_construction_topology_contracts_required", "Stable level construction requires a whole walkable-surface topology contract.");
		}
		if (sourceTopologyContracts.size() != 1) {
			return Reject("stable_construction_single_whole_topology_required", "Stable level construction requires exactly one topology contract covering the whole walkable surface set.");
		}
		if (result.boundaryMode == "closed" && sourceBoundaryPrograms.empty()) {
			return Reject("stable_construction_closed_boundary_program_required", "A closed level must synthesize its boundary from the resolved walkable union.");
		}
	}
	if (result.boundaryMode == "open" && !sourceBoundaryPrograms.empty()) {
		return Reject("construction_boundary_mode_program_conflict", "An open level cannot declare a closed-boundary synthesis program.");
	}
	if (options.requireTopologyPreflightForLevelBlockout && result.planKind == "level_blockout") {
		const std::set<std::string> claimedWalkableParts(
			sourceTopologyContracts.front().partIds.begin(), sourceTopologyContracts.front().partIds.end());
		for (const AiConstructionResolvedPart& part : result.parts) {
			if (part.colorRole == "walkable_floor" && claimedWalkableParts.find(part.partId) == claimedWalkableParts.end()) {
				return Reject("construction_topology_walkable_surface_unclaimed", "Every resolved walkable_floor part must belong to the one whole-map topology contract.");
			}
		}
		if (result.boundaryMode == "closed") {
			std::set<std::string> boundarySupports;
			for (const SourceBoundaryProgram& program : sourceBoundaryPrograms) {
				boundarySupports.insert(program.supportPartIds.begin(), program.supportPartIds.end());
			}
			if (boundarySupports != claimedWalkableParts) {
				return Reject("construction_boundary_support_set_mismatch", "Closed boundary programs must cover exactly the whole declared walkable surface set.");
			}
		}
	}

	for (const SourceBoundaryProgram& program : sourceBoundaryPrograms) {
		std::vector<const AiConstructionResolvedPart*> supports;
		supports.reserve(program.supportPartIds.size());
		for (const std::string& supportId : program.supportPartIds) {
			const auto supportIndex = resolvedById.find(supportId);
			if (supportIndex == resolvedById.end()) {
				return Reject("construction_boundary_support_unresolved", "A boundary program references an unknown support part.");
			}
			const AiConstructionResolvedPart& support = result.parts[supportIndex->second];
			if (!RotationIsZero(support.rotationEulerRadians) || !support.colliderRequested ||
				support.colorRole != "walkable_floor") {
				return Reject("construction_boundary_support_invalid", "Boundary synthesis requires axis-aligned, solid walkable_floor supports.");
			}
			supports.push_back(&support);
		}
		std::uint32_t interiorHoleCount = 0;
		const std::vector<BoundaryEdge> rawEdges = DeriveWalkableUnionBoundary(supports, interiorHoleCount);
		if (rawEdges.empty()) {
			return Reject("construction_boundary_union_empty", "The walkable support union produced no exterior boundary.");
		}
		if (interiorHoleCount != 0) {
			return Reject("construction_walkable_union_undeclared_internal_hole", "Closed walkable unions may not contain undeclared internal floor holes.");
		}
		const OrderedBoundaryResult orderedBoundary = OrderBoundaryRing(rawEdges);
		if (orderedBoundary.duplicateEdgeCount != 0) {
			return Reject("construction_boundary_duplicate_edge", "The derived walkable-union boundary contains duplicate or zero-length edges.");
		}
		if (!orderedBoundary.closed || orderedBoundary.loopCount != 1 || orderedBoundary.edges.size() != rawEdges.size()) {
			return Reject("construction_boundary_loop_not_closed", "The derived walkable-union boundary must be one ordered closed loop before wall synthesis.");
		}
		std::vector<BoundaryEdge> edges;
		edges.reserve(orderedBoundary.edges.size() + sourceBoundaryPortals.size());
		float maximumWallLength = kMaximumPartSize;
		if (const JsonValue* building = root.Find("buildingAssembly")) {
			std::string buildingBoundaryId;
			if (!building->Find("supportPartIds") && GetString(*building, "boundaryProgramId", buildingBoundaryId) &&
				buildingBoundaryId == program.programId) maximumWallLength -= kBuildingTrimHorizontalExtent;
		}
		const std::size_t availableWallCount = kMaximumParts - result.parts.size();
		std::vector<AiConstructionPortalOpeningResult> portalOpenings;
		std::set<std::string> matchedPortalIds;
		for (const BoundaryEdge& boundaryEdge : orderedBoundary.edges) {
			std::vector<const SourceBoundaryPortal*> matches;
			for (const SourceBoundaryPortal& portal : sourceBoundaryPortals) {
				if (portal.boundaryProgramId == program.programId && BoundaryEdgeMatchesPortal(boundaryEdge, portal)) {
					matches.push_back(&portal);
				}
			}
			if (matches.size() > 1) {
				return Reject("construction_boundary_portal_edge_ambiguous", "A Portal opening matches more than one request on the same derived boundary edge.");
			}
			if (matches.empty()) {
				if (!AppendBoundedBoundaryInterval(boundaryEdge, maximumWallLength, availableWallCount, edges)) {
					return Reject("construction_boundary_generated_part_budget_exceeded", "Bounded boundary subdivision would exceed the 128-part plan budget or representable wall range.");
				}
				continue;
			}
			const SourceBoundaryPortal& portal = *matches.front();
			const float edgeLength = std::fabs(boundaryEdge.end - boundaryEdge.start);
			if (portal.openingWidth + 2.0f * kEpsilon >= edgeLength) {
				return Reject("construction_portal_width_exceeds_boundary_edge", "A Portal opening must leave structural wall on both sides of its derived boundary edge.");
			}
			const float center = (boundaryEdge.start + boundaryEdge.end) * 0.5f;
			const float halfWidth = portal.openingWidth * 0.5f;
			const float openingStart = center - halfWidth;
			const float openingEnd = center + halfWidth;
			if (openingStart - boundaryEdge.start <= kEpsilon || boundaryEdge.end - openingEnd <= kEpsilon) {
				return Reject("construction_portal_wall_residual_too_small", "A derived Portal opening would remove a complete boundary side or leave a zero-length wall.");
			}
			// The opening belongs to the original full union edge. Subdivision
			// occurs only after resolving its center, never on a shorter child.
			const BoundaryEdge lowWall = SliceBoundaryEdge(boundaryEdge, boundaryEdge.start, openingStart);
			const BoundaryEdge highWall = SliceBoundaryEdge(boundaryEdge, openingEnd, boundaryEdge.end);
			const bool reverse = boundaryEdge.vertical ? boundaryEdge.insideX > 0.0f : boundaryEdge.insideZ < 0.0f;
			// Already-supported short Portal plans keep their historical IDs and
			// byte-identical geometry; new long sides retain directed ring order.
			const bool directedResiduals = boundaryEdge.end - boundaryEdge.start > maximumWallLength;
			if (!AppendBoundedBoundaryInterval(directedResiduals && reverse ? highWall : lowWall,
				maximumWallLength, availableWallCount, edges) ||
				!AppendBoundedBoundaryInterval(directedResiduals && reverse ? lowWall : highWall,
					maximumWallLength, availableWallCount, edges)) {
				return Reject("construction_boundary_generated_part_budget_exceeded", "Bounded Portal wall subdivision would exceed the 128-part plan budget or representable wall range.");
			}
			AiConstructionPortalOpeningResult opening;
			opening.portalId = portal.portalId;
			opening.boundaryProgramId = portal.boundaryProgramId;
			opening.supportPartId = portal.supportPartId;
			opening.edge = portal.edge;
			opening.openingWidth = portal.openingWidth;
			const BoundaryEdge openingEdge = SliceBoundaryEdge(boundaryEdge, openingStart, openingEnd);
			opening.start = DirectedBoundaryEndpoint(openingEdge, true);
			opening.end = DirectedBoundaryEndpoint(openingEdge, false);
			opening.satisfied = true;
			portalOpenings.push_back(std::move(opening));
			matchedPortalIds.insert(portal.portalId);
		}
		for (const SourceBoundaryPortal& portal : sourceBoundaryPortals) {
			if (portal.boundaryProgramId == program.programId && matchedPortalIds.find(portal.portalId) == matchedPortalIds.end()) {
				return Reject("construction_boundary_portal_edge_unresolved", "A declared Portal opening did not resolve to an exterior edge of the walkable union.");
			}
		}
		if (result.parts.size() + edges.size() > kMaximumParts) {
			return Reject("construction_boundary_generated_part_budget_exceeded", "Boundary synthesis would exceed the 128-part plan budget.");
		}

		AiConstructionTopologyContractResult boundaryResult;
		boundaryResult.contractId = program.programId;
		boundaryResult.relation = "closed_boundary_from_walkable_union";
		boundaryResult.declaredPartCount = static_cast<std::uint32_t>(program.supportPartIds.size());
		boundaryResult.connectedComponentCount = 1;
		boundaryResult.partIds = program.supportPartIds;
		boundaryResult.boundaryEnvelopeSegmentCount = static_cast<std::uint32_t>(orderedBoundary.edges.size());
		boundaryResult.boundaryLoopCount = orderedBoundary.loopCount;
		boundaryResult.boundaryDuplicateEdgeCount = orderedBoundary.duplicateEdgeCount;
		boundaryResult.boundaryLoopClosed = orderedBoundary.closed;
		boundaryResult.portalOpenings = portalOpenings;
		boundaryResult.portalOpeningCount = static_cast<std::uint32_t>(portalOpenings.size());
		for (const BoundaryEdge& envelopeEdge : orderedBoundary.edges) {
			boundaryResult.boundaryEnvelopeLength += std::fabs(envelopeEdge.end - envelopeEdge.start);
		}
		for (std::size_t edgeIndex = 0; edgeIndex < edges.size(); ++edgeIndex) {
			const BoundaryEdge& edge = edges[edgeIndex];
			const std::string wallId = program.partIdPrefix + "-" + std::to_string(edgeIndex + 1);
			if (wallId.size() > kMaximumStringLength || !ids.insert(wallId).second) {
				return Reject("construction_boundary_generated_part_id_invalid", "A generated boundary part id is too long or duplicates another part.");
			}
			AiConstructionResolvedPart wall;
			wall.partId = wallId;
			wall.anchorPartId = edge.supportPartId;
			wall.relation = program.relation;
			wall.semanticRole = program.semanticRole;
			wall.colorRole = program.colorRole;
			wall.primitiveKind = "cube";
			wall.collisionPolicy = program.collisionPolicy;
			wall.rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
			wall.color = ResolveColor(wall.colorRole);
			wall.colliderRequested = true;
			wall.relationSatisfied = true;
			const float length = edge.end - edge.start;
			wall.position.y = edge.floorTop + program.wallHeight * 0.5f;
			if (edge.vertical) {
				wall.position.x = edge.fixed - edge.insideX * program.wallThickness * 0.5f;
				wall.position.z = (edge.start + edge.end) * 0.5f;
				wall.size = { program.wallThickness, program.wallHeight, length };
			}
			else {
				wall.position.x = (edge.start + edge.end) * 0.5f;
				wall.position.z = edge.fixed - edge.insideZ * program.wallThickness * 0.5f;
				wall.size = { length, program.wallHeight, program.wallThickness };
			}
			if (!PositiveSize(wall.size) || !InRange(wall.position, kMaximumCoordinate)) {
				return Reject("construction_boundary_generated_part_bounds_invalid", "A generated boundary wall exceeds bounded geometry limits.");
			}
			AiConstructionBoundarySegmentResult segment;
			segment.segmentId = program.programId + ".segment." + std::to_string(edgeIndex + 1);
			segment.wallPartId = wallId;
			segment.supportPartId = edge.supportPartId;
			segment.floorTop = edge.floorTop;
			segment.insideNormal = { edge.insideX, 0.0f, edge.insideZ };
			segment.start = DirectedBoundaryEndpoint(edge, true);
			segment.end = DirectedBoundaryEndpoint(edge, false);
			boundaryResult.boundarySegments.push_back(std::move(segment));
			resolvedById.emplace(wall.partId, result.parts.size());
			result.parts.push_back(std::move(wall));
			++result.relationValidationCount;
		}
		boundaryResult.boundarySegmentCount = static_cast<std::uint32_t>(boundaryResult.boundarySegments.size());
		boundaryResult.generatedWallSegmentCount = boundaryResult.boundarySegmentCount;
		for (const BoundaryEdge& wallEdge : edges) {
			boundaryResult.coveredBoundaryLength += std::fabs(wallEdge.end - wallEdge.start);
		}
		for (const AiConstructionPortalOpeningResult& opening : portalOpenings) {
			boundaryResult.coveredBoundaryLength += opening.openingWidth;
		}
		boundaryResult.coveredBoundarySegmentCount = boundaryResult.boundaryEnvelopeSegmentCount;
		boundaryResult.boundaryCoverageComplete =
			boundaryResult.coveredBoundarySegmentCount == boundaryResult.boundaryEnvelopeSegmentCount &&
			std::fabs(boundaryResult.coveredBoundaryLength - boundaryResult.boundaryEnvelopeLength) <= 2.0f * kEpsilon &&
			boundaryResult.generatedWallSegmentCount > 0 &&
			boundaryResult.portalOpeningCount == static_cast<std::uint32_t>(portalOpenings.size());
		boundaryResult.satisfied = boundaryResult.boundaryLoopClosed &&
			boundaryResult.boundaryCoverageComplete &&
			boundaryResult.boundaryDuplicateEdgeCount == 0 &&
			boundaryResult.boundarySegmentCount > 0 &&
			program.wallHeight + kEpsilon >= program.minimumWallHeight;
		boundaryResult.reasonCode = boundaryResult.satisfied ? "satisfied" : "construction_boundary_minimum_height_unsatisfied";
		result.topologyContracts.push_back(std::move(boundaryResult));
	}

	result.declaredSpatialContractCount = static_cast<std::uint32_t>(sourceSpatialContracts.size());
	bool topologyRequiresDeclaredEdges = sourceTopologyContracts.empty();
	for (const SourceTopologyContract& topology : sourceTopologyContracts) {
		if (topology.partIds.size() > 1) topologyRequiresDeclaredEdges = true;
	}
	if (options.requireDeclaredSpatialContractsForLevelBlockout &&
		result.planKind == "level_blockout" && sourceSpatialContracts.empty() && topologyRequiresDeclaredEdges) {
		result.errorCode = "stable_construction_spatial_contracts_required";
		result.message = "The official Visible Construction Stable Profile requires declared spatialContracts for every level_blockout plan.";
		return result;
	}
	for (const SourceSpatialContract& contract : sourceSpatialContracts) {
		const auto fromIndex = resolvedById.find(contract.fromPartId);
		const auto toIndex = resolvedById.find(contract.toPartId);
		if (fromIndex == resolvedById.end() || toIndex == resolvedById.end()) {
			result.errorCode = "construction_spatial_contract_part_unresolved";
			result.message = "A declared spatial contract references an unknown part.";
			return result;
		}
		SourceSpatialContract effectiveContract = contract;
		if (options.requireTopologyPreflightForLevelBlockout && result.planKind == "level_blockout") {
			effectiveContract.maximumGap = std::min(contract.maximumGap, options.calibratedMaximumWalkableGap);
			effectiveContract.maximumHeightDelta = std::min(contract.maximumHeightDelta, options.calibratedStepHeight);
			effectiveContract.minimumLateralOverlap = std::max(
				contract.minimumLateralOverlap,
				2.0f * (options.calibratedCapsuleRadius + options.calibratedSkinWidth));
		}
		AiConstructionSpatialContractResult evaluation = EvaluateWalkableConnection(
			effectiveContract, result.parts[fromIndex->second], result.parts[toIndex->second]);
		if (evaluation.satisfied) {
			++result.verifiedSpatialContractCount;
		}
		result.spatialContracts.push_back(std::move(evaluation));
	}
	result.allDeclaredSpatialContractsSatisfied =
		result.verifiedSpatialContractCount == result.declaredSpatialContractCount;
	if (!result.allDeclaredSpatialContractsSatisfied) {
		result.errorCode = "construction_spatial_contract_unsatisfied";
		result.message = "At least one declared spatial relation failed deterministic geometry validation.";
		return result;
	}

	auto pairKey = [](const std::string& first, const std::string& second) {
		return first < second ? first + "\n" + second : second + "\n" + first;
	};
	std::set<std::string> declaredWalkableEdges;
	for (const SourceSpatialContract& contract : sourceSpatialContracts) {
		declaredWalkableEdges.insert(pairKey(contract.fromPartId, contract.toPartId));
	}
	for (const SourceTopologyContract& contract : sourceTopologyContracts) {
		AiConstructionTopologyContractResult topology;
		topology.contractId = contract.contractId;
		topology.relation = contract.relation;
		topology.declaredPartCount = static_cast<std::uint32_t>(contract.partIds.size());
		topology.partIds = contract.partIds;
		std::vector<const AiConstructionResolvedPart*> surfaces;
		for (const std::string& partId : contract.partIds) {
			const auto partIndex = resolvedById.find(partId);
			if (partIndex == resolvedById.end()) {
				topology.reasonCode = "construction_topology_part_unresolved";
				result.topologyContracts.push_back(std::move(topology));
				result.errorCode = "construction_topology_contract_unsatisfied";
				result.message = "A topology contract references an unknown walkable part.";
				return result;
			}
			const AiConstructionResolvedPart& part = result.parts[partIndex->second];
			if (!RotationIsZero(part.rotationEulerRadians) || !part.colliderRequested || part.colorRole != "walkable_floor") {
				topology.reasonCode = "construction_topology_walkable_part_invalid";
				result.topologyContracts.push_back(std::move(topology));
				result.errorCode = "construction_topology_contract_unsatisfied";
				result.message = "Topology parts must be axis-aligned solid walkable_floor geometry.";
				return result;
			}
			for (const AiConstructionResolvedPart* existing : surfaces) {
				if (NearlyEqual(existing->position.x, part.position.x) && NearlyEqual(existing->position.y, part.position.y) &&
					NearlyEqual(existing->position.z, part.position.z) && NearlyEqual(existing->size.x, part.size.x) &&
					NearlyEqual(existing->size.y, part.size.y) && NearlyEqual(existing->size.z, part.size.z)) {
					topology.reasonCode = "construction_topology_duplicate_walkable_surface";
					result.topologyContracts.push_back(std::move(topology));
					result.errorCode = "construction_topology_contract_unsatisfied";
					result.message = "A topology contract contains duplicate walkable surfaces.";
					return result;
				}
			}
			surfaces.push_back(&part);
		}

		SourceSpatialContract effective;
		effective.relation = "walkable_connected";
		effective.maximumGap = std::min(contract.maximumGap, options.calibratedMaximumWalkableGap);
		effective.maximumHeightDelta = std::min(contract.maximumHeightDelta, options.calibratedStepHeight);
		effective.minimumLateralOverlap = std::max(
			contract.minimumLateralOverlap,
			2.0f * (options.calibratedCapsuleRadius + options.calibratedSkinWidth));
		std::vector<std::vector<std::size_t>> adjacency(surfaces.size());
		for (std::size_t first = 0; first < surfaces.size(); ++first) {
			for (std::size_t second = first + 1; second < surfaces.size(); ++second) {
				const AiConstructionResolvedPart& firstSurface = *surfaces[first];
				const AiConstructionResolvedPart& secondSurface = *surfaces[second];
				const float overlapX = IntervalOverlap(
					firstSurface.position.x - firstSurface.size.x * 0.5f,
					firstSurface.position.x + firstSurface.size.x * 0.5f,
					secondSurface.position.x - secondSurface.size.x * 0.5f,
					secondSurface.position.x + secondSurface.size.x * 0.5f);
				const float overlapZ = IntervalOverlap(
					firstSurface.position.z - firstSurface.size.z * 0.5f,
					firstSurface.position.z + firstSurface.size.z * 0.5f,
					secondSurface.position.z - secondSurface.size.z * 0.5f,
					secondSurface.position.z + secondSurface.size.z * 0.5f);
				const float topDelta = std::fabs(
					(firstSurface.position.y + firstSurface.size.y * 0.5f) -
					(secondSurface.position.y + secondSurface.size.y * 0.5f));
				if (overlapX > kEpsilon && overlapZ > kEpsilon &&
					topDelta <= effective.maximumHeightDelta + kEpsilon) {
					topology.reasonCode = "construction_topology_overlapping_walkable_surfaces";
					result.topologyContracts.push_back(std::move(topology));
					result.errorCode = "construction_topology_contract_unsatisfied";
					result.message = "Coplanar walkable surfaces may meet at a seam but may not overlap in area.";
					return result;
				}
				effective.contractId = contract.contractId;
				effective.fromPartId = surfaces[first]->partId;
				effective.toPartId = surfaces[second]->partId;
				const AiConstructionSpatialContractResult edge = EvaluateWalkableConnection(
					effective, *surfaces[first], *surfaces[second]);
				if (!edge.satisfied) continue;
				if (declaredWalkableEdges.find(pairKey(effective.fromPartId, effective.toPartId)) == declaredWalkableEdges.end()) {
					topology.reasonCode = "construction_topology_undeclared_walkable_connection";
					result.topologyContracts.push_back(std::move(topology));
					result.errorCode = "construction_topology_contract_unsatisfied";
					result.message = "Resolved walkable geometry contains a connection absent from spatialContracts.";
					return result;
				}
				adjacency[first].push_back(second);
				adjacency[second].push_back(first);
				// Physical verification needs every seam, not only a BFS spanning tree.
				topology.connections.push_back(BuildTopologyConnectionProbe(firstSurface, secondSurface));
			}
		}

		std::vector<bool> visited(surfaces.size(), false);
		for (std::size_t rootIndex = 0; rootIndex < surfaces.size(); ++rootIndex) {
			if (visited[rootIndex]) continue;
			++topology.connectedComponentCount;
			std::queue<std::size_t> pending;
			pending.push(rootIndex);
			visited[rootIndex] = true;
			while (!pending.empty()) {
				const std::size_t current = pending.front();
				pending.pop();
				for (const std::size_t next : adjacency[current]) {
					if (visited[next]) continue;
					visited[next] = true;
					pending.push(next);
				}
			}
		}
		topology.connectionCount = static_cast<std::uint32_t>(topology.connections.size());
		topology.satisfied = topology.connectedComponentCount == 1;
		topology.reasonCode = topology.satisfied ? "satisfied" : "construction_topology_walkable_set_disconnected";
		result.topologyContracts.push_back(std::move(topology));
	}

	result.declaredTopologyContractCount = static_cast<std::uint32_t>(
		sourceTopologyContracts.size() + sourceBoundaryPrograms.size());
	result.verifiedTopologyContractCount = 0;
	for (const AiConstructionTopologyContractResult& topology : result.topologyContracts) {
		if (topology.satisfied) ++result.verifiedTopologyContractCount;
	}
	result.allDeclaredTopologyContractsSatisfied =
		result.verifiedTopologyContractCount == result.declaredTopologyContractCount;
	result.topologyPreflightSatisfied = result.allDeclaredTopologyContractsSatisfied &&
		(result.planKind != "level_blockout" || !options.requireTopologyPreflightForLevelBlockout ||
			(result.boundaryMode == "open" || !sourceBoundaryPrograms.empty()));
	if (!result.allDeclaredTopologyContractsSatisfied) {
		result.errorCode = "construction_topology_contract_unsatisfied";
		result.message = "At least one whole-map topology contract failed deterministic geometry validation.";
		return result;
	}
	{
		std::string error;
		if (!ApplyBuildingAssembly(root, result, options, error))
			return Reject("building_assembly_invalid", error);
		if (!ApplyModelAssetInstances(root, result, options, error))
			return Reject("asset_instance_invalid", error);
	}
	for(const auto& part:result.parts) if(part.primitiveKind=="static_mesh") {
		const auto& lo=part.mesh.boundsMin; const auto& hi=part.mesh.boundsMax;
		if(std::fabs(hi.x-lo.x-part.size.x)>kEpsilon || std::fabs(hi.y-lo.y-part.size.y)>kEpsilon || std::fabs(hi.z-lo.z-part.size.z)>kEpsilon)
			return Reject("construction_mesh_instance_scaled", "Mesh V1 preserves native meter dimensions after all relation/asset expansion.");
	}
	{
		std::string error, failedPart;
		if (!AiValidateConstructionFinishBindings(result.parts, error, &failedPart))
			return Reject(error, "Part '" + failedPart + "': architectural finish provenance must match an existing derived surface and its physical attachment.");
	}
	result.valid = true;
	result.allRelationsSatisfied = result.relationValidationCount == result.parts.size();
	result.message = "Construction Plan compiled from one world origin and relation-derived parts.";
	return result;
}
// Optional compact reference in new world/composed plans. Unknown keys remain
// rejected; this parser never reads a file or grants topology/Actor authority.
bool ReadWorldTopologyReference(const JsonValue& root,
    AiConstructionWorldTopologyReference& reference, std::string& error) {
    reference = {}; error.clear(); const auto* value = root.Find("worldTopologyContract");
    if (!value) return true;
    if (value->type != JsonValue::Type::Object) { error="world_topology_reference_object_required"; return false; }
    if (!ModelKeys(*value,{"contractId","scope","relativePath","boundaryMode"})) { error="world_topology_reference_field_unsupported"; return false; }
    if (!GetString(*value,"contractId",reference.contractId) || !GetString(*value,"scope",reference.scope) ||
        !GetString(*value,"relativePath",reference.relativePath) || !GetString(*value,"boundaryMode",reference.boundaryMode)) {
        error="world_topology_reference_header_invalid"; return false;
    }
    constexpr size_t prefixLength=12;
    if (reference.contractId.size()!=prefixLength+36 || reference.contractId.compare(0,prefixLength,"whole-world:")!=0) {
        error="world_topology_reference_identity_invalid"; return false;
    }
    for(size_t i=0;i<36;++i) {
        const unsigned char c=reference.contractId[prefixLength+i];
        const bool dash=i==8||i==13||i==18||i==23;
        if (dash ? c!='-' : !((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F'))) {
            error="world_topology_reference_identity_invalid"; return false;
        }
    }
    if(reference.scope!="whole_world_all_native_walkable_sources") { error="world_topology_reference_scope_invalid"; return false; }
    if(reference.relativePath!="world.topology.json") { error="world_topology_reference_path_invalid"; return false; }
    if(reference.boundaryMode!="open") { error="world_topology_reference_boundary_invalid"; return false; }
    reference.present=true; return true;
}
#include "AiVerticalStructure.inl"
#include "AiComposedStructure.inl"
#include "AiPartitionedWorld.inl"
} // private compiler: embedded models reuse the same parser/tree and operators

AiVerticalStructureResult AiCompileVerticalStructureDraftJson(
	const std::string& json, const AiConstructionPlanCompileOptions& calibration, float slope,
	const AiVerticalStructureOwnership* ownership) {
	AiVerticalStructureResult result;
	try {
		if(json.empty() || json.size()>kMaximumPayloadBytes) throw std::runtime_error("vertical_payload_size_invalid");
		JsonValue root; std::string error;
		if(!JsonParser(json).Parse(root,error)) throw std::runtime_error(error);
		result=CompileVerticalStructure(root,calibration,slope,ownership);
		if (ownership && result.valid) {
			result.verticalStructureEvidenceJson=PartitionedVerticalEvidence(result);
			result.partitionedWorldEvidenceJson=PartitionedWorldEvidence(
				{{ownership->partNamespace,ownership->ownerRoomIds}}, {result.parts.size()}, result.parts.size(), 0, true);
		}
	} catch(const std::runtime_error& error) { result={};result.errorCode=error.what(); }
	return result;
}

AiConstructionPlanCompileResult AiCompileBoundedConstructionPlanJson(
	const std::string& payloadJson, const AiConstructionPlanCompileOptions& options) {
	if (payloadJson.empty() || payloadJson.size() > kMaximumPayloadBytes)
		return Reject("construction_plan_payload_size_invalid", "Construction Plan payload must contain 1..262144 UTF-8 bytes.");
	JsonValue root;
	std::string error;
	if (!JsonParser(payloadJson).Parse(root, error) || root.type != JsonValue::Type::Object)
		return Reject(error.empty() ? "construction_plan_json_invalid" : error, "Construction Plan must be one valid JSON object.");
	std::string schema;
	if (GetString(root, "schema", schema, false) && schema == "ai.native.partitioned_world_plan.v1")
		return CompilePartitionedWorld(root, options);
	if (GetString(root, "schema", schema, false) && schema == "ai.native.composed_structure_plan.v1")
		return CompileComposedStructure(root, options);
	if (GetString(root, "schema", schema, false) && schema == "ai.native.vertical_structure_program.v1") {
		if (!options.allowUnverifiedVerticalStructureDraft)
			return Reject("vertical_structure_host_binding_required", "This adapter has not bound construction-only vertical structures.");
		const auto structure = AiCompileVerticalStructureDraftJson(payloadJson, options, options.calibratedMaximumWalkableSlopeDegrees);
		if (!structure.valid) return Reject(structure.errorCode, "Vertical structure rejected before any placement.");
		return VerticalConstructionDraft(root, structure);
	}
	return CompileConstructionRoot(root, options);
}

AiConstructionPlanCompileResult AiCompileBoundedConstructionPlanJson(
	const std::string& payloadJson) {
	return AiCompileBoundedConstructionPlanJson(
		payloadJson, AiConstructionPlanCompileOptions{});
}

bool AiReadConstructionCalibrationJson(const std::string& json,
	AiConstructionPlanCompileOptions& options, std::string& error) {
	const auto reject = [&](const char* code) { error = code; return false; };
	if (json.empty() || json.size() > 16 * 1024) return reject("construction_calibration_payload_invalid");
	JsonValue root; std::string parseError, schema, handedness, right, up, forward;
	if (!JsonParser(json, 1200).Parse(root, parseError) || !GetString(root, "schema", schema) ||
		schema != "ai.native.project_runtime_calibration.v1")
		return reject("construction_calibration_schema_invalid");
	const auto* coordinate = root.Find("coordinateSystem");
	const auto* player = root.Find("player");
	const auto* camera = root.Find("camera");
	float units = 0;
	if (!coordinate || !player || !camera || !GetString(*coordinate, "handedness", handedness) ||
		handedness != "left" || !GetString(*coordinate, "rightAxis", right) || right != "+X" ||
		!GetString(*coordinate, "upAxis", up) || up != "+Y" ||
		!GetString(*coordinate, "forwardAxis", forward) || forward != "+Z" ||
		!GetNumber(*coordinate, "worldUnitsPerMeter", units) || units != 1)
		return reject("construction_calibration_coordinates_unsupported");
	auto prepared = options;
	if (!GetNumber(*player, "capsuleRadiusMeters", prepared.calibratedCapsuleRadius) ||
		!GetNumber(*player, "capsuleHeightMeters", prepared.calibratedCapsuleHeight) ||
		!GetNumber(*player, "skinWidthMeters", prepared.calibratedSkinWidth) ||
		!GetNumber(*player, "stepHeightMeters", prepared.calibratedStepHeight) ||
		!GetNumber(*player, "maximumWalkableSlopeDegrees", prepared.calibratedMaximumWalkableSlopeDegrees) ||
		!GetNumber(*camera, "collisionRadiusMeters", prepared.calibratedCameraRadius))
		return reject("construction_calibration_native_fields_missing");
	if (prepared.calibratedCapsuleRadius < .05f || prepared.calibratedCapsuleRadius > 2 ||
		prepared.calibratedCapsuleHeight <= 2 * prepared.calibratedCapsuleRadius || prepared.calibratedCapsuleHeight > 6 ||
		prepared.calibratedSkinWidth < .001f || prepared.calibratedSkinWidth > .2f ||
		prepared.calibratedStepHeight <= prepared.calibratedSkinWidth || prepared.calibratedStepHeight > 1 ||
		prepared.calibratedCameraRadius < 0 || prepared.calibratedCameraRadius > 2 ||
		prepared.calibratedMaximumWalkableSlopeDegrees < 1 || prepared.calibratedMaximumWalkableSlopeDegrees > 80)
		return reject("construction_calibration_native_fields_invalid");
	// The existing six-argument compiler retains its shared .035 m gap. An
	// optional file value may tighten it, never enlarge that existing bound.
	prepared.calibratedMaximumWalkableGap = .035f;
	if (!GetNumber(*player, "maximumWalkableGapMeters", prepared.calibratedMaximumWalkableGap, false) ||
		prepared.calibratedMaximumWalkableGap < 0 || prepared.calibratedMaximumWalkableGap > .035f)
		return reject("construction_calibration_gap_invalid");
	options = prepared; error.clear(); return true;
}

bool AiReadConstructionTerrainPortals(const AiConstructionPlanCompileResult& result,
	std::vector<AiVerticalTerrainPortal>& portals, std::string& error) {
	portals.clear();
	const auto reject = [&](const char* code) { error = code; portals.clear(); return false; };
	if (!result.valid) return reject("terrain_portal_compile_result_invalid");
	if (result.verticalStructureEvidenceJson.empty()) { error.clear(); return true; }
	if (result.verticalStructureEvidenceJson.size() > kMaximumPayloadBytes)
		return reject("terrain_portal_native_evidence_budget_exceeded");
	JsonValue root;
	std::string parseError, schema, status;
	bool actor = true, wholeMap = true;
	if (!JsonParser(result.verticalStructureEvidenceJson).Parse(root, parseError) ||
		root.type != JsonValue::Type::Object || !GetString(root, "schema", schema) ||
		schema != "ai.native.vertical_structure_evidence.v1" || !GetString(root, "status", status) ||
		status != "construction_only" || !GetBool(root, "actorPlaytestAuthorized", actor) || actor ||
		!GetBool(root, "wholeMapVerified", wholeMap) || wholeMap)
		return reject("terrain_portal_native_evidence_invalid");
	const auto* array = root.Find("terrainPortals");
	if (!array || array->type != JsonValue::Type::Array || array->array.size() > 8)
		return reject("terrain_portal_native_array_invalid");
	std::vector<AiVerticalTerrainPortal> prepared;
	std::set<std::string> identities;
	for (const auto& value : array->array) {
		AiVerticalTerrainPortal portal;
		std::string kind;
		bool runtimeVerified = true, actorAuthorized = true;
		if (value.type != JsonValue::Type::Object || !GetString(value, "portalId", portal.portalId) ||
			!identities.insert(portal.portalId).second || !GetString(value, "kind", kind) || kind != "terrain_threshold" ||
			!GetString(value, "roomId", portal.roomId) || !GetString(value, "levelId", portal.levelId) ||
			!GetString(value, "terrainSourceSha256", portal.terrainSourceSha256) ||
			!GetString(value, "roadId", portal.roadId) || !GetString(value, "padId", portal.padId) ||
			!GetFloat3(value, "center", portal.center) || !InRange(portal.center, kMaximumCoordinate) ||
			!GetFloat3(value, "outwardNormal", portal.outwardNormal) ||
			!GetNumber(value, "width", portal.width) || portal.width <= 0 || portal.width > 10 ||
			!GetStringArray(value, "floorSupportPartIds", portal.floorSupportPartIds) ||
			!GetBool(value, "runtimeVerified", runtimeVerified) || runtimeVerified ||
			!GetBool(value, "actorPlaytestAuthorized", actorAuthorized) || actorAuthorized)
			return reject("terrain_portal_native_binding_invalid");
		if (portal.terrainSourceSha256.size() != 64 ||
			!std::all_of(portal.terrainSourceSha256.begin(), portal.terrainSourceSha256.end(),
				[](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); }) ||
			!std::isfinite(portal.outwardNormal.x) || !std::isfinite(portal.outwardNormal.z) ||
			portal.outwardNormal.y != 0 ||
			std::fabs(portal.outwardNormal.x * portal.outwardNormal.x +
				portal.outwardNormal.z * portal.outwardNormal.z - 1) > .0001f)
			return reject("terrain_portal_native_frame_invalid");
		for (const auto& id : portal.floorSupportPartIds) {
			const auto part = std::find_if(result.parts.begin(), result.parts.end(),
				[&](const AiConstructionResolvedPart& p) { return p.partId == id; });
			if (part == result.parts.end() || !part->colliderRequested || part->traversalRole != "support")
				return reject("terrain_portal_native_support_missing");
		}
		prepared.push_back(std::move(portal));
	}
	portals = std::move(prepared); error.clear(); return true;
}

AiConstructionPlanCompileResult AiCompilePartitionedWorldPartitionJson(
	const std::string& payloadJson, const AiConstructionPlanCompileOptions& options,
	const std::string& partitionId) {
	if (payloadJson.empty() || payloadJson.size() > kMaximumPayloadBytes)
		return Reject("partitioned_world_payload_size_invalid", "Partitioned world payload exceeds the existing bounded JSON size.");
	JsonValue root; std::string error;
	if (!JsonParser(payloadJson).Parse(root, error) || root.type != JsonValue::Type::Object)
		return Reject("partitioned_world_json_invalid", "Expected one complete partitioned world plan.");
	return CompilePartitionedWorld(root, options, partitionId);
}

std::string AiConstructionAssetUseRoutesJson(const AiConstructionPlanCompileResult& result) {
	auto quote=[](const std::string& value){std::string out="\"";for(unsigned char c:value){if(c=='\"'||c=='\\')out+='\\';if(c<32){const char* hex="0123456789abcdef";out+="\\u00";out+=hex[c>>4];out+=hex[c&15];}else out+=char(c);}return out+'\"';};
	std::ostringstream out;out.precision(9);out<<'[';
	for(size_t n=0;n<result.assetUseRoutes.size();++n){const auto& u=result.assetUseRoutes[n];if(n)out<<',';
		out<<"{\"instanceId\":"<<quote(u.instanceId)<<",\"corridorId\":"<<quote(u.corridorId)<<",\"supportPartId\":"<<quote(u.supportPartId)
			<<",\"fromPartId\":"<<quote(u.fromPartId)<<",\"toPartId\":"<<quote(u.toPartId)<<",\"measuredWidth\":"<<u.measuredWidth
			<<",\"requiredWidth\":"<<u.requiredWidth<<",\"testedCandidates\":"<<u.testedCandidates<<",\"route\":[";
		for(size_t p=0;p<u.route.size();++p){if(p)out<<',';out<<'['<<u.route[p].x<<','<<u.route[p].y<<','<<u.route[p].z<<']';}out<<']';
		if(!u.adjacentInstanceId.empty())out<<",\"functionalRelation\":{\"kind\":\"calibrated_shared_aisle\",\"anchorInstanceId\":"<<quote(u.adjacentInstanceId)
			<<",\"side\":"<<quote(u.relativeSide)<<",\"facing\":"<<quote(u.facing)<<",\"separationAxis\":"<<u.separationAxis
			<<",\"frontDirection\":["<<u.frontDirection.x<<','<<u.frontDirection.y<<','<<u.frontDirection.z<<"]}";
		for(const auto& b:result.spaceUsageBudgets)if(b.instanceId==u.instanceId){
			out<<",\"spaceUsageBudget\":{\"policy\":\"single_asset_central_cross_v1\",\"supportPartId\":"<<quote(b.supportPartId)
				<<",\"assetFootprint\":["<<b.assetFootprint.x<<','<<b.assetFootprint.y<<','<<b.assetFootprint.z
				<<"],\"derivedFloorSize\":["<<b.derivedFloorSize.x<<','<<b.derivedFloorSize.y<<','<<b.derivedFloorSize.z
				<<"],\"standingPlaces\":"<<b.standingPlaces<<",\"circulationLanes\":"<<b.circulationLanes
				<<",\"standingDiameter\":"<<b.standingDiameter<<",\"circulationWidth\":"<<b.circulationWidth
				<<",\"perimeterMargin\":"<<b.perimeterMargin<<",\"dimensionQuantum\":0.25,\"crowdCapacityVerified\":false}";
		}out<<'}';
	}out<<']';return out.str();
}

AiNativeAssetInteraction::Definition AiNativeAssetInteraction::CompileReadable(
    const std::string& json, const AiConstructionPlanCompileOptions& options) {
    Definition out;
    JsonValue root; std::string error, instance, corridor;
    if (json.size()>kMaximumPayloadBytes || !JsonParser(json,1200).Parse(root,error)) { out.error="interaction_json_invalid"; return out; }
    const auto* spec=root.Find("readableAsset");
    if (!spec || spec->type!=JsonValue::Type::Object ||
        !GetString(*spec,"instanceId",instance) || !GetString(*spec,"corridorId",corridor) ||
        !GetString(*spec,"title",out.title)) { out.error="interaction_definition_invalid"; return out; }
    const auto* body=spec->Find("body");
    if (!body || body->type!=JsonValue::Type::String || body->string.empty() || body->string.size()>1200) {
        out.error="interaction_document_invalid"; return out;
    }
    out.body=body->string; out.selection=instance+"/"+corridor;
    // Remove only the metadata value by its parsed byte span. Preserve every
    // original construction number and the original 96-byte geometry limits.
    std::string constructionJson=json;
    constructionJson.replace(spec->sourceBegin,spec->sourceEnd-spec->sourceBegin,"null");
    out.construction=AiCompileBoundedConstructionPlanJson(constructionJson,options);
    if (!out.construction.valid || !out.construction.topologyPreflightSatisfied) {
        out.error="interaction_construction_invalid"; return out;
    }
    size_t count=0;
    for (const auto& use:out.construction.assetUseRoutes)
        if (use.instanceId==instance && use.corridorId==corridor) { out.use=use; ++count; }
    if (count!=1 || out.use.route.size()<2) { out.error="interaction_use_relation_missing"; return out; }
    out.valid=true; return out;
}

AiNativeAssetInteraction::OutcomeDefinition AiNativeAssetInteraction::CompileOutcome(
    const std::string& json, const AiConstructionPlanCompileOptions& options) {
    OutcomeDefinition out; JsonValue root; std::string error, source, destination;
    if (json.size()>kMaximumPayloadBytes || !JsonParser(json,1200).Parse(root,error)) { out.error="outcome_json_invalid"; return out; }
    const auto* spec=root.Find("functionalOutcome");
    if (!spec || spec->type!=JsonValue::Type::Object || spec->object.size()!=8 ||
        !GetString(*spec,"id",out.id) || !GetString(*spec,"resourceId",out.resourceId) ||
        !GetString(*spec,"sourceSupportPartId",source) || !GetString(*spec,"destinationSupportPartId",destination) ||
        !GetString(*spec,"title",out.title) || !GetString(*spec,"missingMessage",out.missingMessage) ||
        !GetString(*spec,"acquiredMessage",out.acquiredMessage) || !GetString(*spec,"completedMessage",out.completedMessage) || source==destination) {
        out.error="outcome_definition_invalid"; return out;
    }
    // Strip the metadata member, not only its value: the vertical structure
    // schema rejects unknown keys even when their value is null.
    std::string geometryJson="{";
    for(const auto& member:root.object) if(member.first!="functionalOutcome") {
        if(geometryJson.size()>1)geometryJson+=',';
        geometryJson+=Quote(member.first)+":"+json.substr(member.second.sourceBegin,member.second.sourceEnd-member.second.sourceBegin);
    }
    geometryJson+='}';
    const auto construction=AiCompileBoundedConstructionPlanJson(geometryJson,options);
    out.requiresHeightWorldGate=construction.valid && construction.boundaryMode=="layered_closed_unverified";
    if (!construction.valid || (!construction.topologyPreflightSatisfied && !out.requiresHeightWorldGate) || construction.planKind!="level_blockout") {
        out.error="outcome_construction_invalid"; return out;
    }
    auto bind=[&](const std::string& id,Definition& d) {
        for (const auto& p:construction.parts) if (p.partId==id) {
            if (p.traversalRole!="support" || !p.colliderRequested ||
                std::abs(p.rotationEulerRadians.x)>kEpsilon || std::abs(p.rotationEulerRadians.z)>kEpsilon ||
                p.size.x<2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth) ||
                p.size.z<2*(options.calibratedCapsuleRadius+options.calibratedSkinWidth)) return false;
            // A visit zone is the surface centre, not a caller-supplied target.
            const DirectX::XMFLOAT3 point={p.position.x,p.position.y+p.size.y*.5f,p.position.z};
            d.valid=true; d.selection=id; d.construction=construction;
            d.use.supportPartId=id; d.use.fromPartId=id; d.use.toPartId=id; d.use.route={point,point}; return true;
        }
        return false;
    };
    if (!bind(source,out.source) || !bind(destination,out.destination)) { out.error="outcome_support_invalid"; return out; }
    out.valid=true; return out;
}

AiNativeAssetInteraction::OutcomeDefinitions AiNativeAssetInteraction::CompileOutcomes(
    const std::string& json,const AiConstructionPlanCompileOptions& options){
    OutcomeDefinitions out;JsonValue root;std::string error;
    if(json.size()>kMaximumPayloadBytes||!JsonParser(json,1200).Parse(root,error)){out.error="outcome_json_invalid";return out;}
    const auto* list=root.Find("functionalOutcomes");
    if(!list){auto d=CompileOutcome(json,options);if(!d.valid)out.error=d.error;else out.items.push_back(std::move(d));return out;}
    if(root.Find("functionalOutcome")||list->type!=JsonValue::Type::Array||list->array.size()!=2){out.error="outcome_collection_invalid";return out;}
    std::string base="{";for(const auto& member:root.object)if(member.first!="functionalOutcomes"){
        if(base.size()>1)base+=',';base+=Quote(member.first)+":"+json.substr(member.second.sourceBegin,member.second.sourceEnd-member.second.sourceBegin);
    }
    std::set<std::string> ids,resources,supports;
    for(const auto& spec:list->array){
        const auto source=base+",\"functionalOutcome\":"+json.substr(spec.sourceBegin,spec.sourceEnd-spec.sourceBegin)+"}";
        auto d=CompileOutcome(source,options);
        if(!d.valid){out.error=d.error;out.items.clear();return out;}
        if(!ids.insert(d.id).second||!resources.insert(d.resourceId).second||!supports.insert(d.source.use.supportPartId).second||!supports.insert(d.destination.use.supportPartId).second){out.error="outcome_collection_identity_conflict";out.items.clear();return out;}
        for(const auto& role:std::vector<std::string>{"source","destination"}){
            const auto& endpoint=role=="source"?d.source:d.destination;bool found=false;
            for(const auto& p:endpoint.construction.parts)if(p.partId=="activity-"+d.id+"-"+role+(role=="source"?"-body":"-desk")&&p.anchorPartId==endpoint.use.supportPartId)found=true;
            if(!found){out.error="outcome_collection_object_binding_required";out.items.clear();return out;}
        }
        out.items.push_back(std::move(d));
    }
    return out;
}

AiNativeDecoratedDraft::Result AiNativeDecoratedDraft::Parse(const std::string& json) {
    auto reject=[](const char* code){ Result r; r.errorCode=code; return r; };
    if(json.size()>kMaximumPayloadBytes) return reject("decorated_payload_too_large");
    JsonValue root; std::string error,schema;
    if(!JsonParser(json).Parse(root,error)) return reject("decorated_invalid_json");
    auto keys=[](const JsonValue& v,std::initializer_list<const char*> allowed){
        if(v.type!=JsonValue::Type::Object) return false;
        for(const auto& kv:v.object){bool ok=false;for(const char* k:allowed)if(kv.first==k)ok=true;if(!ok)return false;}
        return true;
    };
    auto unit=[](float f){return std::isfinite(f)&&f>=0&&f<=1;};
    auto color=[&](const DirectX::XMFLOAT3& c){return unit(c.x)&&unit(c.y)&&unit(c.z);};
    if(!GetString(root,"schema",schema) ||
        (schema!=Schema && schema!="ai.native.partitioned_world_snapshot.v1"))
        return reject("decorated_schema_unsupported");
    const bool partitioned=schema!=Schema;
    if(!keys(root,partitioned?std::initializer_list<const char*>{"schema","capacityProfile","parts","lights"}:
        std::initializer_list<const char*>{"schema","parts","lights"})) return reject("decorated_schema_unsupported");
    std::string capacityProfile;
    if(partitioned && (!GetString(root,"capacityProfile",capacityProfile) || capacityProfile!="partitioned_world_v1"))
        return reject("partitioned_world_snapshot_capacity_profile_required");
    const size_t maximumSnapshotParts=schema==Schema?kMaximumParts:kAiPartitionedWorldMaximumGeometryParts;
    const auto* parts=root.Find("parts");const auto* lights=root.Find("lights");
    if(!parts || parts->type!=JsonValue::Type::Array || parts->array.empty() || parts->array.size()>maximumSnapshotParts ||
        !lights || lights->type!=JsonValue::Type::Array || lights->array.size()>16) return reject("decorated_counts_invalid");
    if(partitioned && parts->array.size()+lights->array.size()>256) return reject("partitioned_world_snapshot_entity_budget_exceeded");
    Result result;std::set<std::string> ids;
    for(const auto& v:parts->array){
        Part p;auto& g=p.geometry;
        if(!keys(v,{"partId","primitiveKind","position","size","rotationEulerRadians","colliderRequested","traversalRole","mesh","material"}) ||
            !GetString(v,"partId",g.partId) || !ids.insert(g.partId).second ||
            !GetString(v,"primitiveKind",g.primitiveKind) || (g.primitiveKind!="cube"&&g.primitiveKind!="static_mesh") ||
            !GetString(v,"traversalRole",g.traversalRole) ||
            (g.traversalRole!="support"&&g.traversalRole!="obstacle"&&g.traversalRole!="none") ||
            !GetFloat3(v,"position",g.position) || !InRange(g.position,kMaximumCoordinate) ||
            !GetFloat3(v,"size",g.size) || !PositiveSize(g.size) ||
            !GetFloat3(v,"rotationEulerRadians",g.rotationEulerRadians) || !InRange(g.rotationEulerRadians,6.284f))
            return reject("decorated_part_invalid");
        const auto* collider=v.Find("colliderRequested");
        if(!collider || collider->type!=JsonValue::Type::Bool) return reject("decorated_collider_required");
        g.colliderRequested=collider->boolean;
        if(g.colliderRequested!=(g.traversalRole!="none")) return reject("decorated_collider_role_mismatch");
        if(g.primitiveKind=="static_mesh"){
            const auto* m=v.Find("mesh");std::string ms;
            if(v.Find("material") || !m || !keys(*m,{"schema","assetId","path","sha256","boundsMin","boundsMax"}) ||
                !GetString(*m,"schema",ms) || ms!="static_mesh.v1" || !GetString(*m,"assetId",g.mesh.assetId) ||
                !GetString(*m,"path",g.mesh.path) || !GetString(*m,"sha256",g.mesh.sha256) ||
                !GetFloat3(*m,"boundsMin",g.mesh.boundsMin) || !GetFloat3(*m,"boundsMax",g.mesh.boundsMax)) return reject("decorated_mesh_invalid");
            const auto& path=g.mesh.path;
            if(path.size()<5 || path.substr(path.size()-4)!=".glb" || path.front()=='/' || path.find("..")!=std::string::npos ||
                path.find(':')!=std::string::npos || path.find('\\')!=std::string::npos ||
                g.mesh.sha256.size()!=64 || g.mesh.sha256.find_first_not_of("0123456789abcdef")!=std::string::npos)
                return reject("decorated_mesh_identity_invalid");
            const DirectX::XMFLOAT3 size={g.mesh.boundsMax.x-g.mesh.boundsMin.x,g.mesh.boundsMax.y-g.mesh.boundsMin.y,g.mesh.boundsMax.z-g.mesh.boundsMin.z};
            if(!InRange(g.mesh.boundsMin,kMaximumCoordinate) || !InRange(g.mesh.boundsMax,kMaximumCoordinate) ||
                !PositiveSize(size) || std::fabs(size.x-g.size.x)>.001f || std::fabs(size.y-g.size.y)>.001f ||
                std::fabs(size.z-g.size.z)>.001f ||
                !((g.traversalRole=="obstacle" && g.colliderRequested) || (g.traversalRole=="none" && !g.colliderRequested)))
                return reject("decorated_mesh_bounds_invalid");
        }else{
            const auto* m=v.Find("material");float lm=0,sv=0,alpha=0;
            if(v.Find("mesh") || !m || !keys(*m,{"baseColorLinear","roughness","metallic","alpha","lightingModel","shaderVariant"}) ||
                !GetFloat3(*m,"baseColorLinear",p.baseColorLinear) || !color(p.baseColorLinear) ||
                !GetNumber(*m,"roughness",p.roughness) || !unit(p.roughness) || !GetNumber(*m,"metallic",p.metallic) || !unit(p.metallic) ||
                !GetNumber(*m,"alpha",alpha) || alpha!=1 || !GetNumber(*m,"lightingModel",lm) || lm!=2 ||
                !GetNumber(*m,"shaderVariant",sv) || sv!=1) return reject("decorated_material_unsupported");
        }
        result.parts.push_back(p);
    }
    for(const auto& v:lights->array){
        Light l;
        if(!keys(v,{"lightId","position","colorLinear","radiusMeters","intensityRelative","fixtureVolume","castShadows"}) ||
            !GetString(v,"lightId",l.id) || !ids.insert(l.id).second || !GetFloat3(v,"position",l.position) || !InRange(l.position,kMaximumCoordinate) ||
            !GetFloat3(v,"colorLinear",l.colorLinear) || !color(l.colorLinear) ||
            !GetNumber(v,"radiusMeters",l.radiusMeters) || !std::isfinite(l.radiusMeters) || l.radiusMeters<.25f || l.radiusMeters>12 ||
            !GetNumber(v,"intensityRelative",l.intensityRelative) || !std::isfinite(l.intensityRelative) || l.intensityRelative<=0 || l.intensityRelative>100)
            return reject("decorated_light_invalid");
        if(v.Find("castShadows") && !GetBool(v,"castShadows",l.castShadows)) return reject("decorated_shadow_flag_invalid");
        if(l.castShadows && !v.Find("fixtureVolume")) return reject("decorated_shadow_fixture_required");
        if(const auto* f=v.Find("fixtureVolume")) {
            auto& volume=l.fixtureVolume;volume.enabled=true;
            std::string occlusionProfile;
            const bool exact=f->Find("occlusionProfile")!=nullptr;
            if(exact && (!GetString(*f,"occlusionProfile",occlusionProfile) || occlusionProfile!="exact_box_bvh_v1"))
                return reject("decorated_fixture_occlusion_profile_unsupported");
            if(exact)volume.occlusionProfile=1;
            const auto* blockers=f->Find("blockers");
            if(!keys(*f,exact?std::initializer_list<const char*>{"roomMin","roomMax","blockers","receiverBoxes","occlusionProfile","receiverBindings"}:
                std::initializer_list<const char*>{"roomMin","roomMax","blockers","receiverBoxes"}) || !GetFloat3(*f,"roomMin",volume.room.minimum) ||
                !GetFloat3(*f,"roomMax",volume.room.maximum) || !InRange(volume.room.minimum,kMaximumCoordinate) ||
                !InRange(volume.room.maximum,kMaximumCoordinate) || !AiNativeFixtureLighting::Contains(volume.room,l.position,.02f) ||
                !blockers || blockers->type!=JsonValue::Type::Array || blockers->array.empty() ||
                blockers->array.size()>(exact?AiNativeFixtureLighting::MaxExactBlockers:AiNativeFixtureLighting::MaxBlockers))
                return reject("decorated_fixture_volume_invalid");
            const auto* receiverBindings=f->Find("receiverBindings");
            if(exact && (!f->Find("receiverBoxes") || !receiverBindings || receiverBindings->type!=JsonValue::Type::Array))
                return reject("decorated_fixture_receiver_bindings_required");
            if(const auto* receivers=f->Find("receiverBoxes")) {
                if(receivers->type!=JsonValue::Type::Array || receivers->array.empty() ||
                    receivers->array.size()>AiNativeFixtureLighting::MaxReceiverBoxes)return reject("decorated_fixture_receivers_invalid");
                if(exact && receiverBindings->array.size()!=receivers->array.size())return reject("decorated_fixture_receiver_bindings_invalid");
                for(const auto& box:receivers->array) {
                    AiNativeFixtureLighting::Box b;
                    if(!keys(box,{"min","max"}) || !GetFloat3(box,"min",b.minimum) || !GetFloat3(box,"max",b.maximum) ||
                        !InRange(b.minimum,kMaximumCoordinate) || !InRange(b.maximum,kMaximumCoordinate) || !AiNativeFixtureLighting::IsFiniteReceiverBox(b))
                        return reject("decorated_fixture_receiver_invalid");
                    // Restored snapshots prove geometry, not semantic room identity.
                    // Each receiver must be exactly derivable from real snapshot
                    // support/ceiling slabs; a caller box cannot fill a stair hole.
                    auto axis=[](const AiConstructionResolvedPart& p){return std::fabs(p.rotationEulerRadians.x)<.00001f &&
                        std::fabs(p.rotationEulerRadians.y)<.00001f && std::fabs(p.rotationEulerRadians.z)<.00001f;};
                    std::string supportId,ceilingId;
                    if(exact) {
                        const auto& binding=receiverBindings->array[volume.receiverCount];
                        if(!keys(binding,{"supportPartId","ceilingPartId"}) || !GetString(binding,"supportPartId",supportId) ||
                            !GetString(binding,"ceilingPartId",ceilingId) || supportId==ceilingId)
                            return reject("decorated_fixture_receiver_binding_invalid");
                    }
                    bool matched=false;
                    for(const auto& support:result.parts) {
                        const auto& s=support.geometry;
                        if(exact && s.partId!=supportId)continue;
                        if(s.primitiveKind!="cube" || !s.colliderRequested || s.traversalRole!="support" || !axis(s) ||
                            std::fabs(s.position.y+s.size.y*.5f-b.minimum.y)>.00001f)continue;
                        for(const auto& cap:result.parts) {
                            const auto& c=cap.geometry;
                            if(exact && c.partId!=ceilingId)continue;
                            if(&cap==&support || c.primitiveKind!="cube" || !axis(c) ||
                                std::fabs(c.position.y-c.size.y*.5f-b.maximum.y)>.00001f)continue;
                            if(exact) {
                                matched=s.position.y+s.size.y*.5f==b.minimum.y && c.position.y-c.size.y*.5f==b.maximum.y &&
                                    (std::max)(s.position.x-s.size.x*.5f,c.position.x-c.size.x*.5f)==b.minimum.x &&
                                    (std::min)(s.position.x+s.size.x*.5f,c.position.x+c.size.x*.5f)==b.maximum.x &&
                                    (std::max)(s.position.z-s.size.z*.5f,c.position.z-c.size.z*.5f)==b.minimum.z &&
                                    (std::min)(s.position.z+s.size.z*.5f,c.position.z+c.size.z*.5f)==b.maximum.z;
                                continue;
                            }
                            if(std::fabs((std::max)(s.position.x-s.size.x*.5f,c.position.x-c.size.x*.5f)-b.minimum.x)<.00001f &&
                                std::fabs((std::min)(s.position.x+s.size.x*.5f,c.position.x+c.size.x*.5f)-b.maximum.x)<.00001f &&
                                std::fabs((std::max)(s.position.z-s.size.z*.5f,c.position.z-c.size.z*.5f)-b.minimum.z)<.00001f &&
                                std::fabs((std::min)(s.position.z+s.size.z*.5f,c.position.z+c.size.z*.5f)-b.maximum.z)<.00001f)matched=true;
                        }
                    }
                    if(!matched)return reject("decorated_fixture_receiver_not_native_geometry");
                    volume.receivers[volume.receiverCount++]=b;
                    if(exact) {volume.receiverFloorPartIds.push_back(supportId);volume.receiverCeilingPartIds.push_back(ceilingId);}
                }
            }
            if(!AiNativeFixtureLighting::ValidateReceiverRegion(volume) || !AiNativeFixtureLighting::ContainsReceiver(volume,l.position))
                return reject("decorated_fixture_receiver_union_invalid");
            for(const auto& box:blockers->array) {
                AiNativeFixtureLighting::Box b;
                std::string blockerId;
                if(!keys(box,exact?std::initializer_list<const char*>{"min","max","partId"}:std::initializer_list<const char*>{"min","max"}) ||
                    (exact && !GetString(box,"partId",blockerId)) || !GetFloat3(box,"min",b.minimum) || !GetFloat3(box,"max",b.maximum) ||
                    !InRange(b.minimum,kMaximumCoordinate) || !InRange(b.maximum,kMaximumCoordinate) ||
                    b.minimum.x>=b.maximum.x || b.minimum.y>=b.maximum.y || b.minimum.z>=b.maximum.z)
                    return reject("decorated_fixture_blocker_invalid");
                bool matches=false;
                for(const auto& part:result.parts) {const auto& g=part.geometry;
                    if(exact && (g.partId!=blockerId || std::fabs(g.rotationEulerRadians.x)>=.00001f ||
                        std::fabs(g.rotationEulerRadians.y)>=.00001f || std::fabs(g.rotationEulerRadians.z)>=.00001f))continue;
                    if(g.primitiveKind!="cube"||!g.colliderRequested)continue;
                    if(exact) {
                        matches=g.position.x-g.size.x*.5f==b.minimum.x && g.position.x+g.size.x*.5f==b.maximum.x &&
                            g.position.y-g.size.y*.5f==b.minimum.y && g.position.y+g.size.y*.5f==b.maximum.y &&
                            g.position.z-g.size.z*.5f==b.minimum.z && g.position.z+g.size.z*.5f==b.maximum.z;
                        if(matches)break;
                        continue;
                    }
                    if(std::fabs(g.position.x-g.size.x*.5f-b.minimum.x)<.001f && std::fabs(g.position.x+g.size.x*.5f-b.maximum.x)<.001f &&
                       std::fabs(g.position.y-g.size.y*.5f-b.minimum.y)<.001f && std::fabs(g.position.y+g.size.y*.5f-b.maximum.y)<.001f &&
                       std::fabs(g.position.z-g.size.z*.5f-b.minimum.z)<.001f && std::fabs(g.position.z+g.size.z*.5f-b.maximum.z)<.001f) matches=true;}
                if(!matches)return reject("decorated_fixture_blocker_not_native_geometry");
                if(exact) {
                    if(AiNativeFixtureLighting::Contains(b,l.position,.001f))return reject("decorated_fixture_inside_occluder");
                    if(std::find(volume.blockerPartIds.begin(),volume.blockerPartIds.end(),blockerId)!=volume.blockerPartIds.end())
                        return reject("decorated_fixture_blocker_duplicate");
                    volume.exactBlockers.push_back(b);volume.blockerPartIds.push_back(blockerId);++volume.blockerCount;
                }else volume.blockers[volume.blockerCount++]=b;
            }
            if(exact) {
                // A saved new-profile volume is not permission to omit a solid.
                // Its only exemptions are the actual floor/cap identities whose
                // native intersections proved the exact receiver union above.
                std::set<std::string> envelopeIds(volume.receiverFloorPartIds.begin(),volume.receiverFloorPartIds.end());
                envelopeIds.insert(volume.receiverCeilingPartIds.begin(),volume.receiverCeilingPartIds.end());
                std::set<std::string> expected;
                for(const auto& part:result.parts) {
                    const auto& g=part.geometry;
                    if(!g.colliderRequested || g.primitiveKind=="static_mesh" || envelopeIds.count(g.partId))continue;
                    const bool axis=std::fabs(g.rotationEulerRadians.x)<.00001f && std::fabs(g.rotationEulerRadians.y)<.00001f &&
                        std::fabs(g.rotationEulerRadians.z)<.00001f;
                    const float radius=.5f*std::sqrt(g.size.x*g.size.x+g.size.y*g.size.y+g.size.z*g.size.z);
                    const AiNativeFixtureLighting::Box b=axis?AiNativeFixtureLighting::Box{
                        {g.position.x-g.size.x*.5f,g.position.y-g.size.y*.5f,g.position.z-g.size.z*.5f},
                        {g.position.x+g.size.x*.5f,g.position.y+g.size.y*.5f,g.position.z+g.size.z*.5f}}:
                        AiNativeFixtureLighting::Box{{g.position.x-radius,g.position.y-radius,g.position.z-radius},
                            {g.position.x+radius,g.position.y+radius,g.position.z+radius}};
                    if(b.maximum.x<volume.room.minimum.x || b.minimum.x>volume.room.maximum.x ||
                        b.maximum.y<volume.room.minimum.y || b.minimum.y>volume.room.maximum.y ||
                        b.maximum.z<volume.room.minimum.z || b.minimum.z>volume.room.maximum.z)continue;
                    if(!axis)return reject("decorated_fixture_occluder_unsupported");
                    expected.insert(g.partId);
                }
                if(expected.size()!=volume.blockerPartIds.size() ||
                    std::any_of(volume.blockerPartIds.begin(),volume.blockerPartIds.end(),[&](const std::string& id){return !expected.count(id);}))
                    return reject("decorated_fixture_blockers_incomplete");
                if(!AiNativeFixtureLighting::BuildVolumeBvh(volume))return reject("decorated_fixture_bvh_invalid");
            }
        }
        result.lights.push_back(l);
        if(std::count_if(result.lights.begin(),result.lights.end(),[](const auto& light){return light.castShadows;})>2)
            return reject("decorated_shadow_budget_exceeded");
    }
    // Rebuild derived lighting from validated native-equivalent snapshot parts.
    // The snapshot never accepts freely authored irradiance/cache coefficients.
    for(auto& l:result.lights) if(l.fixtureVolume.enabled) {
        std::vector<AiNativeDiffuseBounce::Surface> reflectors;
        for(const auto& p:result.parts) {
            const auto& g=p.geometry;
            const AiNativeFixtureLighting::Box b{{g.position.x-g.size.x*.5f,g.position.y-g.size.y*.5f,g.position.z-g.size.z*.5f},
                {g.position.x+g.size.x*.5f,g.position.y+g.size.y*.5f,g.position.z+g.size.z*.5f}};
            const bool axis=std::fabs(g.rotationEulerRadians.x)<.00001f && std::fabs(g.rotationEulerRadians.y)<.00001f && std::fabs(g.rotationEulerRadians.z)<.00001f;
            if(AiNativeRoomBounceBinding::Select(l.fixtureVolume,b,g.colliderRequested,axis,g.primitiveKind=="cube"))
                reflectors.push_back(AiNativeRoomBounceBinding::Surface(b,p.baseColorLinear,p.metallic));
        }
        AiNativeRoomBounceBinding::Store(l.fixtureVolume,l.position,l.colorLinear,l.intensityRelative,l.radiusMeters,reflectors);
    }
    result.valid=true;return result;
}

bool AiReadManualTerrainRouteSpawnJson(const std::string& json, const std::string& terrainSha256,
    DirectX::XMFLOAT3& foot, float& yaw, std::string& error) {
    auto reject=[&](const char* code){error=code;return false;};
    if(json.size()>256*1024) return reject("manual_route_payload_too_large");
    JsonValue root; std::string schema;
    if(!JsonParser(json,4096).Parse(root,error)||!GetString(root,"schema",schema)||
        schema!="ai.native.outdoor_world_verification_route.v1")return reject("manual_route_schema_invalid");
    const auto* points=root.Find("points");
    if(!points||points->type!=JsonValue::Type::Array||points->array.size()<2||points->array.size()>2048)
        return reject("manual_route_points_invalid");
    DirectX::XMFLOAT3 next{};std::string sha,kind,phase;
    const auto& start=points->array[0];
    if(!GetFloat3(start,"point",foot)||!GetFloat3(points->array[1],"point",next)||
        !GetString(start,"terrainSourceSha256",sha)||sha!=terrainSha256||
        !GetString(start,"supportKind",kind)||kind!="terrain_heightfield"||
        !GetString(start,"phase",phase)||phase!="road")return reject("manual_route_source_start_unbound");
    for(const auto& v:{foot,next})if(!std::isfinite(v.x)||!std::isfinite(v.y)||!std::isfinite(v.z)||
        std::fabs(v.x)>10000||std::fabs(v.y)>10000||std::fabs(v.z)>10000)return reject("manual_route_start_invalid");
    const float dx=next.x-foot.x,dz=next.z-foot.z;
    if(dx*dx+dz*dz<.0001f)return reject("manual_route_start_heading_missing");
    yaw=std::atan2(dx,dz);error.clear();return true;
}

AiNativeRoomAppearance::Result AiNativeRoomAppearance::CompileProgram(
    const std::string& json,const std::vector<Target>& targets,uint64_t revision,unsigned slots) {
    auto reject=[](const char* code){Result r;r.errorCode=code;return r;};
    if(json.size()>64*1024)return reject("appearance_program_too_large");
    JsonValue root;std::string error,schema;
    if(!JsonParser(json,4096).Parse(root,error)||!GetString(root,"schema",schema)||
        schema!="ai.native.room_appearance_program.v1")return reject("appearance_program_invalid");
    std::string occlusionProfile;
    const bool exact=root.Find("fixtureOcclusionProfile")!=nullptr;
    if(exact && (!GetString(root,"fixtureOcclusionProfile",occlusionProfile) || occlusionProfile!="exact_box_bvh_v1"))
        return reject("appearance_fixture_occlusion_profile_unsupported");
    const auto* rooms=root.Find("rooms");
    if(!rooms||rooms->type!=JsonValue::Type::Array||rooms->array.size()>128)return reject("appearance_program_rooms_invalid");
    auto quote=[](const std::string& value){std::string out="\"";for(unsigned char c:value){
        if(c=='\"'||c=='\\')out+='\\';if(c<32)return std::string();out+=char(c);
    }return out+'\"';};
    std::map<std::string,const Target*> byId;
    for(const auto& t:targets)if(t.bindingIdentity.empty()||!byId.emplace(t.part.partId,&t).second)
        return reject("appearance_native_target_ambiguous");
    auto keys=[](const JsonValue& v,std::initializer_list<const char*> allowed){
        if(v.type!=JsonValue::Type::Object)return false;
        for(const auto& kv:v.object){bool found=false;for(const char* key:allowed)if(kv.first==key)found=true;
            if(!found)return false;}
        return true;
    };
    // A material recipe contains no entity IDs or transforms. Bind the full
    // exact manifest against native room ownership before lowering any edit.
    // In particular, a stair's upper opening guards belong to its upper room,
    // not to every room that happens to protect the same connection.
    std::ostringstream surfaceRequest;surfaceRequest.precision(9);
    size_t surfaceCount=0;std::set<std::string> roomIds, visualMeshIds;
    std::vector<StructuralVisualGroup> visualGroups;
    for(const auto& room:rooms->array){
        std::string id;if(!GetString(room,"roomId",id)||!roomIds.insert(id).second)
            return reject("appearance_program_room_ambiguous");
        const auto* visuals=room.Find("structuralVisuals");
        const auto* structural=room.Find("structuralMaterials");
        if(!structural){if(visuals)return reject("appearance_structural_visual_materials_required");continue;}
        std::string structuralSchema,scope;
        if(!keys(*structural,{"schema","scope","roles","targets"}) ||
            !GetString(*structural,"schema",structuralSchema)||structuralSchema!=StructuralMaterialsSchema ||
            !GetString(*structural,"scope",scope)||scope!=StructuralMaterialsScope)
            return reject("appearance_structural_schema_unsupported");
        const auto* roles=structural->Find("roles");const auto* manifest=structural->Find("targets");
        if(!roles||roles->type!=JsonValue::Type::Object||roles->object.size()!=4 ||
            !roles->Find("stair_tread")||!roles->Find("stair_landing")||!roles->Find("stair_side_guard")||!roles->Find("opening_guard"))
            return reject("appearance_structural_roles_invalid");
        if(!manifest||manifest->type!=JsonValue::Type::Array||manifest->array.empty()||manifest->array.size()>kAiConstructionMaximumParts)
            return reject("appearance_structural_targets_invalid");
        for(const auto& role:roles->object){
            if(!IsStructuralMaterialRole(role.first)||!keys(role.second,{"baseColorLinear","roughness","metallic"}))
                return reject("appearance_structural_role_unsupported");
            DirectX::XMFLOAT3 color{};float roughness=0,metallic=0;
            const auto unit=[](float f){return std::isfinite(f)&&f>=0&&f<=1;};
            if(!GetFloat3(role.second,"baseColorLinear",color)||!unit(color.x)||!unit(color.y)||!unit(color.z)||
                !GetNumber(role.second,"roughness",roughness)||!unit(roughness)||
                !GetNumber(role.second,"metallic",metallic)||!unit(metallic))
                return reject("appearance_material_invalid");
        }
        bool ownerExists=false;std::map<std::string,const Target*> expected;
        for(const auto& t:targets)if(t.roomId==id){
            ownerExists=ownerExists||!t.levelId.empty();
            if(roles->Find(t.part.semanticRole.c_str())){
                if(t.part.partId.empty()||t.levelId.empty()||t.sourceId.empty())
                    return reject("appearance_structural_native_source_required");
                expected.emplace(t.part.partId,&t);
            }
        }
        if(!ownerExists)return reject("appearance_structural_owner_missing");
        if(expected.size()!=manifest->array.size())return reject("appearance_structural_target_set_mismatch");
        std::set<std::string> seen;
        for(const auto& entry:manifest->array){
            std::string partId,role,roomId,levelId,sourceId;
            if(!keys(entry,{"partId","semanticRole","roomId","levelId","sourceId"}) ||
                !GetString(entry,"partId",partId)||!GetString(entry,"semanticRole",role)||
                !GetString(entry,"roomId",roomId)||!GetString(entry,"levelId",levelId)||!GetString(entry,"sourceId",sourceId))
                return reject("appearance_structural_target_binding_invalid");
            const auto found=expected.find(partId);
            if(found==expected.end()||!seen.insert(partId).second)return reject("appearance_structural_target_set_mismatch");
            const auto& t=*found->second;
            if(role!=t.part.semanticRole||roomId!=t.roomId||levelId!=t.levelId||sourceId!=t.sourceId)
                return reject("appearance_structural_target_binding_stale");
        }
        if(visuals){
            std::string visualSchema,digest;
            if(!keys(*visuals,{"schema","sourceGeometryDigest","groups"})||
                !GetString(*visuals,"schema",visualSchema)||visualSchema!=StructuralVisualsSchema||
                !GetString(*visuals,"sourceGeometryDigest",digest)||digest.size()!=64||
                !std::all_of(digest.begin(),digest.end(),[](char c){return (c>='0'&&c<='9')||(c>='a'&&c<='f');}))
                return reject("appearance_structural_visual_schema_invalid");
            const auto* groups=visuals->Find("groups");
            if(!groups||groups->type!=JsonValue::Type::Array||groups->array.empty()||
                groups->array.size()>kAiConstructionMaximumParts)
                return reject("appearance_structural_visual_groups_invalid");
            std::set<std::string> visualTargets;
            auto near3=[](const DirectX::XMFLOAT3& a,const DirectX::XMFLOAT3& b){
                return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z)&&
                    std::fabs(a.x-b.x)<=.0005f&&std::fabs(a.y-b.y)<=.0005f&&std::fabs(a.z-b.z)<=.0005f;
            };
            for(const auto& group:groups->array){
                StructuralVisualGroup candidate;candidate.sourceGeometryDigest=digest;
                const auto* entries=group.Find("targets");
                if(!keys(group,{"replacementPartId","targets"})||!GetString(group,"replacementPartId",candidate.replacementPartId)||
                    !entries||entries->type!=JsonValue::Type::Array||entries->array.empty()||
                    entries->array.size()>kAiConstructionMaximumParts||
                    !visualMeshIds.insert(candidate.replacementPartId).second||visualGroups.size()>=kAiConstructionMaximumParts)
                    return reject("appearance_structural_visual_group_invalid");
                const Target* first=nullptr;
                DirectX::XMFLOAT3 lo{},hi{};
                for(const auto& entry:entries->array){
                    StructuralVisualTarget tuple;
                    if(!keys(entry,{"partId","semanticRole","roomId","levelId","sourceId"})||
                        !GetString(entry,"partId",tuple.partId)||!GetString(entry,"semanticRole",tuple.semanticRole)||
                        !GetString(entry,"roomId",tuple.roomId)||!GetString(entry,"levelId",tuple.levelId)||!GetString(entry,"sourceId",tuple.sourceId))
                        return reject("appearance_structural_visual_target_invalid");
                    const auto found=expected.find(tuple.partId);
                    if(found==expected.end()||!visualTargets.insert(tuple.partId).second)
                        return reject("appearance_structural_visual_target_set_mismatch");
                    const auto& native=*found->second;const auto& p=native.part;
                    if(tuple.semanticRole!=p.semanticRole||tuple.roomId!=native.roomId||tuple.levelId!=native.levelId||tuple.sourceId!=native.sourceId)
                        return reject("appearance_structural_visual_target_stale");
                    if((p.primitiveKind!="box"&&p.primitiveKind!="cube")||!p.colliderRequested||
                        !PositiveSize(p.size)||!std::isfinite(p.position.x)||!std::isfinite(p.position.y)||!std::isfinite(p.position.z)||
                        !RotationIsZero(p.rotationEulerRadians))
                        return reject("appearance_structural_visual_native_geometry_invalid");
                    const DirectX::XMFLOAT3 a{p.position.x-p.size.x*.5f,p.position.y-p.size.y*.5f,p.position.z-p.size.z*.5f};
                    const DirectX::XMFLOAT3 b{p.position.x+p.size.x*.5f,p.position.y+p.size.y*.5f,p.position.z+p.size.z*.5f};
                    if(!first){first=&native;lo=a;hi=b;}
                    else{
                        if(native.roomId!=first->roomId||native.levelId!=first->levelId||native.sourceId!=first->sourceId||p.semanticRole!=first->part.semanticRole)
                            return reject("appearance_structural_visual_group_owner_mixed");
                        lo={(std::min)(lo.x,a.x),(std::min)(lo.y,a.y),(std::min)(lo.z,a.z)};
                        hi={(std::max)(hi.x,b.x),(std::max)(hi.y,b.y),(std::max)(hi.z,b.z)};
                    }
                    candidate.targets.push_back(std::move(tuple));
                }
                size_t completeCount=0;
                for(const auto& item:expected){const auto& t=*item.second;
                    if(t.roomId==first->roomId&&t.levelId==first->levelId&&t.sourceId==first->sourceId&&t.part.semanticRole==first->part.semanticRole)++completeCount;
                }
                if(completeCount!=candidate.targets.size())return reject("appearance_structural_visual_group_incomplete");
                const auto replacement=byId.find(candidate.replacementPartId);
                if(replacement==byId.end())return reject("appearance_structural_visual_replacement_missing");
                const auto& p=replacement->second->part;
                const DirectX::XMFLOAT3 size{hi.x-lo.x,hi.y-lo.y,hi.z-lo.z},pivot{(lo.x+hi.x)*.5f,(lo.y+hi.y)*.5f,(lo.z+hi.z)*.5f};
                if(p.semanticRole!="structural_visual"||p.primitiveKind!="static_mesh"||p.relation!="offset_from"||
                    p.anchorPartId!=first->part.partId||p.colliderRequested||p.collisionPolicy!="visual_only"||p.traversalRole!="none"||
                    !RotationIsZero(p.rotationEulerRadians)||!near3(p.size,size)||!near3(p.position,pivot)||
                    !near3(p.mesh.boundsMin,{-size.x*.5f,0,-size.z*.5f})||!near3(p.mesh.boundsMax,{size.x*.5f,size.y,size.z*.5f})||
                    p.mesh.assetId.empty()||p.mesh.path.empty()||p.mesh.sha256.size()!=64)
                    return reject("appearance_structural_visual_replacement_invalid");
                visualGroups.push_back(std::move(candidate));
            }
            if(visualTargets.size()!=expected.size())return reject("appearance_structural_visual_complete_target_set_required");
        }
        for(const auto& item:expected){const auto& t=*item.second;const auto* material=roles->Find(t.part.semanticRole.c_str());
            if(++surfaceCount>kAiConstructionMaximumParts)return reject("appearance_structural_surface_budget_exceeded");
            if(surfaceCount>1)surfaceRequest<<',';
            surfaceRequest<<"{\"partId\":"<<quote(t.part.partId)<<",\"bindingIdentity\":"<<quote(t.bindingIdentity)
                <<",\"semanticRole\":"<<quote(t.part.semanticRole)<<",\"roomId\":"<<quote(t.roomId)
                <<",\"levelId\":"<<quote(t.levelId)<<",\"sourceId\":"<<quote(t.sourceId);
            for(const auto& kv:material->object)surfaceRequest<<','<<quote(kv.first)<<':'
                <<json.substr(kv.second.sourceBegin,kv.second.sourceEnd-kv.second.sourceBegin);
            surfaceRequest<<'}';
        }
    }
    for(const auto& t:targets)if(t.part.semanticRole=="structural_visual"&&!visualMeshIds.count(t.part.partId))
        return reject("appearance_structural_visual_orphan_replacement");
    auto bottom=[](const Target& t){return t.part.position.y-t.part.size.y*.5f;};
    auto top=[](const Target& t){return t.part.position.y+t.part.size.y*.5f;};
    auto capOverlaps=[&](const Target& floor,const Target& cap){
        if(cap.roomId.empty()||!cap.part.colliderRequested||
            (cap.part.semanticRole!="floor_slab"&&cap.part.semanticRole!="roof_slab")||bottom(cap)<=top(floor)+.002f)return false;
        if(cap.part.semanticRole=="roof_slab"&&cap.roomId!=floor.roomId)return false;
        return (std::min)(floor.part.position.x+floor.part.size.x*.5f,cap.part.position.x+cap.part.size.x*.5f)>
                (std::max)(floor.part.position.x-floor.part.size.x*.5f,cap.part.position.x-cap.part.size.x*.5f)&&
            (std::min)(floor.part.position.z+floor.part.size.z*.5f,cap.part.position.z+cap.part.size.z*.5f)>
                (std::max)(floor.part.position.z-floor.part.size.z*.5f,cap.part.position.z-cap.part.size.z*.5f);
    };
    std::ostringstream request;request.precision(9);
    request<<"{\"schema\":\"ai.native.room_appearance.v1\",\"expectedDocumentRevision\":"<<revision;
    if(exact)request<<",\"fixtureOcclusionProfile\":\"exact_box_bvh_v1\"";
    request<<",\"surfaces\":["<<surfaceRequest.str()<<"],\"lights\":[";
    size_t lightCount=0;
    for(const auto& room:rooms->array){
        std::string id;GetString(room,"roomId",id); // already admitted, including uniqueness
        const auto* lights=room.Find("lights");
        if(!lights||lights->type!=JsonValue::Type::Array)return reject("appearance_program_lights_invalid");
        if(lights->array.empty())continue;
        std::vector<const Target*> floors;
        for(const auto& t:targets)if(t.roomId==id&&t.part.semanticRole=="floor_slab"){
            floors.push_back(&t);
        }
        if(floors.empty()||floors.size()>AiNativeFixtureLighting::MaxReceiverBoxes)return reject("appearance_program_native_supports_invalid");
        // Bind actual intersections on the nearest cap plane for this room.
        // Upper floors sliced around a stair hole are several real caps, not
        // one cap containing the whole lower floor. A higher roof may not fill
        // that hole; Compile still owns same-height/disjoint-domain admission.
        float capPlane=10001.f;
        for(const auto* floor:floors)for(const auto& cap:targets)if(capOverlaps(*floor,cap))
            capPlane=(std::min)(capPlane,bottom(cap));
        std::vector<std::pair<const Target*,const Target*>> patches;
        for(const auto* floor:floors)for(const auto& cap:targets)if(capOverlaps(*floor,cap)&&std::fabs(bottom(cap)-capPlane)<=.002f)
            patches.emplace_back(floor,&cap);
        if(patches.empty())return reject("appearance_program_native_cap_not_unique");
        if(patches.size()>AiNativeFixtureLighting::MaxReceiverBoxes)return reject("appearance_receiver_patches_invalid");
        for(const auto& light:lights->array){
            std::string anchorId;if(!GetString(light,"anchorPartId",anchorId))return reject("appearance_program_fixture_anchor_missing");
            const auto anchorIt=byId.find(anchorId);if(anchorIt==byId.end())return reject("appearance_program_fixture_anchor_missing");
            const auto* anchor=anchorIt->second;
            const auto supportIt=std::find_if(floors.begin(),floors.end(),[&](const Target* floor){return floor->part.partId==anchor->part.anchorPartId;});
            if(supportIt==floors.end())return reject("appearance_program_fixture_wrong_room");
            const auto* support=*supportIt;const Target* cap=nullptr;
            for(const auto& patch:patches)if(patch.first==support){const auto* c=patch.second;
                if(std::fabs(anchor->part.position.x-c->part.position.x)+anchor->part.size.x*.5f>c->part.size.x*.5f+.00001f||
                    std::fabs(anchor->part.position.z-c->part.position.z)+anchor->part.size.z*.5f>c->part.size.z*.5f+.00001f)continue;
                if(cap)return reject("appearance_program_fixture_cap_not_unique");cap=c;
            }
            if(!cap)return reject("appearance_program_fixture_cap_not_unique");
            if(++lightCount>16)return reject("appearance_light_budget_exceeded");
            if(lightCount>1)request<<',';request<<'{';bool first=true;
            for(const auto& kv:light.object){
                // Compiler below is the authoritative whitelist for all design fields.
                if(!first)request<<',';first=false;
                request<<quote(kv.first)<<':'<<json.substr(kv.second.sourceBegin,kv.second.sourceEnd-kv.second.sourceBegin);
            }
            auto bind=[&](const char* key,const std::string& value){request<<','<<quote(key)<<':'<<quote(value);};
            bind("anchorBindingIdentity",anchor->bindingIdentity);
            bind("supportPartId",support->part.partId);bind("supportBindingIdentity",support->bindingIdentity);
            bind("ceilingPartId",cap->part.partId);bind("ceilingBindingIdentity",cap->bindingIdentity);
            // The publisher product lane always emits an explicit native
            // receiver domain, including a one-floor room. Keep Compile's
            // legacy zero-count single-box contract only for old callers.
            {request<<",\"receiverPatches\":[";size_t n=0;
                for(const auto& patch:patches){if(n++)request<<',';const auto* floor=patch.first;const auto* ceiling=patch.second;
                    request<<"{\"supportPartId\":"<<quote(floor->part.partId)<<",\"supportBindingIdentity\":"<<quote(floor->bindingIdentity)
                        <<",\"ceilingPartId\":"<<quote(ceiling->part.partId)<<",\"ceilingBindingIdentity\":"<<quote(ceiling->bindingIdentity)<<'}';
                }request<<']';
            }request<<'}';
        }
    }
    if(!lightCount&&!surfaceCount){Result empty;empty.valid=true;return empty;}
    request<<"]}";auto result=Compile(request.str(),targets,revision,slots);
    if(result.valid)result.structuralVisuals=std::move(visualGroups);
    return result;
}

AiNativeRoomAppearance::Result AiNativeRoomAppearance::Compile(
    const std::string& json, const std::vector<Target>& targets,
    uint64_t revision, unsigned availableSlots) {
    auto reject=[](const char* code){Result r; r.errorCode=code; return r;};
    if(json.size()>64*1024) return reject("appearance_payload_too_large");
    JsonValue root; std::string error;
    if(!JsonParser(json).Parse(root,error)) return reject("appearance_invalid_json");
    auto keys=[](const JsonValue& v, std::initializer_list<const char*> allowed){
        if(v.type!=JsonValue::Type::Object) return false;
        for(const auto& kv:v.object) {
            bool found=false; for(const char* k:allowed) if(kv.first==k) found=true;
            if(!found) return false;
        }
        return true;
    };
    std::string schema;
    if(!keys(root,{"schema","expectedDocumentRevision","surfaces","lights","fixtureOcclusionProfile"}) ||
        !GetString(root,"schema",schema) || schema!=Schema) return reject("appearance_schema_unsupported");
    std::string occlusionProfile;
    const bool exact=root.Find("fixtureOcclusionProfile")!=nullptr;
    if(exact && (!GetString(root,"fixtureOcclusionProfile",occlusionProfile) || occlusionProfile!="exact_box_bvh_v1"))
        return reject("appearance_fixture_occlusion_profile_unsupported");
    if(exact && targets.size()>AiNativeFixtureLighting::MaxExactBlockers)
        return reject("appearance_fixture_native_part_budget");
    const auto* rev=root.Find("expectedDocumentRevision");
    if(!rev || rev->type!=JsonValue::Type::Number || rev->number<0 ||
        rev->number>9007199254740991.0 || std::floor(rev->number)!=rev->number ||
        rev->number!=double(revision)) return reject("appearance_stale_document");
    const auto* surfaces=root.Find("surfaces"); const auto* lights=root.Find("lights");
    if(!surfaces || !lights || surfaces->type!=JsonValue::Type::Array || lights->type!=JsonValue::Type::Array ||
        surfaces->array.size()>kAiConstructionMaximumParts || lights->array.size()>16 ||
        (surfaces->array.empty() && lights->array.empty())) return reject("appearance_batch_invalid");
    if(lights->array.size()>availableSlots) return reject("appearance_light_budget_exceeded");
    std::map<std::string,const Target*> live;
    for(const auto& t:targets) if(t.bindingIdentity.empty() || !live.emplace(t.part.partId,&t).second)
        return reject("appearance_native_target_ambiguous");
    auto bind=[&](const JsonValue& v,const char* idKey,const char* bindingKey)->const Target*{
        std::string id,identity;
        if(!GetString(v,idKey,id) || !GetString(v,bindingKey,identity)) return nullptr;
        auto it=live.find(id); return it!=live.end() && it->second->bindingIdentity==identity?it->second:nullptr;
    };
    auto unit=[](float f){return std::isfinite(f) && f>=0 && f<=1;};
    auto color=[&](const DirectX::XMFLOAT3& v){return unit(v.x)&&unit(v.y)&&unit(v.z);};
    auto axisAligned=[](const AiConstructionResolvedPart& p){return
        std::fabs(p.rotationEulerRadians.x)<.00001f && std::fabs(p.rotationEulerRadians.y)<.00001f &&
        std::fabs(p.rotationEulerRadians.z)<.00001f;};
    Result out; std::set<std::string> changed,lightIds;
    for(const auto& v:surfaces->array) {
        if(!keys(v,{"partId","bindingIdentity","baseColorLinear","roughness","metallic",
            "semanticRole","roomId","levelId","sourceId"}))
            return reject("appearance_surface_field_unsupported");
        const auto* t=bind(v,"partId","bindingIdentity");
        if(!t) return reject("appearance_surface_binding_stale");
        if(!t->primitiveMaterialWritable || t->part.primitiveKind=="static_mesh")
            return reject("appearance_surface_material_unsupported");
        if(!changed.insert(t->part.partId).second) return reject("appearance_duplicate_surface");
        Surface s; s.partId=t->part.partId;
        const bool structural=v.Find("semanticRole")||v.Find("roomId")||v.Find("levelId")||v.Find("sourceId");
        if(structural){
            if(!GetString(v,"semanticRole",s.semanticRole)||!GetString(v,"roomId",s.roomId)||
                !GetString(v,"levelId",s.levelId)||!GetString(v,"sourceId",s.sourceId)||
                !IsStructuralMaterialRole(s.semanticRole)||s.roomId.empty()||s.levelId.empty()||s.sourceId.empty()||
                s.semanticRole!=t->part.semanticRole||s.roomId!=t->roomId||s.levelId!=t->levelId||s.sourceId!=t->sourceId)
                return reject("appearance_structural_surface_binding_stale");
            if(t->part.primitiveKind!="box"&&t->part.primitiveKind!="cube")
                return reject("appearance_surface_material_unsupported");
        }
        if(!GetFloat3(v,"baseColorLinear",s.baseColorLinear) || !color(s.baseColorLinear) ||
            !GetNumber(v,"roughness",s.roughness) || !unit(s.roughness) ||
            !GetNumber(v,"metallic",s.metallic) || !unit(s.metallic)) return reject("appearance_material_invalid");
        out.surfaces.push_back(s);
    }
    for(const auto& v:lights->array) {
        if(!keys(v,{"lightId","anchorPartId","anchorBindingIdentity","supportPartId","supportBindingIdentity",
            "ceilingPartId","ceilingBindingIdentity","heightAboveAnchorMeters","colorLinear","radiusMeters","intensityRelative","placementMode","emitterDropMeters","castShadows","receiverPatches"}))
            return reject("appearance_light_field_unsupported");
        const auto* anchor=bind(v,"anchorPartId","anchorBindingIdentity");
        const auto* floor=bind(v,"supportPartId","supportBindingIdentity");
        const auto* ceiling=bind(v,"ceilingPartId","ceilingBindingIdentity");
        if(!anchor || !floor || !ceiling) return reject("appearance_light_binding_stale");
        if(!axisAligned(floor->part) || !axisAligned(ceiling->part) || floor->part.traversalRole!="support" ||
            !floor->part.colliderRequested || floor==ceiling) return reject("appearance_room_envelope_invalid");
        Light l; float elevation=0;
        if(!GetString(v,"lightId",l.lightId) || !lightIds.insert(l.lightId).second || live.count(l.lightId))
            return reject("appearance_light_id_conflict");
        std::string mode;
        const bool fixture=v.Find("placementMode")!=nullptr;
        if(v.Find("castShadows") && !GetBool(v,"castShadows",l.castShadows)) return reject("appearance_shadow_flag_invalid");
        if(l.castShadows && !fixture) return reject("appearance_shadow_fixture_required");
        if(fixture && (!GetString(v,"placementMode",mode)||mode!="fixture_below"||v.Find("heightAboveAnchorMeters")))
            return reject("appearance_fixture_mode_invalid");
        if(!fixture && v.Find("emitterDropMeters")) return reject("appearance_fixture_mode_required");
        if(!fixture && v.Find("receiverPatches")) return reject("appearance_fixture_mode_required");
        if(!(fixture?GetNumber(v,"emitterDropMeters",elevation):GetNumber(v,"heightAboveAnchorMeters",elevation)) ||
            !std::isfinite(elevation) || elevation<(fixture?.02f:.1f) || elevation>(fixture?.5f:4.f) ||
            !GetFloat3(v,"colorLinear",l.colorLinear) || !color(l.colorLinear) ||
            !GetNumber(v,"radiusMeters",l.radiusMeters) || !std::isfinite(l.radiusMeters) || l.radiusMeters<.25f || l.radiusMeters>12 ||
            !GetNumber(v,"intensityRelative",l.intensityRelative) || !std::isfinite(l.intensityRelative) ||
            l.intensityRelative<=0 || l.intensityRelative>100) return reject("appearance_light_parameters_invalid");
        // A rotated asset's world AABB top is derived from its native transform.
        const auto& p=anchor->part;
        const auto r=DirectX::XMMatrixRotationRollPitchYaw(p.rotationEulerRadians.x,p.rotationEulerRadians.y,p.rotationEulerRadians.z);
        float halfHeight=0;
        for(int x:{-1,1}) for(int y:{-1,1}) for(int z:{-1,1}) {
            DirectX::XMFLOAT3 corner;
            DirectX::XMStoreFloat3(&corner,DirectX::XMVector3TransformNormal(DirectX::XMVectorSet(x*p.size.x*.5f,y*p.size.y*.5f,z*p.size.z*.5f,0),r));
            halfHeight=(std::max)(halfHeight,corner.y);
        }
        l.anchorPartId=p.partId; l.position={p.position.x,p.position.y+halfHeight+elevation,p.position.z};
        if(fixture) {
            if(p.primitiveKind!="static_mesh" || p.colliderRequested || p.anchorPartId!=floor->part.partId || !axisAligned(p))
                return reject("appearance_fixture_anchor_invalid");
            l.position.y=p.position.y-halfHeight-elevation;
            auto& volume=l.fixtureVolume;volume.enabled=true;
            if(exact)volume.occlusionProfile=1;
            volume.room.minimum={(std::max)(floor->part.position.x-floor->part.size.x*.5f,ceiling->part.position.x-ceiling->part.size.x*.5f),
                floor->part.position.y+floor->part.size.y*.5f,(std::max)(floor->part.position.z-floor->part.size.z*.5f,ceiling->part.position.z-ceiling->part.size.z*.5f)};
            volume.room.maximum={(std::min)(floor->part.position.x+floor->part.size.x*.5f,ceiling->part.position.x+ceiling->part.size.x*.5f),
                ceiling->part.position.y-ceiling->part.size.y*.5f,(std::min)(floor->part.position.z+floor->part.size.z*.5f,ceiling->part.position.z+ceiling->part.size.z*.5f)};
            if(!AiNativeFixtureLighting::Contains(volume.room,l.position,.02f) || p.position.y+halfHeight>volume.room.maximum.y+.001f ||
                p.position.y-halfHeight<volume.room.maximum.y-2.0f)
                return reject("appearance_fixture_not_ceiling_mounted");
            std::set<const Target*> envelopeTargets={floor,ceiling};
            if(exact && !v.Find("receiverPatches"))return reject("appearance_exact_receiver_patches_required");
            if(const auto* patches=v.Find("receiverPatches")) {
                if(patches->type!=JsonValue::Type::Array || patches->array.empty() ||
                    patches->array.size()>AiNativeFixtureLighting::MaxReceiverBoxes)return reject("appearance_receiver_patches_invalid");
                if(floor->roomId.empty() || floor->levelId.empty())return reject("appearance_receiver_room_source_required");
                std::set<std::pair<const Target*,const Target*>> pairs;
                bool anchorPairIncluded=false;
                for(const auto& patch:patches->array) {
                    if(!keys(patch,{"supportPartId","supportBindingIdentity","ceilingPartId","ceilingBindingIdentity"}))
                        return reject("appearance_receiver_patch_field_unsupported");
                    const auto* s=bind(patch,"supportPartId","supportBindingIdentity");
                    const auto* c=bind(patch,"ceilingPartId","ceilingBindingIdentity");
                    if(!s || !c)return reject("appearance_receiver_binding_stale");
                    if(!pairs.emplace(s,c).second)return reject("appearance_receiver_duplicate");
                    if(s->roomId!=floor->roomId || s->levelId!=floor->levelId || c->roomId.empty() || c->levelId.empty())
                        return reject("appearance_receiver_room_source_mismatch");
                    if(s==c || !axisAligned(s->part) || !axisAligned(c->part) || !s->part.colliderRequested ||
                        s->part.traversalRole!="support" ||
                        (s->part.primitiveKind!="cube"&&s->part.primitiveKind!="box") ||
                        (c->part.primitiveKind!="cube"&&c->part.primitiveKind!="box"))return reject("appearance_receiver_envelope_invalid");
                    const auto& sp=s->part;const auto& cp=c->part;
                    const AiNativeFixtureLighting::Box box{
                        {(std::max)(sp.position.x-sp.size.x*.5f,cp.position.x-cp.size.x*.5f),sp.position.y+sp.size.y*.5f,
                         (std::max)(sp.position.z-sp.size.z*.5f,cp.position.z-cp.size.z*.5f)},
                        {(std::min)(sp.position.x+sp.size.x*.5f,cp.position.x+cp.size.x*.5f),cp.position.y-cp.size.y*.5f,
                         (std::min)(sp.position.z+sp.size.z*.5f,cp.position.z+cp.size.z*.5f)}};
                    if(!AiNativeFixtureLighting::IsFiniteReceiverBox(box))return reject("appearance_receiver_envelope_invalid");
                    volume.receivers[volume.receiverCount++]=box;
                    if(exact) {volume.receiverFloorPartIds.push_back(s->part.partId);volume.receiverCeilingPartIds.push_back(c->part.partId);}
                    if(s==floor && c==ceiling)anchorPairIncluded=true;
                    envelopeTargets.insert(s);envelopeTargets.insert(c);
                }
                if(!anchorPairIncluded)return reject("appearance_receiver_anchor_patch_missing");
                volume.room=volume.receivers[0];
                for(unsigned i=1;i<volume.receiverCount;++i) {
                    const auto& b=volume.receivers[i];
                    volume.room.minimum.x=(std::min)(volume.room.minimum.x,b.minimum.x);volume.room.minimum.z=(std::min)(volume.room.minimum.z,b.minimum.z);
                    volume.room.maximum.x=(std::max)(volume.room.maximum.x,b.maximum.x);volume.room.maximum.z=(std::max)(volume.room.maximum.z,b.maximum.z);
                }
                if(!AiNativeFixtureLighting::ValidateReceiverRegion(volume) || !AiNativeFixtureLighting::ContainsReceiver(volume,l.position))
                    return reject("appearance_receiver_union_invalid");
            }
            // Exact solid architectural boxes, not a caller-supplied omission
            // list or mesh AABB pretending to be detailed furniture shadows.
            for(const auto& candidate:targets) {
                const auto& b=candidate.part;
                if(!b.colliderRequested || b.primitiveKind=="static_mesh" || envelopeTargets.count(&candidate))continue;
                if(exact && !axisAligned(b)) {
                    const float radius=.5f*std::sqrt(b.size.x*b.size.x+b.size.y*b.size.y+b.size.z*b.size.z);
                    if(b.position.x+radius>=volume.room.minimum.x && b.position.x-radius<=volume.room.maximum.x &&
                        b.position.y+radius>=volume.room.minimum.y && b.position.y-radius<=volume.room.maximum.y &&
                        b.position.z+radius>=volume.room.minimum.z && b.position.z-radius<=volume.room.maximum.z)
                        return reject("appearance_fixture_occluder_unsupported");
                    continue;
                }
                const auto bounds=AiNativeFixtureLighting::Box{{b.position.x-b.size.x*.5f,b.position.y-b.size.y*.5f,b.position.z-b.size.z*.5f},
                    {b.position.x+b.size.x*.5f,b.position.y+b.size.y*.5f,b.position.z+b.size.z*.5f}};
                if(bounds.maximum.x<volume.room.minimum.x || bounds.minimum.x>volume.room.maximum.x ||
                    bounds.maximum.y<volume.room.minimum.y || bounds.minimum.y>volume.room.maximum.y ||
                    bounds.maximum.z<volume.room.minimum.z || bounds.minimum.z>volume.room.maximum.z)continue;
                if((b.primitiveKind!="cube"&&b.primitiveKind!="box") || !axisAligned(b))return reject("appearance_fixture_occluder_unsupported");
                if(AiNativeFixtureLighting::Contains(bounds,l.position,.001f))return reject("appearance_fixture_inside_occluder");
                if(volume.blockerCount>=(exact?AiNativeFixtureLighting::MaxExactBlockers:AiNativeFixtureLighting::MaxBlockers))
                    return reject("appearance_fixture_occluder_budget");
                if(exact) {volume.exactBlockers.push_back(bounds);volume.blockerPartIds.push_back(b.partId);++volume.blockerCount;}
                else volume.blockers[volume.blockerCount++]=bounds;
                l.blockerPartIds.push_back(b.partId);
            }
            if(volume.blockerCount==0)return reject("appearance_fixture_room_occluders_required");
            if(exact && !AiNativeFixtureLighting::BuildVolumeBvh(volume))return reject("appearance_fixture_bvh_invalid");
            out.lights.push_back(l);
            if(std::count_if(out.lights.begin(),out.lights.end(),[](const auto& light){return light.castShadows;})>2)
                return reject("appearance_shadow_budget_exceeded");
            continue;
        }
        // Conservative no-shadow v1: the entire light sphere stays within both
        // horizontal footprints and between the floor top and ceiling bottom.
        // Partitions/photometric adequacy still require explicit visual review.
        for(const auto* bound:{floor,ceiling}) {
            const auto& b=bound->part;
            if(std::fabs(l.position.x-b.position.x)+l.radiusMeters>b.size.x*.5f-.02f ||
                std::fabs(l.position.z-b.position.z)+l.radiusMeters>b.size.z*.5f-.02f)
                return reject("appearance_light_spills_room_envelope");
        }
        if(l.position.y-l.radiusMeters<floor->part.position.y+floor->part.size.y*.5f+.02f ||
            l.position.y+l.radiusMeters>ceiling->part.position.y-ceiling->part.size.y*.5f-.02f)
            return reject("appearance_light_spills_room_envelope");
        out.lights.push_back(l);
    }
    for(auto& l:out.lights) if(l.fixtureVolume.enabled) {
        std::vector<AiNativeDiffuseBounce::Surface> reflectors;
        for(const auto& t:targets) {
            const auto& p=t.part;
            const AiNativeFixtureLighting::Box b{{p.position.x-p.size.x*.5f,p.position.y-p.size.y*.5f,p.position.z-p.size.z*.5f},
                {p.position.x+p.size.x*.5f,p.position.y+p.size.y*.5f,p.position.z+p.size.z*.5f}};
            auto color=t.currentBaseColorLinear;float metallic=t.currentMetallic;bool valid=t.currentMaterialValid;
            // A material edit is not a visibility edit: hidden native surfaces remain non-reflecting.
            for(const auto& s:out.surfaces) if(s.partId==p.partId) {color=s.baseColorLinear;metallic=s.metallic;break;}
            if(AiNativeRoomBounceBinding::Select(l.fixtureVolume,b,p.colliderRequested,axisAligned(p),valid && p.primitiveKind!="static_mesh"))
                reflectors.push_back(AiNativeRoomBounceBinding::Surface(b,color,metallic));
        }
        AiNativeRoomBounceBinding::Store(l.fixtureVolume,l.position,l.colorLinear,l.intensityRelative,l.radiusMeters,reflectors);
    }
    out.valid=true; return out;
}
