// Private kernel bridge: preserve the native structure, then reuse the SAME
// part parser/relation resolver with that structure as immutable prior anchors.
// No serialized/faked seed parts and no topology or Runtime authorization.
AiConstructionPlanCompileResult VerticalConstructionDraft(
    const JsonValue& program, const AiVerticalStructureResult& structure) {
    AiConstructionPlanCompileResult draft;
    draft.valid = true;
    GetString(program, "programId", draft.planId);
    GetFloat3(program, "origin", draft.origin);
    draft.planKind = "level_blockout";
    draft.themeId = "semantic-greybox-v1";
    draft.boundaryMode = "layered_closed_unverified";
    draft.message = "Construction only: three-dimensional topology and traversal remain unverified.";
    std::ostringstream meta; meta.precision(9);
    meta << "{\"schema\":\"ai.native.vertical_structure_evidence.v1\",\"status\":\"construction_only\","
         << "\"actorPlaytestAuthorized\":false,\"wholeMapVerified\":false,\"bindings\":[";
    for (size_t i = 0; i < structure.parts.size(); ++i) {
        const auto& p = structure.parts[i]; draft.parts.push_back(p.geometry);
        draft.verticalStructureBindings.push_back({p.geometry.partId, p.levelId, p.roomId, p.sourceId});
        if (i) meta << ',';
        // The actual native compiler restricts all these identities to ASCII.
        meta << "{\"partId\":\"" << p.geometry.partId << "\",\"levelId\":\"" << p.levelId
             << "\",\"roomId\":\"" << p.roomId << "\",\"sourceId\":\"" << p.sourceId << "\"}";
    }
    meta << "],\"openings\":[";
    for (size_t i = 0; i < structure.openings.size(); ++i) {
        const auto& o = structure.openings[i]; if (i) meta << ',';
        meta << "{\"connectionId\":\"" << o.connectionId << "\",\"roomId\":\"" << o.roomId
             << "\",\"levelId\":\"" << o.levelId << "\",\"center\":[" << o.center.x << ',' << o.center.y << ',' << o.center.z
             << "],\"size\":[" << o.size.x << ',' << o.size.y << ',' << o.size.z << "]}";
    }
    meta << "],\"terrainPortals\":[";
    for (size_t i = 0; i < structure.terrainPortals.size(); ++i) {
        const auto& p = structure.terrainPortals[i]; if (i) meta << ',';
        meta << "{\"portalId\":\"" << p.portalId << "\",\"kind\":\"terrain_threshold\",\"roomId\":\"" << p.roomId
             << "\",\"levelId\":\"" << p.levelId << "\",\"terrainSourceSha256\":\"" << p.terrainSourceSha256
             << "\",\"roadId\":\"" << p.roadId << "\",\"padId\":\"" << p.padId << "\",\"center\":["
             << p.center.x << ',' << p.center.y << ',' << p.center.z << "],\"outwardNormal\":[" << p.outwardNormal.x << ',' << p.outwardNormal.y << ',' << p.outwardNormal.z
             << "],\"width\":" << p.width << ",\"floorSupportPartIds\":[";
        for (size_t j = 0; j < p.floorSupportPartIds.size(); ++j) { if (j) meta << ','; meta << '"' << p.floorSupportPartIds[j] << '"'; }
        meta << "],\"runtimeVerified\":false,\"actorPlaytestAuthorized\":false}";
    }
    meta << "]}";
    draft.verticalStructureEvidenceJson = meta.str();
    draft.relationValidationCount = static_cast<uint32_t>(draft.parts.size());
    draft.allRelationsSatisfied = true;
    return draft;
}

