#pragma once

// Shared lifecycle projection: values are captured before authoritative writes,
// then published afterwards. Large text is preserved as verified evidence, not
// truncated or represented as an invented string value. A failed field does not
// erase the independent observations of the other six fields.
#include "AiDataTextEvidence.h"

#include <array>

namespace AiLifecycleDataCapture {
inline constexpr std::array<const char*, 7> Fields = {
    "state", "stateReason", "resultStatus", "errorCode", "safetyDecision", "timeoutAtUnixMs", "stale"
};

struct FieldValue {
    AiDataValue value;
    std::string rejection;
    bool oversize = false;
};
struct Projection {
    std::array<FieldValue, 7> fields;
};

inline FieldValue CaptureText(const std::string& text, const std::string& requestId,
    AiDataChangeJournal& journal, AiDataTextEvidenceStore* store) {
    FieldValue result;
    if (text.size() <= journal.ValueByteLimit()) {
        if (!AiDataChangeJson::ValidUtf8(text)) result.rejection = "invalid_utf8";
        else result.value = AiDataValue::String(text);
        return result;
    }
    if (!store) {
        result.rejection = "text_evidence_store_unbound";
        result.oversize = true;
        return result;
    }
    const auto captured = store->Capture(text, requestId);
    if (captured.available) result.value = AiDataValue::TextEvidence(captured.reference);
    else {
        result.rejection = captured.reason;
        result.oversize = captured.reason == "text_size_limit" || captured.reason == "request_id_limit";
    }
    return result;
}

template <class Record, class StateName>
Projection Project(const Record& record, StateName stateName,
    AiDataChangeJournal& journal, AiDataTextEvidenceStore* store) {
    Projection out;
    // Store identities are native ingress metadata, never an arbitrary path.
    // Reject invalid lineage before inspecting or archiving a large text value.
    const std::string* metadata[] = {&record.requestId, &record.correlationId, &record.domain, &record.source};
    const char* metadataRejection = nullptr;
    for (const auto* text : metadata) if (text->size() > 128) { metadataRejection = "oversize"; break; }
    if (!metadataRejection) for (const auto* text : metadata) if (!AiDataChangeJson::ValidUtf8(*text)) {
        metadataRejection = "invalid_utf8"; break;
    }
    if (metadataRejection) {
        for (auto& field : out.fields) {
            field.rejection = metadataRejection;
            field.oversize = std::string(metadataRejection) == "oversize";
        }
        return out;
    }
    out.fields[0] = CaptureText(stateName(record.state), record.requestId, journal, store);
    out.fields[1] = CaptureText(record.stateReason, record.requestId, journal, store);
    out.fields[2] = CaptureText(record.resultStatus, record.requestId, journal, store);
    out.fields[3] = CaptureText(record.errorCode, record.requestId, journal, store);
    out.fields[4] = CaptureText(record.safetyDecision, record.requestId, journal, store);
    out.fields[5].value = AiDataValue::UInt64(record.timeoutAtUnixMs);
    out.fields[6].value = AiDataValue::Bool(record.stale);
    return out;
}

template <class Record, class StateName>
void RecordChanges(AiDataChangeJournal& journal, AiDataTextEvidenceStore* store,
    AiDataChangeContext context, const Projection* before, const Record& after,
    StateName stateName, const char* unknownReason) {
    if (!journal.IsEnabled()) return;
    const Projection current = Project(after, stateName, journal, store);
    // Only validated bounded metadata can be copied into the observation log.
    bool metadataValid = true;
    for (const auto* text : {&after.requestId, &after.correlationId, &after.domain, &after.source})
        metadataValid = metadataValid && AiDataChangeJournal::MetadataCapturable(*text);
    if (metadataValid) {
        context.requestId = after.requestId;
        context.correlationId = after.correlationId;
        context.sourceDomain = after.domain;
        context.source = after.source;
    }
    for (size_t i = 0; i < Fields.size(); ++i) {
        context.unit = i == 5 ? "unix_ms" : "";
        const FieldValue& next = current.fields[i];
        const FieldValue* prior = before ? &before->fields[i] : nullptr;
        const FieldValue* rejected = prior && !prior->rejection.empty() ? prior :
            (!next.rejection.empty() ? &next : nullptr);
        if (rejected) {
            const bool invalidUtf8 = rejected->rejection == "invalid_utf8_body" ||
                rejected->rejection == "invalid_utf8_request_id";
            journal.RejectCapture(context, Fields[i], invalidUtf8 ? "invalid_utf8" : rejected->rejection.c_str(),
                rejected->oversize);
            continue;
        }
        journal.Record(context, Fields[i], prior ? prior->value : AiDataValue::Unknown(unknownReason), next.value);
    }
}
}
