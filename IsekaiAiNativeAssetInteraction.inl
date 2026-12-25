// Consumer-owned engine callbacks only; lifecycle/range semantics are SDK-owned.
static std::string gAiNativeReadableBindingFailure;
static size_t gAiNativeReadableMappedParts=0, gAiNativeReadableBootstrapParts=0;
// Presentation lights are not construction parts. Only a current, restored
// snapshot's exact native light entities may be classified outside that set.
static bool AiNativeInteractionFixtureMatches(EcsEntity entity, const AiNativeDecoratedDraft::Light& expected) {
    const auto found=gAiNativeDecoratedEntities.find(expected.id);
    const auto* name=gGameWorld.GetName(entity); const auto* transform=gGameWorld.GetTransform(entity);
    const auto* light=gGameWorld.GetPointLight(entity);
    const auto close=[](float a,float b){return std::isfinite(a)&&std::isfinite(b)&&std::abs(a-b)<=.0001f;};
    const auto boxMatches=[](const auto& a,const auto& b){return IsekaiAiNativeFloat3NearlyEqual(a.minimum,b.minimum)&&IsekaiAiNativeFloat3NearlyEqual(a.maximum,b.maximum);};
    if(!gAiNativeDecoratedReady || !gAiNativeDecoratedDraft.valid || gAiNativeDecoratedSha256.size()!=64 ||
       found==gAiNativeDecoratedEntities.end() || found->second.id!=entity.id || found->second.generation!=entity.generation ||
       !name || name->name!="Editor.PointLight.AiNative."+expected.id || !transform || !light || gGameWorld.GetCollider(entity) ||
       !IsekaiAiNativeFloat3NearlyEqual(transform->position,expected.position) ||
       !IsekaiAiNativeFloat3NearlyEqual(transform->scale,{.08f,.08f,.08f}) ||
       !IsekaiAiNativeFloat3NearlyEqual(transform->rotationEulerRadians,{0,0,0}) || !light->enabled ||
       !IsekaiAiNativeFloat3NearlyEqual(light->color,expected.colorLinear) || !close(light->radius,expected.radiusMeters) ||
       !close(light->intensity,expected.intensityRelative) || light->castShadows!=expected.castShadows) return false;
    const auto& actual=light->fixtureVolume; const auto& volume=expected.fixtureVolume;
    if(actual.enabled!=volume.enabled || actual.receiverCount!=volume.receiverCount || actual.blockerCount!=volume.blockerCount ||
       actual.receiverCount>AiNativeFixtureLighting::MaxReceiverBoxes || actual.blockerCount>AiNativeFixtureLighting::MaxBlockers ||
       !boxMatches(actual.room,volume.room)) return false;
    for(unsigned i=0;i<actual.receiverCount;++i) if(!boxMatches(actual.receivers[i],volume.receivers[i]))return false;
    for(unsigned i=0;i<actual.blockerCount;++i) if(!boxMatches(actual.blockers[i],volume.blockers[i]))return false;
    return true; // Derived bounce cache is renderer-owned, not authored identity.
}
static bool AiNativeInteractionRestoredGeometryMatches(const AiConstructionPlanCompileResult& plan) {
    if(!gAiNativeDecoratedReady || !gAiNativeDecoratedDraft.valid || gAiNativeDecoratedSha256.size()!=64 ||
       gAiNativeDecoratedDraft.parts.size()!=plan.parts.size())return false;
    for(const auto& part:plan.parts){
        const auto found=std::find_if(gAiNativeDecoratedDraft.parts.begin(),gAiNativeDecoratedDraft.parts.end(),
            [&](const auto& item){return item.geometry.partId==part.partId;});
        if(found==gAiNativeDecoratedDraft.parts.end())return false;
        const auto& restored=found->geometry;
        const bool samePrimitive=restored.primitiveKind==part.primitiveKind ||
            ((restored.primitiveKind=="cube"||restored.primitiveKind=="box")&&(part.primitiveKind=="cube"||part.primitiveKind=="box"));
        if(!samePrimitive || restored.colliderRequested!=part.colliderRequested || restored.traversalRole!=part.traversalRole ||
           !IsekaiAiNativeFloat3NearlyEqual(restored.position,part.position) || !IsekaiAiNativeFloat3NearlyEqual(restored.size,part.size) ||
           !IsekaiAiNativeFloat3NearlyEqual(restored.rotationEulerRadians,part.rotationEulerRadians))return false;
        if(part.primitiveKind=="static_mesh" && (restored.mesh.assetId!=part.mesh.assetId || restored.mesh.path!=part.mesh.path ||
           restored.mesh.sha256!=part.mesh.sha256 || !IsekaiAiNativeFloat3NearlyEqual(restored.mesh.boundsMin,part.mesh.boundsMin) ||
           !IsekaiAiNativeFloat3NearlyEqual(restored.mesh.boundsMax,part.mesh.boundsMax)))return false;
    }
    return true;
}
static bool AiNativeInteractionGeometryMatches(const AiConstructionPlanCompileResult& plan,
    const AiNativeAssetInteraction::Definition& definition, EcsEntity& boundTarget, EcsEntity& boundSupport) {
    std::vector<EcsEntity> entities;
    gAiNativeReadableBootstrapParts=0; gAiNativeReadableBindingFailure.clear();
    auto fail=[](const std::string& reason){gAiNativeReadableBindingFailure=reason;return false;};
    size_t fixtures=0;
    if((!plan.partitionedWorldEvidenceJson.empty() || !plan.verticalStructureEvidenceJson.empty()) &&
       gAiNativeDecoratedReady && !AiNativeInteractionRestoredGeometryMatches(plan))return fail("restored_complete_geometry_changed");
    for(const auto e:CollectAiBridgeTemporaryEditorObjects()) {
        const auto* n=gGameWorld.GetName(e);
        if(n && n->name=="Editor.PlayerStart" && InferEditorActorType(e)==DebugEditorActorType::PlayerStart && !gGameWorld.GetCollider(e)) {
            ++gAiNativeReadableBootstrapParts; continue;
        }
        if(n && n->name.rfind("Editor.PointLight.AiNative.",0)==0){
            const auto expected=std::find_if(gAiNativeDecoratedDraft.lights.begin(),gAiNativeDecoratedDraft.lights.end(),
                [&](const auto& light){return n->name=="Editor.PointLight.AiNative."+light.id;});
            if(expected==gAiNativeDecoratedDraft.lights.end() || !AiNativeInteractionFixtureMatches(e,*expected))
                return fail("fixture_identity_or_parameters_changed:"+n->name);
            ++fixtures;continue;
        }
        entities.push_back(e);
    }
    if(gAiNativeDecoratedReady && fixtures!=gAiNativeDecoratedDraft.lights.size())return fail("restored_fixture_count_changed");
    gAiNativeReadableMappedParts=entities.size();
    if (gAiNativeReadableBootstrapParts!=1 || entities.size()!=plan.parts.size())
        return fail("mapped="+std::to_string(entities.size())+" expected="+std::to_string(plan.parts.size())+" bootstrap="+std::to_string(gAiNativeReadableBootstrapParts));
    EcsEntity target={}, support={};
    for (const auto& p:plan.parts) {
        size_t count=0;
        for (const auto e:entities) {
            const auto* name=gGameWorld.GetName(e);
            if (!name || name->name!="Editor.AiNative."+p.partId) continue;
            ++count;
            const auto* t=gGameWorld.GetTransform(e); const auto* c=gGameWorld.GetCollider(e);
            if (!t || !IsekaiAiNativeFloat3NearlyEqual(t->position,p.position) ||
                !IsekaiAiNativeFloat3NearlyEqual(t->scale,p.size) || !IsekaiAiNativeFloat3NearlyEqual(t->rotationEulerRadians,p.rotationEulerRadians) ||
                bool(c)!=p.colliderRequested || (c && c->role!=(p.traversalRole=="support"?PhysicsColliderRole::Ground:PhysicsColliderRole::Wall))) return fail("transform_or_collider:"+p.partId);
            if (p.partId==definition.use.fromPartId) target=e;
            if (p.partId==definition.use.supportPartId) support=e;
        }
        if (count!=1) return fail("identity_count:"+p.partId+":"+std::to_string(count));
    }
    if (definition.valid) {
        if (!target.IsValid() || !support.IsValid()) return fail("target_or_support_missing");
        if (boundTarget.IsValid() && (target.id!=boundTarget.id || target.generation!=boundTarget.generation ||
            support.id!=boundSupport.id || support.generation!=boundSupport.generation)) return fail("target_or_support_replaced");
        boundTarget=target; boundSupport=support;
    }
    return true;
}
static bool AiNativeReadableGeometryMatches(const AiConstructionPlanCompileResult& plan) {
    return AiNativeInteractionGeometryMatches(plan,gAiNativeReadable.definition,gAiNativeReadableTarget,gAiNativeReadableSupport);
}
static AiNativeAssetInteraction::Observation ObserveAiNativeInteraction(
    const AiNativeAssetInteraction::Definition& definition, EcsEntity& boundTarget, EcsEntity& boundSupport) {
    AiNativeAssetInteraction::Observation o;
    o.isolated=IsAiNativeTestWorldEnabled() && gAiNativeTestWorld.ready && gEcsScheduler.IsIsolatedTestWorld() &&
        !GetIsekaiSandboxState().loaded && !gAiNativeTestWorld.authoredUpdatePasses && !gAiNativeTestWorld.authoredUiTicks;
    const auto* t=gGameWorld.GetTransform(gGameplayPlayerEntity);
    const auto* g=gGameWorld.GetGrounding(gGameplayPlayerEntity);
    if (!o.isolated || !t || !g || !definition.valid || !gPhysicsWorld.GetStats().realBackend) return o;
    o.identityMatches=AiNativeInteractionGeometryMatches(definition.construction,definition,boundTarget,boundSupport);
    o.feet=t->position; o.radius=g->radius; o.skin=g->skinWidth; o.grounded=g->grounded;
    o.moving=gAiBridgePlayerSemanticIntent.active;
    PhysicsQueryFilter filter={}; filter.includeTriggers=false; filter.includeCharacters=false; filter.ignoreOwnerKey=gGameplayPlayerEntity.id;
    PhysicsRaycastRequest q={}; q.origin={t->position.x,t->position.y+g->stepHeight,t->position.z};
    q.direction={0,-1,0}; q.maxDistance=g->stepHeight+g->skinWidth*2; q.filter=filter;
    const auto hit=gPhysicsWorld.Raycast(q);
    o.exactSupport=hit.hit && hit.ownerKey==boundSupport.id && hit.normal.y>.99f;
    const auto* target=gGameWorld.GetTransform(boundTarget);
    if (target) {
        q.origin={t->position.x,t->position.y+g->height*.85f,t->position.z};
        const DirectX::XMFLOAT3 aim={target->position.x,target->position.y+target->scale.y*.5f,target->position.z};
        q.direction={aim.x-q.origin.x,aim.y-q.origin.y,aim.z-q.origin.z};
        q.maxDistance=std::sqrt(q.direction.x*q.direction.x+q.direction.y*q.direction.y+q.direction.z*q.direction.z);
        if (q.maxDistance>.001f) {
            q.direction.x/=q.maxDistance; q.direction.y/=q.maxDistance; q.direction.z/=q.maxDistance;
            q.maxDistance+=g->skinWidth;
            const auto los=gPhysicsWorld.Raycast(q);
            o.lineOfSight=los.hit && los.ownerKey==boundTarget.id;
        }
    }
    return o;
}
static AiNativeAssetInteraction::Observation ObserveAiNativeReadable() {
    return ObserveAiNativeInteraction(gAiNativeReadable.definition,gAiNativeReadableTarget,gAiNativeReadableSupport);
}
static AiNativeAdapterCallResult AiNativeReadableResult(const std::string& request, AiNativeAdapterCallStatus status, bool mutated) {
    AiNativeAdapterCallResult r={}; r.requestId=request; r.status=status; r.projectRuntimeMutated=mutated;
    r.outputJson=gAiNativeReadable.Json(); r.outputJson.pop_back();
    r.outputJson+=",\"mappedPartCount\":"+std::to_string(gAiNativeReadableMappedParts)+",\"noncollidingPlayerStartCount\":"+std::to_string(gAiNativeReadableBootstrapParts)+"}"; return r;
}
static void ReleaseAiNativeReadable(const char* reason, AiNativeAdapterCallStatus status) {
    if (!gAiNativeReadable.occupied) return; // Clearing an idle slot must not rewrite an earlier Cancel terminal.
    const auto request=gAiNativeReadable.request;
    std::string error; gAiNativeReadable.Release(gAiNativeReadable.session,reason,error);
    if (!request.empty()) StoreIsekaiAiNativeAsyncTerminalResult(request,AiNativeReadableResult(request,status,true));
}
static AiNativeAdapterCallResult InvokeIsekaiAiNativeAssetInteraction(const AiNativeAdapterCall& call) {
    if (call.requestedAccess!=AiNativeAdapterAccessClass::SessionDraft)
        return IsekaiAiNativeDraftRejected(call,"asset_interaction_access_required","Content access state changes require SessionDraft, never ReadOnly");
    if (!IsAiNativeTestWorldEnabled() || !gAiNativeTestWorld.ready || !gEcsScheduler.IsIsolatedTestWorld() ||
        GetIsekaiSandboxState().loaded || gAiNativeTestWorld.authoredUpdatePasses || gAiNativeTestWorld.authoredUiTicks)
        return IsekaiAiNativeDraftRejected(call,"interaction_isolation_required","Requires a real isolated Test World");
    if (call.sessionId.empty()) return IsekaiAiNativeDraftRejected(call,"session_id_required","Interaction requires an owning Session");
    std::string error;
    const bool outcomeMethod=call.method=="configureOutcome" || call.method=="collectResource" || call.method=="completeOutcome" || call.method=="clearOutcome";
    if (call.method=="configureOutcome") {
        const auto* g=gGameWorld.GetGrounding(gGameplayPlayerEntity);
        if (!g) return IsekaiAiNativeDraftRejected(call,"player_unavailable","No calibrated player");
        AiConstructionPlanCompileOptions options={}; options.requireDeclaredSpatialContractsForLevelBlockout=true; options.requireTopologyPreflightForLevelBlockout=true;
        options.calibratedCapsuleRadius=g->radius; options.calibratedCapsuleHeight=g->height;
        options.calibratedStepHeight=g->stepHeight; options.calibratedSkinWidth=g->skinWidth;
        options.allowUnverifiedVerticalStructureDraft=AiNativeHeightConfigured();
        // Parsing a larger typed plan does not admit a new world. The restored
        // complete geometry, real lights and current native height gate below
        // must still match before the SDK can configure any activity state.
        const bool restoredHeightWorld=gAiNativeDecoratedReady && gAiNativeDecoratedDraft.valid &&
            gAiNativeDecoratedSha256.size()==64 && AiNativeHeightConfigured() && gAiNativeHeightGraph.ready &&
            gAiNativeHeightGraph.error.empty() && !gAiNativeHeightGraph.probes.empty() &&
            gAiNativeHeightGraph.checked==gAiNativeHeightGraph.probes.size() && BindAiNativeHeightParts(gAiNativeHeightGraph.parts);
        options.allowUnverifiedComposedStructureDraft=restoredHeightWorld;
        options.allowUnverifiedPartitionedWorldDraft=restoredHeightWorld;
        options.allowStaticMeshInstances=restoredHeightWorld;
        options.calibratedMaximumWalkableSlopeDegrees=PhysicsCharacterDesc{}.maxSlopeAngleDeg;
        const auto definitions=AiNativeAssetInteraction::CompileOutcomes(call.payloadJson,options);
        std::map<std::string,std::pair<EcsEntity,EcsEntity>> entities;
        bool bound=!definitions.items.empty(),heightReady=true;
        for(const auto& definition:definitions.items){
        EcsEntity source={}, destination={};
        bound=bound && definition.valid &&
            AiNativeInteractionGeometryMatches(definition.source.construction,definition.source,source,source) &&
            AiNativeInteractionGeometryMatches(definition.destination.construction,definition.destination,destination,destination);
        heightReady=heightReady && AiNativeAssetInteraction::OutcomeHeightGraphAdmitted(definition,gAiNativeHeightGraph,
            AiNativeHeightConfigured() && BindAiNativeHeightParts(gAiNativeHeightGraph.parts));
        entities[definition.id]={source,destination};
        }
        if (!gAiNativeOutcome.Configure(definitions,call.sessionId,bound,heightReady,error))
            return IsekaiAiNativeDraftRejected(call,error.c_str(),"Outcome configuration refused");
        gAiNativeOutcomeEntities=std::move(entities);
    } else if (call.method=="collectResource" || call.method=="completeOutcome") {
        const bool collect=call.method=="collectResource";
        std::string id,resource;ExtractAiNativePayloadString(call.payloadJson,"outcomeId",id);ExtractAiNativePayloadString(call.payloadJson,"resourceId",resource);
        auto* state=gAiNativeOutcome.Select(call.sessionId,id,resource,error);
        if(!state)return IsekaiAiNativeDraftRejected(call,error.c_str(),"Explicit activity and resource identity required");
        auto& entities=gAiNativeOutcomeEntities.at(state->definition.id);
        auto& entity=collect?entities.first:entities.second;
        const auto& definition=collect?state->definition.source:state->definition.destination;
        auto observed=ObserveAiNativeInteraction(definition,entity,entity);
        observed.heightWorldReady=AiNativeAssetInteraction::OutcomeHeightGraphAdmitted(state->definition,gAiNativeHeightGraph,
            AiNativeHeightConfigured() && BindAiNativeHeightParts(gAiNativeHeightGraph.parts));
        if (!state->Act(call.sessionId,collect,observed,error)) {
            auto r=IsekaiAiNativeDraftRejected(call,error.c_str(),"Outcome interaction refused; inspect functionalOutcome");
            r.outputJson=gAiNativeOutcome.Json(); return r;
        }
    } else if (call.method=="clearOutcome") {
        if (call.sessionId!=gAiNativeOutcome.session) return IsekaiAiNativeDraftRejected(call,"interaction_session_mismatch","Cannot clear another Session");
        gAiNativeOutcome={}; gAiNativeOutcomeEntities.clear();
    }
    if (outcomeMethod) {
        AiNativeAdapterCallResult r={}; r.requestId=call.requestId; r.status=AiNativeAdapterCallStatus::Completed;
        r.projectRuntimeMutated=true; r.outputJson=gAiNativeOutcome.Json(); return r;
    }
    if (call.method=="configureReadable") {
        const auto* g=gGameWorld.GetGrounding(gGameplayPlayerEntity);
        if (!g) return IsekaiAiNativeDraftRejected(call,"player_unavailable","No calibrated player");
        AiConstructionPlanCompileOptions options={}; options.requireDeclaredSpatialContractsForLevelBlockout=true; options.requireTopologyPreflightForLevelBlockout=true;
        options.calibratedCapsuleRadius=g->radius; options.calibratedCapsuleHeight=g->height;
        options.calibratedStepHeight=g->stepHeight; options.calibratedSkinWidth=g->skinWidth;
        const auto definition=AiNativeAssetInteraction::CompileReadable(call.payloadJson,options);
        if (!gAiNativeReadable.Configure(definition,call.sessionId,definition.valid && AiNativeReadableGeometryMatches(definition.construction),error))
            return IsekaiAiNativeDraftRejected(call,error.c_str(),gAiNativeReadableBindingFailure.empty()?"Readable configuration refused":gAiNativeReadableBindingFailure.c_str());
        if (!AiNativeReadableGeometryMatches(gAiNativeReadable.definition.construction)) {
            gAiNativeReadable={}; return IsekaiAiNativeDraftRejected(call,"interaction_target_binding_failed","Missing live target/support");
        }
        return AiNativeReadableResult(call.requestId,AiNativeAdapterCallStatus::Completed,true);
    }
    if (call.method=="openReadable") {
        std::string selection;
        if (!ExtractAiNativePayloadString(call.payloadJson,"selection",selection)) return IsekaiAiNativeDraftRejected(call,"invalid_payload","selection required");
        if (!gAiNativeReadable.Open(call.sessionId,selection,call.requestId,ObserveAiNativeReadable(),error))
            return IsekaiAiNativeDraftRejected(call,error.c_str(),"Readable cannot be opened from the current player state");
        return AiNativeReadableResult(call.requestId,AiNativeAdapterCallStatus::Running,true);
    }
    if (call.method=="closeReadable" || call.method=="clearInteractions") {
        if (call.sessionId!=gAiNativeReadable.session) return IsekaiAiNativeDraftRejected(call,"interaction_session_mismatch","Cannot change another Session");
        ReleaseAiNativeReadable(call.method=="clearInteractions"?"cleared":"document_closed",AiNativeAdapterCallStatus::Completed);
        if (call.method=="clearInteractions") { gAiNativeReadable={}; gAiNativeReadableTarget={}; gAiNativeReadableSupport={}; }
        return AiNativeReadableResult(call.requestId,AiNativeAdapterCallStatus::Completed,true);
    }
    return IsekaiAiNativeDraftRejected(call,"method_not_supported","Unknown asset interaction method");
}

