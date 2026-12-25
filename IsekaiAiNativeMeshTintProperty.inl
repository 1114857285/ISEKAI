// Optional thin engine binding; shared SDK owns the input contract. A tint is
// a linear RGB multiplier, never a replacement for every material in a GLB.
#if defined(AI_NATIVE_EDITOR_MESH_TINT_VERSION) && AI_NATIVE_EDITOR_MESH_TINT_VERSION >= 1 && \
    defined(AI_NATIVE_GLTF_INSTANCE_TINT_VERSION) && AI_NATIVE_GLTF_INSTANCE_TINT_VERSION >= 1 && \
    defined(AI_NATIVE_CONSTRUCTION_FINISH_BINDING_VERSION) && AI_NATIVE_CONSTRUCTION_FINISH_BINDING_VERSION >= 1
#define ISEKAI_AI_NATIVE_MESH_TINT_BOUND 1

static AiNativeAdapterCallResult InvokeIsekaiAiNativeMeshTintProperty(const AiNativeAdapterCall& call) {
    using namespace AiNativeEditorProperty;
    MeshTintRequest request;std::string error;
    if(call.capabilityVersion!=MeshTintCapabilityVersion || call.method!=MeshTintMethod)
        return IsekaiAiNativeDraftRejected(call,"editor_property_mesh_tint_version_required","Use the explicitly bound shared 1.2.0 setMeshTint method.");
    if(!ParseMeshTint(call.payloadJson,request,error))
        return IsekaiAiNativeDraftRejected(call,error,"Shared tint input rejected; no mutation performed.");
    if(call.requestedAccess!=AiNativeAdapterAccessClass::SessionDraft)
        return IsekaiAiNativeDraftRejected(call,"session_draft_access_required","Only owned temporary Session Draft instances are editable.");
    if(!IsAiNativeConstructionHostEnabled() || IsAiNativeTestWorldEnabled())
        return IsekaiAiNativeDraftRejected(call,"construction_host_required","Use the isolated Construction Host.");
    const auto session=gIsekaiAiNativeDraftSessions.find(call.sessionId);
    if(call.sessionId.empty() || session==gIsekaiAiNativeDraftSessions.end())
        return IsekaiAiNativeDraftRejected(call,"session_not_found","A live owned Session Draft is required.");
    if(gIsekaiAiNativeDraftSessions.size()!=1 || gAiNativeExternalEditorChanges)
        return IsekaiAiNativeDraftRejected(call,"session_history_scope_conflict","Shared or externally changed Editor history cannot be edited through this Session.");
    AiNativeSessionIdentityLedger::Entry binding;unsigned matches=0;
    for(const auto& entry:gAiNativeOwnership.Session(call.sessionId))
        if(entry.partId==request.partId) {binding=entry;++matches;}
    if(matches!=1 || std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),binding.token)==session->second.ownershipTokens.end())
        return IsekaiAiNativeDraftRejected(call,"editor_property_owned_target_missing","One current owned target binding is required.");
    const auto entity=ResolveAiNativeOwnedEntity(binding.token);
    if(!entity.IsValid() || !gAiNativeOwnership.Matches(binding.token,{entity.id,entity.generation},binding.revision))
        return IsekaiAiNativeDraftRejected(call,"editor_property_owned_target_missing","The target binding is no longer alive.");
    const AiConstructionResolvedPart* part=nullptr;matches=0;
    for(const auto& item:session->second.semanticParts) if(item.ownershipToken==binding.token) {part=&item.part;++matches;}
    if(matches!=1 || !part || part->partId!=binding.partId || part->primitiveKind!="static_mesh" ||
        part->architecturalFinish.sourcePartId.empty() || part->collisionPolicy!="none")
        return IsekaiAiNativeDraftRejected(call,"editor_property_mesh_finish_required","Only an explicitly compiler-bound architectural GLB finish is editable; no role/name inference.");
    std::ostringstream identity;identity<<binding.token<<':'<<entity.id<<':'<<entity.generation<<':'<<binding.revision;
    const auto liveBinding=identity.str();
    if(!ValidateMeshTintTarget(request,gAiNativeDocumentRevision,binding.partId,liveBinding,part->architecturalFinish.surface,error))
        return IsekaiAiNativeDraftRejected(call,error,"Refresh Draft inspection before editing; no mutation performed.");
    unsigned sourceMatches=0;
    for(const auto& source:session->second.semanticParts)
        if(source.part.partId==part->architecturalFinish.sourcePartId && ResolveAiNativeOwnedEntity(source.ownershipToken).IsValid()) ++sourceMatches;
    const auto* parent=gGameWorld.GetParent(entity);
    if(sourceMatches!=1 || (parent && parent->parent.IsValid()))
        return IsekaiAiNativeDraftRejected(call,"editor_property_mesh_finish_source_unavailable","The declared source must still be alive in this Session; parented meshes are unsupported.");
    IsekaiAiNativeMeshTintState before;
    if(!ReadAiNativeStaticMeshTint(entity,*part,before,error))
        return IsekaiAiNativeDraftRejected(call,error,"Actual loaded instance identity could not be verified; no proxy fallback.");
    auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(part->mesh.path));
    GltfPreviewModelBounds raw,draw;
    if(!slot || !slot->renderer || !slot->renderer->GetStaticDrawLocalBounds(draw,error) ||
        !slot->renderer->GetModelBounds(raw) || !raw.valid ||
        !IsekaiAiNativeFloat3NearlyEqual(raw.min,part->mesh.boundsMin) ||
        !IsekaiAiNativeFloat3NearlyEqual(raw.max,part->mesh.boundsMax))
        return IsekaiAiNativeDraftRejected(call,"editor_property_mesh_draw_source_invalid","Static draw inputs must match the admitted GLB before tinting.");
    const IsekaiAiNativeMeshTintState candidate{request.enabled,request.tintLinear,part->mesh.sha256};
    const bool changed=before.enabled!=candidate.enabled || before.tintLinear.x!=candidate.tintLinear.x ||
        before.tintLinear.y!=candidate.tintLinear.y || before.tintLinear.z!=candidate.tintLinear.z;
    bool recorded=false;uint64_t journalEpoch=0,firstSequence=0,lastSequence=0;
    auto resultForCurrent=[&]() {
        AiNativeAdapterCallResult result;result.status=AiNativeAdapterCallStatus::Completed;result.requestId=call.requestId;
        result.projectRuntimeMutated=changed;result.productionContentMutated=false;
        std::ostringstream out;out<<std::setprecision(9)
            <<"{\"schema\":\"ai.native.editor_mesh_tint_result.v1\",\"sessionId\":\""<<AiBridgeEscapeJson(call.sessionId)
            <<"\",\"partId\":\""<<AiBridgeEscapeJson(binding.partId)<<"\",\"bindingIdentity\":\""<<liveBinding
            <<"\",\"documentRevision\":"<<gAiNativeDocumentRevision<<",\"changed\":"<<(changed?"true":"false")
            <<",\"patchSameEntity\":true,\"undoRedoRebuildsEntity\":true,\"sharedAssetMutated\":false,\"alphaMutated\":false"
            <<",\"geometryMutated\":false,\"productionSaveInvoked\":false,\"productionContentMutated\":false"
            <<",\"actorPlaytestAuthorized\":false,\"renderedVerificationPending\":true"
            <<",\"derivedLightingUpdated\":false,\"historyTintJournalCovered\":false"
            <<",\"writeJournalRecorded\":"<<(recorded?"true":"false")<<",\"journalEpoch\":"<<journalEpoch
            <<",\"firstSequence\":"<<firstSequence<<",\"lastSequence\":"<<lastSequence;
        AppendAiNativeStaticMeshTintReadback(out,entity,part);out<<'}';result.outputJson=out.str();return result;
    };
    if(!changed) return resultForCurrent();
    auto* journal=gAiRuntimeHost.IsEnabled()?gAiRuntimeHost.GetNativeDataJournal():nullptr;
    if(!journal || !journal->IsEnabled())
        return IsekaiAiNativeDraftRejected(call,"editor_property_change_recording_required","The actual native Journal must be enabled before a tint edit.");
    const char* fields[]={"enabled","tintLinear.x","tintLinear.y","tintLinear.z"};
    AiDataChangeQuery coverage;coverage.provider="Editor";coverage.domain="Editor.GltfInstanceTint";coverage.field=fields[0];coverage.limit=1;
    if(journal->Query(coverage).status=="uncovered" && !journal->RegisterProvider({coverage.provider,coverage.domain,
        "setMeshTint same-entity writer only; history rebuild/cleanup/materials/GPU pixels uncovered",{fields[0],fields[1],fields[2],fields[3]}}))
        return IsekaiAiNativeDraftRejected(call,"editor_property_change_recording_required","Tint Journal registration failed; the provider budget is not enlarged.");
    for(const auto* field:fields) {coverage.field=field;if(journal->Query(coverage).status=="uncovered")
        return IsekaiAiNativeDraftRejected(call,"editor_property_change_recording_required","All four actual tint fields require coverage.");}
    journalEpoch=journal->Query(coverage).epoch;
    auto context=BuildEditorDataWriteContext("Editor.SessionMeshTint","setMeshTint");
    context.provider=coverage.provider;context.domain=coverage.domain;context.objectId=liveBinding;
    context.requestId=call.requestId;context.correlationId=call.correlationId;context.unit="linear_rgb_multiplier";
    for(const auto* text:{&context.provider,&context.domain,&context.objectId,&context.stage,&context.source,&context.sourceDomain,
        &context.unit,&context.requestId,&context.correlationId,&context.operationId,&context.operation,&context.causeKind})
        if(!AiDataChangeJournal::MetadataCapturable(*text))
            return IsekaiAiNativeDraftRejected(call,"editor_property_trace_metadata_invalid","Native write context exceeds the Journal contract.");
    auto oldUndo=gEditorUndoStack;auto oldRedo=gEditorRedoStack;auto oldLifecycle=gAiNativeEditorLifecycleEvents;
    const auto oldRevision=gAiNativeDocumentRevision;const bool wasOwned=gAiNativeOwnedMutation;
    auto restoreHistory=[&]() {gEditorUndoStack=std::move(oldUndo);gEditorRedoStack=std::move(oldRedo);
        gAiNativeEditorLifecycleEvents=std::move(oldLifecycle);gAiNativeDocumentRevision=oldRevision;gAiNativeOwnedMutation=wasOwned;};
    try {gAiNativeOwnedMutation=true;PushEditorUndoSnapshot("ai-native-mesh-tint");gAiNativeOwnedMutation=wasOwned;}
    catch(...) {restoreHistory();return IsekaiAiNativeDraftRejected(call,"editor_property_mesh_tint_history_prepare_failed","Complete native history capture failed; no mutation performed.");}
    if(!SetAiNativeMeshTint(entity,binding.token,binding.revision,candidate,error)) {
        restoreHistory();return IsekaiAiNativeDraftRejected(call,error,"The authoritative instance writer rejected the edit.");
    }
    const AiDataValue prior[]={AiDataValue::Bool(before.enabled),AiDataValue::Double(before.tintLinear.x),AiDataValue::Double(before.tintLinear.y),AiDataValue::Double(before.tintLinear.z)};
    const AiDataValue after[]={AiDataValue::Bool(candidate.enabled),AiDataValue::Double(candidate.tintLinear.x),AiDataValue::Double(candidate.tintLinear.y),AiDataValue::Double(candidate.tintLinear.z)};
    recorded=true;
    for(unsigned i=0;i<4;++i) {
        if(prior[i]==after[i]) continue;
        const auto row=journal->Record(context,fields[i],prior[i],after[i]);
        recorded=recorded&&row.recorded;
        if(row.recorded) {if(!firstSequence) firstSequence=row.sequence;lastSequence=row.sequence;}
    }
    // Lost capture does not undo an actual write or manufacture a successful trace.
    ResetEditorMergedUpdateUndoState();MarkEditorLevelDirty();++gAiNativeDocumentRevision;
    RecordAiNativeEditorLifecycle("mesh-tint-applied");
    return resultForCurrent();
}
#endif
