#pragma once

// Optional game-owned rim presentation and physical pieces for the one pinned
// Greenfall visit. The owner prepares the original terrain; no additional
// heightfield or camera behavior is introduced here.
#include "IsekaiNorthRoadWatchContent.h"
#include "PhysicsWorld.h"
#include <DirectXMath.h>
#include <exception>
#include <filesystem>
#include <iterator>
#include <string>
#include <string_view>

namespace GreenfallLandscape {
struct WallSpec {
    DirectX::XMFLOAT3 position, half;
    float yaw;
};
#include "Res/IsekaiSandbox/GreenfallDoubleBridge/Landscape/NorthValleyAtlasR1/GreenfallLandscapeData.inl"
#include "Res/IsekaiSandbox/GreenfallDoubleBridge/TownGround/NorthValleyUpstreamR1/PerimeterCompatibleGround.inl"

// Far basin joins every edge vertex of the same actual gameplay heightfield.
// Behind the north spurs are fail-safe bodies, not another renderable fence.
inline constexpr char kMeshPath[] = "Res/IsekaiSandbox/GreenfallDoubleBridge/Landscape/NorthValleyAtlasR1/greenfall-rim.glb";
inline constexpr uint64_t kColliderOwnerBase = 0x4752464c52494d00ull; // GRFLRIM + index

inline bool ValidateBoundAsset(const std::filesystem::path& project, std::string_view liveGroundSha,
    std::string& error) {
    // The upstream earthwork is interior-only and preserves the full heightfield
    // seam. No other terrain revision may reuse a perimeter by appearance alone.
    if (liveGroundSha != kGroundSha && liveGroundSha != kUpstreamJoinGroundSha) {
        error = "Greenfall perimeter was built for a different native ground";
        return false;
    }
    try {
        const auto asset = project / kMeshPath;
        const auto bytes = IsekaiNorthRoadWatch::Detail::ReadPinned(asset, 7u * 1024u * 1024u, kMeshSha);
        if (bytes.size() < 20 || bytes.compare(0, 4, "glTF") != 0) {
            error = "Greenfall rim asset is not the pinned native GLB";
            return false;
        }
        return true;
    }
    catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

// Submit after the ECS's scene colliders, before FinalizeBodies, iff the bound
// Greenfall visit owns the world and its verified mesh is resident. Owner keys
// are not ECS IDs. Not submitting on exit lets the physics visit retire them.
inline void SubmitWallBodies(PhysicsWorld& world) {
    for (std::size_t i = 0; i < std::size(kWalls); ++i) {
        const auto& src = kWalls[i];
        PhysicsBodyDesc body{};
        body.ownerKey = kColliderOwnerBase + i + 1;
        body.debugName = "Isekai.Greenfall.PhysicalRim";
        body.role = PhysicsColliderRole::Wall;
        body.materialId = PhysicsMaterialId::StaticWorld;
        body.center = src.position;
        body.halfExtents = src.half;
        DirectX::XMStoreFloat4(&body.rotation, DirectX::XMQuaternionRotationAxis(
            DirectX::XMVectorSet(0, 1, 0, 0), src.yaw));
        world.AddBody(body);
    }
}
inline bool OwnsWall(uint64_t ownerKey) {
    return ownerKey > kColliderOwnerBase && ownerKey <= kColliderOwnerBase + std::size(kWalls);
}
} // namespace GreenfallLandscape
