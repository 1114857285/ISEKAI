/*
Interview Review Notes
P6D evidence-backed lifecycle close records.
*/

#pragma once

#include "AiRequestLifecycleRegistry.h"

#include <cstdint>
#include <iosfwd>
#include <string>
#include <vector>

struct AiEvidenceRef {
	std::string id;
	std::string kind;
	std::string source;
	std::string semanticLayer;
	std::string artifactPath;
	std::string artifactHash;
	std::string archivePath;
	uint64_t archiveLine = 0;
	bool hasArchiveLine = false;
	std::string inlineSummary;
	std::string inlineSummaryHash;
};

struct AiResultRef {
	std::string id;
	std::string status;
	std::string artifactPath;
	std::string artifactHash;
	std::string payloadInlineSummary;
	std::string payloadInlineSummaryHash;
};

struct AiArtifactRef {
	std::string path;
	std::string hash;
	std::string kind;
	bool projectRelative = true;
	bool sidecarOnly = true;
};

struct AiAttributionItem {
	std::string key;
	std::string status;
	std::string reason;
	std::vector<std::string> evidenceIds;
};

struct AiBudgetPolicy {
	std::string policy = "bounded_by_source_domain_access_30s";
	uint64_t budgetMs = 30000;
	uint64_t deadlineUnixMs = 0;
	bool timedOut = false;
	std::string backpressurePolicy = "bounded_single_inflight_per_source_domain";
	std::string decision = "accepted";
	std::string reason = "within_budget_policy";
	std::string inflightKey;
	uint32_t queueDepthObserved = 0;
	uint32_t maxInFlight = 1;
	bool budgetExceeded = false;
};

struct AiSafetyDecision {
	std::string decision = "allowed_read_only";
	std::string reason = "read_only_request_completed";
	bool humanApprovalRequired = false;
	bool sourceBundleMutation = false;
	bool runtimeMutation = false;
	bool canonicalRoiReplacement = false;
	bool debugMutationCommands = false;
	bool originalAssetOverwrite = false;
	bool noImplicitLatest = true;
	bool boundedScans = true;
	bool noSave = true;
	bool localFileBridge = false;
};

struct AiLifecycleCloseRecord {
	uint64_t sequence = 0;
	uint64_t sessionId = 0;
	uint64_t commandId = 0;
	std::string requestId;
	std::string correlationId;
	std::string domain;
	std::string toolOrCommand;
	std::string source;
	std::string accessLevel;
	AiLifecycleState finalState = AiLifecycleState::Completed;
	std::string closedReason;
	std::string resultStatus;
	std::string errorCode;
	uint64_t createdAtUnixMs = 0;
	uint64_t closedAtUnixMs = 0;
	std::vector<std::string> statePath;
	std::vector<std::string> semanticLayers;
	std::vector<AiEvidenceRef> evidenceRefs;
	std::vector<AiResultRef> resultRefs;
	std::vector<AiArtifactRef> artifactRefs;
	std::vector<AiAttributionItem> attributionItems;
	std::vector<std::string> missingEvidence;
	AiSafetyDecision safetyDecision;
	AiBudgetPolicy budgetPolicy;
};

std::string AiEvidenceEscapeJson(const std::string& value);
std::string AiEvidenceStableHash(const std::string& value);
void AppendAiLifecycleCloseRecordJson(std::ostream& out, const AiLifecycleCloseRecord& record);
std::string BuildAiLifecycleCloseRecordJson(const AiLifecycleCloseRecord& record);
bool AppendAiLifecycleCloseRecordJsonl(const std::wstring& archiveDirectory, const AiLifecycleCloseRecord& record);
