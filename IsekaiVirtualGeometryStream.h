#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <d3d12.h>
#include "IsekaiVirtualGeometryOpaqueWallTypes.h"

namespace IsekaiVirtualGeometry {

enum class StreamState { Missing, DirectoryPending, CoarsePending, Ready, Rejected };
class GeometryStream;

struct StreamFrameView {
    D3D12_GPU_VIRTUAL_ADDRESS storage{},pageTable{};
    std::uint32_t pageCount{};
    std::uint64_t recording{},asset{};
    const GeometryStream* owner{};
    std::uint32_t residentPages{},pinnedPages{};
    std::uint64_t uploadsRecorded{};
    D3D12_GPU_VIRTUAL_ADDRESS blockOffsets{};
    explicit operator bool() const noexcept { return storage&&pageTable&&pageCount&&recording&&asset&&owner; }
};

// Immutable CPU data. Valid until Retire(asset) or GeometryStream destruction.
struct StreamHierarchy {
    const std::uint32_t* words{};
    std::size_t wordCount{};
    std::uint64_t asset{};
    std::uint32_t materials{};
    const std::uint32_t* maximumCutBlocksPerMaterial{};
    bool leafOnly{}; // computed once from the validated directory, not a request
    OpaqueWallView opaqueWalls{};
    explicit operator bool() const noexcept { return words&&wordCount&&asset; }
};

// C++17 engine-facing seam. Own it on the renderer thread, and call Service
// before taking any Snapshot in the current DIRECT recording. On false/missing
// view keep the complete ordinary mesh; a view isn't proof that a cut fits.
class GeometryStream {
public:
    GeometryStream();
    ~GeometryStream();
    GeometryStream(const GeometryStream&)=delete;
    GeometryStream& operator=(const GeometryStream&)=delete;

    bool Create(std::uint64_t budgetBytes,std::uint32_t pinnedLimit,std::uint32_t pageCopiesPerFrame,std::uint64_t indexBudget=0);
    // Small, entirely resident cluster assets still use the fixed page budget
    // and integrity checks. They are not counted as streaming candidates.
    std::uint64_t OpenArchive(const wchar_t* ivg,const std::array<std::uint8_t,32>& glbDigest,
        std::uint32_t materials,bool allowFullyResident=false,bool findOpaqueWalls=false);
    void Retire(std::uint64_t asset);
    StreamState State(std::uint64_t asset) const;
    StreamHierarchy Hierarchy(std::uint64_t asset) const;
    // GPU feedback is consumed only once its rendering/readback fence completed.
    void RequestFine(std::uint64_t asset,const std::uint32_t* pages,std::size_t count);
    // Full desired set (including resident entries) from the newest completed
    // selection; obsolete demands must not outlive a camera change.
    void SetFineDemand(std::uint64_t asset,std::uint64_t recording,const std::uint32_t* pages,std::size_t count);
    bool Service(ID3D12GraphicsCommandList*);
    StreamFrameView Snapshot(ID3D12GraphicsCommandList*,std::uint64_t asset,bool countResidents=false);

private:
    struct Impl;
    std::unique_ptr<Impl> m;
};
}
