#include "AiNativeProjectAdapterContract.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <unordered_set>

AiNativeFrameCaptureLayer AiNativeParseFrameCaptureLayer(const std::string& value) {
	if (value == "scene_color") return AiNativeFrameCaptureLayer::SceneColor;
	if (value == "player_presentation") return AiNativeFrameCaptureLayer::PlayerPresentation;
	if (value == "developer_composite") return AiNativeFrameCaptureLayer::DeveloperComposite;
	return AiNativeFrameCaptureLayer::Invalid;
}

const char* AiNativeFrameCaptureLayerName(const AiNativeFrameCaptureLayer layer) {
	switch (layer) {
	case AiNativeFrameCaptureLayer::SceneColor: return "scene_color";
	case AiNativeFrameCaptureLayer::PlayerPresentation: return "player_presentation";
	case AiNativeFrameCaptureLayer::DeveloperComposite: return "developer_composite";
	default: return "invalid";
	}
}

bool AiNativeFrameCaptureLayerContainsGameUi(const AiNativeFrameCaptureLayer layer) {
	return layer == AiNativeFrameCaptureLayer::PlayerPresentation ||
		layer == AiNativeFrameCaptureLayer::DeveloperComposite;
}

bool AiNativeFrameCaptureLayerContainsDeveloperUi(const AiNativeFrameCaptureLayer layer) {
	return layer == AiNativeFrameCaptureLayer::DeveloperComposite;
}

bool AiNativeValidateFrameCapturePurpose(
	const AiNativeFrameCaptureLayer layer,
	const std::string& evidencePurpose,
	std::string& outErrorCode,
	std::string& outErrorMessage) {
	outErrorCode.clear();
	outErrorMessage.clear();
	if (layer == AiNativeFrameCaptureLayer::Invalid) {
		outErrorCode = "frame_capture_layer_unsupported";
		outErrorMessage = "captureLayer must be scene_color, player_presentation, or developer_composite";
		return false;
	}
	const bool valid =
		(layer == AiNativeFrameCaptureLayer::SceneColor &&
			(evidencePurpose == "world_geometry" ||
			 evidencePurpose == "visual_attribution" ||
			 evidencePurpose == "clean_scene_review")) ||
		(layer == AiNativeFrameCaptureLayer::PlayerPresentation &&
			(evidencePurpose == "player_experience" ||
			 evidencePurpose == "ui_occlusion" ||
			 evidencePurpose == "interaction_feedback")) ||
		(layer == AiNativeFrameCaptureLayer::DeveloperComposite &&
			(evidencePurpose == "developer_workflow" ||
			 evidencePurpose == "debug_overlay"));
	if (!valid) {
		outErrorCode = "frame_capture_purpose_layer_mismatch";
		outErrorMessage = "evidencePurpose is not eligible for the requested captureLayer";
		return false;
	}
	return true;
}

