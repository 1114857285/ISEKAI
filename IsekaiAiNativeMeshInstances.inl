// Thin engine binding for publisher static_mesh.v1. No layout or asset-design policy.
// ECS retains only the editor/collision proxy; visuals use shared renderer assets.
static ID3D12GraphicsCommandList* gAiNativeConstructionCommandList = nullptr;
static std::map<std::string,std::string> gAiNativeLoadedMeshHashes;
// Admission identity of the actual loaded renderer slot, never an asset-name guess.
static std::map<std::string,std::pair<uint32_t,GltfPreviewRenderer*>> gAiNativeLoadedMeshBindings;
static std::vector<std::pair<EcsEntity,AiConstructionResolvedPart>> gAiNativeTestWorldMeshes;

static bool PrepareAiNativeMesh(const AiConstructionResolvedPart& part, std::string& error) {
	if (part.primitiveKind != "static_mesh") return true;
	const auto& mesh=part.mesh;
	std::string actual;
	const bool hashed=AiRuntimeComputeEvidenceFileSha256(mesh.path,actual);
	std::transform(actual.begin(),actual.end(),actual.begin(),[](unsigned char c){return char(std::tolower(c));});
	if (!hashed || actual!=mesh.sha256) {
		error="mesh_file_hash_mismatch: "+mesh.path; return false;
	}
	const auto cached=gAiNativeLoadedMeshHashes.find(mesh.path);
	if(cached!=gAiNativeLoadedMeshHashes.end() && cached->second!=actual) {
		error="mesh_cache_identity_changed: restart owned Host for new asset version"; return false;
	}
	// Exact lookup only: legacy ResolveEditorGltfModelSlot falls back to a character.
	if (!EnsureEditorModelAssetLoaded(gAiNativeConstructionCommandList,mesh.path)) {
		error="mesh_load_failed: "+mesh.path; return false;
	}
	auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(mesh.path));
	GltfPreviewModelBounds bounds;
	if(!slot || !slot->renderer || !slot->asset.IsValid() || !slot->renderer->GetModelBounds(bounds) || !bounds.valid ||
		!IsekaiAiNativeFloat3NearlyEqual(bounds.min,mesh.boundsMin) || !IsekaiAiNativeFloat3NearlyEqual(bounds.max,mesh.boundsMax)) {
		error="mesh_runtime_bounds_mismatch: "+mesh.assetId; return false;
	}
	if(slot->renderer->GetRuntimeAnimationClipCount()!=0) {
		error="mesh_static_asset_required: "+mesh.assetId; return false;
	}
	gAiNativeLoadedMeshHashes[mesh.path]=actual;
	gAiNativeLoadedMeshBindings[mesh.path]={slot->asset.id,slot->renderer};
	return true;
}

// The inspection binding consumes this exact instance matrix too. Preserve the
// native visual path's declared-center pivot, Euler rotation and no proxy scale.
static bool BuildAiNativeStaticMeshVisualWorld(EcsEntity entity,const AiConstructionResolvedPart& part,
	DirectX::XMFLOAT4X4& outWorld) {
	using namespace DirectX;
	const auto* t=entity.IsValid()?gGameWorld.GetTransform(entity):nullptr;
	if(!t) return false;
	const auto& mesh=part.mesh;
	const XMFLOAT3 center={(mesh.boundsMin.x+mesh.boundsMax.x)*.5f,(mesh.boundsMin.y+mesh.boundsMax.y)*.5f,(mesh.boundsMin.z+mesh.boundsMax.z)*.5f};
	XMStoreFloat4x4(&outWorld,XMMatrixTranslation(-center.x,-center.y,-center.z)*
		XMMatrixRotationRollPitchYaw(t->rotationEulerRadians.x,t->rotationEulerRadians.y,t->rotationEulerRadians.z)*
		XMMatrixTranslation(t->position.x,t->position.y,t->position.z));
	return true;
}

