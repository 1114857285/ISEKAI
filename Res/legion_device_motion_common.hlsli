#ifndef ISEKAI_LEGION_DEVICE_MOTION_COMMON
#define ISEKAI_LEGION_DEVICE_MOTION_COMMON

#include "legion_device_abi.hlsli"
#include "legion_resident_motion_math.hlsli"

// Both passes access the authoritative array, separated by a host UAV barrier.
// The last row is supplied by the player controller and never written here.
RWStructuredBuffer<LegionUnit> units : register(u0);
static const uint DeviceMotionPlayer = 1u;
static const uint DeviceMotionFormationCrowd = 2u;
// BeginCharacterBodyStep does not admit a launch in progress, even when the
// landing happens within this step. Clear the transient bit next motor tick.
static const uint DeviceMotionStartedAirborne = 1u << 29;

#endif
