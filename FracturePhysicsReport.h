#pragma once
// AI_NAV_FRACTURE_PHYSICS_SWITCH (P0-3/P0-5): what the test build's physics
// panel shows (Fracture::Device::Physics, CrownHud.cpp). mode: PhysicsMode
// (FracturePhysics.h) 0 Jolt, 1 GPU, 2 GPU one step per call (1/60 s).
namespace Fracture {
struct PhysicsReport {
    unsigned mode=0;
    bool switchable=false;
    float frameMs=0;     // CPU time of the physics each frame, smoothed (waits for the GPU included)
    float gpuStepMs=0;   // GPU solver time of a step, smoothed (GPU modes)
    float behindMs=0;    // simulated time still owed to real time
    unsigned active=0,bodies=0;
    float loadPeak=0,loadMs=0;
    unsigned weakened=0,unseated=0;
};
}
