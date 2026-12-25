// One world unit = one metre. Positive magnitude, applied along -Y.
#ifndef FRACTURE_UNITS_INCLUDED
#define FRACTURE_UNITS_INCLUDED
#ifdef __cplusplus
namespace Fracture {
inline constexpr
#else
static const
#endif
float standardGravity = 9.80665f;
#ifdef __cplusplus
}
#endif
#endif
