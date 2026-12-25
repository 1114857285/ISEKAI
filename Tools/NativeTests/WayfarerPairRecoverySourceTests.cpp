// Offline asset math only: real disk assets, native Cgltf sampler, no scene or GPU.
#include "../../CgltfLoader.h"
#include "../../AdventurerWeaponArmPresentation.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <limits>

using DirectX::XMFLOAT4X4;
static void Require(bool ok, const char* condition, float phase=0.f) {
    if (ok) return;
    std::fprintf(stderr, "%s at %.6f\n", condition, phase);
    std::exit(1);
}
static size_t Joint(const CgltfRuntimeSkeletonData& rig, const std::string& name) {
    const auto i=std::find_if(rig.joints.begin(),rig.joints.end(),[&](const auto& j){return j.name==name;});
    Require(i!=rig.joints.end(),name.c_str());
    return static_cast<size_t>(i-rig.joints.begin());
}
static CgltfRuntimeAnimationClipData ReadClip(const CgltfModelData& disk, const CgltfRuntimeSkeletonData& rig,
    const char* name) {
    const auto a=std::find_if(disk.animations.begin(),disk.animations.end(),[&](const auto& row){return row.name==name;});
    Require(a!=disk.animations.end(),name);
    CgltfRuntimeAnimationClipData out;
    out.name=a->name; out.skeletonIndex=0; out.startTime=a->startTime; out.endTime=out.duration=a->duration;
    // The GLBs are motion-only. Bind channels by exact node name to the
    // packed model (the same policy as the production external clip import).
    for (const auto& c : a->channels) {
        const auto i=Joint(rig,disk.nodes.at(static_cast<size_t>(c.targetNodeIndex)).name);
        CgltfRuntimeAnimationChannelData x;
        x.targetNodeIndex=rig.joints[i].nodeIndex; x.targetJointIndex=static_cast<int>(i);
        x.targetPath=c.targetPath; x.interpolation=c.interpolation;
        x.keyCount=c.keyCount; x.outputValueCount=c.outputValueCount; x.outputComponentCount=c.outputComponentCount;
        x.startTime=c.startTime; x.endTime=c.endTime;
        x.inputTimes=c.inputTimes; x.outputValues=c.outputValues; x.outputScalars=c.outputScalars;
        out.channels.push_back(std::move(x));
    }
    out.mappedChannelCount=static_cast<int>(out.channels.size());
    Require(out.mappedChannelCount>0 && out.endTime>out.startTime,name);
    return out;
}
static float Difference(const XMFLOAT4X4& a,const XMFLOAT4X4& b) {
    float maximum=0.f;
    for(size_t row=0;row<4;++row) for(size_t col=0;col<4;++col) {
        const float diff=std::abs(a.m[row][col]-b.m[row][col]);
        if (!std::isfinite(diff)) return (std::numeric_limits<float>::infinity)();
        maximum=(std::max)(maximum,diff);
    }
    return maximum;
}
static float Distance(const XMFLOAT4X4& a,const XMFLOAT4X4& b) {
    return std::hypot(a._41-b._41,a._42-b._42,a._43-b._43);
}
int wmain(int argc,wchar_t** argv) {
    const bool nia=argc==5 && std::wcscmp(argv[4],L"Nia")==0;
    Require(argc==4 || nia,"usage: test <packed model> <original motion> <recovery motion> [Nia]");
    CgltfModelData mesh, base, recover;
    Require(mesh.LoadGLB(argv[1]),"read packed target");
    Require(mesh.runtimeSkeletons.size()==1,"authored target skin");
    Require(base.LoadGLB(argv[2],true) && recover.LoadGLB(argv[3],true),"read both real motions");
    const auto& rig=mesh.runtimeSkeletons.front();
    const std::vector<CgltfRuntimeAnimationClipData> clips{ReadClip(base,rig,nia ? "BowRelease" : "SwordShieldLight"),
        ReadClip(recover,rig,nia ? "NiaAssistHandRelease" : "WayfarerPairRecover")};
    constexpr const char* swordOwned[]{"Spine","Chest","Neck","Head","LeftClavicle","RightClavicle",
        "LeftShoulder","LeftElbow","RightShoulder","RightElbow"};
    constexpr const char* assistOwned[]{"RightShoulder","RightElbow"};
    const auto* owned=nia ? assistOwned : swordOwned;
    const auto editCount=nia ? std::size(assistOwned) : std::size(swordOwned);
    std::vector<bool> edit(rig.joints.size(),false);
    for (size_t n=0; n<editCount; ++n) { const auto i=Joint(rig,owned[n]); Require(!edit[i],"unique edit"); edit[i]=true; }
    Require(rig.joints.size()==(nia ? 32u : 29u) && std::count(edit.begin(),edit.end(),false)==(nia ? 30 : 19),
        "target ownership");
    const size_t arms[2][3]{{Joint(rig,"LeftShoulder"),Joint(rig,"LeftElbow"),Joint(rig,"LeftWrist")},
        {Joint(rig,"RightShoulder"),Joint(rig,"RightElbow"),Joint(rig,"RightWrist")}};
    const size_t palm=nia ? 0 : Joint(rig,"RightHandSocket");
    const size_t chest=nia ? 0 : Joint(rig,"Chest"), hips=nia ? 0 : Joint(rig,"Hips");
    float worstAnchor=0.f,worstLimb=0.f,largestAccent=0.f;
    float cutLimb=0.f,cutMotion=0.f,cutStep=0.f;
    unsigned cutCount=0;
    DirectX::XMVECTOR previousCut{};
    for (unsigned n=0;n<=2160;++n) {
        const float phase=static_cast<float>(n)/2160.f;
        CgltfRuntimeAnimationPaletteResult poses[2];
        for(int i=0;i<2;++i) {
            const auto& c=clips[static_cast<size_t>(i)];
            const float t=(std::min)(c.startTime+(c.endTime-c.startTime)*phase,std::nextafter(c.endTime,c.startTime));
            Require(BuildCgltfRuntimeAnimationPalette(mesh.runtimeSkeletons,clips,0,i,t,256,poses[i]) &&
                poses[i].success && poses[i].finite,"native GLB sample",phase);
        }
        const auto& a=poses[0].jointModelMatrices;
        const auto& b=poses[1].jointModelMatrices;
        Require(a.size()==edit.size() && b.size()==edit.size(),"native sampler joint count",phase);
        if (!nia) {
            using namespace isekai::adventurer::weapon_arms;
            const auto& [s,e,w]=arms[1];
            Arm arm{a[s],a[e],a[w],a[palm]};
            const auto outward=Position(a[s])-Position(a[arms[0][0]])-(Position(a[chest])-Position(a[hips]))*.20f;
            const float weight=PairCutElbowWeight(phase);
            const bool changed=SwingElbowToward(arm,outward,weight);
            Require((phase>.08f && phase<.53f) || !changed,"cut leaves stance and recovery unmodified",phase);
            Require(Difference(a[w],arm.wrist)==0.f && Difference(a[palm],arm.palm)==0.f &&
                Distance(a[s],arm.shoulder)==0.f,"wrist, hand frame and shoulder position stay fixed",phase);
            cutLimb=(std::max)({cutLimb,std::abs(Distance(a[s],a[e])-Distance(arm.shoulder,arm.elbow)),
                std::abs(Distance(a[e],a[w])-Distance(arm.elbow,arm.wrist))});
            const auto delta=Position(arm.elbow)-Position(a[e]);
            cutMotion=(std::max)(cutMotion,Length(delta));
            if (n) cutStep=(std::max)(cutStep,Length(delta-previousCut));
            previousCut=delta;
            if (changed) {
                ++cutCount;
                const auto axis=DirectX::XMVector3Normalize(Position(a[w])-Position(a[s]));
                Require(Dot(delta,Project(outward,axis))>=-1.e-7f,"cut improves outward elbow plane",phase);
            }
        }
        const bool active=nia ? (phase>.24f && phase<.78f) : (phase>.53f && phase<.84f);
        for(size_t j=0;j<a.size();++j) {
            const float delta=Difference(a[j],b[j]);
            if (!edit[j]) {
                Require(delta<=5e-5f,"anchor source match",phase);
                worstAnchor=(std::max)(worstAnchor,delta);
            }
            if (!active) Require(delta<=1.2e-5f,"constant outside recovery (including actual contact)",phase);
        }
        if (!active) continue;
        for (size_t side=nia ? 1u : 0u; side<std::size(arms); ++side) {
            const auto& [s,e,w]=arms[side];
            const float upper=std::abs(Distance(a[s],a[e])-Distance(b[s],b[e]));
            const float lower=std::abs(Distance(a[e],a[w])-Distance(b[e],a[w])); // preserve native wrist
            worstLimb=(std::max)({worstLimb,upper,lower});
            Require(upper<=2e-5f && lower<=2e-5f,"model-space solution maintains visible arm length",phase);
            const auto i=nia ? e : s;
            largestAccent=(std::max)(largestAccent,Distance(a[i],b[i]));
        }
    }
    Require(largestAccent>.025f && largestAccent<.055f,"authored shoulder or elbow actually moves");
    if (!nia) {
        Require(cutCount>100 && cutLimb<2e-6f && cutMotion>.01f && cutMotion<.12f && cutStep<.005f,
            "cut preserves anchors, segment lengths and continuity while changing the actual silhouette");
        std::printf("Wayfarer cut: %u changed native asset poses; largest elbow delta %.9g m, segment error %.9g m, correction step %.9g m\n",
            cutCount,cutMotion,cutLimb,cutStep);
    }
    std::printf("%s: 2161 real disk-asset poses via game Cgltf sampler; raw anchor max %.9g, arm length %.9g m, accent %.9g m\n",
        nia ? "Nia" : "Wayfarer",worstAnchor,worstLimb,largestAccent);
}
