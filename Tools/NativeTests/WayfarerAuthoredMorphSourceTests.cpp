// Static evaluation of the actual candidate GLB. No GPU or game session.
#include "../../GltfAuthoredMorphSampling.h"
#include <cstdio>
#include <cstdlib>
#include <string_view>

static void Require(bool ok, const char* what) {
    if (!ok) { std::fprintf(stderr,"%s\n",what); std::exit(1); }
}

int wmain(int argc, wchar_t** argv) {
    Require(argc == 2,"Supply the exact candidate Wayfarer GLB");
    CgltfModelData ordinary;
    Require(ordinary.LoadGLB(argv[1]),"Default loader did not retain the base asset");
    Require(std::none_of(ordinary.meshes.begin(),ordinary.meshes.end(),[](const auto& mesh){return !mesh.morphTargets.empty();}),
        "Test requires the global morph load option off");
    CgltfModelData data;
    Require(data.LoadGLB(argv[1],false,true),"Candidate GLB load failed");
    Require(ordinary.meshes.size()==data.meshes.size() && ordinary.skins.size()==data.skins.size(),
        "Opt-in unexpectedly changes base mesh or skin topology");
    const auto nodeIt = std::find_if(data.nodes.begin(),data.nodes.end(),[](const auto& n){return n.name=="Player.PackedBody";});
    Require(nodeIt != data.nodes.end(),"Target mesh node not found");
    const auto node = static_cast<size_t>(nodeIt-data.nodes.begin());
    GltfAuthoredMorphWeights defaults(data.nodes.size());
    for (const auto& mesh : data.meshes) {
        if (mesh.morphTargets.empty()) continue;
        Require(mesh.defaultMorphWeights.size()==4,"Candidate body must export four matched targets");
        if (defaults[node].empty()) defaults[node]=mesh.defaultMorphWeights;
        Require(defaults[node]==mesh.defaultMorphWeights,"Primitives disagree on mesh defaults");
    }
    Require(defaults[node]==std::vector<float>(4,0.f),"Wrong neutral shape weights");
    float peakDisplacement = 0.f;
    size_t samples = 0, primsWithDeltas = 0;
    for (const auto& mesh : data.meshes) {
        const bool has = std::any_of(mesh.morphTargets.begin(),mesh.morphTargets.end(),[](const auto& target){
            return std::any_of(target.positionDeltas.begin(),target.positionDeltas.end(),[](const auto& d){
                return d.x!=0.f||d.y!=0.f||d.z!=0.f;
            });
        });
        primsWithDeltas += has ? 1u : 0u;
    }
    for(const auto* name : {"SwordShieldLight","SwordShieldLight2"}) {
        float peakWeight[4]{};
        float clipDelta = 0.f, clipDeltaTime = 0.f;
        const auto clip = std::find_if(data.runtimeAnimationClips.begin(),data.runtimeAnimationClips.end(),
            [&](const auto& c){return c.name==name;});
        Require(clip!=data.runtimeAnimationClips.end() && clip->sourceAnimationIndex >= 0 &&
            static_cast<size_t>(clip->sourceAnimationIndex)<data.animations.size(),"Actual source clip not found");
        const auto& anim=data.animations[clip->sourceAnimationIndex];
        const auto key=std::find_if(anim.channels.begin(),anim.channels.end(),[&](const auto& c){
            return static_cast<size_t>(c.targetNodeIndex)==node && c.targetPath=="weights";
        });
        Require(key!=anim.channels.end() && key->interpolation=="linear" && key->inputTimes.size()>=2 &&
            key->outputScalars.size()==4*key->inputTimes.size(),"Wrong corrective source channel");
        for(size_t i=0;i+1<key->inputTimes.size();++i) {
            for(int q=0;q<4;++q) {
                const auto f=static_cast<float>(q)*.25f;
                const auto a=key->inputTimes[i], b=key->inputTimes[i+1];
                Require(b>a,"Non-increasing source keys");
                const auto t=a+(b-a)*f;
                const auto weights=GltfAuthoredMorph::Sample(defaults,data.animations,clip->sourceAnimationIndex,t);
                for(size_t target=0;target<4;++target) {
                    const auto before=key->outputScalars[4*i+target], after=key->outputScalars[4*(i+1)+target];
                    Require(std::fabs(weights[node][target] - (before*(1.f-f)+after*f))<1e-5f,"Wrong timeline or target weight");
                    peakWeight[target]=(std::max)(peakWeight[target],weights[node][target]);
                }
                for(const auto& mesh:data.meshes) {
                    if(mesh.morphTargets.empty()) continue;
                    for(size_t v=0;v<mesh.positions.size();++v) {
                        DirectX::XMFLOAT3 sum{};
                        for(size_t r=0;r<weights[node].size();++r) {
                            const auto& ds=mesh.morphTargets[r].positionDeltas;
                            if (ds.empty()) continue;
                            sum.x+=ds[v].x*weights[node][r]; sum.y+=ds[v].y*weights[node][r]; sum.z+=ds[v].z*weights[node][r];
                        }
                        const auto displacement=std::hypot(sum.x,sum.y,sum.z);
                        if (displacement>clipDelta) { clipDelta=displacement; clipDeltaTime=t; }
                    }
                }
                auto exit=weights;
                Require(GltfAuthoredMorph::Blend(exit,defaults,.5f),"Corrective exit blend rejected");
                for(size_t r=0;r<4;++r) Require(exit[node][r]==.5f*weights[node][r],"Wrong exit envelope");
                Require(GltfAuthoredMorph::Blend(exit,defaults,1.f) && exit==defaults,"Corrective persisted into the neutral state");
                Require(!GltfAuthoredMorph::Blend(exit,{{1.f}},.5f) && exit==defaults,"Mismatched asset weights must not mutate the sample");
                Require(GltfAuthoredMorph::Sample(defaults,data.animations,-1,t)==defaults,"A missing source must not reuse the first clip");
                ++samples;
            }
        }
        const bool first = std::string_view(name)=="SwordShieldLight";
        // Independently checked GLB accessors: the left skirt target exists
        // in the set but is not animated by either of these two source clips.
        const float expected[4]{first ? 1.f : 0.f,first ? 1.f : 0.f,first ? 0.f : 1.f,0.f};
        for(size_t r=0;r<4;++r) Require(peakWeight[r]==expected[r],"Unexpected target activated for this candidate clip");
        peakDisplacement=(std::max)(peakDisplacement,clipDelta);
        std::printf("%s target peaks=(%.6f %.6f %.6f %.6f) maxVertexDelta=%.4f mm sourceTime=%.6f\n",
            name,peakWeight[0],peakWeight[1],peakWeight[2],peakWeight[3],clipDelta*1000.f,clipDeltaTime);
    }
    Require(peakDisplacement>0.f,"No actual source vertex displacement");
    std::printf("Wayfarer corrective source: %zu samples, %zu primitives have deltas; max vertex delta %.4f mm\n",
        samples,primsWithDeltas,peakDisplacement*1000.f);
}
