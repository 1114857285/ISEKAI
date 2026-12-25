#pragma once

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

enum class AiLdi6ExecutionState {
	NotRun,
	Passed,
	Failed,
	Inconclusive,
};

enum class AiLdi6Applicability {
	Required,
	Optional,
	NotApplicable,
};

enum class AiLdi6CaseVerdict {
	Incomplete,
	Passed,
	PassedWithOptionalUnknowns,
	PassedWithOptionalFailures,
	Failed,
	Inconclusive,
};

struct AiLdi6CheckpointIdentity {
	std::string checkpointId;
	std::string routeId;
	std::size_t pointIndex = 0;
	std::string sourceLabel;
	std::string currentSemanticLabel;
	std::string semanticResolution;
	std::string roleRef;
	std::string positionRef;
};

struct AiLdi6CheckpointEvent {
	std::string checkpointId;
	std::string eventType;
	double timestampSeconds = 0.0;
};

struct AiLdi6DomainResult {
	std::string domainId;
	AiLdi6Applicability applicability = AiLdi6Applicability::Required;
	AiLdi6ExecutionState executionState = AiLdi6ExecutionState::NotRun;
	std::vector<std::string> reasonCodes;
	std::vector<std::string> evidenceTypes;
};

struct AiLdi6ControlOracle {
	std::string controlId;
	std::vector<std::pair<std::string, AiLdi6ExecutionState>> expectedDomainStates;
	std::vector<std::pair<std::string, std::string>> nonTargetDomainRequirements;
	std::vector<std::string> expectedReasonCodes;
	std::vector<std::string> requiredEvidenceTypes;
	std::vector<std::string> forbiddenFailureReasons;
	bool cleanupMustPassWithZeroResidue = true;
};

struct AiLdi6ControlObservation {
	std::vector<AiLdi6DomainResult> domainResults;
	std::vector<std::string> observedReasonCodes;
	std::vector<std::string> attemptedEvidenceTypes;
	std::vector<std::string> persistedEvidenceTypes;
	bool evidenceWriteFailed = false;
	bool harnessCapabilityAvailable = true;
	bool realCaseExecutionBlocked = true;
	bool cleanupPassed = false;
	std::size_t residualTemporaryObjectCount = 0;
};

struct AiLdi6OracleMatchResult {
	bool matched = false;
	std::vector<std::string> mismatchReasonCodes;
};

struct AiLdi6CheckpointValidationResult {
	bool valid = false;
	std::size_t duplicateCheckpointIdCount = 0;
	std::size_t invalidCheckpointIdCount = 0;
	std::size_t unresolvedSemanticCount = 0;
	std::vector<std::string> reasonCodes;
};

struct AiLdi6CheckpointOrderResult {
	bool passed = false;
	std::size_t acceptedCheckpointCount = 0;
	std::string expectedCheckpointId;
	std::string observedCheckpointId;
	std::string reasonCode;
};

bool AiLdi6IsStableCheckpointId(const std::string& checkpointId);

AiLdi6CheckpointValidationResult AiLdi6ValidateCheckpointIdentitySet(
	const std::vector<AiLdi6CheckpointIdentity>& checkpoints);

AiLdi6CheckpointOrderResult AiLdi6ValidateCheckpointOrder(
	const std::vector<std::string>& orderedCheckpointIds,
	const std::vector<AiLdi6CheckpointEvent>& events);

AiLdi6OracleMatchResult AiLdi6EvaluateControlOracle(
	const AiLdi6ControlOracle& oracle,
	const AiLdi6ControlObservation& observation);

std::size_t AiLdi6MaterializeNotApplicableDomains(
	const AiLdi6ControlOracle& oracle,
	AiLdi6ControlObservation& observation);

AiLdi6CaseVerdict AiLdi6AggregateCaseVerdict(
	const std::vector<AiLdi6DomainResult>& domainResults);

AiLdi6ExecutionState AiLdi6AggregateRequiredStageState(
	const std::vector<AiLdi6CaseVerdict>& caseVerdicts);

const char* AiLdi6ExecutionStateName(AiLdi6ExecutionState state);
const char* AiLdi6CaseVerdictName(AiLdi6CaseVerdict verdict);
