#pragma once
#include <cstdint>
#include <DirectXMath.h>

// Build-time only. Raw source snapshots are never required on the jury PC.
namespace DawnSource {
using Point=DirectX::XMFLOAT3;
struct Sample {
    uint32_t version=0x47593104;
    float seconds{};
    uint32_t allies{},enemies{},parts{},shots{},contacts{};
};
// Optional separate city stream. World matrices are those submitted by
// the original map; the packed reel contains no machine-specific paths.
struct SetPiece {
    DirectX::XMFLOAT4X4 world;
    DirectX::XMFLOAT4 color;
    Point size;
    uint32_t shape;
    uint64_t instance;
    wchar_t source[260]{};
};
struct Actor {
    uint32_t id,role;
    Point position;
    float hp;
};
struct Part {
    uint32_t actor,id,shape;
    DirectX::XMFLOAT4 color;
    DirectX::XMFLOAT4X4 world;
    uint32_t surface;
    float roughness,metallic;
    DirectX::XMFLOAT4 stain;
};
struct Arrow {
    uint32_t id,owner,kind;
    Point position,velocity;
    float size;
};
struct Contact {
    uint32_t actor,target,kind;
    Point position,direction;
    float value,range;
};
} // namespace DawnSource
