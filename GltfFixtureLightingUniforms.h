#pragma once

#include <algorithm>
#include <cstddef>

namespace GltfFixtureLightingUniforms {
// Mirrors the existing b3 MaterialCB/Reserved offsets used by all glTF
// pixel variants. The writer targets the material's CPU shadow copy.
template<class Context,class Write>
void Apply(const Context& ctx,Write&& write) {
	constexpr int kPointLightVecBase=93,kReservedBase=29;
	constexpr unsigned kBlockersPerLight=24,kLights=Context::kMaxPointLights;
	static_assert(kLights==16);
	write(kReservedBase+97,ctx.fixtureRoomMin,kLights);
	write(kReservedBase+113,ctx.fixtureRoomMax,kLights);
	// Unlike counted blockers, receiver and bounce arrays must be rewritten in
	// full, including zero values after leaving a lit room or undoing a light.
	write(kReservedBase+1763,ctx.fixtureReceiverMin,kLights*16);
	write(kReservedBase+2019,ctx.fixtureReceiverMax,kLights*16);
	for (unsigned light=0;light<kLights;++light) {
		const float count=ctx.fixtureRoomMax[light].w;
		if (!(count>0.f)) continue;
		const auto bounded=static_cast<unsigned>((std::min)(count,static_cast<float>(kBlockersPerLight)));
		const unsigned first=light*kBlockersPerLight;
		write(kReservedBase+160+static_cast<int>(first),ctx.fixtureBlockerMin+first,bounded);
		write(kReservedBase+544+static_cast<int>(first),ctx.fixtureBlockerMax+first,bounded);
	}
	write(1024,ctx.fixtureBounce,kLights*48);
	write(kPointLightVecBase,ctx.pointLightPositionRadius,kLights);
	write(kPointLightVecBase+kLights,ctx.pointLightColorIntensity,kLights);
	write(kPointLightVecBase+kLights*2,&ctx.pointLightParams,1);
}
}
