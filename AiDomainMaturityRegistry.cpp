#include "AiDomainMaturityRegistry.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace {
	std::string EscapeDomainMaturityJson(const std::string& value) {
		std::string escaped;
		escaped.reserve(value.size() + 8);
		for (const char c : value) {
			switch (c) {
			case '\\': escaped += "\\\\"; break;
			case '"': escaped += "\\\""; break;
			case '\n': escaped += "\\n"; break;
			case '\r': escaped += "\\r"; break;
			case '\t': escaped += "\\t"; break;
			default:
				escaped += static_cast<unsigned char>(c) < 0x20 ? ' ' : c;
				break;
			}
		}
		return escaped;
	}

	void AppendStringArrayJson(std::ostream& out, const std::vector<std::string>& values) {
		out << '[';
		for (size_t i = 0; i < values.size(); ++i) {
			if (i != 0) {
				out << ',';
			}
			out << '"' << EscapeDomainMaturityJson(values[i]) << '"';
		}
		out << ']';
	}

	void AppendRecordJson(std::ostream& out, const AiDomainMaturityRecord& record) {
		out << "{"
			<< "\"domain\":\"" << EscapeDomainMaturityJson(record.domain) << "\""
			<< ",\"maturityLevel\":" << static_cast<int>(record.maturityLevel)
			<< ",\"maturityName\":\"" << AiDomainMaturityRegistry::LevelName(record.maturityLevel) << "\""
			<< ",\"readMaturity\":\"" << EscapeDomainMaturityJson(record.readMaturity) << "\""
			<< ",\"writeMaturity\":\"" << EscapeDomainMaturityJson(record.writeMaturity) << "\""
			<< ",\"authoringMaturity\":\"" << EscapeDomainMaturityJson(record.authoringMaturity) << "\""
			<< ",\"schemaAvailable\":" << (record.schemaAvailable ? "true" : "false")
			<< ",\"adapterProofAvailable\":" << (record.adapterProofAvailable ? "true" : "false")
			<< ",\"snapshotQueryAvailable\":" << (record.snapshotQueryAvailable ? "true" : "false")
			<< ",\"liveQueryAvailable\":" << (record.liveQueryAvailable ? "true" : "false")
			<< ",\"liveCommandAvailable\":" << (record.liveCommandAvailable ? "true" : "false")
			<< ",\"draftAuthoringAvailable\":" << (record.draftAuthoringAvailable ? "true" : "false")
			<< ",\"liveMutationAvailable\":" << (record.liveMutationAvailable ? "true" : "false")
			<< ",\"supportsRead\":" << (record.supportsRead ? "true" : "false")
			<< ",\"supportsLiveQuery\":" << (record.supportsLiveQuery ? "true" : "false")
			<< ",\"supportsCommand\":" << (record.supportsCommand ? "true" : "false")
			<< ",\"supportsDraftAuthoring\":" << (record.supportsDraftAuthoring ? "true" : "false")
			<< ",\"supportsLiveMutation\":" << (record.supportsLiveMutation ? "true" : "false")
			<< ",\"transportExposure\":\"" << EscapeDomainMaturityJson(record.transportExposure) << "\""
			<< ",\"productionRemoteAllowed\":" << (record.productionRemoteAllowed ? "true" : "false")
			<< ",\"supportedTools\":";
		AppendStringArrayJson(out, record.supportedTools);
		out << ",\"unsupportedClaims\":";
		AppendStringArrayJson(out, record.unsupportedClaims);
		out << ",\"evidenceRefs\":";
		AppendStringArrayJson(out, record.evidenceRefs);
		out << ",\"lastValidatedAt\":\"" << EscapeDomainMaturityJson(record.lastValidatedAt) << "\""
			<< ",\"safety\":{"
			<< "\"sourceBundleMutation\":false"
			<< ",\"canonicalRoiReplacement\":false"
			<< ",\"runtimeMutation\":false"
			<< ",\"debugMutationCommands\":false"
			<< ",\"remoteProductionMutation\":false"
			<< ",\"noImplicitLatest\":true"
			<< ",\"boundedScans\":true"
			<< "}"
			<< "}";
	}
}

void AiDomainMaturityRegistry::Reset() {
	mRecords.clear();
}

void AiDomainMaturityRegistry::Register(const AiDomainMaturityRecord& record) {
	const auto found = std::find_if(mRecords.begin(), mRecords.end(),
		[&](const AiDomainMaturityRecord& item) {
			return item.domain == record.domain;
		});
	if (found != mRecords.end()) {
		*found = record;
		return;
	}
	mRecords.push_back(record);
}

const AiDomainMaturityRecord* AiDomainMaturityRegistry::Find(const std::string& domain) const {
	const auto found = std::find_if(mRecords.begin(), mRecords.end(),
		[&](const AiDomainMaturityRecord& item) {
			return item.domain == domain;
		});
	return found != mRecords.end() ? &(*found) : nullptr;
}

bool AiDomainMaturityRegistry::ExportJson(const std::wstring& artifactDirectory, uint64_t sessionId) const {
	std::error_code ec;
	const std::filesystem::path directory(artifactDirectory);
	std::filesystem::create_directories(directory, ec);
	if (ec) {
		return false;
	}
	std::ofstream out{ directory / "domain_maturity_registry.json", std::ios::out | std::ios::trunc | std::ios::binary };
	if (!out) {
		return false;
	}
	out << "{\n"
		<< "  \"schema\":\"ai.runtime.domain_maturity_registry\",\n"
		<< "  \"version\":\"0.1.0\",\n"
		<< "  \"sessionId\":" << sessionId << ",\n"
		<< "  \"domainCount\":" << mRecords.size() << ",\n"
		<< "  \"summary\":{\n"
		<< "    \"isUnifiedStateMachine\":false,\n"
		<< "    \"isHybridAsyncSidecar\":true,\n"
		<< "    \"productionRemoteAllowed\":false,\n"
		<< "    \"liveCommandExecutionDefaultEnabled\":false\n"
		<< "  },\n"
		<< "  \"records\":" << BuildRecordsJson() << "\n"
		<< "}\n";
	return true;
}

std::string AiDomainMaturityRegistry::BuildRecordsJson() const {
	std::ostringstream out;
	out << '[';
	for (size_t i = 0; i < mRecords.size(); ++i) {
		if (i != 0) {
			out << ',';
		}
		AppendRecordJson(out, mRecords[i]);
	}
	out << ']';
	return out.str();
}

const char* AiDomainMaturityRegistry::LevelName(AiDomainMaturityLevel level) {
	switch (level) {
	case AiDomainMaturityLevel::DescriptorOnly: return "descriptor-only";
	case AiDomainMaturityLevel::SchemaReady: return "schema-ready";
	case AiDomainMaturityLevel::AdapterProofReady: return "adapter-proof-ready";
	case AiDomainMaturityLevel::SnapshotQueryReady: return "snapshot-query-ready";
	case AiDomainMaturityLevel::LiveCommandReady: return "live-command-ready";
	case AiDomainMaturityLevel::DraftAuthoringReady: return "draft-authoring-ready";
	case AiDomainMaturityLevel::LiveMutationReady: return "live-mutation-ready";
	default: return "descriptor-only";
	}
}
