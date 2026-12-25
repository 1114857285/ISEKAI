// Pure ownership/state/history-contract fixture, not an engine/render test.
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <iostream>
#include "AiNativeSessionIdentity.h"

namespace DirectX {struct XMFLOAT3 {float x,y,z;};}
struct EcsEntity {
    uint32_t id=0,generation=0;
    bool IsValid() const {return id!=0;}
};
struct FixtureWorld {
    std::set<std::pair<uint32_t,uint32_t>> live;
    bool IsAlive(EcsEntity e) const {return live.count({e.id,e.generation})!=0;}
} gGameWorld;
static AiNativeSessionIdentityLedger gAiNativeOwnership;
#include "../../IsekaiAiNativeMeshTint.inl"

int main() {
    unsigned checks=0;
    const auto check=[&](bool ok,const char* label) {
        ++checks;if(!ok){std::cerr<<"FAIL "<<label<<'\n';return false;}return true;
    };
#define CHECK(condition,label) if(!check(condition,label)) return 1
    const std::string hash(64,'a'),otherHash(64,'b');
    const EcsEntity a{7,1},b{8,1},unowned{9,1};
    gGameWorld.live={{7,1},{8,1},{9,1}};
    const auto ta=gAiNativeOwnership.Register("session","part-a",{a.id,a.generation});
    const auto tb=gAiNativeOwnership.Register("session","part-b",{b.id,b.generation});
    std::string error;IsekaiAiNativeMeshTintState read;
    CHECK(ReadAiNativeMeshTint(a,ta,hash,read,error)&&!read.enabled&&read.tintLinear.x==1&&read.meshSha256==hash,"default white");
    CHECK(gAiNativeMeshTints.empty(),"default read is not a write");
    IsekaiAiNativeMeshTintState candidate{true,{.3f,.5f,.7f},hash};
    CHECK(SetAiNativeMeshTint(a,ta,1,candidate,error),"assign instance A");
    CHECK(ReadAiNativeMeshTint(a,ta,hash,read,error)&&read.enabled&&read.tintLinear.x==.3f,"read actual CPU override");
    CHECK(ReadAiNativeMeshTint(b,tb,hash,read,error)&&!read.enabled&&read.tintLinear.x==1,"same asset sibling unchanged");
    CHECK(!SetAiNativeMeshTint(unowned,ta,1,candidate,error),"unowned entity denied");
    CHECK(!SetAiNativeMeshTint(a,ta,2,candidate,error),"stale revision denied");
    CHECK(!ReadAiNativeMeshTint(a,ta,otherHash,read,error)&&error=="mesh_tint_mesh_identity_changed","asset pin mismatch explicit");
    IsekaiAiNativeMeshTintState snapshot;
    CHECK(CaptureAiNativeMeshTint(a,ta,snapshot,error)&&snapshot.enabled,"history captures tinted value");
    IsekaiAiNativeMeshTintState invalid=candidate;invalid.tintLinear.y=std::numeric_limits<float>::quiet_NaN();
    CHECK(!SetAiNativeMeshTint(a,ta,1,invalid,error),"nonfinite denied");
    invalid=candidate;invalid.tintLinear.y=1.01f;
    CHECK(!SetAiNativeMeshTint(a,ta,1,invalid,error),"outside canonical range denied");
    invalid=candidate;invalid.enabled=false;
    CHECK(!SetAiNativeMeshTint(a,ta,1,invalid,error),"nonwhite disabled value denied");
    CHECK(ReadAiNativeMeshTint(a,ta,hash,read,error)&&read.tintLinear.y==.5f,"rejections preserve state");
    ClearAiNativeMeshTints();
    gGameWorld.live.erase({a.id,a.generation});const EcsEntity replacement{17,3};gGameWorld.live.insert({17,3});
    CHECK(gAiNativeOwnership.Rebind(ta,{replacement.id,replacement.generation},false),"editor rebinds stable ownership token");
    CHECK(!RestoreAiNativeMeshTint(a,ta,snapshot,error),"old entity cannot restore");
    CHECK(RestoreAiNativeMeshTint(replacement,ta,snapshot,error),"history restores onto new generation");
    CHECK(ReadAiNativeMeshTint(replacement,ta,hash,read,error)&&read.tintLinear.z==.7f,"rebound readback preserved");
    CHECK(!SetAiNativeMeshTint(replacement,ta,1,candidate,error),"old ownership revision cannot write after history rebuild");
    CHECK(ReadAiNativeMeshTint(b,tb,hash,read,error)&&!read.enabled,"sibling stays default after rebuild");
    CHECK(SetAiNativeMeshTint(replacement,ta,2,{},error),"canonical reset");
    CHECK(gAiNativeMeshTints.empty(),"reset removes override");
    CHECK(RestoreAiNativeMeshTint(replacement,ta,snapshot,error),"redo restores captured override");
    EraseAiNativeMeshTint(ta);gAiNativeOwnership.RetireSession("session");
    CHECK(!RestoreAiNativeMeshTint(replacement,ta,snapshot,error),"closed session cannot resurrect tint");
    CHECK(gAiNativeMeshTints.empty(),"cleanup has no tint residue");
    std::cout<<"PASS "<<checks<<" mesh tint state/history checks\n";
    return 0;
}
