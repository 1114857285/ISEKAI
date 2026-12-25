#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace IsekaiVirtualGeometry {

struct OpaqueWall {
    std::array<std::array<float,3>,4> corners{};
    std::array<std::uint32_t,2> ownerBlocks{};
};
struct OpaqueWallView {
    const OpaqueWall* data{};
    std::size_t length{};
    bool empty() const noexcept { return !data||!length; }
    const OpaqueWall* begin() const noexcept { return data; }
    const OpaqueWall* end() const noexcept { return data?data+length:data; }
};

// Matches the optional command shader b2 layout. All planes have positive
// inside: four inset screen sides, original wall's back side and valid W.
struct ProjectedOpaqueWall {
    std::array<std::array<float,4>,6> planes{};
    std::array<std::uint32_t,4> owners{};
};
struct OpaqueWallConstants {
    static constexpr std::uint32_t MaxWalls=8;
    std::array<std::uint32_t,4> header{};
    std::array<ProjectedOpaqueWall,MaxWalls> walls{};
};
static_assert(sizeof(ProjectedOpaqueWall)==112);
static_assert(sizeof(OpaqueWallConstants)==912);
}
