#include "../../IsekaiCastleCamp.h"
#include "../../IsekaiCastleFieldCover.h"
#include "../../IsekaiCastleCinderDeployment.h"
#include "../../IsekaiSiegeTestMaps.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

using namespace IsekaiCastleMap;

static bool Intersects(Bounds a, Bounds b) {
	return a.lower.x < b.upper.x && b.lower.x < a.upper.x &&
		a.lower.y < b.upper.y && b.lower.y < a.upper.y &&
		a.lower.z < b.upper.z && b.lower.z < a.upper.z;
}

static bool HighridgeCampWalks(float radius,float height) {
	using IsekaiSiegeTestMaps::Map;
	using IsekaiSiegeTestMaps::TriangleHeight;
	const auto terrain=[](float x,float z){ return TriangleHeight(Map::Castle,x,z); };
	const auto terrainTrack=[](float x,float z){ return IsekaiSiegeTestMaps::Weights(Map::Castle,x,z).compactedTrack; };
	const auto bakedTrack=[&](float x,float z) {
		const float x0=std::floor(x/kFieldSpacing)*kFieldSpacing, z0=std::floor(z/kFieldSpacing)*kFieldSpacing;
		const float u=(x-x0)/kFieldSpacing, v=(z-z0)/kFieldSpacing;
		// Independent barycentric check on the baked 00-to-11 triangles.
		const float a=terrainTrack(x0,z0), b=terrainTrack(x0+kFieldSpacing,z0+kFieldSpacing);
		return u>=v ? (1.f-u)*a+v*b+(u-v)*terrainTrack(x0+kFieldSpacing,z0) :
			(1.f-v)*a+u*b+(v-u)*terrainTrack(x0,z0+kFieldSpacing);
	};
	const auto roster=IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers);
	const auto boxAt=[](Point p,float r,float h){return Bounds{{p.x-r,p.y,p.z-r},{p.x+r,p.y+h,p.z+r}};};
	const auto inWorkTrack=[](Bounds box) {
		// Flat-plan envelopes of the named carrier hulls; support/drive continue
		// to use the original authored track and live collision at runtime.
		for (const auto& work:std::array<Bounds,4>{{
			{{kRamLaneX-kRamBodyHalfWidth,-20,kRamCampZ+kRamTrack.rearZ},{kRamLaneX+kRamBodyHalfWidth,20,-3.f}},
			{{kCinderTrackX-1.20f,-20,kCinderCampZ+kCinderTrack.rearZ},{kCinderTrackX+1.20f,20,-3.f}},
			{{kClimbingRoutes[0].foot.x-kLadderCarryHalfX,-20,kLadderCampZ+kLadderCarryCenterZ-kLadderCarryHalfZ},
			 {kClimbingRoutes[0].foot.x+kLadderCarryHalfX,20,-5.f}},
			{{kClimbingRoutes[1].foot.x-kLadderCarryHalfX,-20,kLadderCampZ+kLadderCarryCenterZ-kLadderCarryHalfZ},
			 {kClimbingRoutes[1].foot.x+kLadderCarryHalfX,20,-5.f}}
		}}) if (Intersects(box,work)) return true;
		return false;
	};
	for (const auto& part:kHighridgeCampSupplySolids) {
		const auto b=CampSolidBounds(part);
		if (inWorkTrack(b)) { std::fprintf(stderr,"camp work track: %s\n",part.name); return false; }
		for (float x:{b.lower.x,b.upper.x}) for(float z:{b.lower.z,b.upper.z}) {
			const float embed=terrain(x,z)-b.lower.y;
			if (embed<-.01f || embed>.36f || b.upper.y<=terrain(x,z)+.80f) {
				std::fprintf(stderr,"camp part footing: %s at %.3f,%.3f embed %.3f m\n",part.name,x,z,embed); return false;
			}
		}
		for (const auto& slot:roster) if (slot.side==IsekaiCastleBattle::Side::Attackers &&
			Intersects(b,boxAt(SpawnFeet(slot,true),radius,height))) {
			std::fprintf(stderr,"camp part in spawn: %s\n",part.name); return false;
		}
	}
	unsigned checked=0;
	float paintedMinimum=1.f;
	for (const auto& leg:kHighridgeCampWalks) {
		const float dx=leg.to.x-leg.from.x,dz=leg.to.z-leg.from.z,length=std::hypot(dx,dz);
		const unsigned steps=static_cast<unsigned>(std::ceil(length/.14f));
		for (float offset:{radius-leg.width*.5f,0.f,leg.width*.5f-radius}) {
			float y0=0.f;
			for (unsigned i=0;i<=steps;++i) {
				const float t=static_cast<float>(i)/steps;
				const float x=Blend(leg.from.x,leg.to.x,t)+offset*dz/length;
				const float z=Blend(leg.from.z,leg.to.z,t)-offset*dx/length;
				const float y=terrain(x,z);
				const auto body=boxAt({x,y,z},radius,height);
				if (!InField(x,z) || !std::isfinite(y) || (i && std::fabs(y-y0)>.28f*(length/steps)) || inWorkTrack(body)) {
					std::fprintf(stderr,"Highridge camp invalid pass at %.3f,%.3f,%.3f\n",x,y,z); return false;
				}
				const auto obstructed=[&](const auto& parts) {
					for (const auto& part:parts) if (Intersects(body,CampSolidBounds(part))) {
						std::fprintf(stderr,"camp walk hits %s at %.3f,%.3f\n",part.name,x,z); return true;
					}
					return false;
				};
				if (obstructed(kCampSolids) || obstructed(kHighridgeCampSupplySolids)) return false;
				for (const auto& slot:roster) if (slot.side==IsekaiCastleBattle::Side::Attackers &&
					Intersects(body,boxAt(SpawnFeet(slot,true),radius,height))) {
					std::fprintf(stderr,"camp walk crosses spawn at %.3f,%.3f\n",x,z); return false;
				}
				if (offset==0.f) paintedMinimum=std::min(paintedMinimum,bakedTrack(x,z));
				y0=y;
				++checked;
			}
		}
	}
	if (paintedMinimum<.40f) { std::fprintf(stderr,"camp path baked earth %.3f\n",paintedMinimum); return false; }
	const auto shelf=CampSolidBounds(kHighridgeCampSupplySolids[4]);
	if (!Intersects(shelf,boxAt({-12.8f,terrain(-12.8f,-61.1f),-61.1f},radius,height))) return false;
	std::printf("Highridge camp: %u 1.80m lane samples, min baked earth %.3f, posts and rack, four separate work routes\n",checked,paintedMinimum);
	return true;
}

