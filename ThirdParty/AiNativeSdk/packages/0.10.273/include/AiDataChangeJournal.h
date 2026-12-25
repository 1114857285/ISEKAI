#pragma once

// Explicit native write-boundary observation. This is not a memory watcher,
// replay log, or proof that a context link caused a value change. No IO occurs
// in Record; producers retain their authority even when capture is lost.
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

namespace AiDataChangeJson {
inline bool ValidUtf8(const std::string& text) {
    for (size_t i = 0; i < text.size();) {
        const unsigned char first = static_cast<unsigned char>(text[i++]);
        if (first <= 0x7f) continue;
        size_t remaining = 0;
        unsigned char secondMin = 0x80, secondMax = 0xbf;
        if (first >= 0xc2 && first <= 0xdf) remaining = 1;
        else if (first >= 0xe0 && first <= 0xef) {
            remaining = 2;
            if (first == 0xe0) secondMin = 0xa0;
            if (first == 0xed) secondMax = 0x9f;
        } else if (first >= 0xf0 && first <= 0xf4) {
            remaining = 3;
            if (first == 0xf0) secondMin = 0x90;
            if (first == 0xf4) secondMax = 0x8f;
        } else return false;
        if (text.size() - i < remaining) return false;
        const unsigned char second = static_cast<unsigned char>(text[i]);
        if (second < secondMin || second > secondMax) return false;
        for (size_t j = 1; j < remaining; ++j) {
            const unsigned char byte = static_cast<unsigned char>(text[i + j]);
            if (byte < 0x80 || byte > 0xbf) return false;
        }
        i += remaining;
    }
    return true;
}
inline std::string Quote(const std::string& text) {
    static const char hex[] = "0123456789abcdef";
    const bool validUtf8 = ValidUtf8(text);
    std::string out = "\"";
    for (unsigned char c : text) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            // Defensive for direct serializer calls outside Record. Actual
            // journal capture rejects invalid UTF-8, never stores this mapping.
            if (c < 0x20 || (!validUtf8 && c >= 0x80)) {
                out += "\\u00";
                out += hex[c >> 4];
                out += hex[c & 15];
            } else out += static_cast<char>(c);
        }
    }
    out += '"';
    return out;
}
}

// A reference is not a replacement value or an availability assertion. Only a
// verified store read may return the exact text; missing files remain unknown.
struct AiDataTextReference {
    std::string id;
    std::string sha256;
    std::string requestId;
    uint64_t bytes = 0;
    uint64_t sessionId = 0;
    bool operator==(const AiDataTextReference& other) const {
        return id == other.id && sha256 == other.sha256 && requestId == other.requestId &&
            bytes == other.bytes && sessionId == other.sessionId;
    }
    std::string ToJson() const {
        using AiDataChangeJson::Quote;
        return "{\"evidenceId\":" + Quote(id) + ",\"sha256\":" + Quote(sha256) +
            ",\"utf8Bytes\":" + std::to_string(bytes) + ",\"sessionId\":" + std::to_string(sessionId) +
            ",\"requestId\":" + Quote(requestId) + "}";
    }
};

struct AiDataValue {
    enum class Kind { Unknown, Bool, UInt64, Int64, Double, String, TextEvidence };
    Kind kind = Kind::Unknown;
    bool boolean = false;
    uint64_t unsignedInteger = 0;
    int64_t signedInteger = 0;
    double number = 0.0;
    std::string text = "not_recorded";
    AiDataTextReference reference;

