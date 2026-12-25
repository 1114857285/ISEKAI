#include "AiLevelDesignTraversalHarness.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <unordered_set>
#include <utility>

namespace {
	bool Contains(const std::vector<std::string>& values, const std::string& expected) {
		return std::find(values.begin(), values.end(), expected) != values.end();
	}

	const AiLdi6DomainResult* FindDomain(
		const std::vector<AiLdi6DomainResult>& results,
		const std::string& domainId) {
		const auto it = std::find_if(
			results.begin(), results.end(),
			[&domainId](const AiLdi6DomainResult& result) { return result.domainId == domainId; });
		return it == results.end() ? nullptr : &*it;
	}
}

bool AiLdi6IsStableCheckpointId(const std::string& checkpointId) {
	if (checkpointId.rfind("CONTROL-", 0) == 0) {
		const std::size_t pointSeparator = checkpointId.find(".route.point_");
		if (pointSeparator <= 8 || pointSeparator + 13 >= checkpointId.size()) return false;
		for (std::size_t index = 8; index < pointSeparator; ++index) {
			const unsigned char c = static_cast<unsigned char>(checkpointId[index]);
			if (!std::isalnum(c) && c != '-') return false;
		}
		for (std::size_t index = pointSeparator + 13; index < checkpointId.size(); ++index) {
			if (checkpointId[index] < '0' || checkpointId[index] > '9') return false;
		}
		return true;
	}
	static const std::string prefix = "LDI5-ATTEMPT-";
	if (checkpointId.rfind(prefix, 0) != 0) {
		return false;
	}
	const std::size_t routeSeparator = checkpointId.find('.');
	if (routeSeparator != prefix.size() + 3 || routeSeparator + 1 >= checkpointId.size()) {
		return false;
	}
	for (std::size_t i = prefix.size(); i < routeSeparator; ++i) {
		if (checkpointId[i] < '0' || checkpointId[i] > '9') return false;
	}
	const std::size_t pointSeparator = checkpointId.find(".point_", routeSeparator + 1);
	if (pointSeparator == std::string::npos || pointSeparator == routeSeparator + 1 ||
		pointSeparator + 7 >= checkpointId.size()) {
		return false;
	}
	for (std::size_t i = pointSeparator + 7; i < checkpointId.size(); ++i) {
		if (checkpointId[i] < '0' || checkpointId[i] > '9') {
			return false;
		}
	}
	return true;
}

AiLdi6CheckpointValidationResult AiLdi6ValidateCheckpointIdentitySet(
	const std::vector<AiLdi6CheckpointIdentity>& checkpoints) {
	AiLdi6CheckpointValidationResult result{};
	std::unordered_set<std::string> ids;
	for (const AiLdi6CheckpointIdentity& checkpoint : checkpoints) {
		if (!AiLdi6IsStableCheckpointId(checkpoint.checkpointId) ||
			checkpoint.routeId.empty() || checkpoint.positionRef.empty()) {
			++result.invalidCheckpointIdCount;
		}
		if (!ids.insert(checkpoint.checkpointId).second) {
			++result.duplicateCheckpointIdCount;
		}
		if (checkpoint.currentSemanticLabel.empty() ||
			(checkpoint.semanticResolution != "current_inherited" &&
			 checkpoint.semanticResolution != "current_overridden")) {
			++result.unresolvedSemanticCount;
		}
	}
	if (result.invalidCheckpointIdCount > 0) {
		result.reasonCodes.emplace_back("invalid_checkpoint_identity");
	}
	if (result.duplicateCheckpointIdCount > 0) {
		result.reasonCodes.emplace_back("duplicate_checkpoint_identity");
	}
	if (result.unresolvedSemanticCount > 0) {
		result.reasonCodes.emplace_back("unresolved_checkpoint_semantics");
	}
	if (checkpoints.empty()) {
		result.reasonCodes.emplace_back("checkpoint_identity_set_empty");
	}
	result.valid = !checkpoints.empty() && result.reasonCodes.empty();
	return result;
}

