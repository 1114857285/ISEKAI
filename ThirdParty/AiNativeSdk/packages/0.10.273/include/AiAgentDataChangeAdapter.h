#pragma once

#include "AiAgentToolRuntime.h"
#include "AiDataChangeQueryParser.h"
#include <cstring>
#include <set>

// The existing JSONL endpoint flattens tool input into a transport envelope.
// Only extract its top-level queryJson string: searching for substrings would
// confuse escaped/nested selector requestId with the Agent's audit requestId.
// Query semantics remain exclusively AiParseDataChangeQueryJson's authority.
namespace AiAgentDataChangeInput {
class Reader {
public:
    explicit Reader(const std::string& raw) : mRaw(raw) {}

    bool Read(std::string& output, std::string& error) {
        if (mRaw.size() > 16384) return Fail(error, "data_query_envelope_too_large");
        SkipSpace();
        if (!Take('{')) return Fail(error, "data_query_envelope_object_required");
        SkipSpace();
        std::set<std::string> keys;
        std::string query;
        bool hasQuery = false;
        if (!Take('}')) {
            for (;;) {
                std::string key;
                if (!String(key, 128)) return Fail(error, mError);
                if (!keys.insert(key).second) return Fail(error, "duplicate_data_query_envelope_key");
                if (!KnownKey(key)) return Fail(error, "unknown_data_query_input");
                SkipSpace();
                if (!Take(':')) return Fail(error, "data_query_envelope_colon_required");
                SkipSpace();
                if (key == "queryJson") {
                    if (!String(query, 4096)) return Fail(error, mError);
                    hasQuery = true;
                } else if (key == "timeoutMs") {
                    if (!Unsigned()) return Fail(error, "data_query_envelope_integer_required");
                } else if (key == "correlationId" || key == "sessionId" || key == "transactionId") {
                    if (!Literal("null")) {
                        std::string ignored;
                        if (!String(ignored, 4096)) return Fail(error, mError);
                    }
                } else {
                    std::string ignored;
                    if (!String(ignored, 4096)) return Fail(error, mError);
                }
                SkipSpace();
                if (Take('}')) break;
                if (!Take(',')) return Fail(error, "data_query_envelope_comma_or_end_required");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mRaw.size()) return Fail(error, "trailing_data_query_envelope_content");
        if (!hasQuery) return Fail(error, "query_json_required");
        output = std::move(query);
        error.clear();
        return true;
    }

    // New Editor mutation tools cannot trust the legacy permissive Bridge
    // scalar extractors. This validates their complete flat input first; the
    // Editor remains the authority for ownership/history/world mutation.
    bool ValidateEditorEdit(std::string& error) {
        if (mRaw.size() > 16384) return Fail(error, "editor_edit_envelope_too_large");
        SkipSpace();
        if (!Take('{')) return Fail(error, "editor_edit_envelope_object_required");
        SkipSpace();
        std::set<std::string> keys;
        std::string action, selector;
        bool mutationConsent = false;
        if (!Take('}')) {
            for (;;) {
                std::string key;
                if (!String(key, 128)) return Fail(error, mError);
                if (!keys.insert(key).second) return Fail(error, "duplicate_editor_edit_key");
                SkipSpace();
                if (!Take(':')) return Fail(error, "editor_edit_colon_required");
                SkipSpace();
                if (key == "action" || key == "selector") {
                    std::string value;
                    if (!String(value, key == "selector" ? 96 : 128)) return Fail(error, mError);
                    if (key == "action") action = std::move(value);
                    else selector = std::move(value);
                } else if (key == "allowMutation" || key == "lightEnabled" || key == "lightCastShadows") {
                    bool value = false;
                    if (Literal("true")) value = true;
                    else if (!Literal("false")) return Fail(error, "editor_edit_boolean_required");
                    if (key == "allowMutation") mutationConsent = value;
                } else if (key == "position" || key == "rotationEulerRadians" || key == "scale" || key == "lightColor") {
                    if (!Take('[')) return Fail(error, "editor_edit_array_required");
                    for (int i = 0; i < 3; ++i) {
                        SkipSpace();
                        double number;
                        if (!Number(number)) return Fail(error, "editor_edit_finite_number_required");
                        if (key == "position" && (number < -4096 || number > 4096)) return Fail(error, "editor_edit_position_out_of_range");
                        if (key == "scale" && (number < 0.01 || number > 64)) return Fail(error, "editor_edit_scale_out_of_range");
                        if (key == "lightColor" && (number < 0 || number > 1)) return Fail(error, "editor_edit_light_color_out_of_range");
                        SkipSpace();
                        if (i < 2 && !Take(',')) return Fail(error, "editor_edit_three_values_required");
                    }
                    if (!Take(']')) return Fail(error, "editor_edit_three_values_required");
                } else if (key == "lightRadius" || key == "lightIntensity") {
                    double number;
                    if (!Number(number)) return Fail(error, "editor_edit_finite_number_required");
                    if (key == "lightRadius" && (number < 0.1 || number > 64)) return Fail(error, "editor_edit_light_radius_out_of_range");
                    if (key == "lightIntensity" && (number < 0 || number > 10000)) return Fail(error, "editor_edit_light_intensity_out_of_range");
                } else if (KnownKey(key) && key != "queryJson") {
                    if (key == "timeoutMs") {
                        if (!Unsigned()) return Fail(error, "editor_edit_envelope_integer_required");
                    } else if ((key == "correlationId" || key == "sessionId" || key == "transactionId") && Literal("null")) {
                        // These nullable fields are transport identities, not input.
                    } else {
                        std::string ignored;
                        if (!String(ignored, 4096)) return Fail(error, mError);
                    }
                } else return Fail(error, "unknown_editor_edit_input");
                SkipSpace();
                if (Take('}')) break;
                if (!Take(',')) return Fail(error, "editor_edit_comma_or_end_required");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mRaw.size()) return Fail(error, "trailing_editor_edit_content");
        if (action != "create_point_light" && action != "set_transform" && action != "set_point_light")
            return Fail(error, "editor_edit_action_invalid");
        if (selector.empty()) return Fail(error, "editor_edit_selector_required");
        if (!mutationConsent) return Fail(error, "editor_edit_mutation_consent_required");
        if (action != "set_point_light" && !keys.count("position")) return Fail(error, "editor_edit_position_required");
        if (action != "set_transform") {
            for (const char* required : { "lightColor", "lightRadius", "lightIntensity", "lightEnabled", "lightCastShadows" })
                if (!keys.count(required)) return Fail(error, "editor_edit_light_parameters_required");
        }
        error.clear();
        return true;
    }

private:
    const std::string& mRaw;
    size_t mPos = 0;
    const char* mError = "invalid_data_query_envelope_string";

    static bool KnownKey(const std::string& key) {
        static const char* keys[] = { "queryJson", "cmd", "protocolVersion", "requestId",
            "correlationId", "toolId", "toolVersion", "executionProfile", "sessionId",
            "transactionId", "invokeMode", "timeoutMs" };
        for (const char* item : keys) if (key == item) return true;
        return false;
    }
    bool Fail(std::string& error, const char* reason) {
        error = reason;
        return false;
    }
    bool Bad(const char* reason) { mError = reason; return false; }
    void SkipSpace() {
        while (mPos < mRaw.size() && (mRaw[mPos] == ' ' || mRaw[mPos] == '\t' ||
            mRaw[mPos] == '\r' || mRaw[mPos] == '\n')) ++mPos;
    }
    bool Take(char c) {
        if (mPos == mRaw.size() || mRaw[mPos] != c) return false;
        ++mPos;
        return true;
    }
    bool Literal(const char* value) {
        const size_t count = std::strlen(value);
        if (mRaw.compare(mPos, count, value) != 0) return false;
        mPos += count;
        return true;
    }
    bool Unsigned() {
        const size_t start = mPos;
        uint64_t value = 0;
        while (mPos < mRaw.size() && mRaw[mPos] >= '0' && mRaw[mPos] <= '9') {
            const uint64_t digit = static_cast<uint64_t>(mRaw[mPos++] - '0');
            if (value > ((std::numeric_limits<uint64_t>::max)() - digit) / 10) return false;
            value = value * 10 + digit;
        }
        if (mPos == start || (mPos - start > 1 && mRaw[start] == '0')) return false;
        return mPos - start <= 20;
    }
    bool Number(double& output) {
        const size_t start = mPos;
        Take('-');
        if (Take('0')) {
            if (mPos < mRaw.size() && mRaw[mPos] >= '0' && mRaw[mPos] <= '9') return false;
        } else {
            if (mPos == mRaw.size() || mRaw[mPos] < '1' || mRaw[mPos] > '9') return false;
            while (mPos < mRaw.size() && mRaw[mPos] >= '0' && mRaw[mPos] <= '9') ++mPos;
        }
        if (Take('.')) {
            const size_t fraction = mPos;
            while (mPos < mRaw.size() && mRaw[mPos] >= '0' && mRaw[mPos] <= '9') ++mPos;
            if (mPos == fraction) return false;
        }
        if (Take('e') || Take('E')) {
            if (!Take('+')) Take('-');
            const size_t exponent = mPos;
            while (mPos < mRaw.size() && mRaw[mPos] >= '0' && mRaw[mPos] <= '9') ++mPos;
            if (mPos == exponent) return false;
        }
        if (mPos - start > 128) return false;
        std::istringstream token(mRaw.substr(start, mPos - start));
        token.imbue(std::locale::classic());
        token >> output;
        return !token.fail() && token.eof() && std::isfinite(output) &&
            output >= -(std::numeric_limits<float>::max)() && output <= (std::numeric_limits<float>::max)();
    }
    bool Hex4(uint32_t& output) {
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            if (mPos == mRaw.size()) return Bad("incomplete_data_query_unicode_escape");
            const char c = mRaw[mPos++];
            uint32_t digit;
            if (c >= '0' && c <= '9') digit = c - '0';
            else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
            else return Bad("invalid_data_query_unicode_escape");
            value = (value << 4) | digit;
        }
        output = value;
        return true;
    }
    static void AppendCodePoint(std::string& output, uint32_t value) {
        if (value <= 0x7f) output.push_back(static_cast<char>(value));
        else if (value <= 0x7ff) {
            output.push_back(static_cast<char>(0xc0 | (value >> 6)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        } else if (value <= 0xffff) {
            output.push_back(static_cast<char>(0xe0 | (value >> 12)));
            output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        } else {
            output.push_back(static_cast<char>(0xf0 | (value >> 18)));
            output.push_back(static_cast<char>(0x80 | ((value >> 12) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | ((value >> 6) & 0x3f)));
            output.push_back(static_cast<char>(0x80 | (value & 0x3f)));
        }
    }
    bool String(std::string& output, size_t byteLimit) {
        if (!Take('"')) return Bad("data_query_envelope_string_required");
        std::string value;
        while (mPos < mRaw.size()) {
            const unsigned char c = static_cast<unsigned char>(mRaw[mPos++]);
            if (c == '"') {
                if (!AiDataChangeJson::ValidUtf8(value)) return Bad("invalid_data_query_envelope_utf8");
                output = std::move(value);
                return true;
            }
            if (c < 0x20) return Bad("unescaped_data_query_envelope_control");
            if (c != '\\') value.push_back(static_cast<char>(c));
            else {
                if (mPos == mRaw.size()) return Bad("incomplete_data_query_envelope_escape");
                switch (mRaw[mPos++]) {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'b': value.push_back('\b'); break;
                case 'f': value.push_back('\f'); break;
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                case 'u': {
                    uint32_t valueCodePoint;
                    if (!Hex4(valueCodePoint)) return false;
                    if (valueCodePoint >= 0xd800 && valueCodePoint <= 0xdbff) {
                        if (!Take('\\') || !Take('u')) return Bad("missing_data_query_low_surrogate");
                        uint32_t low;
                        if (!Hex4(low)) return false;
                        if (low < 0xdc00 || low > 0xdfff) return Bad("invalid_data_query_low_surrogate");
                        valueCodePoint = 0x10000 + ((valueCodePoint - 0xd800) << 10) + (low - 0xdc00);
                    } else if (valueCodePoint >= 0xdc00 && valueCodePoint <= 0xdfff)
                        return Bad("unpaired_data_query_low_surrogate");
                    AppendCodePoint(value, valueCodePoint);
                    break;
                }
                default: return Bad("invalid_data_query_envelope_escape");
                }
            }
            if (value.size() > byteLimit) return Bad("data_query_envelope_string_too_large");
        }
        return Bad("unterminated_data_query_envelope_string");
    }
};
} // namespace AiAgentDataChangeInput

inline bool ValidateAiEditorConstructionEditEnvelope(const std::string& rawEnvelope, std::string& error) {
    return AiAgentDataChangeInput::Reader(rawEnvelope).ValidateEditorEdit(error);
}

// QuerySource is an engine-owned read-only binding, not a second journal.
// It supplies GetDataChanges(AiDataChangeQuery) with the shared result type.
// The SDK must not depend on or distribute one project's concrete RuntimeHost.
template<class QuerySource>
inline AiAgentToolHandlerResult AiInvokeAgentDataChanges(
    const QuerySource& host, const std::string& rawEnvelope) {
    AiAgentToolHandlerResult result;
    std::string queryJson, error;
    AiDataChangeQuery query;
    if (!AiAgentDataChangeInput::Reader(rawEnvelope).Read(queryJson, error) ||
        !AiParseDataChangeQueryJson(queryJson, query, error)) {
        result.errorDomain = "Schema";
        result.errorCode = error;
        result.errorMessage = "data.get_changes requires a bounded queryJson string using the exact native query schema.";
        return result;
    }
    const auto changes = host.GetDataChanges(query);
    result.outputSummaryJson = changes.ToJson();
    if (!changes.enabled) {
        result.errorDomain = "Data";
        result.errorCode = "data_capture_disabled";
        result.errorMessage = "Native data capture is disabled; no recorded-history conclusion is available.";
        result.retryDisposition = "after_state_change";
        return result;
    }
    result.status = AiAgentToolStatus::Completed;
    result.resultAvailable = true;
    return result;
}

template<class QuerySource>
inline AiAgentToolHandlerResult AiInvokeAgentDataTextEvidence(
    const QuerySource& host, const std::string& rawEnvelope) {
    AiAgentToolHandlerResult result;
    std::string queryJson, error;
    AiDataTextReadQuery query;
    if (!AiAgentDataChangeInput::Reader(rawEnvelope).Read(queryJson, error) ||
        !AiParseDataTextEvidenceReadJson(queryJson, query, error)) {
        result.errorDomain = "Schema";
        result.errorCode = error;
        result.errorMessage = "data.get_text_evidence requires a bounded queryJson string with an opaque evidenceId.";
        return result;
    }
    const auto evidence = host.GetDataTextEvidence(query.evidenceId, query.maxBytes);
    result.outputSummaryJson = evidence.ToJson();
    if (evidence.status != "available") {
        result.errorDomain = "Data";
        result.errorCode = evidence.reason;
        result.errorMessage = "The referenced original body is unavailable; do not infer its contents.";
        result.retryDisposition = "after_state_change";
        return result;
    }
    result.status = AiAgentToolStatus::Completed;
    result.resultAvailable = true;
    return result;
}
