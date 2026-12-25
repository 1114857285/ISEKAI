#pragma once

#include "AiNativeRoomAppearance.h"
#include "IsekaiDoubleBridgeContent.h"
#include "RenderFrameContext.h"

#include <map>

namespace IsekaiDoubleBridge {

inline constexpr char GuildLightPrefix[] = "Isekai.Greenfall.DoubleBridge.Guild.Light.";
// The formal scene retains its outdoor ambient when crossing the guild door.
// At the RoomSketch preview's full reference strength, native ordinary
// capture clipped the receptionist's face to white. Apply the lowest 25%
// authored brightness level as this room's production exposure calibration;
// preserve the native compiler's main/secondary ratio, geometry and radius.
inline constexpr float GuildProductionDirectLightScale = 0.25f;

namespace Detail {
inline constexpr wchar_t GuildLightingSource[] =
    L"Docs/MapBriefs20261122/GreenfallMarketTown/GuildInterior/cooked-v2/realized";
inline constexpr char GuildAppearanceSha256[] =
    "73cd050a5d0eef91386d54b4e5c8a6b0bcc66d6ca2526af0ea9b1f11d58a71c6";

inline bool GuildLightingNear(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    constexpr float tolerance = .001f;
    return std::fabs(a.x - b.x) <= tolerance && std::fabs(a.y - b.y) <= tolerance &&
        std::fabs(a.z - b.z) <= tolerance;
}

inline DirectX::XMFLOAT3 GuildLightingPlus(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return {a.x+b.x, a.y+b.y, a.z+b.z};
}

inline DirectX::XMFLOAT3 GuildLightingMinus(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
    return {a.x-b.x, a.y-b.y, a.z-b.z};
}

inline const GameplayLevelPrimitiveDesc& BoundGuildLightingHull(
    const GameplayTestLevelDesc& level, const StreetHull& hull) {
    const auto name = Detail::HullPrefix + hull.id;
    const auto& parts = level.primitives;
    const auto it = std::find_if(parts.begin(), parts.end(), [&](const auto& p) { return p.name == name; });
    Require(it != parts.end() && std::none_of(std::next(it), parts.end(), [&](const auto& p) { return p.name == name; }),
        "guild lighting requires one mounted-scene descriptor for each structural part");
    Require(it->kind == PrimitiveMeshKind::Cube && it->hasCollider && !it->hasRenderable &&
        it->colliderShape == EcsColliderShape::Box &&
        it->colliderRole == (hull.ground ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall) &&
        GuildLightingNear(it->position, hull.position) && GuildLightingNear(it->scale, hull.size) &&
        GuildLightingNear(it->rotationEulerRadians, {0, hull.yaw, 0}),
        "guild lighting collision descriptor drift");
    return *it;
}
} // namespace Detail

// Invoke after the official street is merged into the not-yet-mounted local
// scene and its meshes have been admitted. This is authored scene preparation,
// not an SDK session or proof of a live entity/pixel. On failure no light is added.
inline bool PrepareDoubleBridgeGuildLighting(const std::filesystem::path& projectRoot,
    const StreetContent& street, GameplayTestLevelDesc& target, std::string& error) {
    using namespace Detail;
    using AiNativeRoomAppearance::Target;
    try {
        const auto root = std::filesystem::canonical(projectRoot);
        const auto read = [&](const wchar_t* name, const char* sha) {
            return StreetJson::ReadPinned(StreetMember(root, std::filesystem::path(GuildLightingSource) / name), 64u * 1024u, sha);
        };
        const auto authored = read(L"appearance.program.json", GuildAppearanceSha256);
        const auto geometry = read(L"native.geometry.json", StreetGuildInteriorSha256);
        const HRESULT initResult = RoInitialize(RO_INIT_MULTITHREADED);
        struct ApartmentGuard {
            HRESULT result;
            ~ApartmentGuard() { if (SUCCEEDED(result)) RoUninitialize(); }
        } apartment{initResult};
        Require(SUCCEEDED(initResult) || initResult == RPC_E_CHANGED_MODE, "guild lighting JSON apartment unavailable");
        const auto program = StreetJson::Parse(authored);
        const auto rooms = program.GetNamedArray(L"rooms");
        Require(rooms.Size() == 1 && rooms.GetObjectAt(0).GetNamedString(L"roomId") == L"r-guild",
            "guild lighting author room does not match the active building");
        const auto recipeLights = rooms.GetObjectAt(0).GetNamedArray(L"lights");
        static constexpr unsigned lightCount = 2;
        Require(recipeLights.Size() == lightCount &&
            target.pointLights.size() <= RenderFrameContext::kMaxPointLights - lightCount,
            "guild lighting exceeds the authored scene light budget");
        std::set<std::string> anchors, lightIds;
        for (unsigned i = 0; i < recipeLights.Size(); ++i) {
            const auto r = recipeLights.GetObjectAt(i);
            const auto light = StreetJson::ReadId(r, L"lightId");
            Require(anchors.insert(StreetJson::ReadId(r, L"anchorPartId")).second && lightIds.insert(light).second &&
                std::none_of(target.pointLights.begin(), target.pointLights.end(),
                    [&](const auto& l) { return l.name == GuildLightPrefix + light; }),
                "guild lighting duplicates an emitter or fixture");
        }

        const auto sourceParts = StreetJson::Parse(geometry).GetNamedArray(L"parts");
        std::map<std::string, StreetJson::Json> byId;
        for (unsigned i = 0; i < sourceParts.Size(); ++i) {
            const auto row = sourceParts.GetObjectAt(i);
            Require(byId.emplace(StreetJson::ReadId(row, L"partId"), row).second, "guild lighting geometry reuses a part ID");
        }
        const auto hullFor = [&](const std::string& id) -> const StreetHull* {
            const auto it = std::find_if(street.hulls.begin(), street.hulls.end(), [&](const auto& h) { return h.id == id; });
            return it == street.hulls.end() ? nullptr : &*it;
        };
        // Compute the only translation from a retained structural floor. Each
        // other host box and actual chandelier mesh must independently agree.
        const auto* floor = hullFor("vertical-part-1");
        Require(floor && floor->ground, "guild lighting is missing the formal floor anchor");
        const auto translation = GuildLightingMinus(BoundGuildLightingHull(target, *floor).position,
            StreetJson::Vec(byId.at(floor->id), L"position"));
        std::vector<Target> currentTargets;
        std::set<std::string> boxIds;
        unsigned excludedSiteGuards = 0;
        for (const auto& [id, row] : byId) {
            if (id.rfind("vertical-part-", 0) != 0) continue;
            const auto role = StreetJson::ReadId(row, L"semanticRole");
            const auto room = StreetJson::ReadId(row, L"roomId");
            const auto* hull = hullFor(id);
            if (role == "site_guard" && room == "r-guild-apron") {
                // The connected draft's three guards belonged to its apron
                // staging, not this ordinary street's open frontage.
                Require(!hull, "standalone apron guard was mounted into the formal street");
                ++excludedSiteGuards;
                continue;
            }
            Require(hull && (room == "r-guild" || room == "r-guild-apron"),
                "guild lighting has no adopted hull for a required structural part");
            const auto& bound = BoundGuildLightingHull(target, *hull);
            const auto intent = StreetJson::ReadId(row, L"traversalRole");
            Require(row.GetNamedBoolean(L"colliderRequested") && row.GetNamedString(L"primitiveKind") == L"box" &&
                (intent == "support" || intent == "obstacle") &&
                (intent == "support") == (bound.colliderRole == PhysicsColliderRole::Ground) &&
                GuildLightingNear(bound.position, GuildLightingPlus(StreetJson::Vec(row, L"position"), translation)) &&
                GuildLightingNear(bound.scale, StreetJson::Vec(row, L"size")) &&
                GuildLightingNear(bound.rotationEulerRadians, StreetJson::Vec(row, L"rotationEulerRadians")),
                "guild lighting authored/scene hull alignment or role mismatch");
            Target t;
            t.bindingIdentity = bound.name; // Descriptor identity, not an Editor/Runtime handle.
            t.roomId = room;
            t.levelId = StreetJson::ReadId(row, L"levelId");
            t.sourceId = StreetJson::ReadId(row, L"sourceId");
            t.part.partId = id;
            t.part.semanticRole = role;
            t.part.primitiveKind = "box";
            t.part.traversalRole = intent;
            t.part.colliderRequested = bound.hasCollider;
            t.part.position = bound.position;
            t.part.size = bound.scale;
            t.part.rotationEulerRadians = bound.rotationEulerRadians;
            boxIds.insert(id);
            currentTargets.push_back(std::move(t));
        }
        Require(excludedSiteGuards == 3 && boxIds.size() == 15 &&
            std::none_of(street.hulls.begin(), street.hulls.end(), [&](const auto& h) {
                return h.id.rfind("vertical-part-", 0) == 0 && boxIds.count(h.id) == 0;
            }), "guild lighting structural target set diverges from the adopted rooms");

        for (const auto& id : anchors) {
            const auto& row = byId.at(id);
            const auto instance = std::find_if(street.instances.begin(), street.instances.end(),
                [&](const auto& i) { return i.id == id; });
            Require(instance != street.instances.end() && instance->asset < street.assets.size() &&
                std::abs(instance->yaw) < .00001f && row.GetNamedString(L"primitiveKind") == L"static_mesh" &&
                row.GetNamedString(L"semanticRole") == L"mounted_decoration" && !row.GetNamedBoolean(L"colliderRequested") &&
                GuildLightingNear(StreetJson::Vec(row, L"rotationEulerRadians"), {}),
                "guild lighting fixture instance is missing or does not match the mounted type");
            const auto source = row.GetNamedObject(L"mesh");
            const auto& mesh = street.assets[instance->asset];
            const auto relative = StreetJson::Utf8(source.GetNamedString(L"path"));
            Require(mesh.sha == StreetJson::ReadId(source, L"sha256") &&
                mesh.path == StreetJson::Utf8(StreetMeshMember(root, relative).generic_wstring()) &&
                GuildLightingNear(mesh.minimum, StreetJson::Vec(source, L"boundsMin")) &&
                GuildLightingNear(mesh.maximum, StreetJson::Vec(source, L"boundsMax")),
                "guild lighting chandelier path, hash or bounds disagree with the placed mesh");
            const auto sum = GuildLightingPlus(mesh.minimum, mesh.maximum);
            const auto center = GuildLightingPlus(instance->position, {sum.x*.5f, sum.y*.5f, sum.z*.5f});
            const auto size = GuildLightingMinus(mesh.maximum, mesh.minimum);
            Require(GuildLightingNear(center, GuildLightingPlus(StreetJson::Vec(row, L"position"), translation)) &&
                GuildLightingNear(size, StreetJson::Vec(row, L"size")),
                "guild lighting chandelier moved independently of the authored room");
            Target t;
            t.bindingIdentity = instance->id;
            t.part.partId = id;
            t.part.anchorPartId = StreetJson::ReadId(row, L"anchorPartId");
            t.part.primitiveKind = "static_mesh";
            t.part.semanticRole = "mounted_decoration";
            t.part.traversalRole = "none";
            t.part.colliderRequested = false;
            t.part.position = center;
            t.part.size = size;
            t.part.mesh.assetId = StreetJson::ReadId(source, L"assetId");
            t.part.mesh.path = relative;
            t.part.mesh.sha256 = mesh.sha;
            t.part.mesh.boundsMin = mesh.minimum;
            t.part.mesh.boundsMax = mesh.maximum;
            currentTargets.push_back(std::move(t));
        }

        const auto compiled = AiNativeRoomAppearance::CompileProgram(authored, currentTargets, 0, lightCount);
        if (!compiled.valid) throw std::runtime_error("guild lighting native compile rejected: " + compiled.errorCode);
        Require(compiled.lights.size() == lightCount && compiled.surfaces.empty() && compiled.structuralVisuals.empty(),
            "guild lighting compiler output is not the expected direct-light plan");
        std::vector<GameplayLevelPointLightDesc> next;
        for (const auto& light : compiled.lights) {
            const auto& v = light.fixtureVolume;
            Require(lightIds.erase(light.lightId) == 1 && anchors.erase(light.anchorPartId) == 1 &&
                light.castShadows && v.enabled && v.occlusionProfile == 0 &&
                v.receiverCount == 2 && v.blockerCount == 11 &&
                AiNativeFixtureLighting::ValidateReceiverRegion(v) && AiNativeFixtureLighting::ValidateBlockers(v) &&
                AiNativeFixtureLighting::ContainsReceiver(v, light.position),
                "guild lighting did not compile a fully bounded formal fixture");
            GameplayLevelPointLightDesc out;
            out.name = GuildLightPrefix + light.lightId;
            out.position = light.position;
            out.color = light.colorLinear;
            out.radius = light.radiusMeters;
            out.intensity = light.intensityRelative * GuildProductionDirectLightScale;
            // The recipe still requests six-face mesh shadows. Production
            // currently consumes only receiver-clipped direct light with exact
            // architectural boxes; it never enables the SDK preview override.
            out.castShadows = false;
            out.fixtureVolume = v;
            next.push_back(std::move(out));
        }
        target.pointLights.insert(target.pointLights.end(), std::make_move_iterator(next.begin()),
            std::make_move_iterator(next.end()));
        error.clear();
        return true;
    } catch (const std::exception& ex) {
        error = ex.what();
    }
    return false;
}

} // namespace IsekaiDoubleBridge
