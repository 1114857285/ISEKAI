#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>

namespace IsekaiVirtualGeometry {

// Native recording slots own fences; placements only subdivide their scratch
// resources. A flattened index must never be passed to the frame fence API.
inline constexpr std::uint32_t MaxPlacementLanes=2;
inline constexpr std::size_t NoPlacementSlot=(std::numeric_limits<std::size_t>::max)();

constexpr std::size_t PlacementSlotIndex(int physicalSlot,std::uint32_t lane,
    std::uint32_t lanes,std::size_t physicalSlotCount) noexcept {
    if (physicalSlot<0||lanes==0||lanes>MaxPlacementLanes||lane>=lanes||
        static_cast<std::size_t>(physicalSlot)>=physicalSlotCount||physicalSlotCount>NoPlacementSlot/lanes)
        return NoPlacementSlot;
    return static_cast<std::size_t>(physicalSlot)*lanes+lane;
}

constexpr std::uint64_t PlacementSlotBudget(std::uint64_t total,std::uint32_t lanes,
    std::size_t physicalSlotCount) noexcept {
    if (physicalSlotCount==0||lanes==0||lanes>MaxPlacementLanes||physicalSlotCount>NoPlacementSlot/lanes) return 0;
    return total/(physicalSlotCount*lanes);
}

}
