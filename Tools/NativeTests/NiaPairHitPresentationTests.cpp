// Offline matrix/curve checks. No runtime scene, physical contact or GPU.
#include "../../NiaPairHitPresentation.h"
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace DirectX;
using namespace isekai::companion::hit_presentation;

static void Need(bool ok, const char* condition) {
    if (ok) return;
    std::fprintf(stderr,"%s\n",condition);
    std::exit(1);
}
static XMFLOAT4X4 Frame(FXMMATRIX matrix) {
    XMFLOAT4X4 out{};
    XMStoreFloat4x4(&out,matrix);
    return out;
}
static float Gap(FXMVECTOR a, FXMVECTOR b) {return XMVectorGetX(XMVector3Length(a-b));}
static float MatrixError(FXMMATRIX a,CXMMATRIX b) {
    const auto x=Frame(a), y=Frame(b);
    float error=0.f;
    for (size_t row=0;row<4;++row) for (size_t col=0;col<4;++col)
        error=(std::max)(error,std::abs(x.m[row][col]-y.m[row][col]));
    return error;
}

int main() {
    constexpr float duration=.24f;
    const std::array baseline{Frame(XMMatrixTranslation(.24f,1.36f,0.f)),
        Frame(XMMatrixRotationRollPitchYaw(0.f,.24f,.36f)*XMMatrixTranslation(.03f,1.19f,.16f)),
        Frame(XMMatrixRotationRollPitchYaw(.2f,.52f,.24f)*XMMatrixTranslation(-.18f,1.29f,.37f)),
        Frame(XMMatrixRotationRollPitchYaw(.2f,.24f,1.52f)*XMMatrixTranslation(-.16f,1.29f,.45f))};
    const auto left=XMVectorSet(-.24f,1.36f,0.f,1.f);
    const auto up=XMVectorSet(0.f,.54f,.01f,0.f);
    const auto origin=[](const XMFLOAT4X4& f) {return XMLoadFloat4x4(&f).r[3];};
    const auto inHand=[](const std::array<XMFLOAT4X4,4>& a) {
        return XMLoadFloat4x4(&a[3])*XMMatrixInverse(nullptr,XMLoadFloat4x4(&a[2]));
    };
    float worst=0.f, handFall=0.f, largestRoll=0.f;
    unsigned changed=0, rolled=0;
    const XMFLOAT3 bladeBase{0.f,.07f,0.f},bladeTip{0.f,1.38f,0.f};
    constexpr std::array styles{RecoilStyle::Blade,RecoilStyle::CompanionArrow,
        RecoilStyle::ProjectileLead,RecoilStyle::ProjectileConvergence};
    for (auto style : styles) for(unsigned i=0;i<=20;++i) {
        const float time=duration*static_cast<float>(i)/20.f;
        const float weight=TuckWeight(time,duration,style);
        auto result=baseline;
        const bool edit=TuckArm(result,left,up,weight,style);
        Need(edit==(i<19),"5% sampling: reaction starts on contact and releases at the end");
        Need(weight==TuckWeight(time,duration,style),"holding action time holds display weight");
        if (!edit) continue;
        ++changed;
        Need(Gap(origin(result[0]),origin(baseline[0]))==0.f,"pivot remains exact");
        for(size_t j=1;j<3;++j) {
            const float span=Gap(origin(result[j]),origin(result[j-1]));
            const float old=Gap(origin(baseline[j]),origin(baseline[j-1]));
            worst=(std::max)(worst,std::abs(span-old));
        }
        worst=(std::max)(worst,MatrixError(inHand(result),inHand(baseline)));
        handFall=(std::max)(handFall,baseline[2]._42-result[2]._42);
        Need(result[2]._42<=baseline[2]._42+1.e-6f,"test fixture lowers the hand rather than lifting it");
        const auto tucked = result;
        const float roll = RollBladeToFlank(result,left,up,bladeBase,bladeTip,weight);
        if (roll!=0.f) {
            ++rolled;
            largestRoll=(std::max)(largestRoll,std::abs(XMConvertToDegrees(roll)));
            for (size_t j=0;j<3;++j) Need(Gap(origin(result[j]),origin(tucked[j]))==0.f,"forearm rotation does not move any joint");
            worst=(std::max)(worst,MatrixError(inHand(result),inHand(tucked)));
            const auto axis=XMVector3Normalize(origin(tucked[2])-origin(tucked[1]));
            const auto lengthAxis=XMLoadFloat3(&bladeTip)-XMLoadFloat3(&bladeBase);
            const auto bladeBefore=XMVector3TransformNormal(lengthAxis,XMLoadFloat4x4(&tucked[3]));
            const auto bladeAfter=XMVector3TransformNormal(lengthAxis,XMLoadFloat4x4(&result[3]));
            Need(std::abs(XMVectorGetX(XMVector3Dot(bladeBefore-bladeAfter,axis)))<1.e-6f,
                "blade angle changes only through real forearm twist");
            const auto side=XMVector3Normalize(origin(result[0])-left);
            const auto correctedUp=XMVector3Normalize(up-side*XMVectorGetX(XMVector3Dot(up,side)));
            const auto desired=.24f*side-.70f*correctedUp-.67f*XMVector3Cross(side,correctedUp);
            Need(XMVectorGetX(XMVector3Dot(bladeAfter-bladeBefore,desired))>=-1.e-6f,
                "the bounded twist moves the actual blade toward its flank target");
        }
    }
    auto degenerate=baseline;
    degenerate[2]=degenerate[0];
    for (auto style : styles) {
        Need(!TuckArm(degenerate,left,up,1.f,style),"degenerate limb is unchanged");
        Need(TuckWeight(-.01f,duration,style)==0.f && TuckWeight(0.f,0.f,style)==0.f &&
            TuckWeight(std::numeric_limits<float>::quiet_NaN(),duration,style)==0.f,"no pre-contact or non-finite state");
    }
    auto noForearm=baseline;
    noForearm[2]=noForearm[1];
    Need(RollBladeToFlank(noForearm,left,up,bladeBase,bladeTip,1.f)==0.f &&
        RollBladeToFlank(noForearm,left,up,bladeBase,bladeTip,0.f)==0.f,"invalid or finished forearm cannot turn the blade");
    auto aligned=baseline;
    aligned[1]=Frame(XMMatrixTranslation(.30f,1.19f,.16f));
    aligned[2]=Frame(XMMatrixTranslation(.57f,1.19f,.16f));
    aligned[3]=Frame(XMMatrixSet(0,0,1,0, 1,0,0,0, 0,1,0,0, .60f,1.19f,.16f,1));
    const auto alignedBefore=aligned;
    Need(RollBladeToFlank(aligned,left,up,bladeBase,bladeTip,1.f)==0.f,
        "real blade local Y exactly aligned with forearm cannot be redirected by roll");
    Need(XMConvertToDegrees(DeflectBladeToFlank(aligned,left,up,bladeBase,bladeTip,1.f))>20.f &&
        Gap(origin(aligned[2]),origin(alignedBefore[2]))==0.f &&
        MatrixError(inHand(aligned),inHand(alignedBefore))<2.e-6f,
        "bounded wrist deviation restores flank meaning with a fixed connection");
    auto lead=baseline, finish=baseline;
    Need(TuckArm(lead,left,up,TuckWeight(0.f,duration,RecoilStyle::ProjectileLead),RecoilStyle::ProjectileLead) &&
        TuckArm(finish,left,up,TuckWeight(0.f,duration,RecoilStyle::ProjectileConvergence),RecoilStyle::ProjectileConvergence) &&
        finish[2]._42<lead[2]._42 && finish[2]._41>lead[2]._41,"two projectile beats should not reuse a single pose");
    Need(worst<2.e-6f && handFall>.12f && rolled>0 && largestRoll>5.f && largestRoll<31.01f,
        "limb and grip retained with a visible, bounded forearm roll");
    std::printf("Pair hit presentation: 84 samples at 5%%, %u shoulder edits, %u forearm corrections, max error %.9g, hand falls %.9g m, roll at most %.3f deg\n",
        changed,rolled,worst,handFall,largestRoll);
}
