// Engine binding only. Publisher owns schema, limits and relation derivation.
static AiNativeEditorProperty::MaterialSourceEligibility InspectAiNativeMaterialSource(EcsEntity entity) {
    AiNativeEditorProperty::MaterialSourceEligibility facts;
    if(!gGameWorld.IsAlive(entity)) return facts;
    facts.hasStaticMesh=gGameWorld.GetStaticMeshRenderable(entity)!=nullptr;
    facts.hasGltf=gGameWorld.GetGltfRenderable(entity)!=nullptr;
    facts.hasPointLight=gGameWorld.GetPointLight(entity)!=nullptr;
    facts.nativeMeshProxy=IsAiNativeRoomBounceStaticMeshProxy(entity);
    const auto* parent=gGameWorld.GetParent(entity);
    facts.parented=parent && parent->parent.IsValid();
    const auto* p=gGameWorld.GetPrimitiveRenderable(entity);
    const auto* t=gGameWorld.GetTransform(entity);
    if(!p || !t) return facts;
    facts.primitiveCube=p->kind==PrimitiveMeshKind::Cube;
    const auto& q=t->rotationQuaternion;
    const bool quaternionIdentity=!t->useRotationQuaternion || (std::isfinite(q.x) && std::isfinite(q.y) &&
        std::isfinite(q.z) && std::isfinite(q.w) && std::fabs(q.x)<.00001f && std::fabs(q.y)<.00001f &&
        std::fabs(q.z)<.00001f && std::fabs(std::fabs(q.w)-1.f)<.00001f);
    facts.axisAligned=SceneRoomBounceFinite3(t->position) && SceneRoomBounceFinite3(t->scale) &&
        t->scale.x>0 && t->scale.y>0 && t->scale.z>0 && SceneRoomBounceFinite3(t->rotationEulerRadians) &&
        quaternionIdentity && std::fabs(t->rotationEulerRadians.x)<.00001f &&
        std::fabs(t->rotationEulerRadians.y)<.00001f && std::fabs(t->rotationEulerRadians.z)<.00001f;
    const auto* visibility=gGameWorld.GetVisibility(entity);
    facts.visible=p->visible && (!visibility || visibility->visible);
    facts.opaque=p->alpha==1 && p->color.w==1;
    facts.untextured=p->baseColorTexturePath.empty() && p->normalTexturePath.empty() &&
        p->roughnessTexturePath.empty() && p->metallicTexturePath.empty() &&
        p->aoTexturePath.empty() && p->emissiveTexturePath.empty();
    facts.pbrLightingModel=p->lightingModel==PrimitiveLightingModel::PbrIbl;
    facts.pbrShaderVariant=p->shaderVariant==PrimitiveShaderVariant::PbrIbl;
    return facts;
}

static bool AiNativeMaterialEditable(EcsEntity entity) {
    if(!IsAiNativeConstructionHostEnabled() || IsAiNativeTestWorldEnabled() ||
        gIsekaiAiNativeDraftSessions.size()!=1 || gAiNativeExternalEditorChanges) return false;
    const auto* owner=gAiNativeOwnership.FindEntity({entity.id,entity.generation});
    if(!owner || !gAiNativeOwnership.Matches(owner->token,{entity.id,entity.generation},owner->revision)) return false;
    const auto session=gIsekaiAiNativeDraftSessions.find(owner->sessionId);
    if(session==gIsekaiAiNativeDraftSessions.end() ||
        std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),owner->token)==session->second.ownershipTokens.end()) return false;
    unsigned partMatches=0;
    for(const auto& binding:gAiNativeOwnership.Session(owner->sessionId)) if(binding.partId==owner->partId) ++partMatches;
    if(partMatches!=1) return false;
    std::string error;
    if(!AiNativeEditorProperty::ValidateMaterialSourceEligibility(InspectAiNativeMaterialSource(entity),error)) return false;
    EcsMaterialParameters current;
    if(!gGameWorld.GetMaterialParameters(entity,current)) return false;
    AiNativeEditorProperty::MaterialRequest material;
    material.baseColorLinear=current.color;material.roughness=current.roughness;material.metallic=current.metallic;
    return AiNativeEditorProperty::ValidateMaterialParameters(material,error);
}