AiLdi6CheckpointOrderResult AiLdi6ValidateCheckpointOrder(
	const std::vector<std::string>& orderedCheckpointIds,
	const std::vector<AiLdi6CheckpointEvent>& events) {
	AiLdi6CheckpointOrderResult result{};
	if (orderedCheckpointIds.empty()) {
		result.reasonCode = "checkpoint_order_empty";
		return result;
	}
	for (const std::string& checkpointId : orderedCheckpointIds) {
		if (!AiLdi6IsStableCheckpointId(checkpointId)) {
			result.reasonCode = "checkpoint_order_contains_unstable_identity";
			result.expectedCheckpointId = checkpointId;
			return result;
		}
	}

	std::size_t expectedIndex = 0;
	double lastTimestamp = -1.0;
	for (const AiLdi6CheckpointEvent& event : events) {
		if (event.eventType != "accepted") {
			continue;
		}
		if (!std::isfinite(event.timestampSeconds) || event.timestampSeconds < lastTimestamp) {
			result.reasonCode = "checkpoint_event_time_not_monotonic";
			result.observedCheckpointId = event.checkpointId;
			return result;
		}
		lastTimestamp = event.timestampSeconds;
		if (expectedIndex >= orderedCheckpointIds.size() ||
			event.checkpointId != orderedCheckpointIds[expectedIndex]) {
			result.reasonCode = "checkpoint_order_violation";
			result.expectedCheckpointId = expectedIndex < orderedCheckpointIds.size()
				? orderedCheckpointIds[expectedIndex]
				: std::string{};
			result.observedCheckpointId = event.checkpointId;
			return result;
		}
		++expectedIndex;
	}

	result.acceptedCheckpointCount = expectedIndex;
	if (expectedIndex != orderedCheckpointIds.size()) {
		result.reasonCode = "checkpoint_sequence_incomplete";
		result.expectedCheckpointId = orderedCheckpointIds[expectedIndex];
		return result;
	}
	result.passed = true;
	result.reasonCode = "checkpoint_order_passed";
	return result;
}

AiLdi6OracleMatchResult AiLdi6EvaluateControlOracle(
	const AiLdi6ControlOracle& oracle,
	const AiLdi6ControlObservation& observation) {
	AiLdi6OracleMatchResult result{};
	if (observation.evidenceWriteFailed ||
		Contains(observation.observedReasonCodes, "evidence_writer_failed")) {
		result.mismatchReasonCodes.emplace_back("control_evidence_writer_failure_observed");
	}
	for (const auto& expected : oracle.expectedDomainStates) {
		const AiLdi6DomainResult* observed = FindDomain(observation.domainResults, expected.first);
		if (!observed) {
			result.mismatchReasonCodes.emplace_back("control_missing_expected_domain");
		} else if (observed->executionState != expected.second) {
			result.mismatchReasonCodes.emplace_back("control_domain_state_mismatch");
		}
	}
	for (const auto& requirement : oracle.nonTargetDomainRequirements) {
		if (requirement.first == "harnessCapability") {
			if (requirement.second == "remains_available" && !observation.harnessCapabilityAvailable) {
				result.mismatchReasonCodes.emplace_back("control_harness_capability_not_available");
			}
			continue;
		}
		if (requirement.first == "realCaseExecution") {
			if (requirement.second == "remains_blocked_until_all_controls_oracle_match" &&
				!observation.realCaseExecutionBlocked) {
				result.mismatchReasonCodes.emplace_back("control_real_case_gate_not_blocked");
			}
			continue;
		}
		const AiLdi6DomainResult* observed = FindDomain(observation.domainResults, requirement.first);
		if (!observed) {
			result.mismatchReasonCodes.emplace_back("control_missing_non_target_domain");
			continue;
		}
		if (requirement.second == "must_pass" &&
			observed->executionState != AiLdi6ExecutionState::Passed) {
			result.mismatchReasonCodes.emplace_back("control_non_target_domain_must_pass");
		} else if (requirement.second == "not_applicable" &&
			(observed->applicability != AiLdi6Applicability::NotApplicable ||
			 observed->executionState != AiLdi6ExecutionState::NotRun)) {
			result.mismatchReasonCodes.emplace_back("control_non_target_domain_not_applicable_mismatch");
		} else if (requirement.second == "inconclusive_allowed_only_for_none_verified" &&
			(observed->executionState != AiLdi6ExecutionState::Inconclusive ||
			 !Contains(observed->reasonCodes, "route_provider_none_verified"))) {
			result.mismatchReasonCodes.emplace_back("control_route_query_inconclusive_reason_mismatch");
		}
	}
	for (const std::string& reasonCode : oracle.expectedReasonCodes) {
		if (!Contains(observation.observedReasonCodes, reasonCode)) {
			result.mismatchReasonCodes.emplace_back("control_expected_reason_missing");
		}
	}
	for (const std::string& reasonCode : oracle.forbiddenFailureReasons) {
		if (Contains(observation.observedReasonCodes, reasonCode)) {
			result.mismatchReasonCodes.emplace_back("control_forbidden_failure_reason_observed");
		}
	}
	for (const std::string& evidenceType : oracle.requiredEvidenceTypes) {
		if (!Contains(observation.persistedEvidenceTypes, evidenceType)) {
			result.mismatchReasonCodes.emplace_back("control_required_evidence_missing");
		}
	}
	if (oracle.cleanupMustPassWithZeroResidue &&
		(!observation.cleanupPassed || observation.residualTemporaryObjectCount != 0)) {
		result.mismatchReasonCodes.emplace_back("control_cleanup_expectation_failed");
	}
	result.matched = result.mismatchReasonCodes.empty();
	return result;
}

