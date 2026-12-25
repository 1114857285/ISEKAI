#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

// Local-space loop closure; independent of the actor's motor, action clock and
// render cadence. An action explicitly sampled Once never consumes these offsets.
namespace CubeRigClipSampling {
enum class Playback { AuthoredCycle, Once };
inline float Seconds(float seconds, float duration, bool authoredLoop, Playback usage) {
	if (!std::isfinite(seconds) || !(duration > 0.0f)) return 0.0f;
	if (authoredLoop && usage == Playback::AuthoredCycle) {
		float wrapped = std::fmod(seconds, duration);
		return wrapped < 0.0f ? wrapped + duration : wrapped;
	}
	return std::clamp(seconds, 0.0f, duration);
}

// Use only on root-relative bones, never on the motion-extraction track.
struct LoopDelta {
	DirectX::XMFLOAT3 translation = {};
	DirectX::XMFLOAT4 rotation = {0, 0, 0, 1};
	bool translates = false;
	bool rotates = false;
};
inline bool Measure(const DirectX::XMFLOAT3& firstT, const DirectX::XMFLOAT4& firstQ,
	const DirectX::XMFLOAT3& lastT, const DirectX::XMFLOAT4& lastQ, LoopDelta& out) {
	using namespace DirectX;
	const XMVECTOR dt = XMVectorSubtract(XMLoadFloat3(&firstT), XMLoadFloat3(&lastT));
	// DirectXMath Multiply(a,b) composes a then b, i.e. b*a.
	XMVECTOR dq = XMQuaternionNormalize(XMQuaternionMultiply(
		XMQuaternionInverse(XMLoadFloat4(&lastQ)), XMLoadFloat4(&firstQ)));
	if (XMVectorGetW(dq) < 0.0f) dq = XMVectorNegate(dq);
	const float meters2 = XMVectorGetX(XMVector3LengthSq(dt));
	const float cosHalf = XMVectorGetW(dq);
	// A fall/stop marked "looping" is not a gait. Never distort an entire
	// skeleton to force a >60 degree / 10cm discontinuity into a cycle.
	if (!std::isfinite(meters2) || !std::isfinite(cosHalf) ||
		meters2 > 0.10f * 0.10f || cosHalf < 0.8660254f) return false;
	XMStoreFloat3(&out.translation, dt);
	XMStoreFloat4(&out.rotation, dq);
	out.translates = meters2 > 1.0e-10f;
	out.rotates = cosHalf < 0.9999995f;
	return true;
}
inline float ClosureWeight(float phase) {
	const float t = std::clamp(phase, 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}
inline void Apply(const LoopDelta& d, float weight, DirectX::XMFLOAT3& t, DirectX::XMFLOAT4& q) {
	using namespace DirectX;
	if (d.translates) {
		t.x += weight * d.translation.x; t.y += weight * d.translation.y; t.z += weight * d.translation.z;
	}
	if (d.rotates) {
		const XMVECTOR offset = XMQuaternionSlerp(XMQuaternionIdentity(), XMLoadFloat4(&d.rotation), weight);
		XMStoreFloat4(&q, XMQuaternionNormalize(XMQuaternionMultiply(XMLoadFloat4(&q), offset)));
	}
}
}
