#pragma once

#include "IsekaiVirtualGeometryReceiverTypes.h"

#include <DirectXMath.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace IsekaiVirtualGeometry {
namespace ReceiverFootprintDetail {

using Vec2 = std::array<double,2>;
using Vec3 = std::array<double,3>;
using Plane = std::array<double,4>;
using Matrix = std::array<Plane,4>;
constexpr double RoundoffScale=32.0*std::numeric_limits<float>::epsilon();
constexpr double ReceiverRoundoffMeters=0.02;
constexpr double ShadowKernelRadiusTexels=6.0;

inline bool Read(const DirectX::XMFLOAT4X4& source,Matrix& out) noexcept {
    for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j) {
        out[i][j]=source.m[i][j];
        if (!std::isfinite(out[i][j])) return false;
    }
    return true;
}

inline bool Affine(const Matrix& a) noexcept {
    return a[0][3]==0.0&&a[1][3]==0.0&&a[2][3]==0.0&&a[3][3]==1.0;
}

inline Matrix Multiply(const Matrix& a,const Matrix& b) noexcept {
    Matrix out{};
    for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j) for (unsigned k=0;k<4;++k)
        out[i][j]+=a[i][k]*b[k][j];
    return out;
}

inline Plane Pull(const Matrix& map,const Plane& p) noexcept {
    Plane out{};
    for (unsigned i=0;i<4;++i) for (unsigned j=0;j<4;++j) out[i]+=map[i][j]*p[j];
    return out;
}

inline Vec3 Cross(const Vec3& a,const Vec3& b) noexcept {
    return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};
}

inline double Dot(const Vec3& a,const Vec3& b) noexcept {
    return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
}

inline double Length(const Vec3& a) noexcept {
    return std::hypot(a[0],a[1],a[2]);
}

inline bool InvertLight(const Matrix& light,Matrix& inverse) noexcept {
    if (!Affine(light)) return false; // elimination assumes affine light clip coordinates
    const Vec3 a{light[0][0],light[0][1],light[0][2]}, b{light[1][0],light[1][1],light[1][2]},
        c{light[2][0],light[2][1],light[2][2]}, origin{light[3][0],light[3][1],light[3][2]};
    const std::array<Vec3,3> columns{Cross(b,c),Cross(c,a),Cross(a,b)};
    const double det=Dot(a,columns[0]),scale=Length(a)*Length(b)*Length(c);
    if (!std::isfinite(det)||!std::isfinite(scale)||scale<=0.0||std::abs(det)<=1e-8*scale) return false;
    inverse={};inverse[3][3]=1.0;
    for (unsigned j=0;j<3;++j) {
        for (unsigned i=0;i<3;++i) inverse[i][j]=columns[j][i]/det;
        inverse[3][j]=-Dot(origin,columns[j])/det;
    }
    return true;
}

inline double Eval(const Plane& p,const Vec2& point) noexcept {
    return p[0]*point[0]+p[1]*point[1]+p[3];
}

// Clip the shadow raster square only to identify useful constraint lines.
// The eventual caster predicates are the original analytic halfspaces, not
// a reconstruction from this floating-point polygon.
inline bool ClipFootprint(const std::array<Plane,32>& candidates,unsigned candidateCount,
    std::array<Vec2,40>& polygon,unsigned& points) noexcept {
    polygon[0]={-1,-1};polygon[1]={1,-1};polygon[2]={1,1};polygon[3]={-1,1};
    points=4;
    std::array<Vec2,40> next{};
    for (unsigned edge=0;edge<candidateCount;++edge) {
        const auto& p=candidates[edge];
        unsigned used=0;
        Vec2 a=polygon[points-1];
        double da=Eval(p,a);
        for (unsigned i=0;i<points;++i) {
            const auto& b=polygon[i];
            const double db=Eval(p,b);
            if ((da>=0)!=(db>=0)) {
                if (used==next.size()) return false;
                const double t=da/(da-db);
                next[used++]={a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1])};
            }
            if (db>=0) {
                if (used==next.size()) return false;
                next[used++]=b;
            }
            da=db;a=b;
        }
        if (used<3) return false; // Never encode the entire slice as reject.
        std::copy_n(next.begin(),used,polygon.begin());points=used;
    }
    double area=0.0;
    for (unsigned i=0;i<points;++i) {
        const auto& a=polygon[i];const auto& b=polygon[(i+1)%points];
        area+=a[0]*b[1]-a[1]*b[0];
    }
    return std::isfinite(area)&&area>1e-10;
}