    static AiDataValue Unknown(const std::string& reason = "not_recorded") {
        AiDataValue v; v.text = reason; return v;
    }
    static AiDataValue Bool(bool value) {
        AiDataValue v; v.kind = Kind::Bool; v.boolean = value; v.text.clear(); return v;
    }
    static AiDataValue UInt64(uint64_t value) {
        AiDataValue v; v.kind = Kind::UInt64; v.unsignedInteger = value; v.text.clear(); return v;
    }
    static AiDataValue Int64(int64_t value) {
        AiDataValue v; v.kind = Kind::Int64; v.signedInteger = value; v.text.clear(); return v;
    }
    static AiDataValue Double(double value) {
        if (!std::isfinite(value)) return Unknown("non_finite_value");
        AiDataValue v; v.kind = Kind::Double; v.number = value; v.text.clear(); return v;
    }
    static AiDataValue String(const std::string& value) {
        AiDataValue v; v.kind = Kind::String; v.text = value; return v;
    }
    static AiDataValue TextEvidence(const AiDataTextReference& value) {
        AiDataValue v; v.kind = Kind::TextEvidence; v.text.clear(); v.reference = value; return v;
    }
    bool operator==(const AiDataValue& other) const {
        if (kind != other.kind) return false;
        switch (kind) {
        case Kind::Unknown: case Kind::String: return text == other.text;
        case Kind::Bool: return boolean == other.boolean;
        case Kind::UInt64: return unsignedInteger == other.unsignedInteger;
        case Kind::Int64: return signedInteger == other.signedInteger;
        case Kind::Double: return number == other.number;
        case Kind::TextEvidence: return reference == other.reference;
        }
        return false;
    }
    std::string ToJson() const {
        using AiDataChangeJson::Quote;
        switch (kind) {
        case Kind::Unknown: return "{\"type\":\"unknown\",\"reason\":" + Quote(text) + "}";
        case Kind::Bool: return std::string("{\"type\":\"bool\",\"value\":") + (boolean ? "true}" : "false}");
        case Kind::UInt64: return "{\"type\":\"uint64\",\"value\":" + std::to_string(unsignedInteger) + "}";
        case Kind::Int64: return "{\"type\":\"int64\",\"value\":" + std::to_string(signedInteger) + "}";
        case Kind::String: return "{\"type\":\"string\",\"value\":" + Quote(text) + "}";
        case Kind::TextEvidence:
            return "{\"type\":\"text_evidence\",\"availability\":\"requires_verified_read\",\"reference\":" +
                reference.ToJson() + "}";
        case Kind::Double: {
            if (!std::isfinite(number)) return Unknown("non_finite_value").ToJson();
            std::ostringstream out;
            out.imbue(std::locale::classic());
            out.precision(std::numeric_limits<double>::max_digits10);
            out << "{\"type\":\"double\",\"value\":" << number << '}';
            return out.str();
        }
        }
        return Unknown("invalid_value_kind").ToJson();
    }
};

struct AiDataChangeContext {
    std::string provider;
    std::string domain;
    std::string objectId;
    std::string stage;
    uint64_t sessionId = 0;
    std::string requestId;
    std::string correlationId;
    std::string sourceDomain;
    std::string source;
    std::string unit;
    uint64_t updatedAtUnixMs = 0;
    std::string operationId;
    std::string operation;
    // Only an explicitly supplied link is represented. Same correlation or
    // previous write is never promoted into an observed cause.
    uint64_t causeSequence = 0;
    std::string causeKind = "unknown";
};

struct AiDataChangeEvent {
    uint64_t sequence = 0;
    uint64_t epoch = 0;
    AiDataChangeContext context;
    std::string field;
    AiDataValue before;
    AiDataValue after;
    uint64_t previousWriteSequence = 0;
    bool previousWriteKnown = false;
    bool causeLinkRecorded = false;

    std::string ToJson() const {
        using AiDataChangeJson::Quote;
        std::ostringstream out;
        out << "{\"sequence\":" << sequence << ",\"epoch\":" << epoch
            << ",\"provider\":" << Quote(context.provider)
            << ",\"domain\":" << Quote(context.domain)
            << ",\"objectId\":" << Quote(context.objectId)
            << ",\"field\":" << Quote(field)
            << ",\"stage\":" << Quote(context.stage)
            << ",\"sessionId\":" << context.sessionId
            << ",\"requestId\":" << Quote(context.requestId)
            << ",\"correlationId\":" << Quote(context.correlationId)
            << ",\"sourceDomain\":" << Quote(context.sourceDomain)
            << ",\"source\":" << Quote(context.source)
            << ",\"unit\":" << Quote(context.unit)
            << ",\"updatedAtUnixMs\":" << context.updatedAtUnixMs
            << ",\"operationId\":" << Quote(context.operationId)
            << ",\"operation\":" << Quote(context.operation)
            << ",\"before\":" << before.ToJson() << ",\"after\":" << after.ToJson()
            << ",\"previousWriteSequence\":" << previousWriteSequence
            << ",\"previousWriteKnown\":" << (previousWriteKnown ? "true" : "false")
            << ",\"causeSequence\":" << context.causeSequence
            << ",\"causeKind\":" << Quote(context.causeKind)
            << ",\"causeLinkRecorded\":" << (causeLinkRecorded ? "true" : "false") << '}';
        return out.str();
    }
};