namespace {

bool ParseVersionPart(const std::string& text, uint32_t& outValue) {
	if (text.empty() || (text.size() > 1 && text.front() == '0')) {
		return false;
	}
	uint64_t value = 0;
	for (const char ch : text) {
		if (!std::isdigit(static_cast<unsigned char>(ch))) {
			return false;
		}
		value = value * 10u + static_cast<uint64_t>(ch - '0');
		if (value > std::numeric_limits<uint32_t>::max()) {
			return false;
		}
	}
	outValue = static_cast<uint32_t>(value);
	return true;
}

bool IsNumericIdentifier(const std::string& text) {
	return !text.empty() && std::all_of(
		text.begin(), text.end(), [](const char ch) {
			return std::isdigit(static_cast<unsigned char>(ch)) != 0;
		});
}

bool IsValidIdentifierList(const std::string& text, const bool rejectNumericLeadingZero) {
	if (text.empty() || text.front() == '.' || text.back() == '.') {
		return false;
	}
	bool previousDot = false;
	std::string identifier;
	for (const char ch : text) {
		const bool dot = ch == '.';
		if (dot && previousDot) {
			return false;
		}
		if (!dot && ch != '-' && !std::isalnum(static_cast<unsigned char>(ch))) {
			return false;
		}
		if (dot) {
			if (rejectNumericLeadingZero && IsNumericIdentifier(identifier) &&
				identifier.size() > 1 && identifier.front() == '0') {
				return false;
			}
			identifier.clear();
		}
		else {
			identifier.push_back(ch);
		}
		previousDot = dot;
	}
	if (rejectNumericLeadingZero && IsNumericIdentifier(identifier) &&
		identifier.size() > 1 && identifier.front() == '0') {
		return false;
	}
	return true;
}

int ComparePrerelease(const std::string& lhs, const std::string& rhs) {
	size_t lhsStart = 0;
	size_t rhsStart = 0;
	while (lhsStart < lhs.size() || rhsStart < rhs.size()) {
		if (lhsStart >= lhs.size()) return -1;
		if (rhsStart >= rhs.size()) return 1;
		const size_t lhsEnd = lhs.find('.', lhsStart);
		const size_t rhsEnd = rhs.find('.', rhsStart);
		const std::string lhsPart = lhs.substr(
			lhsStart, lhsEnd == std::string::npos ? std::string::npos : lhsEnd - lhsStart);
		const std::string rhsPart = rhs.substr(
			rhsStart, rhsEnd == std::string::npos ? std::string::npos : rhsEnd - rhsStart);
		const bool lhsNumeric = IsNumericIdentifier(lhsPart);
		const bool rhsNumeric = IsNumericIdentifier(rhsPart);
		if (lhsNumeric && rhsNumeric && lhsPart != rhsPart) {
			if (lhsPart.size() != rhsPart.size()) return lhsPart.size() < rhsPart.size() ? -1 : 1;
			return lhsPart < rhsPart ? -1 : 1;
		}
		if (lhsNumeric != rhsNumeric) return lhsNumeric ? -1 : 1;
		if (lhsPart != rhsPart) return lhsPart < rhsPart ? -1 : 1;
		lhsStart = lhsEnd == std::string::npos ? lhs.size() : lhsEnd + 1;
		rhsStart = rhsEnd == std::string::npos ? rhs.size() : rhsEnd + 1;
	}
	return 0;
}

int AccessRank(const AiNativeAdapterAccessClass accessClass) {
	switch (accessClass) {
	case AiNativeAdapterAccessClass::ReadOnly: return 0;
	case AiNativeAdapterAccessClass::CaptureOnly: return 1;
	case AiNativeAdapterAccessClass::SessionDraft: return 2;
	case AiNativeAdapterAccessClass::ProductionMutation: return 3;
	}
	return 4;
}

const AiNativeAdapterCapability* FindCapability(
	const AiNativeProjectAdapterDescriptor& adapter,
	const std::string& capabilityId) {
	const auto found = std::find_if(
		adapter.capabilities.begin(),
		adapter.capabilities.end(),
		[&capabilityId](const AiNativeAdapterCapability& capability) {
			return capability.capabilityId == capabilityId;
		});
	return found == adapter.capabilities.end() ? nullptr : &*found;
}

void AddIssue(
	AiNativeAdapterCompatibilityReport& report,
	const std::string& code,
	const std::string& capabilityId,
	const std::string& message) {
	report.issues.push_back({ code, capabilityId, message });
}

} // namespace

bool AiNativeParseSemanticVersion(
	const std::string& text,
	AiNativeSemanticVersion& outVersion) {
	outVersion = {};
	if (text.empty()) {
		return false;
	}
	const size_t buildSeparator = text.find('+');
	if (buildSeparator != std::string::npos) {
		outVersion.buildMetadata = text.substr(buildSeparator + 1);
		if (text.find('+', buildSeparator + 1) != std::string::npos ||
			!IsValidIdentifierList(outVersion.buildMetadata, false)) {
			return false;
		}
	}
	const std::string withoutBuild = text.substr(0, buildSeparator);
	const size_t prereleaseSeparator = withoutBuild.find('-');
	const std::string core = withoutBuild.substr(0, prereleaseSeparator);
	const size_t firstDot = core.find('.');
	const size_t secondDot = firstDot == std::string::npos
		? std::string::npos
		: core.find('.', firstDot + 1);
	if (firstDot == std::string::npos || secondDot == std::string::npos ||
		core.find('.', secondDot + 1) != std::string::npos) {
		return false;
	}
	if (!ParseVersionPart(core.substr(0, firstDot), outVersion.major) ||
		!ParseVersionPart(core.substr(firstDot + 1, secondDot - firstDot - 1), outVersion.minor) ||
		!ParseVersionPart(core.substr(secondDot + 1), outVersion.patch)) {
		return false;
	}
	if (prereleaseSeparator != std::string::npos) {
		outVersion.prerelease = withoutBuild.substr(prereleaseSeparator + 1);
		if (!IsValidIdentifierList(outVersion.prerelease, true)) {
			return false;
		}
	}
	return true;
}

