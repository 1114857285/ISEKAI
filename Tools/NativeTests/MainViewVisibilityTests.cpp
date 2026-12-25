#include "../../ViewFrustumCulling.h"

#include <cstdio>
#include <limits>
#include <random>

int main() {
	using namespace DirectX;
	const auto view = XMMatrixLookAtLH(XMVectorSet(11,3,-5,1), XMVectorSet(0,1,0,1), XMVectorSet(0,1,0,0));
	const auto projection = XMMatrixPerspectiveFovLH(.9f, 16.f/9.f, .1f, 400.f);
	const auto f = MainViewVisibility::Build(view, projection);
	const auto simple = MainViewVisibility::Build(XMMatrixIdentity(), projection);
	auto boxAt = [](float x, float y, float z, XMFLOAT3 extent) {
		MainViewDrawBounds box;
		XMFLOAT4X4 world;
		XMStoreFloat4x4(&world, XMMatrixTranslation(x,y,z));
		box.Include({},extent,world);
		return box;
	};
	if (!f.valid || !simple.valid || simple.Rejects(boxAt(0,0,2,{.5f,.5f,.5f})) ||
		!simple.Rejects(boxAt(8,0,2,{.5f,.5f,.5f})) || !simple.Rejects(boxAt(0,0,-4,{.5f,.5f,.5f})) ||
		simple.Rejects(boxAt(1.9f,0,2,{.8f,.2f,.3f})) || simple.Rejects(boxAt(0,0,.05f,{1.f,1.f,.25f})) ||
		simple.Rejects(boxAt(std::numeric_limits<float>::infinity(),0,2,{1.f,1.f,1.f})) ||
		MainViewVisibility{}.Rejects(boxAt(8,0,2,{.5f,.5f,.5f}))) return 1;
	std::mt19937 engine(4483);
	std::uniform_real_distribution<float> pos(-55,55), extent(.01f,6.f), angle(-3.f,3.f);
	unsigned rejected = 0;
	for (int i = 0; i < 20000; ++i) {
		const XMFLOAT3 e{extent(engine),extent(engine),extent(engine)};
		const auto matrix = XMMatrixScaling(extent(engine), -extent(engine), extent(engine)) *
			XMMatrixRotationRollPitchYaw(angle(engine),angle(engine),angle(engine)) *
			XMMatrixTranslation(pos(engine),pos(engine),pos(engine));
		XMFLOAT4X4 world;
		XMStoreFloat4x4(&world, matrix);
		MainViewDrawBounds box;
		if (!box.Include({.2f,-.3f,.6f},e,world)) return 2;
		if (!f.Rejects(box)) continue;
		++rejected;
		unsigned common = 15u;
		for (unsigned c = 0; c < 8; ++c) {
			XMFLOAT4 clip;
			XMStoreFloat4(&clip, XMVector4Transform(XMVectorSet(.2f + ((c&1u)?e.x:-e.x),
				-.3f + ((c&2u)?e.y:-e.y), .6f + ((c&4u)?e.z:-e.z), 1), matrix * view * projection));
			// Rejecting the transformed bounds must prove one homogeneous side
			// excludes all eight original oriented corners, not merely its center.
			const auto w = clip.w * 1.02f;
			common &= (w+clip.x<0.f ? 1u : 0u) | (w-clip.x<0.f ? 2u : 0u) |
				(w+clip.y<0.f ? 4u : 0u) | (w-clip.y<0.f ? 8u : 0u);
		}
		if (!common) return 3;
	}
	if (rejected < 10000u || rejected > 19500u) return 4;
	std::printf("Main visibility: 8 directed examples, 20000 rotated/signed-scale bounds, %u proved outside.\n", rejected);
}