struct AiDataChangeCoverage {
    std::string provider;
    std::string domain;
    std::string boundary;
    std::vector<std::string> fields;
};

struct AiDataChangeJournalConfig {
    bool enabled = false;
    size_t maxEvents = 256;
    size_t maxBytes = 256 * 1024;
    size_t maxValueBytes = 1024;
};

struct AiDataChangeQuery {
    uint64_t epoch = 0; // 0 means this process's current journal epoch.
    uint64_t afterSequence = 0;
    size_t limit = 32;
    std::string provider;
    std::string domain;
    std::string objectId;
    std::string field;
    std::string stage;
    uint64_t sessionId = 0;
    std::string requestId;
    std::string correlationId;
    std::string operationId;
};

struct AiDataChangeQueryResult {
    std::string status = "unknown";
    std::string reason;
    bool enabled = false;
    uint64_t epoch = 0;
    uint64_t earliestSequence = 0;
    uint64_t latestSequence = 0;
    uint64_t nextAfterSequence = 0;
    uint64_t lostEvents = 0;
    uint64_t oversizeEvents = 0;
    uint64_t invalidUtf8Events = 0;
    std::string lastCaptureRejectionReason;
    size_t retainedBytes = 0;
    size_t maxEvents = 0;
    size_t maxBytes = 0;
    size_t maxValueBytes = 0;
    bool historyGap = false;
    bool truncated = false;
    std::vector<AiDataChangeCoverage> coverage;
    std::vector<AiDataChangeEvent> events;

    std::string ToJson() const {
        using AiDataChangeJson::Quote;
        std::ostringstream out;
        out << "{\"schema\":\"ai.native.data_changes.v2\",\"status\":" << Quote(status)
            << ",\"reason\":" << Quote(reason) << ",\"enabled\":" << (enabled ? "true" : "false")
            << ",\"epoch\":" << epoch << ",\"earliestSequence\":" << earliestSequence
            << ",\"latestSequence\":" << latestSequence << ",\"nextAfterSequence\":" << nextAfterSequence
            << ",\"lostEvents\":" << lostEvents << ",\"oversizeEvents\":" << oversizeEvents
            << ",\"invalidUtf8Events\":" << invalidUtf8Events
            << ",\"lastCaptureRejectionReason\":" << Quote(lastCaptureRejectionReason)
            << ",\"retainedBytes\":" << retainedBytes
            << ",\"historyGap\":" << (historyGap ? "true" : "false")
            << ",\"truncated\":" << (truncated ? "true" : "false")
            << ",\"budgets\":{\"maxEvents\":" << maxEvents << ",\"maxBytes\":" << maxBytes
            << ",\"maxValueBytes\":" << maxValueBytes << ",\"byteAccounting\":\"serialized_event_bytes\"}"
            << ",\"coverage\":[";
        for (size_t i = 0; i < coverage.size(); ++i) {
            if (i) out << ',';
            const auto& item = coverage[i];
            out << "{\"provider\":" << Quote(item.provider) << ",\"domain\":" << Quote(item.domain)
                << ",\"boundary\":" << Quote(item.boundary) << ",\"fields\":[";
            for (size_t j = 0; j < item.fields.size(); ++j) {
                if (j) out << ',';
                out << Quote(item.fields[j]);
            }
            out << "]}";
        }
        out << "],\"events\":[";
        for (size_t i = 0; i < events.size(); ++i) {
            if (i) out << ',';
            out << events[i].ToJson();
        }
        out << "],\"limitations\":[\"explicit_registered_write_boundaries_only\","
            "\"unrecorded_history_is_unknown\",\"previous_write_is_not_causality\","
            "\"context_links_are_not_causality_proof\",\"in_memory_current_epoch_only\"]}";
        return out.str();
    }
};

struct AiDataChangeRecordResult {
    bool recorded = false;
    uint64_t sequence = 0;
    std::string reason;
};

class AiDataChangeJournal {
public:
    static constexpr size_t MaxEvents = 4096;
    static constexpr size_t MaxBytes = 1024 * 1024;
    static constexpr size_t MaxValueBytes = 4096;
    static constexpr size_t MaxQueryEvents = 128;

