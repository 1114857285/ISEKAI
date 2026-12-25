#pragma once

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <string_view>

// Consumer-owned addresses of the six regional local towns. An address is not
// an admission: only accepted content may add portals (see the separate gate).
namespace IsekaiRegionalSettlement {
    struct Location {
        const char* node;       // strategic identity, existing localization key
        const char* layer;      // unique local scene identity
        float originX, originZ; // game world metres, not the 3 m building grid
        float mapX, mapZ;       // authored strategic coordinates before scaling
    };
    inline constexpr float PartitionHalfMeters = 96.0f;
    inline constexpr std::array<Location, 6> Locations{{
        {"IronfordMajorTown",       "IronfordLocalScene",        6200, 0,   12,   -4},
        {"SunmarketTradeStop",      "SunmarketLocalScene",       6460, 0,   -8,    7},
        {"DuskwoodThornLordManor",  "DuskwoodManorLocalScene",   6720, 0, -146,  -44},
        {"FrostmereFishingVillage", "FrostmereVillageLocalScene",6980, 0, -130,   62},
        {"SunglassScaleSageOasis",  "SunglassOasisLocalScene",   7240, 0,  224, -132},
        {"SunglassOasisCouncil",    "SunglassCouncilLocalScene", 7500, 0,  220, -139}
    }};
    inline constexpr const Location* FindByNode(std::string_view node) {
        for (const auto& place : Locations) if (node == place.node) return &place;
        return nullptr;
    }
    inline constexpr const Location* FindByLayer(std::string_view layer) {
        for (const auto& place : Locations) if (layer == place.layer) return &place;
        return nullptr;
    }
    inline constexpr const Location* At(float x, float z) {
        for (const auto& place : Locations) {
            if (x >= place.originX - PartitionHalfMeters && x <= place.originX + PartitionHalfMeters &&
                z >= place.originZ - PartitionHalfMeters && z <= place.originZ + PartitionHalfMeters)
                return &place;
        }
        return nullptr;
    }
    inline DirectX::XMFLOAT3 Meters(const Location& place, float x, float y, float z) {
        return {place.originX + x, y, place.originZ + z};
    }
    constexpr bool AddressesAreDisjoint() {
        for (std::size_t i = 0; i < Locations.size(); ++i) {
            const auto& a = Locations[i];
            if (At(a.originX, a.originZ) != &Locations[i]) return false;
            for (std::size_t j = i+1; j < Locations.size(); ++j) {
                const auto& b = Locations[j];
                if (std::string_view(a.node) == b.node || std::string_view(a.layer) == b.layer) return false;
                const float dx = a.originX-b.originX, dz = a.originZ-b.originZ;
                if (dx >= -2*PartitionHalfMeters && dx <= 2*PartitionHalfMeters &&
                    dz >= -2*PartitionHalfMeters && dz <= 2*PartitionHalfMeters) return false;
            }
        }
        return true;
    }
    static_assert(AddressesAreDisjoint(), "Regional settlements must not alias one another");
}
