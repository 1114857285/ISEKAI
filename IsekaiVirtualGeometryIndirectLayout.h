#pragma once

#include <cstdint>
#include <utility>
#include <vector>

namespace IsekaiVirtualGeometry {

struct IndirectBucket { std::uint32_t byteOffset{},capacity{}; };
static_assert(sizeof(IndirectBucket)==8);
struct IndirectLayout {
    static constexpr std::uint32_t MaxMaterials=256,ArgumentBytes=24,HeaderBytes=24,LegacyPredicate=8;
    static constexpr std::uint32_t MeshDispatchRecordBytes=16,MeshGroupLimit=65535;
    std::uint32_t argumentBase{},meshDispatchBase{},scannedPageCounter{},bytes{};
    std::vector<IndirectBucket> buckets;
};

// Position-only shadow geometry shares one PSO, irrespective of source material.
struct ShadowWorkLayout {
    static constexpr std::uint32_t HeaderBytes=32, DispatchOffset=16;
    std::uint32_t start{},stride{},capacity{},bytes{};
};
inline bool BuildShadowWorkLayout(const IndirectLayout& color,std::uint32_t cascades,std::uint64_t budget,ShadowWorkLayout& out) {
    out={};
    std::uint64_t capacity=0;
    for (const auto& bucket:color.buckets) capacity+=bucket.capacity;
    if (!color.meshDispatchBase||!cascades||!capacity||capacity>std::uint64_t(IndirectLayout::MeshGroupLimit)*32) return false;
    const auto start=(std::uint64_t(color.bytes)+15)&~std::uint64_t(15);
    const auto stride=(ShadowWorkLayout::HeaderBytes+capacity*IndirectLayout::ArgumentBytes+15)&~std::uint64_t(15);
    const auto end=start+stride*cascades;
    if (end>budget||end>0xfffffffcu) return false;
    out={static_cast<std::uint32_t>(start),static_cast<std::uint32_t>(stride),static_cast<std::uint32_t>(capacity),static_cast<std::uint32_t>(end)};
    return true;
}

inline bool BuildIndirectLayout(const std::uint32_t* caps,std::uint32_t count,std::uint64_t budget,IndirectLayout& out,bool meshDispatch=false,bool pageCounter=false) {
    out={};
    if (!caps||!count||count>IndirectLayout::MaxMaterials) return false;
    IndirectLayout p;
    // Root raw addresses use DWORD alignment and the argument subrange uses
    // 16 bytes so the address also remains aligned to a vector load.
    const auto materialEnd=IndirectLayout::HeaderBytes+count*4u;
    if (pageCounter) p.scannedPageCounter=materialEnd;
    p.argumentBase=(materialEnd+(pageCounter?4u:0u)+15u)&~15u;
    if (meshDispatch) {
        p.meshDispatchBase=p.argumentBase;
        p.argumentBase+=count*IndirectLayout::MeshDispatchRecordBytes;
    }
    std::uint64_t argBytes=0;
    for (std::uint32_t i=0;i<count;++i) {
        if (meshDispatch&&caps[i]>IndirectLayout::MeshGroupLimit) return false;
        if (meshDispatch) argBytes=(argBytes+15u)&~std::uint64_t(15u); // raw root SRV base address
        p.buckets.push_back({static_cast<std::uint32_t>(argBytes),caps[i]});
        argBytes+=std::uint64_t(caps[i])*IndirectLayout::ArgumentBytes;
        if (argBytes+p.argumentBase>budget||argBytes+p.argumentBase>0xfffffffcu) return false;
    }
    if (!argBytes) return false;
    p.bytes=static_cast<std::uint32_t>(argBytes+p.argumentBase);
    out=std::move(p);
    return true;
}
}