    void Configure(const AiDataChangeJournalConfig& config) {
        ClearHistory();
        mConfig = config;
        mConfig.maxEvents = (std::max)(size_t(1), (std::min)(config.maxEvents, MaxEvents));
        mConfig.maxBytes = (std::max)(size_t(1), (std::min)(config.maxBytes, MaxBytes));
        mConfig.maxValueBytes = (std::max)(size_t(1), (std::min)(config.maxValueBytes, MaxValueBytes));
        mCoverage.clear();
    }
    void Reset() { Configure(AiDataChangeJournalConfig{}); }
    bool IsEnabled() const { return mConfig.enabled; }
    size_t ValueByteLimit() const { return mConfig.maxValueBytes; }
    static bool MetadataCapturable(const std::string& value) { return Metadata(value) && AiDataChangeJson::ValidUtf8(value); }

    bool RegisterProvider(const AiDataChangeCoverage& provider) {
        if (provider.provider.empty() || provider.domain.empty() || !MetadataCapturable(provider.provider) ||
            !MetadataCapturable(provider.domain) || !MetadataCapturable(provider.boundary) || provider.fields.empty() ||
            provider.fields.size() > 16) return false;
        for (const auto& field : provider.fields) if (field.empty() || !MetadataCapturable(field)) return false;
        for (const auto& item : mCoverage) {
            if (item.provider == provider.provider && item.domain == provider.domain) return false;
        }
        if (mCoverage.size() >= 8) return false;
        mCoverage.push_back(provider);
        return true;
    }

    AiDataChangeRecordResult Record(const AiDataChangeContext& context, const std::string& field,
        const AiDataValue& before, const AiDataValue& after) {
        if (!mConfig.enabled) return {false, 0, "recording_disabled"};
        if (context.provider.empty() || context.domain.empty() || field.empty() ||
            !Covered(context.provider, context.domain, field)) return {false, 0, "uncovered"};
        if (!ContextBounded(context) || !Metadata(field) || !ValueBounded(before) ||
            !ValueBounded(after)) return RejectCapture(context, field, "oversize", true);
        if (!ContextUtf8(context) || !AiDataChangeJson::ValidUtf8(field) ||
            !AiDataChangeJson::ValidUtf8(before.text) || !AiDataChangeJson::ValidUtf8(after.text))
            return RejectCapture(context, field, "invalid_utf8", false);
        if (before == after) return {false, 0, "no_change"};
        const uint64_t sequence = ++mLastSequence;
        if (context.objectId.empty() || context.stage.empty()) return Lose(sequence, "identity_unknown", false);
        AiDataChangeEvent event;
        event.sequence = sequence;
        event.epoch = mEpoch;
        event.context = context;
        event.field = field;
        event.before = before;
        event.after = after;
        for (auto it = mEvents.rbegin(); it != mEvents.rend(); ++it) {
            if (!event.previousWriteKnown && SameSubject(it->context, context) && it->field == field) {
                event.previousWriteKnown = it->sequence > mHighestLostSequence;
                event.previousWriteSequence = it->sequence;
                // Even when certainty is false, preserve the nearest retained
                // predecessor, not an older one found later in the scan.
                break;
            }
        }
        if (context.causeSequence) {
            for (const auto& prior : mEvents) if (prior.sequence == context.causeSequence &&
                prior.context.sessionId == context.sessionId) event.causeLinkRecorded = true;
        }
        const size_t bytes = event.ToJson().size();
        if (bytes > mConfig.maxBytes) return Lose(sequence, "oversize", true);
        while (!mEvents.empty() && (mEvents.size() >= mConfig.maxEvents || mRetainedBytes + bytes > mConfig.maxBytes)) {
            mRetainedBytes -= mEventBytes.front();
            mEventBytes.pop_front();
            mHighestLostSequence = (std::max)(mHighestLostSequence, mEvents.front().sequence);
            mEvents.pop_front();
            ++mLostEvents;
        }
        mEvents.push_back(event);
        mEventBytes.push_back(bytes);
        mRetainedBytes += bytes;
        return {true, sequence, "recorded"};
    }

