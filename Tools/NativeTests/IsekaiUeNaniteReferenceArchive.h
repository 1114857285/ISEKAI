#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

// Offline UE comparison only. The Isekai-owned builder and runtime use their own format.
// The view borrows its caller's immutable storage; it does not own or upload GPU buffers.
namespace IsekaiNanite {
using Bytes = std::span<const std::byte>;
inline constexpr std::size_t HeaderBytes = 56;
inline constexpr std::uint32_t EngineChangelist = 51494982;
inline constexpr std::uint32_t LayoutVersion = 1;
inline constexpr std::uint32_t NodeStride = 224;
inline constexpr std::uint32_t PageStride = 20;
inline constexpr std::size_t MaxArchiveBytes = 512ull * 1024 * 1024;

enum class Chunk : std::size_t {
    Root = 1, Stream, Hierarchy, HierarchyRoots, PageTable,
    Dependencies, Ranges, Imposters, Metadata, Count
};
enum class Reject {
    None, Size, Magic, Layout, EngineVersion, Digest, ChunkLayout, RequiredData,
    HierarchyRoot, PageRange, PageDependency
};

inline std::uint16_t U16(Bytes s, std::size_t at) noexcept
{
    return std::uint16_t(std::to_integer<std::uint8_t>(s[at])) |
           (std::uint16_t(std::to_integer<std::uint8_t>(s[at + 1])) << 8);
}
inline std::uint32_t U32(Bytes s, std::size_t at) noexcept
{
    return std::uint32_t(U16(s, at)) | (std::uint32_t(U16(s, at + 2)) << 16);
}
inline std::uint64_t U64(Bytes s, std::size_t at) noexcept
{
    return std::uint64_t(U32(s, at)) | (std::uint64_t(U32(s, at + 4)) << 32);
}

struct Page {
    std::uint32_t bulkOffset{}, bulkSize{}, encodedSize{}, firstDependency{};
    std::uint16_t dependencyCount{};
    std::uint8_t maxHierarchyDepth{}, flags{};
};

struct Archive {
    std::uint32_t rootPages{}, inputTriangles{};
    std::array<Bytes, static_cast<std::size_t>(Chunk::Count)> chunks{};

    Bytes Get(Chunk type) const noexcept { return chunks[static_cast<std::size_t>(type)]; }
    std::uint32_t PageCount() const noexcept
    {
        return static_cast<std::uint32_t>(Get(Chunk::PageTable).size() / PageStride);
    }
    Page ReadPage(std::uint32_t i) const noexcept
    {
        if (i >= PageCount()) return {};
        auto row = Get(Chunk::PageTable).subspan(std::size_t(i) * PageStride, PageStride);
        return {U32(row, 0), U32(row, 4), U32(row, 8), U32(row, 12), U16(row, 16),
            std::to_integer<std::uint8_t>(row[18]), std::to_integer<std::uint8_t>(row[19])};
    }
    Bytes PageBytes(std::uint32_t i) const noexcept
    {
        if (i >= PageCount()) return {};
        const auto page = ReadPage(i);
        return Get(i < rootPages ? Chunk::Root : Chunk::Stream).subspan(page.bulkOffset, page.bulkSize);
    }
};

// digestMatches(payload, expectedDigest) must validate SHA-1 against the supplied bytes.
// This is corruption detection, not external-source authentication.
template<class DigestMatches>
Reject ReadArchive(Bytes file, Archive& output, DigestMatches&& digestMatches)
{
    output = {};
    if (file.size() < HeaderBytes || file.size() > MaxArchiveBytes) return Reject::Size;
    if (std::memcmp(file.data(), "ISKNAN01", 8) != 0) return Reject::Magic;
    if (U32(file, 8) != LayoutVersion) return Reject::Layout;
    if (U32(file, 12) != EngineChangelist) return Reject::EngineVersion;
    constexpr std::array<std::uint32_t, 9> strides{1, 1, NodeStride, 4, PageStride, 2, 4, 2, 1};
    if (U32(file, 20) != strides.size() || U64(file, 28) != file.size() - HeaderBytes)
        return Reject::Size;
    const auto payload = file.subspan(HeaderBytes);
    if (!digestMatches(payload, file.subspan(36, 20))) return Reject::Digest;

    Archive candidate{};
    candidate.rootPages = U32(file, 16);
    candidate.inputTriangles = U32(file, 24);
    std::size_t cursor = 0;
    for (std::size_t i = 0; i < strides.size(); ++i) {
        if (payload.size() - cursor < 16) return Reject::ChunkLayout;
        const auto count = U64(payload, cursor + 8);
        if (U32(payload, cursor) != i + 1 || U32(payload, cursor + 4) != strides[i]
            || count % strides[i] != 0 || count > payload.size() - cursor - 16)
            return Reject::ChunkLayout;
        cursor += 16;
        candidate.chunks[i + 1] = payload.subspan(cursor, static_cast<std::size_t>(count));
        cursor += static_cast<std::size_t>(count);
    }
    if (cursor != payload.size()) return Reject::ChunkLayout;
    const auto nodes = candidate.Get(Chunk::Hierarchy).size() / NodeStride;
    const auto roots = candidate.Get(Chunk::HierarchyRoots);
    const auto deps = candidate.Get(Chunk::Dependencies);
    const auto rootData = candidate.Get(Chunk::Root);
    const auto streamData = candidate.Get(Chunk::Stream);
    const auto pageCount = candidate.PageCount();
    if (!candidate.inputTriangles || !candidate.rootPages || candidate.rootPages > pageCount
        || !nodes || roots.empty() || rootData.empty() || candidate.Get(Chunk::Metadata).empty()
        || ((pageCount > candidate.rootPages) != !streamData.empty()))
        return Reject::RequiredData;
    for (std::size_t i = 0; i < roots.size(); i += 4)
        if (U32(roots, i) >= nodes) return Reject::HierarchyRoot;

    std::uint64_t consumedRoot = 0, consumedStream = 0;
    for (std::uint32_t i = 0; i < pageCount; ++i) {
        const auto p = candidate.ReadPage(i);
        const bool root = i < candidate.rootPages;
        auto& consumed = root ? consumedRoot : consumedStream;
        const auto total = root ? rootData.size() : streamData.size();
        if (p.bulkOffset != consumed || p.encodedSize == 0 || p.encodedSize > p.bulkSize
            || std::uint64_t(p.bulkOffset) + p.bulkSize > total)
            return Reject::PageRange;
        consumed += p.bulkSize;
        if (std::uint64_t(p.firstDependency) + p.dependencyCount > deps.size() / 2)
            return Reject::PageDependency;
        for (std::uint32_t j = 0; j < p.dependencyCount; ++j) {
            const auto dependency = U16(deps, std::size_t(p.firstDependency + j) * 2);
            if (dependency >= pageCount || dependency == i || (root && dependency >= candidate.rootPages))
                return Reject::PageDependency;
        }
    }
    if (consumedRoot != rootData.size() || consumedStream != streamData.size()) return Reject::PageRange;
    output = candidate;
    return Reject::None;
}
}
