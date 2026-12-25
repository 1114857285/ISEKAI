// Thin loader for the publisher-owned snapshot. No layout generation,
// fallback assets, authored game actors, or permanent scene writes.
static AiNativeDecoratedDraft::Result gAiNativeDecoratedDraft;
static std::map<std::string,EcsEntity> gAiNativeDecoratedEntities;
static std::string gAiNativeDecoratedSha256;
static bool gAiNativeDecoratedReady=false;

static void ResetAiNativeDecoratedDraft() {
    gAiNativeDecoratedDraft={};gAiNativeDecoratedEntities.clear();gAiNativeDecoratedSha256.clear();
    gAiNativeDecoratedReady=false;gAiNativeTestWorldMeshes.clear();
}

static bool RestoreAiNativeDecoratedDraft(ID3D12GraphicsCommandList* cmd,std::string& error) {
    ResetAiNativeDecoratedDraft();
    const auto path=GetEnvironmentPath(L"DX12_AI_NATIVE_DECORATED_DRAFT");
    const auto expected=WideToUtf8String(GetEnvironmentPath(L"DX12_AI_NATIVE_DECORATED_SHA256"));
    if(path.empty() && expected.empty())return true; // Explicit legacy cube lane.
    if(path.empty() || expected.empty() || !AiRuntimeComputeEvidenceFileSha256(WideToUtf8String(path),gAiNativeDecoratedSha256)){
        error="decorated_file_identity_required";return false;
    }
    std::transform(gAiNativeDecoratedSha256.begin(),gAiNativeDecoratedSha256.end(),gAiNativeDecoratedSha256.begin(),[](unsigned char c){return char(std::tolower(c));});
    if(expected!=gAiNativeDecoratedSha256){error="decorated_file_hash_mismatch";return false;}
    std::ifstream input(path,std::ios::binary);
    const std::string json((std::istreambuf_iterator<char>(input)),std::istreambuf_iterator<char>());
    gAiNativeDecoratedDraft=AiNativeDecoratedDraft::Parse(json);
    if(!gAiNativeDecoratedDraft.valid){error=gAiNativeDecoratedDraft.errorCode;return false;}
    std::map<std::string,EcsEntity> names;
    for(const auto e:CollectAiBridgeTemporaryEditorObjects())if(const auto* n=gGameWorld.GetName(e)){
        if(n->name.rfind("Editor.AiNative.",0)==0 && !names.emplace(n->name.substr(16),e).second){error="decorated_duplicate_entity";return false;}
    }
    if(names.size()!=gAiNativeDecoratedDraft.parts.size()){error="decorated_entity_count_mismatch";return false;}
    for(const auto& p:gAiNativeDecoratedDraft.parts){
        const auto& g=p.geometry;const auto it=names.find(g.partId);
        if(it==names.end()){error="decorated_missing_entity:"+g.partId;return false;}
        const auto e=it->second;const auto* t=gGameWorld.GetTransform(e);const auto* c=gGameWorld.GetCollider(e);
        if(!t || !IsekaiAiNativeFloat3NearlyEqual(t->position,g.position) || !IsekaiAiNativeFloat3NearlyEqual(t->scale,g.size) ||
            !IsekaiAiNativeFloat3NearlyEqual(t->rotationEulerRadians,g.rotationEulerRadians) ||
            bool(c&&c->enabled)!=g.colliderRequested || (g.colliderRequested && c->role!=(g.traversalRole=="support"?PhysicsColliderRole::Ground:PhysicsColliderRole::Wall))){
            error="decorated_proxy_mismatch:"+g.partId;return false;
        }
        if(g.primitiveKind=="static_mesh"){
            const auto previous=gAiNativeConstructionCommandList;gAiNativeConstructionCommandList=cmd;
            const bool loaded=PrepareAiNativeMesh(g,error);gAiNativeConstructionCommandList=previous;
            if(!loaded)return false;
        }else if(!gGameWorld.GetPrimitiveRenderable(e)){error="decorated_material_target_missing";return false;}
    }
    if(!gAiNativeDecoratedDraft.lights.empty() && (!GetDebugRuntimeSettings().pointLights || GetDebugRuntimeSettings().pointLightIntensityScale!=1)){
        error="decorated_lighting_disabled";return false;
    }
    const auto requestedShadows=std::count_if(gAiNativeDecoratedDraft.lights.begin(),gAiNativeDecoratedDraft.lights.end(),[](const auto& l){return l.castShadows;});
    if(requestedShadows && (!GetEnvironmentFlag(L"DX12_AI_NATIVE_FIXTURE_LIGHTING",false) || !DebugSetting_Shadows())){error="decorated_mesh_shadows_disabled";return false;}
    // Validate every object before applying presentation.
    for(const auto& p:gAiNativeDecoratedDraft.parts){
        const auto& g=p.geometry;const auto e=names.at(g.partId);gAiNativeDecoratedEntities.emplace(g.partId,e);
        if(g.primitiveKind=="static_mesh")gAiNativeTestWorldMeshes.emplace_back(e,g);
        else{
            auto* m=gGameWorld.GetPrimitiveRenderable(e);m->color={p.baseColorLinear.x,p.baseColorLinear.y,p.baseColorLinear.z,1};
            m->roughness=p.roughness;m->metallic=p.metallic;m->alpha=1;
            m->lightingModel=static_cast<decltype(m->lightingModel)>(p.lightingModel);
            m->shaderVariant=static_cast<decltype(m->shaderVariant)>(p.shaderVariant);
        }
    }
    for(const auto& l:gAiNativeDecoratedDraft.lights){
        EditorLevelObjectDoc object;object.name="Editor.PointLight.AiNative."+l.id;
        object.actorType=DebugEditorActorType::PointLight;object.kind=PrimitiveMeshKind::Sphere;
        object.position=l.position;object.scale={.08f,.08f,.08f};object.hasCollider=false;
        object.lightColor=l.colorLinear;object.lightRadius=l.radiusMeters;object.lightIntensity=l.intensityRelative;
object.lightEnabled=true;object.lightCastShadows=l.castShadows;
        object.fixtureVolume=l.fixtureVolume;
        const auto e=SpawnEditorLevelObject(object);
        if(!e.IsValid()){error="decorated_light_spawn_failed";return false;}
        gAiNativeDecoratedEntities.emplace(l.id,e);
    }
    gAiNativeDecoratedReady=true;return true;
}

