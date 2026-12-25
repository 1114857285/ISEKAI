/*
Interview Review Notes
Evidence-backed request close writer for the unified AI lifecycle prototype.
*/

#include "AiRequestLifecycleController.h"

#include <chrono>

namespace {
	uint64_t UnixMillisecondsNow() {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	}

	std::string StateNameForPath(AiLifecycleState state) {
		return AiRequestLifecycleRegistry::StateName(state);
	}
}

void AiRequestLifecycleController::Configure(const std::wstring& archiveDirectory, uint64_t sessionId, uint64_t defaultTimeoutMs) {
	mArchiveDirectory = archiveDirectory;
	mSessionId = sessionId;
	mDefaultTimeoutMs = defaultTimeoutMs != 0 ? defaultTimeoutMs : 30000;
	mNextCloseSequence = 1;
}

void AiRequestLifecycleController::Reset() {
	mArchiveDirectory.clear();
	mSessionId = 0;
	mDefaultTimeoutMs = 30000;
	mNextCloseSequence = 1;
}

bool AiRequestLifecycleController::CloseRequest(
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
	const AiSafetyDecision& safetyDecision) const {
	if (!IsConfigured()) {
		return false;
	}
	const uint64_t now = UnixMillisecondsNow();
	AiLifecycleCloseRecord close = {};
	close.sequence = AllocateCloseSequence();
	close.sessionId = mSessionId;
	close.commandId = request.commandId;
	close.requestId = request.requestId.empty() ? ("request_" + std::to_string(request.commandId)) : request.requestId;
	close.correlationId = request.correlationId.empty() ? ("correlation_" + std::to_string(request.commandId)) : request.correlationId;
	close.domain = request.domain;
	close.toolOrCommand = request.toolOrCommand;
	close.source = request.source;
	close.accessLevel = request.accessLevel;
	close.finalState = finalState;
	close.closedReason = closedReason;
	close.resultStatus = resultStatus;
	close.errorCode = errorCode;
	close.createdAtUnixMs = request.createdAtUnixMs != 0 ? request.createdAtUnixMs : now;
	close.closedAtUnixMs = now;
	close.statePath.push_back("Ingressed");
	close.statePath.push_back("Validated");
	if (finalState == AiLifecycleState::WaitingForEvidence) {
		close.statePath.push_back("Scheduled");
		close.statePath.push_back("WaitingForEvidence");
	}
	else if (finalState == AiLifecycleState::SafetyBlocked) {
		close.statePath.push_back("SafetyBlocked");
	}
	else if (finalState == AiLifecycleState::Rejected) {
		close.statePath.push_back("Rejected");
	}
	else {
		close.statePath.push_back("Executing");
		close.statePath.push_back("EvidenceReady");
		close.statePath.push_back(StateNameForPath(finalState));
	}
	close.semanticLayers = semanticLayers;
	if (close.semanticLayers.empty()) {
		close.semanticLayers.push_back("system_state");
	}
	close.evidenceRefs = evidenceRefs;
	close.resultRefs = resultRefs;
	close.artifactRefs = artifactRefs;
	close.attributionItems = attributionItems;
	close.missingEvidence = missingEvidence;
	close.safetyDecision = safetyDecision;
	close.safetyDecision.humanApprovalRequired = close.safetyDecision.humanApprovalRequired || request.humanApprovalRequired;
	if (finalState != AiLifecycleState::SafetyBlocked) {
		close.safetyDecision.runtimeMutation = close.safetyDecision.runtimeMutation || request.runtimeMutation;
		close.safetyDecision.debugMutationCommands = close.safetyDecision.debugMutationCommands || request.debugMutationCommands;
	}
	close.safetyDecision.localFileBridge = close.safetyDecision.localFileBridge || request.localFileBridge;
	close.budgetPolicy = BuildBudgetPolicy(request, finalState, now);
	return AppendAiLifecycleCloseRecordJsonl(mArchiveDirectory, close);
}

AiBudgetPolicy AiRequestLifecycleController::BuildBudgetPolicy(const AiLifecycleRequestView& request, AiLifecycleState finalState, uint64_t closedAtUnixMs) const {
	AiBudgetPolicy policy = {};
	policy.budgetMs = request.timeoutBudgetMs != 0 ? request.timeoutBudgetMs : mDefaultTimeoutMs;
	policy.deadlineUnixMs = request.timeoutAtUnixMs != 0
		? request.timeoutAtUnixMs
		: ((request.createdAtUnixMs != 0 ? request.createdAtUnixMs : closedAtUnixMs) + policy.budgetMs);
	policy.timedOut = (finalState == AiLifecycleState::TimedOut) || (policy.deadlineUnixMs != 0 && closedAtUnixMs > policy.deadlineUnixMs);
	policy.budgetExceeded = policy.timedOut;
	policy.inflightKey = request.source + "|" + request.domain + "|" + request.toolOrCommand + "|" + request.accessLevel;
	if (policy.timedOut) {
		policy.decision = "timed_out";
		policy.reason = "closed_after_budget_deadline";
	}
	else if (finalState == AiLifecycleState::WaitingForEvidence) {
		policy.decision = "queued_or_deferred";
		policy.reason = "waiting_for_bounded_evidence";
		policy.queueDepthObserved = 1;
	}
	else if (finalState == AiLifecycleState::Rejected) {
		policy.decision = "not_applicable_for_terminal_close";
		policy.reason = "rejected_by_policy_or_capability_before_budget_scheduling";
	}
	else if (finalState == AiLifecycleState::SafetyBlocked) {
		policy.decision = "not_applicable_for_terminal_close";
		policy.reason = "safety_policy_blocked_before_budget_scheduling";
	}
	else {
		policy.decision = "accepted";
		policy.reason = "closed_within_budget_policy";
	}
	return policy;
}

uint64_t AiRequestLifecycleController::AllocateCloseSequence() const {
	return mNextCloseSequence++;
}
