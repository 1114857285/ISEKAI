#pragma once

#include "GameplayTestLevel.h"
#include "IsekaiRegionalSettlement.h"
#include <algorithm>
#include <cmath>

namespace IsekaiRegionalSettlement {
    struct PortalAnchors {
        DirectX::XMFLOAT3 localArrival, localExit;         // metres relative to local partition
        DirectX::XMFLOAT3 mapEntryOffset, mapReturnOffset; // metres relative to strategic node
        float localArrivalYaw, mapReturnYaw;               // radians
    };
    struct Admission {
        std::string_view node, geometrySha256, hostReceipt;
        DirectX::XMFLOAT3 strategicCenter;
        PortalAnchors anchors;
    };
    // Release decisions only. Promote an entry by reviewed source change AFTER
    // the same native geometry, anchor pair and binding passed the project's
    // visible host/physics gate. No auto-promotion from an SDK success or a CLI flag.
    inline constexpr std::array<Admission, 0> AcceptedMaps{};

    inline bool SamePoint(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
        return a.x == b.x && a.y == b.y && a.z == b.z;
    }
    inline const Admission* AcceptedFor(const Location& place, std::string_view sha256,
        const DirectX::XMFLOAT3& center, const PortalAnchors& a) {
        if (sha256.size() != 64 || !std::all_of(sha256.begin(), sha256.end(), [](char c) {
            return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
        })) return nullptr;
        for (const auto& receipt : AcceptedMaps) {
            const auto& r = receipt.anchors;
            if (receipt.node == place.node && sha256 == receipt.geometrySha256 && !receipt.hostReceipt.empty() &&
                SamePoint(receipt.strategicCenter, center) && SamePoint(a.localArrival, r.localArrival) &&
                SamePoint(a.localExit, r.localExit) && SamePoint(a.mapEntryOffset, r.mapEntryOffset) &&
                SamePoint(a.mapReturnOffset, r.mapReturnOffset) && a.localArrivalYaw == r.localArrivalYaw &&
                a.mapReturnYaw == r.mapReturnYaw) return &receipt;
        }
        return nullptr;
    }
    // Called only after content actually loaded and validated its native bytes;
    // coordinate reservations by themselves never spawn an ECS trigger/portal.
    inline bool AppendAcceptedPortals(GameplayTestLevelDesc& desc, const Location& place,
        std::string_view nativeGeometrySha256, const DirectX::XMFLOAT3& strategicNodeWorld, const PortalAnchors& a) {
        const auto* known = FindByNode(place.node);
        if (!known || known != &place || !AcceptedFor(place, nativeGeometrySha256, strategicNodeWorld, a)) return false;
        const auto world = [&](const DirectX::XMFLOAT3& local) { return Meters(place, local.x, local.y, local.z); };
        const auto strategic = [&](const DirectX::XMFLOAT3& offset) {
            return DirectX::XMFLOAT3{strategicNodeWorld.x + offset.x, strategicNodeWorld.y + offset.y, strategicNodeWorld.z + offset.z};
        };
        GameplayLevelPortalDesc enter{}, exit{};
        enter.name = std::string("Isekai.Portal.EnterRegional.") + place.node;
        exit.name = std::string("Isekai.Portal.ReturnOverworldFromRegional.") + place.node;
        enter.label = std::string("Enter settlement: ") + place.node;
        exit.label = std::string("Leave settlement: ") + place.node;
        enter.position = strategic(a.mapEntryOffset);
        enter.destination = world(a.localArrival);
        exit.position = world(a.localExit);
        exit.destination = strategic(a.mapReturnOffset);
        if (At(enter.destination.x, enter.destination.z) != known || At(exit.position.x, exit.position.z) != known ||
            !std::isfinite(enter.destination.y) || !std::isfinite(exit.position.y) ||
            !std::isfinite(a.localArrivalYaw) || !std::isfinite(a.mapReturnYaw)) return false;
        if (std::any_of(desc.portals.begin(), desc.portals.end(), [&](const auto& existing) {
            return existing.name == enter.name || existing.name == exit.name;
        })) return false;
        enter.destinationYaw = a.localArrivalYaw;
        exit.destinationYaw = a.mapReturnYaw;
        enter.scaleMultiplier = exit.scaleMultiplier = 1.0f;
        enter.cooldownSeconds = exit.cooldownSeconds = 0.75f;
        desc.portals.push_back(enter);
        desc.portals.push_back(exit);
        return true;
    }
}
