#pragma once

// Game-owned asset binding only. The author manifest is not a Runtime
// attestation; the caller must establish admission before making this visible.
#include "IsekaiDoubleBridgeServiceLayout.h"
#include "IsekaiNorthRoadWatchContent.h"
#include "IsekaiWorldUnits.h"
#include <array>
#include <cstring>
#include <cstdint>
#include <iterator>

namespace IsekaiDoubleBridge {

inline constexpr char StreetContentSha256[] = "096e1bfa498a5e5420f94cd899a0d04231db5f4411943a5a41d285e804215ef5";
inline constexpr wchar_t StreetContentPath[] = L"Res/IsekaiSandbox/GreenfallDoubleBridge/street-binding-data.v8.json";
inline constexpr wchar_t WholeTownContentPath[] = L"Res/IsekaiSandbox/GreenfallDoubleBridge/whole-town-service-envelope-r2.binding.json";
#include "Res/IsekaiSandbox/GreenfallDoubleBridge/WholeTownServiceEnvelopeR2Pin.inl"
inline constexpr char StreetDesignSha256[] = "d97f07bd7aa6710efb9ca0a07e4f74d3cfd0654ff3dac6b835c81b45946a9268";
inline constexpr char StreetTerrainSha256[] = "a5c10173771df3bfcdb669ca97cacc064002dd8693225224948290b8d6692fa5";
inline constexpr char StreetGuildInteriorSha256[] = "11b82fcbdff2143766bd483e4db79529bfa76bee0aad7cc26fb22cee1f23312e";

struct StreetMeshAsset {
    std::string path, sha;
    DirectX::XMFLOAT3 minimum, maximum;
};
struct StreetMeshInstance {
    std::string id;
    uint32_t asset;
    DirectX::XMFLOAT3 position;
    float yaw;
    DirectX::XMFLOAT4X4 world;
    unsigned repairBit=0;
    bool forwardBoundsValid=false;
    std::array<DirectX::XMFLOAT4,8> forwardWorldCorners{};
};
struct StreetHull {
    std::string id;
    DirectX::XMFLOAT3 position, size;
    float yaw;
    bool ground;
};
struct InteriorServicePose {
    std::string id;
    DirectX::XMFLOAT3 position;
    float yaw;
    bool actor;
    std::string newPropLabel;
};
struct InteriorReplacement {
    std::string id;
    std::vector<InteriorServicePose> services;
    std::vector<std::string> retirePrefixes, retireVisualIds;
};
struct StreetContent {
    std::vector<StreetMeshAsset> assets;
    std::vector<StreetMeshInstance> instances;
    std::vector<StreetHull> hulls;
    std::vector<InteriorReplacement> interiorReplacements;
    std::vector<uint32_t> millMotionAssets;
    StreetServiceLayout services{};
};

namespace Detail {
namespace StreetJson = IsekaiNorthRoadWatch::Detail;
using StreetJson::Require;
inline constexpr char HullPrefix[] = "Isekai.Greenfall.DoubleBridge.Hull.";
inline constexpr size_t StreetMeshLimit = 16u * 1024u * 1024u;

inline bool StreetSha(std::string_view value) {
    return value.size() == 64 && value.find_first_not_of("0123456789abcdef") == std::string_view::npos;
}
inline std::string StreetId(const StreetJson::Json& row) {
    const auto id = StreetJson::ReadId(row, L"id");
    Require(id.size() <= 80 && id.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_") == std::string::npos,
        "double bridge object identity is not a local asset ID");
    return id;
}
inline std::filesystem::path StreetMember(const std::filesystem::path& root, const std::filesystem::path& relative) {
    Require(!relative.has_root_path() && relative.lexically_normal() == relative,
        "double bridge member is not a canonical project path");
    const auto expected = root / relative;
    const auto resolved = std::filesystem::canonical(expected);
    Require(resolved == expected && std::filesystem::is_regular_file(resolved),
        "double bridge member redirects out of its authored path");
    return resolved;
}
inline std::filesystem::path StreetMeshMember(const std::filesystem::path& root, std::string_view path) {
    // The weighed market prop is an explicitly pinned reuse. No other author
    // paths may navigate through documentation or contain relative traversal.
    constexpr std::string_view market = "Docs/MapBriefs20261122/GreenfallMarketTown/../GreenfallCanalGate/MarketArt/greenfall-market-stall.glb";
    if (path == market)
        return StreetMember(root, L"Docs/MapBriefs20261122/GreenfallCanalGate/MarketArt/greenfall-market-stall.glb");
    constexpr std::string_view authorRoot = "Res/IsekaiSandbox/GreenfallDoubleBridge/";
    constexpr std::string_view guildRoot = "Res/AiNative/GDBi/";
    const bool authored = path.substr(0, authorRoot.size()) == authorRoot;
    const bool guild = path.substr(0, guildRoot.size()) == guildRoot;
    Require((authored || guild) && path.size() < 240 && path.size() > 4 && path.substr(path.size() - 4) == ".glb" &&
        path.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_/.") == std::string_view::npos &&
        path.find("/../") == std::string_view::npos && path.find("/./") == std::string_view::npos,
        "double bridge mesh is outside the approved asset roots");
    return StreetMember(root, std::filesystem::u8path(path.begin(), path.end()));
}
inline uint32_t StreetLe32(const std::string& data, size_t offset) {
    const auto* p = reinterpret_cast<const unsigned char*>(data.data() + offset);
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8u) | (uint32_t(p[2]) << 16u) | (uint32_t(p[3]) << 24u);
}
inline void VerifyStreetMeshBytes(const std::string& bytes) {
    Require(bytes.size() >= 24 && StreetLe32(bytes, 0) == 0x46546c67u && StreetLe32(bytes, 4) == 2 &&
        StreetLe32(bytes, 8) == bytes.size() && StreetLe32(bytes, 16) == 0x4e4f534au &&
        StreetLe32(bytes, 12) > 0 && StreetLe32(bytes, 12) % 4 == 0 && StreetLe32(bytes, 12) <= bytes.size() - 20,
        "double bridge mesh is not a complete GLB v2 payload");
}
inline float StreetYaw(double value) {
    Require(std::isfinite(value) && std::abs(value) <= 6.284, "double bridge yaw is not in radians");
    return static_cast<float>(value);
}
inline bool StreetInsideTerrainXZ(float x, float z, bool whole = false) {
    if(whole) return x >= 349.5f && x <= 637.5f && z >= -136.5f && z <= 151.5f;
    // Extents of the source pinned above, and the production support split.
    return x >= 465.f && x <= 559.875f && z >= -64.5f && z <= 79.5f;
}
inline bool StreetInsideTerrain(const DirectX::XMFLOAT3& p, bool whole = false) {
    return StreetInsideTerrainXZ(p.x, p.z, whole) && p.y >= (whole ? -2.0f : -.50f) && p.y <= 20.f;
}
inline void VerifyStreetBounds(const DirectX::XMFLOAT3& position, float yaw,
    const DirectX::XMFLOAT3& lo, const DirectX::XMFLOAT3& hi, bool whole = false) {
    const float c = std::cos(yaw), s = std::sin(yaw);
    for (const float x : {lo.x, hi.x}) for (const float z : {lo.z, hi.z}) {
        Require(StreetInsideTerrainXZ(position.x + c*x + s*z, position.z - s*x + c*z, whole),
            "double bridge occupied extent lies outside the pinned ground");
    }
}

// Caller must already have verified the frozen descriptor's full hash.
inline StreetContent DecodeStreetContent(const std::filesystem::path& root, const StreetJson::Json& data, bool whole = false) {
    Require(data.GetNamedString(L"schema") == (whole ? L"isekai.project_candidate_whole_town_binding.v1" : L"isekai.project_candidate_street_binding.v1") &&
        data.GetNamedString(L"owner") == L"GreenfallVillage" && !data.GetNamedBoolean(L"authorizedRuntime") &&
        StreetJson::ReadId(data, L"designSha256") == StreetDesignSha256 &&
        StreetJson::ReadId(data, L"terrainSha256") == StreetTerrainSha256 &&
        StreetJson::ReadId(data, L"guildInteriorSha256") == StreetGuildInteriorSha256,
        "double bridge candidate identities are inconsistent");
    if(whole) Require(StreetJson::ReadId(data,L"wholeGroundSha256")==WholeTownGroundSha256,
        "whole town binding does not name the adopted ground");
    const auto assets = data.GetNamedArray(L"assets"), instances = data.GetNamedArray(L"instances"), hulls = data.GetNamedArray(L"hulls");
    const uint32_t numAssets = assets.Size(), numInstances = instances.Size(), numHulls = hulls.Size();
    Require(numAssets > 0 && numAssets <= numInstances + (whole?5u:0u) && numInstances <= (whole?384u:192u) &&
        numHulls > 0 && numHulls <= (whole?384u:192u),"double bridge content exceeds its admitted scene budget");

    StreetContent next;
    next.assets.reserve(numAssets);
    std::set<std::filesystem::path> usedPaths;
    for (uint32_t i = 0; i < numAssets; ++i) {
        const auto row = assets.GetObjectAt(i);
        const auto relative = StreetJson::Utf8(row.GetNamedString(L"path"));
        const auto file = StreetMeshMember(root, relative);
        StreetMeshAsset asset { StreetJson::Utf8(file.generic_wstring()), StreetJson::ReadId(row, L"sha"),
            StreetJson::Vec(row, L"min"), StreetJson::Vec(row, L"max") };
        const auto& lo = asset.minimum;
        const auto& hi = asset.maximum;
        const bool water = whole && relative == "Res/IsekaiSandbox/GreenfallDoubleBridge/RiverCrossings/NorthValleyR1/mill-river.glb";
        Require(usedPaths.insert(file).second && StreetSha(asset.sha) && lo.x < hi.x &&
            (lo.y < hi.y || (water && lo.y == hi.y)) && lo.z < hi.z,
            "double bridge asset has a duplicate path, invalid pin or invalid metre bounds");
        try { VerifyStreetMeshBytes(StreetJson::ReadPinned(file, StreetMeshLimit, asset.sha)); }
        catch (const std::exception& e) { throw std::runtime_error(asset.path + ": " + e.what()); }
        next.assets.push_back(std::move(asset));
    }

    std::set<std::string> ids;
    std::vector<bool> usedAssets(numAssets, false);
    next.instances.reserve(numInstances);
    for (uint32_t i = 0; i < numInstances; ++i) {
        const auto row = instances.GetObjectAt(i);
        StreetMeshInstance instance{};
        instance.id = StreetId(row);
        instance.position = StreetJson::Vec(row, L"at");
        instance.yaw = StreetYaw(row.GetNamedNumber(L"yaw"));
        if(whole){
            const auto bit=row.GetNamedNumber(L"repairBit");
            Require(bit==0||bit==1||bit==2||bit==4,"invalid persisted house repair asset condition");
            Require(bit==0||instance.id.rfind("repair-home-",0)==0,"only repair-home meshes may use the repair condition");
            instance.repairBit=static_cast<unsigned>(bit);
        }
        const auto index = row.GetNamedNumber(L"asset");
        Require(ids.insert(instance.id).second && index >= 0 && index < numAssets && index == std::floor(index) &&
            StreetInsideTerrain(instance.position,whole), "double bridge instance has duplicate ID, bad asset or bad placement");
        instance.asset = static_cast<uint32_t>(index);
        const auto& asset = next.assets[instance.asset];
        VerifyStreetBounds(instance.position, instance.yaw, asset.minimum, asset.maximum,whole);
        usedAssets[instance.asset] = true;
        // The authored model origin is in world coordinates. Mesh bounds are
        // validation data only; do not move the pivot or scale to the hull.
        using namespace DirectX;
        XMStoreFloat4x4(&instance.world, XMMatrixRotationY(instance.yaw) *
            XMMatrixTranslation(instance.position.x, instance.position.y, instance.position.z));
        next.instances.push_back(std::move(instance));
    }
    if(whole){
        const auto millAssets=data.GetNamedArray(L"millMotionAssets");
        Require(millAssets.Size()==0||millAssets.Size()==5,"partial live mill model set");
        for(uint32_t i=0;i<millAssets.Size();++i){
            const auto index=millAssets.GetNumberAt(i);
            Require(index>=0&&index<numAssets&&index==std::floor(index)&&!usedAssets[static_cast<size_t>(index)],
                "duplicate or statically rendered live mill part");
            usedAssets[static_cast<size_t>(index)]=true;
            next.millMotionAssets.push_back(static_cast<uint32_t>(index));
        }
    }
    Require(std::all_of(usedAssets.begin(), usedAssets.end(), [](bool used) { return used; }),
        "double bridge contains an unused asset binding");

    next.hulls.reserve(numHulls);
    ids.clear();
    unsigned groundCount = 0;
    for (uint32_t i = 0; i < numHulls; ++i) {
        const auto row = hulls.GetObjectAt(i);
        StreetHull hull { StreetId(row), StreetJson::Vec(row, L"at"), StreetJson::Vec(row, L"size"),
            StreetYaw(row.GetNamedNumber(L"yaw")), row.GetNamedBoolean(L"ground") };
        Require(ids.insert(hull.id).second && StreetInsideTerrain(hull.position,whole) && StreetJson::Positive(hull.size),
            "double bridge hull has duplicate ID, bad size or bad placement");
        const DirectX::XMFLOAT3 lo{-.5f*hull.size.x, -.5f*hull.size.y, -.5f*hull.size.z};
        const DirectX::XMFLOAT3 hi{ .5f*hull.size.x,  .5f*hull.size.y,  .5f*hull.size.z};
        VerifyStreetBounds(hull.position, hull.yaw, lo, hi, whole);
        if (hull.ground) {
            Require(hull.size.y <= .5f, "double bridge ground proxy is not a structural platform");
            ++groundCount;
        }
        next.hulls.push_back(std::move(hull));
    }
    Require(groundCount == (whole?WholeTownGroundBodyCount:3u), "double bridge missing authored apron/guild/interior support surfaces");
    if (whole) {
        const auto interiors = data.GetNamedArray(L"interiorReplacements");
        Require(interiors.Size()<=7,"unexpected double bridge interior count");
        std::set<std::string> allBuildingIds, allServiceIds;
        for (uint32_t i=0;i<interiors.Size();++i) {
            const auto row=interiors.GetObjectAt(i);
            InteriorReplacement replacement;
            replacement.id=StreetJson::ReadId(row,L"buildingId");
            Require(allBuildingIds.insert(replacement.id).second,"duplicate interior identity");
            const auto aperture=row.GetNamedObject(L"door");
            const double height=aperture.GetNamedNumber(L"height"), width=aperture.GetNamedNumber(L"width");
            Require(std::isfinite(height)&&std::isfinite(width)&&
                height>=IsekaiWorldUnits::MinimumDoorClearHeightMeters &&
                width>=IsekaiWorldUnits::MinimumDoorClearWidthMeters,
                "double bridge service doorway is below the shared human scale");
            const auto services=row.GetNamedArray(L"services");
            Require(services.Size()>0&&services.Size()<=16,"missing room service identities");
            for (uint32_t j=0;j<services.Size();++j) {
                const auto s=services.GetObjectAt(j);
                const auto kind=s.GetNamedString(L"kind");
                const auto serviceId=StreetJson::ReadId(s,L"id");
                const auto at=StreetJson::Vec(s,L"at");
                Require((kind==L"staticProp"||kind==L"voxelActor"||kind==L"newStaticProp")&&allServiceIds.insert(serviceId).second&&
                    serviceId.rfind("Isekai.Greenfall.",0)==0&&StreetInsideTerrain(at,true),"bad room service identity or position");
                auto label=kind==L"newStaticProp" ? StreetJson::Utf8(s.GetNamedString(L"label")) : std::string{};
                Require(kind!=L"newStaticProp"||(!label.empty()&&label.size()<=100&&
                    label.find_first_of("\r\n\t")==std::string::npos),"new ordinary service lacks a bound gameplay label");
                replacement.services.push_back({serviceId,at,StreetYaw(s.GetNamedNumber(L"yaw")),kind==L"voxelActor",std::move(label)});
            }
            const auto decodeNames=[&](const wchar_t* name,auto& target){
                const auto field=row.GetNamedArray(name);
                Require(field.Size()<=16,"too many room object retirements");
                for(uint32_t j=0;j<field.Size();++j){
                    const auto id=StreetJson::Utf8(field.GetStringAt(j));
                    Require(id.rfind("Isekai.Greenfall.",0)==0&&id.size()>20,"bad exact room retirement name");
                    target.push_back(id);
                }
            };
            decodeNames(L"retirePrefixes",replacement.retirePrefixes);
            decodeNames(L"retireStaticVisualIds",replacement.retireVisualIds);
            next.interiorReplacements.push_back(std::move(replacement));
        }
    }

    const auto poses = data.GetNamedObject(L"gameplayPoints");
    const auto pose = [&](const wchar_t* name) {
        const StreetServicePose value{ StreetJson::Vec(poses, name), 0.f };
        Require(FiniteLocalPose(value), "double bridge service anchor lies outside the street");
        return value;
    };
    auto& points = next.services;
    points = { pose(L"arrival"), pose(L"return"), pose(L"clerk"), pose(L"notice"), pose(L"merchant"),
        pose(L"reception"), pose(L"staff"), pose(L"report") };
    Require(DistanceXZSquared(points.arrival, points.returnTrigger) >= 9.f &&
        DistanceXZSquared(points.reception, points.receptionist) >= 1.f,
        "double bridge arrival/return or guild staff/customer anchors overlap");
    const auto& a = points.arrival.point;
    const auto& r = points.returnTrigger.point;
    points.arrival.yaw = std::atan2(a.x - r.x, a.z - r.z);  // face along the actual incoming road
    points.returnTrigger.yaw = std::atan2(r.x - a.x, r.z - a.z);
    const auto& visitor = points.reception.point;
    const auto& staff = points.receptionist.point;
    points.receptionist.yaw = std::atan2(visitor.x - staff.x, visitor.z - staff.z);
    return next;
}
} // namespace Detail

