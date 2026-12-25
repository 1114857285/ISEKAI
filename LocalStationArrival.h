#pragma once

#include <cmath>
#include <cstdint>
#include <optional>

namespace IsekaiLocalStationArrival {

enum class Mode : std::uint8_t { Standard, FinalAlignment };

// The station motor consumes a local ground waypoint, not an arbitrary
// target on another floor. Shared with elevated map planners.
inline constexpr float kMaxWaypointHeightDelta=.35f;
constexpr bool AcceptsWaypointHeight(float offsetY) {
	return offsetY>=-kMaxWaypointHeightDelta && offsetY<=kMaxWaypointHeightDelta;
}

constexpr float StopMeters(Mode mode) {
	return mode == Mode::FinalAlignment ? .07f : .14f;
}

constexpr float RemainingTravel(float horizontalMeters, Mode mode) {
	const float stop = StopMeters(mode);
	return horizontalMeters > stop ? horizontalMeters - stop : 0.0f;
}

// The map must first verify that the named deck lies here. The movement
// motor still verifies the actual surface at the accepted movement position.
// No offset is available for ordinary station orders or outward movement.
struct DeckEdgeSupport {
	std::uint64_t ownerKey = 0;
	float insetZ = 0.f;
};

inline std::optional<float> DeckEdgeProbeZ(DeckEdgeSupport deck,float radius,
	float beforeZ,float afterZ,float deltaX) {
	constexpr float edgeReserve=.02f;
	if (!deck.ownerKey || !std::isfinite(deck.insetZ) || !std::isfinite(radius) ||
		!std::isfinite(beforeZ) || !std::isfinite(afterZ) || !std::isfinite(deltaX) ||
		!(radius>edgeReserve) || radius>.55f || std::fabs(deltaX)>.02f ||
		!(afterZ>beforeZ) || !(afterZ<deck.insetZ) || deck.insetZ-beforeZ>radius-edgeReserve) return {};
	return deck.insetZ;
}

inline bool MatchesDeckEdgeFloor(DeckEdgeSupport deck,std::uint64_t owner,float heightChange,float normalY) {
	return deck.ownerKey && owner==deck.ownerKey && std::isfinite(heightChange) &&
		std::fabs(heightChange)<=.052f && std::isfinite(normalY) && normalY>=.78f;
}

} // namespace IsekaiLocalStationArrival
