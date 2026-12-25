#pragma once

#include <DirectXMath.h>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <utility>

// Publisher-owned, bounded light/material edit input. Parsing and target checking
// do not authorize a Host, create history, bake lighting or perform a write.
namespace AiNativeEditorProperty {
inline constexpr const char* CapabilityId = "editor.property.session";
inline constexpr const char* CapabilityVersion = "1.0.0";
inline constexpr const char* Version = CapabilityVersion;
// Old light callers keep requesting 1.0.0. A Host must explicitly register the
// full 1.1 method set before advertising this latest version.
inline constexpr const char* MaterialCapabilityVersion = "1.1.0";
inline constexpr const char* LatestCapabilityVersion = MaterialCapabilityVersion;
inline constexpr const char* Method = "setPointLight";
inline constexpr const char* Schema = "ai.native.editor_point_light_edit.v1";
inline constexpr size_t MaximumPayloadBytes = 4096;
inline constexpr size_t MaximumIdentityBytes = 96;

struct Request {
    uint64_t expectedDocumentRevision = 0;
    std::string partId;
    std::string bindingIdentity;
    DirectX::XMFLOAT3 colorLinear = {};
    float radiusMeters = 0;
    float intensityRelative = 0;
    bool enabled = false;
    bool castShadows = false;
};

// Declarations alone grant no installed capability or native write authority.
// The existing point-light Request/Parse/constants remain the shipped v1 API.
inline constexpr const char* MaterialMethod = "setMaterial";
inline constexpr const char* MaterialSchema = "ai.native.editor_material_edit.v1";
struct MaterialRequest {
    uint64_t expectedDocumentRevision = 0;
    std::string partId;
    std::string bindingIdentity;
    DirectX::XMFLOAT3 baseColorLinear = {};
    float roughness = 0;
    float metallic = 0;
};

// The adapter supplies these facts from the current native components, never
// from caller payload or scene metadata. Readback and write preflight use the
// same publisher-owned scope; an actualMaterial snapshot alone is not eligibility.
struct MaterialSourceEligibility {
    bool primitiveCube = false;
    bool hasStaticMesh = false;
    bool hasGltf = false;
    bool hasPointLight = false;
    bool parented = false;
    bool axisAligned = false;
    bool visible = false;
    bool opaque = false;
    bool untextured = false; // Includes AO and emissive, not just base color.
    bool nativeMeshProxy = false;
    bool pbrLightingModel = false;
    bool pbrShaderVariant = false;
};

namespace Detail {
inline bool Fail(std::string& error, const char* reason) { error = reason; return false; }

// Decode only to validate canonical UTF-8 and reject C0, DEL and C1 controls.
// No generic JSON dependency or renderer/project Host is needed by this core.
inline bool ValidText(const std::string& value) {
    for (size_t i = 0; i < value.size();) {
        const unsigned char first = static_cast<unsigned char>(value[i++]);
        uint32_t cp = first;
        unsigned count = 0;
        uint32_t minimum = 0;
        if (first < 0x80) {}
        else if (first >= 0xc2 && first <= 0xdf) { cp = first & 0x1f; count = 1; minimum = 0x80; }
        else if (first >= 0xe0 && first <= 0xef) { cp = first & 0x0f; count = 2; minimum = 0x800; }
        else if (first >= 0xf0 && first <= 0xf4) { cp = first & 7; count = 3; minimum = 0x10000; }
        else return false;
        if (count > value.size() - i) return false;
        for (unsigned n = 0; n < count; ++n) {
            const unsigned char next = static_cast<unsigned char>(value[i++]);
            if ((next & 0xc0) != 0x80) return false;
            cp = (cp << 6) | (next & 0x3f);
        }
        if (cp < minimum || cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff) ||
            cp < 0x20 || (cp >= 0x7f && cp <= 0x9f)) return false;
    }
    return true;
}
inline bool ValidPartId(const std::string& value) {
    return !value.empty() && value.size() <= MaximumIdentityBytes && ValidText(value);
}
inline bool ValidBinding(const std::string& value) {
    if (value.empty() || value.size() > MaximumIdentityBytes) return false;
    size_t i = 0;
    for (unsigned part = 0; part < 4; ++part) {
        const size_t start = i;
        uint64_t number = 0;
        while (i < value.size() && value[i] >= '0' && value[i] <= '9') {
            const uint64_t digit = static_cast<uint64_t>(value[i++] - '0');
            if (number > ((std::numeric_limits<uint64_t>::max)() - digit) / 10) return false;
            number = number * 10 + digit;
        }
        if (i == start || (i - start > 1 && value[start] == '0')) return false;
        if (part < 3 && (i == value.size() || value[i++] != ':')) return false;
    }
    return i == value.size();
}
inline bool ValidateIdentity(const std::string& partId, const std::string& bindingIdentity, std::string& error) {
    if (!ValidPartId(partId)) return Fail(error, "editor_property_part_id_invalid");
    if (!ValidBinding(bindingIdentity)) return Fail(error, "editor_property_binding_identity_invalid");
    return true;
}
inline bool ValidateIdentity(const Request& request, std::string& error) {
    return ValidateIdentity(request.partId, request.bindingIdentity, error);
}
inline bool ValidateIdentity(const MaterialRequest& request, std::string& error) {
    return ValidateIdentity(request.partId, request.bindingIdentity, error);
}
} // namespace Detail

