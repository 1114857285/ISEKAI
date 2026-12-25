// Compile-only integration of the actual native callback/history/render hooks.
// Not an installed SDK build, executable, Runtime or pixel verification.
#include "../../Scene.cpp"
#if defined(GLB_TINT_EXPECT_LEGACY)
#if defined(ISEKAI_AI_NATIVE_MESH_TINT_BOUND)
#error Old installed SDK must not advertise a new instance tint writer.
#endif
#else
#if !defined(ISEKAI_AI_NATIVE_MESH_TINT_BOUND) || ISEKAI_AI_NATIVE_MESH_TINT_BOUND != 1
#error Expected new publisher input, finish provenance and renderer; old-SDK guard is not integration proof.
#endif
static_assert(AI_NATIVE_GLTF_INSTANCE_TINT_VERSION >= 1,"Actual renderer transport required");
static_assert(AI_NATIVE_EDITOR_MESH_TINT_VERSION >= 1,"New shared contract required");
#endif
