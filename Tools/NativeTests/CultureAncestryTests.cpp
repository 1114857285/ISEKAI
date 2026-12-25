#include "../../CultureAncestryMesh.h"
#include "../../CubeMeshEquipmentJoin.h"
#include "../../BattlefieldVoxelLocalTransform.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>

using namespace DirectX;
using namespace isekai::culture::ancestry;
namespace {
unsigned checks=0;
void Check(bool ok,const char* why,Kind kind) {
    ++checks;
    if (!ok) {std::fprintf(stderr,"FAIL mesh %u: %s\n",static_cast<unsigned>(kind),why); std::exit(1);}
}
using Point=std::array<long,3>;
using Edges=std::map<std::pair<Point,Point>,std::pair<unsigned,int>>;
Point Grid(const XMFLOAT3& p) {
    return {std::lround(p.x*1e5f),std::lround(p.y*1e5f),std::lround(p.z*1e5f)};
}
void RequireClosed(const Edges& edges,Kind kind) {
    for (const auto& edge:edges)
        Check(edge.second.first==2 && edge.second.second==0,"overlapping, same oriented or exposed edge",kind);
}
float Sample(Kind kind,XMFLOAT3 target,XMFLOAT3 anchor,Edges& edges,bool head) {
    const auto frame=Frame(kind,anchor,target);
    const auto mesh=PrimitiveMeshFactory::Build({kind});
    Check(mesh.indices.size()==3*Data(kind).count,"real renderer factory selects generated authored mesh",kind);
    const auto scale=XMLoadFloat3(&frame.size);
    const auto origin=XMLoadFloat3(&frame.center);
    const auto appearance=[&](const auto& v) {return XMLoadFloat3(&v.position)*scale+origin;};
    float volume=0.f;
    bool embedded=false, extends=false;
    const auto pelvis=isekai::character::kCubeRigPelvisBoxSize;
    const auto center=isekai::character::kCubeRigPelvisBoxCenter;
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        XMFLOAT3 x[3]{};
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto pa=appearance(a);
        for(std::size_t j=0;j<3;++j) {
            const auto& v=mesh.vertices[mesh.indices[i+j]];
            const auto p=appearance(v);
            XMStoreFloat3(&x[j],p);
            const auto& k=x[j];
            const auto u=XMVectorSetW(XMLoadFloat4(&a.tangent),0.f);
            const auto n=XMLoadFloat3(&a.normal);
            const auto bitan=XMVector3Cross(n,u)*a.tangent.w;
            const auto uv=(u*(v.texcoord.x-a.texcoord.x)+bitan*(v.texcoord.y-a.texcoord.y))*scale;
            Check(XMVectorGetX(XMVector3Length(p-pa-uv))<3e-5f,"UV basis follows actual head/hip dimensions",kind);
            if(head) {
                embedded|=std::fabs(k.x)<target.x*.5f && std::fabs(k.z)<target.z*.5f && k.y<target.y*.5f;
                extends|=std::fabs(k.x)>target.x*.5f+.015f || k.y>target.y*.5f+.075f;
                Check(k.z<target.z*.5f-.012f,"no ancestry fixture protrudes over planar face",kind);
            } else {
                embedded|=std::fabs(k.x-center.x)<pelvis.x*.5f && std::fabs(k.y-center.y)<pelvis.y*.5f &&
                    std::fabs(k.z-center.z)<pelvis.z*.5f;
                extends|=k.z<center.z-pelvis.z*.5f-.08f;
            }
        }
        const auto pb=XMLoadFloat3(&x[1]),pc=XMLoadFloat3(&x[2]);
        const auto cross=XMVector3Cross(pb-pa,pc-pa);
        Check(XMVectorGetX(XMVector3LengthSq(cross))>1e-12f,"nondegenerate facets in live binding dimensions",kind);
        Check(XMVectorGetX(XMVector3Dot(cross,XMLoadFloat3(&a.normal)))>0.f,"outward winding",kind);
        volume+=XMVectorGetX(XMVector3Dot(pa,XMVector3Cross(pb,pc)))/6.f;
        for (std::size_t j=0;j<3;++j) {
            const auto s=Grid(x[j]),t=Grid(x[(j+1)%3]);
            auto& edge=edges[{(std::min)(s,t),(std::max)(s,t)}];
            ++edge.first;
            edge.second+=s<t?1:-1;
        }
    }
    Check(extends,"gives a visible ancestry silhouette beyond the base volume",kind);
    if(kind!=Kind::CultureFoxTip) Check(embedded,"embeds in the original head or pelvis",kind);
    return volume;
}

