#pragma once

#include <cstdint>
#include <string>
#include <vector>

inline constexpr const char* kAiNativeProjectAdapterContractId =
	"ai-native-project-adapter";
inline constexpr const char* kAiNativeProjectAdapterContractVersion = "1.14.0";

// Full-frame describes spatial coverage, not which compositing passes are
// present. The publisher owns these names so consumers cannot reinterpret a
// scene-only image as player- or developer-facing evidence.
enum class AiNativeFrameCaptureLayer {
	SceneColor,
	PlayerPresentation,
	DeveloperComposite,
	Invalid
};

AiNativeFrameCaptureLayer AiNativeParseFrameCaptureLayer(const std::string& value);
const char* AiNativeFrameCaptureLayerName(AiNativeFrameCaptureLayer layer);
bool AiNativeFrameCaptureLayerContainsGameUi(AiNativeFrameCaptureLayer layer);
bool AiNativeFrameCaptureLayerContainsDeveloperUi(AiNativeFrameCaptureLayer layer);
bool AiNativeValidateFrameCapturePurpose(
	AiNativeFrameCaptureLayer layer,
	const std::string& evidencePurpose,
	std::string& outErrorCode,
	std::string& outErrorMessage);

enum class AiNativeAdapterAccessClass {
	ReadOnly,
	CaptureOnly,
	SessionDraft,
	ProductionMutation
};

enum class AiNativeAdapterCallStatus {
	Accepted,
	Running,
	Completed,
	Rejected,
	Failed,
	Cancelled
};

struct AiNativeSemanticVersion {
	uint32_t major = 0;
	uint32_t minor = 0;
	uint32_t patch = 0;
	std::string prerelease;
	std::string buildMetadata;
};

struct AiNativeAdapterCapability {
	std::string capabilityId;
	std::string version;
	AiNativeAdapterAccessClass maximumAccess = AiNativeAdapterAccessClass::ReadOnly;
	bool asynchronous = false;
	bool sessionRequired = false;
	bool productionWritePossible = false;
};

// Method-level binding health is deliberately part of Describe(). Advertising a
// capability without a real handler is not sufficient for Stable Profile
// conformance. `ready` means the binding can accept a call; request-specific
// runtime data (for example a not-yet-published frame) may still be unavailable.
struct AiNativeAdapterMethodBinding {
	std::string capabilityId;
	std::string method;
	bool bound = false;
	bool ready = false;
	std::string detailCode;
};

struct AiNativeProjectAdapterDescriptor {
	std::string contractId = kAiNativeProjectAdapterContractId;
	std::string contractVersion = kAiNativeProjectAdapterContractVersion;
	std::string adapterId;
	std::string projectId;
	std::string implementationVersion;
	std::string selectedProfileId;
	std::string selectedProfileVersion;
	// Publisher-owned runtime semantics advertised by the real project adapter.
	// The active Construction Host still proves its current role with a live
	// handshake; this list describes supported execution roles.
	std::vector<std::string> runtimeSemantics;
	std::vector<AiNativeAdapterCapability> capabilities;
	std::vector<AiNativeAdapterMethodBinding> methodBindings;
	bool productionWriteEnabledByDefault = false;
};

struct AiNativeAdapterCapabilityRequirement {
	std::string capabilityId;
	std::string minimumVersion;
	bool required = true;
};

struct AiNativeAdapterConsumerRequirements {
	std::string contractId = kAiNativeProjectAdapterContractId;
	std::string minimumContractVersion = kAiNativeProjectAdapterContractVersion;
	uint32_t maximumContractMajorExclusive = 2;
	std::vector<AiNativeAdapterCapabilityRequirement> capabilities;
	bool allowProductionWrite = false;
};

struct AiNativeAdapterCompatibilityIssue {
	std::string code;
	std::string capabilityId;
	std::string message;
};

struct AiNativeAdapterCompatibilityReport {
	bool compatible = false;
	std::string negotiatedContractVersion;
	std::vector<std::string> negotiatedCapabilities;
	std::vector<AiNativeAdapterCompatibilityIssue> issues;
};

struct AiNativeAdapterCall {
	std::string contractVersion = kAiNativeProjectAdapterContractVersion;
	std::string requestId;
	std::string correlationId;
	std::string capabilityId;
	std::string capabilityVersion;
	std::string method;
	AiNativeAdapterAccessClass requestedAccess = AiNativeAdapterAccessClass::ReadOnly;
	std::string sessionId;
	std::string transactionId;
	std::string payloadJson;
	uint64_t timeoutMs = 30000;
};

struct AiNativeAdapterArtifactRef {
	std::string artifactId;
	std::string resourceKind;
	std::string mediaType;
	std::string path;
	std::string sha256;
};

struct AiNativeAdapterCallResult {
	AiNativeAdapterCallStatus status = AiNativeAdapterCallStatus::Failed;
	std::string requestId;
	std::string outputJson;
	std::vector<AiNativeAdapterArtifactRef> artifacts;
	std::string errorCode;
	std::string errorMessage;
	bool projectRuntimeMutated = false;
	bool productionContentMutated = false;
};

class IAiNativeProjectAdapter {
public:
	virtual ~IAiNativeProjectAdapter() = default;

	virtual AiNativeProjectAdapterDescriptor Describe() const = 0;
	virtual AiNativeAdapterCallResult Invoke(const AiNativeAdapterCall& call) = 0;
	virtual AiNativeAdapterCallResult Poll(const std::string& requestId) = 0;
	virtual bool Cancel(const std::string& requestId, std::string& outError) = 0;
};

bool AiNativeParseSemanticVersion(
	const std::string& text,
	AiNativeSemanticVersion& outVersion);
int AiNativeCompareSemanticVersions(
	const AiNativeSemanticVersion& lhs,
	const AiNativeSemanticVersion& rhs);
AiNativeAdapterCompatibilityReport AiNativeEvaluateAdapterCompatibility(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& requirements);
bool AiNativeValidateAdapterCall(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& requirements,
	const AiNativeAdapterCall& call,
	std::string& outErrorCode,
	std::string& outErrorMessage);
const char* AiNativeAdapterAccessClassName(AiNativeAdapterAccessClass accessClass);
const char* AiNativeAdapterCallStatusName(AiNativeAdapterCallStatus status);
