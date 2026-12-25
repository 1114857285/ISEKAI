#pragma once

#include <DirectXMath.h>

#include <cstddef>
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

struct AiLdi6ExecutionSubjectBinding {
	std::string subjectKind;
	std::string subjectId;
	std::string subjectArtifactRef;
	std::string subjectArtifactSha256;
	std::string subjectContainerRef;
	std::string subjectContainerSha256;
	std::string sourceSceneArtifactRef;
	std::string sourceSceneArtifactSha256;
	std::string bindingDefinitionSha256;
	std::string frozenSourceSceneSha256;
	std::string temporaryObjectSetSha256;
};

struct AiLdi6VerifiedControlExecutionProfile {
	double fixedTimeStepSeconds = 0.0;
	double evidenceSampleIntervalSeconds = 0.0;
	double timeoutSeconds = 0.0;
	double stallDurationSeconds = 0.0;
	double stallSpeedThreshold = 0.0;
	double stallProgressThreshold = 0.0;
	float checkpointRadius = 0.0f;
	float desiredHorizontalSpeed = 0.0f;
	std::size_t minimumSupportedSampleCount = 0;
	double minimumContinuousSupportDuration = 0.0;
	bool supportBodyIdentityRequired = false;
	bool activeContactRequired = false;
};

struct AiLdi6VerifiedExecutionContext {
	bool verified = false;
	bool runtimeAdapterExecutionAuthorized = false;
	bool runtimeEvidenceWriteAuthorized = false;
	bool runtimeValidationAuthorized = false;
	bool firstRuntimeExecutionAuthorized = false;
	bool controlsExecutionAuthorized = false;
	bool realCasesExecutionAuthorized = false;
	bool productionWriteAuthorized = false;
	std::filesystem::path projectRoot;
	std::string runIdentityId;
	std::string runIdentityManifestRef;
	std::string runIdentityManifestSha256;
	std::string sourceLockManifestRef;
	std::string sourceLockManifestSha256;
	std::string sourceReviewApprovedDecisionRef;
	std::string sourceReviewApprovedDecisionSha256;
	std::string firstRuntimeExecutionApprovedDecisionRef;
	std::string firstRuntimeExecutionApprovedDecisionSha256;
	std::string runtimeAdapterSourceSetSha256;
	std::string runnerSourceSetSha256;
	std::string runtimeConfigRef;
	std::string runtimeConfigSha256;
	std::string acceptanceProfilesRef;
	std::string acceptanceProfilesSha256;
	AiLdi6VerifiedControlExecutionProfile controlExecutionProfile = {};
	std::string testRunId;
	std::string exactEvidenceDirectory;
	std::vector<AiLdi6ExecutionSubjectBinding> subjectBindings;
};

struct AiLdi6ExecutionIdentityVerificationRequest {
	std::filesystem::path projectRoot;
	std::string manifestRef;
	std::string manifestSha256;
};

struct AiLdi6ExecutionIdentityVerificationResult {
	bool verified = false;
	std::string reasonCode;
	AiLdi6VerifiedExecutionContext context;
};

struct AiLdi6VerifiedControlObject {
	std::string temporaryObjectId;
	std::string objectRoleId;
	std::string sourceRoleId;
	std::string objectClass;
	std::string colliderPolicy;
	std::string sourceTransformSha256;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rotationEulerRadians = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
};

struct AiLdi6VerifiedControlDefinition {
	std::string controlId;
	std::string fixtureSha256;
	std::string bindingDefinitionSha256;
	std::string temporaryObjectSetSha256;
	std::string sourceSceneSha256;
	std::vector<AiLdi6VerifiedControlObject> objects;
	std::vector<DirectX::XMFLOAT3> controllerPath;
	std::vector<std::string> declaredCheckpointOrder;
	std::vector<std::string> emittedCheckpointOrder;
	std::vector<std::pair<std::string, std::string>> expectedDomainStates;
	std::vector<std::pair<std::string, std::string>> nonTargetDomainRequirements;
	std::vector<std::string> expectedReasonCodes;
	std::vector<std::string> requiredEvidenceTypes;
	std::vector<std::string> forbiddenFailureReasons;
	bool cleanupMustPassWithZeroResidue = true;
};

AiLdi6ExecutionIdentityVerificationResult AiLdi6VerifyExecutionIdentity(
	const AiLdi6ExecutionIdentityVerificationRequest& request);

bool AiLdi6LoadVerifiedControlDefinition(
	const AiLdi6VerifiedExecutionContext& context,
	const std::string& controlId,
	AiLdi6VerifiedControlDefinition& outDefinition,
	std::string& outReasonCode);

bool AiLdi6ComputeFileSha256(
	const std::filesystem::path& path,
	std::string& outSha256);

std::string AiLdi6Sha256Text(const std::string& text);

bool AiLdi6IsLowerHexSha256(const std::string& value);