// Thin input binding: all target selection and conditions remain SDK-owned.
static void TickAiNativeOutcomeInput(bool pressed) {
    gAiNativeOutcomePrompt={};
    if (!gAiNativeOutcome.Configured() || !IsAiNativeTestWorldEnabled()) return;
    std::vector<std::pair<AiNativeAssetInteraction::Observation,AiNativeAssetInteraction::Observation>> observations;
    for(const auto& state:gAiNativeOutcome.states){
    auto& entities=gAiNativeOutcomeEntities.at(state.definition.id);
    auto source=ObserveAiNativeInteraction(state.definition.source,entities.first,entities.first);
    auto destination=ObserveAiNativeInteraction(state.definition.destination,entities.second,entities.second);
    source.heightWorldReady=destination.heightWorldReady=AiNativeAssetInteraction::OutcomeHeightGraphAdmitted(
        state.definition,gAiNativeHeightGraph,AiNativeHeightConfigured() && BindAiNativeHeightParts(gAiNativeHeightGraph.parts));
    observations.push_back({source,destination});
    }
    gAiNativeOutcomePrompt=AiNativeAssetInteraction::Prompt(gAiNativeOutcome,observations);
    if (pressed && gAiNativeOutcomePrompt.available) {
        ++gAiNativeOutcomeInputAttempts;
        AiNativeAdapterCall call={}; call.requestedAccess=AiNativeAdapterAccessClass::SessionDraft;
        call.sessionId=gAiNativeOutcome.session; call.method=gAiNativeOutcomePrompt.method;
        call.payloadJson="{\"outcomeId\":"+AiNativeAssetInteraction::Quote(gAiNativeOutcomePrompt.outcomeId)+",\"resourceId\":"+AiNativeAssetInteraction::Quote(gAiNativeOutcomePrompt.resourceId)+"}";
        call.requestId="native-interact-"+std::to_string(gAiNativeOutcomeInputAttempts);
        InvokeIsekaiAiNativeAssetInteraction(call);
        gAiNativeOutcomePrompt=AiNativeAssetInteraction::Prompt(gAiNativeOutcome,observations);
    }
}