void VerifyProxyTails() {
    for (const unsigned shape:{0u,1u,2u,3u}) for (const auto tail:{Canine(0).tail,Canine(1u<<11).tail,Fox.tail}) {
        const bool fox=tail==Fox.tail;
        const bool hips=shape>=2;
        const XMFLOAT3 dim=hips ? XMFLOAT3{.42f,.22f,.32f} : shape==1 ? XMFLOAT3{.62f,.92f,.42f} :
            fox ? XMFLOAT3{.50f,.90f,.314f} : XMFLOAT3{.554f,.90f,.35f};
        const auto& bind=fox ? CubeMesh::Attachment::FoxTail() : CubeMesh::Attachment::CanineTail();
        const auto mount=hips ? RearTailMount(dim.z,bind.mount.x,bind.mount.y-isekai::character::kCubeRigPelvisBoxCenter.y) :
            DistantTailMount(dim.z,bind.mount.x);
        const auto body=PrimitiveMeshFactory::Build({shape==3 ? Kind::Cube : hips ? Kind::CulturePelvis : Kind::CultureTunic,dim});
        const auto part=PrimitiveMeshFactory::Build({tail});
        const auto f=Frame(tail,mount,{1,1,1});
        const auto at=[&](const PrimitiveMeshVertex& v) {
            return XMLoadFloat3(&v.position)*XMLoadFloat3(&f.size)+XMLoadFloat3(&f.center);
        };
        bool anchored=false,protrudes=false;
        for (const auto& v:part.vertices) {
            const auto q=at(v);
            bool inside=true;
            for (std::size_t j=0;j<body.indices.size();j+=3) {
                const auto& sideVertex=body.vertices[body.indices[j]];
                if (XMVectorGetX(XMVector3Dot(q-XMLoadFloat3(&sideVertex.position),XMLoadFloat3(&sideVertex.normal)))>-.003f) {
                    inside=false; break;
                }
            }
            anchored|=inside;
            protrudes|=XMVectorGetZ(q)<-.5f*dim.z-.12f;
        }
        Check(anchored && protrudes,"tail is embedded in the actual tunic or pelvis and extends to the rear",tail);
        // Both parts stay on one rigid parent. Translation, yaw and top
        // rocking of the figure cannot affect their sliced common edge.
        if (fox) {
            const auto tip=PrimitiveMeshFactory::Build({Kind::CultureFoxTip});
            const auto tf=Frame(Kind::CultureFoxTip,mount,{1,1,1});
            const auto parent=XMMatrixScaling(1.12f,1.12f,1.12f)*XMMatrixRotationRollPitchYaw(.10f,.8f,-.025f)*
                XMMatrixTranslation(3,1,-4);
            Edges edges;
            for (auto k:{tail,Kind::CultureFoxTip}) {
                const auto& mesh=k==tail ? part : tip;
                const auto& frame=k==tail ? f : tf;
                for (std::size_t j=0;j<mesh.indices.size();j+=3) for (std::size_t c=0;c<3;++c) {
                    const auto point=[&](std::size_t n) {
                        const auto& v=mesh.vertices[mesh.indices[j+n]];
                        XMFLOAT3 p{};
                        XMStoreFloat3(&p,XMVector3TransformCoord(XMLoadFloat3(&v.position)*XMLoadFloat3(&frame.size)+
                            XMLoadFloat3(&frame.center),parent));
                        return Grid(p);
                    };
                    const auto a=point(c),b=point((c+1)%3);
                    auto& e=edges[{(std::min)(a,b),(std::max)(a,b)}];
                    ++e.first; e.second+=a<b ? 1 : -1;
                }
            }
            RequireClosed(edges,tail);
        }
    }
}

