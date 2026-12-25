#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

enum class AiAgentToolStatus {
	Accepted,
	Running,
	Completed,
	Failed,
	SafetyBlocked,
	Cancelled
};

struct AiAgentToolDescriptor {
	std::string toolId;
	std::string version;
	std::string domain;
	std::string purpose;
	std::string inputSchemaRef;
	std::string outputSchemaRef;
	std::string inputSchemaJson;
	std::string accessClass;
	std::vector<std::string> supportedExecutionProfiles;
	std::string sessionRequirement;
	std::string transactionBehavior;
	bool longRunning = false;
	std::vector<std::string> artifactKinds;
	std::string safetyBoundary;
	std::string handlerBinding;
};

struct AiAgentToolRequest {
	std::string protocolVersion;
	std::string requestId;
	std::string correlationId;
	std::string toolId;
	std::string toolVersion;
	std::string executionProfile;
	std::string sessionId;
	std::string transactionId;
	std::string invokeMode;
	uint64_t timeoutMs = 30000;
};

struct AiAgentToolHandlerResult {
	AiAgentToolStatus status = AiAgentToolStatus::Failed;
	bool resultAvailable = false;
	std::string outputSummaryJson;
	std::vector<std::string> artifactRefs;
	std::string errorDomain;
	std::string errorCode;
	std::string errorMessage;
	std::string retryDisposition = "never";
};

struct AiAgentArtifactDescriptor {
	std::string artifactId;
	std::string resourceKind;
	std::string mediaType;
	std::string sha256;
	uint64_t byteSize = 0;
	std::string availability = "ready";
	std::string lifetime;
	bool previewAvailable = false;
	std::string createdByRequestId;
	std::string sessionId;
	std::filesystem::path endpointPath;
};

struct AiAgentSessionRecord {
	std::string sessionId;
	std::string status;
	std::string sessionKind;
	std::vector<std::string> enabledDomains;
	std::string fixtureId;
	std::string executionProfile;
	std::string rootBaselineRef;
	std::string workingBaselineRef;
	std::string activeTransactionId;
	std::vector<std::string> sessionArtifactIds;
	uint32_t sessionOwnedResidueCount = 0;
};

struct AiAgentTransactionRecord {
	std::string transactionId;
	std::string sessionId;
	std::string domain;
	std::string status;
	std::string parentWorkingBaselineRef;
	std::string patchSpecRef;
	std::string resultingStateRef;
	std::vector<std::string> verificationArtifactRefs;
	uint32_t transactionResidueCount = 0;
};

class AiAgentToolRegistry {
public:
	AiAgentToolRegistry();

	const AiAgentToolDescriptor* Find(const std::string& toolId) const;
	const std::vector<AiAgentToolDescriptor>& Tools() const { return mTools; }
	std::string BuildCompactListJson() const;
	std::string BuildDescriptorJson(const AiAgentToolDescriptor& descriptor) const;

private:
	std::vector<AiAgentToolDescriptor> mTools;
};

class AiAgentToolRuntime {
public:
	using Handler = std::function<AiAgentToolHandlerResult(
		const AiAgentToolRequest&,
		const AiAgentToolDescriptor&)>;

	bool Initialize(const std::filesystem::path& endpointRoot);
	void Shutdown();
	bool IsInitialized() const { return mInitialized; }

	const AiAgentToolRegistry& Registry() const { return mRegistry; }
	AiAgentToolHandlerResult Invoke(const AiAgentToolRequest& request, const Handler& handler);
	std::string BuildCoreResultJson(
		const AiAgentToolRequest& request,
		const AiAgentToolHandlerResult& result) const;

	bool PersistTextArtifact(
		const AiAgentToolRequest& request,
		const std::string& resourceKind,
		const std::string& mediaType,
		const std::string& lifetime,
		const std::string& text,
		bool previewAvailable,
		AiAgentArtifactDescriptor& outDescriptor,
		std::string& outError);
	bool ImportFileArtifact(
		const AiAgentToolRequest& request,
		const std::string& resourceKind,
		const std::string& mediaType,
		const std::string& lifetime,
		const std::filesystem::path& sourcePath,
		bool previewAvailable,
		AiAgentArtifactDescriptor& outDescriptor,
		std::string& outError);
	const AiAgentArtifactDescriptor* FindArtifact(const std::string& artifactId) const;
	bool ReleaseArtifact(
		const std::string& artifactId,
		const std::string& owningSessionId,
		std::string& outError);

	bool OpenSession(const AiAgentSessionRecord& session, std::string& outError);
	AiAgentSessionRecord* FindSession(const std::string& sessionId);
	const AiAgentSessionRecord* FindSession(const std::string& sessionId) const;
	bool CloseSession(
		const std::string& sessionId,
		uint32_t sessionOwnedResidueCount,
		bool cleanupPassed,
		std::string& outError);

	bool CreateTransaction(const AiAgentTransactionRecord& transaction, std::string& outError);
	AiAgentTransactionRecord* FindTransaction(const std::string& transactionId);
	const AiAgentTransactionRecord* FindTransaction(const std::string& transactionId) const;
	bool MarkTransactionRolledBack(
		const std::string& transactionId,
		uint32_t transactionResidueCount,
		const std::vector<std::string>& verificationArtifactRefs,
		std::string& outError);

	std::filesystem::path EndpointRoot() const { return mEndpointRoot; }

private:
	AiAgentToolHandlerResult ValidateRequest(const AiAgentToolRequest& request) const;
	bool WriteArtifactCatalogRecord(const AiAgentArtifactDescriptor& descriptor, std::string& outError) const;
	void ReleaseSessionEphemeralArtifacts(const std::string& sessionId);

	bool mInitialized = false;
	uint64_t mArtifactSequence = 0;
	std::filesystem::path mEndpointRoot;
	std::filesystem::path mArtifactRoot;
	std::filesystem::path mArtifactCatalogPath;
	AiAgentToolRegistry mRegistry;
	std::unordered_map<std::string, AiAgentArtifactDescriptor> mArtifacts;
	std::unordered_map<std::string, AiAgentSessionRecord> mSessions;
	std::unordered_map<std::string, AiAgentTransactionRecord> mTransactions;
};

const char* AiAgentToolStatusName(AiAgentToolStatus status);
std::string AiAgentToolEscapeJson(const std::string& value);
