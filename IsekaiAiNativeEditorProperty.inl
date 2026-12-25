#include "AiNativeEditorProperty.h"
#include <iomanip>
#include <type_traits>
#include <utility>

// Gather every retained architectural cache, including disabled lights and
// external fixtures. Identity is an equality key, never mutation permission.
static bool GatherAiNativeMaterialFixtureSnapshots(
    std::vector<AiNativeMaterialTransaction::FixtureSnapshot>& snapshots) {
    snapshots.clear();
    for(const auto entity:gGameWorld.QueryPointLightEntities()) {
        const auto* light=gGameWorld.GetPointLight(entity);
        if(!light || !light->fixtureVolume.enabled) continue;
        const auto* transform=gGameWorld.GetTransform(entity);
        if(!transform || snapshots.size()>=AiNativeMaterialTransaction::MaxFixtures) return false;
        AiNativeMaterialTransaction::FixtureSnapshot snapshot;
        snapshot.fixtureIdentity=(uint64_t(entity.generation)<<32)|entity.id;
        snapshot.volume=light->fixtureVolume;
        snapshot.lightPosition=transform->position;snapshot.lightColorLinear=light->color;
        snapshot.intensityRelative=light->intensity;snapshot.rangeMeters=light->radius;
        snapshot.lightEnabled=light->enabled;snapshot.castShadows=light->castShadows;
        std::vector<AiNativeDiffuseBounce::Surface> surfaces;
        if(!GatherCurrentRoomBounceSurfaces(snapshot.volume,surfaces,&snapshot.selectedSurfaces)) return false;
        snapshots.push_back(std::move(snapshot));
    }
    return true;
}