static bool ValidateAiNativeMeshTintHistorySource(uint64_t token,const IsekaiAiNativeMeshTintState& state,std::string& error) {
	if(!AiNativeMeshTintStateValid(state)) {error="mesh_tint_history_state_invalid";return false;}
	if(!state.enabled) return true;
	const auto* owner=gAiNativeOwnership.Find(token);
	if(!owner) {error="mesh_tint_history_owner_missing";return false;}
	const auto session=gIsekaiAiNativeDraftSessions.find(owner->sessionId);
	if(session==gIsekaiAiNativeDraftSessions.end() ||
		std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),token)==session->second.ownershipTokens.end()) {
		error="mesh_tint_history_session_missing";return false;
	}
	unsigned matches=0;
	for(const auto& item:session->second.semanticParts) if(item.ownershipToken==token) {
		++matches;
		if(item.part.partId!=owner->partId || item.part.primitiveKind!="static_mesh" || item.part.mesh.sha256!=state.meshSha256) {
			error="mesh_tint_history_mesh_identity_mismatch";return false;
		}
	}
	if(matches!=1) {error="mesh_tint_history_mesh_identity_mismatch";return false;}
	return true;
}

static bool ReadAiNativeStaticMeshTint(EcsEntity entity,const AiConstructionResolvedPart& part,
	IsekaiAiNativeMeshTintState& state,std::string& error) {
	error.clear();state={};
	const auto* owner=gAiNativeOwnership.FindEntity({entity.id,entity.generation});
	if(!owner || part.primitiveKind!="static_mesh" || owner->partId!=part.partId) {
		error="mesh_tint_owned_mesh_required";return false;
	}
	const auto session=gIsekaiAiNativeDraftSessions.find(owner->sessionId);
	if(session==gIsekaiAiNativeDraftSessions.end() ||
		std::find(session->second.ownershipTokens.begin(),session->second.ownershipTokens.end(),owner->token)==session->second.ownershipTokens.end()) {
		error="mesh_tint_session_binding_mismatch";return false;
	}
	unsigned matches=0;
	for(const auto& item:session->second.semanticParts) if(item.ownershipToken==owner->token) {
		++matches;
		if(item.part.partId!=part.partId || item.part.primitiveKind!="static_mesh" || item.part.mesh.path!=part.mesh.path || item.part.mesh.sha256!=part.mesh.sha256) {
			error="mesh_tint_resolved_part_binding_mismatch";return false;
		}
	}
	if(matches!=1) {error="mesh_tint_resolved_part_binding_mismatch";return false;}
	const auto hash=gAiNativeLoadedMeshHashes.find(part.mesh.path);
	const auto admitted=gAiNativeLoadedMeshBindings.find(part.mesh.path);
	auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(part.mesh.path));
	if(!slot || !slot->renderer || !slot->renderer->IsReady() || !slot->asset.IsValid() ||
		hash==gAiNativeLoadedMeshHashes.end() || hash->second!=part.mesh.sha256 ||
		admitted==gAiNativeLoadedMeshBindings.end() || admitted->second.first!=slot->asset.id || admitted->second.second!=slot->renderer) {
		error="mesh_tint_loaded_mesh_identity_mismatch";return false;
	}
	return ReadAiNativeMeshTint(entity,owner->token,part.mesh.sha256,state,error);
}

static void AppendAiNativeStaticMeshTintReadback(std::ostringstream& out,EcsEntity entity,
	const AiConstructionResolvedPart* part) {
	if(!part || part->primitiveKind!="static_mesh") return;
	IsekaiAiNativeMeshTintState state;std::string error;
	const bool available=ReadAiNativeStaticMeshTint(entity,*part,state,error);
	out<<",\"actualMeshTint\":{\"status\":\""<<(available?"available":"unavailable")
		<<"\",\"source\":\"native_instance_tint_state\",\"pixelVerified\":false,\"renderSubmissionSupported\":";
#if defined(AI_NATIVE_GLTF_INSTANCE_TINT_VERSION) && AI_NATIVE_GLTF_INSTANCE_TINT_VERSION >= 1
	out<<"true";
#else
	out<<"false";
#endif
	if(available) {
		const auto precision=out.precision(std::numeric_limits<float>::max_digits10);
		out<<",\"enabled\":"<<(state.enabled?"true":"false")<<",\"tintLinear\":["
			<<state.tintLinear.x<<','<<state.tintLinear.y<<','<<state.tintLinear.z
			<<"],\"meshSha256\":\""<<AiBridgeEscapeJson(state.meshSha256)<<'"';
		out.precision(precision);
	} else out<<",\"reason\":\""<<AiBridgeEscapeJson(error)<<'"';
	out<<'}';
}

