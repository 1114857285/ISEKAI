// Standalone Crown city only. Canvas supplies unrestricted point lights,
// with no room receiver volumes, blocker lists or baked fixture probes.
#define ISEKAI_CROWN_OPAQUE 1
#define SHADOW_RECEIVER_GATHER_SOFT 1
float FixturePresentationSuppression(float3 p) { return 0; }
float FixtureVisibility(uint index, float3 p, float3 n, float3 light) { return 1; }
float2 FixtureEnvironmentScale(float3 p, float2 scale) { return max(scale, 0); }
float3 EvaluateFixtureBounce(float3 p, float3 n) { return 0; }
#include "primitive_ps.hlsl"
