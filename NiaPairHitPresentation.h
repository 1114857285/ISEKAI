#pragma once

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>

namespace isekai::companion::hit_presentation {
using namespace DirectX;

enum class RecoilStyle { Blade, CompanionArrow, ProjectileLead, ProjectileConvergence };

struct RecoilProfile {
    float compression, outward, downward, backward, maxDegrees;
};

constexpr RecoilProfile Profile(RecoilStyle style) noexcept {
    switch (style) {
    case RecoilStyle::CompanionArrow: return {.76f,.56f,.82f,.21f,42.f};
    case RecoilStyle::ProjectileLead: return {.71f,.64f,.82f,.24f,46.f};
    case RecoilStyle::ProjectileConvergence: return {.85f,.69f,.89f,.28f,56.f};
    default: return {.65f,.63f,.76f,.21f,53.f};
    }
}

// Recoil starts in compression on the hit-stop frame, then clears the arm
// and releases smoothly before the underlying one-shot reaction ends.
inline float TuckWeight(float seconds, float duration, RecoilStyle style) noexcept {
    if (!std::isfinite(seconds) || !std::isfinite(duration) || !(seconds>=0.f && duration>0.f && seconds<duration)) return 0.f;
    const auto ease=[](float t) { t=std::clamp(t,0.f,1.f); return t*t*(3.f-2.f*t); };
    const float phase=seconds/duration;
    const float compression=Profile(style).compression;
    return (compression+(1.f-compression)*ease(phase/.20f)) * ease((.94f-phase)/.57f);
}

// Rigid rotation at the shoulder, not four separately interpolated joints.
// The grip stays in the same hand frame and both limb lengths stay invariant.
// This is only for a sampled, no-longer-attacking one-handed enemy reaction.
inline bool TuckArm(std::array<XMFLOAT4X4,4>& chain, FXMVECTOR otherShoulder, FXMVECTOR bodyUp,
    float weight, RecoilStyle style) noexcept {
    if (!std::isfinite(weight) || weight<=0.f) return false;
    auto length=[](FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); };
    const auto pivot=XMLoadFloat4x4(&chain[0]).r[3];
    const auto radial=XMLoadFloat4x4(&chain[2]).r[3]-pivot;
    const auto shoulders=pivot-otherShoulder;
    if (!(length(radial)>.10f && length(shoulders)>.10f && length(bodyUp)>.10f)) return false;
    const auto side=XMVector3Normalize(shoulders);
    const auto up=XMVector3Normalize(bodyUp-side*XMVectorGetX(XMVector3Dot(bodyUp,side)));
    if (!(length(up)>.99f)) return false;
    const auto front=XMVector3Cross(side,up);
    const auto from=XMVector3Normalize(radial);
    const auto profile=Profile(style);
    const auto to=XMVector3Normalize(side*profile.outward-up*profile.downward-front*profile.backward);
    const auto axis=XMVector3Cross(from,to);
    if (!(length(axis)>1.e-4f)) return false;
    const float angle=std::atan2(length(axis),XMVectorGetX(XMVector3Dot(from,to)));
    const float sweep=(std::min)(angle,XMConvertToRadians(profile.maxDegrees))*std::clamp(weight,0.f,1.f);
    const auto local=XMMatrixTranslationFromVector(-pivot)*XMMatrixRotationNormal(XMVector3Normalize(axis),sweep)*
        XMMatrixTranslationFromVector(pivot);
    auto result=chain;
    for (size_t i=0;i<result.size();++i) {
        auto frame=XMLoadFloat4x4(&chain[i])*local;
        if (i==0) frame.r[3]=pivot;
        if (XMMatrixIsNaN(frame) || XMMatrixIsInfinite(frame)) return false;
        XMStoreFloat4x4(&result[i],frame);
    }
    chain=result;
    return true;
}