void VerifyHeadPoseContinuity() {
    Check(!Head(HeadForm::None,0xffffffffu),"non-ancestry head emits no pair",Kind::Cube);
    for (uint32_t coat=0;coat<4;++coat) for (bool prick:{false,true}) {
        const uint32_t seed=(coat<<18)|((3u-coat)<<28)|(prick ? 1u<<11 : 0u);
        const auto h=Head(HeadForm::Canine,seed);
        const auto dog=Canine(seed);
        Check(h && h.left==dog.left && h.right==dog.right && h.tint==HeadTint::Coat && h.roughness==.79f,
            "both body rigs use the same ears, not a variant inferred from their colour",h.left);
    }
    const auto fox=Head(HeadForm::Fox,0),horn=Head(HeadForm::Horned,0);
    Check(fox && fox.left==Fox.left && fox.right==Fox.right && fox.tint==HeadTint::Skin,"fox tint and source pair",fox.left);
    Check(horn && horn.left==Kind::CultureDemonLeft && horn.right==Kind::CultureDemonRight &&
        horn.tint==HeadTint::Horn && horn.roughness==.54f,"horn tint and source pair",horn.left);
    const std::array pairs{Head(HeadForm::Canine,0),Head(HeadForm::Canine,1u<<11),fox,horn};
    for (const auto& pair:pairs) for (const auto kind:{pair.left,pair.right}) {
        const auto f=Frame(kind,{},kFallenHeadDimensions);
        const auto mesh=PrimitiveMeshFactory::Build({kind});
        for (const float roleScale:{.78f,1.f,1.26f}) for (const float side:{-1.f,1.f}) {
            const auto center=FallenHeadCenter(side);
            const auto actor=XMMatrixRotationY(.8f*side)*XMMatrixTranslation(3.f,kFallenGroundLift*roleScale,-7.f);
            const auto parent=BattlefieldVoxelLocalTransform::Compose({1.f,1.f,1.f},kFallenHeadAngles,
                {center.x*roleScale,center.y*roleScale,center.z*roleScale})*actor;
            const auto world=BattlefieldVoxelLocalTransform::Compose(
                {f.size.x*roleScale,f.size.y*roleScale,f.size.z*roleScale},{},
                {f.center.x*roleScale,f.center.y*roleScale,f.center.z*roleScale})*parent;
            const auto inverse=XMMatrixInverse(nullptr,parent);
            for (const auto& v:mesh.vertices) {
                const auto pt=XMVector3TransformCoord(XMLoadFloat3(&v.position),world);
                const auto local=XMVector3TransformCoord(pt,inverse);
                const auto expect=(XMLoadFloat3(&v.position)*XMLoadFloat3(&f.size)+XMLoadFloat3(&f.center))*roleScale;
                Check(XMVectorGetX(XMVector3Length(local-expect))<3e-6f,"head attachment transforms with the rolled parent once",kind);
                Check(XMVectorGetY(pt)>0.f,"compact fallen head attachment stays above its nominal support plane",kind);
            }
        }
    }
}

