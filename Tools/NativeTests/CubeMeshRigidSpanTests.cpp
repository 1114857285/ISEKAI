#include "../../CubeMeshRigidSpan.h"
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

using namespace DirectX;
namespace {
void require(bool ok, const char* why) {
    if (!ok) { std::cerr << why << '\n'; std::exit(1); }
}
float len(FXMVECTOR v) { return XMVectorGetX(XMVector3Length(v)); }
void verify(FXMVECTOR a, FXMVECTOR b, FXMMATRIX support, float w = .18f, float d = .28f) {
    XMMATRIX box;
    constexpr float pad = .015f, eps = 2.e-5f;
    require(CubeMesh::TryFitRigidSpan(a,b,support,w,d,pad,box), "failed fit");
    const XMVECTOR axis = XMVector3Normalize(a-b);
    require(len(box.r[3]+box.r[1]*.5f-a-axis*pad) < eps, "proximal face");
    require(len(box.r[3]-box.r[1]*.5f-b+axis*pad) < eps, "distal face");
    require(std::abs(len(box.r[0])-w)<eps && std::abs(len(box.r[2])-d)<eps, "width/depth");
    require(std::abs(XMVectorGetX(XMVector3Dot(box.r[0],box.r[1]))) < eps &&
            std::abs(XMVectorGetX(XMVector3Dot(box.r[1],box.r[2]))) < eps &&
            std::abs(XMVectorGetX(XMVector3Dot(box.r[0],box.r[2]))) < eps, "non-orthogonal");
    require(XMVectorGetX(XMMatrixDeterminant(box))>0, "inside-out geometry");
}
struct ClipData {
    std::vector<XMMATRIX> clav[2], shoulder[2];
};
ClipData readClip(const char* path) {
    std::ifstream file(path); require(file.good(),"missing clip");
    ClipData clip;
    std::vector<XMMATRIX>* output = nullptr;
    std::string line;
    while (std::getline(file,line)) {
        std::istringstream in(line);
        std::string token; in >> token;
        if (token=="node") {
            in >> token;
            output = token=="LeftClavicle" ? &clip.clav[0] : token=="RightClavicle" ? &clip.clav[1] :
                token=="LeftShoulder" ? &clip.shoulder[0] : token=="RightShoulder" ? &clip.shoulder[1] : nullptr;
        } else if(output && token=="key") {
            float t,px,py,pz,qx,qy,qz,qw;
            std::string pos, rot;
            require(static_cast<bool>(in >> t >> pos >> px >> py >> pz >> rot >> qx >> qy >> qz >> qw)
                && pos=="pos" && rot=="rot","malformed sample");
            output->push_back(XMMatrixRotationQuaternion(XMQuaternionNormalize(XMVectorSet(qx,qy,qz,qw))) *
                              XMMatrixTranslation(px,py,pz));
        }
    }
    return clip;
}
// Conservative separation against the old shoulder pad, measured in chest
// space. A positive value proves a real gap on that axis; zero is inconclusive.
float oldPadGap(int sign, FXMMATRIX upper) {
    const XMVECTOR center = XMVector3TransformCoord(XMVectorSet(0,-.175f,0,1),upper);
    const XMVECTOR separation = XMVectorAbs(center-XMVectorSet(sign*.31f,.10f,0,1)) -
        (XMVectorAbs(upper.r[0])*.075f + XMVectorAbs(upper.r[1])*.19f +
         XMVectorAbs(upper.r[2])*.075f + XMVectorSet(.085f,.09f,.14f,0));
    return (std::max)({0.f, XMVectorGetX(separation), XMVectorGetY(separation), XMVectorGetZ(separation)});
}
}
int main(int argc, char** argv) {
    require(argc>1, "supply at least one baked clip");
    const XMMATRIX identity=XMMatrixIdentity();
    const XMVECTOR p=XMVectorSet(1,2,3,1);
    XMMATRIX box;
    require(!CubeMesh::TryFitRigidSpan(p,p,identity,.1f,.1f,0,box), "zero length accepted");
    require(!CubeMesh::TryFitRigidSpan(p,p+identity.r[1],identity,-.1f,.1f,0,box), "negative width accepted");
    require(!CubeMesh::TryFitRigidSpan(p,p+identity.r[1],identity,.1f,.1f,
            std::numeric_limits<float>::quiet_NaN(),box), "NaN padding accepted");
    for(int i=0; i!=256; ++i) {
        const XMMATRIX m=XMMatrixRotationRollPitchYaw(i*.12f,i*.04f,i*.1f)*XMMatrixTranslation(1,2,3);
        verify(m.r[3],m.r[3]+m.r[2]*.35f,m); // collinear forward fallback
        verify(m.r[3],m.r[3]+m.r[1]*.39f+m.r[2]*.06f,m);
        require(CubeMesh::TryFitRigidSpan(m.r[3],m.r[3]-m.r[1]*.36f,m,.15f,.13f,0,box) &&
            len(box.r[0]-m.r[0]*.15f)<.00002f && len(box.r[2]-m.r[2]*.13f)<.00002f,"lost parent roll");
    }
    size_t pairs=0, separated=0;
    float maxGap=0;
    for(int idx=1;idx<argc;++idx) {
        const ClipData clip=readClip(argv[idx]);
        for(int side=0;side<2;++side) {
            const auto& clav=clip.clav[side];
            const auto& shoulder=clip.shoulder[side];
            require(!clav.empty() && clav.size()==shoulder.size(),"shoulder tracks missing or mismatched");
            const int sign=side==0 ? -1 : 1;
            for(size_t frame=0;frame<clav.size();++frame) {
                const XMMATRIX upper=shoulder[frame]*clav[frame];
                const float gap=oldPadGap(sign,upper);
                ++pairs; if(gap>.0001f) ++separated;
                maxGap=(std::max)(maxGap,gap);
                verify(XMVectorSet(sign*.245f,.1f,0,1),upper.r[3],clav[frame]);
            }
        }
    }
    std::cout<<"CubeMesh rigid spans passed; baked shoulder samples="<<pairs
             <<", old definitely-separated="<<separated<<", old max axial gap(m)="<<maxGap<<"\n";
}
