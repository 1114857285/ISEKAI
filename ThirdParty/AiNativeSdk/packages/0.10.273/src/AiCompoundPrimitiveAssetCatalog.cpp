#include "AiCompoundPrimitiveAssetCatalog.h"

#include "AiLdi6ExecutionIdentityVerifier.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <sstream>

namespace {
	constexpr const char* kCompoundCatalogId =
		"ai.native.environment_realization.core_assemblies.v0.1";
	constexpr const char* kCompoundCatalogSha256 =
		"5acd785ad0ff736c5261b8511d024b14b9bf7e42edd3a0c7be04ddd39fccec7f";
	constexpr const char* kThemeCatalogId =
		"ai.native.environment_realization.orthogonal_theme_kits.v0.1";
	constexpr const char* kThemeCatalogSha256 =
		"1464edf35a2e1e59422d51712d96d6b64f1d84afe3c2c62aa63cc3cb89031b10";
	constexpr const char* kCompoundRelativePath =
		"AiNative/Knowledge/LevelDesign/environment_realization/v1/compound_primitive_assets/core_structural_and_prop_assemblies.v0.1.json";
	constexpr const char* kThemeRelativePath =
		"AiNative/Knowledge/LevelDesign/environment_realization/v1/theme_kits/orthogonal_theme_kits.v0.1.json";
	constexpr size_t kMaximumCatalogBytes = 512 * 1024;
	constexpr size_t kMaximumParts = 32;
	constexpr size_t kMaximumMaterials = 16;
	constexpr size_t kMaximumSockets = 16;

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

		bool Parse(JsonValue& out, std::string& error) {
			mError.clear();
			mPosition = 0;
			SkipSpace();
			if (!ParseValue(0, out)) {
				error = mError.empty() ? "catalog_json_invalid" : mError;
				return false;
			}
			SkipSpace();
			if (mPosition != mText.size()) {
				error = "catalog_json_trailing_data";
				return false;
			}
			return true;
		}

	private:
		void SkipSpace() {
			while (mPosition < mText.size() &&
				std::isspace(static_cast<unsigned char>(mText[mPosition]))) {
				++mPosition;
			}
		}

		bool ParseValue(size_t depth, JsonValue& out) {
			if (depth > 32) return Fail("catalog_json_too_deep");
			SkipSpace();
			if (mPosition >= mText.size()) return Fail("catalog_json_unexpected_end");
			const char c = mText[mPosition];
			if (c == '{') return ParseObject(depth + 1, out);
			if (c == '[') return ParseArray(depth + 1, out);
			if (c == '"') {
				out.type = JsonValue::Type::String;
				return ParseString(out.string);
			}
			if (c == 't' && Consume("true")) {
				out.type = JsonValue::Type::Bool;
				out.boolean = true;
				return true;
			}
			if (c == 'f' && Consume("false")) {
				out.type = JsonValue::Type::Bool;
				out.boolean = false;
				return true;
			}
			if (c == 'n' && Consume("null")) {
				out.type = JsonValue::Type::Null;
				return true;
			}
			return ParseNumber(out);
		}

		bool ParseObject(size_t depth, JsonValue& out) {
			++mPosition;
			out.type = JsonValue::Type::Object;
			SkipSpace();
			if (ConsumeChar('}')) return true;
			while (mPosition < mText.size()) {
				std::string key;
				if (!ParseString(key)) return false;
				SkipSpace();
				if (!ConsumeChar(':')) return Fail("catalog_json_expected_colon");
				JsonValue value;
				if (!ParseValue(depth, value)) return false;
				if (!out.object.emplace(key, std::move(value)).second) {
					return Fail("catalog_json_duplicate_key");
				}
				SkipSpace();
				if (ConsumeChar('}')) return true;
				if (!ConsumeChar(',')) return Fail("catalog_json_expected_comma");
				SkipSpace();
			}
			return Fail("catalog_json_unterminated_object");
		}

