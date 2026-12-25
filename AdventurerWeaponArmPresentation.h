#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>

// Model-space, presentation-only joint solver. The gameplay-pose sampler and
// weapon socket frames are not inputs that this solver is allowed to modify.
namespace isekai::adventurer::weapon_arms {
using namespace DirectX;

struct Arm {
    XMFLOAT4X4 shoulder, elbow, wrist, palm;
};

inline float Length(FXMVECTOR v) noexcept { return XMVectorGetX(XMVector3Length(v)); }
inline float Dot(FXMVECTOR a, FXMVECTOR b) noexcept { return XMVectorGetX(XMVector3Dot(a,b)); }
inline XMVECTOR Project(FXMVECTOR v, FXMVECTOR unit) noexcept { return v - unit*Dot(v,unit); }
inline XMVECTOR Position(const XMFLOAT4X4& m) noexcept { return XMVectorSet(m._41,m._42,m._43,0.f); }
inline bool Finite(FXMVECTOR v) noexcept { return !XMVector3IsNaN(v) && !XMVector3IsInfinite(v); }

// Rotate the existing elbow plane about the shoulder-to-wrist chord. Unlike
// Solve(), this fixes both end frames, including the wrist and hand roll.
inline bool SwingElbowToward(Arm& arm, FXMVECTOR outward, float weight) noexcept {
    const auto shoulder=Position(arm.shoulder), elbow=Position(arm.elbow), wrist=Position(arm.wrist);
    const float chord=Length(wrist-shoulder);
    if (!Finite(outward) || !(weight>0.f && chord>.08f)) return false;
    const auto axis=(wrist-shoulder)/chord;
    const auto radial=Project(elbow-shoulder,axis), guide=Project(outward,axis);
    const float radius=Length(radial), guideLength=Length(guide);
    if (!(radius>.025f && guideLength>.08f)) return false;
    const auto from=radial/radius, to=guide/guideLength;
    const float sine=Dot(axis,XMVector3Cross(from,to));
    const float angle=XMConvertToRadians(34.f)*std::clamp(weight,0.f,1.f)*sine;
    // The signed sine goes to zero at both alignment and the antipode. This
    // deliberately avoids snapping to the other elbow plane at a singularity.
    if (!std::isfinite(angle) || std::abs(angle)<1.e-4f) return false;
    const auto twist=XMQuaternionRotationNormal(axis,angle);
    const auto newElbow=shoulder+XMVector3Rotate(elbow-shoulder,twist);
    const auto rotate=[&](const XMFLOAT4X4& frame,FXMVECTOR joint,XMFLOAT4X4& out) {
        auto m=XMLoadFloat4x4(&frame);
        for (size_t i=0;i<3;++i) m.r[i]=XMVectorSetW(XMVector3Rotate(m.r[i],twist),0.f);
        m.r[3]=XMVectorSetW(joint,1.f);
        if (XMMatrixIsNaN(m) || XMMatrixIsInfinite(m)) return false;
        XMStoreFloat4x4(&out,m);
        return true;
    };
    Arm candidate=arm;
    if (!rotate(arm.shoulder,shoulder,candidate.shoulder) || !rotate(arm.elbow,newElbow,candidate.elbow)) return false;
    arm=candidate;
    return true;
}

inline float PairCutElbowWeight(float phase) noexcept {
    const auto ease=[](float t) {
        t=std::clamp(t,0.f,1.f); return t*t*(3.f-2.f*t);
    };
    return ease((phase-.08f)/.17f)*ease((.53f-phase)/.18f);
}

inline bool Solve(Arm& arm, bool left, FXMVECTOR bodyRight, FXMVECTOR bodyUp, FXMVECTOR goal) noexcept {
    const auto s=Position(arm.shoulder), e=Position(arm.elbow), w=Position(arm.wrist), p=Position(arm.palm);
    const float a=Length(e-s), b=Length(w-e), c=Length(p-w), d=Length(goal-s);
    if (!Finite(goal) || !Finite(bodyRight) || !Finite(bodyUp) ||
        !(a>.06f && b>.06f && c>.02f && d>.016f && d<=a+b+c+1.e-5f)) return false;
    const auto direction=XMVector3Normalize(goal-s);
    const auto right=XMVector3Normalize(bodyRight);
    const auto up=XMVector3Normalize(Project(bodyUp,right));
    if (Length(up)<.99f) return false;
    const auto lateral=right*(left ? -1.f : 1.f);
    const auto forward=XMVector3Cross(right,up);
    // Parallel transport the anatomically preferred elbow plane out of a
    // ready stance. Near the antipode use a second (down/forward) reference
    // selected by the actual incoming orientation, not the socket roll.
    const auto reference=XMVector3Normalize(forward*.65f-up*.70f-lateral*.20f);
    auto poleAtReference=XMVector3Normalize(Project(lateral*.90f-up*.56f-forward*.19f,reference));
    const float cosine=std::clamp(Dot(reference,direction),-1.f,1.f);
    XMVECTOR pole;
    if (cosine > -.995f) {
        const auto axis=XMVector3Cross(reference,direction);
        const auto swing=XMQuaternionNormalize(XMVectorSetW(axis,1.f+cosine));
        pole=XMVector3Normalize(XMVector3Rotate(poleAtReference,swing));
    } else {
        auto fallback=Project(lateral-up*.2f,direction);
        if (Length(fallback)<1.e-4f) fallback=Project(forward,direction);
        pole=XMVector3Normalize(fallback);
    }
    if (!Finite(pole) || Length(pole)<.99f) return false;
    const float oldFold=std::acos(std::clamp(Dot(XMVector3Normalize(w-e),XMVector3Normalize(p-w)),-1.f,1.f));
    // Preserve modest bend intent; the physical pose, not the apparent
    // position of the prop, sets the bound. Keep exact lengths.
    const float fold=XMConvertToRadians(39.f)*std::tanh(oldFold/XMConvertToRadians(110.f));
    const float desired=std::sqrt(b*b+c*c+2.f*b*c*std::cos(fold));
    const float hi=(std::min)(b+c,d+a), lo=(std::max)(std::abs(b-c),std::abs(d-a));
    if (!(hi>0.f) || lo>hi+1.e-5f) return false;
    const float span=std::clamp(desired,(std::min)(lo,hi),hi);
    const float along=(d*d+a*a-span*span)/(2.f*d);
    const auto elbow=s+direction*along+pole*std::sqrt((std::max)(0.f,a*a-along*along));
    const auto fore=XMVector3Normalize(goal-elbow);
    const auto normal=XMVector3Normalize(XMVector3Cross(direction,pole));
    const auto wristPole=XMVector3Normalize(XMVector3Cross(normal,fore));
    const float wristAlong=(span*span+b*b-c*c)/(2.f*span);
    const auto wrist=elbow+fore*wristAlong+wristPole*std::sqrt((std::max)(0.f,b*b-wristAlong*wristAlong));
    const auto frame=[&](const XMFLOAT4X4& bind,FXMVECTOR pos,FXMVECTOR segment,XMFLOAT4X4& out) {
        const auto old=XMLoadFloat4x4(&bind);
        const auto y=XMVector3Normalize(segment);
        const auto x=XMVector3Normalize(XMVector3Cross(y,normal*(left ? -1.f : 1.f)));
        const auto z=XMVector3Cross(x,y);
        const XMMATRIX basis(XMVectorSetW(x*Length(old.r[0]),0.f),XMVectorSetW(y*Length(old.r[1]),0.f),
            XMVectorSetW(z*Length(old.r[2]),0.f),XMVectorSetW(pos,1.f));
        if (Length(x)<.99f || Length(y)<.99f || XMMatrixIsNaN(basis) || XMMatrixIsInfinite(basis)) return false;
        XMStoreFloat4x4(&out,basis);
        return true;
    };
    Arm out=arm;
    if (!frame(arm.shoulder,s,elbow-s,out.shoulder) ||
        !frame(arm.elbow,elbow,wrist-elbow,out.elbow) ||
        !frame(arm.wrist,wrist,goal-wrist,out.wrist)) return false;
    out.palm._41=XMVectorGetX(goal);out.palm._42=XMVectorGetY(goal);out.palm._43=XMVectorGetZ(goal);
    arm=out;
    return true;
}

// The lead hand can slide along the original shaft to its real grip, when
// reachable. The rear hand, shaft direction and frame stay unchanged.
inline XMVECTOR ReachableLeadOnShaft(const Arm& arm,FXMVECTOR rear,float spacing) noexcept {
    const auto s=Position(arm.shoulder), e=Position(arm.elbow), w=Position(arm.wrist), p=Position(arm.palm);
    if (Length(p-rear)<.10f) return p;
    const auto axis=XMVector3Normalize(p-rear);
    const auto rel=rear-s;
    const float along=Dot(rel,axis), maximum=Length(e-s)+Length(w-e)+Length(p-w)-1.e-5f;
    const auto radial=Project(rel,axis);
    const float available=maximum*maximum-Dot(radial,radial);
    if (!(available>=0.f)) return p;
    const float extent=std::sqrt(available);
    return rear+axis*std::clamp(spacing,-along-extent,-along+extent);
}
}
