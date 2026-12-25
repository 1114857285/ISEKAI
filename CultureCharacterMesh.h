#pragma once

#include "CultureCharacterContours.generated.h"
#include "PrimitiveMeshFactory.h"

#include <cmath>

// Rigid authoring meshes for the existing instanced CubeRig presentation;
// no animators, skin palette, collider, or GLB load per character.
namespace isekai::culture {
using namespace DirectX;

template<std::size_t N,std::size_t kSides>
inline PrimitiveMeshData BuildContour(const PrimitiveMeshBuildDesc& desc, const float (&loops)[N][kSides][3]) {
    static_assert(N>=2 && kSides>=3);
    PrimitiveMeshData result;
    result.vertices.reserve(2*kSides+(N-1)*4*kSides);
    result.indices.reserve(6*(kSides-2)+(N-1)*6*kSides);
    const auto extent=[](float v) {return std::isfinite(v)&&v>.0001f ? v : 1.f;};
    const auto size=XMVectorSet(extent(desc.size.x),extent(desc.size.y),extent(desc.size.z),0.f);
    const auto append=[&](const float* const* face,std::size_t count,XMVECTOR horizontal,bool cap) {
        const auto p=[&](std::size_t i) {return XMVectorSet(face[i][0],face[i][1],face[i][2],0.f);};
        const auto a=p(1)-p(0),b=p(2)-p(0);
        const auto n=XMVector3Normalize(XMVector3Cross(a,b));
        auto u=XMVector3Normalize(horizontal);
        const bool chooseX=std::fabs(XMVectorGetZ(n))>=std::fabs(XMVectorGetX(n)) || cap;
        if (XMVectorGetByIndex(u,chooseX ? 0 : 2)<0.f) u=-u;
        const auto bitangent=XMVector3Cross(n,u);
        const auto down=cap ? XMVectorSet(0,0,-1,0) : XMVectorSet(0,-1,0,0);
        const float sign=XMVectorGetX(XMVector3Dot(bitangent,down))<0.f ? -1.f : 1.f;
        const auto v=bitangent*sign;
        const auto normal=XMVector3Normalize(XMVectorDivide(n,XMVectorSetW(size,1.f)));
        const auto tangent=XMVectorSetW(XMVector3Normalize(u*size),sign);
        const auto base=static_cast<uint32_t>(result.vertices.size());
        for (std::size_t i=0;i<count;++i) {
            PrimitiveMeshVertex vertex{};
            const auto q=p(i);
            XMStoreFloat3(&vertex.position,q*size);
            XMStoreFloat3(&vertex.normal,normal);
            XMStoreFloat4(&vertex.tangent,tangent);
            vertex.texcoord={.5f+XMVectorGetX(XMVector3Dot(q,u)),.5f+XMVectorGetX(XMVector3Dot(q,v))};
            result.vertices.push_back(vertex);
        }
        for (uint32_t i=1;i+1<count;++i) result.indices.insert(result.indices.end(),{base,base+i,base+i+1});
    };
    const float* sole[kSides]{};
    const float* top[kSides]{};
    for (std::size_t i=0;i<kSides;++i) {
        sole[i]=loops[0][i];
        top[i]=loops[N-1][kSides-1-i];
    }
    // Preserve panel storage: the two cap polygons precede the side quads.
    // CultureBootArticulation cuts these authored panels, not their fan diagonals.
    append(sole,kSides,XMVectorSet(1,0,0,0),true);
    append(top,kSides,XMVectorSet(1,0,0,0),true);
    for (std::size_t ring=0;ring+1<N;++ring)
        for (std::size_t i=0;i<kSides;++i) {
            const auto j=(i+1)%kSides;
            const auto& a=loops[ring][i];
            const auto& b=loops[ring][j];
            const float* face[]={a,loops[ring+1][i],loops[ring+1][j],b};
            append(face,4,XMVectorSet(b[0]-a[0],0,b[2]-a[2],0),a[1]==loops[ring+1][i][1]);
        }
    return result;
}

inline constexpr float SkullSurface(bool front) noexcept {
    // The central face and matching brow/eye atlas stay coplanar.
    return contours::kSkull[0][front?5:1][2];
}

struct BodyContours {
    PrimitiveMeshKind tunic;
    PrimitiveMeshKind skull;
};

// Worn by the full rig and its reduced distance proxy. Keep the original
// fur-mask cube for compatible heads; the other two meshes are already resident.
inline constexpr BodyContours SelectBodyContours(bool furMantle) noexcept {
    using K=PrimitiveMeshKind;
    return {K::CultureTunic, furMantle ? K::Cube : K::CultureSkull};
}

// Reduce to the author cap extents, retaining the skirt/hand taper and the
// raised heel versus long sole. Exactly the same topology cost as a cube.
struct QuadContour { float loops[2][4][3]; };
template<std::size_t N,std::size_t Sides>
constexpr QuadContour SimplifyOuterCaps(const float (&authored)[N][Sides][3]) noexcept {
    static_assert(N>=2 && Sides>=4);
    QuadContour out{};
    for(std::size_t ring=0;ring<2;++ring) {
        const auto& source=authored[ring ? N-1 : 0];
        float x0=source[0][0],x1=x0,z0=source[0][2],z1=z0;
        const float y=source[0][1];
        for(const auto& p:source) {
            if(p[0]<x0) x0=p[0];
            if(p[0]>x1) x1=p[0];
            if(p[2]<z0) z0=p[2];
            if(p[2]>z1) z1=p[2];
        }
        out.loops[ring][0][0]=out.loops[ring][3][0]=x0;
        out.loops[ring][1][0]=out.loops[ring][2][0]=x1;
        out.loops[ring][0][2]=out.loops[ring][1][2]=z0;
        out.loops[ring][2][2]=out.loops[ring][3][2]=z1;
        for(auto& vertex:out.loops[ring]) vertex[1]=y;
    }
    return out;
}
inline constexpr auto kMidPelvisContour=SimplifyOuterCaps(contours::kPelvis);
inline constexpr auto kMidHandContour=SimplifyOuterCaps(contours::kHand);
inline constexpr auto kMidBootContour=SimplifyOuterCaps(contours::kBoot);

inline constexpr PrimitiveMeshKind PelvisContour(bool nearDetail) noexcept {
    return nearDetail ? PrimitiveMeshKind::CulturePelvis : PrimitiveMeshKind::CultureMidPelvis;
}
inline constexpr PrimitiveMeshKind HandContour(bool nearDetail,bool grip=false) noexcept {
    // Keep the authored wrap around the real grip; a reduced fist must not
    // reopen the shaft at its support hand or change contact geometry.
    if(grip) return PrimitiveMeshKind::CultureGripHand;
    return nearDetail ? PrimitiveMeshKind::CultureHand : PrimitiveMeshKind::CultureMidHand;
}
inline constexpr PrimitiveMeshKind BootContour(bool nearDetail) noexcept {
    return nearDetail ? PrimitiveMeshKind::CultureBoot : PrimitiveMeshKind::CultureMidBoot;
}

// The existing semantic IDs also choose the native textile/skin material.
// One geometry per limb role; both sides use the same positive-handed frame.
inline constexpr PrimitiveMeshKind LimbContour(uint32_t id) noexcept {
    using K=PrimitiveMeshKind;
    switch(id) {
    case 6: case 9: return K::CultureSleeve;
    case 7: case 10: return K::CultureForearm;
    case 12: case 15: return K::CultureUpperTrousers;
    case 13: case 16: return K::CultureLowerTrousers;
    default: return K::CharacterLimb;
    }
}

// The emergency procedural pose changes transforms, not the actor's clothing
// source. Its legacy templates have their own bounds and part ids; never use
// this lookup for the separately numbered distant silhouette or equipment.
inline constexpr PrimitiveMeshKind ProceduralBodyContour(uint32_t id, bool furMantle, bool nearDetail) noexcept {
    using K=PrimitiveMeshKind;
    switch(id) {
    case 1: return PelvisContour(nearDetail);
    case 2: return SelectBodyContours(furMantle).tunic;
    case 4: return SelectBodyContours(furMantle).skull;
    case 5: return nearDetail && !furMantle ? K::CharacterHair : K::Cube;
    case 6: case 7: case 9: case 10: case 12: case 13: case 15: case 16: return LimbContour(id);
    case 8: case 11: return HandContour(nearDetail);
    case 14: case 17: return BootContour(nearDetail);
    default: return K::Cube;
    }
}

struct DistantLimb {
    PrimitiveMeshKind mesh;
    XMFLOAT3 dimensionsMeters;
};

// The far pose already combines joint segments. Retain that single rigid
// piece per limb and keep the old maximum envelope and anchor.
inline constexpr DistantLimb kDistantSleeve {LimbContour(6),{.20f,.76f,.20f}};
inline constexpr DistantLimb kDistantBoundSleeve {LimbContour(6),{.20f,.72f,.20f}};
inline constexpr DistantLimb kDistantTrousers {LimbContour(13),{.24f,.84f,.26f}};
inline constexpr DistantLimb kDistantCollapsedTrousers {LimbContour(13),{.44f,.82f,.24f}};

// The former collapsed cube was laid out along +Z. Rotate the author mesh
// to put its wide (+Y) end toward the hips, its tapered end toward +Z.
inline XMMATRIX DistantCollapsedTrousersParent(float rigScale) noexcept {
    return XMMatrixRotationX(-XM_PIDIV2)*XMMatrixRotationZ(1.50f)*
        XMMatrixTranslation(0.f,.24f*rigScale,.72f*rigScale);
}
}
