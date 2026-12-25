/*
Interview Review Notes
Small JSON helpers for P6D evidence-backed lifecycle close records.
*/

#include "AiRequestEvidenceRefs.h"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <ostream>
#include <sstream>

std::string AiEvidenceEscapeJson(const std::string& value) {
	std::string out;
	out.reserve(value.size() + 8);
	for (const char c : value) {
		switch (c) {
		case '\\': out += "\\\\"; break;
		case '"': out += "\\\""; break;
		case '\n': out += "\\n"; break;
		case '\r': out += "\\r"; break;
		case '\t': out += "\\t"; break;
		default:
			out.push_back(static_cast<unsigned char>(c) < 0x20 ? ' ' : c);
			break;
		}
	}
	return out;
}

std::string AiEvidenceStableHash(const std::string& value) {
	uint64_t hash = 1469598103934665603ull;
	for (const unsigned char c : value) {
		hash ^= static_cast<uint64_t>(c);
		hash *= 1099511628211ull;
	}
	std::ostringstream out;
	out << "fnv1a64:" << std::hex << std::uppercase << std::setw(16) << std::setfill('0') << hash;
	return out.str();
}

namespace {
	void AppendStringArray(std::ostream& out, const std::vector<std::string>& values) {
		out << '[';
		for (size_t i = 0; i < values.size(); ++i) {
			if (i != 0) {
				out << ',';
			}
			out << '"' << AiEvidenceEscapeJson(values[i]) << '"';
		}
		out << ']';
	}

	void AppendEvidenceRef(std::ostream& out, const AiEvidenceRef& ref) {
		out << "{"
			<< "\"id\":\"" << AiEvidenceEscapeJson(ref.id) << "\""
			<< ",\"kind\":\"" << AiEvidenceEscapeJson(ref.kind) << "\""
			<< ",\"source\":\"" << AiEvidenceEscapeJson(ref.source) << "\""
			<< ",\"semanticLayer\":\"" << AiEvidenceEscapeJson(ref.semanticLayer) << "\""
			<< ",\"artifactPath\":\"" << AiEvidenceEscapeJson(ref.artifactPath) << "\""
			<< ",\"artifactHash\":\"" << AiEvidenceEscapeJson(ref.artifactHash) << "\""
			<< ",\"archivePath\":\"" << AiEvidenceEscapeJson(ref.archivePath) << "\"";
		if (ref.hasArchiveLine) {
			out << ",\"archiveLine\":" << ref.archiveLine;
		}
		else {
			out << ",\"archiveLine\":null";
		}
		out << ",\"inlineSummary\":\"" << AiEvidenceEscapeJson(ref.inlineSummary) << "\""
			<< ",\"inlineSummaryHash\":\"" << AiEvidenceEscapeJson(ref.inlineSummaryHash) << "\""
			<< "}";
	}

	void AppendResultRef(std::ostream& out, const AiResultRef& ref) {
		out << "{"
			<< "\"id\":\"" << AiEvidenceEscapeJson(ref.id) << "\""
			<< ",\"status\":\"" << AiEvidenceEscapeJson(ref.status) << "\""
			<< ",\"artifactPath\":\"" << AiEvidenceEscapeJson(ref.artifactPath) << "\""
			<< ",\"artifactHash\":\"" << AiEvidenceEscapeJson(ref.artifactHash) << "\""
			<< ",\"payloadInlineSummary\":\"" << AiEvidenceEscapeJson(ref.payloadInlineSummary) << "\""
			<< ",\"payloadInlineSummaryHash\":\"" << AiEvidenceEscapeJson(ref.payloadInlineSummaryHash) << "\""
			<< "}";
	}