inline bool ValidateParameters(const Request& request, std::string& error) {
    const auto& color = request.colorLinear;
    if (!std::isfinite(color.x) || !std::isfinite(color.y) || !std::isfinite(color.z) ||
        color.x < 0 || color.x > 1 || color.y < 0 || color.y > 1 || color.z < 0 || color.z > 1)
        return Detail::Fail(error, "editor_property_color_out_of_range");
    if (!std::isfinite(request.radiusMeters) || request.radiusMeters < 0.1f || request.radiusMeters > 64)
        return Detail::Fail(error, "editor_property_radius_out_of_range");
    if (!std::isfinite(request.intensityRelative) || request.intensityRelative < 0 || request.intensityRelative > 10000)
        return Detail::Fail(error, "editor_property_intensity_out_of_range");
    error.clear();
    return true;
}

inline bool ValidateTarget(const Request& request, uint64_t liveDocumentRevision,
    const std::string& livePartId, const std::string& liveBindingIdentity, std::string& error) {
    if (!Detail::ValidateIdentity(request, error)) return false;
    if (request.expectedDocumentRevision != liveDocumentRevision)
        return Detail::Fail(error, "editor_property_stale_document");
    if (request.partId != livePartId) return Detail::Fail(error, "editor_property_part_mismatch");
    if (!Detail::ValidBinding(liveBindingIdentity) || request.bindingIdentity != liveBindingIdentity)
        return Detail::Fail(error, "editor_property_stale_binding");
    error.clear();
    return true;
}

inline bool ValidateMaterialParameters(const MaterialRequest& request, std::string& error) {
    const auto& color = request.baseColorLinear;
    if (!std::isfinite(color.x) || !std::isfinite(color.y) || !std::isfinite(color.z) ||
        color.x < 0 || color.x > 1 || color.y < 0 || color.y > 1 || color.z < 0 || color.z > 1)
        return Detail::Fail(error, "editor_property_color_out_of_range");
    if (!std::isfinite(request.roughness) || request.roughness < 0 || request.roughness > 1)
        return Detail::Fail(error, "editor_property_roughness_out_of_range");
    if (!std::isfinite(request.metallic) || request.metallic < 0 || request.metallic > 1)
        return Detail::Fail(error, "editor_property_metallic_out_of_range");
    error.clear();
    return true;
}

inline bool ValidateMaterialSourceEligibility(const MaterialSourceEligibility& source, std::string& error) {
    if (!source.primitiveCube || source.hasStaticMesh || source.hasGltf || source.hasPointLight || source.nativeMeshProxy)
        return Detail::Fail(error, "editor_property_material_source_unsupported");
    if (source.parented || !source.axisAligned)
        return Detail::Fail(error, "editor_property_material_geometry_unsupported");
    if (!source.visible || !source.opaque || !source.untextured ||
        !source.pbrLightingModel || !source.pbrShaderVariant)
        return Detail::Fail(error, "editor_property_material_rendering_unsupported");
    error.clear();
    return true;
}

inline bool ValidateMaterialTarget(const MaterialRequest& request, uint64_t liveDocumentRevision,
    const std::string& livePartId, const std::string& liveBindingIdentity, std::string& error) {
    if (!Detail::ValidateIdentity(request, error)) return false;
    if (request.expectedDocumentRevision != liveDocumentRevision)
        return Detail::Fail(error, "editor_property_stale_document");
    if (request.partId != livePartId) return Detail::Fail(error, "editor_property_part_mismatch");
    if (!Detail::ValidBinding(liveBindingIdentity) || request.bindingIdentity != liveBindingIdentity)
        return Detail::Fail(error, "editor_property_stale_binding");
    error.clear();
    return true;
}

