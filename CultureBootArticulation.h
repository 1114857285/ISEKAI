#pragma once

#include "CubeMeshHumanoidBind.h"
#include "CultureCharacterMesh.h"

#include <array>

namespace isekai::culture {

struct ArticulatedBoot {
    PrimitiveMeshKind heel, toe;
    CubeMesh::RigidBoxBind heelSkin, toeSkin;
};

inline ArticulatedBoot BindArticulatedBoot(bool large, bool right, bool nearDetail=true) noexcept {
    using K=PrimitiveMeshKind;
    const auto bind=CubeMesh::MakeBootBind(large,right);
    // Both halves stay in the *whole boot's* UV and metre frame. The heel
    // uses the real toe pivot expressed in ankle space at bind time.
    const auto& pivot=CubeRigAnimation::FindCubeRigNodeSpec(
        right?CubeMesh::HumanoidJoint::RightFootSocket:CubeMesh::HumanoidJoint::LeftFootSocket)->restLocalPosition;
    auto heelSkin=bind.whole;
    heelSkin.center.x+=pivot.x;
    heelSkin.center.y+=pivot.y;
    heelSkin.center.z+=pivot.z;
    if(nearDetail) return {large?K::CultureBootWideHeel:K::CultureBootHeel,
        large?K::CultureBootWideToe:K::CultureBootToe,heelSkin,bind.whole};
    return {large?K::CultureMidBootWideHeel:K::CultureMidBootHeel,
        large?K::CultureMidBootWideToe:K::CultureMidBootToe,heelSkin,bind.whole};
}

// One split of the installed outer shell, in its original normalized chart.
// Clipping is a one-time primitive build: never regenerate a mesh per actor.
inline PrimitiveMeshData BuildArticulatedBoot(const PrimitiveMeshBuildDesc& desc,bool large,bool toe,bool nearDetail=true) {
    const auto bind=CubeMesh::MakeBootBind(large,false);
    const auto skin=BindArticulatedBoot(large,false,nearDetail);
    const float hinge=-bind.whole.center.z/bind.whole.size.z;
    const float restPivotZ=skin.heelSkin.center.z-skin.toeSkin.center.z;
    const float endMeters=toe ? bind.toe.center.z-bind.toe.size.z*.5f :
        bind.heel.center.z+bind.heel.size.z*.5f-restPivotZ;
    const float end=(endMeters-bind.whole.center.z)/bind.whole.size.z;
    // The original overlap envelopes contain two inset tongues rather than
    // coincident exterior faces. In extension the exposed strip reads as a
    // crease; at neutral neither tongue changes the outer authored silhouette.
    constexpr float linerScale=.91f;
    const auto size=[](float v) {return std::isfinite(v)&&v>.0001f?v:1.f;};
    const XMFLOAT3 outputScale{size(desc.size.x),size(desc.size.y),size(desc.size.z)};
    PrimitiveMeshBuildDesc unit=desc;
    unit.size={1.f,1.f,1.f};
    const auto shell=nearDetail ? BuildContour(unit,contours::kBoot) : BuildContour(unit,kMidBootContour.loops);
    PrimitiveMeshData mesh;
    mesh.vertices.reserve(shell.vertices.size()*2);
    mesh.indices.reserve(shell.indices.size()*2);
    const auto cut=[](PrimitiveMeshVertex a, const PrimitiveMeshVertex& b,float z) {
        const float t=(z-a.position.z)/(b.position.z-a.position.z);
        a.position={a.position.x+t*(b.position.x-a.position.x),a.position.y+t*(b.position.y-a.position.y),z};
        a.texcoord={a.texcoord.x+t*(b.texcoord.x-a.texcoord.x),a.texcoord.y+t*(b.texcoord.y-a.texcoord.y)};
        return a; // normal and tangent belong to the same original panel
    };
    const auto emit=[&](PrimitiveMeshVertex v) {
        const auto p=v.position;
        v.position={p.x*outputScale.x,p.y*outputScale.y,p.z*outputScale.z};
        XMStoreFloat3(&v.normal,XMVector3Normalize(XMVectorSet(v.normal.x/outputScale.x,
            v.normal.y/outputScale.y,v.normal.z/outputScale.z,0.f)));
        XMStoreFloat4(&v.tangent,XMVectorSetW(XMVector3Normalize(XMVectorSet(v.tangent.x*outputScale.x,
            v.tangent.y*outputScale.y,v.tangent.z*outputScale.z,0.f)),v.tangent.w));
        mesh.vertices.push_back(v);
    };
    const auto append=[&](const PrimitiveMeshVertex& a,const PrimitiveMeshVertex& b,const PrimitiveMeshVertex& c) {
        const auto n=XMVector3Cross(XMLoadFloat3(&b.position)-XMLoadFloat3(&a.position),
            XMLoadFloat3(&c.position)-XMLoadFloat3(&a.position));
        if(XMVectorGetX(XMVector3LengthSq(n))<=1.e-12f) return;
        const auto start=static_cast<uint32_t>(mesh.vertices.size());
        emit(a);emit(b);emit(c);
        mesh.indices.insert(mesh.indices.end(),{start,start+1,start+2});
    };
    // BuildContour stores its cap polygons first, then one quad per ring
    // panel. Cut whole panels to avoid extra seam vertices on fan diagonals.
    constexpr size_t maxSides=std::size(contours::kBoot[0]);
    const auto sides=nearDetail ? maxSides : std::size(kMidBootContour.loops[0]);
    for(size_t i=0;i<shell.vertices.size();) {
        const size_t faceSize=i<2*sides?sides:4;
        std::array<PrimitiveMeshVertex,maxSides+1> polygon{};
        size_t count=0;
        const auto inside=[&](float z) {return toe ? z>=hinge : z<=hinge;};
        for(size_t j=0;j<faceSize;++j) {
            const auto& a=shell.vertices[i+j];
            const auto& b=shell.vertices[i+(j+1)%faceSize];
            if(inside(a.position.z)) polygon[count++]=a;
            if(inside(a.position.z)!=inside(b.position.z)) polygon[count++]=cut(a,b,hinge);
        }
        for(size_t j=1;j+1<count;++j) append(polygon[0],polygon[j],polygon[j+1]);
        for(size_t j=0;j<count;++j) {
            auto a=polygon[j];
            auto b=polygon[(j+1)%count];
            if(a.position.z!=hinge || b.position.z!=hinge) continue;
            const auto u=XMVectorSetW(XMLoadFloat4(&a.tangent),0.f);
            const auto v=XMVector3Cross(XMLoadFloat3(&a.normal),u)*a.tangent.w;
            auto innerA=a,innerB=b;
            for(auto* point:{&innerA,&innerB}) {
                const auto was=XMLoadFloat3(&point->position);
                point->position.x*=linerScale;
                point->position.y*=linerScale;
                point->position.z=end;
                const auto delta=XMLoadFloat3(&point->position)-was;
                point->texcoord.x+=XMVectorGetX(XMVector3Dot(delta,u));
                point->texcoord.y+=XMVectorGetX(XMVector3Dot(delta,v));
            }
            const auto n=XMVector3Normalize(XMVector3Cross(XMLoadFloat3(&a.position)-XMLoadFloat3(&b.position),
                XMLoadFloat3(&innerA.position)-XMLoadFloat3(&b.position)));
            auto tangent=XMVector3Normalize(u-n*XMVector3Dot(n,u));
            if(XMVectorGetX(XMVector3LengthSq(tangent))<.1f)
                tangent=XMVector3Normalize(XMLoadFloat3(&a.position)-XMLoadFloat3(&b.position));
            const float hand=XMVectorGetX(XMVector3Dot(XMVector3Cross(n,tangent),v))<0.f?-1.f:1.f;
            for(auto* point:{&a,&b,&innerA,&innerB}) {
                XMStoreFloat3(&point->normal,n);
                XMStoreFloat4(&point->tangent,XMVectorSetW(tangent,hand));
            }
            append(b,a,innerA);
            append(b,innerA,innerB);
            auto center=innerA;
            // The shell has a sole lip, so a center above the lip would
            // make the cap fan cross the recess. Stay in the sole band.
            center.position={0.f,.5f*linerScale*(contours::kBoot[0][0][1]+contours::kBoot[1][0][1]),end};
            center.normal=innerA.normal=innerB.normal={0.f,0.f,toe?-1.f:1.f};
            center.tangent=innerA.tangent=innerB.tangent={1.f,0.f,0.f,toe?-1.f:1.f};
            for(auto* point:{&center,&innerA,&innerB}) point->texcoord={.5f+point->position.x,.5f-point->position.y};
            append(innerB,innerA,center);
        }
        i+=faceSize;
    }
    return mesh;
}

} // namespace isekai::culture
