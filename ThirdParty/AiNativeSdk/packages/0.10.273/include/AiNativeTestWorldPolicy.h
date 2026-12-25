#pragma once
#include <array>
#include <cstring>

// Publisher-owned lifecycle policy; a request flag is not isolation evidence.
// Engine bindings must report their actual scheduler and data/UI execution.
namespace AiNativeTestWorld {
inline constexpr const char* RuntimeRole = "independent_test_world";
inline constexpr const char* PolicyVersion = "1.0.0";
inline constexpr std::array<const char*, 10> Systems = {{
    "InputCameraSystem", "PhysicsBoundarySystem", "AnimationStateSystem",
    "ThirdPersonPlayerSystem", "AnimationSystem", "AnimationIkSystem",
    "TransformSystem", "ThirdPersonCameraSystem", "RepresentationSystem",
    "RenderSubmitSystem"
}};
inline bool AllowsSystem(const char* name) {
    if (!name) return false;
    for (const char* allowed : Systems) if (std::strcmp(name, allowed) == 0) return true;
    return false;
}
}
