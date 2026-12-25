#pragma once

#include "IsekaiCastleMapLayout.h"

#include <algorithm>
#include <optional>

namespace IsekaiCastleMap {
struct LadderBeam { Point a,b; float width,depth; bool rail; };
struct LadderBeamContact { float distance; Point point,normal; };
inline Point LadderArtAdd(Point a,Point b) { return {a.x+b.x,a.y+b.y,a.z+b.z}; }
inline Point LadderArtDelta(Point a,Point b) { return {a.x-b.x,a.y-b.y,a.z-b.z}; }
inline Point LadderArtScale(Point p,float s) { return {p.x*s,p.y*s,p.z*s}; }
inline float LadderArtDot(Point a,Point b) { return a.x*b.x+a.y*b.y+a.z*b.z; }
inline bool FiniteLadderArt(Point p) { return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z); }
inline Point LadderArtTipDelta(unsigned lane,float raise) {
	const auto& path=kClimbingRoutes[lane];
	const float y=path.crest.y-path.foot.y,z=path.crest.z-path.foot.z,len=std::hypot(y,z);
	const float theta=std::atan2(y,-z)*raise;
	return {0,len*std::sin(theta),-len*std::cos(theta)};
}

inline Point RaisedLadderRailAim(unsigned lane,Point foot,float raise,int rail,bool upper) {
	const auto base=LadderArtAdd(foot,{rail<0 ? -1.11f : rail>0 ? 1.11f : 0.f,.17f,.15f});
	return LadderArtAdd(base,LadderArtScale(LadderArtTipDelta(lane,raise),upper ? .97f : .43f));
}

// Exact dimensions/axes of the existing rendered beams, not a full ladder
// rectangle. Used by rendering and a non-solid, siege-only hit sample.
template<class Visit>
void VisitLadderTimber(unsigned lane,Point foot,float raise,Visit&& visit) {
	const auto root=LadderArtAdd(foot,{0,.17f,.15f}),tip=LadderArtTipDelta(lane,raise);
	for (float x : {-1.11f,0.f,1.11f}) {
		const auto a=LadderArtAdd(root,{x,0,0});
		visit(LadderBeam{a,LadderArtAdd(a,tip),.11f,.16f,true});
	}
	for (unsigned i=1;i<=15;++i) {
		const auto p=LadderArtAdd(root,LadderArtScale(tip,static_cast<float>(i)/16.f));
		visit(LadderBeam{LadderArtAdd(p,{-1.12f,0,0}),LadderArtAdd(p,{1.12f,0,0}),.075f,.11f,false});
	}
}

inline std::optional<LadderBeamContact> TraceRaisedLadderTimber(unsigned lane,Point foot,float raise,Point origin,
	Point direction,float maxMeters) {
	if (lane>=kClimbingRoutes.size() || !(raise>0.f && raise<=1.f) || !(maxMeters>0.f) ||
		!std::isfinite(maxMeters) || !FiniteLadderArt(foot) || !FiniteLadderArt(origin) || !FiniteLadderArt(direction)) return {};
	const float norm=LadderArtDot(direction,direction);
	if (!(norm>.999f && norm<1.001f)) return {}; // centimetres remain world metres
	// Cheap rejection before visiting the 18 real beams (two ladders max).
	const Point end=LadderArtAdd(origin,LadderArtScale(direction,maxMeters));
	const auto outside=[](float a,float b,float middle,float half) {
		return (a<middle-half && b<middle-half) || (a>middle+half && b>middle+half);
	};
	if (outside(origin.x,end.x,foot.x,1.30f) || outside(origin.y,end.y,foot.y+3.5f,4.f) ||
		outside(origin.z,end.z,foot.z,7.25f)) return {};
	std::optional<LadderBeamContact> best;
	VisitLadderTimber(lane,foot,raise,[&](const LadderBeam& beam) {
		const auto span=LadderArtDelta(beam.b,beam.a);
		const float length=std::sqrt(LadderArtDot(span,span));
		if (length<.001f) return;
		const auto along=LadderArtScale(span,1.f/length);
		const std::array<Point,3> axes{beam.rail ? Point{1,0,0} : Point{0,-1,0},along,
			beam.rail ? Point{0,-along.z,along.y} : Point{0,0,1}};
		const std::array<float,3> half{beam.width*.5f,length*.5f,beam.depth*.5f};
		const auto from=LadderArtDelta(origin,LadderArtScale(LadderArtAdd(beam.a,beam.b),.5f));
		float enter=0.f,leave=best ? best->distance : maxMeters;
		Point normal{};
		for (unsigned j=0;j<axes.size();++j) {
			const float start=LadderArtDot(from,axes[j]),rate=LadderArtDot(direction,axes[j]);
			if (std::fabs(rate)<1.e-6f) { if (std::fabs(start)>half[j]) return; continue; }
			const float a=(-half[j]-start)/rate,b=(half[j]-start)/rate;
			const float low=(std::min)(a,b);
			if (low>enter) { enter=low; normal=LadderArtScale(axes[j],rate<0.f ? 1.f : -1.f); }
			leave=(std::min)(leave,(std::max)(a,b));
			if (leave<enter) return;
		}
		if (enter<=1.e-5f || (best && enter>=best->distance)) return; // never damage from inside a beam
		best=LadderBeamContact{enter,LadderArtAdd(origin,LadderArtScale(direction,enter)),normal};
	});
	return best;
}

}