static AiNativeAdapterCallResult InvokeIsekaiAiNativeMaterialProperty(const AiNativeAdapterCall& call) {
    using namespace AiNativeEditorProperty;
    MaterialRequest request;
    std::string error;
    if(call.capabilityVersion!=MaterialCapabilityVersion || call.method!=MaterialMethod)
        return IsekaiAiNativeDraftRejected(call,"editor_property_material_version_required","setMaterial requires the explicit shared 1.1.0 method boundary.");
    if(!ParseMaterial(call.payloadJson,request,error) || !ValidateMaterialParameters(request,error))
        return IsekaiAiNativeDraftRejected(call,error,"No mutation performed; shared material preflight rejected the request.");
    if(call.requestedAccess!=AiNativeAdapterAccessClass::SessionDraft)
        return IsekaiAiNativeDraftRejected(call,"session_draft_access_required","Material edits require SessionDraft access.");
    if(!IsAiNativeConstructionHostEnabled() || IsAiNativeTestWorldEnabled())
        return IsekaiAiNativeDraftRejected(call,"construction_host_required","Material edits require the isolated Construction Host.");
    if(call.sessionId.empty())
        return IsekaiAiNativeDraftRejected(call,"session_id_required","A live owned Session is required.");
    const auto session=gIsekaiAiNativeDraftSessions.find(call.sessionId);
    if(session==gIsekaiAiNativeDraftSessions.end())
        return IsekaiAiNativeDraftRejected(call,"session_not_found","Construct a Session Draft first.");
    if(gIsekaiAiNativeDraftSessions.size()!=1 || gAiNativeExternalEditorChanges)
        return IsekaiAiNativeDraftRejected(call,"session_history_scope_conflict","Material edits cannot affect shared or externally changed history.");
    AiNativeSessionIdentityLedger::Entry binding;
    unsigned matches=0;
    for(const auto& entry:gAiNativeOwnership.Session(call.sessionId))
        if(entry.partId==request.partId) {binding=entry;++matches;}
    if(matches!=1 || std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),binding.token)==session->second.ownershipTokens.end())
        return IsekaiAiNativeDraftRejected(call,"editor_property_owned_target_missing","The part must have one current Session ownership binding.");
    const auto entity=ResolveAiNativeOwnedEntity(binding.token);
    if(!entity.IsValid() || !gAiNativeOwnership.Matches(binding.token,{entity.id,entity.generation},binding.revision))
        return IsekaiAiNativeDraftRejected(call,"editor_property_owned_target_missing","The owned native entity is no longer alive.");
    std::ostringstream identity;
    identity<<binding.token<<':'<<entity.id<<':'<<entity.generation<<':'<<binding.revision;
    const auto liveBinding=identity.str();
    if(!ValidateMaterialTarget(request,gAiNativeDocumentRevision,binding.partId,liveBinding,error))
        return IsekaiAiNativeDraftRejected(call,error,"No mutation performed; refresh Draft inspection before editing.");
    if(!ValidateMaterialSourceEligibility(InspectAiNativeMaterialSource(entity),error))
        return IsekaiAiNativeDraftRejected(call,error,"No mutation performed; actual native material source is unsupported.");
    EcsMaterialParameters nativeBefore;
    if(!gGameWorld.GetMaterialParameters(entity,nativeBefore))
        return IsekaiAiNativeDraftRejected(call,"editor_property_material_source_unsupported","One unambiguous native material component is required.");
    MaterialRequest currentMaterial;
    currentMaterial.baseColorLinear=nativeBefore.color;currentMaterial.roughness=nativeBefore.roughness;currentMaterial.metallic=nativeBefore.metallic;
    if(!ValidateMaterialParameters(currentMaterial,error))
        return IsekaiAiNativeDraftRejected(call,error,"No mutation performed; the current native material is outside the public scope.");
    const AiNativeMaterialTransaction::Parameters before{nativeBefore.color,nativeBefore.roughness,nativeBefore.metallic};
    const AiNativeMaterialTransaction::Parameters candidate{request.baseColorLinear,request.roughness,request.metallic};
    std::vector<AiNativeMaterialTransaction::FixtureSnapshot> beforeFixtures;
    if(!GatherAiNativeMaterialFixtureSnapshots(beforeFixtures))
        return IsekaiAiNativeDraftRejected(call,"editor_property_material_fixture_snapshot_failed","No mutation performed; all current native fixture inputs must be gatherable within the shared budget.");
    AiNativeMaterialTransaction::Prepared prepared;
    AiNativeMaterialTransaction::Failure failure;
    if(!AiNativeMaterialTransaction::Prepare((uint64_t(entity.generation)<<32)|entity.id,before,candidate,beforeFixtures,{},prepared,failure))
        return IsekaiAiNativeDraftRejected(call,"editor_property_material_prepare_failed","No mutation performed; shared material/cache preparation rejected current native inputs.");

    struct CacheWrite {EcsEntity entity;uint64_t token;uint64_t revision;AiNativeFixtureLighting::Volume candidate;EcsPointLightComponent* live;};
    std::vector<CacheWrite> cacheWrites;
    cacheWrites.reserve(prepared.fixtures.size());
    for(const auto& fixture:prepared.fixtures) {
        const EcsEntity fixtureEntity={uint32_t(fixture.before.fixtureIdentity),uint32_t(fixture.before.fixtureIdentity>>32)};
        const auto* owner=gAiNativeOwnership.FindEntity({fixtureEntity.id,fixtureEntity.generation});
        if(!owner || owner->sessionId!=call.sessionId ||
            std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),owner->token)==session->second.ownershipTokens.end() ||
            !gAiNativeOwnership.Matches(owner->token,{fixtureEntity.id,fixtureEntity.generation},owner->revision) ||
            !gGameWorld.IsAlive(fixtureEntity) || !gGameWorld.GetPointLight(fixtureEntity))
            return IsekaiAiNativeDraftRejected(call,"editor_property_material_fixture_ownership_required","No mutation performed; every affected fixture, including disabled/external lights, must belong to this Session.");
        cacheWrites.push_back({fixtureEntity,owner->token,owner->revision,fixture.candidate.volume,nullptr});
    }

    // Prepare is pure CPU work. Re-read the WHOLE original native fixture set,
    // not only affected caches and not only a mathematical fingerprint.
    std::vector<AiNativeMaterialTransaction::FixtureSnapshot> currentFixtures;
    AiNativeMaterialTransaction::SnapshotMismatch mismatch;
    EcsMaterialParameters nativeCurrent;
    const auto resolved=ResolveAiNativeOwnedEntity(binding.token);
    const auto* liveOwner=gAiNativeOwnership.Find(binding.token);
    if(resolved.id!=entity.id || resolved.generation!=entity.generation || !liveOwner ||
        liveOwner->sessionId!=call.sessionId || liveOwner->partId!=binding.partId ||
        !gAiNativeOwnership.Matches(binding.token,{entity.id,entity.generation},binding.revision) ||
        !ValidateMaterialTarget(request,gAiNativeDocumentRevision,binding.partId,liveBinding,error) ||
        !AiNativeMaterialEditable(entity) || !gGameWorld.GetMaterialParameters(entity,nativeCurrent) ||
        !AiNativeMaterialTransaction::ExactMaterialEqual(before,{nativeCurrent.color,nativeCurrent.roughness,nativeCurrent.metallic}) ||
        !GatherAiNativeMaterialFixtureSnapshots(currentFixtures) ||
        !AiNativeMaterialTransaction::FixtureSnapshotsEqual(beforeFixtures,currentFixtures,mismatch))
        return IsekaiAiNativeDraftRejected(call,"editor_property_material_snapshot_changed","No mutation performed; native identity, revision, material or complete fixture inputs changed during preparation.");
    for(auto& write:cacheWrites) {
        const auto* owner=gAiNativeOwnership.Find(write.token);
        const auto currentSession=gIsekaiAiNativeDraftSessions.find(call.sessionId);
        write.live=gGameWorld.GetPointLight(write.entity);
        if(!owner || owner->sessionId!=call.sessionId || currentSession==gIsekaiAiNativeDraftSessions.end() ||
            std::find(currentSession->second.ownershipTokens.begin(),currentSession->second.ownershipTokens.end(),write.token)==currentSession->second.ownershipTokens.end() ||
            !gAiNativeOwnership.Matches(write.token,{write.entity.id,write.entity.generation},write.revision) || !write.live)
            return IsekaiAiNativeDraftRejected(call,"editor_property_material_fixture_ownership_changed","No mutation performed; an affected fixture ownership binding changed.");
    }

    auto resultForCurrent=[&](bool mutated) {
        AiNativeAdapterCallResult result;result.status=AiNativeAdapterCallStatus::Completed;result.requestId=call.requestId;
        result.projectRuntimeMutated=mutated;result.productionContentMutated=false;
        std::ostringstream out;
        out<<std::setprecision(9)<<"{\"schema\":\"ai.native.editor_material_edit_result.v1\",\"sessionId\":\""<<AiBridgeEscapeJson(call.sessionId)
            <<"\",\"partId\":\""<<AiBridgeEscapeJson(binding.partId)<<"\",\"bindingIdentity\":\""<<liveBinding
            <<"\",\"ownershipToken\":"<<binding.token<<",\"entityId\":"<<entity.id<<",\"entityGeneration\":"<<entity.generation
            <<",\"documentRevision\":"<<gAiNativeDocumentRevision<<",\"changed\":"<<(mutated?"true":"false")
            <<",\"patchSameEntity\":true,\"undoRedoRebuildsEntity\":true,\"derivedLightingPrepared\":true,\"affectedFixtureCount\":"<<prepared.fixtures.size()
            <<",\"derivedLightingBakeCount\":"<<prepared.bakeCount
            <<",\"fixtureCacheJournalCovered\":false,\"geometryMutated\":false,\"productionContentMutated\":false,\"productionSaveInvoked\":false"
            <<",\"actorPlaytestAuthorized\":false,\"renderedVerificationPending\":true,\"beforeMaterial\":{\"baseColorLinear\":["
            <<before.baseColorLinear.x<<','<<before.baseColorLinear.y<<','<<before.baseColorLinear.z<<"],\"roughness\":"<<before.roughness<<",\"metallic\":"<<before.metallic<<'}';
        AppendAiNativeAppearanceReadback(out,entity);out<<'}';result.outputJson=out.str();return result;
    };
    if(!prepared.materialChanged) return resultForCurrent(false);
    const auto* journal=gAiRuntimeHost.IsEnabled()?gAiRuntimeHost.GetNativeDataJournal():nullptr;
    if(!journal || !journal->IsEnabled())
        return IsekaiAiNativeDraftRejected(call,"editor_property_change_recording_required","No mutation performed; the shared native Host Journal must be enabled.");
    for(const auto* field:{"color.x","color.y","color.z","roughness","metallic"}) {
        AiDataChangeQuery coverage;coverage.provider="EcsWorld";coverage.domain="ECS.PrimitiveMaterial";coverage.field=field;coverage.limit=1;
        if(journal->Query(coverage).status=="uncovered")
            return IsekaiAiNativeDraftRejected(call,"editor_property_change_recording_required","No mutation performed; all five authoritative native material fields require shared Journal coverage.");
    }
    AiDataChangeContext dataContext=BuildEditorDataWriteContext("Editor.SessionMaterial","setMaterial");
    dataContext.requestId=call.requestId;dataContext.correlationId=call.correlationId;
    for(const auto* metadata:{&dataContext.stage,&dataContext.source,&dataContext.sourceDomain,&dataContext.unit,&dataContext.requestId,
        &dataContext.correlationId,&dataContext.operationId,&dataContext.operation,&dataContext.causeKind})
        if(!AiDataChangeJournal::MetadataCapturable(*metadata))
            return IsekaiAiNativeDraftRejected(call,"editor_property_trace_metadata_invalid","No mutation performed; the real write context must fit the native Journal contract.");

    const EcsWorld::DataChangeScope dataScope(gGameWorld,dataContext);
    // Use the existing single full-document Editor history. History and cache
    // preparation finish before the authority write; explicit setter refusal
    // alone restores history. An exception after dispatch is never fake rollback.
    auto oldUndo=gEditorUndoStack;auto oldRedo=gEditorRedoStack;
    auto oldLifecycle=gAiNativeEditorLifecycleEvents;
    const auto oldRevision=gAiNativeDocumentRevision;
    const bool wasOwnedMutation=gAiNativeOwnedMutation;
    auto restoreHistory=[&]() {
        gEditorUndoStack=std::move(oldUndo);gEditorRedoStack=std::move(oldRedo);
        gAiNativeEditorLifecycleEvents=std::move(oldLifecycle);gAiNativeDocumentRevision=oldRevision;
        gAiNativeOwnedMutation=wasOwnedMutation;
    };
    try {gAiNativeOwnedMutation=true;PushEditorUndoSnapshot("ai-native-material-parameters");gAiNativeOwnedMutation=wasOwnedMutation;}
    catch(...) {restoreHistory();return IsekaiAiNativeDraftRejected(call,"editor_property_material_history_prepare_failed","No mutation performed; native Editor history preparation failed.");}
    if(!gGameWorld.SetMaterialParameters(entity,{candidate.baseColorLinear,candidate.roughness,candidate.metallic})) {
        restoreHistory();
        return IsekaiAiNativeDraftRejected(call,"editor_property_native_write_rejected","No mutation performed; the authoritative native material setter rejected the current entity.");
    }
    static_assert(std::is_nothrow_move_assignable_v<AiNativeFixtureLighting::Volume>,
        "Prepared cache commit must not throw");
    for (auto& write : cacheWrites) {
        write.live->fixtureVolume = std::move(write.candidate);
    }
    ResetEditorMergedUpdateUndoState();MarkEditorLevelDirty();++gAiNativeDocumentRevision;
    RecordAiNativeEditorLifecycle("material-parameters-applied");
    return resultForCurrent(true);
}

