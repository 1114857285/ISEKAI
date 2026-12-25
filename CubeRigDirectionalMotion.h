#pragma once

#include <array>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace isekai::character {

enum class TravelDirection : uint8_t { Forward, Right, Back, Left, Count };
using TravelWeights = std::array<float, 4>;

[[nodiscard]] inline constexpr TravelWeights ForwardTravel() { return { 1.0f, 0.0f, 0.0f, 0.0f }; }
[[nodiscard]] inline bool HasDirectionalTravel(const TravelWeights& value) {
	return value[1] > 0.0f || value[2] > 0.0f || value[3] > 0.0f;
}

[[nodiscard]] inline TravelWeights DirectionalWeights(float moveX, float moveZ, float facingX, float facingZ) {
	const float move = std::hypot(moveX, moveZ);
	const float facing = std::hypot(facingX, facingZ);
	if (!std::isfinite(move) || !std::isfinite(facing) || move < 1.0e-5f || facing < 1.0e-5f)
		return ForwardTravel();
	moveX /= move; moveZ /= move;
	facingX /= facing; facingZ /= facing;
	const float forward = moveX * facingX + moveZ * facingZ;
	// DirectX Y-up, right = up cross forward.
	const float right = moveX * facingZ - moveZ * facingX;
	const float frontWeight = forward * forward;
	const float rightWeight = right * right;
	const float total = frontWeight + rightWeight;
	return { forward >= 0.0f ? frontWeight / total : 0.0f,
		right >= 0.0f ? rightWeight / total : 0.0f,
		forward < 0.0f ? frontWeight / total : 0.0f,
		right < 0.0f ? rightWeight / total : 0.0f };
}

[[nodiscard]] inline TravelWeights BlendDirectionalWeights(const TravelWeights& from,
	const TravelWeights& to, float dt) {
	if (!std::isfinite(dt) || dt <= 0.0f) return from;
	const float response = 1.0f - std::exp(-24.0f * dt);
	TravelWeights result{};
	float sum = 0.0f;
	for (size_t i = 0; i < result.size(); ++i) {
		const float weight = from[i] + (to[i] - from[i]) * response;
		result[i] = std::isfinite(weight) && weight >= 0.005f ? weight : 0.0f;
		sum += result[i];
	}
	if (sum <= 0.0f) return ForwardTravel();
	for (float& weight : result) weight /= sum;
	return result;
}

} // namespace isekai::character