		bool ParseArray(size_t depth, JsonValue& out) {
			++mPosition;
			out.type = JsonValue::Type::Array;
			SkipSpace();
			if (ConsumeChar(']')) return true;
			while (mPosition < mText.size()) {
				JsonValue value;
				if (!ParseValue(depth, value)) return false;
				out.array.push_back(std::move(value));
				SkipSpace();
				if (ConsumeChar(']')) return true;
				if (!ConsumeChar(',')) return Fail("catalog_json_expected_comma");
				SkipSpace();
			}
			return Fail("catalog_json_unterminated_array");
		}

		bool ParseString(std::string& out) {
			if (!ConsumeChar('"')) return Fail("catalog_json_expected_string");
			out.clear();
			while (mPosition < mText.size()) {
				const char c = mText[mPosition++];
				if (c == '"') return out.size() <= 256 || Fail("catalog_string_too_long");
				if (static_cast<unsigned char>(c) < 0x20) return Fail("catalog_string_control_character");
				if (c != '\\') {
					out.push_back(c);
					continue;
				}
				if (mPosition >= mText.size()) return Fail("catalog_json_invalid_escape");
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
				default: return Fail("catalog_json_unsupported_escape");
				}
			}
			return Fail("catalog_json_unterminated_string");
		}

		bool ParseNumber(JsonValue& out) {
			const char* begin = mText.c_str() + mPosition;
			char* end = nullptr;
			const double value = std::strtod(begin, &end);
			if (end == begin || !std::isfinite(value)) return Fail("catalog_json_invalid_number");
			mPosition += static_cast<size_t>(end - begin);
			out.type = JsonValue::Type::Number;
			out.number = value;
			return true;
		}

		bool Consume(const char* literal) {
			const size_t length = std::char_traits<char>::length(literal);
			if (mText.compare(mPosition, length, literal) != 0) return false;
			mPosition += length;
			return true;
		}

		bool ConsumeChar(char expected) {
			if (mPosition >= mText.size() || mText[mPosition] != expected) return false;
			++mPosition;
			return true;
		}

		bool Fail(const char* error) {
			mError = error ? error : "catalog_json_invalid";
			return false;
		}

		const std::string& mText;
		size_t mPosition = 0;
		std::string mError;
	};

	bool ReadFixedCatalog(
		const char* relativePath,
		const char* expectedSha256,
		std::string& outText,
		std::string& error) {
		const std::filesystem::path relative(relativePath);
		const std::vector<std::filesystem::path> candidates = {
			relative,
			std::filesystem::path("Direct3D12PBRRenderingC") / relative,
			std::filesystem::path("..") / relative,
			std::filesystem::path("..") / ".." / "Direct3D12PBRRenderingC" / relative
		};
		std::filesystem::path selected;
		std::error_code ec;
		for (const auto& candidate : candidates) {
			if (std::filesystem::is_regular_file(candidate, ec)) {
				selected = candidate;
				break;
			}
			ec.clear();
		}
		if (selected.empty()) {
			error = "fixed_project_catalog_not_found";
			return false;
		}
		const uintmax_t size = std::filesystem::file_size(selected, ec);
		if (ec || size == 0 || size > kMaximumCatalogBytes) {
			error = "fixed_project_catalog_size_invalid";
			return false;
		}
		std::ifstream input(selected, std::ios::binary);
		std::ostringstream bytes;
		bytes << input.rdbuf();
		if (!input.good() && !input.eof()) {
			error = "fixed_project_catalog_read_failed";
			return false;
		}
		outText = bytes.str();
		std::string actual = AiLdi6Sha256Text(outText);
		std::transform(actual.begin(), actual.end(), actual.begin(),
			[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (actual != expectedSha256) {
			error = "fixed_project_catalog_sha256_mismatch";
			return false;
		}
		return true;
	}

	bool GetString(const JsonValue& object, const char* key, std::string& out, bool allowNull = false) {
		const JsonValue* value = object.Find(key);
		if (allowNull && value && value->type == JsonValue::Type::Null) {
			out.clear();
			return true;
		}
		if (!value || value->type != JsonValue::Type::String || value->string.empty()) return false;
		out = value->string;
		return true;
	}

	bool GetNumber(const JsonValue& object, const char* key, float& out) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Number || !std::isfinite(value->number)) return false;
		out = static_cast<float>(value->number);
		return true;
	}

	bool GetBool(const JsonValue& object, const char* key, bool& out) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Bool) return false;
		out = value->boolean;
		return true;
	}

	bool GetFloatArray(const JsonValue& object, const char* key, size_t count, float* out) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Array || value->array.size() != count || !out) return false;
		for (size_t i = 0; i < count; ++i) {
			if (value->array[i].type != JsonValue::Type::Number || !std::isfinite(value->array[i].number)) return false;
			out[i] = static_cast<float>(value->array[i].number);
		}
		return true;
	}

	bool GetPositiveUintArray(
		const JsonValue& object,
		const char* key,
		size_t count,
		std::uint32_t* out) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Array ||
			value->array.size() != count || !out) {
			return false;
		}
		for (size_t i = 0; i < count; ++i) {
			const JsonValue& item = value->array[i];
			if (item.type != JsonValue::Type::Number ||
				!std::isfinite(item.number) ||
				item.number < 1.0 ||
				item.number > static_cast<double>(std::numeric_limits<std::uint32_t>::max()) ||
				std::floor(item.number) != item.number) {
				return false;
			}
			out[i] = static_cast<std::uint32_t>(item.number);
		}
		return true;
	}

	bool GetFloat3(const JsonValue& object, const char* key, DirectX::XMFLOAT3& out) {
		float values[3] = {};
		if (!GetFloatArray(object, key, 3, values)) return false;
		out = { values[0], values[1], values[2] };
		return true;
	}

	bool GetFloat4(const JsonValue& object, const char* key, DirectX::XMFLOAT4& out) {
		float values[4] = {};
		if (!GetFloatArray(object, key, 4, values)) return false;
		out = { values[0], values[1], values[2], values[3] };
		return true;
	}

	bool GetStringArray(
		const JsonValue& object,
		const char* key,
		std::vector<std::string>& out,
		size_t maximumCount) {
		const JsonValue* value = object.Find(key);
		if (!value || value->type != JsonValue::Type::Array ||
			value->array.size() > maximumCount) {
			return false;
		}
		std::vector<std::string> strings;
		for (const JsonValue& item : value->array) {
			if (item.type != JsonValue::Type::String || item.string.empty()) {
				return false;
			}
			if (std::find(strings.begin(), strings.end(), item.string) != strings.end()) {
				return false;
			}
			strings.push_back(item.string);
		}
		out = std::move(strings);
		return true;
	}

	const JsonValue* FindArrayObjectByString(
		const JsonValue& array,
		const char* key,
		const std::string& expected) {
		if (array.type != JsonValue::Type::Array) return nullptr;
		for (const JsonValue& item : array.array) {
			std::string value;
			if (item.type == JsonValue::Type::Object && GetString(item, key, value) && value == expected) return &item;
		}
		return nullptr;
	}

	const char* RequiredFunctionalRoleForStructuralRole(
		const std::string& structuralRole) {
		if (structuralRole == "enclosure_run") return "enclosure_shell";
		if (structuralRole == "overhead_run") return "overhead_boundary";
		if (structuralRole == "threshold_run") return "threshold";
		if (structuralRole == "activity_cluster") return "activity_support";
		if (structuralRole == "focal_anchor") return "focal_anchor";
		if (structuralRole == "dwell_cluster") return "dwell_support";
		if (structuralRole == "service_station") return "service_support";
		if (structuralRole == "boundary_occupancy") return "boundary_occupancy";
		return nullptr;
	}

	AiCompoundPrimitiveCatalogResolution Fail(const char* code, const char* message) {
		AiCompoundPrimitiveCatalogResolution result;
		result.errorCode = code ? code : "compound_catalog_invalid";
		result.message = message ? message : "The fixed project catalog could not be resolved.";
		return result;
	}
}

