// Thin read-only native draw-input binding. The publisher owns the public
// observation schema and conservative eight-corner bounds projection.
static AiNativeSurfaceObservation::RowMatrix AiNativeSurfaceRowMatrix(const DirectX::XMFLOAT4X4& m) {
    return {{m._11,m._12,m._13,m._14,m._21,m._22,m._23,m._24,
        m._31,m._32,m._33,m._34,m._41,m._42,m._43,m._44}};
}

static void AppendAiNativeSurfaceEvidence(std::ostringstream& out,
    const AiNativeSessionIdentityLedger::Entry& binding, EcsEntity entity,
    const AiConstructionResolvedPart* resolvedPart) {
    using namespace AiNativeSurfaceObservation;
    const char* renderKind="unknown";
    const char* boundsSource="";
    const char* transformSource="";
    std::string reason;
    Bounds local, world, loadedLocal;
    DirectX::XMFLOAT4X4 matrix = {};
    uint32_t matrixVersion=0;
    bool hasLoadedLocal=false;
    const auto session=gIsekaiAiNativeDraftSessions.find(binding.sessionId);
    if(!gGameWorld.IsAlive(entity)) reason="owned_entity_not_alive";
    else if(!gAiNativeOwnership.Matches(binding.token,{entity.id,entity.generation},binding.revision) ||
        session==gIsekaiAiNativeDraftSessions.end() ||
        std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),binding.token)==session->second.ownershipTokens.end())
        reason="session_binding_mismatch";
    else {
        unsigned semanticMatches=0;
        for(const auto& item:session->second.semanticParts)
            if(item.ownershipToken==binding.token) ++semanticMatches;
        if((resolvedPart && (semanticMatches!=1 || resolvedPart->partId!=binding.partId)) ||
            (!resolvedPart && semanticMatches!=0)) reason="resolved_part_binding_mismatch";
        const auto* parent=gGameWorld.GetParent(entity);
        if(reason.empty() && parent && parent->parent.IsValid()) reason="parent_transform_unsupported";
        if(gGameWorld.GetPointLight(entity)) {
            renderKind="point_light";
            if(reason.empty()) reason="analytic_point_light_has_no_surface_bounds";
        } else if(resolvedPart && resolvedPart->primitiveKind=="static_mesh") {
            renderKind="ai_native_static_mesh";
            if(reason.empty()) {
                const auto& mesh=resolvedPart->mesh;
                auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(mesh.path));
                const auto hash=gAiNativeLoadedMeshHashes.find(mesh.path);
                const auto admitted=gAiNativeLoadedMeshBindings.find(mesh.path);
                GltfPreviewModelBounds raw, draw;
                if(!slot || !slot->renderer || !slot->asset.IsValid() ||
                    hash==gAiNativeLoadedMeshHashes.end() || hash->second!=mesh.sha256 ||
                    admitted==gAiNativeLoadedMeshBindings.end() ||
                    admitted->second.first!=slot->asset.id || admitted->second.second!=slot->renderer)
                    reason="loaded_mesh_binding_identity_mismatch";
                else if(!slot->renderer->GetStaticDrawLocalBounds(draw,reason)) {
                    if(reason.empty()) reason="static_draw_bounds_unavailable";
                } else if(!slot->renderer->GetModelBounds(raw) || !raw.valid ||
                    !IsekaiAiNativeFloat3NearlyEqual(raw.min,mesh.boundsMin) ||
                    !IsekaiAiNativeFloat3NearlyEqual(raw.max,mesh.boundsMax))
                    reason="loaded_mesh_local_bounds_mismatch";
                else if(!BuildAiNativeStaticMeshVisualWorld(entity,*resolvedPart,matrix))
                    reason="ai_visual_instance_matrix_missing";
                else {
                    local={draw.min,draw.max}; loadedLocal={raw.min,raw.max}; hasLoadedLocal=true;
                    boundsSource="native_static_mesh_draw_inputs";
                    transformSource="ai_visual_instance_builder_and_native_static_draw_items";
                }
            }
        } else {
            const auto* primitive=gGameWorld.GetPrimitiveRenderable(entity);
            if(primitive) renderKind=primitive->kind==PrimitiveMeshKind::Cube?"native_cube":"native_primitive";
            if(reason.empty()) {
                const auto* render=gGameWorld.GetLocalToWorld(entity);
                if(!primitive || primitive->kind!=PrimitiveMeshKind::Cube ||
                    gGameWorld.GetStaticMeshRenderable(entity) || gGameWorld.GetGltfRenderable(entity) ||
                    IsAiNativeRoomBounceStaticMeshProxy(entity)) reason="native_render_path_unsupported";
                else if(!render || render->dirty || render->version==0) reason="native_render_matrix_not_prepared";
                else {
                    // PrimitiveRenderer uploads a unit cube; desc.size is not a
                    // second scale. SubmitRenderScene passes this renderWorld.
                    local={{-.5f,-.5f,-.5f},{.5f,.5f,.5f}};
                    matrix=render->renderWorld; matrixVersion=render->version;
                    boundsSource="native_primitive_render_matrix";
                    transformSource="ecs_cached_render_world";
                }
            }
        }
    }
    if(reason.empty()) {
        const auto error=TransformLoadedLocalBounds(local,AiNativeSurfaceRowMatrix(matrix),world);
        if(error!=Error::None) reason=ErrorCode(error);
    }
    const auto previousPrecision=out.precision(std::numeric_limits<float>::max_digits10);
    out<<",\"surfaceEvidence\":{\"schema\":\"ai.native.editor_surface_evidence.v1\",\"renderKind\":\""<<renderKind
        <<"\",\"worldBounds\":{\"status\":\""<<(reason.empty()?"available":"unavailable")<<'"';
    if(!reason.empty()) out<<",\"reason\":\""<<AiBridgeEscapeJson(reason)<<'"';
    else {
        out<<",\"min\":"; AiBridgeAppendFloat3(out,world.minimum);
        out<<",\"max\":"; AiBridgeAppendFloat3(out,world.maximum);
        out<<",\"source\":\""<<boundsSource<<'"';
    }
    out<<"},\"pixelVerified\":false";
    if(reason.empty()) {
        out<<",\"boundsInterpretation\":\""<<BoundsSource<<"\",\"transformSource\":\""<<transformSource
            <<"\",\"matrixVersion\":"<<matrixVersion<<",\"localBounds\":{\"min\":";
        AiBridgeAppendFloat3(out,local.minimum); out<<",\"max\":"; AiBridgeAppendFloat3(out,local.maximum); out<<'}';
        if(hasLoadedLocal) {
            out<<",\"loadedLocalBounds\":{\"min\":"; AiBridgeAppendFloat3(out,loadedLocal.minimum);
            out<<",\"max\":"; AiBridgeAppendFloat3(out,loadedLocal.maximum); out<<'}';
        }
        out<<",\"actualWorldRowMajor\":[";
        const auto scalars=AiNativeSurfaceRowMatrix(matrix);
        for(size_t i=0;i<scalars.size();++i){if(i)out<<',';out<<scalars[i];}
        out<<']';
    }
    out<<'}';
    out.precision(previousPrecision);
    AppendAiNativeStaticMeshTintReadback(out,entity,resolvedPart);
}

