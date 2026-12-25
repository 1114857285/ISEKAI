#pragma once
// AI_NAV_PHYSICS_AFLOAT
// Weight and buoyancy are one law: a body in water weighs what it weighs in
// air, less the weight of the water it pushes aside (Archimedes). So the lift
// is worked out where the weight is, in the solver, in the same step, with the
// same gravity, and from the pose that the body has in that step. The world
// only says what the water is like at the body: a plane, and how it runs.
//
// It used to come from outside as a push "for so many seconds". Pushes add up:
// with steps of 1/90 s and pushes of 1/60 s ice rode on one and a half times
// its lift, and the faster the frames the higher.
//
// Units: metres, tonnes, seconds (kN). Water is 1 t/m^3.
#include <cstdint>

namespace Phys {
struct Afloat {
    std::uint32_t id = 0;        // the body: its id in the world, its slot in the solver
    float level = 0;             // height of the water's plane where the body's centre of mass is
    float flow[2] = {};          // m/s, x and z
    float slope[2] = {};         // rise of the plane per metre of x and z
    float half[3] = {};          // the box around what pushes water aside, in the body's frame,
    float offset[3] = {};        // and its middle from the centre of mass
    float volume = 0;            // m^3 that it pushes aside when all of it is under
    float drag = 1.2f;           // of the face of a cube of that volume; 0: someone else does the drag
    bool round = false;          // a lump (as an ellipsoid), else a box
};
} // namespace Phys
