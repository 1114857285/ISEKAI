#pragma once

// Normal-game authored asset binding. The accepted bundle supplies all
// geometry; this component does not compile a world or authorize a playtest.
// Use the existing game-owned static descriptor reader rather than creating a
// second native JSON reader. No North Road identity, contents or state reused.
#include "IsekaiNorthRoadWatchContent.h"
#include <string_view>

namespace IsekaiGreenfallCanalGate {
inline constexpr float OriginX = 413.0f, OriginZ = 9.0f, HalfExtent = 48.0f;
inline constexpr uint64_t TerrainOwnerKey = 0x47726643616e616cULL;
inline constexpr const char* Layer = "GreenfallLocalScene";

inline DirectX::XMFLOAT3 World(float x, float y, float z) {
    return {OriginX + x, y, OriginZ + z};
}

// Explicitly supplied by the normal product bootstrap after reviewing one
// specific build candidate. An empty / changed pin never loads an alternate.
struct SourcePins {
    std::filesystem::path contentPath, terrainPath;
    std::string contentSha256, terrainSha256, worldId, mapId;
};

namespace Detail {
namespace Existing = IsekaiNorthRoadWatch::Detail;
using Existing::Asset;
using Existing::Part;
using Existing::Role;
using Existing::Positive;
using Existing::ReadId;
using Existing::ReadPinned;
using Existing::Require;
using Existing::Utf8;
using Existing::Vec;

inline constexpr uint32_t Samples = 129;
inline constexpr float Spacing = .75f;
inline constexpr size_t DescriptorLimit = 4u * 1024u * 1024u, MeshLimit = 16u * 1024u * 1024u;
inline constexpr char Prefix[] = "Isekai.Greenfall.CanalGate.";

struct Content {
    SourcePins requested;
    std::filesystem::path terrainFile;
    std::vector<Asset> assets;
    std::vector<Part> parts;
    std::vector<GameplayLevelPointLightDesc> lights;
    bool decoded = false;
};

inline Content content;
inline TerrainRenderer terrain;
inline PhysicsTerrainDesc physicsSurface;
inline bool terrainReady = false, meshesReady = false;

inline void Reject(const char* phase, const char* message) {
    std::printf("[GreenfallCanalGate] %s rejected: %s (new authored set not ready)\n", phase, message);
}
inline bool Sha(std::string_view value) {
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}
inline bool SamePins(const SourcePins& a, const SourcePins& b) {
    return a.contentPath == b.contentPath && a.terrainPath == b.terrainPath && a.contentSha256 == b.contentSha256 &&
        a.terrainSha256 == b.terrainSha256 && a.worldId == b.worldId && a.mapId == b.mapId;
}
inline std::filesystem::path BundleFile(const std::filesystem::path& directory, const std::filesystem::path& name) {
    auto file = std::filesystem::canonical(directory / name);
    Require(file.parent_path() == directory && file.filename() == name, "bundle member redirects outside its frozen path");
    return file;
}
inline bool InsideTerrain(const DirectX::XMFLOAT3& local) {
    return std::abs(local.x) <= HalfExtent && std::abs(local.z) <= HalfExtent;
}
inline bool Nonnegative(const DirectX::XMFLOAT3& value) {
    return value.x >= 0 && value.y >= 0 && value.z >= 0;
}
inline bool ContentReady(const SourcePins& pins) {
    try {
        if (content.decoded) {
            Require(SamePins(pins, content.requested), "resources are already bound to another pin; shut down first");
            return true;
        }
        Require(pins.contentPath.filename() == L"content.json" && pins.terrainPath.filename() == L"terrain.dxterrain" &&
            Sha(pins.contentSha256) && Sha(pins.terrainSha256) && !pins.worldId.empty() && !pins.mapId.empty(),
            "map and content/terrain SHA-256 pins are required");
        const auto directory = std::filesystem::canonical(pins.contentPath.parent_path());
        Require(std::filesystem::canonical(pins.terrainPath.parent_path()) == directory,
            "content and terrain are not in the same bundle");
        Content next;
        next.requested = pins;
        next.terrainFile = BundleFile(directory, L"terrain.dxterrain");
        struct Apartment {
            HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
            ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
        } apartment;
        Require(SUCCEEDED(apartment.result) || apartment.result == RPC_E_CHANGED_MODE, "JSON apartment unavailable");
        const auto data = Existing::Parse(ReadPinned(BundleFile(directory, L"content.json"), DescriptorLimit, pins.contentSha256));
        Require(data.GetNamedString(L"schema") == L"isekai.greenfall_canal_gate.content.v1" &&
            ReadId(data, L"worldId") == pins.worldId && ReadId(data, L"mapId") == pins.mapId,
            "content schema, world or originating map differs");
        const auto source = data.GetNamedObject(L"source");
        for (const auto* key : {L"handoff", L"geometry", L"decorated", L"plan", L"partition", L"topology"})
            Require(Sha(Utf8(source.GetNamedString(key))), "source manifest is missing a required identity");
        const auto terrainBinding = data.GetNamedObject(L"terrain");
        Require(terrainBinding.GetNamedString(L"file") == L"terrain.dxterrain" &&
            Utf8(terrainBinding.GetNamedString(L"sha256")) == pins.terrainSha256 &&
            terrainBinding.GetNamedNumber(L"resolution") == Samples && terrainBinding.GetNamedNumber(L"spacing") == Spacing &&
            terrainBinding.GetNamedNumber(L"sourceCollisionDownsample") == 1, "terrain binding is not for this source/grid");
        const auto assets = data.GetNamedArray(L"assets"), parts = data.GetNamedArray(L"parts"), lights = data.GetNamedArray(L"lights");
        const auto assetCount = assets.Size(), partCount = parts.Size(), lightCount = lights.Size();
        Require(partCount > 0 && partCount <= 4096 && assetCount <= partCount && lightCount <= 256,
            "host static content allocation out of range");
        next.assets.reserve(assetCount);
        for (uint32_t i = 0; i < assetCount; ++i) {
            const auto a = assets.GetObjectAt(i);
            const auto file = ReadId(a, L"file");
            Require(file == "mesh-" + std::string(i < 10 ? "0" : "") + std::to_string(i) + ".glb", "unexpected bundle mesh filename");
            Asset asset{};
            asset.path = Utf8(BundleFile(directory, file).generic_wstring());
            asset.sha = ReadId(a, L"sha256");
            asset.minimum = Vec(a, L"boundsMin");
            asset.maximum = Vec(a, L"boundsMax");
            Require(Sha(asset.sha) && asset.maximum.x >= asset.minimum.x && asset.maximum.y >= asset.minimum.y &&
                asset.maximum.z >= asset.minimum.z && (asset.maximum.x > asset.minimum.x || asset.maximum.y > asset.minimum.y ||
                asset.maximum.z > asset.minimum.z), "mesh hash or bounds invalid");
            next.assets.push_back(std::move(asset));
        }
        std::set<std::string> ids;
        next.parts.reserve(partCount);
        for (uint32_t i = 0; i < partCount; ++i) {
            const auto p = parts.GetObjectAt(i);
            Part part;
            part.id = ReadId(p, L"id");
            Require(ids.insert(part.id).second, "duplicate part identity");
            const auto local = Vec(p, L"position");
            part.position = World(local.x, local.y, local.z);
            part.size = Vec(p, L"size");
            part.rotation = Vec(p, L"rotation");
            Require(InsideTerrain(local) && Positive(part.size), "part center outside terrain or invalid proxy size");
            const auto role = p.GetNamedString(L"role");
            if (role == L"support") part.role = Role::Support;
            else if (role == L"obstacle") part.role = Role::Obstacle;
            else Require(role == L"none", "unexpected collider role");
            const auto kind = p.GetNamedString(L"kind");
            if (kind == L"mesh") {
                const double index = p.GetNamedNumber(L"asset");
                Require(index >= 0 && index < assetCount && std::floor(index) == index, "mesh index outside bundle");
                part.meshAsset = static_cast<int>(index);
                const auto& a = next.assets[part.meshAsset];
                using namespace DirectX;
                const XMFLOAT3 center{(a.maximum.x + a.minimum.x) * .5f, (a.maximum.y + a.minimum.y) * .5f,
                    (a.maximum.z + a.minimum.z) * .5f};
                // The GLB retains its original metre dimensions; the rotated
                // source box only represents its physical proxy, not scaling.
                XMStoreFloat4x4(&part.meshWorld, XMMatrixTranslation(-center.x, -center.y, -center.z) *
                    XMMatrixRotationRollPitchYaw(part.rotation.x, part.rotation.y, part.rotation.z) *
                    XMMatrixTranslation(part.position.x, part.position.y, part.position.z));
            } else {
                Require(kind == L"box", "unknown part representation");
                part.color = Vec(p, L"color");
                Require(Nonnegative(part.color), "invalid box radiance");
            }
            next.parts.push_back(std::move(part));
        }
        ids.clear();
        next.lights.reserve(lightCount);
        for (uint32_t i = 0; i < lightCount; ++i) {
            const auto l = lights.GetObjectAt(i);
            GameplayLevelPointLightDesc light;
            light.name = std::string(Prefix) + "Light." + ReadId(l, L"id");
            const auto local = Vec(l, L"position");
            light.position = World(local.x, local.y, local.z);
            light.color = Vec(l, L"color");
            light.radius = static_cast<float>(l.GetNamedNumber(L"radius"));
            light.intensity = static_cast<float>(l.GetNamedNumber(L"intensity"));
            light.castShadows = l.GetNamedBoolean(L"castShadows");
            light.enabled = light.intensity > 0;
            Require(InsideTerrain(local) && ids.insert(light.name).second && Nonnegative(light.color) &&
                std::isfinite(light.radius) && light.radius > 0 && std::isfinite(light.intensity) && light.intensity >= 0,
                "invalid or duplicate ordinary gameplay point light");
            next.lights.push_back(std::move(light));
        }
        next.decoded = true;
        content = std::move(next);
        return true;
    } catch (const std::exception& error) { Reject("content", error.what()); }
    return false;
}

inline void VerifyTerrainSamples(const TerrainCookedMesh& render, const PhysicsTerrainDesc& field) {
    Require(render.vertices.size() == field.heights.size() && render.indices.size() == (Samples-1u)*(Samples-1u)*6u,
        "terrain vertices or triangles differ between render and collision");
    for (size_t i = 0; i < render.vertices.size(); ++i) {
        const auto& v = render.vertices[i].position;
        Require(v.x == field.origin.x + Spacing * static_cast<float>(i % Samples) &&
            v.z == field.origin.z + Spacing * static_cast<float>(i / Samples) && v.y == field.heights[i] &&
            std::isfinite(v.y), "terrain vertex differs between renderer and collision");
    }
    for (uint32_t z = 0; z < Samples - 1; ++z) {
        for (uint32_t x = 0; x < Samples - 1; ++x) {
            const uint32_t p = z*Samples + x;
            const auto* actual = render.indices.data() + 6u*(z*(Samples-1u)+x);
            Require(actual[0] == p && actual[1] == p+Samples && actual[2] == p+Samples+1u &&
                actual[3] == p && actual[4] == p+Samples+1u && actual[5] == p+1u,
                "terrain surface planes differ from the default character field");
        }
    }
}
} // namespace Detail

inline bool PrepareTerrain(const SourcePins& pins, ID3D12GraphicsCommandList* cmd,
    const TerrainRendererLightingResources& lighting, const ForwardRenderTargetLayout& target) {
    using namespace Detail;
    if (!ContentReady(pins)) return false;
    if (terrainReady) return true;
    try {
        Require(cmd != nullptr, "terrain requires the ordinary render command list");
        TerrainAsset asset;
        std::string error;
        if (!AiNativeTerrainDraft::LoadPinnedDraft(content.terrainFile, pins.terrainSha256, asset, error))
            throw std::runtime_error(error);
        Require(asset.source.width == Samples && asset.source.height == Samples && asset.source.spacing == Spacing &&
            asset.source.layerWeights.size() == Samples*Samples && asset.manualLayerWeights &&
            asset.cookSettings.collisionDownsample == 1, "unsupported source sampling for the ordinary character field");
        // Preserve author heights/weights/palette, not referenced photographs.
        // The native pinned walkable renderer has the same (00,11) split as
        // this collision mode. Disallow decimating only one of the two meshes.
        asset.cookSettings.renderDownsample = 1;
        auto cooked = BuildTerrainCollisionHeightfield(asset);
        Require(cooked.width == Samples && cooked.height == Samples && cooked.spacing == Spacing &&
            cooked.origin.x == -HalfExtent && cooked.origin.z == -HalfExtent && cooked.heights.size() == Samples*Samples,
            "terrain is not centered on the agreed world translation");
        PhysicsTerrainDesc next;
        next.ownerKey = TerrainOwnerKey;
        next.debugName = "Isekai.Greenfall.CanalGate.Terrain";
        next.origin = World(cooked.origin.x, cooked.origin.y, cooked.origin.z);
        next.sampleCount = cooked.width;
        next.spacing = cooked.spacing;
        next.heights = std::move(cooked.heights);
        next.supportsFallbackCharacters = true;
        next.orientedStaticGround = true;
        next.sampleRevision = std::stoull(pins.terrainSha256.substr(0, 16), nullptr, 16);
        Require(next.sampleRevision != 0, "unavailable terrain revision");
        next.collisionMask = DefaultPhysicsCollisionMask(next.collisionLayer);
        Require(terrain.Init(cmd, lighting, nullptr, &asset, {OriginX, OriginZ}) && terrain.PrepareForwardPipeline(target),
            "terrain visual pipeline failed");
        VerifyTerrainSamples(terrain.GetCookedMesh(), next);
        physicsSurface = std::move(next);
        terrainReady = true;
        return true;
    } catch (const std::exception& error) { terrain.Shutdown(); Reject("terrain", error.what()); }
    return false;
}

// Use the ordinary product's native GLB loader with its validation of
// static topology and bounds. No primitive substitution for missing assets.
template<class Load>
inline bool PrepareMeshes(const SourcePins& pins, Load&& load) {
    using namespace Detail;
    if (!ContentReady(pins)) return false;
    if (meshesReady) return true;
    try {
        for (const auto& a : content.assets) ReadPinned(std::filesystem::u8path(a.path), MeshLimit, a.sha);
        std::vector<RenderAssetHandle> handles;
        handles.reserve(content.assets.size());
        for (const auto& a : content.assets) {
            const auto handle = load(a.path, a.minimum, a.maximum);
            if (!handle.IsValid()) throw std::runtime_error("ordinary GLB render slot not available: " + a.path);
            handles.push_back(handle);
        }
        for (size_t i = 0; i < handles.size(); ++i) content.assets[i].handle = handles[i];
        meshesReady = true;
        return true;
    } catch (const std::exception& error) { Reject("meshes", error.what()); }
    return false;
}

inline bool Ready() { return Detail::content.decoded && Detail::terrainReady && Detail::meshesReady; }
inline bool Ready(const SourcePins& pins) { return Ready() && Detail::SamePins(pins, Detail::content.requested); }
inline TerrainRenderer& Renderer() { return Detail::terrain; }
inline const PhysicsTerrainDesc* PhysicsSurface() { return Ready() ? &Detail::physicsSurface : nullptr; }

// Call at gameplay descriptor assembly, never to add a second floor or to
// replace service interactables. This hidden primitive list only emits the
// one authoritative requested collider per part; visible GLB/box is separate.
inline bool AppendLevelContent(GameplayTestLevelDesc& desc) {
    using namespace Detail;
    if (!Ready()) return false;
    const std::string partPrefix = std::string(Prefix) + "Part.", lightPrefix = std::string(Prefix) + "Light.";
    const auto hasPart = [&](const auto& element) { return element.name.compare(0, partPrefix.size(), partPrefix) == 0; };
    const auto hasLight = [&](const auto& element) { return element.name.compare(0, lightPrefix.size(), lightPrefix) == 0; };
    if (std::any_of(desc.primitives.begin(), desc.primitives.end(), hasPart) ||
        std::any_of(desc.staticVisuals.begin(), desc.staticVisuals.end(), hasPart) ||
        std::any_of(desc.pointLights.begin(), desc.pointLights.end(), hasLight)) return false;
    for (const auto& part : content.parts) {
        const std::string name = partPrefix + part.id;
        if (part.meshAsset < 0) {
            GameplayStaticVisualDesc visual;
            visual.name = name;
            visual.position = part.position;
            visual.scale = part.size;
            visual.rotationEulerRadians = part.rotation;
            visual.color = {part.color.x, part.color.y, part.color.z, 1.0f};
            desc.staticVisuals.push_back(std::move(visual));
        }
        if (part.role != Role::None) {
            GameplayLevelPrimitiveDesc collider;
            collider.name = name;
            collider.position = part.position;
            collider.scale = part.size;
            collider.rotationEulerRadians = part.rotation;
            collider.colliderRole = part.role == Role::Support ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall;
            collider.hasCollider = true;
            collider.hasRenderable = false;
            desc.primitives.push_back(std::move(collider));
        }
    }
    desc.pointLights.insert(desc.pointLights.end(), content.lights.begin(), content.lights.end());
    return true;
}

inline void SubmitMeshes(RenderScene& scene) {
    using namespace Detail;
    if (!Ready()) return;
    for (size_t i = 0; i < content.parts.size(); ++i) {
        const auto& part = content.parts[i];
        if (part.meshAsset < 0) continue;
        GltfRenderInstanceDesc instance;
        instance.asset = content.assets[part.meshAsset].handle;
        instance.worldTransform = part.meshWorld;
        instance.instanceKey = 0x4772664361000000ULL | (i+1);
        instance.overrideAnimationTime = true;
        scene.SubmitGltfPreview(instance, "Isekai.Greenfall.CanalGate.StaticMesh");
    }
}

// The host first retires the active map physics owner and normal render slots.
// Calling this removes only this component's own descriptor and terrain data.
inline void Shutdown() {
    using namespace Detail;
    if (terrainReady) terrain.Shutdown();
    terrainReady = meshesReady = false;
    physicsSurface = {};
    content = {};
}
} // namespace IsekaiGreenfallCanalGate
