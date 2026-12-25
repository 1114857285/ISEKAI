// Parse the exact game assets; no graphics scene, gameplay or particle simulation.
#include "../../VfxGraphAsset.h"
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>

static void Check(bool condition,const char* message) {
    if (condition) return;
    std::fprintf(stderr,"%s\n",message);
    std::exit(1);
}

int main() {
    struct Asset { const char* path; unsigned count; VfxParticleShape primary; int burst; float duration; float peakSize; };
    constexpr Asset expected[] {
        {"Res/Effects/nia_pair_lead_sword.dxvfx",2,VfxParticleShape::SoftDisc,8,.16f,.045f},
        {"Res/Effects/nia_pair_lead_bow.dxvfx",2,VfxParticleShape::SoftDisc,5,.14f,.036f},
        {"Res/Effects/nia_pair_lead_staff.dxvfx",2,VfxParticleShape::Ring,6,.18f,.18f},
        {"Res/Effects/nia_pair_contact_resolve.dxvfx",4,VfxParticleShape::Ring,10,.25f,.3705f},
        {"Res/Effects/nia_assist_arrow_confirm.dxvfx",2,VfxParticleShape::SoftDisc,5,.16f,.048f}
    };
    std::array<float,std::size(expected)> needleCone{};
    for(size_t i=0;i<std::size(expected);++i) {
        const auto& asset=expected[i];
        VfxSystemDesc graph{};
        VfxImportReport report{};
        Check(LoadVfxSystemFromDxVfx(asset.path,graph,&report) && !report.HasErrors(),asset.path);
        Check(graph.emitters.size()==asset.count && std::abs(graph.duration-asset.duration)<1.e-5f,"graph duration and count");
        Check(graph.emitters.front().shape==asset.primary && graph.emitters.back().shape==VfxParticleShape::Spark,
            "check the renderer, not a token or source-only value");
        const auto& core=graph.emitters.front();
        Check(std::abs(core.sizeOverLife.keys.at(1).value-asset.peakSize)<1.e-5f,"actual core size curve");
        if (i==3) {
            const auto& teal=graph.emitters.at(1);
            Check(core.material.blendMode==VfxBlendMode::Alpha && core.material.bloomScale==0.f &&
                teal.material.blendMode==VfxBlendMode::Additive && teal.shape==VfxParticleShape::Ring &&
                core.material.softness>teal.material.softness && core.facingMode==teal.facingMode,
                "daylight contrast needs transparent dark backing and an open bright ring, not additional bloom");
            Check(core.lifetimeMin==core.lifetimeMax && core.lifetimeMin==teal.lifetimeMin &&
                teal.lifetimeMin==teal.lifetimeMax && core.sizeOverLife.keys.size()==teal.sizeOverLife.keys.size(),
                "layers share one phase");
            for (size_t k=0;k<core.sizeOverLife.keys.size();++k) {
                Check(core.sizeOverLife.keys[k].time==teal.sizeOverLife.keys[k].time &&
                    std::abs(core.sizeOverLife.keys[k].value-1.235f*teal.sizeOverLife.keys[k].value)<1.e-5f,
                    "the alpha pass draws second; keep its density outside the luminous rim");
            }
        }
        if (i==4) {
            Check(core.material.bloomScale<.5f && graph.emitters.back().material.bloomScale<.5f &&
                graph.emitters.back().velocityConeDeg<30.f,"small follow-up stays below the joint punctuation");
        }
        int total=0;
        for (const auto& e : graph.emitters) {
            total+=e.burstCount;
            Check(e.spawnRate==0.f && e.lifetimeMax<=graph.duration+1.e-5f && e.material.bloomScale<=.85f,
                "bounded bursts only, no particle lives beyond the authored cue, no broad bloom");
            Check(!e.colorOverLife.Empty() && e.colorOverLife.Evaluate(1.f).w==0.f,"clean terminal alpha");
            if (!e.material.texturePath.empty()) Check(std::filesystem::is_regular_file(e.material.texturePath),"referenced texture exists");
        }
        Check(total==asset.burst,"burst count matches budget");
        needleCone[i]=graph.emitters.back().velocityConeDeg;
        std::printf("%s: %zu emitters, %d particles, %.3f s, peak key %.3f m, needle cone %.0f deg\n",
            graph.name.c_str(),graph.emitters.size(),total,graph.duration,core.sizeOverLife.keys.at(1).value,needleCone[i]);
    }
    Check(needleCone[1]<.5f*needleCone[0] && needleCone[1]<.5f*needleCone[2],"bow reads as a path, not a broad blast");
}
