#pragma once

// Game-owned resource binding for the reviewed North Road Watch map. Does not
// invoke authoring, recreate relation placement, or open an SDK runtime role.
#include "GameplayTestLevel.h"
#include "IsekaiNorthRoadWatchLocation.h"
#include "PhysicsWorld.h"
#include "RenderScene.h"
#include "TerrainRenderer.h"
#include "AiNativeTerrainDraft.h"
#include <roapi.h>
#include <windows.data.json.h>
#include <wrl/client.h>
#include <wrl/wrappers/corewrappers.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "windowsapp.lib")

namespace IsekaiNorthRoadWatch {
inline constexpr uint64_t TerrainOwnerKey = 0x4e6f727468526401ULL;
inline constexpr char TerrainSha[] = "52ca16be6abbf5c48d3f3770807407034ff552496ca930ad52ee5ff37e2ff600";

namespace Detail {
inline constexpr wchar_t ResourceFolder[] = L"Res/IsekaiSandbox/NorthRoadWatch";
inline constexpr char ContentSha[] = "12b287cfe10034bba498643faeb486f04b8dec265ccc22227fc5f4fdc7b85d3e";
inline constexpr char WorldId[] = "3572068c-7e56-442e-b758-710dc90c823b";
inline constexpr size_t PartCount = 97, MeshCount = 58, AssetCount = 29, ColliderCount = 52, LightCount = 6;

struct Asset {
    std::string path, sha;
    DirectX::XMFLOAT3 minimum{}, maximum{};
    RenderAssetHandle handle{};
};
enum class Role { None, Support, Obstacle };
struct Part {
    std::string id;
    DirectX::XMFLOAT3 position{}, size{}, rotation{}, color{};
    DirectX::XMFLOAT4X4 meshWorld{};
    Role role = Role::None;
    int meshAsset = -1;
};
struct Content {
    std::filesystem::path directory;
    std::vector<Asset> assets;
    std::vector<Part> parts;
    std::vector<GameplayLevelPointLightDesc> lights;
};

inline Content content;
inline TerrainRenderer terrain;
inline PhysicsTerrainDesc physicsSurface;
inline bool decoded = false, terrainReady = false, meshesReady = false;

inline void Require(bool condition, const char* why) {
    if (!condition) throw std::runtime_error(why);
}
inline void Report(const char* phase, const char* why) {
    std::printf("[NorthRoadWatch] %s rejected: %s (ordinary entrance remains unavailable)\n", phase, why);
}
inline std::filesystem::path LocateResources() {
    wchar_t executable[32768];
    const auto size = GetModuleFileNameW(nullptr, executable, static_cast<DWORD>(std::size(executable)));
    Require(size > 0 && size < std::size(executable), "game executable identity unavailable");
    auto root = std::filesystem::path(std::wstring(executable, size)).parent_path();
    for (unsigned i = 0; i != 5 && !root.empty(); ++i) {
        const auto directory = root / ResourceFolder;
        if (std::filesystem::is_regular_file(directory / L"content.json")) return directory;
        if (root == root.root_path() || std::filesystem::exists(root / L"Codes.vcxproj")) break;
        root = root.parent_path();
    }
    throw std::runtime_error("map resources not found beside the running product");
}
inline std::string ReadPinned(const std::filesystem::path& path, size_t limit, const std::string& sha) {
    Require(std::filesystem::is_regular_file(path), "content payload missing");
    const auto bytes = std::filesystem::file_size(path);
    Require(bytes > 0 && bytes <= limit, "content payload size invalid");
    std::string data(static_cast<size_t>(bytes), '\0');
    std::ifstream file(path, std::ios::binary);
    Require(static_cast<bool>(file.read(data.data(), static_cast<std::streamsize>(data.size()))) &&
        file.peek() == std::char_traits<char>::eof(), "content payload was not read exactly");
    Require(AiNativeTerrainDraft::Sha256(data) == sha, "content payload hash mismatch (verify resources/LFS)");
    return data;
}
// Windows.Data.Json without the C++/WinRT coroutine-bearing projection.
// Use the stable ABI in the game's existing C++17 configuration.
namespace JsonAbi = ABI::Windows::Data::Json;
using Microsoft::WRL::ComPtr;
using Microsoft::WRL::Wrappers::HString;
inline HString JsonName(const wchar_t* key) {
    HString result;
    Require(SUCCEEDED(result.Set(key, static_cast<UINT32>(std::wcslen(key)))), "JSON key unavailable");
    return result;
}
inline std::string Utf8(const std::wstring& value) {
    if (value.empty()) return {};
    const auto len = static_cast<int>(value.size());
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), len, nullptr, 0, nullptr, nullptr);
    Require(size > 0, "invalid Unicode in game resource path");
    std::string out(size, '\0');
    Require(WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, value.data(), len, out.data(), size, nullptr, nullptr) == size,
        "could not convert game resource path to UTF-8");
    return out;
}
struct JsonArray;
struct Json {
    ComPtr<JsonAbi::IJsonObject> object;
    Json GetNamedObject(const wchar_t* key) const {
        Json out;
        Require(SUCCEEDED(object->GetNamedObject(JsonName(key).Get(), out.object.GetAddressOf())) && out.object,
            "missing or invalid JSON object");
        return out;
    }
    JsonArray GetNamedArray(const wchar_t* key) const;
    std::wstring GetNamedString(const wchar_t* key) const {
        HString out;
        Require(SUCCEEDED(object->GetNamedString(JsonName(key).Get(), out.GetAddressOf())), "missing or invalid JSON string");
        UINT32 size = 0;
        const wchar_t* data = WindowsGetStringRawBuffer(out.Get(), &size);
        return std::wstring(data, size);
    }
    double GetNamedNumber(const wchar_t* key) const {
        double out = 0;
        Require(SUCCEEDED(object->GetNamedNumber(JsonName(key).Get(), &out)) && std::isfinite(out), "missing or invalid JSON number");
        return out;
    }
    bool GetNamedBoolean(const wchar_t* key) const {
        boolean out = false;
        Require(SUCCEEDED(object->GetNamedBoolean(JsonName(key).Get(), &out)), "missing or invalid JSON boolean");
        return out != 0;
    }
};
struct JsonArray {
    ComPtr<JsonAbi::IJsonArray> array;
    UINT32 Size() const {
        using AbiVector = ABI::Windows::Foundation::Collections::IVector<JsonAbi::IJsonValue*>;
        ComPtr<AbiVector> values;
        UINT32 size = 0;
        Require(SUCCEEDED(array.As(&values)) && values && SUCCEEDED(values->get_Size(&size)), "invalid JSON array count");
        return size;
    }
    Json GetObjectAt(UINT32 i) const {
        Json out;
        Require(SUCCEEDED(array->GetObjectAt(i, out.object.GetAddressOf())) && out.object, "invalid object in JSON array");
        return out;
    }
    double GetNumberAt(UINT32 i) const {
        double out = 0;
        Require(SUCCEEDED(array->GetNumberAt(i, &out)) && std::isfinite(out), "invalid number in JSON array");
        return out;
    }
    std::wstring GetStringAt(UINT32 i) const {
        HString out;
        Require(SUCCEEDED(array->GetStringAt(i, out.GetAddressOf())), "invalid string in JSON array");
        UINT32 size = 0;
        const wchar_t* data = WindowsGetStringRawBuffer(out.Get(), &size);
        return std::wstring(data, size);
    }
};
inline JsonArray Json::GetNamedArray(const wchar_t* key) const {
    JsonArray out;
    Require(SUCCEEDED(object->GetNamedArray(JsonName(key).Get(), out.array.GetAddressOf())) && out.array,
        "missing or invalid JSON array");
    return out;
}
inline Json Parse(const std::string& data) {
    const auto len = static_cast<int>(data.size());
    const int size = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), len, nullptr, 0);
    Require(size > 0, "invalid UTF-8 in map descriptor");
    std::wstring utf16(size, L'\0');
    Require(MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data.data(), len, utf16.data(), size) == size,
        "could not convert map descriptor to UTF-16");
    HString source;
    Require(SUCCEEDED(source.Set(utf16.data(), static_cast<UINT32>(size))), "could not allocate descriptor string");
    const auto name = JsonName(L"Windows.Data.Json.JsonObject");
    ComPtr<JsonAbi::IJsonObjectStatics> factory;
    Require(SUCCEEDED(RoGetActivationFactory(name.Get(), IID_PPV_ARGS(factory.GetAddressOf()))) && factory,
        "Windows JSON parser unavailable");
    Json out;
    Require(SUCCEEDED(factory->Parse(source.Get(), out.object.GetAddressOf())) && out.object, "invalid map JSON descriptor");
    return out;
}
inline DirectX::XMFLOAT3 Vec(const Json& obj, const wchar_t* key) {
    const auto a = obj.GetNamedArray(key);
    Require(a.Size() == 3, "asset descriptor vector has wrong number of axes");
    const DirectX::XMFLOAT3 value{ static_cast<float>(a.GetNumberAt(0)), static_cast<float>(a.GetNumberAt(1)),
        static_cast<float>(a.GetNumberAt(2)) };
    Require(std::isfinite(value.x) && std::isfinite(value.y) && std::isfinite(value.z), "non-finite asset descriptor");
    return value;
}
inline std::string ReadId(const Json& obj, const wchar_t* key) {
    auto id = Utf8(obj.GetNamedString(key));
    Require(!id.empty() && id.size() <= 110 && id.find_first_not_of(
        "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-") == std::string::npos, "unsupported asset identity");
    return id;
}
inline bool Positive(const DirectX::XMFLOAT3& p) { return p.x > 0 && p.y > 0 && p.z > 0; }
inline bool ContentReady() {
    if (decoded) return true;
    try {
        struct Apartment {
            HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
            ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
        } apartment;
        Require(SUCCEEDED(apartment.result) || apartment.result == RPC_E_CHANGED_MODE, "JSON apartment unavailable");
        Content next;
        next.directory = LocateResources();
        const auto data = Parse(ReadPinned(next.directory / L"content.json", 512 * 1024, ContentSha));
        Require(data.GetNamedString(L"schema") == L"isekai.north_road_watch.content.v1" &&
            Utf8(data.GetNamedString(L"worldId")) == WorldId, "map resource identity differs");
        const auto terrainBinding = data.GetNamedObject(L"terrain");
        Require(terrainBinding.GetNamedString(L"file") == L"terrain.dxterrain" &&
            Utf8(terrainBinding.GetNamedString(L"sha256")) == TerrainSha &&
            terrainBinding.GetNamedNumber(L"resolution") == 129 && terrainBinding.GetNamedNumber(L"spacing") == .75,
            "terrain binding differs from the reviewed world");
        const auto assets = data.GetNamedArray(L"assets"), parts = data.GetNamedArray(L"parts"), lights = data.GetNamedArray(L"lights");
        Require(assets.Size() == AssetCount && parts.Size() == PartCount && lights.Size() == LightCount, "map resource counts differ");
        for (uint32_t i = 0; i < assets.Size(); ++i) {
            const auto a = assets.GetObjectAt(i);
            const auto file = ReadId(a, L"file");
            Require(file == "mesh-" + std::string(i < 10 ? "0" : "") + std::to_string(i) + ".glb", "mesh filename is not in this bundle");
            const auto meshPath = next.directory / file;
            Asset asset{};
            asset.path = Utf8(meshPath.generic_wstring());
            asset.sha = ReadId(a, L"sha256");
            asset.minimum = Vec(a, L"boundsMin");
            asset.maximum = Vec(a, L"boundsMax");
            Require(asset.maximum.x > asset.minimum.x && asset.maximum.y > asset.minimum.y && asset.maximum.z > asset.minimum.z,
                "asset bounds have empty extent");
            next.assets.push_back(std::move(asset));
        }
        std::set<std::string> ids;
        size_t colliderCount = 0, meshCount = 0, supportCount = 0;
        for (UINT32 n = 0; n < PartCount; ++n) {
            const auto p = parts.GetObjectAt(n);
            Part part;
            part.id = ReadId(p, L"id");
            Require(ids.insert(part.id).second, "duplicate map part identity");
            const auto local = Vec(p, L"position");
            part.position = World(local.x, local.y, local.z);
            part.size = Vec(p, L"size");
            part.rotation = Vec(p, L"rotation");
            Require(Positive(part.size) && std::abs(local.x) <= HalfExtent && std::abs(local.z) <= HalfExtent,
                "map part outside approved bounds");
            const auto role = p.GetNamedString(L"role");
            if (role == L"support") { part.role = Role::Support; ++supportCount; }
            else if (role == L"obstacle") part.role = Role::Obstacle;
            else Require(role == L"none", "unrecognized collider role");
            if (part.role != Role::None) ++colliderCount;
            const auto kind = p.GetNamedString(L"kind");
            if (kind == L"mesh") {
                ++meshCount;
                const double i = p.GetNamedNumber(L"asset");
                Require(i >= 0 && i < assets.Size() && std::floor(i) == i, "invalid mesh index");
                part.meshAsset = static_cast<int>(i);
                const auto& asset = next.assets[part.meshAsset];
                using namespace DirectX;
                const XMFLOAT3 center{ (asset.minimum.x + asset.maximum.x)*.5f,
                    (asset.minimum.y + asset.maximum.y)*.5f, (asset.minimum.z + asset.maximum.z)*.5f };
                // Authored dimensions are the collision/placement proxy, not a
                // resize factor. Preserve the GLB's original metres and pivot.
                XMStoreFloat4x4(&part.meshWorld, XMMatrixTranslation(-center.x, -center.y, -center.z) *
                    XMMatrixRotationRollPitchYaw(part.rotation.x, part.rotation.y, part.rotation.z) *
                    XMMatrixTranslation(part.position.x, part.position.y, part.position.z));
            } else {
                Require(kind == L"box", "unknown map part representation");
                part.color = Vec(p, L"color");
            }
            next.parts.push_back(std::move(part));
        }
        Require(meshCount == MeshCount && colliderCount == ColliderCount && supportCount == 5, "geometry or support totals differ");
        for (UINT32 n = 0; n < LightCount; ++n) {
            const auto l = lights.GetObjectAt(n);
            GameplayLevelPointLightDesc light{};
            light.name = "Isekai.NorthRoadWatch.Light." + ReadId(l, L"id");
            Require(ids.insert(light.name).second, "duplicate point light");
            const auto p = Vec(l, L"position");
            light.position = World(p.x, p.y, p.z);
            light.color = Vec(l, L"color");
            light.radius = static_cast<float>(l.GetNamedNumber(L"radius"));
            light.intensity = static_cast<float>(l.GetNamedNumber(L"intensity"));
            Require(light.radius > 0 && light.radius <= 48 && light.intensity > 0 && light.intensity <= 250,
                "fixture values outside supported map ranges");
            // The normal gameplay path owns its shadow/point-light budget; do
            // not enable a debug fixture mode to reproduce isolated lighting.
            light.castShadows = l.GetNamedBoolean(L"castShadows");
            next.lights.push_back(std::move(light));
        }
        content = std::move(next);
        decoded = true;
        return true;
    } catch (const std::exception& error) { Report("content", error.what()); }
    return false;
}
} // namespace Detail

