#pragma once
#include <DirectXMath.h>
#include <algorithm>
#include <cmath>

// Presentation-only rigid contacts. An animated weapon's combat socket is
// never moved. Distances are taken from the actual transformed mesh, in metres.
namespace CubeMesh::Contact {
using namespace DirectX;
inline float Length(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
// Closest point on/in the finite grip cylinder (model-space dimensions).
inline XMFLOAT3 GripPoint(XMFLOAT3 p, float centreY, float height, float radius) {
    const float r=std::hypot(p.x,p.z);
    const float mul=r>radius ? radius/r : 1.f;
    return {p.x*mul,std::clamp(p.y,centreY-height*.5f,centreY+height*.5f),p.z*mul};
}
inline float GripGap(FXMVECTOR palm,FXMMATRIX cylinder) {
    XMFLOAT3 p{}; XMStoreFloat3(&p,XMVector3TransformCoord(palm,XMMatrixInverse(nullptr,cylinder)));
    const XMFLOAT3 target=GripPoint(p,0.f,1.f,.5f);
    return Length(palm-XMVector3TransformCoord(XMLoadFloat3(&target),cylinder));
}
inline XMVECTOR BowWindow(FXMVECTOR grip,FXMMATRIX bow,float scale) {
    // Offset a real arrow shelf from the bow grip (no arrow through the fist).
    return grip+XMVector3Normalize(bow.r[1])*(.115f*scale)+XMVector3Normalize(bow.r[0])*(.044f*scale);
}
// Arrow local +Z points to the tip, and the shaft rear is behind its origin.
// One rigid transform for shaft, head and vanes, independent of wrist twist.
inline bool HeldArrowFrame(FXMVECTOR nock,FXMVECTOR shelf,FXMVECTOR bowUp,float scale,float shaftRear,
    float nockingWeight,XMMATRIX& result) {
    if(!(scale>0.f))return false;
    // Position inputs can come either from a matrix row (w=1) or an
    // XMFLOAT3 load (w=0). A direction must not inherit that difference.
    auto aim=XMVectorSetW(shelf-nock-XMVector3Normalize(bowUp)*(.19f*scale*(1.f-nockingWeight)),0.f);
    if(Length(aim)<.02f)return false;
    auto forward=XMVector3Normalize(aim), side=XMVector3Cross(bowUp,forward);
    if(Length(side)<1.e-4f)side=XMVector3Cross(std::abs(XMVectorGetZ(forward))<.9f?g_XMIdentityR2:g_XMIdentityR0,forward);
    auto x=XMVector3Normalize(side);result=XMMatrixIdentity();
    result.r[0]=x*scale;result.r[1]=XMVector3Normalize(XMVector3Cross(forward,x))*scale;
    result.r[2]=forward*scale;result.r[3]=XMVectorSetW(nock-result.r[2]*shaftRear,1.f);
    return true;
}
// Length of a segment *inside* the rendered body core. Inset ignores
// tangencies against the clothing surface; does not assert all mesh triangles.
inline float SegmentInside(FXMVECTOR a,FXMVECTOR b,FXMMATRIX box) {
    const XMMATRIX inv=XMMatrixInverse(nullptr,box);
    XMFLOAT3 p{}, d{};
    XMStoreFloat3(&p,XMVector3TransformCoord(a,inv));
    XMStoreFloat3(&d,XMVector3TransformNormal(b-a,inv));
    float low=0.f,high=1.f;
    const auto slab=[&](float origin,float delta) {
        constexpr float bound=.46f;
        if (std::abs(delta)<1.e-7f) return std::abs(origin)<bound;
        float x=(-bound-origin)/delta,y=(bound-origin)/delta;
        if(x>y)std::swap(x,y);
        low=(std::max)(low,x);high=(std::min)(high,y);
        return high>low;
    };
    return slab(p.x,d.x)&&slab(p.y,d.y)&&slab(p.z,d.z)?(high-low)*Length(b-a):0.f;
}
// Nod the head out of a blade passing close to the face (typically during
// anticipation). The rigid head rotates about the existing neck joint; no
// translations, combat sockets or actor root are authored by this helper.
inline float AvoidBladeAtNeck(FXMVECTOR base,FXMVECTOR tip,FXMVECTOR pivot,FXMVECTOR headSize,
    float weight,XMMATRIX& head) {
    if (!(weight>0.f)) return 0;
    const auto axisLine=tip-base, lever=head.r[3]-pivot;
    float l2=XMVectorGetX(XMVector3LengthSq(axisLine));
    if(l2<1.e-6f||Length(lever)<.03f) return 0;
    float t=std::clamp(XMVectorGetX(XMVector3Dot(head.r[3]-base,axisLine))/l2,0.f,1.f);
    const auto away=head.r[3]-(base+axisLine*t);
    if(Length(away)>.46f)return 0; // no matrix inversions for distant weapons
    const auto cross=XMVector3Cross(lever,away);
    if(Length(cross)<1.e-6f)return 0;
    const XMMATRIX size=XMMatrixScalingFromVector((headSize+XMVectorReplicate(.075f))*(1.f/.92f));
    auto amount=[&](CXMMATRIX m){return SegmentInside(base,tip,size*m);};
    const float original=amount(head);
    if (original<=0.f) return 0;
    const auto axis=XMVector3Normalize(cross);
    const auto pre=head*XMMatrixTranslationFromVector(-pivot), post=XMMatrixTranslationFromVector(pivot);
    auto turned=[&](float radians) {return pre*XMMatrixRotationAxis(axis,radians)*post;};
    constexpr float limit=.44f;
    float lo=0,hi=limit;
    if(amount(turned(hi))>=original) return 0;
    // For a near-grazing edge find the smallest correcting angle rather than
    // snapping to a full recoil pose. Fade out before the authority interval.
    for(unsigned i=0;i<8;++i){float mid=.5f*(lo+hi);if(amount(turned(mid))>0)lo=mid;else hi=mid;}
    hi*=std::clamp(weight,0.f,1.f);
    head=turned(hi);
    return hi;
}
}
