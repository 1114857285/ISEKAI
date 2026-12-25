// Exact frozen-cohort share-only probe. The normal living solve and the
// forensic FP64-residual probe keep their original entry points.
#ifndef LEGION_BODY_CONTACT_FP64
#define LEGION_BODY_CONTACT_FP64 1
#endif
#define LEGION_BODY_SHARE_U32_RNE_PROBE 1
#define main LegionHardBodyShareU32Probe
#include "legion_resident_hard_body_cs.hlsl"
