#ifndef ISEKAI_LEGION_DEVICE_COMBAT_SHOVE
#define ISEKAI_LEGION_DEVICE_COMBAT_SHOVE
#include "legion_resident_body_math.hlsli"

// Same admitted hard-body roster as the movement pass. A formation-only
// proxy has no native walking capsule and cannot authorize a shield push.
StructuredBuffer<uint> shoveBodies : register(t0);

bool StandingFoot(float3 root,uint actor,uint driver,out float groundY) {
    [branch] if (SiegeWorld(worldCount)) return SiegeStanding(root,actor,driver,groundY);
    float3 origin=root+float3(0,.12f,0);
    float nearest=MotionFloatMax,normalY=0.f;
    uint owner=0u;
    groundY=root.y;
    [loop] for (uint k=0u;k<worldCount;++k) {
        MotionBody body=motionBodies[k];
        if (!body.ownerHi && (body.ownerLo==actor || body.ownerLo==driver)) continue;
        float t;
        float3 n;
        if (body.role==0u) {
            if (!MotionRayBox(origin,float3(0,-1,0),body.center,body.half,.26f,t,n) || t>=nearest) continue;
            normalY=n.y; groundY=origin.y-t;
        } else if (body.role==2u) {
            if (!MotionFlatTerrainRay(body,origin,.26f,t) || t>=nearest) continue;
            normalY=1.f; groundY=body.center.y;
        } else continue;
        owner=body.ownerLo|body.ownerHi; nearest=t;
    }
    float rise=groundY-root.y;
    return owner!=0u && normalY>=.65f && rise<=.075f && rise>=-.090f;
}

// EcsWorld::TryDisplaceShieldShoveTarget / IsekaiCastleDeckContact.
// A body starting inside another capsule may move only to separate.
bool ShovePathClear(LegionHardBody pushed,uint attacker,uint target) {
    LegionHardBody start=pushed;
    start.end=start.start;
    [loop] for (uint k=0u;k<hardCount;++k) {
        uint j=shoveBodies[k];
        if (j==target || j==attacker || units[j].hp<=0.f || units[j].airRemaining>0.f) continue;
        LegionHardBody peer;
        peer.start=units[j].root; peer.end=peer.start;
        peer.radius=units[j].radius; peer.height=units[j].height; peer.id=units[j].id;
        if (!LegionBodyValid(peer) || !LegionBodySweptZMayTouch(pushed,peer)) continue;
        const float before=LegionBodyDepth(start,peer), after=LegionBodyDepth(pushed,peer);
        if (before>.001f) {
            if (after>.001f && after>=before-.001f) return false;
        } else if (after>.001f || LegionBodyDetect(pushed,peer).correction>.001f) return false;
    }
    return true;
}

bool PlanShieldPush(uint i,uint j,float2 dir,out float3 destination) {
    LegionUnit b=units[j];
    destination=b.root;
    const float meters=.23f;
    if ((b.stateFlags&2u) || b.airRemaining>0.f || b.radius<meters ||
        dot(dir,b.root.xz-units[i].root.xz)<=0.f) return false;
    // GroundMotion::CrowdWorldClearance: an upright body and the walking
    // motor can have different spines; the wall sweep must enclose both.
    float walk=b.halfExtent.x;
    float radius=max(b.radius,walk+length(b.hurtOffset.xz));
    float low=min(b.radius,b.centerOffset-b.halfExtent.y+walk);
    float high=max(b.height-b.radius,b.centerOffset+b.halfExtent.y-walk);
    float3 center=b.root+float3(0,(low+high)*.5f,0);
    float3 halfBody=float3(radius,(high-low)*.5f+radius,radius);
    float2 shift=dir*meters;
    MotionContact wall=MotionSweep(center,halfBody,shift,b.id,worldCount);
    if (wall.hit || wall.penetrating) return false;
    float y=0.f;
    [loop] for (uint s=0u;s<3u;++s)
        if (!StandingFoot(b.root+XYZ(shift)*(.5f*float(s)),b.id,units[i].id,y)) return false;
    LegionHardBody pushed;
    pushed.start=b.root; pushed.end=b.root+XYZ(shift); pushed.end.y=y;
    pushed.radius=b.radius; pushed.height=b.height; pushed.id=b.id;
    if (!LegionBodyValid(pushed) || !ShovePathClear(pushed,i,j)) return false;
    destination=pushed.end;
    return true;
}

// Executed only by the ordered melee tail, after a successful commit. Update
// the one affected hash chain before the subsequent flight pass reads it;
// an actor crossing a cell boundary must neither vanish nor be listed twice.
void RehomeAfterPush(uint j,float2 oldXZ,float2 newXZ) {
    uint link=Head(Cell(oldXZ)), dest=Head(Cell(newXZ));
    if (link==dest) return;
    [loop] for (uint k=0u;k<actorCount;++k) {
        uint here=work[link];
        if (here==NoUnit) return;
        if (here==j) {
            work[link]=NextUnit(j);
            work[26u*actorCount+j]=work[dest];
            work[dest]=j;
            return;
        }
        link=26u*actorCount+here;
    }
}
#endif
