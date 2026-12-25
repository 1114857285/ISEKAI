#include "DeferredMaterialBuffers.h"
#include "PointLightClusterRenderer.h"
#include "RenderShadowCasterClip.h"

#include <cmath>
#include <cstdio>
#include <limits>

int main() {
	using namespace DirectX;
	using AiNativeSurfaceObservation::Bounds;
	using RenderShadowCasterClip::OverlapsCascadeXY;
	static_assert(DeferredMaterialBuffers::Formats.size() == 4);
	static_assert(GltfDeferredMaterialBuffers::Formats.size() == 5);
	static_assert(GltfDeferredMaterialBuffers::CoverageTarget == 3);
	static_assert(GltfDeferredMaterialBuffers::Formats[3] == DXGI_FORMAT_R32G32B32A32_FLOAT);
	static_assert(POINT_LIGHT_TILE_SIZE == 16 && POINT_LIGHT_DEPTH_SLICES == 10 && POINT_LIGHT_CLUSTER_MAX == 16);

	const auto store = [](const XMMATRIX& matrix) {
		XMFLOAT4X4 out{};
		XMStoreFloat4x4(&out, matrix);
		return out;
	};
	const Bounds unit{{-.5f, -.5f, -.5f}, {.5f, .5f, .5f}};
	const auto identity = store(XMMatrixIdentity());
	const auto oblique = store(XMMatrixRotationY(XM_PIDIV4));
	unsigned count = 0, failed = 0;
	const auto check = [&](bool value, const char* name) {
		++count;
		if (!value) { ++failed; std::printf("FAIL %s\n", name); }
	};
	// The old radius projected on separate cardinal axes is too small in this case.
	const float center = 1.70f;
	const float oldProjectedRadius = std::sqrt(.75f) * std::cos(XM_PIDIV4);
	check(center - oldProjectedRadius > 1.08f, "old cardinal-only projection rejects the slanted box");
	check(OverlapsCascadeXY(unit, store(XMMatrixTranslation(center * std::sqrt(2.f),0,0)), oblique),
		"rotated corner overlaps the cascade");
	check(!OverlapsCascadeXY(unit, store(XMMatrixTranslation(1.60f,0,0)), identity),
		"genuinely outside the light rectangle");
	check(OverlapsCascadeXY(unit, store(XMMatrixTranslation(0,0,-100)), identity),
		"off-camera geometry can cast into a cascade along the light ray");
	check(OverlapsCascadeXY(unit, store(XMMatrixScaling(-2,.25f,1) * XMMatrixTranslation(1.95f,0,0)), identity),
		"mirror plus nonuniform scale retains edge caster");
	auto nonFinite = identity;
	nonFinite._41 = std::numeric_limits<float>::infinity();
	check(OverlapsCascadeXY(unit, nonFinite, identity), "unknown transform conservatively draws");
	check(OverlapsCascadeXY(unit, identity, store(XMMatrixPerspectiveFovLH(1,1,.1f,100))),
		"non-orthographic projection conservatively draws");
	check(OverlapsCascadeXY(Bounds{{1,1,1},{-1,-1,-1}}, identity, identity),
		"invalid local bounds conservatively draw");
	std::printf("Render migration static math: %u/%u passed (no scene/GPU execution)\n", count-failed, count);
	return failed ? 1 : 0;
}
