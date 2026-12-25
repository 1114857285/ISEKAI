// Thin engine-owned instance state. Include after the Session ownership ledger
// and ResolveAiNativeOwnedEntity, before Editor snapshot capture/restore.
// Public request policy and journal semantics remain publisher-owned.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

struct IsekaiAiNativeMeshTintState {
    bool enabled = false;
    DirectX::XMFLOAT3 tintLinear = {1.f,1.f,1.f};
    std::string meshSha256;
};

static std::map<uint64_t,IsekaiAiNativeMeshTintState> gAiNativeMeshTints;

static bool AiNativeMeshTintHashValid(const std::string& hash) {
    return hash.size()==64 && std::all_of(hash.begin(),hash.end(),[](char c) {
        return (c>='0'&&c<='9') || (c>='a'&&c<='f');
    });
}

static bool AiNativeMeshTintStateValid(const IsekaiAiNativeMeshTintState& state) {
    const auto& c=state.tintLinear;
    const bool bounded=std::isfinite(c.x)&&std::isfinite(c.y)&&std::isfinite(c.z)&&
        c.x>=0&&c.x<=1&&c.y>=0&&c.y<=1&&c.z>=0&&c.z<=1;
    if(!bounded) return false;
    if(!state.enabled)
        return c.x==1&&c.y==1&&c.z==1&&(state.meshSha256.empty()||AiNativeMeshTintHashValid(state.meshSha256));
    return AiNativeMeshTintHashValid(state.meshSha256);
}

static bool AiNativeMeshTintOwnedEntity(EcsEntity entity,uint64_t token,uint64_t revision,std::string& error) {
    if(!entity.IsValid() || !gGameWorld.IsAlive(entity) || !token ||
        !gAiNativeOwnership.Matches(token,{entity.id,entity.generation},revision)) {
        error="mesh_tint_owned_binding_mismatch"; return false;
    }
    return true;
}

static bool CaptureAiNativeMeshTint(EcsEntity entity,uint64_t token,
    IsekaiAiNativeMeshTintState& state,std::string& error) {
    state={}; error.clear();
    const auto* owner=gAiNativeOwnership.Find(token);
    if(!owner || !AiNativeMeshTintOwnedEntity(entity,token,owner->revision,error)) {
        if(error.empty()) error="mesh_tint_owned_binding_mismatch";
        return false;
    }
    const auto found=gAiNativeMeshTints.find(token);
    if(found==gAiNativeMeshTints.end()) return true;
    if(!AiNativeMeshTintStateValid(found->second) || !found->second.enabled) {
        error="mesh_tint_native_state_invalid"; return false;
    }
    state=found->second; return true;
}

static bool ReadAiNativeMeshTint(EcsEntity entity,uint64_t token,const std::string& meshSha256,
    IsekaiAiNativeMeshTintState& state,std::string& error) {
    if(!AiNativeMeshTintHashValid(meshSha256)) {error="mesh_tint_mesh_identity_invalid";return false;}
    if(!CaptureAiNativeMeshTint(entity,token,state,error)) return false;
    if(state.enabled && state.meshSha256!=meshSha256) {error="mesh_tint_mesh_identity_changed";return false;}
    state.meshSha256=meshSha256;
    return true;
}

static bool SetAiNativeMeshTint(EcsEntity entity,uint64_t token,uint64_t expectedOwnershipRevision,
    const IsekaiAiNativeMeshTintState& state,std::string& error) {
    error.clear();
    if(!AiNativeMeshTintOwnedEntity(entity,token,expectedOwnershipRevision,error)) return false;
    if(!AiNativeMeshTintStateValid(state)) {error="mesh_tint_native_state_invalid";return false;}
    if(!state.enabled) {gAiNativeMeshTints.erase(token);return true;}
    const auto found=gAiNativeMeshTints.find(token);
    if(found!=gAiNativeMeshTints.end()) {
        if(!AiNativeMeshTintStateValid(found->second) || !found->second.enabled) {error="mesh_tint_native_state_invalid";return false;}
        if(found->second.meshSha256!=state.meshSha256) {error="mesh_tint_mesh_identity_changed";return false;}
        // Existing pin is immutable; the RGB assignment cannot partially fail.
        found->second.tintLinear=state.tintLinear;
        return true;
    }
    try {gAiNativeMeshTints.emplace(token,state);}
    catch(...) {error="mesh_tint_state_allocation_failed";return false;}
    return true;
}

static bool RestoreAiNativeMeshTint(EcsEntity entity,uint64_t token,
    const IsekaiAiNativeMeshTintState& state,std::string& error) {
    const auto* owner=gAiNativeOwnership.Find(token);
    if(!owner) {error="mesh_tint_owned_binding_mismatch";return false;}
    // History has already rebound the stable token to its newly created entity.
    // Never restore a captured numeric entity ID or its old ownership revision.
    return SetAiNativeMeshTint(entity,token,owner->revision,state,error);
}

static void ClearAiNativeMeshTints() {gAiNativeMeshTints.clear();}
static void EraseAiNativeMeshTint(uint64_t token) {gAiNativeMeshTints.erase(token);}
