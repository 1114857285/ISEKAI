#pragma once

#include <algorithm>
#include <cmath>

// Gameplay seconds and source-clip seconds are distinct clocks. Preserve the
// authored contact interval while allowing startup and recovery to be tuned.
inline float MapCombatActionTimeToClipTime(
	float clipDuration, float sourceContactBegin, float sourceContactEnd,
	float actionTime, float actionDuration, float actionStartup, float actionActive) {
	if (!std::isfinite(clipDuration) || clipDuration <= 0.0f ||
		!std::isfinite(actionDuration) || actionDuration <= 0.0f) {
		return 0.0f;
	}
	const float time = std::isfinite(actionTime)
		? (std::max)(0.0f, (std::min)(actionTime, actionDuration)) : 0.0f;
	const bool validContact = std::isfinite(sourceContactBegin) && std::isfinite(sourceContactEnd) &&
		sourceContactBegin >= 0.0f && sourceContactEnd > sourceContactBegin && sourceContactEnd <= clipDuration &&
		std::isfinite(actionStartup) && std::isfinite(actionActive) && actionStartup >= 0.0f &&
		actionActive > 0.0f && actionStartup + actionActive <= actionDuration;
	if (!validContact) {
		return time / actionDuration * clipDuration;
	}
	const float activeEnd = actionStartup + actionActive;
	if (time < actionStartup && actionStartup > 0.0f) {
		return time / actionStartup * sourceContactBegin;
	}
	if (time <= activeEnd) {
		return sourceContactBegin + (time - actionStartup) / actionActive *
			(sourceContactEnd - sourceContactBegin);
	}
	const float recovery = actionDuration - activeEnd;
	return recovery > 0.0f
		? sourceContactEnd + (time - activeEnd) / recovery * (clipDuration - sourceContactEnd)
		: clipDuration;
}