AiConstructionPlanCompileResult CompileComposedStructure(
    const JsonValue& root, const AiConstructionPlanCompileOptions& options) {
    if (!options.allowUnverifiedComposedStructureDraft)
        return Reject("composed_structure_host_binding_required", "This adapter has not bound construction-only composed structures.");
    if (!options.allowUnverifiedVerticalStructureDraft)
        return Reject("vertical_structure_host_binding_required", "Composed construction also requires the native vertical Host binding.");
    if (!ModelKeys(root, {"schema", "planId", "themeId", "verticalStructure", "parts", "worldTopologyContract"}))
        return Reject("composed_structure_field_unsupported", "Only plan identity, native vertical program and relation additions are accepted; no authority or baked structure fields.");
    AiConstructionWorldTopologyReference topologyReference;std::string topologyError;
    if(!ReadWorldTopologyReference(root,topologyReference,topologyError))
        return Reject(topologyError,"World topology reference rejected before any scene placement.");
    std::string planId, themeId = "semantic-greybox-v1";
    const auto* program = root.Find("verticalStructure"); const auto* additions = root.Find("parts");
    if (!GetString(root, "planId", planId) || !GetString(root, "themeId", themeId, false) ||
        !program || program->type != JsonValue::Type::Object || !additions || additions->type != JsonValue::Type::Array ||
        additions->array.size() > kMaximumParts)
        return Reject("composed_structure_header_invalid", "Composed construction requires planId, one verticalStructure and 0..128 bounded additions.");
    for (const auto& part : additions->array) {
        if (!ModelKeys(part, {"partId", "anchorPartId", "relation", "semanticRole", "colorRole", "primitiveKind", "size",
            "collisionPolicy", "traversalRole", "offset", "rotationEulerRadians", "gap", "mesh", "architecturalFinish"}))
            return Reject("composed_structure_append_field_unsupported", "An addition contains unknown, world-position or structural-program fields.");
        std::string relation, role, traversal, collision, primitive;
        if (!GetString(part, "relation", relation) ||
            (relation != "offset_from" && relation != "support_on_top" && relation != "attach_below" &&
             relation != "attach_positive_x" && relation != "attach_negative_x" && relation != "attach_positive_z" && relation != "attach_negative_z"))
            return Reject("composed_structure_append_relation_unsupported", "Additions require an existing relative relation; no seed or structural synthesis is allowed.");
        if (!GetString(part, "semanticRole", role) || !GetString(part, "traversalRole", traversal) || !GetString(part, "collisionPolicy", collision) ||
            (role == "furnishing_obstacle" ? (traversal != "obstacle" || collision != "solid") :
             (role != "mounted_decoration" && role != "architectural_finish" && role != "environment_decoration" && role != "structural_visual") || traversal != "none" || collision != "visual_only") ||
            (role == "architectural_finish" && !part.Find("architecturalFinish")) ||
            (role == "structural_visual" && (relation != "offset_from" || !GetString(part,"primitiveKind",primitive) || primitive != "static_mesh")))
            return Reject("composed_structure_append_role_invalid", "Additions are solid furnishing obstacles or visual decorations/finishes/source-bound structural meshes, never replacements of native collision structure or walkable support.");
    }
    AiVerticalStructureResult structure;
    try { structure = CompileVerticalStructure(*program, options, options.calibratedMaximumWalkableSlopeDegrees); }
    catch (const std::runtime_error& error) { return Reject(error.what(), "Native structure rejected before any additions or placement."); }
    if (!structure.valid) return Reject(structure.errorCode, "Native structure rejected before any additions or placement.");
    auto base = VerticalConstructionDraft(*program, structure);
    base.worldTopologyContract=topologyReference;
    AiConstructionNativeFinishSources sources;
    std::vector<std::pair<float, std::string>> levels;
    for (const auto& level : program->Find("levels")->array) {
        std::string id; float elevation = 0; GetString(level, "id", id); GetNumber(level, "elevationMeters", elevation);
        levels.emplace_back(elevation, id);
    }
    std::sort(levels.begin(), levels.end());
    for (const auto& p : structure.parts) {
        unsigned ordinal = 0; while (ordinal < levels.size() && levels[ordinal].second != p.levelId) ++ordinal;
        sources.emplace(p.geometry.partId, AiConstructionNativeFinishSource{p.geometry.semanticRole, p.roomId, p.levelId, ordinal});
    }
    // Only header values are adapted. The native base is passed as C++ data,
    // never flattened into caller-visible or caller-redeclarable SourceParts.
    auto text = [](const std::string& value) { JsonValue j; j.type = JsonValue::Type::String; j.string = value; return j; };
    JsonValue appendRoot; appendRoot.type = JsonValue::Type::Object;
    appendRoot.object = {{"planId", text(planId)}, {"planKind", text("level_blockout")}, {"themeId", text(themeId)},
        {"boundaryMode", text("open")}, {"origin", *program->Find("origin")}, {"parts", *additions}};
    return CompileConstructionRoot(appendRoot, options, &base, &sources);
}
