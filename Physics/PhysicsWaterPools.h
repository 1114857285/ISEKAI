// AI_NAV_PHYSICS_WATER. Offsets following the two ping-pong particle
// pools depend on every one of these values, including in the renderer.
// Keep the host allocations and shader addresses in lockstep.
#ifdef __cplusplus
#pragma once
namespace Phys::WaterPools {
#define WATER_CAPACITY inline constexpr unsigned
#else
#define WATER_CAPACITY static const uint
#endif
WATER_CAPACITY WATER_FIELDS=39u;
// Keep the movable foam and airborne litres together in the same dense
// list. Two buffers of 655360 x 32 bytes cost 40 MiB in total.
WATER_CAPACITY dropsMax=655360u;
WATER_CAPACITY fallsMax=327680u;
WATER_CAPACITY binCount=262144u;
WATER_CAPACITY cohortCount=16384u;
WATER_CAPACITY wavePages=49152u;
#undef WATER_CAPACITY
#ifdef __cplusplus
} // namespace Phys::WaterPools
#endif