inline bool PrepareTerrain(ID3D12GraphicsCommandList* cmd, const TerrainRendererLightingResources& lighting,
    const ForwardRenderTargetLayout& target) {
    using namespace Detail;
    if (terrainReady) return true;
    if (!ContentReady()) return false;
    try {
        TerrainAsset asset;
        std::string error;
        if (!AiNativeTerrainDraft::LoadPinnedDraft(content.directory / L"terrain.dxterrain", TerrainSha, asset, error))
            throw std::runtime_error(error);
        Require(asset.source.width == 129 && asset.source.height == 129 && asset.source.spacing == .75f &&
            asset.source.layerWeights.size() == 129u * 129u && asset.manualLayerWeights, "native terrain is not complete");
        // Same sampling as native physics. The pinned walkable renderer uses
        // its (00,11) triangles and vertex weights, never the source PNGs.
        asset.cookSettings.renderDownsample = asset.cookSettings.collisionDownsample = 1;
        const DirectX::XMFLOAT4 palette[] = {{.46f,.52f,.48f,1}, {.38f,.28f,.19f,1},
            {.25f,.31f,.37f,1}, {.54f,.57f,.61f,1}}; // tundra, dirt road, rock, stone road
        for (unsigned i = 0; i != std::size(palette); ++i) asset.layers[i].baseColor = palette[i];
        auto cooked = BuildTerrainCollisionHeightfield(asset);
        Require(cooked.width == 129 && cooked.height == 129 && cooked.spacing == .75f &&
            cooked.heights.size() == 129u*129u && cooked.origin.x == -HalfExtent && cooked.origin.z == -HalfExtent,
            "unexpected collision terrain frame");
        PhysicsTerrainDesc field{};
        field.ownerKey = TerrainOwnerKey;
        field.debugName = "Isekai.NorthRoadWatch.NativeTerrain";
        field.origin = World(cooked.origin.x, cooked.origin.y, cooked.origin.z);
        field.sampleCount = cooked.width;
        field.spacing = cooked.spacing;
        field.heights = std::move(cooked.heights);
        field.supportsFallbackCharacters = true;
        field.orientedStaticGround = true;
        field.sampleRevision = 0x52ca16be6abbf5c4ULL;
        field.collisionMask = DefaultPhysicsCollisionMask(field.collisionLayer);
        Require(terrain.Init(cmd, lighting, nullptr, &asset, { OriginX, OriginZ }) && terrain.PrepareForwardPipeline(target),
            "terrain visual pipeline failed");
        const auto& render = terrain.GetCookedMesh();
        Require(render.vertices.size() == field.heights.size() && render.indices.size() == 128u * 128u * 6u,
            "render/collision terrain sample counts differ");
        for (size_t i = 0; i != render.vertices.size(); ++i) {
            const auto& v = render.vertices[i].position;
            Require(v.x == field.origin.x + field.spacing * static_cast<float>(i % field.sampleCount) &&
                v.z == field.origin.z + field.spacing * static_cast<float>(i / field.sampleCount) &&
                v.y == field.heights[i] && std::isfinite(v.y), "render/collision terrain vertex mismatch");
        }
        for (uint32_t z = 0; z + 1 < field.sampleCount; ++z) {
            for (uint32_t x = 0; x + 1 < field.sampleCount; ++x) {
                const uint32_t i00 = z * field.sampleCount + x, i10 = i00 + 1;
                const uint32_t i01 = i00 + field.sampleCount, i11 = i01 + 1;
                const auto* cell = render.indices.data() + 6 * (z * (field.sampleCount - 1) + x);
                Require(cell[0] == i00 && cell[1] == i01 && cell[2] == i11 &&
                    cell[3] == i00 && cell[4] == i11 && cell[5] == i10,
                    "render terrain triangle split differs from walkable field");
            }
        }
        physicsSurface = std::move(field);
        terrainReady = true;
        std::printf("[NorthRoadWatch] terrain prepared world=%s source=%s samples=%zu\n", WorldId, TerrainSha, physicsSurface.heights.size());
        return true;
    } catch (const std::exception& error) {
        terrain.Shutdown();
        Report("terrain", error.what());
    }
    return false;
}