int AiNativeCompareSemanticVersions(
	const AiNativeSemanticVersion& lhs,
	const AiNativeSemanticVersion& rhs) {
	if (lhs.major != rhs.major) return lhs.major < rhs.major ? -1 : 1;
	if (lhs.minor != rhs.minor) return lhs.minor < rhs.minor ? -1 : 1;
	if (lhs.patch != rhs.patch) return lhs.patch < rhs.patch ? -1 : 1;
	if (lhs.prerelease.empty() != rhs.prerelease.empty()) {
		return lhs.prerelease.empty() ? 1 : -1;
	}
	if (lhs.prerelease == rhs.prerelease) return 0;
	return ComparePrerelease(lhs.prerelease, rhs.prerelease);
}

AiNativeAdapterCompatibilityReport AiNativeEvaluateAdapterCompatibility(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& requirements) {
	AiNativeAdapterCompatibilityReport report;
	report.negotiatedContractVersion = adapter.contractVersion;
	if (adapter.contractId != requirements.contractId ||
		adapter.contractId != kAiNativeProjectAdapterContractId) {
		AddIssue(report, "adapter_contract_id_mismatch", "", "Adapter contract id is not supported.");
	}
	AiNativeSemanticVersion adapterContract;
	AiNativeSemanticVersion minimumContract;
	if (!AiNativeParseSemanticVersion(adapter.contractVersion, adapterContract) ||
		!AiNativeParseSemanticVersion(requirements.minimumContractVersion, minimumContract)) {
		AddIssue(report, "adapter_contract_version_invalid", "", "Adapter contract version is not valid SemVer.");
	}
	else if (AiNativeCompareSemanticVersions(adapterContract, minimumContract) < 0 ||
		adapterContract.major >= requirements.maximumContractMajorExclusive) {
		AddIssue(report, "adapter_contract_version_unsupported", "", "Adapter contract version is outside the accepted range.");
	}
	if (adapter.adapterId.empty() || adapter.projectId.empty()) {
		AddIssue(report, "adapter_identity_missing", "", "Adapter id and project id are required.");
	}
	AiNativeSemanticVersion implementationVersion;
	if (!AiNativeParseSemanticVersion(adapter.implementationVersion, implementationVersion)) {
		AddIssue(report, "adapter_implementation_version_invalid", "", "Adapter implementation version is not valid SemVer.");
	}
	if (adapter.productionWriteEnabledByDefault) {
		AddIssue(report, "adapter_production_write_default_forbidden", "", "Production write must never be enabled by default.");
	}
	std::unordered_set<std::string> capabilityIds;
	for (const auto& capability : adapter.capabilities) {
		AiNativeSemanticVersion version;
		if (capability.capabilityId.empty() ||
			!capabilityIds.insert(capability.capabilityId).second) {
			AddIssue(report, "adapter_capability_identity_invalid", capability.capabilityId, "Capability ids must be non-empty and unique.");
		}
		if (!AiNativeParseSemanticVersion(capability.version, version)) {
			AddIssue(report, "adapter_capability_version_invalid", capability.capabilityId, "Capability version is not valid SemVer.");
		}
		if (capability.productionWritePossible &&
			capability.maximumAccess != AiNativeAdapterAccessClass::ProductionMutation) {
			AddIssue(report, "adapter_capability_write_access_mismatch", capability.capabilityId, "Production-write capability must declare ProductionMutation access.");
		}
	}
	for (const auto& required : requirements.capabilities) {
		const AiNativeAdapterCapability* capability = FindCapability(adapter, required.capabilityId);
		if (!capability) {
			if (required.required) {
				AddIssue(report, "adapter_required_capability_missing", required.capabilityId, "Required capability is not implemented.");
			}
			continue;
		}
		AiNativeSemanticVersion availableVersion;
		AiNativeSemanticVersion minimumVersion;
		if (!AiNativeParseSemanticVersion(capability->version, availableVersion) ||
			!AiNativeParseSemanticVersion(required.minimumVersion, minimumVersion) ||
			availableVersion.major != minimumVersion.major ||
			AiNativeCompareSemanticVersions(availableVersion, minimumVersion) < 0) {
			AddIssue(report, "adapter_capability_version_unsupported", required.capabilityId, "Capability does not satisfy the required compatible version.");
			continue;
		}
		report.negotiatedCapabilities.push_back(required.capabilityId + "@" + capability->version);
	}
	report.compatible = report.issues.empty();
	return report;
}

