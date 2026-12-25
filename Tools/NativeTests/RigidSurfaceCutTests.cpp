#include "../../RigidSurfaceCutClip.h"
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using namespace RigidSurfaceCut;
using Point = DirectX::XMFLOAT3;
using Face = std::array<Point, 3>;
void Check(bool valid, const char* message) {
	if (!valid) { std::cerr << message << '\n'; std::exit(1); }
}

double KeptFraction(const Face& face, const std::vector<Box>& boxes, size_t& triangles) {
	std::vector<Weights> result{{7,7}};
	if (!ClipTriangle(face, boxes, result)) {
		Check(result.empty(), "no-op retained stale data");
		++triangles;
		return 1;
	}
	Check(result.size() % 3 == 0, "incomplete triangle");
	triangles += result.size() / 3;
	for (auto p : result)
		Check(p.u >= -1e-9 && p.v >= -1e-9 && p.u + p.v <= 1.000000001, "outside source triangle");
	double kept = 0;
	for (size_t i = 0; i < result.size(); i += 3) {
		const auto a=result[i], b=result[i+1], c=result[i+2];
		const auto area = (b.u-a.u)*(c.v-a.v) - (b.v-a.v)*(c.u-a.u);
		Check(area > 0, "reversed winding or zero-area fragment");
		kept += area;
		// A point strictly inside each surviving triangle cannot be in
		// the interior of any removed volume.
		const double u = (a.u + b.u + c.u)/3, v = (a.v + b.v + c.v)/3;
		const auto mix = [u,v](double x,double y,double z) { return x+(y-x)*u+(z-x)*v; };
		const auto x=mix(face[0].x,face[1].x,face[2].x);
		const auto y=mix(face[0].y,face[1].y,face[2].y);
		const auto z=mix(face[0].z,face[1].z,face[2].z);
		for (const auto& box : boxes)
			Check(!(x > box.lower.x+1e-8 && x < box.upper.x-1e-8 &&
				y > box.lower.y+1e-8 && y < box.upper.y-1e-8 &&
				z > box.lower.z+1e-8 && z < box.upper.z-1e-8), "fragment in a hole");
	}
	return kept;
}

size_t CheckPanel(std::vector<Box> boxes, double expected, bool side = false) {
	std::array<Point,4> p{{{8118,2,-3},{8122,2,-3},{8122,6,-3},{8118,6,-3}}};
	if (side) {
		for (auto& point : p) std::swap(point.x,point.z);
		for (auto& box : boxes) {
			std::swap(box.lower.x,box.lower.z);
			std::swap(box.upper.x,box.upper.z);
		}
	}
	size_t triangles = 0;
	const auto a = KeptFraction({p[0],p[1],p[2]}, boxes, triangles);
	const auto b = KeptFraction({p[0],p[2],p[3]}, boxes, triangles);
	Check(std::abs((a+b)*8 - expected) < 1e-8, "incorrect retained surface area");
	return triangles;
}
}

int main() {
	using namespace RigidSurfaceCut;
	const Box inner{{8119,3,-4},{8121,5,-2}};
	const Box upper{{8120,4,-3},{8122,6,-2}};
	Check(CheckPanel({},16)==2, "empty plan");
	Check(CheckPanel({{{8119,3,-2},{8121,5,-1}}},16)==2, "another wall was cut");
	Check(CheckPanel({{{8122,2,-4},{8124,6,-2}}},16)==2, "edge touch split the face");
	Check(CheckPanel({{{8118,2,-4},{8122,6,-3}}},0)==0, "coplanar full removal");
	CheckPanel({{{8119,3,-4},{8119,5,-2}},
		{{std::numeric_limits<float>::quiet_NaN(),3,-4},{8121,5,-2}}},16);
	const auto count = CheckPanel({inner},12);
	Check(CheckPanel(std::vector<Box>(256,inner),12)==count, "duplicate cuts fragmented the mesh");
	CheckPanel({inner,upper},9);
	CheckPanel({upper,inner},9,true);
	// A sloped triangle exercises Z-plane intersection and an interior
	// region with no original vertices inside the cutter.
	size_t triangles = 0;
	const Face ramp{{{0,0,0},{4,0,4},{0,4,0}}};
	Check(std::abs(KeptFraction(ramp,{{{-1,-1,1},{5,5,2}}},triangles)-.6875)<1e-9,
		"inclined slab area");
	// Compare the triangle result with an independent 8x8 area oracle.
	unsigned seed = 0x2f34a95u;
	const auto next = [&]() { seed=seed*1664525u+1013904223u; return seed>>29; };
	for (unsigned trial=0;trial<128;++trial) {
		bool removed[8][8]{};
		std::vector<Box> cuts;
		double remaining = 16;
		for (unsigned i=0;i<12;++i) {
			const unsigned x=next(), y=next();
			const unsigned right=(std::min)(8u,x+1u+next()%3u), top=(std::min)(8u,y+1u+next()%3u);
			cuts.push_back({{8118.f+x*.5f,2.f+y*.5f,-4},{8118.f+right*.5f,2.f+top*.5f,-2}});
			for (unsigned a=x;a<right;++a) for (unsigned b=y;b<top;++b)
				if (!removed[a][b]) { removed[a][b]=true; remaining-=.25; }
		}
		CheckPanel(cuts,remaining);
		std::reverse(cuts.begin(),cuts.end());
		CheckPanel(cuts,remaining,true);
	}
	std::cout << "RigidSurfaceCut: clipped area, winding, overlap, reset and 128 panel pairs passed\n";
}