// Loader is the ordinary engine GLB render-asset binding. It must reject an
// unavailable slot, mismatched bounds, or animated/skinned replacement.
template<class Load> inline bool PrepareMeshes(Load&& load) {
    using namespace Detail;
    meshesReady = false;
    if (!ContentReady()) return false;
    try {
        // Validate all files before mutating the ordinary renderer asset cache.
        for (const auto& asset : content.assets)
            ReadPinned(std::filesystem::u8path(asset.path), 4u * 1024u * 1024u, asset.sha);
        for (auto& asset : content.assets) {
            asset.handle = load(asset.path, asset.minimum, asset.maximum);
            if (!asset.handle.IsValid()) throw std::runtime_error("invalid native GLB slot: " + asset.path);
        }
        meshesReady = true;
        std::printf("[NorthRoadWatch] GLBs prepared world=%s assets=%zu file-verified\n", WorldId, content.assets.size());
        return true;
    } catch (const std::exception& error) { Report("mesh", error.what()); }
    return false;
}

inline bool Ready() { return Detail::decoded && Detail::terrainReady && Detail::meshesReady; }
inline TerrainRenderer& Renderer() { return Detail::terrain; }
inline const PhysicsTerrainDesc* PhysicsSurface() { return Detail::terrainReady ? &Detail::physicsSurface : nullptr; }
inline void Shutdown() {
    if (Detail::terrainReady) Detail::terrain.Shutdown();
    Detail::terrainReady = false;
    Detail::meshesReady = false;
    Detail::physicsSurface = {};
}