std::size_t AiLdi6MaterializeNotApplicableDomains(
	const AiLdi6ControlOracle& oracle,
	AiLdi6ControlObservation& observation) {
	std::size_t materializedCount = 0;
	for (const auto& requirement : oracle.nonTargetDomainRequirements) {
		if (requirement.second != "not_applicable" ||
			FindDomain(observation.domainResults, requirement.first) != nullptr) {
			continue;
		}
		AiLdi6DomainResult domain;
		domain.domainId = requirement.first;
		domain.applicability = AiLdi6Applicability::NotApplicable;
		domain.executionState = AiLdi6ExecutionState::NotRun;
		if (requirement.first == "camera_visibility_probe") {
			domain.reasonCodes.emplace_back("control_camera_domain_not_applicable");
		}
		else if (requirement.first == "gameplay_probe") {
			domain.reasonCodes.emplace_back("control_gameplay_domain_not_applicable");
		}
		else {
			domain.reasonCodes.emplace_back("control_non_target_domain_not_applicable");
		}
		observation.domainResults.push_back(std::move(domain));
		++materializedCount;
	}
	return materializedCount;
}

AiLdi6CaseVerdict AiLdi6AggregateCaseVerdict(
	const std::vector<AiLdi6DomainResult>& domainResults) {
	bool requiredFailed = false;
	bool requiredInconclusive = false;
	bool requiredIncomplete = false;
	bool optionalFailed = false;
	bool optionalUnknown = false;

	for (const AiLdi6DomainResult& domain : domainResults) {
		if (domain.applicability == AiLdi6Applicability::NotApplicable) {
			if (domain.executionState == AiLdi6ExecutionState::Passed) {
				requiredFailed = true;
			}
			continue;
		}
		if (domain.applicability == AiLdi6Applicability::Required) {
			switch (domain.executionState) {
			case AiLdi6ExecutionState::Failed: requiredFailed = true; break;
			case AiLdi6ExecutionState::Inconclusive: requiredInconclusive = true; break;
			case AiLdi6ExecutionState::NotRun: requiredIncomplete = true; break;
			case AiLdi6ExecutionState::Passed: break;
			}
		} else if (domain.executionState == AiLdi6ExecutionState::Failed) {
			optionalFailed = true;
		} else if (domain.executionState == AiLdi6ExecutionState::Inconclusive ||
			domain.executionState == AiLdi6ExecutionState::NotRun) {
			optionalUnknown = true;
		}
	}

	if (requiredFailed) return AiLdi6CaseVerdict::Failed;
	if (requiredInconclusive) return AiLdi6CaseVerdict::Inconclusive;
	if (requiredIncomplete) return AiLdi6CaseVerdict::Incomplete;
	if (optionalFailed) return AiLdi6CaseVerdict::PassedWithOptionalFailures;
	if (optionalUnknown) return AiLdi6CaseVerdict::PassedWithOptionalUnknowns;
	return AiLdi6CaseVerdict::Passed;
}

AiLdi6ExecutionState AiLdi6AggregateRequiredStageState(
	const std::vector<AiLdi6CaseVerdict>& caseVerdicts) {
	bool hasInconclusive = false;
	bool hasIncomplete = false;
	for (AiLdi6CaseVerdict verdict : caseVerdicts) {
		if (verdict == AiLdi6CaseVerdict::Failed) return AiLdi6ExecutionState::Failed;
		if (verdict == AiLdi6CaseVerdict::Inconclusive) hasInconclusive = true;
		if (verdict == AiLdi6CaseVerdict::Incomplete) hasIncomplete = true;
	}
	if (hasInconclusive) return AiLdi6ExecutionState::Inconclusive;
	if (hasIncomplete || caseVerdicts.empty()) return AiLdi6ExecutionState::NotRun;
	return AiLdi6ExecutionState::Passed;
}

const char* AiLdi6ExecutionStateName(AiLdi6ExecutionState state) {
	switch (state) {
	case AiLdi6ExecutionState::NotRun: return "not_run";
	case AiLdi6ExecutionState::Passed: return "passed";
	case AiLdi6ExecutionState::Failed: return "failed";
	case AiLdi6ExecutionState::Inconclusive: return "inconclusive";
	}
	return "not_run";
}

const char* AiLdi6CaseVerdictName(AiLdi6CaseVerdict verdict) {
	switch (verdict) {
	case AiLdi6CaseVerdict::Incomplete: return "incomplete";
	case AiLdi6CaseVerdict::Passed: return "passed";
	case AiLdi6CaseVerdict::PassedWithOptionalUnknowns: return "passed_with_optional_unknowns";
	case AiLdi6CaseVerdict::PassedWithOptionalFailures: return "passed_with_optional_failures";
	case AiLdi6CaseVerdict::Failed: return "failed";
	case AiLdi6CaseVerdict::Inconclusive: return "inconclusive";
	}
	return "incomplete";
}
