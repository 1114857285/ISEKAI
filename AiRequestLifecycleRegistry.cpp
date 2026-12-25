/*
Interview Review Notes
Shared JSONL writer and in-memory registry skeleton for AI request lifecycles.
*/

#include "AiRequestLifecycleRegistry.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <ostream>

namespace {
	std::string EscapeJson(const std::string& value) {
		std::string out;
		out.reserve(value.size() + 8);
		for (const char c : value) {
			switch (c) {
			case '\\': out += "\\\\"; break;
			case '"': out += "\\\""; break;
			case '\n': out += "\\n"; break;
			case '\r': out += "\\r"; break;
			case '\t': out += "\\t"; break;
			default: out.push_back(c); break;
			}
		}
		return out;
	}

	uint64_t UnixMillisecondsNow() {
		return static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(
			std::chrono::system_clock::now().time_since_epoch()).count());
	}

}

void AiRequestLifecycleRegistry::Configure(const AiLifecycleRegistryConfig& config) {
	BindDataChangeJournal(nullptr, 0, nullptr);
	mConfig = config;
	if (mConfig.maxRecords == 0) {
		mConfig.maxRecords = 128;
	}
	if (mConfig.defaultTimeoutMs == 0) {
		mConfig.defaultTimeoutMs = 30000;
	}
}

void AiRequestLifecycleRegistry::Reset() {
	mRecords.clear();
	mNextSequence = 1;
	mConfig = {};
	BindDataChangeJournal(nullptr, 0, nullptr);
	mNextDataOperation = 1;
}

void AiRequestLifecycleRegistry::BindDataChangeJournal(
	AiDataChangeJournal* journal, uint64_t sessionId, const char* producerScope, AiDataTextEvidenceStore* textStore) {
	mDataJournal = journal;
	mTextEvidenceStore = journal ? textStore : nullptr;
	mDataSessionId = journal ? sessionId : 0;
	mDataProducerScope = journal && producerScope ? producerScope : "";
	if (mDataJournal) {
		mDataJournal->RegisterProvider({"AiRequestLifecycleRegistry", "RequestLifecycle",
			"UpsertByCommandId/MarkStale only; direct mutable pointers and other engine fields are not covered",
			{"state", "stateReason", "resultStatus", "errorCode", "safetyDecision", "timeoutAtUnixMs", "stale"}});
	}
}

uint64_t AiRequestLifecycleRegistry::AllocateSequence() {
	return mNextSequence++;
}

AiLifecycleRecord* AiRequestLifecycleRegistry::FindByCommandId(uint64_t commandId) {
	if (commandId == 0) {
		return nullptr;
	}
	for (AiLifecycleRecord& record : mRecords) {
		if (record.commandId == commandId) {
			return &record;
		}
	}
	return nullptr;
}

std::vector<AiLifecycleRecord> AiRequestLifecycleRegistry::GetRecent(size_t maxCount) const {
	std::vector<AiLifecycleRecord> out;
	if (maxCount == 0 || mRecords.empty()) {
		return out;
	}
	const size_t count = (std::min)(maxCount, mRecords.size());
	out.reserve(count);
	const size_t first = mRecords.size() - count;
	for (size_t i = first; i < mRecords.size(); ++i) {
		out.push_back(mRecords[i]);
	}
	return out;
}

void AiRequestLifecycleRegistry::UpsertByCommandId(const AiLifecycleRecord& record) {
	for (AiLifecycleRecord& existing : mRecords) {
		if (existing.commandId == record.commandId && record.commandId != 0) {
			if (!mDataJournal || !mDataJournal->IsEnabled()) { existing = record; return; }
			const bool aliased = &existing == &record;
			const auto prior = aliased ? AiLifecycleDataCapture::Projection{} :
				AiLifecycleDataCapture::Project(existing, StateName, *mDataJournal, mTextEvidenceStore);
			existing = record;
			RecordDataChanges(aliased ? nullptr : &prior, existing, "UpsertByCommandId",
				aliased ? "aliased_prior_value_unknown" : "prior_record_not_retained");
			return;
		}
	}
	mRecords.push_back(record);
	RecordDataChanges(nullptr, mRecords.back(), "UpsertByCommandId");
	Trim();
}

void AiRequestLifecycleRegistry::Trim() {
	while (mRecords.size() > mConfig.maxRecords) {
		mRecords.pop_front();
	}
}

