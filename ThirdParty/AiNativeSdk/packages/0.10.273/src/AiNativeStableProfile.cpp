#include "AiNativeStableProfile.h"

#include <algorithm>
#include <sstream>

namespace {

	AiNativeStableCapabilityRequirement Capability(
		const char* id,
		const char* version,
		const AiNativeAdapterAccessClass access,
		std::initializer_list<const char*> methods) {
		AiNativeStableCapabilityRequirement requirement;
		requirement.capabilityId = id;
		requirement.minimumVersion = version;
		requirement.maximumAccess = access;
		for (const char* method : methods) {
			requirement.methods.push_back({ method });
		}
		return requirement;
	}

	const AiNativeAdapterCapability* FindCapability(
		const AiNativeProjectAdapterDescriptor& adapter,
		const std::string& capabilityId) {
		const auto found = std::find_if(
			adapter.capabilities.begin(), adapter.capabilities.end(),
			[&](const AiNativeAdapterCapability& value) {
				return value.capabilityId == capabilityId;
			});
		return found == adapter.capabilities.end() ? nullptr : &*found;
	}

	const AiNativeAdapterMethodBinding* FindBinding(
		const AiNativeProjectAdapterDescriptor& adapter,
		const std::string& capabilityId,
		const std::string& method) {
		const auto found = std::find_if(
			adapter.methodBindings.begin(), adapter.methodBindings.end(),
			[&](const AiNativeAdapterMethodBinding& value) {
				return value.capabilityId == capabilityId && value.method == method;
			});
		return found == adapter.methodBindings.end() ? nullptr : &*found;
	}

	void AddIssue(
		AiNativeStableProfileReport& report,
		const char* code,
		const std::string& capabilityId,
		const std::string& method,
		const char* message,
		const char* remediation) {
		report.issues.push_back({
			code, capabilityId, method, message, remediation
		});
	}

	std::string EscapeJson(const std::string& value) {
		std::string escaped;
		for (const char ch : value) {
			switch (ch) {
			case '\\': escaped += "\\\\"; break;
			case '"': escaped += "\\\""; break;
			case '\n': escaped += "\\n"; break;
			case '\r': escaped += "\\r"; break;
			case '\t': escaped += "\\t"; break;
			default:
				if (static_cast<unsigned char>(ch) >= 0x20) escaped.push_back(ch);
				break;
			}
		}
		return escaped;
	}

} // namespace

#include "AiNativeStableProfiles.generated.inc"

AiNativeStableProfileReport AiNativeEvaluateOfficialStableProfile(
	const AiNativeProjectAdapterDescriptor& adapter) {
	AiNativeStableProfileReport report;
	report.profileId = adapter.selectedProfileId;
	report.profileVersion = adapter.selectedProfileVersion;
	AiNativeStableProfileDefinition profile;
	if (!AiNativeResolveOfficialStableProfile(
		adapter.selectedProfileId, adapter.selectedProfileVersion, profile)) {
		AddIssue(report, "stable_profile_unknown", "", "",
			"The adapter did not select a publisher-owned Stable Profile.",
			"Select an official profile id and exact version shipped by the SDK package.");
		return report;
	}

	for (const auto& required : profile.capabilities) {
		const AiNativeAdapterCapability* available =
			FindCapability(adapter, required.capabilityId);
		if (!available) {
			AddIssue(report, "stable_profile_capability_missing", required.capabilityId, "",
				"A capability required by the selected Stable Profile is not advertised.",
				"Bind and advertise the capability, or select a smaller official profile without claiming the larger product surface.");
			continue;
		}
		AiNativeSemanticVersion availableVersion;
		AiNativeSemanticVersion minimumVersion;
		if (!AiNativeParseSemanticVersion(available->version, availableVersion) ||
			!AiNativeParseSemanticVersion(required.minimumVersion, minimumVersion) ||
			availableVersion.major != minimumVersion.major ||
			AiNativeCompareSemanticVersions(availableVersion, minimumVersion) < 0) {
			AddIssue(report, "stable_profile_capability_version_unsupported", required.capabilityId, "",
				"An advertised capability does not satisfy the official minimum version.",
				"Upgrade the project binding to the minimum compatible capability version.");
			continue;
		}
		report.verifiedCapabilities.push_back(
			required.capabilityId + "@" + available->version);
		for (const auto& requiredMethod : required.methods) {
			const AiNativeAdapterMethodBinding* binding = FindBinding(
				adapter, required.capabilityId, requiredMethod.method);
			if (!binding || !binding->bound) {
				AddIssue(report, "stable_profile_method_binding_missing",
					required.capabilityId, requiredMethod.method,
					"A required method has no verified project Runtime binding.",
					"Implement the generated project adapter hook and report it as bound only after the real handler is installed.");
				continue;
			}
			if (!binding->ready) {
				AddIssue(report, "stable_profile_method_binding_not_ready",
					required.capabilityId, requiredMethod.method,
					"A required project Runtime binding exists but is not ready.",
					"Complete project startup binding before accepting AI Native work.");
				continue;
			}
			report.verifiedBindings.push_back(
				required.capabilityId + "/" + requiredMethod.method);
		}
	}
	for (const auto& requiredSemantic : profile.requiredRuntimeSemantics) {
		const auto found = std::find(
			adapter.runtimeSemantics.begin(), adapter.runtimeSemantics.end(), requiredSemantic);
		if (found == adapter.runtimeSemantics.end()) {
			AddIssue(report, "stable_profile_runtime_semantic_missing", "", "",
				"The adapter does not advertise a runtime semantic required by the selected Stable Profile.",
				"Bind the publisher-owned runtime role and advertise it only after the real project can prove it with live evidence.");
		} else {
			report.verifiedRuntimeSemantics.push_back(requiredSemantic);
		}
	}
	if (adapter.productionWriteEnabledByDefault) {
		AddIssue(report, "stable_profile_production_write_default_forbidden", "", "",
			"Production writes are enabled by default.",
			"Disable production writes and require an explicit, separately audited authorization path.");
	}
	report.conformant = report.issues.empty();
	return report;
}