void VerifyHumanHair() {
    const XMFLOAT3 head{.36f,.36f,.36f}; // ordinary human SkullDimensions
    for (std::uint32_t seed=0;seed<128;seed+=3) {
        const auto nearHair=HumanHair(seed,false),farHair=HumanHair(seed,true);
        Check(IsHair(nearHair) && IsHair(farHair) &&
            (nearHair==Kind::CultureHairBob)==(farHair==Kind::CultureHairBobFar),"same person keeps the selected style across LOD",nearHair);
    }
    const auto nape=[&](Kind k) {
        const auto f=Frame(k,{},head);
        return f.center.y-f.size.y*.5f;
    };
    Check(nape(Kind::CultureHairBobFar)+.05f<nape(Kind::CultureHairCropFar),"reduced meshes retain distinct nape lengths",Kind::CultureHairBobFar);
    for (const auto kind:{Kind::CultureHairBob,Kind::CultureHairCrop,Kind::CultureHairBobFar,Kind::CultureHairCropFar}) {
        const bool distant=kind>=Kind::CultureHairBobFar;
        const auto f=Frame(kind,{},head);
        Check(Data(kind).count<=(distant ? 24u : 72u),"publication budget for authored hair",kind);
        Check(f.size.x<=head.x+.02f && f.size.z<=head.z+.02f && f.center.y+f.size.y*.5f<head.y*.5f+.09f,
            "three-axis envelope on the standing actor",kind);
        Edges edges;
        const float volume=Sample(kind,head,{},edges,true);
        Check(volume>1e-5f,"connected positive hair volume",kind);
        RequireClosed(edges,kind);
        const auto mesh=PrimitiveMeshFactory::Build({kind});
        std::map<std::pair<Point,Point>,XMFLOAT2> sharedChart;
        for (const auto& v:mesh.vertices) {
            const auto [it,added]=sharedChart.try_emplace({Grid(v.position),Grid(v.normal)},v.texcoord);
            Check(added || (it->second.x==v.texcoord.x && it->second.y==v.texcoord.y),
                "shared point on one face does not split PBR UV",kind);
            Check(v.texcoord.x>=0.f && v.texcoord.x<=1.f && v.texcoord.y>=0.f && v.texcoord.y<=1.f,
                "authored hair box chart stays in unit tile",kind);
        }
        if (!distant) {
            const auto far=Frame(kind==Kind::CultureHairBob ? Kind::CultureHairBobFar : Kind::CultureHairCropFar,{},head);
            Check(std::fabs(far.center.y+far.size.y*.5f-f.center.y-f.size.y*.5f)<1e-5f,"reduction never changes crown height",kind);
            Check(std::fabs(far.center.z-f.center.z)<1e-5f && std::fabs(far.size.z-f.size.z)<1e-5f,"reduction never moves hair towards the face",kind);
        } else {
            const auto fallen=Frame(kind,{},kFallenHeadDimensions);
            for (float scale:{.78f,1.f,1.26f}) for (float side:{-1.f,1.f}) {
                const auto at=(FallenHeadCenter(side));
                const auto parent=BattlefieldVoxelLocalTransform::Compose({1,1,1},kFallenHeadAngles,
                    {at.x*scale,(at.y+kFallenGroundLift)*scale,at.z*scale});
                for (const auto& v:mesh.vertices) {
                    const auto local=(XMLoadFloat3(&v.position)*XMLoadFloat3(&fallen.size)+XMLoadFloat3(&fallen.center))*scale;
                    Check(XMVectorGetY(XMVector3TransformCoord(local,parent))>0.f,"fallen proxy hair stays at the rolled head and above support",kind);
                }
            }
        }
    }
}
}
int main() {
    const XMFLOAT3 dog{.39f,.36f,.37f},fox{.35f,.37f,.35f},demon{.37f,.38f,.37f},metres{1,1,1};
    for(uint32_t coat=0;coat<4;++coat) {
        const auto drop=Canine(coat<<18),prick=Canine((coat<<18)|(1u<<11));
        Check(drop.left==Kind::CultureDogDropLeft && drop.right==Kind::CultureDogDropRight &&
              drop.tail==Kind::CultureDogDropTail && prick.left==Kind::CultureDogPrickLeft &&
              prick.right==Kind::CultureDogPrickRight && prick.tail==Kind::CultureDogPrickTail,
              "fixed ear/tail variants independent of coat",drop.left);
    }
    for (unsigned i=static_cast<unsigned>(kFirst);i<=static_cast<unsigned>(kLast);++i) {
        const auto k=static_cast<Kind>(i);
        if (k==Kind::CultureFoxTail||k==Kind::CultureFoxTip) continue;
        const bool ears=k<=Kind::CultureDemonRight;
        const XMFLOAT3 target=ears?(k<=Kind::CultureDogPrickRight?dog:k<=Kind::CultureFoxRight?fox:demon):metres;
        Edges edges;
        const float volume=Sample(k,target,ears?XMFLOAT3{}:CubeMesh::Attachment::CanineTail().mount,edges,ears);
        Check(volume>1e-5f,"closed surface with positive signed volume",k);
        RequireClosed(edges,k);
    }
    Edges foxSeam;
    const auto foxAnchor=CubeMesh::Attachment::FoxTail().mount;
    const auto body=Sample(Kind::CultureFoxTail,metres,foxAnchor,foxSeam,false);
    const auto tip=Sample(Kind::CultureFoxTip,metres,foxAnchor,foxSeam,false);
    Check(body+tip>1e-5f,"two tint regions form one closed tail volume",Kind::CultureFoxTail);
    RequireClosed(foxSeam,Kind::CultureFoxTail);
    VerifyProxyTails();
    VerifyHeadPoseContinuity();
    VerifyHumanHair();
    std::printf("Culture ancestry: %u checks, 16 real renderer meshes including four human hair shells (no scene).\n",checks);
}