bool AiNativeValidateAdapterCall(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& requirements,
	const AiNativeAdapterCall& call,
	std::string& outErrorCode,
	std::string& outErrorMessage) {
	outErrorCode.clear();
	outErrorMessage.clear();
	if (call.requestId.empty() || call.capabilityId.empty() || call.method.empty()) {
		outErrorCode = "adapter_call_envelope_invalid";
		outErrorMessage = "requestId, capabilityId and method are required.";
		return false;
	}
	AiNativeSemanticVersion requestedContractVersion;
	AiNativeSemanticVersion adapterContractVersion;
	if (!AiNativeParseSemanticVersion(call.contractVersion, requestedContractVersion) ||
		!AiNativeParseSemanticVersion(adapter.contractVersion, adapterContractVersion) ||
		requestedContractVersion.major != adapterContractVersion.major ||
		AiNativeCompareSemanticVersions(adapterContractVersion, requestedContractVersion) < 0) {
		outErrorCode = "adapter_call_contract_version_unsupported";
		outErrorMessage = "The call contractVersion is not compatible with the project adapter contractVersion.";
		return false;
	}
	const AiNativeAdapterCapability* capability = FindCapability(adapter, call.capabilityId);
	if (!capability) {
		outErrorCode = "adapter_capability_unavailable";
		outErrorMessage = "The requested capability is not advertised by this project adapter.";
		return false;
	}
	AiNativeSemanticVersion requestedVersion;
	AiNativeSemanticVersion availableVersion;
	if (!AiNativeParseSemanticVersion(call.capabilityVersion, requestedVersion) ||
		!AiNativeParseSemanticVersion(capability->version, availableVersion) ||
		requestedVersion.major != availableVersion.major ||
		AiNativeCompareSemanticVersions(availableVersion, requestedVersion) < 0) {
		outErrorCode = "adapter_capability_version_unsupported";
		outErrorMessage = "The requested capability version is not compatible with the advertised version.";
		return false;
	}
	if (AccessRank(call.requestedAccess) > AccessRank(capability->maximumAccess)) {
		outErrorCode = "adapter_access_exceeds_capability";
		outErrorMessage = "The requested access exceeds the capability boundary.";
		return false;
	}
	if (call.requestedAccess == AiNativeAdapterAccessClass::ProductionMutation &&
		!requirements.allowProductionWrite) {
		outErrorCode = "adapter_production_write_forbidden";
		outErrorMessage = "The consumer does not authorize production writes.";
		return false;
	}
	if (capability->sessionRequired && call.sessionId.empty()) {
		outErrorCode = "adapter_session_required";
		outErrorMessage = "The requested capability requires an explicit session.";
		return false;
	}
	return true;
}

const char* AiNativeAdapterAccessClassName(const AiNativeAdapterAccessClass accessClass) {
	switch (accessClass) {
	case AiNativeAdapterAccessClass::ReadOnly: return "ReadOnly";
	case AiNativeAdapterAccessClass::CaptureOnly: return "CaptureOnly";
	case AiNativeAdapterAccessClass::SessionDraft: return "SessionDraft";
	case AiNativeAdapterAccessClass::ProductionMutation: return "ProductionMutation";
	}
	return "Unknown";
}

const char* AiNativeAdapterCallStatusName(const AiNativeAdapterCallStatus status) {
	switch (status) {
	case AiNativeAdapterCallStatus::Accepted: return "Accepted";
	case AiNativeAdapterCallStatus::Running: return "Running";
	case AiNativeAdapterCallStatus::Completed: return "Completed";
	case AiNativeAdapterCallStatus::Rejected: return "Rejected";
	case AiNativeAdapterCallStatus::Failed: return "Failed";
	case AiNativeAdapterCallStatus::Cancelled: return "Cancelled";
	}
	return "Unknown";
}