static void AppendAiNativeAppearanceReadback(std::ostringstream& out, EcsEntity entity) {
    out.precision(9); // Preserve float receiver coordinates across JSON save/restore.
    if(!entity.IsValid()) return;
    out<<",\"materialEditable\":"<<(AiNativeMaterialEditable(entity)?"true":"false");
    if(const auto* p=gGameWorld.GetPrimitiveRenderable(entity)) {
        out<<",\"actualMaterial\":{\"baseColorLinear\":["<<p->color.x<<','<<p->color.y<<','<<p->color.z
           <<"],\"roughness\":"<<p->roughness<<",\"metallic\":"<<p->metallic<<",\"alpha\":"<<p->alpha
           <<",\"lightingModel\":"<<int(p->lightingModel)<<",\"shaderVariant\":"<<int(p->shaderVariant)<<'}';
    }
    if(const auto* l=gGameWorld.GetPointLight(entity)) {
        const uint64_t key=(uint64_t(entity.generation)<<32)|entity.id;
        const bool submitted=std::find(gAiNativeSubmittedPointLights.begin(),gAiNativeSubmittedPointLights.end(),key)!=gAiNativeSubmittedPointLights.end();
        const auto slot=gAiNativePointLightSlots.find(key);
        const auto bounce=gAiNativeBounceCacheStatus.find(key);
        const bool shadowDrawn=l->castShadows && submitted && slot!=gAiNativePointLightSlots.end() &&
            gShadowRenderer.GetFrameConstants().fixtureInfo[slot->second].w>.5f &&
            gShadowRenderer.GetFixturePrimitiveDraws()>0;
        out<<",\"actualPointLight\":{\"colorLinear\":["<<l->color.x<<','<<l->color.y<<','<<l->color.z
           <<"],\"radiusMeters\":"<<l->radius<<",\"intensityRelative\":"<<l->intensity
           <<",\"enabled\":"<<(l->enabled?"true":"false")<<",\"castShadows\":"<<(l->castShadows?"true":"false")
           <<",\"meshShadowFacesSubmitted\":"<<(shadowDrawn?6:0)<<",\"meshShadowCasterDraws\":"<<gShadowRenderer.GetFixtureMeshDraws()
           <<",\"primitiveShadowCasterDraws\":"<<gShadowRenderer.GetFixturePrimitiveDraws()
           <<",\"shadowResolution\":"<<(shadowDrawn?1024:0)
           <<",\"submitted\":"<<(submitted?"true":"false")<<",\"lightingFrameId\":"<<gAiNativeLightingFrameSerial
           <<",\"notSubmittedReason\":\""<<(submitted?"":(!gAiNativeLightingEnabled?"point_lights_disabled":(!l->enabled?"light_disabled":"not_in_last_frame_budget")))<<'"';
        if(l->fixtureVolume.enabled) {
            const auto& v=l->fixtureVolume;
            out<<",\"fixtureVolume\":{\"roomMin\":["<<v.room.minimum.x<<','<<v.room.minimum.y<<','<<v.room.minimum.z
               <<"],\"roomMax\":["<<v.room.maximum.x<<','<<v.room.maximum.y<<','<<v.room.maximum.z<<"],\"blockers\":[";
            for(unsigned i=0;i<v.blockerCount;++i){if(i)out<<',';const auto& b=v.blockers[i];
                out<<"{\"min\":["<<b.minimum.x<<','<<b.minimum.y<<','<<b.minimum.z<<"],\"max\":["<<b.maximum.x<<','<<b.maximum.y<<','<<b.maximum.z<<"]}";}
            out<<']';
#if defined(AI_NATIVE_FIXTURE_RECEIVER_REGIONS_VERSION)
            if(v.receiverCount) {
                out<<",\"receiverBoxes\":[";
                for(unsigned i=0;i<v.receiverCount;++i){if(i)out<<',';const auto& b=v.receivers[i];
                    out<<"{\"min\":["<<b.minimum.x<<','<<b.minimum.y<<','<<b.minimum.z<<"],\"max\":["<<b.maximum.x<<','<<b.maximum.y<<','<<b.maximum.z<<"]}";}
                out<<']';
            }
#endif
            out<<"},\"occlusionMode\":\"native_architectural_boxes_room_clipped\"";
        }
        out<<",\"diffuseBounce\":{\"algorithm\":\"architectural_first_bounce_8x6_v1\",\"cacheStatus\":\""
           <<(bounce==gAiNativeBounceCacheStatus.end()?"not_submitted":bounce->second)
           <<"\",\"inputFingerprint\":\""<<l->fixtureVolume.diffuseBounceInputFingerprint
           <<"\",\"surfaceSampleCount\":"<<l->fixtureVolume.diffuseBounceSamples
           <<",\"probeCount\":8,\"directionCount\":6,\"runtimePixelVerified\":false}";
        out<<'}';
    }
}

