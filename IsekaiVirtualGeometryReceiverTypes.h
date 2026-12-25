#pragma once

#include <array>
#include <cstdint>

namespace IsekaiVirtualGeometry {

// Command shader b3: all planes are positive on the potential receiver side.
// Four rows of eight shadow-XY planes transformed into the asset coordinate
// system. A zero count leaves that cascade's existing cull untouched.
struct ReceiverCullConstants {
    static constexpr unsigned PlaneLimit=8;
    std::array<std::uint32_t,4> counts{};
    std::array<std::array<std::array<float,4>,PlaneLimit>,4> planes{};
};
static_assert(sizeof(ReceiverCullConstants)==528);
}
