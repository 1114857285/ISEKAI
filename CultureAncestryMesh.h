#pragma once

#include "PrimitiveMeshFactory.h"

#include <cmath>

namespace isekai::culture::ancestry {
using DirectX::XMFLOAT3;
using Kind=PrimitiveMeshKind;
struct Facets {
    const float (*triangles)[3][3];
    std::size_t count;
    XMFLOAT3 center, size, reference;
};
template<std::size_t N>
constexpr Facets Bind(const float (&triangles)[N][3][3],XMFLOAT3 center,XMFLOAT3 size,XMFLOAT3 reference) {
    return {triangles,N,center,size,reference};
}
}

#include "CultureAncestry.generated.h"

namespace isekai::culture::ancestry {
inline constexpr auto kFirst=Kind::CultureDogDropLeft;
inline constexpr auto kLast=Kind::CultureFoxTip;
inline constexpr auto kFirstHair=Kind::CultureHairBob;
inline constexpr auto kLastHair=Kind::CultureHairCropFar;
static_assert(sizeof(baked::kParts)/sizeof(Facets)==static_cast<std::size_t>(kLast)-static_cast<std::size_t>(kFirst)+1);
static_assert(sizeof(baked::kHairParts)/sizeof(Facets)==static_cast<std::size_t>(kLastHair)-static_cast<std::size_t>(kFirstHair)+1);
inline constexpr bool IsHair(Kind kind) noexcept { return kind>=kFirstHair && kind<=kLastHair; }
inline constexpr bool IsPart(Kind kind) noexcept { return (kind>=kFirst && kind<=kLast) || IsHair(kind); }
inline constexpr const Facets& Data(Kind kind) noexcept {
    if (IsHair(kind)) return baked::kHairParts[static_cast<std::size_t>(kind)-static_cast<std::size_t>(kFirstHair)];
    return baked::kParts[static_cast<std::size_t>(kind)-static_cast<std::size_t>(kFirst)];
}
struct RigidFrame { XMFLOAT3 center,size; };
inline constexpr RigidFrame Frame(Kind kind,XMFLOAT3 anchor,XMFLOAT3 referenceScale) noexcept {
    const auto& data=Data(kind);
    const float x=referenceScale.x/data.reference.x,y=referenceScale.y/data.reference.y,z=referenceScale.z/data.reference.z;
    return {{anchor.x+x*data.center.x,anchor.y+y*data.center.y,anchor.z+z*data.center.z},
            {x*data.size.x,y*data.size.y,z*data.size.z}};
}
inline constexpr Kind HumanHair(uint32_t seed,bool distant) noexcept {
    // Reuse the same stable appearance bits as the original hair selection.
    const bool crop=(seed & (1u<<5))!=0;
    return distant ? (crop ? Kind::CultureHairCropFar : Kind::CultureHairBobFar) :
                     (crop ? Kind::CultureHairCrop : Kind::CultureHairBob);
}
struct Presentation { Kind left,right,tail; };
inline constexpr Presentation Canine(uint32_t seed) noexcept {
    // Appearance remains stable across role/LOD changes and independent of
    // the existing four fur palettes (which use bits 18..19 and 28..29).
    return (seed & (1u<<11)) ? Presentation{Kind::CultureDogPrickLeft,Kind::CultureDogPrickRight,Kind::CultureDogPrickTail}
                            : Presentation{Kind::CultureDogDropLeft,Kind::CultureDogDropRight,Kind::CultureDogDropTail};
}
inline constexpr Presentation Fox{Kind::CultureFoxLeft,Kind::CultureFoxRight,Kind::CultureFoxTail};

enum class HeadForm { None, Canine, Fox, Horned };
enum class HeadTint { Coat, Skin, Horn };
struct HeadPair {
    Kind left=Kind::Cube, right=Kind::Cube;
    HeadTint tint=HeadTint::Skin;
    float roughness=.79f;
    constexpr explicit operator bool() const noexcept { return left>=kFirst && left<=kLast; }
};
inline constexpr HeadPair Head(HeadForm form,uint32_t seed) noexcept {
    switch (form) {
    case HeadForm::Canine: {
        const auto dog=Canine(seed);
        return {dog.left,dog.right,HeadTint::Coat,.79f};
    }
    case HeadForm::Fox: return {Fox.left,Fox.right,HeadTint::Skin,.79f};
    case HeadForm::Horned: return {Kind::CultureDemonLeft,Kind::CultureDemonRight,HeadTint::Horn,.54f};
    default: return {};
    }
}

// Same posed frame as the compact fallen skull, in metres before role scaling.
inline constexpr XMFLOAT3 kFallenHeadDimensions{.42f,.42f,.42f};
inline constexpr XMFLOAT3 kFallenHeadAngles{0.f,0.f,1.50f};
inline constexpr float kFallenGroundLift=.08f;
inline constexpr XMFLOAT3 FallenHeadCenter(float side) noexcept { return {side*.06f,.26f,-.78f}; }

inline constexpr XMFLOAT3 RearTailMount(float depth,float hipSide,float anchorY) noexcept {
    return {hipSide,anchorY,-.5f*depth+.032f};
}

// The compact rig merges shirt and hips. Keep the authored side offset,
// and mount just inside the back of the actual proxy tunic.
inline constexpr XMFLOAT3 DistantTailMount(float tunicDepth,float hipSide) noexcept {
    return RearTailMount(tunicDepth,hipSide,-.24f);
}

inline PrimitiveMeshData Build(const PrimitiveMeshBuildDesc& d) {
    using namespace DirectX;
    const auto& data=Data(d.kind);
    PrimitiveMeshData mesh;
    mesh.vertices.reserve(data.count*3);
    mesh.indices.reserve(data.count*3);
    const auto full=[](float s) {return std::isfinite(s)&&s>.0001f ? s : 1.f;};
    const auto size=XMVectorSet(full(d.size.x),full(d.size.y),full(d.size.z),1.f);
    const auto load=[](const float (&v)[3]) { return XMVectorSet(v[0],v[1],v[2],0.f); };
    const bool hair=IsHair(d.kind);
    for (std::size_t i=0;i<data.count;++i) {
        const auto& t=data.triangles[i];
        const auto p=load(t[0]),q=load(t[1]),r=load(t[2]);
        const auto face=XMVector3Normalize(XMVector3Cross(q-p,r-p));
        // Hair uses a stable box chart per face axis. A stitched coplanar
        // triangle must never rotate the painted strands or their normals.
        const auto u=hair ? (std::fabs(XMVectorGetX(face))>.5f ? XMVectorSet(0,0,1,0) : XMVectorSet(1,0,0,0)) :
            XMVector3Normalize(q-p);
        const auto bitangent=XMVector3Cross(face,u);
        const auto v=hair ? (std::fabs(XMVectorGetY(face))>.5f ? XMVectorSet(0,0,1,0) : XMVectorSet(0,-1,0,0)) : bitangent;
        const float sign=XMVectorGetX(XMVector3Dot(bitangent,v))<0.f ? -1.f : 1.f;
        const float offset=hair ? .5f : 0.f;
        for (const auto xyz:{p,q,r}) {
            PrimitiveMeshVertex vertex{};
            XMStoreFloat3(&vertex.position,xyz*size);
            XMStoreFloat3(&vertex.normal,XMVector3Normalize(face/size));
            XMStoreFloat4(&vertex.tangent,XMVectorSetW(XMVector3Normalize(u*size),sign));
            vertex.texcoord={offset+XMVectorGetX(XMVector3Dot(xyz,u)),offset+XMVectorGetX(XMVector3Dot(xyz,v))};
            mesh.indices.push_back(static_cast<uint32_t>(mesh.vertices.size()));
            mesh.vertices.push_back(vertex);
        }
    }
    return mesh;
}
}
