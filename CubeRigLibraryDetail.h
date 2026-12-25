#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <istream>
#include <string>
#include <vector>
#include "CubeMeshRigidSpan.h"

// Optional near skin; no extra joints or solver in the battlefield pose cache.
// Local rotations are DirectX XYZW; detail matrices end in the live core
// anchor's local coordinates, NOT scene space. Compose with the final wrist once.
namespace CubeRigLibrary {
constexpr size_t DetailCount = 44, FingerBegin = 4, FingersPerHand = 5;
struct DetailSpec { std::string name, parent; int prior = -1; };
inline const std::array<DetailSpec, DetailCount>& DetailNames() {
    static const auto specs = [] {
        std::array<DetailSpec, DetailCount> r{};
        r[0] = {"Spine1","Spine"}; r[1] = {"HeadTop_End","Head"};
        r[2] = {"LeftToe_End","LeftFootSocket"}; r[3] = {"RightToe_End","RightFootSocket"};
        size_t i = FingerBegin;
        for (std::string side : {"Left","Right"}) for (auto finger : {"Thumb","Index","Middle","Ring","Pinky"}) {
            std::string parent = side+"Wrist";
            for (int k = 1; k <= 4; ++k, ++i) {
                r[i] = {side+"Hand"+finger+std::to_string(k), parent, k == 1 ? -1 : static_cast<int>(i)-1};
                parent = r[i].name;
            }
        }
        return r;
    }();
    return specs;
}
struct DetailKey { DirectX::XMFLOAT3 t; DirectX::XMFLOAT4 q; };
static_assert(sizeof(DetailKey) == 7*sizeof(float));
struct DetailTrack { std::vector<DetailKey> keys; DirectX::XMFLOAT4X4 meshBind{}; bool bound = false; };
struct DetailClip { uint32_t frames = 0; float duration = 0; std::array<DetailTrack,DetailCount> tracks{}; };
// SampleDetail writes in parent-first order before any consumer sees this;
// do not clear 2.8 KB for each battlefield soldier that has no detail layer.
struct DetailPose { std::array<DirectX::XMFLOAT4X4, DetailCount> matrix; };
using DetailLocals=std::array<DetailKey,DetailCount>;
struct DigitTransition { DetailLocals previous{},entry{}; bool valid=false,hasEntry=false; };
inline bool ReadDetail(std::istream& in, float expectedDuration, DetailClip& out) {
    using namespace DirectX;
    auto bytes = [&](void* ptr, size_t n) { return bool(in.read(static_cast<char*>(ptr), n)); };
    auto string8 = [&](std::string& s) { uint8_t n=0; if (!bytes(&n,1)||!n||n>64) return false;
        s.resize(n); return bytes(s.data(),n); };
    char signature[8]; uint32_t count=0;
    DetailClip loaded; const auto& specs=DetailNames();
    if (!bytes(signature,8)||std::string(signature,8)!="CUBEDTL1"||!bytes(&loaded.frames,4)||
        !bytes(&count,4)||count!=DetailCount||!bytes(&loaded.duration,4)||loaded.frames<2||loaded.frames>65536||
        !std::isfinite(loaded.duration)||loaded.duration<=0||!std::isfinite(expectedDuration)||
        std::abs(expectedDuration-loaded.duration)>0.0001f) return false;
    for (size_t n=0;n<count;++n) {
        std::string name,parent; uint32_t keys=0;
        if (!string8(name)||!string8(parent)||!bytes(&keys,4)||(keys!=1&&keys!=loaded.frames)) return false;
        auto it=std::find_if(specs.begin(),specs.end(),[&](const auto& s){return s.name==name;});
        if (it==specs.end()||it->parent!=parent) return false;
        auto& t=loaded.tracks[it-specs.begin()];
        if (!t.keys.empty()) return false;
        t.keys.resize(keys); if (!bytes(t.keys.data(),keys*sizeof(DetailKey))) return false;
        for (const auto& k:t.keys) {
            const float q2=XMVectorGetX(XMVector4LengthSq(XMLoadFloat4(&k.q)));
            if (!std::isfinite(q2)||std::abs(q2-1.f)>.002f||!std::isfinite(k.t.x)||
                !std::isfinite(k.t.y)||!std::isfinite(k.t.z)) return false;
        }
    }
    if (in.peek()!=std::char_traits<char>::eof()) return false;
    // Child positions are bone-local and rigid (up to exporter float noise).
    // Cache the cuboid's bind transform once. Translated child tracks, if any,
    // are intentionally fitted at sample time, not silently frozen.
    for (size_t i=FingerBegin;i<count;++i) {
        if ((i-FingerBegin)%4==3) continue;
        const auto& children=loaded.tracks[i+1].keys;
        auto offset=XMLoadFloat3(&children[0].t);
        const float width=(i-FingerBegin)%20<4?.024f:.018f;
        XMMATRIX bind;
        if (std::all_of(children.begin(),children.end(),[&](const auto& k) {
            return XMVectorGetX(XMVector3LengthSq(XMLoadFloat3(&k.t)-offset))<1.e-9f; }) &&
            CubeMesh::TryFitRigidSpan(XMVectorZero(),offset,XMMatrixIdentity(),width,width,.002f,bind)) {
            XMStoreFloat4x4(&loaded.tracks[i].meshBind,bind); loaded.tracks[i].bound=true;
        }
    }
    out=std::move(loaded); return true;
}
inline bool SampleDetail(const DetailClip& clip,float seconds,DetailPose& out,
    DigitTransition* state=nullptr,bool capture=false,float weight=1.f) {
    using namespace DirectX;
    if (!clip.frames||!std::isfinite(seconds)||!(clip.duration>0.f)) return false;
    float fi=std::clamp(seconds/clip.duration,0.f,1.f)*(clip.frames-1);
    auto a=static_cast<uint32_t>(fi), b=(std::min)(a+1,clip.frames-1); const float mix=fi-a;
    if (state && capture) { state->hasEntry=state->valid; if (state->valid) state->entry=state->previous; }
    for (size_t i=0;i<DetailCount;++i) {
        const auto& keys=clip.tracks[i].keys; if (keys.empty()) return false;
        const auto& ka=keys[keys.size()==1?0:a]; const auto& kb=keys[keys.size()==1?0:b];
        auto q=XMQuaternionNormalize(XMQuaternionSlerp(XMLoadFloat4(&ka.q),XMLoadFloat4(&kb.q),mix));
        auto t=XMVectorLerp(XMLoadFloat3(&ka.t),XMLoadFloat3(&kb.t),mix);
        if (state) {
            if (weight<1 && state->hasEntry) {
                t=XMVectorLerp(XMLoadFloat3(&state->entry[i].t),t,weight);
                q=XMQuaternionSlerp(XMLoadFloat4(&state->entry[i].q),q,weight);
            }
            XMStoreFloat3(&state->previous[i].t,t); XMStoreFloat4(&state->previous[i].q,q);
        }
        XMMATRIX m=XMMatrixRotationQuaternion(q);
        m.r[3]=XMVectorSetW(t,1);
        int parent=DetailNames()[i].prior;
        if (parent>=0) m=m*XMLoadFloat4x4(&out.matrix[parent]);
        XMStoreFloat4x4(&out.matrix[i],m);
    }
    if (state) {state->valid=true; if(weight>=1.f) state->hasEntry=false;}
    return true;
}
}
