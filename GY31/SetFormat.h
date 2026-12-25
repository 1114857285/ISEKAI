#pragma once
#include "Stage.h"
namespace isekai::dawn {
struct SetHeader {
    uint32_t version=0x33425947,verts=0,indices=0,images=0;
    uint32_t samples=0,moving=0;
    float sampleTime=0;
    uint32_t westPanel=UINT32_MAX, throwArm=UINT32_MAX;
};
// Compact local poses. A zero quaternion denotes absence, never a transition
// through zero scale. Scale stays on the original baked geometry.
struct FixturePose { V4 rotation; V3 origin; };
constexpr unsigned setCols=8, setSide=256, setLayers=3;
static_assert(sizeof(Vertex)==64);
} // namespace isekai::dawn
