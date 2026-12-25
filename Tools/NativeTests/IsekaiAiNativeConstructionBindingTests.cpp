// Actual thin Host binding + native compiler. CPU only: no Scene, GPU or Runtime.
#include "IsekaiAiNativeConstructionBinding.h"
#include <fstream>
#include <iostream>
#include <iterator>

#if defined(ISEKAI_CONSTRUCTION_EXPECT_LEGACY) && defined(AI_NATIVE_COMPOSED_STRUCTURE_VERSION)
#error Legacy compatibility test accidentally included the new publisher header.
#endif

namespace {
unsigned checks = 0, failures = 0;
void Check(bool ok, const char* name) {
    ++checks;
    if (!ok) { ++failures; std::cerr << "FAIL: " << name << '\n'; }
}
}

int main(int argc, char** argv) {
    if (argc != 2) return 2;
    std::ifstream input(argv[1], std::ios::binary);
    if (!input) return 2;
    const std::string json((std::istreambuf_iterator<char>(input)), {});
    const auto host = IsekaiAiNativeConstructionOptions(true);
    const auto gameplay = IsekaiAiNativeConstructionOptions(false);
    Check(host.allowUnverifiedVerticalStructureDraft, "isolated Host explicitly binds vertical draft");
    Check(!gameplay.allowUnverifiedVerticalStructureDraft, "ordinary gameplay cannot bind vertical draft");
#if defined(AI_NATIVE_PARTITIONED_WORLD_VERSION) && AI_NATIVE_PARTITIONED_WORLD_VERSION >= 1
    Check(host.allowUnverifiedPartitionedWorldDraft && !gameplay.allowUnverifiedPartitionedWorldDraft,
        "partitioned world opt-in follows isolated Host only");
#endif
    Check(host.allowStaticMeshInstances && host.requireDeclaredSpatialContractsForLevelBlockout &&
        host.requireTopologyPreflightForLevelBlockout, "existing mesh and safety options preserved");
    Check(host.calibratedCapsuleRadius == 0.34f && host.calibratedCapsuleHeight == 1.8f &&
        host.calibratedStepHeight == 0.38f && host.calibratedSkinWidth == 0.035f &&
        host.calibratedCameraRadius == 0.25f && host.calibratedMaximumWalkableGap == 0.035f &&
        host.calibratedMaximumWalkableSlopeDegrees == 50.f, "consumer calibration unchanged");
    Check(!IsekaiAiNativeConstructionSourceFor({}, "not-a-part").bound, "invalid result grants no source");
    const auto result = AiCompileBoundedConstructionPlanJson(json, host);
    const auto blocked = AiCompileBoundedConstructionPlanJson(json, gameplay);
    Check(!blocked.valid, "ordinary gameplay rejects composed structure");
#if defined(AI_NATIVE_COMPOSED_STRUCTURE_VERSION) && AI_NATIVE_COMPOSED_STRUCTURE_VERSION >= 1
    Check(host.allowUnverifiedComposedStructureDraft && !gameplay.allowUnverifiedComposedStructureDraft,
        "composed opt-in follows isolated Host only");
    Check(result.valid, "actual archived composed village compiles through thin binding");
    if (!result.valid) { std::cerr << result.errorCode << ": " << result.message << '\n'; return 1; }
    Check(result.parts.size() == 128, "archived village total remains 128");
    Check(result.verticalStructureBindings.size() == 92, "native base-only source table remains 92");
    Check(!result.topologyPreflightSatisfied && !result.allDeclaredTopologyContractsSatisfied &&
        result.verticalStructureEvidenceJson.find("\"actorPlaytestAuthorized\":false") != std::string::npos,
        "construction binding grants no Actor/topology authority");
    auto noComposed = host; noComposed.allowUnverifiedComposedStructureDraft = false;
    Check(!AiCompileBoundedConstructionPlanJson(json, noComposed).valid, "composed flag remains mandatory");
    auto noVertical = host; noVertical.allowUnverifiedVerticalStructureDraft = false;
    Check(!AiCompileBoundedConstructionPlanJson(json, noVertical).valid, "vertical flag remains mandatory");
    size_t boundCount = 0, unboundCount = 0;
    for (const auto& part : result.parts) {
        const auto source = IsekaiAiNativeConstructionSourceFor(result, part.partId);
        if (source.bound) ++boundCount; else ++unboundCount;
    }
    Check(boundCount == 92 && unboundCount == 36, "all append furniture/finishes remain outside base provenance");
    const auto& native = result.verticalStructureBindings.front();
    const auto source = IsekaiAiNativeConstructionSourceFor(result, native.partId);
    Check(source.bound && source.roomId == native.roomId && source.levelId == native.levelId &&
        source.sourceId == native.sourceId, "source is copied from exact native typed binding");
    Check(!IsekaiAiNativeConstructionSourceFor(result, "room_wall_fake_name").bound,
        "names never create structure provenance");
    auto duplicated = result; duplicated.verticalStructureBindings.push_back(native);
    Check(!IsekaiAiNativeConstructionSourceFor(duplicated, native.partId).bound, "duplicate source fails closed");
    auto missing = result; missing.parts.clear();
    Check(!IsekaiAiNativeConstructionSourceFor(missing, native.partId).bound, "source without a resolved part fails closed");
    auto invalid = result; invalid.valid = false;
    Check(!IsekaiAiNativeConstructionSourceFor(invalid, native.partId).bound, "invalid compilation drops source");
#else
    Check(!result.valid, "installed SDK 220 still refuses new composed schema");
    Check(!IsekaiAiNativeConstructionSourceFor(result, "vertical-part-1").bound,
        "old SDK cannot fabricate unavailable provenance");
#endif
    std::cout << "CPU construction binding: " << (checks - failures) << '/' << checks
        << " passed; Runtime and Actor unverified.\n";
    return failures ? 1 : 0;
}