// Engine binding only. The optional publisher capability owns parsing, value
// limits and stale-target semantics; this callback never creates a light.
#include "IsekaiAiNativeMeshTintProperty.inl"
static AiNativeAdapterCallResult InvokeIsekaiAiNativeEditorProperty(const AiNativeAdapterCall& call) {
    using namespace AiNativeEditorProperty;
#if defined(ISEKAI_AI_NATIVE_MESH_TINT_BOUND)
    if(call.method==MeshTintMethod) return InvokeIsekaiAiNativeMeshTintProperty(call);
#endif
    if(call.method==MaterialMethod) return InvokeIsekaiAiNativeMaterialProperty(call);
    Request request;
    std::string error;
    if (!Parse(call.payloadJson, request, error) || !ValidateParameters(request, error))
        return IsekaiAiNativeDraftRejected(call, error, "No mutation performed; shared property preflight rejected the request.");
    if (call.requestedAccess != AiNativeAdapterAccessClass::SessionDraft)
        return IsekaiAiNativeDraftRejected(call, "session_draft_access_required", "PointLight edits require SessionDraft access.");
    if (call.method != Method)
        return IsekaiAiNativeDraftRejected(call, "method_not_supported", "The property binding supports only setPointLight.");
    if (!IsAiNativeConstructionHostEnabled() || IsAiNativeTestWorldEnabled())
        return IsekaiAiNativeDraftRejected(call, "construction_host_required", "PointLight edits require the isolated Construction Host.");
    if (call.sessionId.empty())
        return IsekaiAiNativeDraftRejected(call, "session_id_required", "A live owned Session is required.");
    const auto session = gIsekaiAiNativeDraftSessions.find(call.sessionId);
    if (session == gIsekaiAiNativeDraftSessions.end())
        return IsekaiAiNativeDraftRejected(call, "session_not_found", "Construct a Session Draft first.");
    if (gIsekaiAiNativeDraftSessions.size() != 1 || gAiNativeExternalEditorChanges)
        return IsekaiAiNativeDraftRejected(call, "session_history_scope_conflict", "Property edits cannot affect shared or externally changed history.");

    AiNativeSessionIdentityLedger::Entry binding;
    unsigned matches = 0;
    for (const auto& entry : gAiNativeOwnership.Session(call.sessionId)) {
        if (entry.partId == request.partId) { binding = entry; ++matches; }
    }
    if (matches != 1 || std::find(session->second.ownershipTokens.begin(),
        session->second.ownershipTokens.end(), binding.token) == session->second.ownershipTokens.end())
        return IsekaiAiNativeDraftRejected(call, "editor_property_owned_target_missing", "The selected part must have one current Session ownership binding.");
    const auto entity = ResolveAiNativeOwnedEntity(binding.token);
    if (!entity.IsValid() || !gAiNativeOwnership.Matches(binding.token,
        {entity.id, entity.generation}, binding.revision))
        return IsekaiAiNativeDraftRejected(call, "editor_property_owned_target_missing", "The selected owned native entity is no longer alive.");
    std::ostringstream bindingText;
    bindingText << binding.token << ':' << entity.id << ':' << entity.generation << ':' << binding.revision;
    const std::string liveBinding = bindingText.str();
    if (!ValidateTarget(request, gAiNativeDocumentRevision, binding.partId, liveBinding, error))
        return IsekaiAiNativeDraftRejected(call, error, "No mutation performed; refresh the current Draft inspection before editing.");
    const auto* transform = gGameWorld.GetTransform(entity);
    const auto* current = gGameWorld.GetPointLight(entity);
    if (!transform || !current)
        return IsekaiAiNativeDraftRejected(call, "editor_property_point_light_required", "The current owned entity must contain a real native PointLight and Transform.");
    const EcsPointLightComponent before = *current;
    EcsPointLightComponent after = before;
    after.color = request.colorLinear;
    after.radius = request.radiusMeters;
    after.intensity = request.intensityRelative;
    after.enabled = request.enabled;
    after.castShadows = request.castShadows;
    const bool changed = before.color.x != after.color.x || before.color.y != after.color.y ||
        before.color.z != after.color.z || before.radius != after.radius || before.intensity != after.intensity ||
        before.enabled != after.enabled || before.castShadows != after.castShadows;

    auto resultForCurrent = [&](bool mutated) {
        AiNativeAdapterCallResult result;
        result.status = AiNativeAdapterCallStatus::Completed;
        result.requestId = call.requestId;
        result.projectRuntimeMutated = mutated;
        result.productionContentMutated = false;
        std::ostringstream out;
        out << std::setprecision(9) << "{\"schema\":\"ai.native.editor_point_light_edit_result.v1\",\"sessionId\":\"" << AiBridgeEscapeJson(call.sessionId)
            << "\",\"partId\":\"" << AiBridgeEscapeJson(binding.partId)
            << "\",\"bindingIdentity\":\"" << liveBinding << "\",\"ownershipToken\":" << binding.token
            << ",\"entityId\":" << entity.id << ",\"entityGeneration\":" << entity.generation
            << ",\"documentRevision\":" << gAiNativeDocumentRevision
            << ",\"changed\":" << (mutated ? "true" : "false")
            << ",\"patchSameEntity\":true,\"undoRedoRebuildsEntity\":true"
            << ",\"fixtureCacheJournalCovered\":false,\"geometryMutated\":false"
            << ",\"productionContentMutated\":false,\"productionSaveInvoked\":false,\"actorPlaytestAuthorized\":false"
            << ",\"renderedVerificationPending\":true,\"beforePointLight\":{\"colorLinear\":["
            << before.color.x << ',' << before.color.y << ',' << before.color.z
            << "],\"radiusMeters\":" << before.radius << ",\"intensityRelative\":" << before.intensity
            << ",\"enabled\":" << (before.enabled ? "true" : "false")
            << ",\"castShadows\":" << (before.castShadows ? "true" : "false") << '}';
        AppendAiNativeAppearanceReadback(out, entity);
        out << '}';
        result.outputJson = out.str();
        return result;
    };
    if (!changed) return resultForCurrent(false);
    const auto* journal = gAiRuntimeHost.IsEnabled() ? gAiRuntimeHost.GetNativeDataJournal() : nullptr;
    if (!journal || !journal->IsEnabled())
        return IsekaiAiNativeDraftRejected(call, "editor_property_change_recording_required", "No mutation performed; the shared native Host Journal must be enabled for a real property write.");
    for (const auto* field : {"color.x", "color.y", "color.z", "radius", "intensity", "enabled", "castShadows"}) {
        AiDataChangeQuery coverage;
        coverage.provider = "EcsWorld"; coverage.domain = "ECS.PointLight";
        coverage.field = field; coverage.limit = 1;
        if (journal->Query(coverage).status == "uncovered")
            return IsekaiAiNativeDraftRejected(call, "editor_property_change_recording_required", "No mutation performed; all authoritative PointLight fields must be registered with the shared native Journal.");
    }

    // Cache generation happens entirely in the proposed component. A failed
    // current-geometry validation or bake cannot change history or live state.
    if (after.fixtureVolume.enabled) {
        std::vector<AiNativeDiffuseBounce::Surface> surfaces;
        if (!GatherCurrentRoomBounceSurfaces(after.fixtureVolume, surfaces) ||
            !AiNativeRoomBounceBinding::Store(after.fixtureVolume, transform->position,
                after.color, after.intensity, after.radius, surfaces))
            return IsekaiAiNativeDraftRejected(call, "editor_property_fixture_rebake_failed", "No mutation performed; current native room geometry cannot produce a valid fixture bounce cache.");
    }
    if (after.enabled && after.castShadows && !after.fixtureVolume.enabled)
        return IsekaiAiNativeDraftRejected(call, "editor_property_fixture_shadow_binding_required", "Native fixture shadow casting requires an existing architectural fixture binding.");
    unsigned shadowCount = after.enabled && after.castShadows && after.fixtureVolume.enabled ? 1u : 0u;
    for (const auto other : gGameWorld.QueryPointLightEntities()) {
        if (other.id == entity.id && other.generation == entity.generation) continue;
        const auto* light = gGameWorld.GetPointLight(other);
        if (light && light->enabled && light->castShadows && light->fixtureVolume.enabled) ++shadowCount;
    }
    if (shadowCount > kMaxFixtureShadowLights)
        return IsekaiAiNativeDraftRejected(call, "editor_property_shadow_budget_exceeded", "No mutation performed; at most two enabled fixture shadow lights are supported.");
    if (shadowCount && (!GetEnvironmentFlag(L"DX12_AI_NATIVE_FIXTURE_LIGHTING", false) || !DebugSetting_Shadows()))
        return IsekaiAiNativeDraftRejected(call, "editor_property_mesh_shadows_disabled", "No mutation performed; the native fixture shadow renderer must be enabled.");

    // A direct Adapter call has no Bridge scope. Use its real request metadata
    // without inventing a request or replacing the trusted numeric Host session.
    // Preserve an enclosing operation/cause link, and reject uncapturable lineage
    // before history or any authoritative component write.
    AiDataChangeContext dataContext = BuildEditorDataWriteContext("Editor.SessionPointLight", "setPointLight");
    dataContext.requestId = call.requestId;
    dataContext.correlationId = call.correlationId;
    for (const auto* metadata : {&dataContext.stage, &dataContext.source, &dataContext.sourceDomain,
        &dataContext.unit, &dataContext.requestId, &dataContext.correlationId, &dataContext.operationId,
        &dataContext.operation, &dataContext.causeKind}) {
        if (!AiDataChangeJournal::MetadataCapturable(*metadata))
            return IsekaiAiNativeDraftRejected(call, "editor_property_trace_metadata_invalid", "No mutation performed; the real write context must fit the native Journal metadata contract.");
    }

    // Preserve the existing single Editor history and native Journal. Undo and
    // Redo retain their documented full-document rebuild semantics.
    const auto oldUndoCount = gEditorUndoStack.size();
    const bool undoFrontWillBeEvicted = oldUndoCount >= 64;
    EditorLevelDocument evictedUndo;
    if (undoFrontWillBeEvicted) evictedUndo = gEditorUndoStack.front();
    auto oldRedo = std::move(gEditorRedoStack);
    const auto oldRevision = gAiNativeDocumentRevision;
    const auto oldLifecycle = gAiNativeEditorLifecycleEvents;
    const bool wasOwnedMutation = gAiNativeOwnedMutation;
    gAiNativeOwnedMutation = true;
    PushEditorUndoSnapshot("ai-native-point-light-parameters");
    gAiNativeOwnedMutation = wasOwnedMutation;
    const EcsWorld::DataChangeScope dataScope(gGameWorld, dataContext);
    if (!gGameWorld.SetPointLightParameters(entity, after)) {
        gEditorUndoStack.pop_back();
        if (undoFrontWillBeEvicted) gEditorUndoStack.insert(gEditorUndoStack.begin(), std::move(evictedUndo));
        gEditorRedoStack = std::move(oldRedo);
        gAiNativeDocumentRevision = oldRevision;
        gAiNativeEditorLifecycleEvents = oldLifecycle;
        return IsekaiAiNativeDraftRejected(call, "editor_property_native_write_rejected", "No mutation performed; the native setter rejected the current entity.");
    }
    // The setter deliberately covers only the seven public scalar fields.
    // Replacing the prevalidated derived cache is not advertised as Journal
    // coverage for fixtureVolume, irradiance or GPU execution.
    gGameWorld.GetPointLight(entity)->fixtureVolume = after.fixtureVolume;
    ResetEditorMergedUpdateUndoState();
    MarkEditorLevelDirty();
    ++gAiNativeDocumentRevision;
    RecordAiNativeEditorLifecycle("point-light-parameters-applied");
    return resultForCurrent(true);
}
