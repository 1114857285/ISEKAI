#pragma once
#include "AiNativeDiffuseBounce.h"

// Shared native-input selection. Adapters supply actual current transforms and
// untextured linear material values; neither prompts nor caller GI coefficients.
namespace AiNativeRoomBounceBinding {
inline bool Select(const AiNativeFixtureLighting::Box& room,
    const AiNativeFixtureLighting::Box& b, bool solid, bool axisAligned, bool materialValid) {
    if (!axisAligned || !materialValid) return false;
    if (b.maximum.x < room.minimum.x-.002f || b.minimum.x > room.maximum.x+.002f ||
        b.maximum.y < room.minimum.y-.002f || b.minimum.y > room.maximum.y+.002f ||
        b.maximum.z < room.minimum.z-.002f || b.minimum.z > room.maximum.z+.002f) return false;
    // Non-solid visual trim is excluded. A ceiling slab is still a reflector,
    // even when it deliberately has no character collider.
    return solid || (std::fabs(b.minimum.y-room.maximum.y) <= .002f &&
        b.maximum.x-b.minimum.x > .01f && b.maximum.z-b.minimum.z > .01f);
}
inline bool Select(const AiNativeFixtureLighting::Volume& volume,
    const AiNativeFixtureLighting::Box& b, bool solid, bool axisAligned, bool materialValid) {
    if(!AiNativeFixtureLighting::ValidateReceiverRegion(volume))return false;
    if(!volume.receiverCount)return Select(volume.room,b,solid,axisAligned,materialValid);
    for(unsigned i=0;i<volume.receiverCount;++i)
        if(Select(volume.receivers[i],b,solid,axisAligned,materialValid))return true;
    return false;
}
inline AiNativeDiffuseBounce::Surface Surface(const AiNativeFixtureLighting::Box& bounds,
    DirectX::XMFLOAT3 baseColorLinear, float metallic) {
    const float diffuse=(std::max)(0.f,(std::min)(1.f,1.f-metallic))*.96f;
    return {bounds,{baseColorLinear.x*diffuse,baseColorLinear.y*diffuse,baseColorLinear.z*diffuse}};
}
inline bool Store(AiNativeFixtureLighting::Volume& volume, DirectX::XMFLOAT3 position,
    DirectX::XMFLOAT3 color, float intensity, float radius,
    const std::vector<AiNativeDiffuseBounce::Surface>& surfaces) {
    const auto grid=AiNativeDiffuseBounce::Bake(volume,position,color,intensity,radius,surfaces);
    if (!grid.valid || surfaces.empty()) return false;
    volume.diffuseBounce=grid.irradiance;
    volume.diffuseBounceInputFingerprint=grid.inputFingerprint;
    volume.diffuseBounceSamples=grid.counters.sampleCount;
    return true;
}
}