void AiRequestLifecycleRegistry::ApplyTimeoutPolicy(AiLifecycleRecord& record) const {
	const uint64_t timeoutBudgetMs = mConfig.defaultTimeoutMs != 0 ? mConfig.defaultTimeoutMs : 30000;
	record.timeoutPolicy = "bounded_default_30s";
	record.timeoutBudgetMs = timeoutBudgetMs;
	if (record.createdAtUnixMs != 0) {
		record.timeoutAtUnixMs = record.createdAtUnixMs + timeoutBudgetMs;
	}
	if (StateIsTerminal(record.state)) {
		record.stale = false;
		if (record.recoveryHint.empty()) {
			record.recoveryHint = "terminal_state_no_retry_required";
		}
		return;
	}
	record.stale = false;
	if (record.recoveryHint.empty()) {
		record.recoveryHint = "mark_timed_out_if_no_terminal_result_before_deadline";
	}
}

size_t AiRequestLifecycleRegistry::MarkStale(uint64_t nowUnixMs) {
	if (nowUnixMs == 0) {
		nowUnixMs = UnixMillisecondsNow();
	}
	size_t staleCount = 0;
	for (AiLifecycleRecord& record : mRecords) {
		if (StateIsTerminal(record.state) || record.timeoutAtUnixMs == 0 || nowUnixMs < record.timeoutAtUnixMs) {
			continue;
		}
		const auto prior = mDataJournal && mDataJournal->IsEnabled()
			? AiLifecycleDataCapture::Project(record, StateName, *mDataJournal, mTextEvidenceStore)
			: AiLifecycleDataCapture::Projection{};
		record.state = AiLifecycleState::TimedOut;
		record.stateReason = "timeout_policy_expired_without_terminal_result";
		record.updatedAtUnixMs = nowUnixMs;
		record.stale = true;
		record.recoveryHint = "retry_with_same_request_id_or_collect_latest_evidence";
		record.safetyDecision = "timed_out_by_lifecycle_policy";
		record.resultStatus = "TimedOut";
		record.errorCode = "lifecycle_timeout";
		RecordDataChanges(&prior, record, "MarkStale");
		ExportRecord(record);
		++staleCount;
	}
	return staleCount;
}

void AiRequestLifecycleRegistry::RecordDataChanges(
	const AiLifecycleDataCapture::Projection* before, const AiLifecycleRecord& after, const char* stage,
	const char* unknownReason) {
	if (!mDataJournal || !mDataJournal->IsEnabled()) return;
	AiDataChangeContext context;
	context.provider = "AiRequestLifecycleRegistry";
	context.domain = "RequestLifecycle";
	// Host and Bridge command ids are independent counters in one shared log.
	context.objectId = mDataProducerScope + ":command:" + std::to_string(after.commandId)
		+ "/record:" + std::to_string(after.sequence);
	context.stage = stage;
	context.sessionId = mDataSessionId;
	context.updatedAtUnixMs = after.updatedAtUnixMs;
	context.operationId = mDataProducerScope + ":lifecycle-write:" + std::to_string(mNextDataOperation++);
	context.operation = std::string(stage) == "MarkStale" ? "timeout_policy" : "upsert";
	AiLifecycleDataCapture::RecordChanges(*mDataJournal, mTextEvidenceStore, context, before, after, StateName, unknownReason);
}