inline bool AppendLevelContent(GameplayTestLevelDesc& desc) {
    if (!Ready()) return false;
    for (const auto& part : Detail::content.parts) {
        const std::string name = "Isekai.NorthRoadWatch.Part." + part.id;
        if (part.meshAsset < 0) {
            GameplayStaticVisualDesc visual{};
            visual.name = name;
            visual.position = part.position;
            visual.scale = part.size;
            visual.rotationEulerRadians = part.rotation;
            visual.color = { part.color.x, part.color.y, part.color.z, 1.0f };
            desc.staticVisuals.push_back(std::move(visual));
        }
        if (part.role != Detail::Role::None) {
            GameplayLevelPrimitiveDesc collider{};
            collider.name = name;
            collider.position = part.position;
            collider.scale = part.size;
            collider.rotationEulerRadians = part.rotation;
            collider.colliderRole = part.role == Detail::Role::Support ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall;
            collider.hasCollider = true;
            collider.hasRenderable = false;
            desc.primitives.push_back(std::move(collider));
        }
    }
    desc.pointLights.insert(desc.pointLights.end(), Detail::content.lights.begin(), Detail::content.lights.end());
    return true;
}

// No ECS renderables for architecture, furnishings or scatter. The scene
// submits this static set only when the ordinary player is in the map layer.
inline void SubmitMeshes(RenderScene& scene) {
    if (!Ready()) return;
    for (size_t i = 0; i < Detail::content.parts.size(); ++i) {
        const auto& part = Detail::content.parts[i];
        if (part.meshAsset < 0) continue;
        GltfRenderInstanceDesc instance;
        instance.asset = Detail::content.assets[part.meshAsset].handle;
        instance.worldTransform = part.meshWorld;
        instance.instanceKey = 0x4e6f727468520000ULL | (i+1);
        instance.overrideAnimationTime = true;
        scene.SubmitGltfPreview(instance, "Isekai.NorthRoadWatch.StaticMesh");
    }
}
} // namespace IsekaiNorthRoadWatch