    // Native string writers use this overload before materializing any value
    // copies. Oversized equal strings are capture loss: their full text is not
    // inspected just to prove a no-op outside the agreed observation budget.
    AiDataChangeRecordResult RecordString(const AiDataChangeContext& context, const std::string& field,
        const std::string* before, const std::string& after, const std::string& unknownReason = "not_recorded") {
        if (!mConfig.enabled) return {false, 0, "recording_disabled"};
        if (context.provider.empty() || context.domain.empty() || field.empty() ||
            !Covered(context.provider, context.domain, field)) return {false, 0, "uncovered"};
        if (!ContextBounded(context) || !Metadata(field) || (before && before->size() > mConfig.maxValueBytes) ||
            after.size() > mConfig.maxValueBytes || (!before && !Metadata(unknownReason)))
            return RejectCapture(context, field, "oversize", true);
        if (!ContextUtf8(context) || !AiDataChangeJson::ValidUtf8(field) ||
            (before && !AiDataChangeJson::ValidUtf8(*before)) || !AiDataChangeJson::ValidUtf8(after) ||
            (!before && !AiDataChangeJson::ValidUtf8(unknownReason)))
            return RejectCapture(context, field, "invalid_utf8", false);
        if (before && *before == after) return {false, 0, "no_change"};
        return Record(context, field, before ? AiDataValue::String(*before) : AiDataValue::Unknown(unknownReason),
            AiDataValue::String(after));
    }

    AiDataChangeRecordResult RejectCapture(const AiDataChangeContext& context, const std::string& field,
        const char* reason, bool oversize = false) {
        if (!mConfig.enabled) return {false, 0, "recording_disabled"};
        if (!Covered(context.provider, context.domain, field)) return {false, 0, "uncovered"};
        return Lose(++mLastSequence, reason, oversize);
    }