inline bool BuildSlice(const Matrix& model,const Matrix& worldClip,const Matrix& light,double normalOffset,
    double shadowTexel,std::array<std::array<float,4>,ReceiverCullConstants::PlaneLimit>& kept,unsigned& count) noexcept {
    Matrix inverse{};
    if (!InvertLight(light,inverse)) return false;

    // The actual light volume bounds world coordinate magnitudes used by the
    // shaders. Widen the proof for world-space float math at large origins.
    Vec3 absWorld{};
    for (unsigned j=0;j<3;++j) for (unsigned i=0;i<4;++i) absWorld[j]+=std::abs(inverse[i][j]);
    const double worldExtent=std::max({absWorld[0],absWorld[1],absWorld[2]});
    const double worldPad=normalOffset+ReceiverRoundoffMeters+RoundoffScale*(1.0+worldExtent);
    const auto clipError=[&](unsigned axis) noexcept {
        return RoundoffScale*(1.0+std::abs(light[3][axis])+absWorld[0]*std::abs(light[0][axis])+
            absWorld[1]*std::abs(light[1][axis])+absWorld[2]*std::abs(light[2][axis]));
    };
    const double depthSlack=clipError(2);
    const double padding=2.0*ShadowKernelRadiusTexels*shadowTexel+std::max(clipError(0),clipError(1));
    if (!std::isfinite(worldPad)||!std::isfinite(depthSlack)||!std::isfinite(padding)||depthSlack>0.01||padding>0.1)
        return false;

    constexpr std::array<Plane,6> CameraPlanes{{{1,0,0,1},{-1,0,0,1},{0,1,0,1},{0,-1,0,1},{0,0,1,0},{0,0,-1,1}}};
    std::array<Plane,8> constraints{};
    constraints[0]={0,0,1,depthSlack};constraints[1]={0,0,-1,1.0+depthSlack};
    for (unsigned j=0;j<CameraPlanes.size();++j) {
        auto world=Pull(worldClip,CameraPlanes[j]);
        const double len=std::hypot(world[0],world[1],world[2]);
        if (!std::isfinite(len)||len<=1e-12) return false;
        for (double& coefficient:world) coefficient/=len;
        world[3]+=worldPad;
        auto p=Pull(inverse,world);
        for (double coefficient:p) if (!std::isfinite(coefficient)) return false;
        constraints[j+2]=p;
    }

    std::array<Plane,32> candidates{};
    unsigned candidateCount=0;
    const auto emit=[&](Plane p) noexcept {
        // Eliminated terms should be zero; keeping their maximum possible
        // over the receiver Z interval can only enlarge the retained XY area.
        p[3]+=std::max(-depthSlack*p[2],(1.0+depthSlack)*p[2]);
        const double len=std::hypot(p[0],p[1]);
        if (!std::isfinite(len)||len<=1e-10) return;
        p={p[0]/len,p[1]/len,0.0,p[3]/len};
        const double xySupport=std::abs(p[0])+std::abs(p[1]);
        p[3]+=padding*xySupport+1e-8;
        if (std::isfinite(p[3])&&p[3]<xySupport&&candidateCount<candidates.size()) candidates[candidateCount++]=p;
    };
    // Pair positive / negative coefficients to eliminate receiver Z. This
    // is a sample-center constraint only; caster depth is never evaluated.
    for (const auto& a:constraints) {
        if (std::abs(a[2])<=1e-10) emit(a);
        else if (a[2]>0) for (const auto& b:constraints) if (b[2]<-1e-10) {
            Plane p{};
            for (unsigned j=0;j<4;++j) p[j]=a[2]*b[j]-b[2]*a[j];
            emit(p);
        }
    }
    if (!candidateCount) return false;
    std::array<Vec2,40> polygon{};
    unsigned points=0;
    if (!ClipFootprint(candidates,candidateCount,polygon,points)) return false;

    // Keep lines that form polygon edges. If a view exceeds the budget,
    // prioritize lines that cut most deeply into the shadow-map square.
    // Dropping any candidate only keeps more draw work.
    std::array<unsigned,32> order{};
    unsigned active=0;
    for (unsigned j=0;j<candidateCount;++j) {
        unsigned touches=0;
        for (unsigned i=0;i<points;++i) if (std::abs(Eval(candidates[j],polygon[i]))<=1e-7) ++touches;
        if (touches>=2) order[active++]=j;
    }
    if (active>kept.size()) {
        const auto cut=[&](unsigned i) noexcept {
            const auto& p=candidates[i];return std::abs(p[0])+std::abs(p[1])-p[3];
        };
        std::sort(order.begin(),order.begin()+active,[&](unsigned a,unsigned b) noexcept {
            const auto x=cut(a),y=cut(b);return x!=y?x>y:a<b;
        });
        active=static_cast<unsigned>(kept.size());
    }
    const auto modelLight=Multiply(model,light);
    for (unsigned i=0;i<active;++i) {
        auto p=Pull(modelLight,candidates[order[i]]);
        const double length=std::hypot(p[0],p[1],p[2]);
        if (!std::isfinite(length)||length<=1e-12) continue;
        bool valid=true;
        std::array<float,4> row{};
        for (unsigned j=0;j<4;++j) {
            const double value=p[j]/length;
            if (!std::isfinite(value)||std::abs(value)>1e8) {valid=false;break;}
            row[j]=static_cast<float>(value);
        }
        if (!valid) continue;
        row[3]=std::nextafter(row[3],(std::numeric_limits<float>::infinity)());
        kept[count++]=row;
    }
    return count!=0;
}
} // namespace ReceiverFootprintDetail

// Builds additional caster filters, never the normal cascade frusta. Only
// the mid and far views opt in, and each independently keeps its normal
// coverage when a camera or light matrix cannot be proved valid.
inline bool BuildReceiverFootprint(const DirectX::XMFLOAT4X4& model,const DirectX::XMFLOAT4X4& view,
    const DirectX::XMFLOAT4X4& projection,const DirectX::XMFLOAT4X4* sun,std::uint32_t cascades,
    float receiverOffset,float shadowTexel,ReceiverCullConstants& out) noexcept {
    using namespace ReceiverFootprintDetail;
    out={};
    if (!sun||cascades!=3||!std::isfinite(receiverOffset)||receiverOffset<0.0f||
        !std::isfinite(shadowTexel)||shadowTexel<=0.0f||shadowTexel>=0.01f) return false;
    Matrix m{},v{},p{};
    if (!Read(model,m)||!Read(view,v)||!Read(projection,p)||!Affine(m)||!Affine(v)) return false;
    const auto worldClip=Multiply(v,p);
    for (unsigned index=1;index<cascades;++index) {
        Matrix light{};
        unsigned count=0;
        if (Read(sun[index],light)&&BuildSlice(m,worldClip,light,receiverOffset,shadowTexel,out.planes[index],count))
            out.counts[index]=count;
    }
    return out.counts[1]!=0||out.counts[2]!=0;
}
} // namespace IsekaiVirtualGeometry
