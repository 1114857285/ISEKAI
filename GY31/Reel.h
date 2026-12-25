#pragma once
#include "Stage.h"
#include "CaptureFormat.h"
#include <compressapi.h>
#pragma comment(lib,"cabinet.lib")

namespace isekai::dawn::reel {
constexpr unsigned Signature=0x35464249; // IBF5: one continuous take, bounded transport files
// Do not reset the delta predictor, generations or effects at a storage split.
constexpr unsigned FramesPerVolume=136;
inline fs::path volume(const fs::path& path,unsigned index) {
    if(!index)return path;
    return path.parent_path()/(path.stem().wstring()+L"_"+std::to_wstring(index)+L".ibf");
}
constexpr unsigned Army=500;
constexpr int Rate=15;
struct Header {
    uint32_t signature=Signature, fps=Rate, roster=Army*2, frames=0, tracks=0;
    float begin=0,end=0;
};
struct Track {
    uint32_t actor, shape;
    V4 color;
    uint32_t surface;
    float roughness,metallic;
    uint32_t part,role,side;
};
struct Packet {
    float time;
    uint32_t count,shots,hits,bytes;
};
struct Pose {
    // Three row vectors including scale, followed by translation relative
    // to the original encounter centre. No rotations are retargeted.
    int16_t m[12];
};
struct Record {uint32_t index; Pose data;};
static_assert(sizeof(Record)==28);
static_assert(sizeof(DawnSource::Part)==120);
inline void require(bool ok,const char* message) {
    if(!ok)throw std::runtime_error(message);
}
struct Sample {
    float time=0;
    std::vector<Record> parts;
    std::vector<DawnSource::Arrow> shots;
    std::vector<DawnSource::Contact> hits;
};
} // namespace isekai::dawn::reel