    AiDataChangeQueryResult Query(const AiDataChangeQuery& query = {}) const {
        AiDataChangeQueryResult result;
        result.enabled = mConfig.enabled;
        result.epoch = mEpoch;
        result.earliestSequence = mEvents.empty() ? 0 : mEvents.front().sequence;
        result.latestSequence = mLastSequence;
        result.nextAfterSequence = query.afterSequence;
        result.lostEvents = mLostEvents;
        result.oversizeEvents = mOversizeEvents;
        result.invalidUtf8Events = mInvalidUtf8Events;
        result.lastCaptureRejectionReason = mLastCaptureRejectionReason;
        result.retainedBytes = mRetainedBytes;
        result.maxEvents = mConfig.maxEvents;
        result.maxBytes = mConfig.maxBytes;
        result.maxValueBytes = mConfig.maxValueBytes;
        result.coverage = mCoverage;
        result.historyGap = mHighestLostSequence > query.afterSequence;
        if (!mConfig.enabled) { result.reason = "recording_disabled"; return result; }
        if (query.epoch && query.epoch != mEpoch) { result.reason = "epoch_mismatch"; return result; }
        if (query.afterSequence > mLastSequence) { result.reason = "cursor_ahead_of_recorded_history"; return result; }
        if (!QueryBounded(query) || query.limit == 0 || query.limit > MaxQueryEvents) {
            result.reason = "query_invalid"; return result;
        }
        if (!Covered(query.provider, query.domain, query.field)) {
            result.status = "uncovered"; result.reason = "provider_domain_or_field_uninstrumented"; return result;
        }
        for (const auto& event : mEvents) {
            if (event.sequence <= query.afterSequence) continue;
            if (!Matches(query, event)) continue;
            if (result.events.size() == query.limit) { result.truncated = true; break; }
            result.events.push_back(event);
            result.nextAfterSequence = event.sequence;
        }
        if (!result.truncated) result.nextAfterSequence = mLastSequence;
        result.status = result.events.empty() ? "not_recorded" : "recorded";
        result.reason = result.historyGap ? "history_lost_or_capture_rejected" :
            (result.events.empty() ? "no_recorded_matching_write" : "explicit_write_boundary_records");
        return result;
    }

private:
    static bool Metadata(const std::string& text) { return text.size() <= 128; }
    static bool SameSubject(const AiDataChangeContext& a, const AiDataChangeContext& b) {
        return a.provider == b.provider && a.domain == b.domain && a.objectId == b.objectId && a.sessionId == b.sessionId;
    }
    static bool ContextBounded(const AiDataChangeContext& c) {
        return Metadata(c.provider) && Metadata(c.domain) && Metadata(c.objectId) && Metadata(c.stage) &&
            Metadata(c.requestId) && Metadata(c.correlationId) && Metadata(c.sourceDomain) &&
            Metadata(c.source) && Metadata(c.unit) &&
            Metadata(c.operationId) && Metadata(c.operation) && Metadata(c.causeKind);
    }
    static bool ContextUtf8(const AiDataChangeContext& c) {
        using AiDataChangeJson::ValidUtf8;
        return ValidUtf8(c.provider) && ValidUtf8(c.domain) && ValidUtf8(c.objectId) && ValidUtf8(c.stage) &&
            ValidUtf8(c.requestId) && ValidUtf8(c.correlationId) && ValidUtf8(c.sourceDomain) &&
            ValidUtf8(c.source) && ValidUtf8(c.unit) && ValidUtf8(c.operationId) && ValidUtf8(c.operation) && ValidUtf8(c.causeKind);
    }
    static bool QueryBounded(const AiDataChangeQuery& q) {
        return MetadataCapturable(q.provider) && MetadataCapturable(q.domain) && MetadataCapturable(q.objectId) && MetadataCapturable(q.field) &&
            MetadataCapturable(q.stage) && MetadataCapturable(q.requestId) && MetadataCapturable(q.correlationId) && MetadataCapturable(q.operationId);
    }
    static bool Exact(const std::string& filter, const std::string& value) { return filter.empty() || filter == value; }
    static bool Matches(const AiDataChangeQuery& q, const AiDataChangeEvent& e) {
        return Exact(q.provider, e.context.provider) && Exact(q.domain, e.context.domain) &&
            Exact(q.objectId, e.context.objectId) && Exact(q.field, e.field) && Exact(q.stage, e.context.stage) &&
            (!q.sessionId || q.sessionId == e.context.sessionId) && Exact(q.requestId, e.context.requestId) &&
            Exact(q.correlationId, e.context.correlationId) && Exact(q.operationId, e.context.operationId);
    }
    bool Covered(const std::string& provider, const std::string& domain, const std::string& field) const {
        for (const auto& item : mCoverage) {
            if (Exact(provider, item.provider) && Exact(domain, item.domain) &&
                (field.empty() || std::find(item.fields.begin(), item.fields.end(), field) != item.fields.end())) return true;
        }
        return false;
    }
    bool ValueBounded(const AiDataValue& value) const {
        if (value.kind == AiDataValue::Kind::TextEvidence) {
            const auto& ref = value.reference;
            if (ref.id.empty() || !MetadataCapturable(ref.id) || !MetadataCapturable(ref.requestId) ||
                ref.sha256.size() != 64 || !ref.bytes || ref.bytes > 256 * 1024 || !ref.sessionId) return false;
            for (unsigned char c : ref.id) if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
            for (unsigned char c : ref.sha256) if (!((c >= 'a' && c <= 'f') || (c >= '0' && c <= '9'))) return false;
            // Check fixed fields first: serializing an untrusted reference is
            // bounded, and it consumes the existing value budget, not a larger one.
            return ref.ToJson().size() <= mConfig.maxValueBytes;
        }
        return value.kind == AiDataValue::Kind::String ? value.text.size() <= mConfig.maxValueBytes :
            Metadata(value.text);
    }
    AiDataChangeRecordResult Lose(uint64_t sequence, const char* reason, bool oversize) {
        ++mLostEvents;
        if (oversize) ++mOversizeEvents;
        if (std::string(reason) == "invalid_utf8") ++mInvalidUtf8Events;
        mLastCaptureRejectionReason = reason;
        mHighestLostSequence = (std::max)(mHighestLostSequence, sequence);
        return {false, sequence, reason};
    }
    void ClearHistory() {
        ++mEpoch;
        mEvents.clear();
        mEventBytes.clear();
        mLastSequence = mLostEvents = mOversizeEvents = mInvalidUtf8Events = mHighestLostSequence = 0;
        mLastCaptureRejectionReason.clear();
        mRetainedBytes = 0;
    }
    AiDataChangeJournalConfig mConfig;
    uint64_t mEpoch = 0;
    uint64_t mLastSequence = 0;
    uint64_t mLostEvents = 0;
    uint64_t mOversizeEvents = 0;
    uint64_t mInvalidUtf8Events = 0;
    std::string mLastCaptureRejectionReason;
    uint64_t mHighestLostSequence = 0;
    size_t mRetainedBytes = 0;
    std::deque<AiDataChangeEvent> mEvents;
    std::deque<size_t> mEventBytes;
    std::vector<AiDataChangeCoverage> mCoverage;
};