bool AiNativeValidateAdapterCallAgainstOfficialProfile(
	const AiNativeProjectAdapterDescriptor& adapter,
	const AiNativeAdapterConsumerRequirements& consumerSafety,
	const AiNativeAdapterCall& call,
	std::string& outErrorCode,
	std::string& outErrorMessage) {
	const AiNativeStableProfileReport conformance =
		AiNativeEvaluateOfficialStableProfile(adapter);
	if (!conformance.conformant) {
		outErrorCode = "stable_profile_conformance_required";
		outErrorMessage = conformance.issues.empty()
			? "The selected Stable Profile is not conformant."
			: conformance.issues.front().code + ": " +
				conformance.issues.front().message + " Remediation: " +
				conformance.issues.front().remediation;
		return false;
	}
	AiNativeAdapterConsumerRequirements officialRequirements = consumerSafety;
	officialRequirements.capabilities.clear();
	AiNativeStableProfileDefinition profile;
	if (!AiNativeResolveOfficialStableProfile(
		adapter.selectedProfileId, adapter.selectedProfileVersion, profile)) {
		outErrorCode = "stable_profile_unknown";
		outErrorMessage = "The selected Stable Profile is not published by this SDK.";
		return false;
	}
	for (const auto& capability : profile.capabilities) {
		officialRequirements.capabilities.push_back({
			capability.capabilityId, capability.minimumVersion, true
		});
	}
	return AiNativeValidateAdapterCall(
		adapter, officialRequirements, call, outErrorCode, outErrorMessage);
}

std::string AiNativeSerializeStableProfileReportJson(
	const AiNativeStableProfileReport& report) {
	std::ostringstream out;
	out << "{\"schema\":\"ai.native.stable_profile_report.v1\""
		<< ",\"status\":\"" << (report.conformant ? "conformant" : "nonconformant") << "\""
		<< ",\"profileId\":\"" << EscapeJson(report.profileId) << "\""
		<< ",\"profileVersion\":\"" << EscapeJson(report.profileVersion) << "\""
		<< ",\"verifiedCapabilities\":[";
	for (std::size_t i = 0; i < report.verifiedCapabilities.size(); ++i) {
		if (i) out << ',';
		out << '"' << EscapeJson(report.verifiedCapabilities[i]) << '"';
	}
	out << "],\"verifiedBindings\":[";
	for (std::size_t i = 0; i < report.verifiedBindings.size(); ++i) {
		if (i) out << ',';
		out << '"' << EscapeJson(report.verifiedBindings[i]) << '"';
	}
	out << "],\"verifiedRuntimeSemantics\":[";
	for (std::size_t i = 0; i < report.verifiedRuntimeSemantics.size(); ++i) {
		if (i) out << ',';
		out << '\"' << EscapeJson(report.verifiedRuntimeSemantics[i]) << '\"';
	}
	out << "],\"issues\":[";
	for (std::size_t i = 0; i < report.issues.size(); ++i) {
		if (i) out << ',';
		const auto& issue = report.issues[i];
		out << "{\"code\":\"" << EscapeJson(issue.code)
			<< "\",\"capabilityId\":\"" << EscapeJson(issue.capabilityId)
			<< "\",\"method\":\"" << EscapeJson(issue.method)
			<< "\",\"message\":\"" << EscapeJson(issue.message)
			<< "\",\"remediation\":\"" << EscapeJson(issue.remediation) << "\"}";
	}
	out << "]}";
	return out.str();
}
