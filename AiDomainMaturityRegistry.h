#pragma once

#include <cstdint>
#include <string>
#include <vector>

enum class AiDomainMaturityLevel : int {
	DescriptorOnly = 0,
	SchemaReady = 1,
	AdapterProofReady = 2,
	SnapshotQueryReady = 3,
	LiveCommandReady = 4,
	DraftAuthoringReady = 5,
	LiveMutationReady = 6
};

struct AiDomainMaturityRecord {
	std::string domain;
	AiDomainMaturityLevel maturityLevel = AiDomainMaturityLevel::DescriptorOnly;
	std::string readMaturity;
	std::string writeMaturity;
	std::string authoringMaturity;
	bool schemaAvailable = false;
	bool adapterProofAvailable = false;
	bool snapshotQueryAvailable = false;
	bool liveQueryAvailable = false;
	bool liveCommandAvailable = false;
	bool draftAuthoringAvailable = false;
	bool liveMutationAvailable = false;
	bool supportsRead = false;
	bool supportsLiveQuery = false;
	bool supportsCommand = false;
	bool supportsDraftAuthoring = false;
	bool supportsLiveMutation = false;
	std::string transportExposure = "none";
	bool productionRemoteAllowed = false;
	std::vector<std::string> supportedTools;
	std::vector<std::string> unsupportedClaims;
	std::vector<std::string> evidenceRefs;
	std::string lastValidatedAt;
};

class AiDomainMaturityRegistry {
public:
	void Reset();
	void Register(const AiDomainMaturityRecord& record);
	const std::vector<AiDomainMaturityRecord>& GetRecords() const { return mRecords; }
	const AiDomainMaturityRecord* Find(const std::string& domain) const;

	bool ExportJson(const std::wstring& artifactDirectory, uint64_t sessionId) const;
	std::string BuildRecordsJson() const;

	static const char* LevelName(AiDomainMaturityLevel level);

private:
	std::vector<AiDomainMaturityRecord> mRecords;
};
