#pragma once
#include <windows.h>
#include <wrl/client.h>
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

namespace isekai::dawn {
using namespace DirectX;
using Microsoft::WRL::ComPtr;
using V2 = XMFLOAT2;
using V3 = XMFLOAT3;
using V4 = XMFLOAT4;
using Matrix = XMFLOAT4X4;
namespace fs = std::filesystem;
constexpr float Loop = 90.f;
constexpr unsigned MaxFixtures=192;
inline void check(HRESULT hr, const char* reason) {
    if (FAILED(hr)) {
        char value[20];
        sprintf_s(value, " (0x%08X)", static_cast<unsigned>(hr));
        throw std::runtime_error(std::string(reason)+value);
    }
}
inline V3 operator+(V3 a,V3 b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
inline V3 operator-(V3 a,V3 b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
inline V3 operator*(V3 a,float f){return {a.x*f,a.y*f,a.z*f};}
inline V3 cross(V3 a,V3 b){return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
inline float dot(V3 a,V3 b){return a.x*b.x+a.y*b.y+a.z*b.z;}
inline V3 unit(V3 v){return v*(1.f/sqrtf(std::max(.00000001f,dot(v,v))));}
inline V3 position(FXMVECTOR v) {V3 p; XMStoreFloat3(&p,v);return p;}
inline XMVECTOR point(V3 v){return XMVectorSet(v.x,v.y,v.z,1.f);}
inline float sat(float x){return std::clamp(x,0.f,1.f);}
inline float ease(float t){t=sat(t);return t*t*(3-2*t);}
inline float gate(float a,float b,float t){return ease((t-a)/(b-a));}
inline float mod(float t,float d){return t-d*floorf(t/d);}
struct Seed {
    uint32_t bits = 123229u;
    float operator()(){bits=bits*1664525u+1013904223u;return (bits>>8)*(1.f/16777216);}
    float operator()(float a,float b){return a+(b-a)*(*this)();}
};
struct PixelMap {
    unsigned w{},h{};
    std::vector<uint32_t> rgba;
};
using Index = uint32_t;
struct Vertex {
    V3 pos,normal;
    V2 uv;
    V4 color;
    V4 extra{};
};
struct Geometry {
    std::vector<Vertex> vertices;
    std::vector<Index> indices;
};
} // namespace isekai::dawn
