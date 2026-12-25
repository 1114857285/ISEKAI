// Generated from the publisher JSON profile catalog. Do not edit.
bool AiNativeResolveOfficialStableProfile(const std::string& profileId, const std::string& profileVersion, AiNativeStableProfileDefinition& outProfile) {
    outProfile = {};
    if (profileId == "ai.native.foundation.stable" && profileVersion == "1.3.0") {
        outProfile.profileId = profileId; outProfile.version = profileVersion;
        outProfile.maturity = "stable";
        outProfile.capabilities.push_back(Capability("world.query.readonly", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "getLatestSnapshot" }));
        outProfile.capabilities.push_back(Capability("spatial.authoring.preview", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "fitSpanBetweenPoints" }));
        return true;
    }
    if (profileId == "ai.native.visible-construction.stable" && profileVersion == "1.4.0") {
        outProfile.profileId = profileId; outProfile.version = profileVersion;
        outProfile.maturity = "stable";
        outProfile.requiredRuntimeSemantics.push_back("authored_game_suppressed");
        outProfile.requiredRuntimeSemantics.push_back("boundary_ring_ordered_and_closed");
        outProfile.requiredRuntimeSemantics.push_back("calibration_bounded_connections");
        outProfile.requiredRuntimeSemantics.push_back("independent_construction_host");
        outProfile.requiredRuntimeSemantics.push_back("one_whole_walkable_topology");
        outProfile.requiredRuntimeSemantics.push_back("portal_bound_boundary_openings");
        outProfile.requiredRuntimeSemantics.push_back("runtime_boundary_physics_coverage");
        outProfile.requiredRuntimeSemantics.push_back("runtime_topology_before_playtest");
        outProfile.requiredRuntimeSemantics.push_back("topology_gate_before_playtest");
        outProfile.requiredRuntimeSemantics.push_back("union_derived_closed_boundary");
        outProfile.requiredRuntimeSemantics.push_back("visible_runtime_editor_construction");
        outProfile.requiredRuntimeSemantics.push_back("visual_semantic_overlay_bound");
        outProfile.capabilities.push_back(Capability("world.query.readonly", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "getLatestSnapshot" }));
        outProfile.capabilities.push_back(Capability("spatial.authoring.preview", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "fitSpanBetweenPoints" }));
        outProfile.capabilities.push_back(Capability("session.editor.draft", "1.2.0", AiNativeAdapterAccessClass::SessionDraft, { "placeTemporaryBox", "applyConstructionPlan", "clearSessionDrafts" }));
        return true;
    }
    if (profileId == "ai.native.map-design-react.stable" && profileVersion == "1.4.0") {
        outProfile.profileId = profileId; outProfile.version = profileVersion;
        outProfile.maturity = "stable-contract";
        outProfile.requiredRuntimeSemantics.push_back("actual_composite_pass_disclosure");
        outProfile.requiredRuntimeSemantics.push_back("authored_game_suppressed");
        outProfile.requiredRuntimeSemantics.push_back("boundary_ring_ordered_and_closed");
        outProfile.requiredRuntimeSemantics.push_back("calibration_bounded_connections");
        outProfile.requiredRuntimeSemantics.push_back("explicit_capture_layer");
        outProfile.requiredRuntimeSemantics.push_back("explicit_evidence_purpose");
        outProfile.requiredRuntimeSemantics.push_back("gameplay_test_worker_handoff");
        outProfile.requiredRuntimeSemantics.push_back("independent_construction_host");
        outProfile.requiredRuntimeSemantics.push_back("one_whole_walkable_topology");
        outProfile.requiredRuntimeSemantics.push_back("portal_bound_boundary_openings");
        outProfile.requiredRuntimeSemantics.push_back("purpose_layer_fail_closed");
        outProfile.requiredRuntimeSemantics.push_back("runtime_boundary_physics_coverage");
        outProfile.requiredRuntimeSemantics.push_back("runtime_topology_before_playtest");
        outProfile.requiredRuntimeSemantics.push_back("topology_gate_before_playtest");
        outProfile.requiredRuntimeSemantics.push_back("union_derived_closed_boundary");
        outProfile.requiredRuntimeSemantics.push_back("visible_runtime_editor_construction");
        outProfile.requiredRuntimeSemantics.push_back("visual_semantic_overlay_bound");
        outProfile.capabilities.push_back(Capability("world.query.readonly", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "getLatestSnapshot" }));
        outProfile.capabilities.push_back(Capability("physics.probe.readonly", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "raycast", "capsuleSweep" }));
        outProfile.capabilities.push_back(Capability("frame.capture.readonly", "1.1.0", AiNativeAdapterAccessClass::CaptureOnly, { "captureFullFrame" }));
        outProfile.capabilities.push_back(Capability("session.editor.draft", "1.2.0", AiNativeAdapterAccessClass::SessionDraft, { "placeTemporaryBox", "applyConstructionPlan", "clearSessionDrafts" }));
        outProfile.capabilities.push_back(Capability("player.control.session", "1.0.0", AiNativeAdapterAccessClass::SessionDraft, { "moveTo", "stop" }));
        outProfile.capabilities.push_back(Capability("spatial.authoring.preview", "1.0.0", AiNativeAdapterAccessClass::ReadOnly, { "fitSpanBetweenPoints" }));
        return true;
    }
    return false;
}
