#pragma once
#include "RoadwornEquipment.h"
#include <cmath>

namespace isekai::character::swordShield {
inline constexpr float kThrustHitReturn = .64f;
inline constexpr float kThrustMissReturn = .93f;
inline constexpr float kShoveMeters = .23f;
inline constexpr char kShoveStoppedLabel[] = "ShieldShoveStopped";
inline constexpr float kShoveStoppedAttackerHold = .035f;

constexpr bool CarriesPair(bool visualEnabled, unsigned mask, int activeSlot) {
    // An axe, bare hand or two-handed weapon doesn't inherit a move from the
    // presence of a shield or occupation. Legacy loadouts can own both slots.
    return visualEnabled && activeSlot == 1 && (mask & (0x01u | equipment::Shield)) == (0x01u | equipment::Shield)
        && !(mask & (equipment::MainWeapons & ~(0x01u | equipment::Bow)));
}

// The source geometry must already have made contact; only reject candidates.
// Test the lateral projection of the target box, not just its centre: a wide
// monster can intersect the thrust lane even with its centre outside it.
inline bool InThrustLane(float dx, float dz, float forwardX, float forwardZ, float halfX, float halfZ) {
    const float side = std::abs(dx * forwardZ - dz * forwardX);
    const float projected = std::abs(forwardZ) * halfX + std::abs(forwardX) * halfZ;
    const float front = dx * forwardX + dz * forwardZ;
    return front > 0.f && side <= .17f + projected;
}
}
