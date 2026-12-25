#pragma once
#include "AiConstructionPlanKernel.h"
#include "AiNativeFixtureLighting.h"

// Publisher-owned, pure preflight. Consumers supply current native targets,
// never caller-authored world positions. No mutation or rendered-proof claim.
namespace AiNativeRoomAppearance {
inline constexpr const char* Schema = "ai.native.room_appearance.v1";
inline constexpr const char* Method = "applyRoomAppearance";
inline constexpr const char* CapabilityVersion = "1.7.0";
inline constexpr const char* StructuralMaterialsSchema = "ai.native.structural_materials.v1";
inline constexpr const char* StructuralMaterialsScope = "selected_room_native_owner";
inline constexpr const char* StructuralVisualsSchema = "ai.native.structural_visuals.v1";
inline bool IsStructuralMaterialRole(const std::string& role) {
    return role=="stair_tread" || role=="stair_landing" ||
        role=="stair_side_guard" || role=="opening_guard";
}
struct Target {
    AiConstructionResolvedPart part;
    std::string bindingIdentity;
    // Only the host's native structure binding may populate these identities.
    // Request JSON cannot invent membership from names or overlapping bounds.
    std::string roomId, levelId, sourceId;
    bool primitiveMaterialWritable = false;
    bool currentMaterialValid = false;
    DirectX::XMFLOAT3 currentBaseColorLinear = {};
    float currentMetallic = 0;
};
struct Surface {
    std::string partId;
    DirectX::XMFLOAT3 baseColorLinear = {};
    float roughness = 0, metallic = 0;
    // Empty for old typed surfaces. A structural edit retains its exact
    // native owner/source tuple through restore and current-ECS readback.
    std::string semanticRole, roomId, levelId, sourceId;
};
// Visual replacements never replace the native structural source or collider.
// Native owner tuples and the complete current geometry are admitted together.
struct StructuralVisualTarget {
    std::string partId, semanticRole, roomId, levelId, sourceId;
};
struct StructuralVisualGroup {
    std::string replacementPartId, sourceGeometryDigest;
    std::vector<StructuralVisualTarget> targets;
};
inline bool IsStructuralVisualSource(const std::vector<StructuralVisualGroup>& groups,
    const std::string& partId) {
    for(const auto& group:groups)for(const auto& target:group.targets)
        if(target.partId==partId)return true;
    return false;
}
inline bool MaterialMatches(const Surface& expected, const DirectX::XMFLOAT3& color,
    float roughness, float metallic) {
    // Values are copied from the admitted compiler candidate, not rounded
    // JSON observations. Exact float equality detects even small ECS drift.
    return color.x==expected.baseColorLinear.x && color.y==expected.baseColorLinear.y &&
        color.z==expected.baseColorLinear.z && roughness==expected.roughness && metallic==expected.metallic;
}
struct Light {
    bool castShadows = false;
    std::string lightId, anchorPartId;
    AiNativeFixtureLighting::Volume fixtureVolume;
    std::vector<std::string> blockerPartIds;
    DirectX::XMFLOAT3 position = {}, colorLinear = {};
    float radiusMeters = 0, intensityRelative = 0;
};
struct Result {
    bool valid = false;
    std::string errorCode;
    std::vector<Surface> surfaces;
    std::vector<Light> lights;
    std::vector<StructuralVisualGroup> structuralVisuals;
};
Result Compile(const std::string& json, const std::vector<Target>& currentTargets,
    uint64_t documentRevision, unsigned availablePointLightSlots);
// Saved design program -> the same typed light compiler. Floors/caps and
// bindings come only from native targets; no author world-light coordinates.
Result CompileProgram(const std::string& json, const std::vector<Target>& currentTargets,
    uint64_t documentRevision, unsigned availablePointLightSlots);
}
