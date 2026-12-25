#pragma once
#include "Stage.h"
namespace isekai::dawn {
constexpr unsigned CostumeJoints=256;
struct Influence { uint32_t joint[4]; float weight[4]; };
struct CompanyHeader {
    uint32_t version=0x34594e43,vertices=0,indices=0,images=0,clips=0;
};
enum class ReelRole : uint32_t { Pair, MageLeap, MageCast, Reaction, Count };
enum class Region : uint8_t { None, Stance, Chest, Visor, Count };
struct Response {
    std::array<Region,190> part{};
    uint32_t brooch=0;
};
constexpr V3 broochPosition{.75563f,1.717f,.0026f};
struct CueInfo {
    uint32_t frames=0,joints=0,first=0,count=0;
    float hz=0;
};
}