	void AppendArtifactRef(std::ostream& out, const AiArtifactRef& ref) {
		out << "{"
			<< "\"path\":\"" << AiEvidenceEscapeJson(ref.path) << "\""
			<< ",\"hash\":\"" << AiEvidenceEscapeJson(ref.hash) << "\""
			<< ",\"kind\":\"" << AiEvidenceEscapeJson(ref.kind) << "\""
			<< ",\"projectRelative\":" << (ref.projectRelative ? "true" : "false")
			<< ",\"sidecarOnly\":" << (ref.sidecarOnly ? "true" : "false")
			<< "}";
	}

	void AppendAttributionItem(std::ostream& out, const AiAttributionItem& item) {
		out << "{"
			<< "\"key\":\"" << AiEvidenceEscapeJson(item.key) << "\""
			<< ",\"status\":\"" << AiEvidenceEscapeJson(item.status) << "\""
			<< ",\"reason\":\"" << AiEvidenceEscapeJson(item.reason) << "\""
			<< ",\"evidenceIds\":";
		AppendStringArray(out, item.evidenceIds);
		out << "}";
	}
}

void AppendAiLifecycleCloseRecordJson(std::ostream& out, const AiLifecycleCloseRecord& record) {
	out << "\"type\":\"request_lifecycle_close\""
		<< ",\"schema\":\"ai.runtime.request_lifecycle.close\""
		<< ",\"schemaVersion\":\"0.1.0\""
		<< ",\"sessionId\":" << record.sessionId
		<< ",\"sequence\":" << record.sequence
		<< ",\"commandId\":" << record.commandId
		<< ",\"requestId\":\"" << AiEvidenceEscapeJson(record.requestId) << "\""
		<< ",\"correlationId\":\"" << AiEvidenceEscapeJson(record.correlationId) << "\""
		<< ",\"domain\":\"" << AiEvidenceEscapeJson(record.domain) << "\""
		<< ",\"toolOrCommand\":\"" << AiEvidenceEscapeJson(record.toolOrCommand) << "\""
		<< ",\"source\":\"" << AiEvidenceEscapeJson(record.source) << "\""
		<< ",\"accessLevel\":\"" << AiEvidenceEscapeJson(record.accessLevel) << "\""
		<< ",\"authority\":{"
		<< "\"closePolicyAuthority\":\"AiRequestLifecycleController\""
		<< ",\"transitionArchiveBackend\":\"AiRequestLifecycleRegistry\""
		<< ",\"requestIdentityPolicy\":\"inline_result_payload_preferred_registry_lookup_fallback\""
		<< ",\"authorityVersion\":\"p6d_plus_hardening_v0\""
		<< "}"
		<< ",\"finalState\":\"" << AiRequestLifecycleRegistry::StateName(record.finalState) << "\""
		<< ",\"closedReason\":\"" << AiEvidenceEscapeJson(record.closedReason) << "\""
		<< ",\"resultStatus\":\"" << AiEvidenceEscapeJson(record.resultStatus) << "\""
		<< ",\"errorCode\":\"" << AiEvidenceEscapeJson(record.errorCode) << "\""
		<< ",\"createdAtUnixMs\":" << record.createdAtUnixMs
		<< ",\"closedAtUnixMs\":" << record.closedAtUnixMs
		<< ",\"statePath\":";
	AppendStringArray(out, record.statePath);
	out << ",\"semanticLayers\":";
	AppendStringArray(out, record.semanticLayers);
	out << ",\"evidenceRefs\":[";
	for (size_t i = 0; i < record.evidenceRefs.size(); ++i) {
		if (i != 0) {
			out << ',';
		}
		AppendEvidenceRef(out, record.evidenceRefs[i]);
	}
	out << "],\"resultRefs\":[";
	for (size_t i = 0; i < record.resultRefs.size(); ++i) {
		if (i != 0) {
			out << ',';
		}
		AppendResultRef(out, record.resultRefs[i]);
	}
	out << "],\"artifactRefs\":[";
	for (size_t i = 0; i < record.artifactRefs.size(); ++i) {
		if (i != 0) {
			out << ',';
		}
		AppendArtifactRef(out, record.artifactRefs[i]);
	}
	out << "],\"attribution\":{\"items\":[";
	for (size_t i = 0; i < record.attributionItems.size(); ++i) {
		if (i != 0) {
			out << ',';
		}
		AppendAttributionItem(out, record.attributionItems[i]);
	}
	out << "]}"
		<< ",\"missingEvidence\":";
	AppendStringArray(out, record.missingEvidence);
	out << ",\"safetyDecision\":{"
		<< "\"decision\":\"" << AiEvidenceEscapeJson(record.safetyDecision.decision) << "\""
		<< ",\"reason\":\"" << AiEvidenceEscapeJson(record.safetyDecision.reason) << "\""
		<< ",\"humanApprovalRequired\":" << (record.safetyDecision.humanApprovalRequired ? "true" : "false")
		<< ",\"sourceBundleMutation\":" << (record.safetyDecision.sourceBundleMutation ? "true" : "false")
		<< ",\"runtimeMutation\":" << (record.safetyDecision.runtimeMutation ? "true" : "false")
		<< ",\"canonicalRoiReplacement\":" << (record.safetyDecision.canonicalRoiReplacement ? "true" : "false")
		<< ",\"debugMutationCommands\":" << (record.safetyDecision.debugMutationCommands ? "true" : "false")
		<< ",\"originalAssetOverwrite\":" << (record.safetyDecision.originalAssetOverwrite ? "true" : "false")
		<< ",\"noImplicitLatest\":" << (record.safetyDecision.noImplicitLatest ? "true" : "false")
		<< ",\"boundedScans\":" << (record.safetyDecision.boundedScans ? "true" : "false")
		<< ",\"noSave\":" << (record.safetyDecision.noSave ? "true" : "false")
		<< ",\"localFileBridge\":" << (record.safetyDecision.localFileBridge ? "true" : "false")
		<< "}"
		<< ",\"budgetPolicy\":{"
		<< "\"policy\":\"" << AiEvidenceEscapeJson(record.budgetPolicy.policy) << "\""
		<< ",\"budgetMs\":" << record.budgetPolicy.budgetMs
		<< ",\"deadlineUnixMs\":" << record.budgetPolicy.deadlineUnixMs
		<< ",\"timedOut\":" << (record.budgetPolicy.timedOut ? "true" : "false")
		<< ",\"backpressurePolicy\":\"" << AiEvidenceEscapeJson(record.budgetPolicy.backpressurePolicy) << "\""
		<< ",\"decision\":\"" << AiEvidenceEscapeJson(record.budgetPolicy.decision) << "\""
		<< ",\"reason\":\"" << AiEvidenceEscapeJson(record.budgetPolicy.reason) << "\""
		<< ",\"inflightKey\":\"" << AiEvidenceEscapeJson(record.budgetPolicy.inflightKey) << "\""
		<< ",\"queueDepthObserved\":" << record.budgetPolicy.queueDepthObserved
		<< ",\"maxInFlight\":" << record.budgetPolicy.maxInFlight
		<< ",\"budgetExceeded\":" << (record.budgetPolicy.budgetExceeded ? "true" : "false")
		<< "}";
}

std::string BuildAiLifecycleCloseRecordJson(const AiLifecycleCloseRecord& record) {
	std::ostringstream out;
	out << "{";
	AppendAiLifecycleCloseRecordJson(out, record);
	out << "}";
	return out.str();
}

bool AppendAiLifecycleCloseRecordJsonl(const std::wstring& archiveDirectory, const AiLifecycleCloseRecord& record) {
	if (archiveDirectory.empty()) {
		return false;
	}
	std::error_code ec;
	const std::filesystem::path directory(archiveDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	const std::filesystem::path path = directory / L"request_lifecycle_closes.jsonl";
	std::ofstream file(path, std::ios::out | std::ios::app | std::ios::binary);
	if (!file) {
		return false;
	}
	file << BuildAiLifecycleCloseRecordJson(record) << "\n";
	return true;
}
