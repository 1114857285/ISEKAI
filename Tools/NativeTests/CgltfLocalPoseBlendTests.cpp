// Calls the production CPU sampler, without starting an engine or scene.
#include "../../CgltfLoader.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

using namespace DirectX;

static unsigned checks;
static void Require(bool pass, const char* what) {
    ++checks;
    if (pass) return;
    std::fprintf(stderr, "%s\n", what);
    std::exit(1);
}

static bool Near(float a, float b) { return std::fabs(a-b) <= 0.00002f; }
static XMFLOAT3 Origin(const XMFLOAT4X4& m) { return {m._41,m._42,m._43}; }
static float Distance(const XMFLOAT3& a, const XMFLOAT3& b) {
    return XMVectorGetX(XMVector3Length(XMVectorSubtract(XMLoadFloat3(&a),XMLoadFloat3(&b))));
}
static bool SameMatrices(const std::vector<XMFLOAT4X4>& a, const std::vector<XMFLOAT4X4>& b) {
    return a.size() == b.size() && std::memcmp(a.data(),b.data(),a.size()*sizeof(XMFLOAT4X4)) == 0;
}

static CgltfRuntimeAnimationChannelData Channel(int joint, const char* path, XMFLOAT4 a, XMFLOAT4 b) {
    CgltfRuntimeAnimationChannelData channel;
    channel.targetNodeIndex = channel.targetJointIndex = joint;
    channel.targetPath = path;
    channel.interpolation = "linear";
    channel.keyCount = channel.outputValueCount = 2;
    channel.outputComponentCount = channel.targetPath == "rotation" ? 4 : 3;
    channel.endTime = 1.f;
    channel.inputTimes = {0.f,1.f};
    channel.outputValues = {a,b};
    return channel;
}

