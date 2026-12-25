#ifndef ISEKAI_LEGION_DEVICE_COMBAT_GUARD
#define ISEKAI_LEGION_DEVICE_COMBAT_GUARD
#include "legion_resident_projectile_guard_math.hlsli"
#include "legion_resident_projectile_body_math.hlsli"
LegionBladeSample GuardFrame(LegionUnit a) {
    if (a.stateFlags&1u) return playerPose[0].guard;
    uint pulse=uint(round(8.f*saturate(a.shieldPulse/.18f)));
    return poses[a.bladeSet+pulse];
}
float3 PlateLocal(LegionUnit a, LegionBladeSample frame, float3 v) {
    if (a.stateFlags&1u) {
        // Exact inverse columns of this step's live player guard socket.
        float3 delta=v-frame.base0;
        return float3(dot(delta,frame.tip0),dot(delta,frame.base1),dot(delta,frame.tip1));
    }
    float3 d=LocalDelta(a.facing,v-a.root)-frame.base0;
    return float3(dot(d,frame.tip0),dot(d,frame.base1),dot(d,frame.tip1))/max(frame.radius0,.001f);
}
float3 PlateAnchor(LegionUnit a) {
    if (a.stateFlags&1u) return playerPose[0].visibleGuard;
    LegionBladeSample frame=GuardFrame(a);
    float3 anchor=frame.base0+(frame.base1*.05f+frame.tip1*((a.combatFlags&Timber)?.132f:.155f))*frame.radius0;
    return a.root+Basis(a.facing,anchor);
}
bool Front(LegionUnit a, float2 incoming) {
    return LegionProjectileGuardFrontal(a.facing,incoming,length(a.facing),length(incoming));
}
#endif