int main() {
	constexpr float radius=.375f, height=1.80f;
	const auto camp=CampBase();
	for (const auto& part:kCampSolids) {
		const auto box=CampSolidBounds(part);
		if (!InField(box.lower.x,box.lower.z) || !InField(box.upper.x,box.upper.z)) return 1;
		if (part.local.lower.y<0.f && (std::fabs(SampleTerrainTriangle(box.lower.x,box.lower.z)-camp.y)>.05f ||
			std::fabs(SampleTerrainTriangle(box.upper.x,box.upper.z)-camp.y)>.05f)) return 2;
		// Deployment and all three machine centreline lanes remain independent.
		for (const auto x:{kRamLaneX,kClimbingRoutes[0].foot.x,kClimbingRoutes[1].foot.x})
			if (box.lower.x<x+2.f && box.upper.x>x-2.f) return 3;
		for (const auto& slot:IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers)) {
			const auto feet=SpawnFeet(slot);
			if (Intersects(box,{{feet.x-radius,feet.y,feet.z-radius},{feet.x+radius,feet.y+height,feet.z+radius}})) return 4;
		}
	}
	// Directly test approaches through both ends of the open shed, without
	// allowing an invisible whole-building proxy to fill its clear centre.
	for (const auto x:{11.24f,11.64f,12.55f}) for (int step=-36;step<=36;++step) {
		const float z=camp.z+static_cast<float>(step)*.08f;
		const float y=SampleTerrainTriangle(x,z);
		if (std::fabs(y-camp.y)>.05f) return 5;
		for (const auto& part:kCampSolids)
			if (Intersects(CampSolidBounds(part),{{x-radius,y,z-radius},{x+radius,y+height,z+radius}})) return 6;
	}
	const Bounds sealed{{-11.5f-radius,camp.y,camp.z+1.68f-radius},
		{-11.5f+radius,camp.y+height,camp.z+1.68f+radius}};
	if (!Intersects(CampSolidBounds(kCampSolids.front()),sealed)) return 7;
	if (!HighridgeCampWalks(radius,height)) return 8;
	std::puts("Cloudbreak camp: isolated authored checks for supported parts, unchanged deployment, shed passage and blocked store.");
}