const char* AiCompoundPrimitiveFixedCatalogId() { return kCompoundCatalogId; }
const char* AiCompoundPrimitiveFixedCatalogSha256() { return kCompoundCatalogSha256; }
const char* AiCompoundPrimitiveFixedThemeCatalogId() { return kThemeCatalogId; }
const char* AiCompoundPrimitiveFixedThemeCatalogSha256() { return kThemeCatalogSha256; }

AiCompoundPrimitiveCatalogResolution
AiResolveFixedCompoundPrimitiveThemeModule(
	const std::string& themeId,
	const std::string& moduleId) {
	if (themeId.empty() || moduleId.empty()) {
		return Fail("theme_module_identity_required", "themeId and moduleId are required.");
	}
	std::string compoundText;
	std::string themeText;
	std::string error;
	if (!ReadFixedCatalog(kCompoundRelativePath, kCompoundCatalogSha256, compoundText, error)) {
		return Fail(error.c_str(), "The fixed compound asset catalog could not be hash-verified.");
	}
	if (!ReadFixedCatalog(kThemeRelativePath, kThemeCatalogSha256, themeText, error)) {
		return Fail(error.c_str(), "The fixed theme kit catalog could not be hash-verified.");
	}
	JsonValue compoundRoot;
	JsonValue themeRoot;
	if (!JsonParser(compoundText).Parse(compoundRoot, error) || compoundRoot.type != JsonValue::Type::Object) {
		return Fail(error.c_str(), "The fixed compound asset catalog JSON is invalid.");
	}
	if (!JsonParser(themeText).Parse(themeRoot, error) || themeRoot.type != JsonValue::Type::Object) {
		return Fail(error.c_str(), "The fixed theme kit catalog JSON is invalid.");
	}
	std::string compoundId;
	std::string themeCatalogId;
	std::string coordinateSystem;
	float unitMeters = 0.0f;
	if (!GetString(compoundRoot, "catalogId", compoundId) || compoundId != kCompoundCatalogId ||
		!GetString(compoundRoot, "coordinateSystem", coordinateSystem) ||
		!GetNumber(compoundRoot, "unitMeters", unitMeters) || std::fabs(unitMeters - 1.0f) > 0.0001f ||
		!GetString(themeRoot, "catalogId", themeCatalogId) || themeCatalogId != kThemeCatalogId) {
		return Fail("fixed_project_catalog_identity_invalid", "A fixed catalog identity or coordinate contract is invalid.");
	}
	const JsonValue* themes = themeRoot.Find("themeKits");
	const JsonValue* theme = themes ? FindArrayObjectByString(*themes, "themeId", themeId) : nullptr;
	if (!theme) return Fail("theme_id_not_found", "themeId is not present in the fixed theme catalog.");
	const JsonValue* modules = theme->Find("modules");
	const JsonValue* module = modules ? FindArrayObjectByString(*modules, "moduleId", moduleId) : nullptr;
	if (!module) return Fail("theme_module_id_not_found", "moduleId is not present in the selected fixed theme.");

	AiCompoundPrimitiveCatalogResolution result;
	result.compoundCatalogId = kCompoundCatalogId;
	result.compoundCatalogSha256 = kCompoundCatalogSha256;
	result.themeCatalogId = kThemeCatalogId;
	result.themeCatalogSha256 = kThemeCatalogSha256;
	result.coordinateSystem = coordinateSystem;
	result.unitMeters = unitMeters;
	result.module.themeId = themeId;
	result.module.moduleId = moduleId;
	if (!GetString(*theme, "themeVersion", result.module.themeVersion) ||
		!GetString(*module, "assemblyAssetId", result.module.assemblyAssetId) ||
		!GetString(*module, "structuralRole", result.module.structuralRole) ||
		!GetString(*module, "collisionPolicy", result.module.collisionPolicy) ||
		!GetString(*module, "variantGroup", result.module.variantGroup) ||
		result.module.collisionPolicy != "visual_only") {
		return Fail("theme_module_contract_invalid", "The fixed theme module contract is incomplete or not visual_only.");
	}
	const JsonValue* overrides = module->Find("materialOverrides");
	if (!overrides || overrides->type != JsonValue::Type::Object || overrides->object.empty()) {
		return Fail("theme_module_material_overrides_invalid", "The fixed theme module requires material overrides.");
	}
	for (const auto& entry : overrides->object) {
		if (entry.second.type != JsonValue::Type::String || entry.second.string.empty()) {
			return Fail("theme_module_material_override_invalid", "Every material override must reference a palette entry.");
		}
		result.module.materialOverrides[entry.first] = entry.second.string;
	}

	const JsonValue* assets = compoundRoot.Find("assets");
	const JsonValue* asset = assets ? FindArrayObjectByString(*assets, "assetId", result.module.assemblyAssetId) : nullptr;
	if (!asset) return Fail("assembly_asset_not_found", "The theme module's assemblyAssetId is absent from the fixed compound catalog.");
	result.asset.assetId = result.module.assemblyAssetId;
	if (!GetString(*asset, "assetVersion", result.asset.assetVersion)) {
		return Fail("assembly_asset_version_invalid", "The assembly asset version is missing.");
	}
	if (!GetStringArray(*asset, "functionalRoles", result.asset.functionalRoles, 16) ||
		result.asset.functionalRoles.empty()) {
		return Fail("assembly_asset_functional_roles_invalid", "The assembly asset requires one bounded, unique functionalRoles array.");
	}
	const char* requiredFunctionalRole =
		RequiredFunctionalRoleForStructuralRole(result.module.structuralRole);
	if (!requiredFunctionalRole) {
		return Fail("theme_module_structural_role_invalid", "The theme module structuralRole is not supported by the fixed runtime catalog.");
	}
	if (std::find(
			result.asset.functionalRoles.begin(),
			result.asset.functionalRoles.end(),
			requiredFunctionalRole) == result.asset.functionalRoles.end()) {
		return Fail("theme_module_asset_role_mismatch", "The assembly asset does not declare the functional role required by its theme module.");
	}
	const JsonValue* rootBounds = asset->Find("rootBounds");
	const JsonValue* footprint = asset->Find("supportFootprint");
	std::uint32_t footprintSizeCells[2] = {};
	if (!rootBounds || rootBounds->type != JsonValue::Type::Object ||
		!GetFloat3(*rootBounds, "center", result.asset.rootBoundsCenter) ||
		!GetFloat3(*rootBounds, "extents", result.asset.rootBoundsExtents) ||
		!footprint || footprint->type != JsonValue::Type::Object ||
		!GetPositiveUintArray(*footprint, "sizeCells", 2, footprintSizeCells) ||
		!GetBool(*footprint, "requiresSupport", result.asset.requiresSupport)) {
		return Fail("assembly_asset_bounds_invalid", "The assembly root bounds/support footprint is invalid.");
	}
	result.asset.supportFootprintSizeCellsX = footprintSizeCells[0];
	result.asset.supportFootprintSizeCellsZ = footprintSizeCells[1];
	if (result.asset.rootBoundsExtents.x <= 0.0f || result.asset.rootBoundsExtents.y <= 0.0f || result.asset.rootBoundsExtents.z <= 0.0f) {
		return Fail("assembly_asset_bounds_nonpositive", "Assembly root extents must be positive.");
	}

	const JsonValue* materialSlots = asset->Find("materialSlots");
	const JsonValue* palette = theme->Find("palette");
	if (!materialSlots || materialSlots->type != JsonValue::Type::Array || materialSlots->array.empty() ||
		materialSlots->array.size() > kMaximumMaterials || !palette || palette->type != JsonValue::Type::Object) {
		return Fail("assembly_material_slots_invalid", "Assembly materials or theme palette are invalid.");
	}
	for (const JsonValue& slot : materialSlots->array) {
		AiCompoundPrimitiveMaterial material;
		if (slot.type != JsonValue::Type::Object || !GetString(slot, "slotId", material.slotId)) {
			return Fail("assembly_material_slot_invalid", "Every assembly material slot requires an ID.");
		}
		const auto overrideIt = result.module.materialOverrides.find(material.slotId);
		if (overrideIt != result.module.materialOverrides.end()) {
			material.paletteEntryId = overrideIt->second;
			const auto paletteIt = palette->object.find(material.paletteEntryId);
			if (paletteIt == palette->object.end() || paletteIt->second.type != JsonValue::Type::Object ||
				!GetString(paletteIt->second, "semanticMaterial", material.semanticMaterial) ||
				!GetFloat4(paletteIt->second, "baseColor", material.baseColor) ||
				!GetNumber(paletteIt->second, "roughness", material.roughness) ||
				!GetNumber(paletteIt->second, "metallic", material.metallic)) {
				return Fail("theme_palette_entry_invalid", "A theme material override references an invalid palette entry.");
			}
			material.themeOverrideApplied = true;
		}
		else if (!GetString(slot, "semanticMaterial", material.semanticMaterial) ||
			!GetFloat4(slot, "baseColor", material.baseColor) ||
			!GetNumber(slot, "roughness", material.roughness) ||
			!GetNumber(slot, "metallic", material.metallic)) {
			return Fail("assembly_material_default_invalid", "An assembly default material is invalid.");
		}
		result.asset.materials.push_back(material);
	}
	{
		std::vector<AiCompoundPrimitiveMaterial> canonicalMaterials =
			result.asset.materials;
		std::sort(
			canonicalMaterials.begin(),
			canonicalMaterials.end(),
			[](const AiCompoundPrimitiveMaterial& a,
				const AiCompoundPrimitiveMaterial& b) {
				return a.slotId < b.slotId;
			});
		std::ostringstream canonical;
		canonical.imbue(std::locale::classic());
		canonical << std::fixed << std::setprecision(6);
		for (size_t i = 0; i < canonicalMaterials.size(); ++i) {
			if (i != 0) canonical << '\n';
			const AiCompoundPrimitiveMaterial& material =
				canonicalMaterials[i];
			canonical << material.slotId << '|'
				<< material.paletteEntryId << '|'
				<< material.semanticMaterial << '|'
				<< material.baseColor.x << ','
				<< material.baseColor.y << ','
				<< material.baseColor.z << ','
				<< material.baseColor.w << '|'
				<< material.roughness << '|'
				<< material.metallic;
		}
		result.materialResolutionSignatureAlgorithmId =
			"sha256.slot_sorted_pipe_fixed6_utf8_lf_no_trailing_newline.v0.1";
		result.materialResolutionCanonical = canonical.str();
		result.materialResolutionSignatureSha256 =
			AiLdi6Sha256Text(result.materialResolutionCanonical);
		std::transform(
			result.materialResolutionSignatureSha256.begin(),
			result.materialResolutionSignatureSha256.end(),
			result.materialResolutionSignatureSha256.begin(),
			[](unsigned char c) {
				return static_cast<char>(std::tolower(c));
			});
	}

	const JsonValue* parts = asset->Find("parts");
	if (!parts || parts->type != JsonValue::Type::Array || parts->array.empty() || parts->array.size() > kMaximumParts) {
		return Fail("assembly_parts_invalid", "Assembly parts must contain 1..32 bounded primitives.");
	}
	for (const JsonValue& partValue : parts->array) {
		AiCompoundPrimitivePart part;
		if (partValue.type != JsonValue::Type::Object ||
			!GetString(partValue, "partId", part.partId) ||
			!GetString(partValue, "localTransformSpace", part.localTransformSpace) ||
			!GetString(partValue, "logicalParentPartId", part.logicalParentPartId, true) ||
			!GetString(partValue, "primitiveKind", part.primitiveKind) ||
			!GetString(partValue, "materialSlot", part.materialSlot) ||
			!GetString(partValue, "semanticRole", part.semanticRole) ||
			!GetString(partValue, "collisionPolicy", part.collisionPolicy) ||
			!GetString(partValue, "interactionRole", part.interactionRole, true) ||
			part.localTransformSpace != "asset_root" || part.primitiveKind != "cube" ||
			part.collisionPolicy != "visual_only") {
			return Fail("assembly_part_contract_invalid", "Every v0.1 part must be a visual-only asset_root cube.");
		}
		const JsonValue* transform = partValue.Find("localTransform");
		if (!transform || transform->type != JsonValue::Type::Object ||
			!GetFloat3(*transform, "position", part.localPosition) ||
			!GetFloat4(*transform, "rotationQuaternion", part.localRotationQuaternion) ||
			!GetFloat3(*transform, "scale", part.localScale) ||
			part.localScale.x <= 0.0f || part.localScale.y <= 0.0f || part.localScale.z <= 0.0f) {
			return Fail("assembly_part_transform_invalid", "Every assembly part requires one finite positive asset_root transform.");
		}
		const auto materialIt = std::find_if(result.asset.materials.begin(), result.asset.materials.end(),
			[&](const AiCompoundPrimitiveMaterial& material) { return material.slotId == part.materialSlot; });
		if (materialIt == result.asset.materials.end()) {
			return Fail("assembly_part_material_missing", "An assembly part references an unknown material slot.");
		}
		result.asset.parts.push_back(part);
	}
	const JsonValue* sockets = asset->Find("sockets");
	if (!sockets || sockets->type != JsonValue::Type::Array ||
		sockets->array.size() > kMaximumSockets) {
		return Fail("assembly_sockets_invalid", "Assembly sockets must be one bounded array.");
	}
	for (const JsonValue& socketValue : sockets->array) {
		AiCompoundPrimitiveSocket socket;
		if (socketValue.type != JsonValue::Type::Object ||
			!GetString(socketValue, "socketId", socket.socketId) ||
			!GetString(socketValue, "localTransformSpace", socket.localTransformSpace) ||
			!GetString(socketValue, "logicalParentPartId", socket.logicalParentPartId, true) ||
			!GetString(socketValue, "semanticRole", socket.semanticRole) ||
			socket.localTransformSpace != "asset_root" ||
			!GetStringArray(socketValue, "compatibilityTags", socket.compatibilityTags, 8)) {
			return Fail("assembly_socket_contract_invalid", "Every socket must have one bounded asset_root semantic contract.");
		}
		const JsonValue* transform = socketValue.Find("localTransform");
		if (!transform || transform->type != JsonValue::Type::Object ||
			!GetFloat3(*transform, "position", socket.localPosition) ||
			!GetFloat4(*transform, "rotationQuaternion", socket.localRotationQuaternion) ||
			!GetFloat3(*transform, "scale", socket.localScale) ||
			socket.localScale.x <= 0.0f ||
			socket.localScale.y <= 0.0f ||
			socket.localScale.z <= 0.0f) {
			return Fail("assembly_socket_transform_invalid", "Every socket requires one finite asset_root transform.");
		}
		const float quaternionLengthSquared =
			socket.localRotationQuaternion.x * socket.localRotationQuaternion.x +
			socket.localRotationQuaternion.y * socket.localRotationQuaternion.y +
			socket.localRotationQuaternion.z * socket.localRotationQuaternion.z +
			socket.localRotationQuaternion.w * socket.localRotationQuaternion.w;
		if (std::fabs(quaternionLengthSquared - 1.0f) > 0.01f ||
			std::any_of(
				result.asset.sockets.begin(),
				result.asset.sockets.end(),
				[&](const AiCompoundPrimitiveSocket& existing) {
					return existing.socketId == socket.socketId;
				})) {
			return Fail("assembly_socket_identity_invalid", "Socket IDs must be unique and rotations normalized.");
		}
		if (!socket.logicalParentPartId.empty() &&
			std::none_of(
				result.asset.parts.begin(),
				result.asset.parts.end(),
				[&](const AiCompoundPrimitivePart& part) {
					return part.partId == socket.logicalParentPartId;
				})) {
			return Fail("assembly_socket_parent_missing", "A socket logical parent must identify one assembly part.");
		}
		result.asset.sockets.push_back(std::move(socket));
	}
	result.valid = true;
	result.message = "Fixed project theme module and compound asset resolved.";
	return result;
}
