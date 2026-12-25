#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

// Bottom-origin upright capsules. Only the horizontal motor is constrained:
// ground, stairs, gravity and launch height remain owned by the existing motor.
namespace CharacterBodyContact {
struct Point { float x, y, z; };
struct Body { Point start, end; float radius, height; uint32_t id; };
struct Contact { float nx = 0, nz = 0, correction = 0; };
// Pair resolution holds the physics scene fixed until it finishes. Keep the
// exact start and most recent endpoint for one actor in one fixed-step
// invocation; never reuse across an actor, step, pose, or geometry change.
struct ContactSupportMemo {
	static bool Same(Point a,Point b) { return a.x==b.x && a.y==b.y && a.z==b.z; }
	template<class Read>
	bool Sample(Point p,bool atStart,Read&& read,bool* reused=nullptr) {
		if (start_.known && Same(start_.p,p)) { if(reused) *reused=true; return start_.supported; }
		if (recent_.known && Same(recent_.p,p)) {
			if(atStart) start_=recent_;
			if(reused) *reused=true;
			return recent_.supported;
		}
		if(reused) *reused=false;
		const bool supported=read(p);
		(atStart ? start_ : recent_)={p,supported,true};
		return supported;
	}
private:
	struct Entry { Point p{}; bool supported=false, known=false; };
	Entry start_{}, recent_{};
};
// The X sweep already establishes ordinal candidates. In Z, a linear
// relative sweep stays separated if both endpoints are beyond the same
// side of the summed max radius. Use the live corrected endpoints, and keep
// rounding-boundary and non-finite cases in the original narrow phase.
inline bool SweptZMayTouch(const Body& a,const Body& b) {
    const float start=a.start.z-b.start.z, end=a.end.z-b.end.z;
    const float radius=a.radius+b.radius;
    if (!std::isfinite(start) || !std::isfinite(end) || !std::isfinite(radius) || radius<=0.f) return true;
    const float pad=(std::abs(start)+std::abs(end)+radius+1.f)*8.f*std::numeric_limits<float>::epsilon();
    const float limit=radius+pad;
    return !((start>limit && end>limit) || (start<-limit && end<-limit));
}
inline float SideRadius(const Body& a, const Body& b, float ay, float by) {
    const float vertical = (std::max)({0.f, ay+a.radius-(by+b.height-b.radius),
                                         by+b.radius-(ay+a.height-a.radius)});
    const float r = a.radius+b.radius;
    return std::sqrt((std::max)(0.f, (r-vertical)*(r+vertical)));
}
inline float Depth(const Body& a, const Body& b) {
    return (std::max)(0.f, SideRadius(a,b,a.end.y,b.end.y)-std::hypot(a.end.x-b.end.x,a.end.z-b.end.z));
}
inline Contact Detect(const Body& a, const Body& b) {
    const float endR = SideRadius(a,b,a.end.y,b.end.y);
    if (!(endR > 0)) return {};
    const float sx=a.start.x-b.start.x, sz=a.start.z-b.start.z;
    const float x=a.end.x-b.end.x, z=a.end.z-b.end.z;
    const float ex=x-sx, ez=z-sz;
    const float len=std::hypot(x,z), startLen=std::hypot(sx,sz);
    // Swept spine distance is piecewise quadratic. Split exactly where the
    // vertical segments begin/end overlapping. Test the full chord, not just
    // a side swap or final penetration (a glancing dash can miss both tests).
    const float dy=a.start.y-b.start.y, vy=(a.end.y-b.end.y)-dy;
    const float lower=a.height-a.radius-b.radius, upper=b.height-b.radius-a.radius;
    const float gap0=(std::max)({0.f,dy-upper,-dy-lower});
    const float sum=a.radius+b.radius;
    if (ex*ex+ez*ez>1e-10f && startLen*startLen+gap0*gap0>=sum*sum-1e-6f) {
        float cuts[4]={0,1}; int count=2;
        if (std::abs(vy)>1e-7f) {
            for(float edge : {-lower,upper}) {
                const float t=(edge-dy)/vy;
                if(t>0 && t<1) cuts[count++]=t;
            }
            std::sort(cuts,cuts+count);
        }
        for (int i=0;i+1<count;++i) {
            const float t0=cuts[i],t1=cuts[i+1], midY=dy+(t0+t1)*0.5f*vy;
            const float g=midY>upper ? dy-upper : midY<-lower ? dy+lower : 0.f;
            const float dg=(midY>upper || midY<-lower) ? vy : 0.f;
            const double ox=sx+t0*ex, oz=sz+t0*ez, og=g+t0*dg;
            const double aa=double(ex)*ex+double(ez)*ez+double(dg)*dg;
            const double inward=-(ox*ex+oz*ez+og*dg);
            if (inward<=0) continue;
            const double cc=ox*ox+oz*oz+og*og-double(sum)*sum;
            const double disc=inward*inward-aa*cc;
            if(disc<=0) continue; // tangent touch does not require any correction
            const double dt=(std::max)(0.0,cc/(inward+std::sqrt(disc))); // stable near zero
            if(dt>t1-t0) continue;
            const float t=t0+static_cast<float>(dt), ix=sx+t*ex, iz=sz+t*ez, norm=std::hypot(ix,iz);
            if (norm<=1e-5f) break; // vertical encounter, no lateral normal
            const float nx=ix/norm, nz=iz/norm;
            return {nx,nz,(std::max)(0.f,endR-x*nx-z*nz)};
        }
    } else if (startLen>1e-5f && sx*x+sz*z<0.f) {
        // Already intersecting at the start: do not resolve from the opposite
        // side of the same body after another inward step.
        const float nx=sx/startLen,nz=sz/startLen;
        return {nx,nz,(std::max)(0.f,endR-x*nx-z*nz)};
    }
    if (len>=endR) return {};
    if (len>1e-5f) return {x/len,z/len,endR-len};
    if (startLen>1e-5f) return {sx/startLen,sz/startLen,endR};
    // Exact coincident spawns: stable and antisymmetric, independent of order.
    return {a.id<b.id ? 1.f : -1.f,0.f,endR};
}
// Physics callbacks may decline part of a correction (a wall, another support
// edge). Give the unconsumed share to the free participant rather than pushing
// its neighbour into scenery. Never spend more than this pair's penetration.
template<class Move>
inline void Separate(Body& a, Body& b, Contact c, Move&& move) {
    if (!(c.correction>0.0001f)) return;
    const float wa=b.radius*b.radius, wb=a.radius*a.radius;
    const float share=c.correction*wa/(wa+wb);
    const float first=move(a,c.nx,c.nz,share);
    const float second=move(b,-c.nx,-c.nz,(std::max)(0.f,c.correction-first));
    const float remaining=c.correction-first-second;
    if (remaining>0.0001f && first>=share-0.0001f) move(a,c.nx,c.nz,remaining);
}
}
