/*
Interview Review Notes
Minimal shared AI request lifecycle registry used by RuntimeHost and BridgeSystem.
Focus: P6B in-engine lifecycle authority skeleton.
*/

#pragma once

#include "AiDataChangeJournal.h"
#include "AiLifecycleDataCapture.h"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <iosfwd>
#include <string>
#include <vector>

enum class AiLifecycleState {
	Created,
	Ingressed,
	Validated,
	Rejected,
	Scheduled,
	Executing,
	WaitingForEvidence,
	EvidenceReady,
	CommandDecoded,
	SafetyBlocked,
	AppliedAsDraft,
	DraftApplied,
	AwaitingHumanApproval,
	BackpressureBlocked,
	Completed,
	Failed,
	TimedOut,
	Expired,
	Cancelled,
	RollbackRequested,
	RollbackCompleted,
	RolledBack,
	Superseded
};

struct AiLifecycleRecord {
	uint64_t sequence = 0;
	uint64_t commandId = 0;
	std::string requestId;
	std::string correlationId;
	std::string taskType;
	std::string domain;
	std::string toolOrCommand;
	std::string source;
	std::string accessLevel;
	AiLifecycleState state = AiLifecycleState::Created;
	std::string stateReason;
	uint64_t createdAtUnixMs = 0;
	uint64_t updatedAtUnixMs = 0;
	std::string timeoutPolicy = "bounded_default_30s";
	uint64_t timeoutBudgetMs = 30000;
	uint64_t timeoutAtUnixMs = 0;
	bool stale = false;
	std::string recoveryHint;
	std::string safetyDecision;
	bool humanApprovalRequired = false;
	std::string resultStatus;
	std::string errorCode;
	std::string artifactPath;
	bool sourceBundleMutation = false;
	bool runtimeMutation = false;
	bool canonicalRoiReplacement = false;
	bool debugMutationCommands = false;
	bool noSave = true;
	bool localFileBridge = false;
};

struct AiLifecycleRegistryConfig {
	std::wstring archiveDirectory;
	std::string lineType = "request_lifecycle";
	std::string legacySchema = "ai.runtime.request_lifecycle";
	std::string registrySchema = "ai.runtime.lifecycle_transition";
	uint64_t sessionId = 0;
	size_t maxRecords = 128;
	uint64_t defaultTimeoutMs = 30000;
};

class AiRequestLifecycleRegistry {
public:
	void Configure(const AiLifecycleRegistryConfig& config);
	void Reset();

	uint64_t AllocateSequence();
	AiLifecycleRecord* FindByCommandId(uint64_t commandId);
	std::vector<AiLifecycleRecord> GetRecent(size_t maxCount) const;
	void UpsertByCommandId(const AiLifecycleRecord& record);
	void Trim();

	void ApplyTimeoutPolicy(AiLifecycleRecord& record) const;
	size_t MarkStale(uint64_t nowUnixMs);
	bool ExportRecord(const AiLifecycleRecord& record) const;
	// Native binding only: the Host owns this journal; Reset never clears it.
	void BindDataChangeJournal(AiDataChangeJournal* journal, uint64_t sessionId, const char* producerScope,
		AiDataTextEvidenceStore* textStore = nullptr);

	static const char* StateName(AiLifecycleState state);
	static bool StateIsTerminal(AiLifecycleState state);
	static void AppendRecordJson(
		std::ostream& out,
		const AiLifecycleRecord& record,
		const char* lineType,
		const char* legacySchema,
		const char* registrySchema,
		uint64_t sessionId);

private:
	void RecordDataChanges(const AiLifecycleDataCapture::Projection* before, const AiLifecycleRecord& after,
		const char* stage, const char* unknownReason = "prior_record_not_retained");
	AiLifecycleRegistryConfig mConfig = {};
	uint64_t mNextSequence = 1;
	std::deque<AiLifecycleRecord> mRecords;
	AiDataChangeJournal* mDataJournal = nullptr;
	AiDataTextEvidenceStore* mTextEvidenceStore = nullptr;
	uint64_t mDataSessionId = 0;
	std::string mDataProducerScope;
	uint64_t mNextDataOperation = 1;
};

using AiRequestLifecycleState = AiLifecycleState;
using AiRequestLifecycleRecord = AiLifecycleRecord;
