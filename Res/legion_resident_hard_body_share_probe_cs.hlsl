// Bounded alternate compile entry for the share-only frozen-cohort probe.
// Ordinary LegionResidentMotion still compiles legion_resident_hard_body_cs.hlsl.
#ifndef LEGION_BODY_CONTACT_FP64
#define LEGION_BODY_CONTACT_FP64 1
#endif
#define LEGION_BODY_SHARE_RNE_PROBE 1
#define main LegionHardBodyShareProbe
#include "legion_resident_hard_body_cs.hlsl"