namespace Detail {
// One lexical reader, with exact method-specific field allowlists. It is not a
// generic JSON object parser and never accepts nested caller-selected schemas.
class Reader {
public:
    explicit Reader(const std::string& json) : mJson(json) {}
    bool Parse(Request& output, std::string& error) {
        if (mJson.size() > MaximumPayloadBytes) return Fail(error, "editor_property_payload_too_large");
        Request request;
        unsigned seen = 0;
        bool mutation = false;
        std::string schema;
        SkipSpace();
        if (!Take('{')) return Fail(error, "editor_property_object_required");
        SkipSpace();
        if (!Take('}')) {
            for (;;) {
                std::string key;
                if (!String(key, 64)) return Fail(error, mError);
                const int index = KeyIndex(key);
                if (index < 0) return Fail(error, "editor_property_unknown_key");
                const unsigned bit = 1u << index;
                if (seen & bit) return Fail(error, "editor_property_duplicate_key");
                seen |= bit;
                SkipSpace();
                if (!Take(':')) return Fail(error, "editor_property_colon_required");
                SkipSpace();
                if (index == 0 || index == 3 || index == 4) {
                    std::string value;
                    if (!String(value, index == 0 ? 64 : MaximumIdentityBytes)) return Fail(error, mError);
                    if (index == 0) schema = std::move(value);
                    else if (index == 3) request.partId = std::move(value);
                    else request.bindingIdentity = std::move(value);
                } else if (index == 1 || index == 8 || index == 9) {
                    bool value = false;
                    if (!Boolean(value)) return Fail(error, "editor_property_boolean_required");
                    if (index == 1) mutation = value;
                    else if (index == 8) request.enabled = value;
                    else request.castShadows = value;
                } else if (index == 2) {
                    if (!Unsigned(request.expectedDocumentRevision)) return Fail(error, "editor_property_revision_invalid");
                } else if (index == 5) {
                    if (!Take('[')) return Fail(error, "editor_property_color_array_required");
                    float values[3] = {};
                    for (unsigned n = 0; n < 3; ++n) {
                        SkipSpace();
                        double value = 0;
                        if (!Number(value)) return Fail(error, "editor_property_finite_number_required");
                        if (value < 0 || value > 1) return Fail(error, "editor_property_color_out_of_range");
                        values[n] = static_cast<float>(value);
                        SkipSpace();
                        if (n < 2 && !Take(',')) return Fail(error, "editor_property_three_color_values_required");
                    }
                    if (!Take(']')) return Fail(error, "editor_property_three_color_values_required");
                    request.colorLinear = { values[0], values[1], values[2] };
                } else {
                    double value = 0;
                    if (!Number(value)) return Fail(error, "editor_property_finite_number_required");
                    if (index == 6) {
                        if (value < 0.1 || value > 64) return Fail(error, "editor_property_radius_out_of_range");
                        request.radiusMeters = static_cast<float>(value);
                    } else {
                        if (value < 0 || value > 10000) return Fail(error, "editor_property_intensity_out_of_range");
                        request.intensityRelative = static_cast<float>(value);
                    }
                }
                SkipSpace();
                if (Take('}')) break;
                if (!Take(',')) return Fail(error, "editor_property_comma_or_end_required");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mJson.size()) return Fail(error, "editor_property_trailing_content");
        if (seen != 1023) return Fail(error, "editor_property_required_field_missing");
        if (schema != Schema) return Fail(error, "editor_property_schema_unsupported");
        if (!mutation) return Fail(error, "editor_property_mutation_consent_required");
        if (!ValidateIdentity(request, error) || !ValidateParameters(request, error)) return false;
        output = std::move(request);
        error.clear();
        return true;
    }
    bool ParseMaterial(MaterialRequest& output, std::string& error) {
        if (mJson.size() > MaximumPayloadBytes) return Fail(error, "editor_property_payload_too_large");
        MaterialRequest request;
        unsigned seen = 0;
        bool mutation = false;
        std::string schema;
        SkipSpace();
        if (!Take('{')) return Fail(error, "editor_property_object_required");
        SkipSpace();
        if (!Take('}')) {
            for (;;) {
                std::string key;
                if (!String(key, 64)) return Fail(error, mError);
                const int index = MaterialKeyIndex(key);
                if (index < 0) return Fail(error, "editor_property_unknown_key");
                const unsigned bit = 1u << index;
                if (seen & bit) return Fail(error, "editor_property_duplicate_key");
                seen |= bit;
                SkipSpace();
                if (!Take(':')) return Fail(error, "editor_property_colon_required");
                SkipSpace();
                if (index == 0 || index == 3 || index == 4) {
                    std::string value;
                    if (!String(value, index == 0 ? 64 : MaximumIdentityBytes)) return Fail(error, mError);
                    if (index == 0) schema = std::move(value);
                    else if (index == 3) request.partId = std::move(value);
                    else request.bindingIdentity = std::move(value);
                } else if (index == 1) {
                    if (!Boolean(mutation)) return Fail(error, "editor_property_boolean_required");
                } else if (index == 2) {
                    if (!Unsigned(request.expectedDocumentRevision)) return Fail(error, "editor_property_revision_invalid");
                } else if (index == 5) {
                    if (!Take('[')) return Fail(error, "editor_property_color_array_required");
                    float values[3] = {};
                    for (unsigned n = 0; n < 3; ++n) {
                        SkipSpace();
                        double value = 0;
                        if (!Number(value)) return Fail(error, "editor_property_finite_number_required");
                        // Check source precision before float32 narrowing.
                        if (value < 0 || value > 1) return Fail(error, "editor_property_color_out_of_range");
                        values[n] = static_cast<float>(value);
                        SkipSpace();
                        if (n < 2 && !Take(',')) return Fail(error, "editor_property_three_color_values_required");
                    }
                    if (!Take(']')) return Fail(error, "editor_property_three_color_values_required");
                    request.baseColorLinear = { values[0], values[1], values[2] };
                } else {
                    double value = 0;
                    if (!Number(value)) return Fail(error, "editor_property_finite_number_required");
                    if (value < 0 || value > 1) return Fail(error, index == 6 ?
                        "editor_property_roughness_out_of_range" : "editor_property_metallic_out_of_range");
                    if (index == 6) request.roughness = static_cast<float>(value);
                    else request.metallic = static_cast<float>(value);
                }
                SkipSpace();
                if (Take('}')) break;
                if (!Take(',')) return Fail(error, "editor_property_comma_or_end_required");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mJson.size()) return Fail(error, "editor_property_trailing_content");
        if (seen != 255) return Fail(error, "editor_property_required_field_missing");
        if (schema != MaterialSchema) return Fail(error, "editor_property_schema_unsupported");
        if (!mutation) return Fail(error, "editor_property_mutation_consent_required");
        if (!ValidateIdentity(request, error) || !ValidateMaterialParameters(request, error)) return false;
        output = std::move(request);
        error.clear();
        return true;
    }
private:
    const std::string& mJson;
    size_t mPos = 0;
    const char* mError = "editor_property_string_invalid";
    static int KeyIndex(const std::string& key) {
        static const char* keys[] = { "schema", "allowMutation", "expectedDocumentRevision", "partId",
            "bindingIdentity", "colorLinear", "radiusMeters", "intensityRelative", "enabled", "castShadows" };
        for (int i = 0; i < 10; ++i) if (key == keys[i]) return i;
        return -1;
    }
    static int MaterialKeyIndex(const std::string& key) {
        static const char* keys[] = { "schema", "allowMutation", "expectedDocumentRevision", "partId",
            "bindingIdentity", "baseColorLinear", "roughness", "metallic" };
        for (int i = 0; i < 8; ++i) if (key == keys[i]) return i;
        return -1;
    }
    void SkipSpace() {
        while (mPos < mJson.size() && (mJson[mPos] == ' ' || mJson[mPos] == '\t' ||
            mJson[mPos] == '\r' || mJson[mPos] == '\n')) ++mPos;
    }
    bool Take(char value) { if (mPos == mJson.size() || mJson[mPos] != value) return false; ++mPos; return true; }
    bool Bad(const char* reason) { mError = reason; return false; }
    bool Boolean(bool& output) {
        if (mJson.compare(mPos, 4, "true") == 0) { mPos += 4; output = true; return true; }
        if (mJson.compare(mPos, 5, "false") == 0) { mPos += 5; output = false; return true; }
        return false;
    }
    bool Unsigned(uint64_t& output) {
        const size_t start = mPos;
        uint64_t value = 0;
        while (mPos < mJson.size() && mJson[mPos] >= '0' && mJson[mPos] <= '9') {
            const uint64_t digit = static_cast<uint64_t>(mJson[mPos++] - '0');
            if (value > ((std::numeric_limits<uint64_t>::max)() - digit) / 10) return false;
            value = value * 10 + digit;
        }
        if (mPos == start || (mPos - start > 1 && mJson[start] == '0')) return false;
        output = value;
        return true;
    }
    bool Number(double& output) {
        const size_t start = mPos;
        Take('-');
        if (Take('0')) {
            if (mPos < mJson.size() && mJson[mPos] >= '0' && mJson[mPos] <= '9') return false;
        } else {
            if (mPos == mJson.size() || mJson[mPos] < '1' || mJson[mPos] > '9') return false;
            while (mPos < mJson.size() && mJson[mPos] >= '0' && mJson[mPos] <= '9') ++mPos;
        }
        if (Take('.')) {
            const size_t startFraction = mPos;
            while (mPos < mJson.size() && mJson[mPos] >= '0' && mJson[mPos] <= '9') ++mPos;
            if (mPos == startFraction) return false;
        }
        if (Take('e') || Take('E')) {
            if (!Take('+')) Take('-');
            const size_t startExponent = mPos;
            while (mPos < mJson.size() && mJson[mPos] >= '0' && mJson[mPos] <= '9') ++mPos;
            if (mPos == startExponent) return false;
        }
        if (mPos - start > 128) return false;
        std::istringstream token(mJson.substr(start, mPos - start));
        token.imbue(std::locale::classic());
        token >> output;
        return !token.fail() && token.eof() && std::isfinite(output);
    }
    bool Hex4(uint32_t& output) {
        uint32_t value = 0;
        for (unsigned i = 0; i < 4; ++i) {
            if (mPos == mJson.size()) return Bad("editor_property_unicode_escape_invalid");
            const char c = mJson[mPos++];
            unsigned digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return Bad("editor_property_unicode_escape_invalid");
            value = (value << 4) | digit;
        }
        output = value;
        return true;
    }
    static void AppendCodePoint(std::string& output, uint32_t cp) {
        if (cp <= 0x7f) output.push_back(static_cast<char>(cp));
        else if (cp <= 0x7ff) {
            output.push_back(static_cast<char>(0xc0 | (cp >> 6))); output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else if (cp <= 0xffff) {
            output.push_back(static_cast<char>(0xe0 | (cp >> 12))); output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        } else {
            output.push_back(static_cast<char>(0xf0 | (cp >> 18))); output.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3f))); output.push_back(static_cast<char>(0x80 | (cp & 0x3f)));
        }
    }
    bool String(std::string& output, size_t limit) {
        if (!Take('"')) return Bad("editor_property_string_required");
        std::string value;
        while (mPos < mJson.size()) {
            const unsigned char c = static_cast<unsigned char>(mJson[mPos++]);
            if (c == '"') {
                if (!ValidText(value)) return Bad("editor_property_text_invalid");
                output = std::move(value);
                return true;
            }
            if (c < 0x20) return Bad("editor_property_text_invalid");
            if (c != '\\') value.push_back(static_cast<char>(c));
            else {
                if (mPos == mJson.size()) return Bad("editor_property_escape_invalid");
                switch (mJson[mPos++]) {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'b': case 'f': case 'n': case 'r': case 't': return Bad("editor_property_text_invalid");
                case 'u': {
                    uint32_t cp = 0;
                    if (!Hex4(cp)) return false;
                    if (cp >= 0xd800 && cp <= 0xdbff) {
                        if (!Take('\\') || !Take('u')) return Bad("editor_property_surrogate_invalid");
                        uint32_t low = 0;
                        if (!Hex4(low)) return false;
                        if (low < 0xdc00 || low > 0xdfff) return Bad("editor_property_surrogate_invalid");
                        cp = 0x10000 + ((cp - 0xd800) << 10) + low - 0xdc00;
                    } else if (cp >= 0xdc00 && cp <= 0xdfff) return Bad("editor_property_surrogate_invalid");
                    AppendCodePoint(value, cp);
                    break;
                }
                default: return Bad("editor_property_escape_invalid");
                }
            }
            if (value.size() > limit) return Bad("editor_property_string_too_large");
        }
        return Bad("editor_property_string_unterminated");
    }
};
} // namespace Detail

inline bool Parse(const std::string& json, Request& output, std::string& error) {
    return Detail::Reader(json).Parse(output, error);
}
inline bool ParseMaterial(const std::string& json, MaterialRequest& output, std::string& error) {
    return Detail::Reader(json).ParseMaterial(output, error);
}
} // namespace AiNativeEditorProperty
