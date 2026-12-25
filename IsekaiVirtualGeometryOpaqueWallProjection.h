#pragma once

#include "IsekaiVirtualGeometryOpaqueWallTypes.h"

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace IsekaiVirtualGeometry {
namespace OpaqueWallProjectionDetail {

using D2 = std::array<double,2>;
using D3 = std::array<double,3>;
using D4 = std::array<double,4>;

constexpr double SilhouetteMarginPx=6.0;
constexpr double BehindWallMargin=0.04;
constexpr double MinClipW=0.102;

inline D3 Difference(const D3& a,const D3& b) noexcept {
    return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};
}
inline D3 Cross(const D3& a,const D3& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}
inline double Dot(const D3& a,const D3& b) noexcept { return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]; }
inline double Length(const D3& a) noexcept { return std::hypot(a[0],a[1],a[2]); }
inline double Eval(const D4& p,const D3& v) noexcept { return p[0]*v[0]+p[1]*v[1]+p[2]*v[2]+p[3]; }

inline bool StorePlane(const D4& plane,std::array<float,4>& out) noexcept {
    const double length=std::hypot(plane[0],plane[1],plane[2]);
    if (!std::isfinite(length)||length<=1e-12) return false;
    for (std::size_t k=0;k<4;++k) {
        const double v=plane[k]/length;
        if (!std::isfinite(v)||std::abs(v)>std::numeric_limits<float>::max()) return false;
        out[k]=static_cast<float>(v);
    }
    return true;
}

// Rank by the part of the actual quadrilateral in the viewport. Clipping is
// only used for rank, not as a replacement for the original silhouette.
inline double ViewportArea(const std::array<D2,4>& quad,double halfWidth,double halfHeight) noexcept {
    std::array<D2,12> vertices{}, next{};
    std::copy(quad.begin(),quad.end(),vertices.begin());
    std::size_t count=quad.size();
    for (int side=0;side<4&&count;++side) {
        const int axis=side/2;
        const double limit=axis?halfHeight:halfWidth;
        const double sign=(side&1)?-1.0:1.0;
        const auto edgeDistance=[&](const D2& p) { return limit+sign*p[axis]; };
        std::size_t used=0;
        D2 a=vertices[count-1];
        double da=edgeDistance(a);
        for (std::size_t i=0;i<count;++i) {
            const D2 b=vertices[i];
            const double db=edgeDistance(b);
            if ((da>=0)!=(db>=0)) {
                if (used==next.size()) return 0;
                const double t=da/(da-db);
                D2 hit{a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1])};
                hit[axis]=-sign*limit;
                next[used++]=hit;
            }
            if (db>=0) {
                if (used==next.size()) return 0;
                next[used++]=b;
            }
            a=b; da=db;
        }
        count=used;
        std::copy_n(next.begin(),count,vertices.begin());
    }
    if (count<3) return 0;
    double area=0;
    for (std::size_t i=0;i<count;++i) {
        const D2& a=vertices[i];
        const D2& b=vertices[(i+1)%count];
        area+=a[0]*b[1]-a[1]*b[0];
    }
    return std::abs(area)*0.5;
}

// The proof is perspective-only. Intersect the three actual clip planes
// x=y=w=0 in double, then confirm the answer agrees with the engine camera.
// Solving close to the passed eye avoids subtracting large world positions.
inline bool ProjectionCenter(const std::array<D4,4>& clip,const DirectX::XMFLOAT3& eyeLocal,D3& center) noexcept {
    const D3 eye{eyeLocal.x,eyeLocal.y,eyeLocal.z};
    const D3 x{clip[0][0],clip[0][1],clip[0][2]}, y{clip[1][0],clip[1][1],clip[1][2]}, w{clip[3][0],clip[3][1],clip[3][2]};
    const D3 yw=Cross(y,w), wx=Cross(w,x), xy=Cross(x,y);
    const double norm=Length(x)*Length(y)*Length(w);
    const double det=Dot(x,yw);
    if (!std::isfinite(det)||!std::isfinite(norm)||norm<=0||std::abs(det)<=1e-8*norm) return false;
    const D3 residual{Eval(clip[0],eye),Eval(clip[1],eye),Eval(clip[3],eye)};
    D3 delta{};
    for (std::size_t i=0;i<3;++i) {
        delta[i]=-(residual[0]*yw[i]+residual[1]*wx[i]+residual[2]*xy[i])/det;
        center[i]=eye[i]+delta[i];
    }
    const double difference=Length(delta);
    return std::isfinite(difference)&&difference<=0.02;
}
} // namespace OpaqueWallProjectionDetail

