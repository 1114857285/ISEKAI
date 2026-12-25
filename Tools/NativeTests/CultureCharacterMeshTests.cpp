#include "../../CultureCharacterMesh.h"
#include "../../CultureDistantEquipment.h"
#include "../../CharacterSiegeQuiver.h"
#include "../../CultureBootArticulation.h"
#include "../../CultureAmbientMotion.h"
#include "../../CultureHandBind.h"
#include "../../CultureStaffReactions.h"
#include "../../CubeMeshDigitSkin.h"
#include "../../CubeMeshEquipmentJoin.h"
#include "../../CubeMeshHumanoidBind.h"
#include "../../CubeMeshSwordGrip.h"
#include "../../CubeRigDirectionalClips.h"
#include "../../CubeRigLibraryPlayback.h"
#include "../../CubeRigWaistConnection.h"

#include <DirectXCollision.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <string_view>
#include <vector>

using namespace DirectX;

namespace {
unsigned checks=0;
void Check(bool valid,const char* label) {
    ++checks;
    if (!valid) { std::fprintf(stderr,"FAIL %s\n",label); std::exit(1); }
}

void VerifySiegeQuiver() {
    using namespace isekai::character::siege_quiver;
    PrimitiveMeshBuildDesc desc{};
    desc.size=kShellDimensions;
    desc.kind=PrimitiveMeshKind::SiegeQuiverShell;
    const auto leather=PrimitiveMeshFactory::Build(desc);
    Check(leather.indices.size()==112u*3u,"quiver profile is one bounded mesh with rim and liner");
    XMFLOAT3 lo{1,1,1},hi{-1,-1,-1};
    for (const auto& v:leather.vertices) {
        lo={(std::min)(lo.x,v.position.x),(std::min)(lo.y,v.position.y),(std::min)(lo.z,v.position.z)};
        hi={(std::max)(hi.x,v.position.x),(std::max)(hi.y,v.position.y),(std::max)(hi.z,v.position.z)};
        const XMFLOAT3 t{v.tangent.x,v.tangent.y,v.tangent.z};
        Check(std::fabs(XMVectorGetX(XMVector3Dot(XMLoadFloat3(&v.normal),XMLoadFloat3(&t))))<.001f &&
            std::fabs(XMVectorGetX(XMVector3Length(XMLoadFloat3(&v.normal)))-1.f)<.001f &&
            v.texcoord.x>=0.f && v.texcoord.x<=1.f && v.texcoord.y>=0.f && v.texcoord.y<=1.f,
            "usable quiver UV and tangent frame");
    }
    Check(std::fabs(hi.x-lo.x-desc.size.x)<.0001f && std::fabs(hi.y-lo.y-desc.size.y)<.0001f &&
        std::fabs(hi.z-lo.z-desc.size.z)<.0001f,"quiver uses the signed three-axis human scale");
    const auto origin=XMVectorSet(.005f,.355f,.005f,0.f), down=XMVectorSet(0.f,-1.f,0.f,0.f);
    float first=1.f;
    for (std::size_t i=0;i<leather.indices.size();i+=3) {
        float distance=0.f;
        const auto point=[&](std::size_t j) { return XMLoadFloat3(&leather.vertices.at(leather.indices.at(i+j)).position); };
        if (TriangleTests::Intersects(origin,down,point(0),point(1),point(2),distance))
            first=(std::min)(first,distance);
    }
    Check(first>.14f && first<.16f,"ray reaches the inset pocket, not a closed lid or hole through the bottom");
    const auto mouth=AlongCase(kShellDimensions.y*.5f);
    const auto grip=GripLocal();
    Check(grip.x>mouth.x && grip.y>mouth.y &&
        std::fabs(std::hypot(grip.x-mouth.x,grip.y-mouth.y)-.054f)<.0001f,
        "hand target is just outside the same physical bag mouth");
    desc.kind=PrimitiveMeshKind::SiegeQuiverFletching;
    desc.size=kFletchDimensions;
    const auto feathers=PrimitiveMeshFactory::Build(desc);
    Check(feathers.indices.size()==24u*3u,"a filled quiver uses only one small feather bundle");
    for (const auto& v:feathers.vertices)
        Check(std::fabs(v.position.x)<=.5f*desc.size.x && std::fabs(v.position.y)<=.5f*desc.size.y &&
            std::fabs(v.position.z)<=.5f*desc.size.z,"bundle stays inside its signed scale");
}

void VerifyDistantEquipment() {
    using namespace isekai::culture;
    using namespace isekai::culture::distant;
    struct Case { uint32_t mask; unsigned count; };
    for (const auto sample:{Case{0u,0},Case{1u,3},Case{3u,5},Case{4u,3},Case{0x20u,3},Case{8u,3},
        Case{0x10u,3},Case{0x40u,4},Case{0x80u,4},Case{0x100u,6},Case{0x400u,3},Case{0x2000u,3},Case{kCombatHandAxe,2}}) {
        const auto hand=PrimitiveMeshFactory::Build({HandContour(false)});
        Check(hand.indices.size()==12u*3u,"far grips reuse the twelve-triangle authored fist");
        std::vector<Part> parts;
        Equipment(sample.mask,[&](const Part& p){parts.push_back(p);});
        Check(parts.size()==sample.count,"all supported far loadouts use the same equipment selection");
        for (std::size_t i=0;i<parts.size();++i) {
            const auto& p=parts[i];
            Check(std::none_of(parts.begin()+i+1,parts.end(),[&](const Part& q){return q.id==p.id;}),"unique far equipment part labels");
            Check(p.size.x>0.f && p.size.y>0.f && p.size.z>0.f,"positive metre extents for each retained piece");
            if(p.mount==Mount::Back) continue;
            const BoundingOrientedBox palm{{},{kPalmDimensions.x*.5f,kPalmDimensions.y*.5f,kPalmDimensions.z*.5f},{0,0,0,1}};
            const auto bound=[](const Part& item) {
                XMFLOAT4 angles;
                XMStoreFloat4(&angles,XMQuaternionRotationRollPitchYaw(item.rotation.x,item.rotation.y,item.rotation.z));
                return BoundingOrientedBox{item.center,{item.size.x*.5f,item.size.y*.5f,item.size.z*.5f},angles};
            };
            // Confirm each group is reachable from its hand through actual
            // cuboid overlap, not merely through a common parent transform.
            std::array<bool,8> reached{};
            for (std::size_t ix=0;ix<parts.size();++ix)
                if(parts[ix].mount==p.mount && palm.Intersects(bound(parts[ix]))) reached[ix]=true;
            for(std::size_t wave=0;wave<parts.size();++wave)
                for(std::size_t a=0;a<parts.size();++a) if(reached[a])
                    for(std::size_t b=0;b<parts.size();++b)
                        if(parts[b].mount==p.mount && bound(parts[a]).Intersects(bound(parts[b]))) reached[b]=true;
            Check(reached[i],"every hand-held piece connects to its grip or forearm board");
        }
    }
    for (const float scale:{.66f,1.f,1.18f}) for (const float phase:{-1.f,0.f,1.f}) {
        const auto root=XMMatrixRotationY(1.2f)*XMMatrixTranslation(180.f,3.f,-98.f);
        const Arm left{{-.32f,1.18f+phase*.08f,.02f},{phase*.48f-.32f,0.f,-.04f},kDistantSleeve.dimensionsMeters.y};
        const Arm right{{.32f,1.18f-phase*.08f,.26f},{-phase*.48f-.72f,0.f,.04f},kDistantSleeve.dimensionsMeters.y};
        const auto l=left.Parent(scale,root),r=right.Parent(scale,root);
        const auto lp=left.Palm(scale,l),rp=right.Palm(scale,r);
        for(const auto mount:{Mount::LeftPalm,Mount::BowPalm,Mount::ShieldPalm,Mount::RightPalm,Mount::Back}) {
            const auto held=Attachment(mount,rp,lp,root);
            const auto expected=mount==Mount::RightPalm ? rp.r[3] : mount==Mount::Back ? root.r[3] : lp.r[3];
            Check(XMVector3NearEqual(held.r[3],expected,XMVectorReplicate(1e-5f)),"attachment never moves in root space away from its animated hand");
            Check(std::fabs(XMVectorGetX(XMMatrixDeterminant(held))-1.f)<1e-5f,"attachment is rigid; size and role scaling stay in the piece");
        }
        Check(XMVector3NearEqual(rp.r[3],XMVector3TransformCoord(XMVectorSet(0,-.5f*right.length*scale,0,1),r),
            XMVectorReplicate(1e-5f)),"right fist sits at the actual sleeve end under movement and yaw");
    }
    unsigned selected=0;
    Equipment(0x18u,[&](const Part& p){if(p.finish==Finish::Primary && p.size.y>1.f) ++selected;});
    Check(selected==1,"a greatsword retains its original precedence over an ordinary staff bit");
}

using Point=std::array<int,3>;
Point Key(const XMFLOAT3& p) {
    return {static_cast<int>(std::round(p.x*1e6f)),static_cast<int>(std::round(p.y*1e6f)),
            static_cast<int>(std::round(p.z*1e6f))};
}

void Verify(PrimitiveMeshKind kind,unsigned triangles) {
    PrimitiveMeshBuildDesc d{};
    d.kind=kind;
    const auto mesh=PrimitiveMeshFactory::Build(d);
    Check(mesh.indices.size()==triangles*3,"factory uses installed authored mesh");
    const auto posing=XMMatrixScaling(.38f,.63f,.21f)*XMMatrixRotationRollPitchYaw(.41f,-.31f,.11f);
    XMFLOAT3 lo{1,1,1},hi{-1,-1,-1};
    for (const auto& v:mesh.vertices) {
        lo={(std::min)(lo.x,v.position.x),(std::min)(lo.y,v.position.y),(std::min)(lo.z,v.position.z)};
        hi={(std::max)(hi.x,v.position.x),(std::max)(hi.y,v.position.y),(std::max)(hi.z,v.position.z)};
    }
    Check(lo.x==-.5f && lo.y==-.5f && lo.z==-.5f && hi.x==.5f && hi.y==.5f && hi.z==.5f,
          "same three-axis bind extents; the sole or head stays in its frame");
    float volume=0.f;
    std::map<std::pair<Point,Point>,std::pair<unsigned,int>> edges;
    for (std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices.at(mesh.indices[i]);
        const auto& b=mesh.vertices.at(mesh.indices[i+1]);
        const auto& c=mesh.vertices.at(mesh.indices[i+2]);
        const auto pa=XMLoadFloat3(&a.position),pb=XMLoadFloat3(&b.position),pc=XMLoadFloat3(&c.position);
        const auto n=XMLoadFloat3(&a.normal);
        const auto normal=XMVector3Cross(pb-pa,pc-pa);
        Check(XMVectorGetX(XMVector3LengthSq(normal))>1e-10f &&
              XMVectorGetX(XMVector3Dot(XMVector3Normalize(normal),n))>.999f,"outward planar faceted normal");
        volume+=XMVectorGetX(XMVector3Dot(pa,XMVector3Cross(pb,pc)))/6.f;
        const Point pts[]{Key(a.position),Key(b.position),Key(c.position)};
        for (std::size_t s=0;s<3;++s) {
            const auto& p=pts[s]; const auto& q=pts[(s+1)%3];
            auto& e=edges[{(std::min)(p,q),(std::max)(p,q)}];
            ++e.first;
            e.second+=(p<q ? 1 : -1);
        }
        const auto tangent=XMVectorSetW(XMLoadFloat4(&a.tangent),0.f);
        const auto worldU=XMVector3TransformNormal(tangent,posing);
        const auto worldV=XMVector3TransformNormal(XMVector3Cross(n,tangent)*a.tangent.w,posing);
        for (const auto* next:{&b,&c}) {
            const auto real=XMVector3TransformNormal(XMLoadFloat3(&next->position)-pa,posing);
            const auto uv=worldU*(next->texcoord.x-a.texcoord.x)+worldV*(next->texcoord.y-a.texcoord.y);
            Check(XMVectorGetX(XMVector3Length(uv-real))<3e-5f,"UV tangent and width reconstruct posed world metres");
        }
        if (kind==PrimitiveMeshKind::CultureBoot && a.position.y==b.position.y &&
            b.position.y==c.position.y && a.position.y!=lo.y && a.position.y!=hi.y)
            Check(a.normal.y>.99f,"boot sole joint has no overhang fold");
    }
    Check(volume>.2f && volume<.999f,"single closed block shell");
    for (const auto& e:edges) Check(e.second.first==2&&e.second.second==0,"closed oppositely wound edges");
    if (kind==PrimitiveMeshKind::CultureSkull) {
        for (const float h:{-.49f,-.12f,.22f,.49f}) {
            for (const bool front:{true,false})
                Check(PrimitiveMeshFactory::CharacterProfileSurfaceZ(kind,h,front)==(front?.5f:-.5f),
                      "face paint can remain coplanar and statically anchored");
        }
    }
    if (kind==PrimitiveMeshKind::CultureTunic) {
        const float waist=isekai::character::CubeRigWaistChestMount(.64f).y-
            isekai::character::kCubeRigChestBoxCenter.y;
        Check(waist>lo.y*.64f && waist<hi.y*.64f,
              "original waist mount remains buried in the new tunic");
    }
}

void VerifyAmbientIdle() {
    using namespace CubeRigAnimation;
    using namespace isekai::culture;
    Check(AmbientIdle(true,0)==nullptr && AmbientIdle(true,2)==nullptr &&
          AmbientIdle(false,1)==nullptr && AmbientIdle(false,3)==nullptr,
          "legacy idle stays for original variants and special locomotion");
    const std::string_view path=AmbientIdle(true,1);
    Check(path==AmbientIdle(true,3),"new idle selection stable within variant");
    const auto& catalog=CubeRigLibrary::Catalog();
    const auto found=std::find_if(catalog.begin(),catalog.end(),
        [&](const auto& row) {return row.path==path;});
    Check(found!=catalog.end(),"actual new animation belongs to installed catalog");
    CubeRigLibrary::ClipPair pair;
    Check(pair.Load(*found) && pair.body.looping && pair.body.rootMotionDistance<1e-5f,
          "clip and paired details share a zero-travel loop");
    XMFLOAT4X4 firstRoot{};
    float idleMotion=0.f;
    float initialChestY=0.f;
    for (unsigned i=0;i<=80;++i) {
        const auto time=pair.body.duration*static_cast<float>(i)/80.f;
        CubeRigV1Pose pose{};
        Check(SampleCubeRigClipV2Pose(pair.body,time,true,pose) && EvaluateCubeRigV1ModelPose(pose),
              "sample using installed cube-rig FK and the ordinary display root policy");
        const auto get=[&](CubeRigNodeId n) -> const auto& {return pose.model[CubeRigNodeIndex(n)].matrix;};
        const auto& root=get(CubeRigNodeId::Root);
        if (!i) {
            firstRoot=root;
            initialChestY=get(CubeRigNodeId::Chest)._42;
        }
        Check(std::hypot(root._41-firstRoot._41,root._43-firstRoot._43)<.001f,
              "new standing pose cannot carry the actor away");
        const auto& head=get(CubeRigNodeId::Head);
        const auto& hips=get(CubeRigNodeId::Hips);
        Check(head._42-hips._42>.45f && hips._42>.77f &&
              get(CubeRigNodeId::LeftWrist)._42<head._42 &&
              get(CubeRigNodeId::RightWrist)._42<head._42,
              "empty hands stay below upright head");
        idleMotion=(std::max)(idleMotion,std::fabs(initialChestY-get(CubeRigNodeId::Chest)._42));
    }
    Check(idleMotion>.001f,"authored idle actually moves");
}

void VerifyNewLimbBind() {
    using namespace CubeRigAnimation;
    using namespace CubeMesh;
    using isekai::culture::LimbContour;
    for (std::size_t i=0;i<kBodyLimbs.size();++i) {
        const auto& limb=kBodyLimbs[i];
        const auto kind=LimbContour(limb.partId);
        Check(kind!=PrimitiveMeshKind::CharacterLimb,"production limb ID has no new authored contour");
        const auto mesh=PrimitiveMeshFactory::Build({kind});
        for (const bool goblin:{false,true}) {
            const auto skin=XMLoadFloat4x4(&LimbLocalSkin(i,goblin));
            const auto inverse=XMMatrixInverse(nullptr,skin);
            const auto* spec=FindCubeRigNodeSpec(limb.end);
            Check(spec && spec->parent==limb.parent,"authored appearance does not write bone identity");
            const XMVECTOR pinned[]={XMVectorZero(),XMLoadFloat3(&spec->restLocalPosition)};
            for (unsigned e=0;e<2;++e) {
                const float cap=e==0?.5f:-.5f;
                const auto inMesh=XMVector3TransformCoord(pinned[e],inverse);
                Check(std::fabs(XMVectorGetX(inMesh))<1e-5f && std::fabs(XMVectorGetZ(inMesh))<1e-5f,
                      "joint must be on the tapered sleeve or trouser's center axis");
                const auto capCenter=XMVectorSet(0,cap,0,0);
                const auto anchor=XMVector3TransformCoord(capCenter,skin);
                const float expect=goblin&&limb.arm?.034f:.015f;
                Check(std::fabs(XMVectorGetX(XMVector3Length(anchor-pinned[e]))-expect)<1e-5f,
                      "new limb keeps the existing canonical joint overlap");
                float minHalfExtent=1.f;
                const float width=XMVectorGetX(XMVector3Length(skin.r[0]));
                const float depth=XMVectorGetX(XMVector3Length(skin.r[2]));
                for (const auto& v:mesh.vertices)
                    if (v.position.y==cap)
                        minHalfExtent=(std::min)({minHalfExtent,std::abs(v.position.x)*width,std::abs(v.position.z)*depth});
                Check(minHalfExtent<1.f && minHalfExtent>expect,
                      "cap's radial clearance must contain its canonical overlap sphere");
            }
        }
    }
}

void VerifyPriestMotion() {
    using namespace CubeRigAnimation;
    using namespace isekai::culture;
    using namespace isekai::character;
    const auto& catalog=CubeRigLibrary::Catalog();
    const auto load=[&](std::string_view path) {
        const auto found=std::find_if(catalog.begin(),catalog.end(),[&](const auto& row){return row.path==path;});
        Check(found!=catalog.end(),"the cooked staff role references an installed asset");
        CubeRigLibrary::ClipPair pair;
        Check(pair.Load(*found)&&pair.body.looping,"staff body and hand data share an authored loop");
        return pair;
    };
    Check(std::string_view(PriestIdle(0))!=PriestIdle(1) &&
          std::string_view(PriestIdle(1))==PriestIdle(3),"same actor keeps its non-random staff idle variant");
    for (uint32_t n:{0u,1u}) {
        const auto idle=load(PriestIdle(n));
        Check(idle.body.rootMotionDistance<1e-5f,"the staff stance must be in place");
        for (float t:{0.f,.25f,.50f,.75f,1.f}) {
            CubeRigV1Pose pose{};
            Check(SampleCubeRigClipV2Pose(idle.body,t*idle.body.duration,true,pose)&&EvaluateCubeRigV1ModelPose(pose),
                  "sample actual paired staff pose, including its loop seam");
        }
    }
    for (auto direction:{TravelDirection::Forward,TravelDirection::Right,TravelDirection::Back,TravelDirection::Left}) {
        const auto magic=DirectionalClips(DirectionalClipFamily::Magic,direction);
        const auto bow=DirectionalClips(DirectionalClipFamily::Ranged,direction);
        Check(std::string_view(magic.walk)!=bow.walk&&std::string_view(magic.run)!=bow.run,
              "staff movement no longer references bow movement");
        for (const auto* path:{magic.walk,magic.run}) {
            const auto movement=load(path);
            Check(movement.body.rootMotionDistance>.25f && movement.body.canCloseLoop,
                  "staff stride measures its own authored travel and supports visual looping");
            for (float phase:{0.f,.5f,.99f}) {
                CubeRigV1Pose pose{};
                const float t=CubeRigClipV2LocomotionPhaseTime(movement.body,phase);
                Check(SampleCubeRigClipV2Pose(movement.body,t,true,pose)&&EvaluateCubeRigV1ModelPose(pose),
                      "staff stride samples with contact phase and existing FK");
            }
        }
    }
}

void VerifyStaffReactions() {
    using namespace CubeRigAnimation;
    using namespace isekai::culture;
    using Role=CubeRigV2AnimationSet;
    const std::array<const char*,3> paths{
        StaffReactionClip(Role::Mage,StaffReaction::Hit),
        StaffReactionClip(Role::Mage,StaffReaction::Fall,0),
        StaffReactionClip(Role::Mage,StaffReaction::Fall,1)};
    Check(paths[0]&&paths[1]&&paths[2],"ordinary mage uses a complete staff reaction set");
    Check(std::string_view(paths[0])!=paths[1]&&std::string_view(paths[1])!=paths[2],
          "flinch and both authored falls must be distinct");
    const auto matches=[](const char* actual,const char* expected) {
        return actual&&std::string_view(actual)==expected;
    };
    for(const auto set:{Role::Mage,Role::Priest,Role::FrostInvoker,Role::ReedPriest}) {
        Check(matches(StaffReactionClip(set,StaffReaction::Hit),paths[0]),"each staff role uses family flinch");
        for(uint32_t variant:{0u,1u,2u,3u})
            Check(matches(StaffReactionClip(set,StaffReaction::Fall,variant),paths[1u+(variant&1u)]),
                  "existing death variant chooses the same fall when reviving");
    }
    for(const auto set:{Role::SwordShield,Role::GreatSword,Role::Archer,Role::HandAxe,Role::Ambient,Role::Husk})
        Check(!StaffReactionClip(set,StaffReaction::Hit)&&!StaffReactionClip(set,StaffReaction::Fall),
              "leave all nonstaff reactions to the original sampler");
    const auto& catalog=CubeRigLibrary::Catalog();
    const auto root=CubeRigNodeIndex(CubeRigNodeId::Root);
    const auto hips=CubeRigNodeIndex(CubeRigNodeId::Hips);
    const auto wrist=CubeRigNodeIndex(CubeRigNodeId::RightWrist);
    const auto& rootBind=FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
    for(size_t i=0;i<paths.size();++i) {
        const auto found=std::find_if(catalog.begin(),catalog.end(),[&](const auto& row){return row.path==paths[i];});
        Check(found!=catalog.end(),"staff reactions use the actual shipped action library");
        CubeRigLibrary::ClipPair pair;
        Check(pair.Load(*found)&&!pair.body.looping,"one-shot body with matching anatomical detail");
        std::array<CubeRigV1Pose,9> sampled{};
        for (size_t n=0;n<sampled.size();++n) {
            const float time=pair.body.duration*static_cast<float>(n)/8.f;
            auto& pose=sampled[n];
            CubeRigLibrary::DetailPose digits{};
            Check(SampleCubeRigClipV2Pose(pair.body,time,true,pose,CubeRigClipSampling::Playback::Once)&&
                  EvaluateCubeRigV1ModelPose(pose)&&
                  CubeRigLibrary::SampleDetail(pair.detail,time,digits)&&pose.model[wrist].valid,
                  "one-shot reaction body and detail sample at the same clock time");
            Check(pose.local[root].position.x==rootBind.x && pose.local[root].position.z==rootBind.z,
                  "the clip cannot apply horizontal motion to the actor");
        }
        const float firstY=sampled.front().model[hips].position.y;
        const float lastY=sampled.back().model[hips].position.y;
        if(i!=0) Check(lastY<firstY-.35f,"the fall ends low rather than snapping back to its standing frame");
        else Check(std::abs(lastY-firstY)<.20f,"the hit flinch does not end collapsed");
    }
}

void VerifyDirectionalImpactTakes() {
    using namespace CubeRigAnimation;
    using namespace isekai::character;
    using Role=CubeRigV2AnimationSet;
    const auto& catalog=CubeRigLibrary::Catalog();
    const auto root=CubeRigNodeIndex(CubeRigNodeId::Root);
    const auto hips=CubeRigNodeIndex(CubeRigNodeId::Hips);
    const auto wrist=CubeRigNodeIndex(CubeRigNodeId::RightWrist);
    const auto& rootBind=FindCubeRigNodeSpec(CubeRigNodeId::Root)->restLocalPosition;
    const auto asset=[&](Role role,ImpactSide side,std::string_view suffix) {
        const char* path=AuthoredImpactClip(role,side);
        Check(path!=nullptr,"role has an authored reaction");
        const std::string_view identity=path;
        Check(identity.find(suffix)!=std::string_view::npos,"only matching body direction is selected");
        std::ifstream input(path);
        CubeRigClipV2Asset body{};
        Check(input && ReadCubeRigClipV2(body,input) && !body.looping,"existing nonlooping body asset parses");
        const auto item=std::find_if(catalog.begin(),catalog.end(),[&](const auto& row){return row.path==path;});
        CubeRigLibrary::ClipPair pair{};
        Check(role==Role::Archer || (item!=catalog.end() && pair.Load(*item)),"authored body/detail pair matches");
        for(const float progress:{.16f,.25f,.40f,.60f,.85f,1.0f}) {
            CubeRigV1Pose pose{};
            Check(SampleCubeRigClipV2Pose(body,body.duration*progress,true,pose,CubeRigClipSampling::Playback::Once)&&
                EvaluateCubeRigV1ModelPose(pose)&&pose.model[hips].valid&&pose.model[wrist].valid,
                "full one-shot pose with valid hips and equipment wrist");
            Check(pose.local[root].position.x==rootBind.x && pose.local[root].position.z==rootBind.z,
                "no animation root translation");
            CubeRigLibrary::DetailPose digits{};
            Check(role==Role::Archer || CubeRigLibrary::SampleDetail(pair.detail,body.duration*progress,digits),
                "skin detail follows the same clip time");
        }
    };
    for(const auto side:{ImpactSide::Front,ImpactSide::Right,ImpactSide::Back,ImpactSide::Left,ImpactSide::Unknown}) {
        for(const auto role:{Role::Priest,Role::FrostInvoker,Role::ReedPriest})
            Check(std::string_view(AuthoredImpactClip(role,side))==AuthoredImpactClip(Role::Mage,side),
                "all four staff jobs share the same real directional family");
        Check(std::string_view(AuthoredImpactClip(Role::Archer,side)).find("headshot")==std::string_view::npos,
            "an arrow role has no authority to infer that it was hit in the head");
        for(const auto role:{Role::SwordShield,Role::GreatSword,Role::Husk,Role::Ambient})
            Check(AuthoredImpactClip(role,side)==nullptr,"no cross-weapon substitute");
    }
    asset(Role::Mage,ImpactSide::Front,"small_from_front");
    asset(Role::Mage,ImpactSide::Left,"small_from_left");
    asset(Role::Mage,ImpactSide::Right,"small_from_right");
    asset(Role::Mage,ImpactSide::Back,"small_from_back");
    asset(Role::HandAxe,ImpactSide::Front,"large_gut");
    asset(Role::HandAxe,ImpactSide::Left,"large_from_left");
    asset(Role::HandAxe,ImpactSide::Right,"large_from_right");
    asset(Role::Archer,ImpactSide::Unknown,"small_from_front");
}

bool Contains(const PrimitiveMeshData& mesh, FXMVECTOR point, FXMMATRIX frame) {
    const auto local=XMVector3TransformCoord(point,XMMatrixInverse(nullptr,frame));
    for(std::size_t i=0;i<mesh.indices.size();i+=3) {
        const auto& a=mesh.vertices[mesh.indices[i]];
        const auto n=XMLoadFloat3(&a.normal);
        if (XMVectorGetX(XMVector3Dot(local-XMLoadFloat3(&a.position),n))>1e-5f) return false;
    }
    return true;
}

void VerifyPelvisAttachments() {
    using namespace CubeMesh;
    using namespace CubeRigAnimation;
    using namespace isekai::character;
    const auto mesh=PrimitiveMeshFactory::Build({PrimitiveMeshKind::CulturePelvis});
    const auto frame=XMMatrixScalingFromVector(XMLoadFloat3(&kCubeRigPelvisBoxSize)) *
        XMMatrixTranslationFromVector(XMLoadFloat3(&kCubeRigPelvisBoxCenter));
    Check(Contains(mesh,XMLoadFloat3(&kCubeRigWaistHipMount),frame),"waist mount remains inside authored cloth");
    for (const auto* tail:{&Attachment::CanineTail(),&Attachment::FoxTail(),&Attachment::DemonTail(),&Attachment::LizardTail()})
        Check(Contains(mesh,XMLoadFloat3(&tail->mount),frame),"tail root remains inside the actual hip shell");
    for(auto joint:{CubeRigNodeId::LeftHip,CubeRigNodeId::RightHip}) {
        const auto* spec=FindCubeRigNodeSpec(joint);
        Check(spec && Contains(mesh,XMLoadFloat3(&spec->restLocalPosition),frame),
              "both legs remain embedded in the new pelvis");
    }
}

void VerifyDistantLimbs() {
    using namespace isekai::culture;
    const auto cube=PrimitiveMeshFactory::Build({PrimitiveMeshKind::Cube});
    Check(kDistantSleeve.mesh==LimbContour(6) && kDistantBoundSleeve.mesh==LimbContour(9),
        "far sleeves reuse close source with known maximum extents");
    Check(kDistantTrousers.mesh==LimbContour(13) && kDistantCollapsedTrousers.mesh==LimbContour(16),
        "far standing and downed trousers reuse the same tailored cloth");
    for (const auto& limb:{kDistantSleeve,kDistantBoundSleeve,kDistantTrousers,kDistantCollapsedTrousers}) {
        const auto d=limb.dimensionsMeters;
        const auto mesh=PrimitiveMeshFactory::Build({limb.mesh,d});
        Check(mesh.indices.size()==cube.indices.size() && mesh.vertices.size()==cube.vertices.size(),
            "far replacement cannot cost additional triangles or vertices");
        float topX=0.f,topZ=0.f,hemX=0.f,hemZ=0.f;
        for (const auto& v:mesh.vertices) {
            const auto p=v.position;
            Check(std::fabs(p.x)<=d.x*.5f+1e-6f && std::fabs(p.y)<=d.y*.5f+1e-6f && std::fabs(p.z)<=d.z*.5f+1e-6f,
                "author mesh grows outside the original full-dimension proxy");
            if (p.y>0.f) {
                Check(std::fabs(p.y-d.y*.5f)<1e-6f,"preserve proximal anchor plane");
                topX=(std::max)(topX,std::fabs(p.x));topZ=(std::max)(topZ,std::fabs(p.z));
            } else {
                Check(std::fabs(p.y+d.y*.5f)<1e-6f,"preserve cuff or foot plane");
                hemX=(std::max)(hemX,std::fabs(p.x));hemZ=(std::max)(hemZ,std::fabs(p.z));
            }
        }
        Check(std::fabs(topX-d.x*.5f)<1e-6f && std::fabs(topZ-d.z*.5f)<1e-6f &&
            hemX<topX && hemZ<topZ,"only the distal section narrows; proximal attachment keeps both axes");
    }
    const auto down=PrimitiveMeshFactory::Build({kDistantCollapsedTrousers.mesh});
    for (const float rigScale:{.82f,1.f,1.12f}) {
        const auto d=kDistantCollapsedTrousers.dimensionsMeters;
        const auto facing=XMMatrixRotationY(.42f)*XMMatrixTranslation(2.f,.08f*rigScale,-3.f);
        const auto next=XMMatrixScaling(d.x*rigScale,d.y*rigScale,d.z*rigScale)*
            DistantCollapsedTrousersParent(rigScale)*facing;
        const auto before=XMMatrixScaling(.44f*rigScale,.24f*rigScale,.82f*rigScale)*XMMatrixRotationZ(1.50f)*
            XMMatrixTranslation(0.f,.24f*rigScale,.72f*rigScale)*facing;
        const auto back=next*XMMatrixInverse(nullptr,before);
        for (const auto& v:down.vertices) {
            const auto q=XMVector3TransformCoord(XMLoadFloat3(&v.position),back);
            Check(std::fabs(XMVectorGetX(q))<=.50001f && std::fabs(XMVectorGetY(q))<=.50001f &&
                std::fabs(XMVectorGetZ(q))<=.50001f,"downed mesh stays within original rotated proxy box");
        }
        Check(std::fabs(XMVectorGetZ(XMVector3TransformCoord(XMVectorSet(0,.5f,0,1),back))+.5f)<1e-5f &&
            std::fabs(XMVectorGetZ(XMVector3TransformCoord(XMVectorSet(0,-.5f,0,1),back))-.5f)<1e-5f,
            "downed trousers widen at the hips instead of tapering across the body");
        const auto leg=PrimitiveMeshFactory::Build({kDistantTrousers.mesh});
        const auto size=kDistantTrousers.dimensionsMeters;
        const auto standing=XMMatrixScaling(size.x*rigScale,size.y*rigScale,size.z*rigScale)*
            XMMatrixTranslation(0.f,.42f*rigScale,0.f);
        float minY=1.f;
        for (const auto& v:leg.vertices)
            minY=(std::min)(minY,XMVectorGetY(XMVector3TransformCoord(XMLoadFloat3(&v.position),standing)));
        Check(std::fabs(minY)<1e-6f,"standing proxy retains the level floor at each rig scale");
    }
}

void VerifyHands() {
    using namespace CubeMesh;
    using namespace isekai::culture;
    const auto mesh=PrimitiveMeshFactory::Build({PrimitiveMeshKind::CultureHand});
    const auto gripMesh=PrimitiveMeshFactory::Build({PrimitiveMeshKind::CultureGripHand});
    Check(!RetainArticulatedHand(false,false,false) && RetainArticulatedHand(true,false,false) &&
          RetainArticulatedHand(false,true,false) && RetainArticulatedHand(false,false,true),
          "ordinary equip/walk pose is shut, only authored contact/gesture or inspector retains articulation");
    for (const auto& dims:{kLongswordHilt,SwordHilt{-.19f,.48f,.16f}}) {
        const auto radius=.5f*dims.diameter;
        for (const float orientation:{-2.4f,0.f,1.4f})
            for (const float roll:{-.35f,0.f,.42f}) {
                const auto hilt=XMMatrixRotationRollPitchYaw(roll,.67f,-.27f)*XMMatrixTranslation(4.f,1.1f,-2.f);
                const auto wrist=XMMatrixTranslation(std::sin(orientation)*.11f,dims.centerY,std::cos(orientation)*.11f)*hilt;
                SwordGripPose grip{};
                Check(BuildSwordGripPose(hilt,wrist,dims,grip),"real weapon socket returns a pose");
                for (const float y:{-.049f,0.f,.049f})
                    for (unsigned a=0;a<32;++a) {
                        const auto angle=XM_2PI*static_cast<float>(a)/32.f;
                        const auto p=XMVector3TransformCoord(XMVectorSet(std::cos(angle)*radius,y,std::sin(angle)*radius,1.f),grip.frame);
                        Check(Contains(gripMesh,p,grip.fist),"the actual closed mesh does not cover the leather wrap");
                    }
                Check(Contains(gripMesh,grip.palmModel,grip.fist),"old wrist bridge must reach the actual hand");
                for (const float y:{-.066f,.066f})
                    Check(!Contains(gripMesh,XMVector3TransformCoord(XMVectorSet(0.f,y,0.f,1.f),grip.frame),grip.fist),
                          "the hand mesh hides an emerging end of the existing grip");
            }
    }
    const auto wrist=XMMatrixRotationRollPitchYaw(.34f,-.28f,.12f)*XMMatrixTranslation(1.5f,1.2f,2.1f);
    const XMFLOAT3 neutral{0.f,-.05f,.02f};
    const auto pose=ClosedWristHand(wrist,neutral,false);
    Check(Contains(mesh,wrist.r[3],pose) && Contains(mesh,XMVector3TransformCoord(XMLoadFloat3(&neutral),wrist),pose),
          "wrist and palm remain connected when the inspector has no hand detail");
    const auto& catalog=CubeRigLibrary::Catalog();
    const auto clip=std::find_if(catalog.begin(),catalog.end(),[](const auto& row) {
        return row.id=="lib_pro_longbow_pack_standing_idle_01";
    });
    Check(clip!=catalog.end(),"paired bow idle (not the nocked-arrow overlay) is in the real library");
    CubeRigLibrary::ClipPair motion;
    Check(motion.Load(*clip),"sample the actual authored body and finger detail");
    for (const float phase:{0.f,.25f,.5f,.75f,1.f}) {
        CubeRigLibrary::DetailPose detail;
        Check(CubeRigLibrary::SampleDetail(motion.detail,phase*motion.body.duration,detail),"sample real palm orientation");
        for (const bool right:{false,true}) {
            XMFLOAT3 palml{};
            XMStoreFloat3(&palml,PalmKnuckleCenter(detail,right)*.5f);
            const auto hand=ClosedWristHand(wrist,palml,true);
            const auto contact=XMVector3TransformCoord(XMLoadFloat3(&palml),wrist);
            Check(Contains(mesh,wrist.r[3],hand) && Contains(mesh,contact,hand),
                  "the original contact point and wrist stay in the fitted articulated loop's closed hand");
            Check(XMVectorGetX(XMVector3Length(hand.r[3]-contact))<2.e-6f,
                  "staff/shield contact stays at exactly the current palm center");
        }
    }
}
void VerifyProceduralBodyContours() {
    using M=PrimitiveMeshKind;
    using isekai::culture::ProceduralBodyContour;
    constexpr std::array<M,17> humanNear={
        M::CulturePelvis,M::CultureTunic,M::Cube,M::CultureSkull,M::CharacterHair,
        M::CultureSleeve,M::CultureForearm,M::CultureHand,M::CultureSleeve,M::CultureForearm,M::CultureHand,
        M::CultureUpperTrousers,M::CultureLowerTrousers,M::CultureBoot,
        M::CultureUpperTrousers,M::CultureLowerTrousers,M::CultureBoot};
    for (const bool nearDetail:{false,true}) for (const bool furMantle:{false,true}) {
        unsigned triangles=0;
        for(uint32_t id=1;id<=17;++id) {
            auto expected=humanNear[id-1u];
            if(furMantle && (id==4u || id==5u)) expected=M::Cube;
            if(!nearDetail) {
                if(id==1u) expected=M::CultureMidPelvis;
                if(id==5u) expected=M::Cube;
                if(id==8u || id==11u) expected=M::CultureMidHand;
                if(id==14u || id==17u) expected=M::CultureMidBoot;
            }
            PrimitiveMeshBuildDesc desc{};
            desc.kind=ProceduralBodyContour(id,furMantle,nearDetail);
            Check(desc.kind==expected,"only the correct body contour applies at either distance or fur topology");
            const auto skin=PrimitiveMeshFactory::Build(desc);
            Check(!skin.indices.empty(),"fallback selects an actual resident mesh");
            triangles+=static_cast<unsigned>(skin.indices.size()/3u);
            for(const auto& vertex:skin.vertices){
                const auto& p=vertex.position;
                Check(std::fabs(p.x)<=.500001f && std::fabs(p.y)<=.500001f && std::fabs(p.z)<=.500001f,
                      "procedural contour must not expand the original posed part on any axis");
            }
        }
        Check(nearDetail ? triangles<=512u : triangles==(furMantle?220u:236u),
              "articulated fallback stays inside its resident mesh budget");
        for(const uint32_t equipmentOrOverlay:{0u,18u,20u,29u,50u,64u,100u,143u,181u,362u,481u})
            Check(ProceduralBodyContour(equipmentOrOverlay,furMantle,nearDetail)==M::Cube,
                  "no equipment, ancestry overlay or debug part uses procedural body routing");
    }
}

void VerifyArticulatedBoot(bool nearDetail) {
    using namespace CubeRigAnimation;
    using namespace isekai::culture;
    struct BootMeshPair { PrimitiveMeshData heel,toe; };
    std::array<BootMeshPair,2> skins;
    for(bool wide:{false,true}) {
        const auto skin=BindArticulatedBoot(wide,false,nearDetail);
        const auto bind=CubeMesh::MakeBootBind(wide,false);
        const float seam=-skin.toeSkin.center.z/skin.toeSkin.size.z;
        auto& pair=skins[wide];
        PrimitiveMeshBuildDesc desc{};
        desc.kind=skin.heel; pair.heel=PrimitiveMeshFactory::Build(desc);
        desc.kind=skin.toe; pair.toe=PrimitiveMeshFactory::Build(desc);
        const auto triangleCount=(pair.heel.indices.size()+pair.toe.indices.size())/3u;
        Check(triangleCount<=(nearDetail?160u:52u),"two socket meshes fit their triangle budget");
        if(!nearDetail) {
            const auto exact=BindArticulatedBoot(wide,false);
            Check(Key(skin.heelSkin.center)==Key(exact.heelSkin.center) && Key(skin.toeSkin.center)==Key(exact.toeSkin.center) &&
                Key(skin.heelSkin.size)==Key(exact.heelSkin.size) && Key(skin.toeSkin.size)==Key(exact.toeSkin.size),
                "detail transitions do not move either socket or change the measured extents");
            std::printf("Mid boot (%s): %zu triangles across both original submissions.\n",wide?"wide":"standard",triangleCount);
        }
        for(const bool toe:{false,true}) {
            const auto& mesh=toe?pair.toe:pair.heel;
            const auto& other=toe?pair.heel:pair.toe;
            const auto& skinBind=toe?skin.toeSkin:skin.heelSkin;
            const auto& oldBind=toe?bind.toe:bind.heel;
            std::map<std::pair<Point,Point>,std::pair<unsigned,int>> edges;
            for(size_t i=0;i<mesh.indices.size();i+=3) {
                const auto& a=mesh.vertices[mesh.indices[i]];
                const auto& b=mesh.vertices[mesh.indices[i+1]];
                const auto& c=mesh.vertices[mesh.indices[i+2]];
                const auto n=XMVector3Cross(XMLoadFloat3(&b.position)-XMLoadFloat3(&a.position),
                    XMLoadFloat3(&c.position)-XMLoadFloat3(&a.position));
                Check(XMVectorGetX(XMVector3Dot(XMVector3Normalize(n),XMLoadFloat3(&a.normal)))>.999f,
                      "same winding and planar normals through the crease");
                const Point p[]={Key(a.position),Key(b.position),Key(c.position)};
                for(unsigned j=0;j<3;++j) {
                    const auto next=(j+1u)%3u;
                    auto& edge=edges[std::minmax(p[j],p[next])];
                    ++edge.first;
                    edge.second+=p[j]<p[next]?1:-1;
                }
            }
            for(const auto& e:edges) Check(e.second.first==2&&e.second.second==0,"each boot segment is a closed, consistently wound mesh");
            const auto inOld=skinBind.On(XMMatrixIdentity())*XMMatrixInverse(nullptr,oldBind.On(XMMatrixIdentity()));
            unsigned seamVertices=0;
            for(const auto& v:mesh.vertices) {
                const auto bound=XMVectorAbs(XMVector3TransformCoord(XMLoadFloat3(&v.position),inOld));
                Check(XMVector3LessOrEqual(bound,XMVectorReplicate(.500002f)),"never exceed the old socket envelope on any axis");
                if(std::fabs(v.position.z-seam)>1.e-6f) continue;
                ++seamVertices;
                Check(std::any_of(other.vertices.begin(),other.vertices.end(),[&](const auto& w){
                    return Key(v.position)==Key(w.position) && std::fabs(v.texcoord.x-w.texcoord.x)<1.e-6f &&
                        std::fabs(v.texcoord.y-w.texcoord.y)<1.e-6f;
                }),"both cuts have the same original seam positions and UVs");
            }
            Check(seamVertices>=8,"the old solid contour was actually sliced");
        }
    }
    unsigned splitFrames=0;
    float maxLift=0.f;
    const auto encloses=[](const PrimitiveMeshData& mesh,FXMMATRIX inv,FXMVECTOR worldPoint) {
        const auto p=XMVector3TransformCoord(worldPoint,inv);
        const auto ray=XMVector3Normalize(XMVectorSet(.279f,.539f,.774f,0.f));
        std::vector<float> crossings;
        for(size_t i=0;i<mesh.indices.size();i+=3) {
            float distance{};
            if(TriangleTests::Intersects(p,ray,XMLoadFloat3(&mesh.vertices[mesh.indices[i]].position),
                XMLoadFloat3(&mesh.vertices[mesh.indices[i+1]].position),
                XMLoadFloat3(&mesh.vertices[mesh.indices[i+2]].position),distance) && distance>1.e-5f)
                crossings.push_back(distance);
        }
        std::sort(crossings.begin(),crossings.end());
        unsigned unique=0;
        float previous=-1.f;
        for(float hit:crossings) if(hit-previous>1.e-5f) {++unique;previous=hit;}
        return (unique&1u)!=0;
    };
    for(bool right:{false,true}) {
        const auto& p=FindCubeRigNodeSpec(right?CubeRigNodeId::RightFootSocket:CubeRigNodeId::LeftFootSocket)->restLocalPosition;
        const auto ankle=XMMatrixRotationY(.7f);
        const auto toe=XMMatrixTranslation(p.x,p.y,p.z)*ankle;
        Check(!CubeMesh::BootToeArticulates(ankle,toe),"neutral or legacy pose uses the original single boot");
    }
    for(std::string_view id:{"lib_action_adventure_pack_walking","lib_action_adventure_pack_running",
             "lib_action_adventure_pack_run_to_stop","lib_magic_locomotion_pack_standing_walk_forward",
             "lib_magic_locomotion_pack_standing_run_forward"}) {
        const auto& catalog=CubeRigLibrary::Catalog();
        const auto select=std::find_if(catalog.begin(),catalog.end(),[&](const auto& row){return row.id==id;});
        Check(select!=catalog.end(),"ordinary movement clip is available from the installed library");
        CubeRigLibrary::ClipPair motion;
        Check(motion.Load(*select),"load the actual foot channel data");
        for(unsigned i=0;i<=60;++i) {
            CubeRigV1Pose pose{};
            Check(SampleCubeRigClipV2Pose(motion.body,motion.body.duration*static_cast<float>(i)/60.f,true,pose) &&
                EvaluateCubeRigV1ModelPose(pose),"sample the real timed ankle and toe model matrices");
            const auto node=[&](CubeRigNodeId id) {return XMLoadFloat4x4(&pose.model[CubeRigNodeIndex(id)].matrix);};
            for(bool right:{false,true}) {
                const auto ankle=node(right?CubeRigNodeId::RightAnkle:CubeRigNodeId::LeftAnkle);
                const auto toe=node(right?CubeRigNodeId::RightFootSocket:CubeRigNodeId::LeftFootSocket);
                if(!CubeMesh::BootToeArticulates(ankle,toe)) continue;
                ++splitFrames;
                for(bool wide:{false,true}) {
                    const auto skin=BindArticulatedBoot(wide,right,nearDetail);
                    const auto bind=CubeMesh::MakeBootBind(wide,right);
                    const auto heelPose=skin.heelSkin.On(ankle);
                    const auto toePose=skin.toeSkin.On(toe);
                    const auto old=CubeMesh::BootSole(bind,ankle,toe,XMMatrixIdentity());
                    const auto heelInv=XMMatrixInverse(nullptr,heelPose);
                    const auto toeInv=XMMatrixInverse(nullptr,toePose);
                    for(const auto& offset:std::array<XMFLOAT3,5>{{{0,0,0},{0,.012f,0},{0,-.012f,0},{.018f,0,0},{-.018f,0,0}}}) {
                        const auto probe=XMVector3TransformCoord(XMLoadFloat3(&offset),toe);
                        Check(encloses(skins[wide].heel,heelInv,probe)&&encloses(skins[wide].toe,toeInv,probe),
                              "bent feet keep overlapping skin around the real joint rather than opening a hole");
                    }
                    float low=100.f;
                    for(const auto& v:skins[wide].heel.vertices)
                        low=(std::min)(low,XMVectorGetY(XMVector3TransformCoord(XMLoadFloat3(&v.position),heelPose)));
                    for(const auto& v:skins[wide].toe.vertices)
                        low=(std::min)(low,XMVectorGetY(XMVector3TransformCoord(XMLoadFloat3(&v.position),toePose)));
                    Check(low>=old.y-2.e-6f,"articulated silhouette cannot poke below existing grounding support");
                    maxLift=(std::max)(maxLift,low-old.y);
                }
            }
        }
    }
    Check(splitFrames>=250u,"the shared clips must actually exercise the two-part branch");
    std::printf("Articulated boot (%s): %u non-neutral footprints; max chamfer clearance %.2f mm.\n",
        nearDetail ? "near" : "mid",splitFrames,maxLift*1000.f);
    Check(maxLift<.018f,"bevel lift stays inside the original boot's toe/heel finishing margin");
}
}

