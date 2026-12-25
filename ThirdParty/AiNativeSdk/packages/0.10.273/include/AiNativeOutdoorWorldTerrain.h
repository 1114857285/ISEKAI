#pragma once

#include "AiNativeTerrainDraft.h"
#include <iomanip>

// Shared admission for an immutable terrain in an independent world. This is
// deliberately a startup binding, not a live editor mutation or Actor gate.
// The engine owns its renderer/physics; no GPU resource enters this helper.
namespace AiNativeOutdoorWorldTerrain {
inline bool SameFloat4(const DirectX::XMFLOAT4& a, const DirectX::XMFLOAT4& b) {
    return a.x == b.x && a.y == b.y && a.z == b.z && a.w == b.w;
}
inline bool SameSource(const TerrainAsset& a, const TerrainAsset& b) {
    const auto& x = a.source; const auto& y = b.source;
    if (x.width != y.width || x.height != y.height || x.spacing != y.spacing ||
        x.heightScale != y.heightScale ||
        AiNativeTerrainDraft::NativeDeepGorgeProfile(a) != AiNativeTerrainDraft::NativeDeepGorgeProfile(b) || x.heights != y.heights ||
        x.foliageDensity != y.foliageDensity || x.layerWeights.size() != y.layerWeights.size() ||
        a.manualLayerWeights != b.manualLayerWeights || a.manualFoliageDensity != b.manualFoliageDensity ||
        a.cookSettings.renderDownsample != b.cookSettings.renderDownsample ||
        a.cookSettings.collisionDownsample != b.cookSettings.collisionDownsample ||
        AiNativeTerrainDraft::NativeAlignedCook(a) != AiNativeTerrainDraft::NativeAlignedCook(b)) return false;
    for (size_t i = 0; i < x.layerWeights.size(); ++i)
        if (!SameFloat4(x.layerWeights[i], y.layerWeights[i])) return false;
    for (size_t i = 0; i < 4; ++i) {
        const auto& u = a.layers[i]; const auto& v = b.layers[i];
        if (u.name != v.name || !SameFloat4(u.baseColor, v.baseColor) || u.roughness != v.roughness ||
            u.metallic != v.metallic || u.baseColorTexturePath != v.baseColorTexturePath ||
            u.normalTexturePath != v.normalTexturePath || u.roughnessTexturePath != v.roughnessTexturePath ||
            u.metallicTexturePath != v.metallicTexturePath || u.aoTexturePath != v.aoTexturePath ||
            u.heightTexturePath != v.heightTexturePath || u.textureTiling != v.textureTiling ||
            u.textureStrength != v.textureStrength || u.normalStrength != v.normalStrength ||
            u.roughnessTextureStrength != v.roughnessTextureStrength ||
            u.metallicTextureStrength != v.metallicTextureStrength || u.aoStrength != v.aoStrength ||
            u.heightStrength != v.heightStrength) return false;
    }
    return true;
}
inline bool SameCook(const TerrainCookedMesh& a, const TerrainCookedMesh& b) {
    if (a.width != b.width || a.height != b.height || a.spacing != b.spacing ||
        a.indices != b.indices || a.vertices.size() != b.vertices.size()) return false;
    for (size_t i = 0; i < a.vertices.size(); ++i) {
        const auto& u = a.vertices[i]; const auto& v = b.vertices[i];
        if (u.position.x != v.position.x || u.position.y != v.position.y || u.position.z != v.position.z ||
            u.normal.x != v.normal.x || u.normal.y != v.normal.y || u.normal.z != v.normal.z ||
            u.texcoord.x != v.texcoord.x || u.texcoord.y != v.texcoord.y ||
            !SameFloat4(u.layerWeights, v.layerWeights)) return false;
    }
    return true;
}
inline bool IsAlignedCook(const TerrainAsset& source, const TerrainCookedMesh& render,
    const TerrainCollisionHeightfield& collision) {
    const auto width = source.source.width, height = source.source.height;
    const auto spacing = source.source.spacing;
    const size_t cellCount = width > 1 && height > 1 ? size_t(width - 1) * (height - 1) : 0;
    if (!cellCount || render.width != width || render.height != height ||
        collision.width != width || collision.height != height || render.spacing != spacing ||
        collision.spacing != spacing || render.vertices.size() != size_t(width) * height ||
        collision.heights.size() != render.vertices.size() || render.indices.size() != cellCount * 6 ||
        collision.heights != source.source.heights) return false;
    const float halfX = float(width - 1) * spacing * .5f, halfZ = float(height - 1) * spacing * .5f;
    if (collision.origin.x != -halfX || collision.origin.y != 0.f || collision.origin.z != -halfZ) return false;
    for (uint32_t z = 0; z < height; ++z) for (uint32_t x = 0; x < width; ++x) {
        const uint32_t i = z * width + x;
        const auto& position = render.vertices[i].position;
        if (position.x != float(x) * spacing - halfX || position.z != float(z) * spacing - halfZ ||
            position.y != collision.heights[i]) return false;
        if (x + 1 == width || z + 1 == height) continue;
        const uint32_t a = i, b = a + 1, c = a + width, d = c + 1;
        const uint32_t expected[] = {a, d, b, a, c, d};
        const size_t index = (size_t(z) * (width - 1) + x) * 6;
        if (!std::equal(expected, expected + 6, render.indices.begin() + index)) return false;
    }
    return true;
}
inline bool IsUuid(const std::string& id) {
    if (id.size() != 36) return false;
    for (size_t i = 0; i < id.size(); ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) { if (id[i] != '-') return false; }
        else if (!((id[i] >= '0' && id[i] <= '9') || (id[i] >= 'a' && id[i] <= 'f'))) return false;
    }
    return true;
}
class PinnedWorldSource {
public:
    bool Prepare(const std::filesystem::path& projectRoot, const std::string& draftId,
        const std::string& expectedSha256, bool independentRole) {
        if (configured_) { error_ = "outdoor_terrain_already_configured"; ready_ = false; return false; }
        if (draftId.empty() && expectedSha256.empty()) return true;
        configured_ = true;
        if (!independentRole) { error_ = "outdoor_terrain_independent_world_required"; return false; }
        if (!IsUuid(draftId)) { error_ = "outdoor_terrain_draft_id_invalid"; return false; }
        try { sha_ = AiNativeTerrainDraft::Detail::NormalizeSha256(expectedSha256); }
        catch (const std::exception& e) { error_ = e.what(); return false; }
        id_ = draftId;
        path_ = std::filesystem::absolute(projectRoot / "AiNative/Outputs/terrain-drafts" / id_ / "artifact/terrain.dxterrain");
        if (!AiNativeTerrainDraft::LoadPinnedDraft(path_, sha_, source_, error_)) return false;
        expectedCook_ = BuildTerrainCookedMesh(source_);
        if (expectedCook_.vertices.empty() || expectedCook_.indices.empty()) { error_ = "outdoor_terrain_empty_cook"; return false; }
        if (AiNativeTerrainDraft::NativeAlignedCook(source_) &&
            !IsAlignedCook(source_, expectedCook_, BuildTerrainCollisionHeightfield(source_))) {
            error_ = "outdoor_terrain_aligned_cook_mismatch";
            return false;
        }
        prepared_ = true;
        return true;
    }
    bool AdmitLoaded(const TerrainAsset& actualSource, const TerrainCookedMesh& actualCook, bool rendererReady) {
        if (!configured_) return true;
        sourceMatches_ = prepared_ && actualSource.loadedFromFile && !actualSource.procedural && SameSource(source_, actualSource);
        cookMatches_ = prepared_ && SameCook(expectedCook_, actualCook);
        ready_ = rendererReady && sourceMatches_ && cookMatches_;
        if (!ready_ && error_.empty()) error_ = "outdoor_terrain_native_source_or_cook_mismatch";
        return ready_;
    }
    bool Configured() const { return configured_; }
    bool Prepared() const { return prepared_; }
    bool Ready() const { return ready_; }
    const std::string& Error() const { return error_; }
    const std::filesystem::path& Path() const { return path_; }
    const TerrainAsset& Source() const { return source_; }
    std::string Json(size_t drawCalls, bool terrainEnabled, bool collisionEnabled) const {
        std::ostringstream out;
        out << "{\"schema\":\"ai.native.outdoor_world_terrain.v1\",\"configured\":" << (configured_ ? "true" : "false")
            << ",\"ready\":" << (ready_ && terrainEnabled && collisionEnabled ? "true" : "false")
            << ",\"draftId\":\"" << id_ << "\",\"sourceSha256\":\"" << sha_ << "\""
            << ",\"sourceMatches\":" << (sourceMatches_ ? "true" : "false")
            << ",\"renderCookMatches\":" << (cookMatches_ ? "true" : "false")
            << ",\"alignedCookRequested\":" << (AiNativeTerrainDraft::NativeAlignedCook(source_) ? "true" : "false")
            << ",\"alignedCpuRenderCollisionVerified\":" <<
                (ready_ && terrainEnabled && collisionEnabled && AiNativeTerrainDraft::NativeAlignedCook(source_) ? "true" : "false")
            << ",\"renderDrawCalls\":" << drawCalls << ",\"sourceSamplesPerSide\":" << source_.source.width
            << ",\"terrainEnabled\":" << (terrainEnabled ? "true" : "false")
            << ",\"collisionEnabled\":" << (collisionEnabled ? "true" : "false")
            << ",\"physicsContactVerified\":false,\"actorPlaytestAuthorized\":false,\"startupBinding\":true"
            << ",\"error\":\"" << error_ << "\"}";
        return out.str();
    }
private:
    bool configured_ = false, prepared_ = false, ready_ = false, sourceMatches_ = false, cookMatches_ = false;
    std::string id_, sha_, error_;
    std::filesystem::path path_;
    TerrainAsset source_;
    TerrainCookedMesh expectedCook_;
};
}
