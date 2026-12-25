#pragma once

#include "AiDataChangeJournal.h"

#include <cstdint>
#include <limits>
#include <string>
#include <utility>

struct AiDataTextReadQuery {
    std::string evidenceId;
    size_t maxBytes = 256 * 1024;
};

// This boundary accepts only the journal's bounded flat query schema. It does
// not parse arbitrary JSON trees or derive data coverage from client input.
namespace AiDataChangeQueryJson {
class Parser {
public:
    explicit Parser(const std::string& text) : mText(text) {}

    bool Parse(AiDataChangeQuery& output, std::string& error) {
        if (mText.size() > 4096) return Fail(error, "query_payload_too_large");
        AiDataChangeQuery query;
        uint32_t seen = 0;
        SkipSpace();
        if (!Consume('{')) return Fail(error, "expected_query_object");
        SkipSpace();
        if (!Consume('}')) {
            for (;;) {
                std::string key;
                if (!ParseString(key)) return FinishFailure(error);
                const int index = KeyIndex(key);
                if (index < 0) return Fail(error, "unknown_query_key");
                const uint32_t bit = uint32_t(1) << index;
                if (seen & bit) return Fail(error, "duplicate_query_key");
                seen |= bit;
                SkipSpace();
                if (!Consume(':')) return Fail(error, "expected_query_colon");
                SkipSpace();
                if (index < 4) {
                    uint64_t value = 0;
                    if (!ParseUnsigned(value)) return FinishFailure(error);
                    if (index == 0) query.epoch = value;
                    else if (index == 1) query.afterSequence = value;
                    else if (index == 2) {
                        if (value == 0 || value > AiDataChangeJournal::MaxQueryEvents)
                            return Fail(error, "query_limit_out_of_range");
                        query.limit = static_cast<size_t>(value);
                    } else query.sessionId = value;
                } else {
                    std::string value;
                    if (!ParseString(value)) return FinishFailure(error);
                    switch (index) {
                    case 4: query.provider = std::move(value); break;
                    case 5: query.domain = std::move(value); break;
                    case 6: query.objectId = std::move(value); break;
                    case 7: query.field = std::move(value); break;
                    case 8: query.stage = std::move(value); break;
                    case 9: query.requestId = std::move(value); break;
                    case 10: query.correlationId = std::move(value); break;
                    case 11: query.operationId = std::move(value); break;
                    }
                }
                SkipSpace();
                if (Consume('}')) break;
                if (!Consume(',')) return Fail(error, "expected_query_comma_or_end");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mText.size()) return Fail(error, "trailing_query_content");
        output = std::move(query);
        error.clear();
        return true;
    }

    bool ParseTextEvidence(AiDataTextReadQuery& output, std::string& error) {
        if (mText.size() > 4096) return Fail(error, "query_payload_too_large");
        AiDataTextReadQuery query;
        uint32_t seen = 0;
        SkipSpace();
        if (!Consume('{')) return Fail(error, "expected_query_object");
        SkipSpace();
        if (!Consume('}')) {
            for (;;) {
                std::string key;
                if (!ParseString(key)) return FinishFailure(error);
                const uint32_t bit = key == "evidenceId" ? 1 : (key == "maxBytes" ? 2 : 0);
                if (!bit) return Fail(error, "unknown_text_evidence_query_key");
                if (seen & bit) return Fail(error, "duplicate_text_evidence_query_key");
                seen |= bit;
                SkipSpace();
                if (!Consume(':')) return Fail(error, "expected_query_colon");
                SkipSpace();
                if (bit == 1) {
                    if (!ParseString(query.evidenceId)) return FinishFailure(error);
                } else {
                    uint64_t bytes = 0;
                    if (!ParseUnsigned(bytes)) return FinishFailure(error);
                    if (!bytes || bytes > 256 * 1024) return Fail(error, "text_evidence_read_budget_invalid");
                    query.maxBytes = static_cast<size_t>(bytes);
                }
                SkipSpace();
                if (Consume('}')) break;
                if (!Consume(',')) return Fail(error, "expected_query_comma_or_end");
                SkipSpace();
            }
        }
        SkipSpace();
        if (mPos != mText.size()) return Fail(error, "trailing_query_content");
        if (!(seen & 1) || query.evidenceId.empty()) return Fail(error, "text_evidence_id_required");
        for (unsigned char c : query.evidenceId) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-')) return Fail(error, "text_evidence_id_invalid");
        output = std::move(query);
        error.clear();
        return true;
    }

private:
    static constexpr size_t MaxStringBytes = 128;
    const std::string& mText;
    size_t mPos = 0;
    std::string mError;

    static int KeyIndex(const std::string& key) {
        static const char* const keys[] = {"epoch", "afterSequence", "limit", "sessionId",
            "provider", "domain", "objectId", "field", "stage", "requestId",
            "correlationId", "operationId"};
        for (int i = 0; i < 12; ++i) if (key == keys[i]) return i;
        return -1;
    }
    bool SetError(const char* reason) {
        if (mError.empty()) mError = reason;
        return false;
    }
    bool FinishFailure(std::string& error) {
        error = mError;
        return false;
    }
    bool Fail(std::string& error, const char* reason) {
        SetError(reason);
        return FinishFailure(error);
    }
    void SkipSpace() {
        while (mPos < mText.size()) {
            const char c = mText[mPos];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++mPos;
        }
    }
    bool Consume(char c) {
        if (mPos == mText.size() || mText[mPos] != c) return false;
        ++mPos;
        return true;
    }
    bool ParseUnsigned(uint64_t& output) {
        if (mPos == mText.size() || mText[mPos] < '0' || mText[mPos] > '9')
            return SetError("expected_unsigned_integer");
        const size_t start = mPos;
        uint64_t value = 0;
        while (mPos < mText.size() && mText[mPos] >= '0' && mText[mPos] <= '9') {
            const uint64_t digit = static_cast<uint64_t>(mText[mPos] - '0');
            if (value > ((std::numeric_limits<uint64_t>::max)() - digit) / 10)
                return SetError("unsigned_integer_overflow");
            value = value * 10 + digit;
            ++mPos;
        }
        if (mPos - start > 1 && mText[start] == '0') return SetError("integer_leading_zero");
        if (mPos < mText.size()) {
            const char next = mText[mPos];
            if (next != ',' && next != '}' && next != ' ' && next != '\t' && next != '\r' && next != '\n')
                return SetError("invalid_unsigned_integer_token");
        }
        output = value;
        return true;
    }
    bool ParseHex4(uint32_t& output) {
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            if (mPos == mText.size()) return SetError("incomplete_unicode_escape");
            const char c = mText[mPos++];
            uint32_t digit = 0;
            if (c >= '0' && c <= '9') digit = static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') digit = static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') digit = static_cast<uint32_t>(c - 'A' + 10);
            else return SetError("invalid_unicode_escape");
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
    bool AppendRawUtf8(std::string& output, unsigned char first) {
        const size_t start = mPos - 1;
        int continuationCount = 0;
        uint32_t value = 0;
        uint32_t minimum = 0;
        if (first >= 0xc2 && first <= 0xdf) {
            continuationCount = 1; value = first & 0x1f; minimum = 0x80;
        } else if (first >= 0xe0 && first <= 0xef) {
            continuationCount = 2; value = first & 0x0f; minimum = 0x800;
        } else if (first >= 0xf0 && first <= 0xf4) {
            continuationCount = 3; value = first & 0x07; minimum = 0x10000;
        } else return SetError("invalid_utf8_lead_byte");
        for (int i = 0; i < continuationCount; ++i) {
            if (mPos == mText.size()) return SetError("incomplete_utf8_sequence");
            const unsigned char next = static_cast<unsigned char>(mText[mPos++]);
            if ((next & 0xc0) != 0x80) return SetError("invalid_utf8_continuation");
            value = (value << 6) | (next & 0x3f);
        }
        if (value < minimum || value > 0x10ffff || (value >= 0xd800 && value <= 0xdfff))
            return SetError("invalid_utf8_code_point");
        output.append(mText, start, mPos - start);
        return true;
    }
    bool ParseString(std::string& output) {
        if (!Consume('"')) return SetError("expected_query_string");
        std::string value;
        while (mPos < mText.size()) {
            const unsigned char c = static_cast<unsigned char>(mText[mPos++]);
            if (c == '"') { output = std::move(value); return true; }
            if (c < 0x20) return SetError("unescaped_string_control");
            if (c >= 0x80) {
                if (!AppendRawUtf8(value, c)) return false;
            } else if (c != '\\') value.push_back(static_cast<char>(c));
            else {
                if (mPos == mText.size()) return SetError("incomplete_string_escape");
                switch (mText[mPos++]) {
                case '"': value.push_back('"'); break;
                case '\\': value.push_back('\\'); break;
                case '/': value.push_back('/'); break;
                case 'b': value.push_back('\b'); break;
                case 'f': value.push_back('\f'); break;
                case 'n': value.push_back('\n'); break;
                case 'r': value.push_back('\r'); break;
                case 't': value.push_back('\t'); break;
                case 'u': {
                    uint32_t codePoint = 0;
                    if (!ParseHex4(codePoint)) return false;
                    if (codePoint >= 0xd800 && codePoint <= 0xdbff) {
                        if (!Consume('\\') || !Consume('u')) return SetError("missing_low_surrogate");
                        uint32_t low = 0;
                        if (!ParseHex4(low)) return false;
                        if (low < 0xdc00 || low > 0xdfff) return SetError("invalid_low_surrogate");
                        codePoint = 0x10000 + ((codePoint - 0xd800) << 10) + (low - 0xdc00);
                    } else if (codePoint >= 0xdc00 && codePoint <= 0xdfff)
                        return SetError("unpaired_low_surrogate");
                    AppendCodePoint(value, codePoint);
                    break;
                }
                default: return SetError("invalid_string_escape");
                }
            }
            if (value.size() > MaxStringBytes) return SetError("query_string_too_large");
        }
        return SetError("unterminated_query_string");
    }
};
} // namespace AiDataChangeQueryJson

// On rejection, output remains unchanged. Error strings are stable static reason
// codes only; they never reflect positions or untrusted selector values.
inline bool AiParseDataChangeQueryJson(const std::string& json,
    AiDataChangeQuery& output, std::string& error) {
    return AiDataChangeQueryJson::Parser(json).Parse(output, error);
}

inline bool AiParseDataTextEvidenceReadJson(const std::string& json,
    AiDataTextReadQuery& output, std::string& error) {
    return AiDataChangeQueryJson::Parser(json).ParseTextEvidence(output, error);
}
