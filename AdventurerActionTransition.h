#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace isekai::adventurer {

enum class ActionBlendEdge : uint8_t { None, Enter, Recover };

struct ActionBlend {
	ActionBlendEdge edge = ActionBlendEdge::None;
	float stanceWeight = 0.0f; // 0 = exact action, 1 = exact stance
};

inline float SmoothPoseWeight(float t) {
	const float u = std::clamp(t, 0.0f, 1.0f);
	return u * u * (3.0f - 2.0f * u);
}

// Fade only on native startup/recovery edges, never inside a release or
// contact interval. No time is added to the fixed-step action.
inline ActionBlend BlendActionEdges(float time, float duration, float startup, float active) {
	if (!std::isfinite(time) || !std::isfinite(duration) || !std::isfinite(startup) ||
		!std::isfinite(active) || duration <= 0.f || startup <= 0.f || active <= 0.f ||
		startup >= duration || active > duration - startup) return {};
	const float activeEnd = startup + active;
	if (time >= startup && time <= activeEnd) return {};
	const float enter = (std::min)(.10f, .5f * startup);
	if (time < enter)
		return {ActionBlendEdge::Enter, 1.0f - SmoothPoseWeight(time / enter)};
	const float recovery = duration - activeEnd;
	const float leave = (std::min)(.12f, recovery);
	const float leaveStart = (std::max)(activeEnd, duration - leave);
	if (leave > 0.f && time > leaveStart)
		return {ActionBlendEdge::Recover, SmoothPoseWeight((time - leaveStart) / leave)};
	return {};
}

// Directly chained attacks start on the pose actually left by the previous
// attack. Consume only the new action's existing startup; the first active
// pose and everything sampled by contact stay byte-for-byte authoritative.
inline float ChainedSwordEntryWeight(float time, float duration, float startup, float active) {
	if (!std::isfinite(time) || !std::isfinite(duration) || !std::isfinite(startup) ||
		!std::isfinite(active) || time < 0.f || startup <= 0.f || active <= 0.f ||
		startup >= duration || active > duration - startup || time >= startup) return 0.f;
	return 1.f - SmoothPoseWeight(time / startup);
}

inline bool IsDirectSwordPoseHandoff(uint32_t sourceSerial, uint32_t boundTargetSerial,
	uint32_t currentSerial, bool sourceIsRaisedGuard, uint64_t sourceFrame, uint64_t currentFrame) {
	if (currentSerial == 0u || currentFrame < sourceFrame || currentFrame - sourceFrame > 1u) return false;
	if (boundTargetSerial != 0u) return boundTargetSerial == currentSerial;
	return sourceIsRaisedGuard || (sourceSerial != 0u && sourceSerial + 1u == currentSerial);
}

// Pose-only approach to a confirmed held guard. The actual raise is still the
// simulation's cancel or normal end; never borrow from the live contact range.
inline float PrepareHeldGuardWeight(float time, float duration, float contactEnd, float handoff, float validUntil,
	bool contactFinished, bool guardStillRequested, bool followupRequested) {
	if (!contactFinished || !guardStillRequested || followupRequested || !std::isfinite(time) ||
		!std::isfinite(duration) || !std::isfinite(contactEnd) || !std::isfinite(handoff) || !std::isfinite(validUntil) ||
		contactEnd < 0.f || validUntil > duration || handoff > validUntil || handoff <= contactEnd ||
		time <= contactEnd || time > validUntil)
		return 0.f;
	// The simulation can present the first tick past the cancel start before
	// it consumes that cancel. Hold the prepared endpoint inside the same
	// live window instead of reverting for exactly that intervening frame.
	const float begin = (std::max)(contactEnd,handoff - .12f);
	return SmoothPoseWeight((time - begin) / (handoff - begin));
}

} // namespace isekai::adventurer