bool AiRequestLifecycleRegistry::ExportRecord(const AiLifecycleRecord& record) const {
	if (mConfig.archiveDirectory.empty()) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(mConfig.archiveDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	const std::filesystem::path path = directory / L"lifecycles.jsonl";
	std::ofstream file(path, std::ios::out | std::ios::app | std::ios::binary);
	if (!file) {
		return false;
	}
	file << "{";
	AppendRecordJson(
		file,
		record,
		mConfig.lineType.empty() ? "request_lifecycle" : mConfig.lineType.c_str(),
		mConfig.legacySchema.empty() ? "ai.runtime.request_lifecycle" : mConfig.legacySchema.c_str(),
		mConfig.registrySchema.empty() ? "ai.runtime.lifecycle_transition" : mConfig.registrySchema.c_str(),
		mConfig.sessionId);
	file << "}\n";
	return true;
}

const char* AiRequestLifecycleRegistry::StateName(AiLifecycleState state) {
	switch (state) {
	case AiLifecycleState::Created: return "Created";
	case AiLifecycleState::Ingressed: return "Ingressed";
	case AiLifecycleState::Validated: return "Validated";
	case AiLifecycleState::Rejected: return "Rejected";
	case AiLifecycleState::Scheduled: return "Scheduled";
	case AiLifecycleState::Executing: return "Executing";
	case AiLifecycleState::WaitingForEvidence: return "WaitingForEvidence";
	case AiLifecycleState::EvidenceReady: return "EvidenceReady";
	case AiLifecycleState::CommandDecoded: return "CommandDecoded";
	case AiLifecycleState::SafetyBlocked: return "SafetyBlocked";
	case AiLifecycleState::AppliedAsDraft: return "AppliedAsDraft";
	case AiLifecycleState::DraftApplied: return "DraftApplied";
	case AiLifecycleState::AwaitingHumanApproval: return "AwaitingHumanApproval";
	case AiLifecycleState::BackpressureBlocked: return "BackpressureBlocked";
	case AiLifecycleState::Completed: return "Completed";
	case AiLifecycleState::Failed: return "Failed";
	case AiLifecycleState::TimedOut: return "TimedOut";
	case AiLifecycleState::Expired: return "Expired";
	case AiLifecycleState::Cancelled: return "Cancelled";
	case AiLifecycleState::RollbackRequested: return "RollbackRequested";
	case AiLifecycleState::RollbackCompleted: return "RollbackCompleted";
	case AiLifecycleState::RolledBack: return "RolledBack";
	case AiLifecycleState::Superseded: return "Superseded";
	default: return "Failed";
	}
}

bool AiRequestLifecycleRegistry::StateIsTerminal(AiLifecycleState state) {
	switch (state) {
	case AiLifecycleState::Rejected:
	case AiLifecycleState::SafetyBlocked:
	case AiLifecycleState::Completed:
	case AiLifecycleState::Failed:
	case AiLifecycleState::TimedOut:
	case AiLifecycleState::Expired:
	case AiLifecycleState::Cancelled:
	case AiLifecycleState::RollbackCompleted:
	case AiLifecycleState::RolledBack:
	case AiLifecycleState::Superseded:
		return true;
	default:
		return false;
	}
}

void AiRequestLifecycleRegistry::AppendRecordJson(
	std::ostream& out,
	const AiLifecycleRecord& record,
	const char* lineType,
	const char* legacySchema,
	const char* registrySchema,
	uint64_t sessionId) {
	out << "\"type\":\"" << EscapeJson(lineType ? lineType : "request_lifecycle") << "\""
		<< ",\"schema\":\"" << EscapeJson(legacySchema ? legacySchema : "ai.runtime.request_lifecycle") << "\""
		<< ",\"registrySchema\":\"" << EscapeJson(registrySchema ? registrySchema : "ai.runtime.lifecycle_transition") << "\"";
	if (sessionId != 0) {
		out << ",\"sessionId\":" << sessionId;
	}
	out << ",\"sequence\":" << record.sequence
		<< ",\"commandId\":" << record.commandId
		<< ",\"requestId\":\"" << EscapeJson(record.requestId) << "\""
		<< ",\"correlationId\":\"" << EscapeJson(record.correlationId) << "\""
		<< ",\"taskType\":\"" << EscapeJson(record.taskType) << "\""
		<< ",\"domain\":\"" << EscapeJson(record.domain) << "\""
		<< ",\"toolOrCommand\":\"" << EscapeJson(record.toolOrCommand) << "\""
		<< ",\"source\":\"" << EscapeJson(record.source) << "\""
		<< ",\"accessLevel\":\"" << EscapeJson(record.accessLevel) << "\""
		<< ",\"state\":\"" << StateName(record.state) << "\""
		<< ",\"stateReason\":\"" << EscapeJson(record.stateReason) << "\""
		<< ",\"createdAtUnixMs\":" << record.createdAtUnixMs
		<< ",\"updatedAtUnixMs\":" << record.updatedAtUnixMs
		<< ",\"timeoutPolicy\":{"
		<< "\"policy\":\"" << EscapeJson(record.timeoutPolicy) << "\""
		<< ",\"budgetMs\":" << record.timeoutBudgetMs
		<< ",\"deadlineUnixMs\":" << record.timeoutAtUnixMs
		<< ",\"stale\":" << (record.stale ? "true" : "false")
		<< ",\"recoveryHint\":\"" << EscapeJson(record.recoveryHint) << "\""
		<< "}"
		<< ",\"safetyDecision\":\"" << EscapeJson(record.safetyDecision) << "\""
		<< ",\"humanApprovalRequired\":" << (record.humanApprovalRequired ? "true" : "false")
		<< ",\"resultStatus\":\"" << EscapeJson(record.resultStatus) << "\""
		<< ",\"errorCode\":\"" << EscapeJson(record.errorCode) << "\""
		<< ",\"artifactPath\":\"" << EscapeJson(record.artifactPath) << "\""
		<< ",\"safety\":{"
		<< "\"sourceBundleMutation\":" << (record.sourceBundleMutation ? "true" : "false")
		<< ",\"runtimeMutation\":" << (record.runtimeMutation ? "true" : "false")
		<< ",\"canonicalRoiReplacement\":" << (record.canonicalRoiReplacement ? "true" : "false")
		<< ",\"debugMutationCommands\":" << (record.debugMutationCommands ? "true" : "false")
		<< ",\"noSave\":" << (record.noSave ? "true" : "false")
		<< ",\"localFileBridge\":" << (record.localFileBridge ? "true" : "false")
		<< "}";
}
