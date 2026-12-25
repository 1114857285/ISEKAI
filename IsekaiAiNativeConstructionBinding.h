#pragma once

#include <AiConstructionPlanKernel.h>

// Engine-owned calibration and explicit isolated-Host opt-in only. Geometry,
// limits, source provenance and authority remain publisher-kernel decisions.
inline AiConstructionPlanCompileOptions IsekaiAiNativeConstructionOptions(bool isolatedConstructionHost) {
    AiConstructionPlanCompileOptions options;
    options.allowUnverifiedVerticalStructureDraft = isolatedConstructionHost;
#if defined(AI_NATIVE_COMPOSED_STRUCTURE_VERSION) && AI_NATIVE_COMPOSED_STRUCTURE_VERSION >= 1
    options.allowUnverifiedComposedStructureDraft = isolatedConstructionHost;
#endif
#if defined(AI_NATIVE_PARTITIONED_WORLD_VERSION) && AI_NATIVE_PARTITIONED_WORLD_VERSION >= 1
    options.allowUnverifiedPartitionedWorldDraft = isolatedConstructionHost;
#endif
    options.allowStaticMeshInstances = true;
    options.requireDeclaredSpatialContractsForLevelBlockout = true;
    options.requireTopologyPreflightForLevelBlockout = true;
    options.calibratedCapsuleRadius = 0.34f;
    options.calibratedCapsuleHeight = 1.80f;
    options.calibratedStepHeight = 0.38f;
    options.calibratedSkinWidth = 0.035f;
    options.calibratedCameraRadius = 0.25f;
    options.calibratedMaximumWalkableGap = 0.035f;
    options.calibratedMaximumWalkableSlopeDegrees = 50.0f;
    return options;
}

struct IsekaiAiNativeConstructionSource {
    bool bound = false;
    std::string roomId, levelId, sourceId;
};

inline IsekaiAiNativeConstructionSource IsekaiAiNativeConstructionSourceFor(
    const AiConstructionPlanCompileResult& plan, const std::string& partId) {
    IsekaiAiNativeConstructionSource result;
#if defined(AI_NATIVE_COMPOSED_STRUCTURE_VERSION) && AI_NATIVE_COMPOSED_STRUCTURE_VERSION >= 1
    if (!plan.valid) return result;
    size_t resolvedCount = 0, sourceCount = 0;
    for (const auto& part : plan.parts) if (part.partId == partId) ++resolvedCount;
    if (resolvedCount != 1) return result;
    for (const auto& source : plan.verticalStructureBindings) {
        if (source.partId != partId) continue;
        ++sourceCount;
        result = { true, source.roomId, source.levelId, source.sourceId };
    }
    if (sourceCount != 1) return {};
#else
    (void)plan;
    (void)partId;
#endif
    return result;
}