int main() {
    VerifySiegeQuiver();
    const auto plain=isekai::culture::SelectBodyContours(false);
    const auto furred=isekai::culture::SelectBodyContours(true);
    Check(plain.skull==PrimitiveMeshKind::CultureSkull && plain.tunic==PrimitiveMeshKind::CultureTunic,
          "articulated and distance proxies share the authored head and tunic");
    Check(furred.skull==PrimitiveMeshKind::Cube && furred.tunic==plain.tunic,
          "fur-compatible head stays a box without replacing the authored clothing");
    Verify(plain.skull,28);
    Verify(plain.tunic,28);
    Verify(PrimitiveMeshKind::CultureBoot,60);
    Verify(PrimitiveMeshKind::CultureSleeve,12);
    Verify(PrimitiveMeshKind::CultureForearm,12);
    Verify(PrimitiveMeshKind::CultureUpperTrousers,12);
    Verify(PrimitiveMeshKind::CultureLowerTrousers,12);
    Verify(PrimitiveMeshKind::CulturePelvis,28);
    Verify(PrimitiveMeshKind::CultureHand,28);
    Verify(PrimitiveMeshKind::CultureGripHand,28);
    Verify(PrimitiveMeshKind::CultureMidPelvis,12);
    Verify(PrimitiveMeshKind::CultureMidHand,12);
    Verify(PrimitiveMeshKind::CultureMidBoot,12);
    Check(isekai::culture::HandContour(false,true)==isekai::culture::HandContour(true,true),
        "near and middle share the verified shaft-wrap mesh for either sword hand");
    VerifyNewLimbBind();
    VerifyPelvisAttachments();
    VerifyDistantLimbs();
    VerifyDistantEquipment();
    VerifyProceduralBodyContours();
    VerifyArticulatedBoot(true);
    VerifyArticulatedBoot(false);
    VerifyHands();
    const auto meshChecks=checks;
    VerifyAmbientIdle();
    VerifyPriestMotion();
    const auto beforeReactions=checks;
    VerifyStaffReactions();
    VerifyDirectionalImpactTakes();
    std::printf("Culture character: %u mesh/UV/limb checks and %u authored motion checks (no engine scene).\n",meshChecks,checks-meshChecks);
    std::printf("Staff reactions: %u cooked asset and role binding checks.\n",checks-beforeReactions);
}