inline bool LoadPinnedStreetContent(const std::filesystem::path& projectRoot, StreetContent& out, std::string& error, bool whole = false) {
    try {
        const auto root = std::filesystem::canonical(projectRoot);
        const auto index = Detail::StreetMember(root,whole ? WholeTownContentPath : StreetContentPath);
        const auto bytes = Detail::StreetJson::ReadPinned(index, (whole?512u:128u) * 1024u,whole ? WholeTownContentSha256 : StreetContentSha256);
        struct Apartment {
            HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
            ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
        } apartment;
        Detail::Require(SUCCEEDED(apartment.result) || apartment.result == RPC_E_CHANGED_MODE, "JSON apartment unavailable");
        out = Detail::DecodeStreetContent(root, Detail::StreetJson::Parse(bytes),whole);
        error.clear();
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

// Reuse the ordinary static mesh loader, including its vertex/AABB checks.
// Read and validate GPU data only after the caller's admission decision.
template<class Load>
inline bool PrepareStreetMeshHandles(const StreetContent& content, Load&& load,
    std::vector<RenderAssetHandle>& out, std::string& error) {
    try {
        Detail::Require(!content.assets.empty(), "double bridge assets have not been decoded");
        std::vector<RenderAssetHandle> next;
        next.reserve(content.assets.size());
        // Repeat the pin check before handing a pathname to the same native
        // loader used by the product; the decoded fixture isn't render data.
        for (const auto& a : content.assets)
            Detail::StreetJson::ReadPinned(std::filesystem::u8path(a.path), Detail::StreetMeshLimit, a.sha);
        for (const auto& a : content.assets) {
            if(!content.interiorReplacements.empty()) {
                std::fprintf(stderr,"[DoubleBridgeContent] load %zu/%zu %s\n",next.size()+1,content.assets.size(),a.path.c_str());
                std::fflush(stderr);
            }
            auto handle = load(a.path, a.minimum, a.maximum);
            if (!handle.IsValid()) throw std::runtime_error("ordinary GLB load rejected: " + a.path);
            next.push_back(handle);
        }
        out = std::move(next);
        error.clear();
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
        return false;
    }
}

inline bool BindAdoptedStreetContent(GameplayTestLevelDesc& level, const StreetContent& content,
    GameplayTestLevelDesc* entryScene = nullptr) {
    if (content.hulls.empty() || content.instances.empty() ||
        std::any_of(level.primitives.begin(), level.primitives.end(), [](const auto& row) {
            return row.name.compare(0, sizeof(Detail::HullPrefix)-1, Detail::HullPrefix) == 0;
        })) return false;
    const bool mountMill = content.millMotionAssets.size()==5;
    constexpr char oldGateCallerCollider[] = "Isekai.Greenfall.Asset.House.GateCaller.Collision";
    const auto oldGateCallerVisual=[](const GameplayStaticVisualDesc& row) {
        return row.name.rfind("Isekai.Greenfall.Asset.House.GateCaller.",0)==0;
    };
    if (mountMill) {
        const auto* oldHouse=Detail::UniqueNamed(level.primitives,oldGateCallerCollider);
        const auto at=[](float a,float b){ return std::abs(a-b)<.002f; };
        // Exact legacy solid observed in the native closed/open door A/B.
        // Admit only the known mill footprint replacement, not a prefix-wide
        // removal of gameplay characters or neighbouring houses.
        if (!oldHouse || !oldHouse->hasCollider || oldHouse->hasRenderable ||
            oldHouse->colliderRole!=PhysicsColliderRole::Wall || oldHouse->colliderShape!=EcsColliderShape::Box ||
            !at(oldHouse->position.x,434.85f) || !at(oldHouse->position.z,-24.45f) ||
            !at(oldHouse->scale.x,6.8f) || !at(oldHouse->scale.z,5.4f) ||
            std::none_of(level.staticVisuals.begin(),level.staticVisuals.end(),oldGateCallerVisual)) return false;
    }
    for(const auto& interior:content.interiorReplacements) {
        for(const auto& service:interior.services) {
            // Move the real service instances together with their service IDs;
            // neither an equipment prop nor a framework placeholder is a service.
            if(!service.newPropLabel.empty()) {
                if(std::any_of(level.staticProps.begin(),level.staticProps.end(),[&](const auto& x){return x.name==service.id;})) return false;
            } else if (service.actor ? Detail::UniqueNamed(level.voxelActors,service.id)==nullptr
                                     : Detail::UniqueNamed(level.staticProps,service.id)==nullptr) return false;
        }
    }
    std::vector<GameplayLevelPrimitiveDesc> hulls;
    hulls.reserve(content.hulls.size());
    for (const auto& source : content.hulls) {
        GameplayLevelPrimitiveDesc hull{};
        hull.name = Detail::HullPrefix + source.id;
        hull.position = source.position;
        hull.scale = source.size;
        hull.rotationEulerRadians = {0.f, source.yaw, 0.f};
        hull.colliderRole = source.ground ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall;
        hull.hasCollider = true;
        hull.hasRenderable = false;
        hulls.push_back(std::move(hull));
    }
    level.primitives.reserve(level.primitives.size() + hulls.size());
    // The public desk and staff positions define the interaction's facing;
    // preserve the old roles and other NPC orientations rather than guessing.
    auto poses = content.services;
    for (const auto& actor : level.voxelActors) {
        if (actor.name == Clerk) poses.clerk.yaw = actor.yaw;
        else if (actor.name == Merchant) poses.merchant.yaw = actor.yaw;
    }
    for (const auto& prop : level.staticProps) {
        if (prop.name == Notice) poses.notice.yaw = prop.yaw;
        else if (prop.name == Reception) poses.reception.yaw = prop.yaw;
        else if (prop.name == Report) poses.report.yaw = prop.yaw;
    }
    if (BindAdoptedStreetServices(level, poses, entryScene) != StreetServiceBindingResult::ReadyToMergeDescription) return false;
    if (mountMill) {
        level.primitives.erase(std::remove_if(level.primitives.begin(),level.primitives.end(),[&](const auto& row) {
            return row.name==oldGateCallerCollider;
        }),level.primitives.end());
        level.staticVisuals.erase(std::remove_if(level.staticVisuals.begin(),level.staticVisuals.end(),oldGateCallerVisual),level.staticVisuals.end());
    }
    for(const auto& interior:content.interiorReplacements) {
        const auto retire=[&](const auto& item){
            return std::any_of(interior.retirePrefixes.begin(),interior.retirePrefixes.end(),[&](const auto& prefix){
                return item.name.rfind(prefix,0)==0;
            })||std::find(interior.retireVisualIds.begin(),interior.retireVisualIds.end(),item.name)!=interior.retireVisualIds.end();
        };
        level.primitives.erase(std::remove_if(level.primitives.begin(),level.primitives.end(),retire),level.primitives.end());
        level.staticVisuals.erase(std::remove_if(level.staticVisuals.begin(),level.staticVisuals.end(),retire),level.staticVisuals.end());
        for(const auto& service:interior.services) {
            if(service.actor){auto* actor=Detail::UniqueNamed(level.voxelActors,service.id);actor->position=service.position;actor->yaw=service.yaw;}
            else if(!service.newPropLabel.empty()){
                GameplayLevelStaticPropDesc prop{};
                prop.name=service.id;prop.label=service.newPropLabel;prop.kind=EcsInteractableKind::Pickup;
                prop.position=service.position;prop.yaw=service.yaw;prop.interactableRangeMultiplier=1.35f;
                prop.oneShot=false;prop.idleMotion=false;prop.hasRenderable=false;
                level.staticProps.push_back(std::move(prop));
            }
            else {auto* prop=Detail::UniqueNamed(level.staticProps,service.id);prop->position=service.position;prop->yaw=service.yaw;}
        }
    }
    level.primitives.insert(level.primitives.end(), std::make_move_iterator(hulls.begin()), std::make_move_iterator(hulls.end()));
    return true;
}

inline void RetireSupersededLakesideGuild(GameplayTestLevelDesc& level) {
    // Only the replaced guild's art and hulls. The old building overlaps the
    // southern bridge; nearby fishing/tavern/granary support is not retired.
    const auto retired=[](const auto& row) {
        return row.name.rfind("Isekai.Greenfall.Lakeside.guild.",0)==0 ||
            row.name.rfind("Isekai.Greenfall.Lakeside.store.",0)==0 ||
            row.name.rfind("Isekai.Greenfall.Lakeside.merchant-house.",0)==0;
    };
    level.primitives.erase(std::remove_if(level.primitives.begin(),level.primitives.end(),retired),level.primitives.end());
    level.staticVisuals.erase(std::remove_if(level.staticVisuals.begin(),level.staticVisuals.end(),retired),level.staticVisuals.end());
    for(auto& actor:level.voxelActors) {
        // Keep the identity and role of the two old guild adventurers. Their
        // new standing spots sit on the official hall floor, off the entry axis.
        if(actor.name=="Isekai.Greenfall.Guild.Npc.Adventurer.ReportReader") actor.position={510.7f,1.48f,-57.0f};
        else if(actor.name=="Isekai.Greenfall.Guild.Npc.Adventurer.MapReader") actor.position={498.0f,1.48f,-58.8f};
    }
}

inline bool OpenLakesideNorthFenceFootpath(GameplayTestLevelDesc& level, bool apply) {
    // Live02 and Live04 both stopped at z~-43.43 on the signed west-bank
    // path. Live04 shows the old northern fence, whose wall is at -43.95.
    // Keep the fence, but join the new route through four existing spans on
    // the adopted map only. A two-span opening would narrow the signed 4.8 m
    // diagonal route. The original end posts and adjacent rails stay.
    constexpr std::string_view prefix="Isekai.Greenfall.Asset.Fence.North.";
    constexpr char collider[]="Isekai.Greenfall.Asset.Fence.North.Collision";
    const auto eq=[](float a,float b){return std::abs(a-b)<=.002f;};
    constexpr float gateMin=417.4166667f,gateMax=427.75f,northZ=-43.95f;
    const auto removedVisual=[&](const GameplayStaticVisualDesc& row){
        return std::string_view(row.name).substr(0,prefix.size())==prefix && eq(row.position.z,northZ) &&
            row.position.x>gateMin+.002f && row.position.x<gateMax-.002f;
    };
    const auto original=std::find_if(level.primitives.begin(),level.primitives.end(),[&](const auto& row){return row.name==collider;});
    if (original==level.primitives.end() || !original->hasCollider || original->hasRenderable ||
        original->colliderRole!=PhysicsColliderRole::Wall || original->colliderShape!=EcsColliderShape::Box ||
        !eq(original->position.x,420.f) || !eq(original->position.z,northZ) ||
        !eq(original->scale.x,46.5f) || !eq(original->scale.z,.34f) ||
        std::count_if(level.staticVisuals.begin(),level.staticVisuals.end(),removedVisual)!=14) return false;
    if (!apply) return true;
    const auto make=[&](float a,float b,const char* suffix){
        auto wall=*original;
        wall.name+=suffix;
        wall.position.x=(a+b)*.5f;
        wall.scale.x=b-a;
        return wall;
    };
    const float minX=original->position.x-original->scale.x*.5f;
    const float maxX=original->position.x+original->scale.x*.5f;
    auto west=make(minX,gateMin,".WestOfFootpath");
    auto east=make(gateMax,maxX,".EastOfFootpath");
    *original=std::move(west);
    level.primitives.push_back(std::move(east));
    level.staticVisuals.erase(std::remove_if(level.staticVisuals.begin(),level.staticVisuals.end(),removedVisual),level.staticVisuals.end());
    return true;
}

inline bool ContainsInterior(const StreetContent& content,std::string_view id){
    return std::any_of(content.interiorReplacements.begin(),content.interiorReplacements.end(),[&](const auto& room){return room.id==id;});
}

inline constexpr uint64_t kStaticStreetForwardKey=0x4752444200000000ULL;

inline void CacheStreetForwardBounds(StreetMeshInstance& instance, const DirectX::XMFLOAT3& lo,
    const DirectX::XMFLOAT3& hi) {
    using namespace DirectX;
    instance.forwardBoundsValid=false;
    if (instance.id=="mill-river" || !(lo.x<=hi.x && lo.y<=hi.y && lo.z<=hi.z)) return;
    constexpr float guardMeters=.07f;
    size_t i=0;
    const auto world=XMLoadFloat4x4(&instance.world);
    for(float x:{lo.x-guardMeters,hi.x+guardMeters})
        for(float y:{lo.y-guardMeters,hi.y+guardMeters})
            for(float z:{lo.z-guardMeters,hi.z+guardMeters}) {
                auto& p=instance.forwardWorldCorners[i++];
                XMStoreFloat4(&p,XMVector4Transform(XMVectorSet(x,y,z,1.0f),world));
                if (!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(p.w)||
                    std::abs(p.w-1.0f)>1.0e-4f) return;
            }
    instance.forwardBoundsValid=true;
}

inline const StreetMeshInstance* FindStreetForwardBounds(const StreetContent& content,
    const std::vector<RenderAssetHandle>& handles,const RenderSubmission& submission) {
    const auto key=submission.instanceKey;
    if ((key&0xffffffff00000000ULL)!=kStaticStreetForwardKey || submission.ownerEntityId ||
        submission.kind!=RenderObjectKind::GltfPreview || !submission.debugName ||
        std::strcmp(submission.debugName,"Isekai.Greenfall.DoubleBridge.StaticMesh")!=0) return nullptr;
    const size_t slot=static_cast<uint32_t>(key);
    if (slot==0 || slot>content.instances.size()) return nullptr;
    const auto& instance=content.instances[slot-1];
    return instance.forwardBoundsValid && instance.asset<handles.size() &&
        handles[instance.asset].id==submission.asset.id &&
        std::memcmp(&instance.world,&submission.worldTransform,sizeof(instance.world))==0 ? &instance : nullptr;
}

// Reject only if a single D3D clip half-space excludes every corner of the
// true renderer bound. Invalid data is drawn, and the near/screen edges keep
// a guard band. Never changes the set of shadow/physics/ID submissions.
inline bool StreetForwardIntersectsClip(const StreetMeshInstance& instance, DirectX::FXMMATRIX viewProjection) {
    using namespace DirectX;
    if (!instance.forwardBoundsValid) return true;
    uint32_t outsideEveryCorner=63u;
    for (const auto& point:instance.forwardWorldCorners) {
        XMFLOAT4 p{};
        XMStoreFloat4(&p,XMVector4Transform(XMLoadFloat4(&point),viewProjection));
        if (!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)||!std::isfinite(p.w)) return true;
        const float pad=.005f+.015f*std::abs(p.w);
        const uint32_t outside=(p.x<-p.w-pad ? 1u:0u)|(p.x>p.w+pad ? 2u:0u)|
            (p.y<-p.w-pad ? 4u:0u)|(p.y>p.w+pad ? 8u:0u)|(p.z<-pad ? 16u:0u)|(p.z>p.w+pad ? 32u:0u);
        outsideEveryCorner&=outside;
        if (!outsideEveryCorner) return true;
    }
    return false;
}

inline void SubmitStreetMeshes(RenderScene& scene, const StreetContent& content, const std::vector<RenderAssetHandle>& handles,unsigned repairMask) {
    if (handles.size() != content.assets.size() ||
        std::any_of(handles.begin(), handles.end(), [](const auto& handle) { return !handle.IsValid(); }) ||
        std::any_of(content.instances.begin(), content.instances.end(), [&](const auto& row) { return row.asset >= handles.size(); })) return;
    for (size_t i = 0; i < content.instances.size(); ++i) {
        const auto& row = content.instances[i];
        if(row.repairBit && (repairMask&row.repairBit)==0) continue;
        GltfRenderInstanceDesc instance{};
        instance.asset = handles[row.asset];
        instance.worldTransform = row.world;
        instance.instanceKey = kStaticStreetForwardKey | (i+1);
        instance.overrideAnimationTime = true;
        scene.SubmitGltfPreview(instance, "Isekai.Greenfall.DoubleBridge.StaticMesh");
    }
}
} // namespace IsekaiDoubleBridge
