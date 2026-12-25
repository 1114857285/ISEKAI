#pragma once
#include "AiConstructionPlanKernel.h"
#include <algorithm>
#include <cmath>
#include <map>

// Populated only from the same successful native vertical compilation, never
// from append JSON or room/asset names. Ordinals use that program's levels.
struct AiConstructionNativeFinishSource {
    std::string semanticRole, roomId, levelId;
    unsigned levelOrdinal = 0;
};
using AiConstructionNativeFinishSources = std::map<std::string, AiConstructionNativeFinishSource>;

// Consistency check AFTER boundary/building synthesis. The explicit binding
// determines the category; geometry only rejects a contradictory attachment.
// This is compiled intent, not fresh Runtime visibility or write permission.
inline bool AiValidateConstructionFinishBindings(
    const std::vector<AiConstructionResolvedPart>& parts, std::string& error, std::string* failedPartId = nullptr,
    const AiConstructionNativeFinishSources* nativeSources = nullptr) {
    std::map<std::string, const AiConstructionResolvedPart*> byId;
    for (const auto& p : parts) byId.emplace(p.partId, &p);
    constexpr float attachmentTolerance = .05f;
    // V1 generated finish modules are .05/.12/.13 m thick. This bounds the
    // explicit surface attachment, not a rule for guessing unknown categories
    // and not a relaxation of player clearance or floor topology tolerances.
    constexpr float maximumFinishThickness = .20f;
    const auto coordinate = [](const DirectX::XMFLOAT3& v, int axis) {
        return axis == 0 ? v.x : axis == 1 ? v.y : v.z;
    };
    const auto axisAligned = [](const DirectX::XMFLOAT3& r) {
        return std::fabs(r.x) < .0001f && std::fabs(r.y) < .0001f && std::fabs(r.z) < .0001f;
    };
    for (const auto& p : parts) {
        const auto& binding = p.architecturalFinish;
        if (binding.surface.empty() && binding.sourcePartId.empty()) continue;
        const auto fail = [&](const char* code) { error = code; if (failedPartId) *failedPartId = p.partId; return false; };
        if ((binding.surface != "wall" && binding.surface != "floor" && binding.surface != "ceiling") ||
            p.semanticRole != "architectural_finish" || p.primitiveKind != "static_mesh" ||
            p.colliderRequested || p.traversalRole != "none" || p.relation != "offset_from")
            return fail("construction_finish_binding_invalid");
        const auto sourceIt = byId.find(binding.sourcePartId), supportIt = byId.find(p.anchorPartId);
        if (sourceIt == byId.end() || supportIt == byId.end() || sourceIt->second == &p)
            return fail("construction_finish_source_unresolved");
        const auto& source = *sourceIt->second;
        const auto& support = *supportIt->second;
        // Vertical geometry uses native "box"; legacy caller plans use "cube".
        // Accept box only in the typed native-source path below, never globally.
        const auto box = [&](const AiConstructionResolvedPart& v) {
            return v.primitiveKind == "cube" || (nativeSources && v.primitiveKind == "box");
        };
        if (support.traversalRole != "support" || !support.colliderRequested ||
            !box(support) || !axisAligned(support.rotationEulerRadians) ||
            !box(source) || !source.colliderRequested || !axisAligned(source.rotationEulerRadians))
            return fail("construction_finish_source_mismatch");
        const bool wall = binding.surface == "wall", floor = binding.surface == "floor";
        bool sourceMatches = wall ? (source.relation == "synthesize_closed_boundary_from_walkable_union" || source.relation == "building_partition_from_connection") :
            floor ? (&source == &support) : (source.relation == "building_roof_from_support" && source.anchorPartId == support.partId);
        if (nativeSources) {
            // Composed plans do not inherit legacy relation claims from appended
            // parts: BOTH support and finish source must belong to native base.
            const auto a = nativeSources->find(support.partId), b = nativeSources->find(source.partId);
            sourceMatches = a != nativeSources->end() && b != nativeSources->end() && a->second.semanticRole == "floor_slab";
            if (sourceMatches) {
                const auto& supportSource = a->second; const auto& surfaceSource = b->second;
                sourceMatches = wall ? (surfaceSource.semanticRole == "room_wall" && surfaceSource.levelId == supportSource.levelId) :
                    floor ? (&source == &support) :
                    ((surfaceSource.semanticRole == "roof_slab" && surfaceSource.roomId == supportSource.roomId && surfaceSource.levelId == supportSource.levelId) ||
                     (surfaceSource.semanticRole == "floor_slab" && surfaceSource.levelOrdinal == supportSource.levelOrdinal + 1));
            }
        }
        if (!sourceMatches)
            return fail("construction_finish_source_mismatch");
        const auto& r = p.rotationEulerRadians;
        // Current finish generation supports upright, quarter-turn modules.
        const float c = std::fabs(std::cos(r.y)), s = std::fabs(std::sin(r.y));
        if (std::fabs(r.x) > .0001f || std::fabs(r.z) > .0001f || std::min(c, s) > .0001f ||
            (!wall && !axisAligned(r))) return fail("construction_finish_attachment_mismatch");
        const DirectX::XMFLOAT3 size = {p.size.x*c+p.size.z*s, p.size.y, p.size.x*s+p.size.z*c};
        const auto contained = [&](const AiConstructionResolvedPart& parent, int axis) {
            return std::fabs(coordinate(p.position, axis)-coordinate(parent.position, axis)) + coordinate(size, axis)*.5f
                <= coordinate(parent.size, axis)*.5f + attachmentTolerance;
        };
        if (wall) {
            // Typed native walls already have provenance and quarter-turn
            // modules: local Z is finish thickness, even on a short wall stub.
            // A source's shortest extent need not be its wall-normal axis.
            // Legacy/untyped cubes retain their original inference and limits.
            const int normal = nativeSources ? (s > c ? 0 : 2) : (source.size.x < source.size.z ? 0 : 2), tangent = 2-normal;
            if (coordinate(size, normal) > maximumFinishThickness ||
                (!nativeSources && coordinate(size, normal) > coordinate(size, tangent)) || coordinate(size, normal) > size.y)
                return fail("construction_finish_attachment_mismatch");
            const float sourceDelta = coordinate(p.position, normal)-coordinate(source.position, normal);
            const float supportDelta = coordinate(support.position, normal)-coordinate(source.position, normal);
            const float gap = std::fabs(sourceDelta)-(coordinate(source.size, normal)+coordinate(size, normal))*.5f;
            // A compound room wall can span several support patches. Its
            // chosen anchor need only meet this span; the actual wall bounds
            // still contain the entire module. Do not shrink it to one patch.
            const float anchorOverlap = (coordinate(support.size, tangent)+coordinate(size, tangent))*.5f -
                std::fabs(coordinate(p.position, tangent)-coordinate(support.position, tangent));
            if (sourceDelta*supportDelta <= 0 || std::fabs(gap) > attachmentTolerance ||
                !contained(support, normal) || anchorOverlap <= 0 ||
                !contained(source, tangent) || !contained(source, 1)) return fail("construction_finish_attachment_mismatch");
        } else {
            if (size.y > maximumFinishThickness || size.y > size.x || size.y > size.z)
                return fail("construction_finish_attachment_mismatch");
            const float surfaceY = source.position.y + (floor ? 1 : -1)*source.size.y*.5f;
            const float gap = std::fabs(p.position.y-surfaceY)-size.y*.5f;
            if (gap > attachmentTolerance ||
                (floor ? p.position.y < source.position.y : p.position.y > source.position.y) ||
                !contained(support, 0) || !contained(support, 2) ||
                !contained(source, 0) || !contained(source, 2)) return fail("construction_finish_attachment_mismatch");
        }
    }
    return true;
}