int main() {
    // Deliberately child-first skeleton: the skin and socket must resolve the
    // same graph even when neither parent precedes its child in the palette.
    CgltfRuntimeSkeletonData rig;
    rig.joints.resize(3);
    rig.nodeToJoint = {0,1,2};
    for (int i=0; i<3; ++i) {
        auto& j = rig.joints[i];
        j.nodeIndex = i;
        j.parentJointIndex = i==2 ? -1 : i+1;
        const float localX = i==0 ? .25f : i==1 ? 1.f : 0.f;
        const float bindX = i==0 ? 1.25f : i==1 ? 1.f : 0.f;
        j.localBindTranslation = {localX,0.f,0.f};
        XMStoreFloat4x4(&j.localBindMatrix,XMMatrixTranslation(localX,0,0));
        XMStoreFloat4x4(&j.jointWorldMatrix,XMMatrixTranslation(bindX,0,0));
        XMStoreFloat4x4(&j.rootPreTransformMatrix,XMMatrixIdentity());
        XMStoreFloat4x4(&j.inverseBindMatrix,XMMatrixTranslation(-bindX,0,0));
    }
    rig.joints[0].name = "WeaponGrip";
    rig.joints[1].name = "Elbow";
    rig.joints[2].name = "Shoulder";
    const std::vector<CgltfRuntimeSkeletonData> rigs{rig,rig};

    CgltfRuntimeAnimationClipData a, b;
    a.skeletonIndex = b.skeletonIndex = 0;
    a.endTime = a.duration = b.endTime = b.duration = 1.f;
    const XMFLOAT4 identity{0,0,0,1};
    // Same physical 120-degree turn as [0,0,+sin(60),+cos(60)], but
    // with opposite sign. A long-arc or component blend fails the 30-degree check.
    const XMFLOAT4 negative120{0,0,-std::sqrt(3.f)/2.f,-.5f};
    a.channels = {Channel(2,"rotation",identity,identity)};
    b.channels = {Channel(2,"rotation",negative120,negative120),
        Channel(2,"translation",{0,1.25f,0,0},{0,2.25f,0,0}),
        Channel(2,"scale",{1,1,1,0},{1,1,2,0})};
    a.mappedChannelCount = 1;
    b.mappedChannelCount = 3;
    auto different = b;
    different.skeletonIndex = 1;
    auto partial = b;
    partial.channels.push_back(Channel(0,"rotation",negative120,negative120));
    ++partial.mappedChannelCount;
    const std::vector<CgltfRuntimeAnimationClipData> clips{a,b,different,partial};
    CgltfRuntimeAnimationPaletteResult first,last,out;
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,first),"sample primary alone");
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,1,.75f,3,last),"sample secondary alone");

    CgltfRuntimePoseBlend blend{1,.75f,0.f};
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&blend) &&
        SameMatrices(out.jointModelMatrices,first.jointModelMatrices) && SameMatrices(out.palette,first.palette),
        "weight zero must match the primary pose byte for byte");
    blend.weight = 1.f;
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&blend) &&
        SameMatrices(out.jointModelMatrices,last.jointModelMatrices) && SameMatrices(out.palette,last.palette),
        "weight one must match the secondary pose byte for byte at its own clock");

    blend.weight = .25f;
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&blend) &&
        out.success && out.finite && Near(out.secondarySampleTime,.75f) && Near(out.secondaryWeight,.25f),
        "one-quarter blend samples both correct clocks");
    const auto& joint = out.jointModelMatrices;
    Require(Near(joint[2]._11,std::sqrt(3.f)/2.f) && Near(joint[2]._12,.5f) && Near(joint[2]._21,-.5f),
        "normalized shortest-arc SLERP gives a rigid 30-degree turn before FK");
    Require(Near(joint[2]._42,.5f) && Near(joint[2]._33,1.1875f),"local translation and scale use the same weight");
    Require(Near(Distance(Origin(joint[2]),Origin(joint[1])),1.f) &&
        Near(Distance(Origin(joint[1]),Origin(joint[0])),.25f),"fixed local offsets retain both segment lengths");
    XMFLOAT3 skinnedGrip{};
    XMStoreFloat3(&skinnedGrip,XMVector3TransformCoord(XMVectorSet(1.25f,0,0,1),XMLoadFloat4x4(&out.palette[0])));
    Require(Near(Distance(skinnedGrip,Origin(joint[0])),0.f) &&
        Near(skinnedGrip.x,1.25f*std::sqrt(3.f)/2.f) && Near(skinnedGrip.y,1.125f),
        "the bind-space skin point and the model-space weapon socket use the same FK output");

    CgltfRuntimePoseBlend masked{3,.75f,1.f,[](const std::string& name) { return name == "WeaponGrip"; }};
    Require(BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&masked) &&
        std::memcmp(out.jointModelMatrices.data()+1,first.jointModelMatrices.data()+1,2*sizeof(XMFLOAT4X4)) == 0 &&
        Near(out.jointModelMatrices[0]._11,-.5f) && Near(out.jointModelMatrices[0]._41,1.25f),
        "the joint filter blends only the selected local channels and preserves the ancestor branch");
    blend.clipIndex = 2;
    Require(!BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&blend) &&
        !out.success && out.palette.empty() && out.jointModelMatrices.empty(),
        "a clip bound to another skeleton is rejected even with the same joint count and names");
    blend.clipIndex = 1;
    auto malformed = rigs;
    malformed[0].joints[2].parentJointIndex = 0;
    Require(!BuildCgltfRuntimeAnimationPalette(malformed,clips,0,0,.25f,3,out,nullptr,&blend) &&
        !out.success,"a cyclic graph never publishes a blended pose");
    malformed = rigs;
    malformed[0].joints[0].inverseBindMatrix._11 = std::numeric_limits<float>::quiet_NaN();
    Require(!BuildCgltfRuntimeAnimationPalette(malformed,clips,0,0,.25f,3,out,nullptr,&blend) &&
        !out.finite,"a nonfinite bind cannot be presented as an accepted pose");
    blend.weight = std::numeric_limits<float>::quiet_NaN();
    Require(!BuildCgltfRuntimeAnimationPalette(rigs,clips,0,0,.25f,3,out,nullptr,&blend) &&
        !out.success && out.palette.empty(),"a nonfinite blend weight fails closed");
    std::printf("glTF production local-TRS sampler: %u checks passed (offline math; no runtime scene).\n",checks);
}