static void AppendAiNativeDecoratedDraftReadback(std::ostringstream& out) {
    out.precision(9); // Geometry and receiver regions must round-trip without widening holes.
    out<<",\"decoratedDraft\":{\"ready\":"<<AiBridgeBool(gAiNativeDecoratedReady)<<",\"sha256\":\""<<gAiNativeDecoratedSha256<<"\",\"parts\":[";
    auto base=[&](const std::string& id){
        const auto found=gAiNativeDecoratedEntities.find(id);const auto e=found==gAiNativeDecoratedEntities.end()?EcsEntity{}:found->second;
        const auto* t=e.IsValid()?gGameWorld.GetTransform(e):nullptr;const auto* c=e.IsValid()?gGameWorld.GetCollider(e):nullptr;
        out<<"{\"partId\":\""<<AiBridgeEscapeJson(id)<<"\",\"entityId\":"<<e.id<<",\"alive\":"<<AiBridgeBool(t!=nullptr)<<",\"hasCollider\":"<<AiBridgeBool(c&&c->enabled);
        if(t)out<<",\"position\":["<<t->position.x<<','<<t->position.y<<','<<t->position.z<<"],\"size\":["<<t->scale.x<<','<<t->scale.y<<','<<t->scale.z
            <<"],\"rotationEulerRadians\":["<<t->rotationEulerRadians.x<<','<<t->rotationEulerRadians.y<<','<<t->rotationEulerRadians.z<<']';
        out<<",\"traversalRole\":\""<<(c&&c->enabled?(c->role==PhysicsColliderRole::Ground?"support":"obstacle"):"none")<<'"';
        if(t)AppendAiNativeAppearanceReadback(out,e);
        return e;
    };
    bool first=true;for(const auto& p:gAiNativeDecoratedDraft.parts){if(!first)out<<',';first=false;const auto e=base(p.geometry.partId);AppendAiNativeMeshEvidence(out,p.geometry,e.IsValid()&&gGameWorld.GetTransform(e));out<<'}';}
    out<<"],\"lights\":[";first=true;for(const auto& l:gAiNativeDecoratedDraft.lights){if(!first)out<<',';first=false;base(l.id);out<<'}';}out<<"]}";
}

static void SuppressAiNativeDecoratedLightMarkers() {
    auto& submissions=gRenderScene.GetMutableFrameSubmissions();
    for(const auto& l:gAiNativeDecoratedDraft.lights){const auto it=gAiNativeDecoratedEntities.find(l.id);if(it==gAiNativeDecoratedEntities.end())continue;
        submissions.erase(std::remove_if(submissions.begin(),submissions.end(),[&](const RenderSubmission& s){return s.ownerEntityId==it->second.id;}),submissions.end());}
}