// Positive halfspaces in asset-local coordinates; seeing an entire block
// inside all six is necessary before discarding its main-view command. The
// source winding and owner IDs are preserved to pin the actual wall draws.
inline bool BuildOpaqueWallConstants(OpaqueWallView walls,const DirectX::XMFLOAT4X4& localClip,
    const DirectX::XMFLOAT3& eyeLocal,float width,float height,OpaqueWallConstants& out) noexcept {
    using namespace OpaqueWallProjectionDetail;
    out={};
    if (walls.empty()||!std::isfinite(width)||!std::isfinite(height)||width<=2*SilhouetteMarginPx||height<=2*SilhouetteMarginPx)
        return false;
    std::array<D4,4> clip{};
    for (std::size_t column=0;column<4;++column) for (std::size_t row=0;row<4;++row) {
        clip[column][row]=localClip.m[row][column];
        if (!std::isfinite(clip[column][row])) return false;
    }
    D3 center{};
    if (!ProjectionCenter(clip,eyeLocal,center)) return false;
    D4 wGuard=clip[3];
    wGuard[3]-=MinClipW;
    std::array<float,4> safeW{};
    if (!StorePlane(wGuard,safeW)) return false;
    const double halfWidth=0.5*width,halfHeight=0.5*height;
    std::array<double,8> rank{};
    std::size_t count=0;
    for (const OpaqueWall& wall:walls) {
        if (wall.ownerBlocks[0]==(std::numeric_limits<std::uint32_t>::max)()||
            wall.ownerBlocks[1]==(std::numeric_limits<std::uint32_t>::max)()) continue;
        std::array<D3,4> local{};
        std::array<D2,4> pixel{};
        bool valid=true;
        for (std::size_t i=0;i<local.size();++i) {
            local[i]={wall.corners[i][0],wall.corners[i][1],wall.corners[i][2]};
            const double w=Eval(clip[3],local[i]),z=Eval(clip[2],local[i]);
            // No use of a wall whose source triangles cross the eye or a
            // depth plane. Small depth slack avoids ambiguous boundary cases.
            const double depthSlack=1e-5*std::max(1.0,std::abs(w));
            if (!std::isfinite(w)||!std::isfinite(z)||w<=MinClipW||z<=depthSlack||w-z<=depthSlack) {
                valid=false; break;
            }
            pixel[i]={halfWidth*Eval(clip[0],local[i])/w,halfHeight*Eval(clip[1],local[i])/w};
            if (!std::isfinite(pixel[i][0])||!std::isfinite(pixel[i][1])) { valid=false; break; }
        }
        if (!valid) continue;
        for (std::size_t i=0;i<pixel.size();++i) {
            const auto& a=pixel[i];
            const auto& b=pixel[(i+1)%4];
            const auto& c=pixel[(i+2)%4];
            const double turn=(b[0]-a[0])*(c[1]-b[1])-(b[1]-a[1])*(c[0]-b[0]);
            // DX12 color raster uses clockwise fronts; y-up NDC/pixels has
            // a negative oriented area. For a convex quad both triangles
            // are kept by the current front face rule, regardless of diagonal.
            if (!std::isfinite(turn)||turn>=-1e-6) { valid=false; break; }
        }
        if (!valid) continue;
        const double area=ViewportArea(pixel,halfWidth,halfHeight);
        if (!std::isfinite(area)||area<=SilhouetteMarginPx*SilhouetteMarginPx||
            (count==out.walls.size()&&area<=rank.back())) continue;

        D3 normal=Cross(Difference(local[1],local[0]),Difference(local[2],local[0]));
        const double length=Length(normal);
        if (!std::isfinite(length)||length<=1e-9) continue;
        for (double& n:normal) n/=length;
        const double toEye=Dot(normal,Difference(center,local[0]));
        if (!std::isfinite(toEye)||std::abs(toEye)<=BehindWallMargin||
            std::abs(Dot(normal,Difference(local[3],local[0])))>1e-5) continue;
        if (toEye>0) for (double& n:normal) n=-n;

        ProjectedOpaqueWall candidate{};
        candidate.owners[0]=wall.ownerBlocks[0]; candidate.owners[1]=wall.ownerBlocks[1];
        if (!StorePlane({normal[0],normal[1],normal[2],-Dot(normal,local[0])-BehindWallMargin},candidate.planes[4])) continue;
        candidate.planes[5]=safeW;
        for (std::size_t i=0;i<pixel.size();++i) {
            const auto& a=pixel[i];
            const auto& b=pixel[(i+1)%4];
            const double dx=b[0]-a[0],dy=b[1]-a[1];
            const double edge=std::hypot(dx,dy);
            if (!std::isfinite(edge)||edge<=1e-6) { valid=false; break; }
            const double nx=dy/edge,ny=-dx/edge;
            const double d=-nx*a[0]-ny*a[1]-SilhouetteMarginPx;
            D4 plane{};
            // This is the normalized pixel inequality multiplied by positive
            // clip.w. Distinct viewport x/y scales preserve a true 6px margin.
            for (std::size_t k=0;k<4;++k)
                plane[k]=nx*halfWidth*clip[0][k]+ny*halfHeight*clip[1][k]+d*clip[3][k];
            if (!StorePlane(plane,candidate.planes[i])) { valid=false; break; }
        }
        if (!valid) continue;
        const std::size_t end=std::min(count,out.walls.size()-1);
        std::size_t position=end;
        while (position&&area>rank[position-1]) {
            out.walls[position]=out.walls[position-1];
            rank[position]=rank[position-1];
            --position;
        }
        out.walls[position]=candidate;
        rank[position]=area;
        if (count<out.walls.size()) ++count;
    }
    out.header[0]=static_cast<std::uint32_t>(count);
    return count!=0;
}
} // namespace IsekaiVirtualGeometry
