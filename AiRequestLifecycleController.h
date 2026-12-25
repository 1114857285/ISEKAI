/*
Interview Review Notes
P6D controller that closes runtime/bridge requests with evidence refs.
*/

#pragma once

#include "AiRequestEvidenceRefs.h"

#include <cstdint>
#include <string>
#include <vector>

struct AiLifecycleRequestView {
	uint64_t commandId = 0;
	uint64_t lifecycleSequence = 0;
	uint64_t createdAtUnixMs = 0;
	uint64_t timeoutBudgetMs = 30000;
	uint64_t timeoutAtUnixMs = 0;
	std::string requestId;
	std::string correlationId;
	std::string domain;
	std::string toolOrCommand;
	std::string source;
	std::string accessLevel = "ReadOnly";
	bool humanApprovalRequired = false;
	bool runtimeMutation = false;
	bool debugMutationCommands = false;
	bool localFileBridge = false;
};

class AiRequestLifecycleController {
public:
	void Configure(const std::wstring& archiveDirectory, uint64_t sessionId, uint64_t defaultTimeoutMs = 30000);
	void Reset();

	bool CloseRequest(
		const AiLifecycleRequestView& request,
		AiLifecycleState finalState,
		const std::string& closedReason,
		const std::string& resultStatus,
		const std::string& errorCode,
		const std::vector<std::string>& semanticLayers,
		const std::vector<AiEvidenceRef>& evidenceRefs,
		const std::vector<AiResultRef>& resultRefs,
		const std::vector<AiArtifactRef>& artifactRefs,
		const std::vector<AiAttributionItem>& attributionItems,
		const std::vector<std::string>& missingEvidence,
		const AiSafetyDecision& safetyDecision) const;

	bool IsConfigured() const { return !mArchiveDirectory.empty() && mSessionId != 0; }

private:
	AiBudgetPolicy BuildBudgetPolicy(const AiLifecycleRequestView& request, AiLifecycleState finalState, uint64_t closedAtUnixMs) const;
	uint64_t AllocateCloseSequence() const;

	std::wstring mArchiveDirectory;
	uint64_t mSessionId = 0;
	uint64_t mDefaultTimeoutMs = 30000;
	mutable uint64_t mNextCloseSequence = 1;
};
