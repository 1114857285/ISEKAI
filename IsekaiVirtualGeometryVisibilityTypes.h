#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace IsekaiVirtualGeometry {

// A fixed leaf cut needs no screen-error selection and must not depend on
// a previous frame's page requests. Evictable or missing pages keep the
// general path even when one snapshot happens to contain most of the asset.
constexpr bool CanUseFlatResidentLeaf(bool leafOnly,std::uint32_t resident,std::uint32_t pinned,std::uint32_t pages) noexcept {
    return leafOnly&&pages!=0&&resident==pages&&pinned==pages;
}

struct VisibilityView {
    std::array<float,4> clipX{},clipY{},clipW{}; // columns of local-to-clip (D3D row-vector convention)
    std::array<float,4> viewport{}; // half width, half height, pixel threshold, minimum W guard
};
static_assert(sizeof(VisibilityView)==64);

// Same local-space XY side planes as the amplification shader. A view is
// fully contained only beyond the same floating-point guard used to reject.
struct VisibilitySidePlanes {
    std::array<std::array<float,4>,4> sides{};
    std::array<float,4> roundoffX{},roundoffY{};
};
static_assert(sizeof(VisibilitySidePlanes)==96);

struct VisibilityCullUnion {
    static constexpr std::size_t MaxViews=5; // camera + up to four sun cascades
    std::array<std::uint32_t,4> header{}; // active view count, remaining words reserved
    std::array<VisibilitySidePlanes,MaxViews> views{};
};
static_assert(sizeof(VisibilityCullUnion)==496);

// Transient ABI only. Streaming reads just the first bitmap; command generation
// reads the optional second bitmap, which marks exactly the emitted cut's pages.
struct VisibilityResultLayout {
    std::uint64_t requestOffset{}, maskBytes{}, selectedPageOffset{}, stride{};
    std::uint64_t nodeQueueOffset{};
};
constexpr VisibilityResultLayout MakeVisibilityResultLayout(std::uint32_t nodes,std::uint32_t pages,bool selectedPages,bool nodeQueue=false) noexcept {
    const auto request=(std::uint64_t{1}+nodes)*4;
    const auto mask=((std::uint64_t{pages}+31)/32)*4;
    const auto end=request+mask;
    const auto queue=nodeQueue?end:0;
    return {request,mask,selectedPages&&!nodeQueue?end:0,
        end+(nodeQueue?(std::uint64_t{nodes}+4)*4:(selectedPages?mask:0)),queue};
}
}