static AiNativeAdapterCallResult ApplyIsekaiAiNativeRoomAppearance(const AiNativeAdapterCall& call) {
    using namespace AiNativeRoomAppearance;
    if(!IsAiNativeConstructionHostEnabled())
        return IsekaiAiNativeDraftRejected(call,"construction_host_required","Appearance requires the isolated Construction Host.");
    auto found=gIsekaiAiNativeDraftSessions.find(call.sessionId);
    if(found==gIsekaiAiNativeDraftSessions.end()) return IsekaiAiNativeDraftRejected(call,"session_not_found","Construct a draft first.");
    if(gIsekaiAiNativeDraftSessions.size()!=1 || gAiNativeExternalEditorChanges)
        return IsekaiAiNativeDraftRejected(call,"session_history_scope_conflict","Appearance cannot edit shared or externally changed history.");
    auto& session=found->second;
    std::vector<Target> targets;
    std::map<std::string,EcsEntity> entities;
    for(const auto& item:session.semanticParts) {
        const auto e=ResolveAiNativeOwnedEntity(item.ownershipToken);
        const auto* t=e.IsValid()?gGameWorld.GetTransform(e):nullptr;
        const auto* owner=e.IsValid()?gAiNativeOwnership.FindEntity({e.id,e.generation}):nullptr;
        if(!t || !owner) continue;
        Target target;target.part=item.part;
#if defined(AI_NATIVE_FIXTURE_RECEIVER_REGIONS_VERSION)
        if(item.structureSource.bound) {target.roomId=item.structureSource.roomId;target.levelId=item.structureSource.levelId;}
#endif
        target.part.position=t->position;target.part.size=t->scale;target.part.rotationEulerRadians=t->rotationEulerRadians;
        const auto* c=gGameWorld.GetCollider(e);target.part.colliderRequested=c && c->enabled;
        if(target.part.traversalRole=="support" && (!c || c->role!=PhysicsColliderRole::Ground)) target.part.traversalRole="obstacle";
        std::ostringstream id;id<<owner->token<<':'<<e.id<<':'<<e.generation<<':'<<owner->revision;
        target.bindingIdentity=id.str();
        const auto* p=gGameWorld.GetPrimitiveRenderable(e);
        target.primitiveMaterialWritable=p && item.part.primitiveKind!="static_mesh" &&
            p->baseColorTexturePath.empty() && p->normalTexturePath.empty() && p->roughnessTexturePath.empty() &&
            p->metallicTexturePath.empty() && p->emissiveTexturePath.empty() && p->alpha==1 && p->color.w==1;
        const auto* visibility=gGameWorld.GetVisibility(e);
        target.currentMaterialValid=target.primitiveMaterialWritable && p->visible && (!visibility || visibility->visible);
        if(p){target.currentBaseColorLinear={p->color.x,p->color.y,p->color.z};target.currentMetallic=p->metallic;}
        targets.push_back(target);entities.emplace(item.part.partId,e);
    }
    const auto& settings=GetDebugRuntimeSettings();
    unsigned competitors=unsigned((std::max)(0,(std::min)(3,settings.pointLightAuthorCount)));
    competitors+=unsigned(gGameWorld.QueryPointLightEntities().size());
    if(settings.pointLightVfx && gEffectsSystem.IsEnabled()) competitors+=unsigned(gEffectsSystem.GetLights().size());
    if(settings.pointLightCameraTest) ++competitors;
    const auto compiled=Compile(call.payloadJson,targets,gAiNativeDocumentRevision,
        competitors<RenderFrameContext::kMaxPointLights?RenderFrameContext::kMaxPointLights-competitors:0);
    if(!compiled.valid) return IsekaiAiNativeDraftRejected(call,compiled.errorCode,"No appearance mutation performed; publisher preflight rejected the whole batch.");
    if(!compiled.lights.empty() && (!settings.pointLights || settings.pointLightIntensityScale<=0))
        return IsekaiAiNativeDraftRejected(call,"appearance_lighting_disabled","Enable fixed Construction Host lighting before baseline capture; no appearance mutation performed.");
    for(const auto& l:compiled.lights) for(const auto& entry:gAiNativeOwnership.Session(call.sessionId))
        if(entry.partId==l.lightId) return IsekaiAiNativeDraftRejected(call,"appearance_light_id_conflict","Light IDs cannot be reused or duplicated within a Session.");
    unsigned shadowCount=0;
    for(const auto e:gGameWorld.QueryPointLightEntities())if(const auto* l=gGameWorld.GetPointLight(e))if(l->castShadows && l->fixtureVolume.enabled)++shadowCount;
    for(const auto& l:compiled.lights)if(l.castShadows)++shadowCount;
    if(shadowCount>kMaxFixtureShadowLights)return IsekaiAiNativeDraftRejected(call,"appearance_shadow_budget_exceeded","At most two mesh-shadow fixture lights; no mutation performed.");
    if(shadowCount && (!GetEnvironmentFlag(L"DX12_AI_NATIVE_FIXTURE_LIGHTING",false) || !DebugSetting_Shadows()))
        return IsekaiAiNativeDraftRejected(call,"appearance_mesh_shadows_disabled","Fixture shadow renderer must be enabled; no mutation performed.");
    const auto oldRedo=gEditorRedoStack;
    const auto oldLedger=gAiNativeOwnership;
    const auto oldRevision=gAiNativeDocumentRevision;
    const auto oldOwnedCount=session.ownershipTokens.size();
    std::vector<EcsEntity> newLights;
    gAiNativeOwnedMutation=true;PushEditorUndoSnapshot("ai-native-room-appearance");gAiNativeOwnedMutation=false;
    for(const auto& l:compiled.lights) {
        EditorLevelObjectDoc object;
        object.name="Editor.PointLight.AiNative."+l.lightId;
        object.actorType=DebugEditorActorType::PointLight;object.kind=PrimitiveMeshKind::Sphere;
        object.position=l.position;object.scale={.08f,.08f,.08f};object.hasCollider=false;
        object.lightColor=l.colorLinear;object.lightRadius=l.radiusMeters;object.lightIntensity=l.intensityRelative;
object.lightEnabled=true;object.lightCastShadows=l.castShadows;
        object.fixtureVolume=l.fixtureVolume;
        const auto e=SpawnEditorLevelObject(object);
        if(!e.IsValid()) {
            for(const auto created:newLights)gGameWorld.DestroyEntity(created);
            gAiNativeOwnership=oldLedger;session.ownershipTokens.resize(oldOwnedCount);
            gEditorUndoStack.pop_back();gEditorRedoStack=oldRedo;gAiNativeDocumentRevision=oldRevision;
            return IsekaiAiNativeDraftRejected(call,"appearance_spawn_failed_rolled_back","No materials changed; created lights removed.");
        }
        newLights.push_back(e);
        session.ownershipTokens.push_back(gAiNativeOwnership.Register(call.sessionId,l.lightId,{e.id,e.generation}));
    }
    for(const auto& s:compiled.surfaces) {
        auto* p=gGameWorld.GetPrimitiveRenderable(entities.at(s.partId));
        p->color={s.baseColorLinear.x,s.baseColorLinear.y,s.baseColorLinear.z,1};
        p->roughness=s.roughness;p->metallic=s.metallic;
    }
    ++gAiNativeDocumentRevision;
    RecordAiNativeEditorLifecycle("room-appearance-applied");
    AiNativeAdapterCallResult result;result.status=AiNativeAdapterCallStatus::Completed;result.requestId=call.requestId;
    result.projectRuntimeMutated=true;result.productionContentMutated=false;
    std::ostringstream out;out<<"{\"sessionId\":\""<<AiBridgeEscapeJson(call.sessionId)<<"\",\"documentRevision\":"<<gAiNativeDocumentRevision
        <<",\"surfaceCount\":"<<compiled.surfaces.size()<<",\"lightCount\":"<<compiled.lights.size()
        <<",\"geometryMutated\":false,\"productionContentMutated\":false,\"actorPlaytestAuthorized\":false,\"surfaces\":[";
    bool first=true;for(const auto& s:compiled.surfaces){if(!first)out<<',';first=false;out<<"{\"partId\":\""<<AiBridgeEscapeJson(s.partId)<<'"';AppendAiNativeAppearanceReadback(out,entities.at(s.partId));out<<'}';}
    out<<"],\"renderedVerificationPending\":true}";result.outputJson=out.str();return result;
}

static void SuppressAiNativeLightEditorMarkers() {
    // Light components remain visible/enabled; only the editor bulb proxy is
    // removed from the scene submission. It is not a physical lamp asset.
    auto& submissions=gRenderScene.GetMutableFrameSubmissions();
    for(const auto& session:gIsekaiAiNativeDraftSessions) for(const auto& entry:gAiNativeOwnership.Session(session.first)) {
        const auto e=ResolveAiNativeOwnedEntity(entry.token);
        if(!e.IsValid() || !gGameWorld.GetPointLight(e))continue;
        submissions.erase(std::remove_if(submissions.begin(),submissions.end(),[&](const RenderSubmission& s){return s.ownerEntityId==e.id;}),submissions.end());
    }
}