static void SubmitAiNativeStaticMeshInstance(EcsEntity entity,const AiConstructionResolvedPart& part) {
	using namespace DirectX;
		XMFLOAT4X4 world = {};
		if(!BuildAiNativeStaticMeshVisualWorld(entity,part,world)) return;
		const auto& mesh=part.mesh;
		auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(mesh.path));
		if(!slot || !slot->renderer || !slot->renderer->IsReady()) return;
		auto& submissions=gRenderScene.GetMutableFrameSubmissions();
		submissions.erase(std::remove_if(submissions.begin(),submissions.end(),[&](const RenderSubmission& s){return s.ownerEntityId==entity.id;}),submissions.end());
		IsekaiAiNativeMeshTintState tint;std::string tintError;
		if(gAiNativeOwnership.FindEntity({entity.id,entity.generation})) {
			if(!ReadAiNativeStaticMeshTint(entity,part,tint,tintError) && tintError.empty()) tintError="mesh_tint_readback_failed";
#if !defined(AI_NATIVE_GLTF_INSTANCE_TINT_VERSION) || AI_NATIVE_GLTF_INSTANCE_TINT_VERSION < 1
			if(tintError.empty() && tint.enabled) tintError="mesh_tint_render_submission_unsupported";
#endif
			if(!tintError.empty()) {
				static std::string lastTintError;
				const auto diagnostic=std::to_string(entity.id)+":"+std::to_string(entity.generation)+":"+tintError;
				if(lastTintError!=diagnostic) {std::printf("[AiNativeMeshTint] Submission rejected: %s\n",diagnostic.c_str());lastTintError=diagnostic;}
				return; // Never silently render a corrupt/mismatched override as white.
			}
		}
		GltfRenderInstanceDesc desc;
		desc.asset=slot->asset; desc.instanceKey=(uint64_t(entity.generation)<<32)|entity.id;
		desc.overrideAnimationTime=true; desc.animationTime=0;
		desc.worldTransform=world;
#if defined(AI_NATIVE_GLTF_INSTANCE_TINT_VERSION) && AI_NATIVE_GLTF_INSTANCE_TINT_VERSION >= 1
		desc.tintLinear=tint.tintLinear;
#endif
		gRenderScene.SubmitGltfPreview(desc,"AiNative.StaticMesh",entity.id);

}
static void SubmitAiNativeStaticMeshInstances() {
	for(const auto& session:gIsekaiAiNativeDraftSessions) for(const auto& item:session.second.semanticParts) {
		if(item.part.primitiveKind=="static_mesh") SubmitAiNativeStaticMeshInstance(ResolveAiNativeOwnedEntity(item.ownershipToken),item.part);
	}
	for(const auto& item:gAiNativeTestWorldMeshes) SubmitAiNativeStaticMeshInstance(item.first,item.second);
}

static void AppendAiNativeMeshEvidence(std::ostringstream& out,const AiConstructionResolvedPart& part,bool alive) {
	out << ",\"primitiveKind\":\"" << part.primitiveKind << "\"";
	if(part.primitiveKind!="static_mesh")return;
	auto* slot=FindEditorGltfModelSlotByPath(Utf8ToWideString(part.mesh.path));
	out << ",\"meshAssetId\":\"" << AiBridgeEscapeJson(part.mesh.assetId) << "\""
		<< ",\"meshSha256\":\"" << part.mesh.sha256 << "\",\"meshAssetHandle\":" << (slot?slot->asset.id:0)
		<< ",\"meshLoaded\":" << (alive&&slot&&slot->renderer&&slot->renderer->IsReady()?"true":"false")
		<< ",\"meshUnits\":\"meters\",\"meshAutoNormalized\":false,\"collisionProxy\":\"conservative_box\"";
}