static void AppendAiNativeResolvedPartIntent(std::ostringstream& out,const AiConstructionResolvedPart* part) {
    const bool hasRole=part && !part->semanticRole.empty();
    out<<",\"semanticRole\":\""<<AiBridgeEscapeJson(hasRole?part->semanticRole:"unknown")
        <<"\",\"roleSource\":\""<<(hasRole?"native_resolved_plan_intent":"unknown")<<'"';
    if(!part) return;
#if defined(AI_NATIVE_CONSTRUCTION_FINISH_BINDING_VERSION) && AI_NATIVE_CONSTRUCTION_FINISH_BINDING_VERSION >= 1
    // Compiler-validated provenance, not current pixel attribution or a grant
    // to edit GLB materials. Older installed SDKs deliberately omit the field.
    if(!part->architecturalFinish.surface.empty())
        out<<",\"architecturalFinish\":{\"surface\":\""<<AiBridgeEscapeJson(part->architecturalFinish.surface)
            <<"\",\"sourcePartId\":\""<<AiBridgeEscapeJson(part->architecturalFinish.sourcePartId)
            <<"\",\"source\":\"native_validated_finish_binding\"}";
#endif
    out<<",\"anchorPartId\":\""<<AiBridgeEscapeJson(part->anchorPartId)
        <<"\",\"relation\":\""<<AiBridgeEscapeJson(part->relation)
        <<"\",\"sourceAuthorFields\":{\"source\":\"native_resolved_plan_intent\",\"colorRole\":\""<<AiBridgeEscapeJson(part->colorRole)
        <<"\",\"collisionPolicy\":\""<<AiBridgeEscapeJson(part->collisionPolicy)
        <<"\",\"relationSatisfied\":"<<(part->relationSatisfied?"true":"false")<<'}';
}
