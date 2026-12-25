#pragma once

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

// CPU policy for the actual renderer's upload pages. Each draw owns a new
// 512-byte record; neither a reused frame index nor a changed tint permits
// overwriting bytes that the queue's completed fence has not retired.
namespace GltfObjectConstantSnapshot {
inline constexpr std::size_t PageBytes = 64 * 1024;
inline constexpr std::size_t RecordStride = 512;
inline constexpr std::size_t MaxPages = 32;
struct PageState {
    std::size_t usedBytes = 0;
    std::uint64_t retireFence = 0;
};
struct Constants {
    float matrices[64] = {};
    float tintLinear[4] = {1.f, 1.f, 1.f, 1.f};
};
static_assert(offsetof(Constants, tintLinear) == 256, "Matches four HLSL matrices then tint");
static_assert(sizeof(Constants) == 272 && sizeof(Constants) <= RecordStride, "Object CB record layout");
static_assert(RecordStride % 256 == 0 && PageBytes % RecordStride == 0, "D3D12 CBV placement alignment");

inline bool IsValidTint(float r, float g, float b) noexcept {
    return std::isfinite(r) && std::isfinite(g) && std::isfinite(b) &&
        r >= 0.f && r <= 1.f && g >= 0.f && g <= 1.f && b >= 0.f && b <= 1.f;
}
inline bool IsIdentityTint(float r, float g, float b) noexcept {
    return r == 1.f && g == 1.f && b == 1.f;
}
inline bool NextRetireFence(std::uint64_t current, std::uint64_t completed, std::uint64_t& next) noexcept {
    if (current == (std::numeric_limits<std::uint64_t>::max)() || completed > current) return false;
    next = current + 1;
    return true;
}
inline bool Reserve(PageState& page, std::uint64_t completed, std::uint64_t next,
    std::size_t& offset, bool& recycled) noexcept {
    if (next == 0 || next <= completed || page.retireFence > next || page.usedBytes > PageBytes ||
        page.usedBytes % RecordStride != 0) return false;
    const bool canRecycle = page.retireFence != 0 && page.retireFence <= completed;
    const std::size_t used = canRecycle ? 0 : page.usedBytes;
    if (used > PageBytes - RecordStride) return false;
    offset = used;
    recycled = canRecycle;
    page.usedBytes = used + RecordStride;
    page.retireFence = next;
    return true;
}
}
