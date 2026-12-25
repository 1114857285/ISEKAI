#pragma once
#include "CubeRigLibraryDetail.h"

namespace CubeMesh {
inline DirectX::XMVECTOR PalmKnuckleCenter(const CubeRigLibrary::DetailPose& pose,bool right) {
    using namespace DirectX;
    size_t i=CubeRigLibrary::FingerBegin+(right?20:0);
    auto pos=[&](size_t k){return XMLoadFloat4x4(&pose.matrix[i+k]).r[3];};
    return XMVectorSetW((pos(4)+pos(8)+pos(12)+pos(16))*.25f,0);
}
// The palm fits the actual knuckle row of the source hand, not the old
// stylized fist. The thirty rigid phalanges remain bound to their own joints.
template<class Submit>
inline unsigned SubmitHandSkin(const CubeRigLibrary::DetailClip& clip,const CubeRigLibrary::DetailPose& pose,
    bool right, DirectX::FXMMATRIX wrist,const Submit& submit,bool useStaticBind=true) {
    using namespace DirectX;
    size_t start=CubeRigLibrary::FingerBegin+(right?20:0);
    auto m=[&](size_t i){return XMLoadFloat4x4(&pose.matrix[i]);};
    const auto index=m(start+4).r[3], pinky=m(start+16).r[3];
    const auto end=PalmKnuckleCenter(pose,right);
    auto row=XMVectorSetW(index-pinky,0);
    float spread=XMVectorGetX(XMVector3Length(row));
    if (!(spread>0.0001f)) return 0;
    // Align the broad face across the knuckles; preserve local roll on pronation.
    XMMATRIX support=XMMatrixIdentity(); support.r[0]=XMVector3Normalize(row);
    support.r[2]=XMVector3Normalize(XMVector3Cross(support.r[0],-end));
    XMMATRIX palm;
    if (!TryFitRigidSpan(XMVectorZero(),end,support,spread+.024f,.045f,.015f,palm)) return 0;
    submit(right?11u:8u,palm*wrist);
    unsigned count=1;
    for(size_t i=start;i<start+20;++i) {
        if ((i-start)%4==3) continue; // The tip is the endpoint, not a fourth phalanx.
        const auto parent=m(i); XMMATRIX local;
        if (useStaticBind && clip.tracks[i].bound) local=XMLoadFloat4x4(&clip.tracks[i].meshBind)*parent;
        else {
            float width=i-start<4?.024f:.018f;
            if (!TryFitRigidSpan(parent.r[3],m(i+1).r[3],parent,width,width,.002f,local)) continue;
        }
        submit(static_cast<unsigned>(400+i-CubeRigLibrary::FingerBegin),local*wrist); ++count;
    }
    return count;
}
}
