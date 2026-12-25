#pragma once

#include "AiNativeProjectAdapterContract.h"

#include <string>
#include <vector>

inline constexpr const char* kAiNativeFoundationStableProfileId =
	"ai.native.foundation.stable";
inline constexpr const char* kAiNativeVisibleConstructionStableProfileId =
	"ai.native.visible-construction.stable";
inline constexpr const char* kAiNativeMapDesignReactStableProfileId =
	"ai.native.map-design-react.stable";
inline constexpr const char* kAiNativeStableProfileVersion = "1.4.0";
inline constexpr const char* kAiNativeFoundationStableProfileVersion = "1.3.0";

struct AiNativeStableMethodRequirement {
	std::string method;
};

struct AiNativeStableCapabilityRequirement {
	std::string capabilityId;
	std::string minimumVersion;
	AiNativeAdapterAccessClass maximumAccess = AiNativeAdapterAccessClass::ReadOnly;
	std::vector<AiNativeStableMethodRequirement> methods;
};

struct AiNativeStableProfileDefinition {
	std::string profileId;
	std::string version;
	std::string maturity;
	std::vector<std::string> requiredRuntimeSemantics;
	std::vector<AiNativeStableCapabilityRequirement> capabilities;
};

struct AiNativeStableProfileIssue {
	std::string code;
	std::string capabilityId;
	std::string method;
	std::string message;
	std::string remediation;
};

struct AiNativeStableProfileReport {
	bool conformant = false;
	std::string profileId;
	std::string profileVersion;
	std::vector<std::string> verifiedCapabilities;
	std::vector<std::string> verifiedBindings;
	std::vector<std::string> verifiedRuntimeSemantics;
	std::vector<AiNativeStableProfileIssue> issues;
};

bool AiNativeResolveOfficialStableProfile(
	const std::string& profileId,
	const std::string& profileVersion,
	AiNativeStableProfileDefinition& outProfile);

AiNativeStableProfileReport AiNativeEvaluateOfficialStableProfile(
	const AiNativeProjectAdapterDescriptor& adapter);

// Fail-closed gate used before a project-specific handler runs. A project may
// select an official profile but cannot redefine or delete its requirements.
bool AiNativeValidateAdapterCallAgainstOfficialProfile(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& consumerSafety,
	const AiNativeAdapterCall& call,
	std::string& outErrorCode,
	std::string& outErrorMessage);

std::string AiNativeSerializeStableProfileReportJson(
	const AiNativeStableProfileReport& report);
