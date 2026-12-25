#pragma once

// This policy describes the complete pose replacement performed by the V2
// sampler. It never buckets an action clock or changes a sampled pose. A
// template keeps the contract usable in the standalone numeric tests without
// linking the ECS, renderer, or gameplay world.
template <typename Request>
inline bool CubeRigPoseRequestFullyOverridesLocomotion(const Request& request, bool hasSupportOverride = false) {
	using Action = decltype(request.action);
	using ContextAction = decltype(request.contextAction);
	if (request.dead || request.reviving || request.action != Action::None || request.hitWeight > 0.01f ||
		hasSupportOverride) {
		return true;
	}
	switch (request.contextAction) {
	case ContextAction::Greeting:
	case ContextAction::Dismissing:
	case ContextAction::Salute:
	case ContextAction::CarryStop:
	case ContextAction::Victory:
		return true;
	default:
		return false;
	}
}

// Call after the existing weight/progress quantization: a small hitWeight can
// round to zero and must not erase locomotion from an otherwise idle request.
// Preserve every selector, action/override clock and carry post-process input.
template <typename Request>
inline bool NormalizeCubeRigFullOverrideCacheRequest(Request& request, bool hasSupportOverride = false) {
	if (!CubeRigPoseRequestFullyOverridesLocomotion(request, hasSupportOverride)) return false;
	request.elapsedSeconds = 0.0f;
	request.gaitPhase = 0.0f;
	request.movingWeight = 0.0f;
	request.runWeight = 0.0f;
	request.braceWeight = 0.0f;
	return true;
}