// Release the weapon profile toward the owner's flank after the shoulder
// recoil. Rotate hand and grip together around the actual forearm, never move
// the wrist or change the grip-to-hand transform. Works in model space,
// independent of active camera or the attack/collision pose.
inline float RollBladeToFlank(std::array<XMFLOAT4X4,4>& chain, FXMVECTOR otherShoulder, FXMVECTOR bodyUp,
    const XMFLOAT3& bladeBase, const XMFLOAT3& bladeTip, float weight) noexcept {
    if (!std::isfinite(weight) || !(weight > 0.f)) return 0.f;
    const auto wrist = XMLoadFloat4x4(&chain[2]);
    const auto grip = XMLoadFloat4x4(&chain[3]);
    const auto sideRaw = XMLoadFloat4x4(&chain[0]).r[3]-otherShoulder;
    const auto forearm = wrist.r[3]-XMLoadFloat4x4(&chain[1]).r[3];
    const auto length = [](FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); };
    if (!(length(sideRaw) > .10f && length(forearm) > .06f)) return 0.f;
    const auto side = XMVector3Normalize(sideRaw);
    const auto upRaw = bodyUp-side*XMVectorGetX(XMVector3Dot(bodyUp,side));
    if (!(length(upRaw) > .10f)) return 0.f;
    const auto up = XMVector3Normalize(upRaw);
    const auto front = XMVector3Cross(side,up);
    const auto axis = XMVector3Normalize(forearm);
    const auto flatten = [&](FXMVECTOR v) { return v-axis*XMVectorGetX(XMVector3Dot(v,axis)); };
    const auto from = flatten(XMVector3TransformNormal(XMLoadFloat3(&bladeTip)-XMLoadFloat3(&bladeBase),grip));
    const auto to = flatten(.24f*side-.70f*up-.67f*front);
    if (!(length(from) > .04f && length(to) > .10f)) return 0.f;
    const float sinAngle = XMVectorGetX(XMVector3Dot(axis,XMVector3Cross(from,to)));
    const float cosAngle = XMVectorGetX(XMVector3Dot(from,to));
    // Antipodes have no stable roll direction as the underlying pose moves.
    if (!(cosAngle >= 0.f || std::abs(sinAngle) > .04f * length(from) * length(to))) return 0.f;
    const float limit = XMConvertToRadians(31.f);
    const float roll = std::clamp(std::atan2(sinAngle,cosAngle),-limit,limit)*std::clamp(weight,0.f,1.f);
    if (!std::isfinite(roll) || std::abs(roll) < .001f) return 0.f;
    const auto transform = XMMatrixTranslationFromVector(-wrist.r[3]) * XMMatrixRotationNormal(axis,roll) *
        XMMatrixTranslationFromVector(wrist.r[3]);
    auto hand = wrist*transform;
    const auto weapon = grip*transform;
    hand.r[3]=wrist.r[3];
    if (XMMatrixIsNaN(hand) || XMMatrixIsInfinite(hand) || XMMatrixIsNaN(weapon) || XMMatrixIsInfinite(weapon)) return 0.f;
    XMStoreFloat4x4(&chain[2],hand);
    XMStoreFloat4x4(&chain[3],weapon);
    return roll;
}

// If the blade is aligned to the forearm, rolling that axis cannot change its
// silhouette. Use a bounded wrist deviation in the plane of the actual blade
// and the flank target. Keep all joint positions and the rigid in-hand mount.
inline float DeflectBladeToFlank(std::array<XMFLOAT4X4,4>& chain, FXMVECTOR otherShoulder, FXMVECTOR bodyUp,
    const XMFLOAT3& bladeBase, const XMFLOAT3& bladeTip, float weight) noexcept {
    if (!std::isfinite(weight) || !(weight > 0.f)) return 0.f;
    auto wrist=XMLoadFloat4x4(&chain[2]);
    const auto grip=XMLoadFloat4x4(&chain[3]);
    const auto sideRaw=XMLoadFloat4x4(&chain[0]).r[3]-otherShoulder;
    const auto localBlade=XMLoadFloat3(&bladeTip)-XMLoadFloat3(&bladeBase);
    const auto blade=XMVector3TransformNormal(localBlade,grip);
    const auto length=[](FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); };
    if (!(length(sideRaw)>.10f && length(blade)>.15f)) return 0.f;
    const auto side=XMVector3Normalize(sideRaw);
    const auto upRaw=bodyUp-side*XMVectorGetX(XMVector3Dot(bodyUp,side));
    if (!(length(upRaw)>.10f)) return 0.f;
    const auto up=XMVector3Normalize(upRaw), front=XMVector3Cross(side,up);
    const auto desired=XMVector3Normalize(.44f*side-.34f*up-.83f*front);
    const auto from=XMVector3Normalize(blade);
    const auto cross=XMVector3Cross(from,desired);
    const float lengthCross=length(cross), dot=XMVectorGetX(XMVector3Dot(from,desired));
    if (!(lengthCross>.015f && dot>-.97f)) return 0.f;
    const float angle=(std::min)(std::atan2(lengthCross,dot),XMConvertToRadians(22.f))*std::clamp(weight,0.f,1.f);
    if (!std::isfinite(angle) || angle<.001f) return 0.f;
    const auto anchor=wrist.r[3];
    const auto transform=XMMatrixTranslationFromVector(-anchor)*XMMatrixRotationNormal(XMVector3Normalize(cross),angle)*
        XMMatrixTranslationFromVector(anchor);
    wrist=wrist*transform;
    wrist.r[3]=anchor;
    const auto weapon=grip*transform;
    if (XMMatrixIsNaN(wrist) || XMMatrixIsInfinite(wrist) || XMMatrixIsNaN(weapon) || XMMatrixIsInfinite(weapon)) return 0.f;
    XMStoreFloat4x4(&chain[2],wrist);
    XMStoreFloat4x4(&chain[3],weapon);
    return angle;
}
}
