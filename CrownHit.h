#pragma once
#include "FractureVolume.h"
#include <cstdint>
namespace CrownCity {
// What a ray, a sweep or a falling thing has met.
struct Hit {
    float distance=0.f;
    Fracture::V point{},normal{};
    std::uint32_t tile=~std::uint32_t{},body=0;
    Fracture::V travel{};
    float impulse=0,closing=0;
    bool surface=false;
    std::uint32_t combatant=~std::uint32_t{};
    bool Found() const {return tile!=~std::uint32_t{}||body!=0||surface||combatant!=~std::uint32_t{};}
};
} // namespace CrownCity
