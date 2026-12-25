#include "../../IsekaiCastleLadderApronRoute.h"
#include "../../IsekaiCastleWorkMarch.h"
#include "../../IsekaiCastleBattlements.h"
#include "../../IsekaiCastleBowCover.h"
#include "../../IsekaiHighridgeLadderShelter.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>

namespace {
using namespace IsekaiCastleMap;
unsigned checks=0,failures=0;
#define CHECK(cond) do { ++checks; if (!(cond)) { ++failures; std::printf("Field screen line %d: %s\n",__LINE__,#cond); } } while (false)

bool Hits(Point from,Point to,const Bounds& part) {
	float nearT=0.f,farT=1.f;
	const auto axis=[&](float a,float b,float lo,float hi) {
		if (a==b) return a>=lo && a<=hi;
		float first=(lo-a)/(b-a),last=(hi-a)/(b-a);
		if (first>last) std::swap(first,last);
		nearT=(std::max)(nearT,first); farT=(std::min)(farT,last);
		return nearT<=farT;
	};
	return axis(from.x,to.x,part.lower.x,part.upper.x) && axis(from.y,to.y,part.lower.y,part.upper.y) &&
		axis(from.z,to.z,part.lower.z,part.upper.z);
}

void CheckScreen(const FieldScreen& screen,bool highridge=false) {
	const auto footprint=FieldScreenFootprint(screen);
	const auto base=FieldScreenBase(screen);
	CHECK(std::fabs((footprint.upper.x-footprint.lower.x)-2.60f)<.001f);
	CHECK(std::fabs((footprint.upper.y-base.y)-2.14f)<.001f);
	CHECK(std::fabs((footprint.upper.z-footprint.lower.z)-1.00f)<.001f);
	unsigned parts=0;
	ForEachFieldScreenSolid(screen,[&](bool panel,unsigned,const Bounds& bounds) {
		++parts;
		CHECK(bounds.lower.x>=footprint.lower.x && bounds.upper.x<=footprint.upper.x);
		CHECK(bounds.lower.y>=footprint.lower.y && bounds.upper.y<=footprint.upper.y);
		CHECK(bounds.lower.z>=footprint.lower.z && bounds.upper.z<=footprint.upper.z);
		for (float z:{bounds.lower.z,bounds.upper.z}) {
			CHECK(bounds.lower.y<=SampleTerrainTriangle(bounds.lower.x,z));
			CHECK(SampleTerrainTriangle(bounds.upper.x,z)<=bounds.upper.y);
		}
		if (panel) CHECK(std::fabs(bounds.upper.z-bounds.lower.z-kFieldScreenFaceDepthMeters)<.001f);
	});
	CHECK(parts==5);
	const Point actor{base.x,base.y,base.z+1.14f}, start{base.x,base.y+5.2f,base.z+21.2f};
	const Point velocity{0.f,-.5f,-24.f};
	FieldScreenFlightEstimate flight{};
	CHECK(ForecastFieldScreenFlight(base,actor,start,velocity,9.81f,flight));
	CHECK(flight.secondsToActor>.80f && flight.secondsToActor < .86f);
	CHECK(flight.secondsToBoard>flight.secondsToActor && flight.throughBoard.y>base.y+.80f);
	CHECK(!ForecastFieldScreenFlight(base,{actor.x,actor.y,base.z-1.3f},start,velocity,9.81f,flight));
	CHECK(!ForecastFieldScreenFlight(base,{actor.x+1.8f,actor.y,actor.z},start,velocity,9.81f,flight));
	CHECK(!ForecastFieldScreenFlight(base,actor,{start.x,start.y,start.z-13.f},velocity,9.81f,flight));
	CHECK(!ForecastFieldScreenFlight(base,actor,{start.x,start.y+4.f,start.z},velocity,9.81f,flight));
	CHECK(!ForecastFieldScreenFlight(base,actor,start,{0,-.5f,24},9.81f,flight));
	CHECK(!ForecastFieldScreenFlight(base,actor,start,{(std::numeric_limits<float>::quiet_NaN)(),-.5f,-24.f},9.81f,flight));
	for (const auto& shot:FieldScreenShotWitness(screen)) {
		unsigned panel=0,foot=0;
		ForEachFieldScreenSolid(screen,[&](bool face,unsigned,const Bounds& b) {
			if (Hits(shot.from,shot.to,b)) ++(face ? panel : foot);
		});
		CHECK(panel==(shot.panel ? 1u : 0u));
		CHECK(!foot);
	}
	constexpr float pad=LadderApronRoute::Clearance;
	for (int side:{-1,1}) {
		const auto ends=FieldScreenBypass(screen,side);
		CHECK(!GatePathHits(ends[0],ends[1],footprint,pad));
		CHECK(!GatePathHits(ends[1],ends[0],footprint,pad));
	}
	for (const auto& slot:IsekaiCastleBattle::BuildRoster(IsekaiCastleBattle::Side::Attackers)) {
		const auto feet=SpawnFeet(slot);
		CHECK(!GatePathHits(feet,feet,footprint,pad));
	}
	for (float lane:{kGateRam.origin.x,kClimbingRoutes[0].foot.x,kClimbingRoutes[1].foot.x}) {
		// Preserve chassis, workers alongside it, and ordinary collision skin.
		const Point from{lane,0,-55.f},to{lane,0,-4.f};
		CHECK(!GatePathHits(from,to,footprint,2.4f));
	}
	const float rear=screen.z-2.f,front=screen.z+2.f;
	Point from{screen.x,SampleTerrainTriangle(screen.x,rear),rear};
	const Point to{screen.x,SampleTerrainTriangle(screen.x,front),front};
	CHECK(GatePathHits(from,to,footprint,pad)); // ensure this actually tests a detour
	LadderApronRoute::Obstacles blocks{};
	blocks[2]=kGateArc.Footprint(); blocks[3]=kGateRam.Footprint(); AppendFieldScreens(blocks,highridge);
	LadderApronRoute route(blocks);
	LadderApronRoute::RoutePlan plan;
	bool reached=false;
	for (unsigned step=0;step<8;++step) {
		const auto p=route.Next(from,to,&plan);
		CHECK(p.has_value());
		if (!p) break;
		for (const auto& box:blocks) if (box) CHECK(!GatePathHits(from,*p,*box,pad));
		if (p->x==to.x && p->z==to.z) { reached=true; break; }
		from=*p;
	}
	CHECK(reached);
}

void CheckHighridgeHandoff() {
	LadderApronRoute::Obstacles blocks{};
	AppendFieldScreens(blocks,true);
	CHECK(FieldScreenCount(true)==4 && FieldScreenCount(false)==2);
	CHECK(&FieldScreenSite(0)==&kFieldScreens[0] && &FieldScreenSite(1)==&kFieldScreens[1]);
	constexpr float pad=LadderApronRoute::Clearance;
	for (std::size_t wing=0;wing<kHighridgeFootScreens.size();++wing) {
		const auto& screen=kHighridgeFootScreens[wing];
		const auto& climb=kClimbingRoutes[wing];
		const auto sign=wing==0u ? -1.f : 1.f;
		const auto seat=FieldScreenShelter(screen);
		const float x=climb.foot.x+sign*(kLadderCrewX+.86f),z=climb.staging.z+1.75f;
		const Point stagingSide{x,SampleTerrainTriangle(x,z),z};
		CHECK(seat.z>kFieldScreens[wing].z && seat.z<climb.staging.z);
		CHECK(std::fabs(seat.y-kCourtY)<.004f && std::fabs(stagingSide.y-kCourtY)<.004f);
		for (float y:{FieldScreenBase(screen).y+1.f,FieldScreenBase(screen).y+kFieldScreenHeightMeters+.25f}) {
			bool wall=false;
			ForEachFieldScreenSolid(screen,[&](bool panel,unsigned,const Bounds& b) {
				if (panel && Hits({seat.x,y,screen.z+1.5f},{seat.x,y,seat.z},b)) wall=true;
			});
			CHECK(wall==(y<FieldScreenBase(screen).y+kFieldScreenHeightMeters));
		}
		const auto chassis=MarchPose(climb.foot.x,screen.z,kLadderTrack);
		CHECK(chassis.has_value());
		if (!chassis) continue;
		const auto live=MarchHull(chassis->feet,chassis->pitch,
			{0,kLadderCarryHalfY,kLadderCarryCenterZ},{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ});
		blocks[wing]=ReserveLadderMarchLane(live,chassis->feet,climb.foot);
		CHECK(!GatePathHits({climb.foot.x,kCourtY,kLadderCampZ},climb.foot,FieldScreenFootprint(screen),
			kLadderCrewX+.34f+pad));
		LadderApronRoute router(blocks);
		for (const auto start:{seat,stagingSide}) {
			Point next=start;
			const auto finish=start.z==seat.z ? stagingSide : seat;
			unsigned n=0;
			while (n++<8 && (next.x!=finish.x || next.z!=finish.z)) {
				const auto step=router.Next(next,finish);
				CHECK(step.has_value());
				if (!step) break;
				for(const auto& bounds:blocks) if(bounds) CHECK(!GatePathHits(next,*step,*bounds,pad));
				next=*step;
			}
			CHECK(next.x==finish.x && next.z==finish.z);
		}
	}
	AppendFieldScreens(blocks,false);
	CHECK(blocks[4] && blocks[5] && !blocks[6] && !blocks[7]);
}

void CheckQueueShelter() {
	using namespace IsekaiHighridgeLadderShelter;
	using namespace IsekaiCastleBattle;
	const Actor a{30u,5u},b{31u,5u},replacement{30u,6u};
	Seat seat;
	CHECK(!seat.Allows({}));
	CHECK(seat.Allows(a) && seat.Allows(b));
	seat.Refresh(a);
	seat.Refresh(b);
	seat.EndStep();
	CHECK(seat.Allows(a) && !seat.Allows(b) && !seat.Allows(replacement));
	CHECK(CanOffer(true,false,true));
	CHECK(!CanOffer(true,true,true)); // promotion skips cover even without entry access
	CHECK(!CanOffer(false,false,true));
	CHECK(!CanOffer(true,false,false));
	seat.EndStep(); // promoted, lost footing, threat expired or found a new route
	CHECK(seat.Allows(b) && seat.Allows(replacement));
	seat.Refresh(b);
	seat.EndStep();
	CHECK(!seat.Allows(a));
	seat.Refresh(b);
	seat.EndStep();
	CHECK(seat.Allows(b));
	LadderBowThreats threats;
	CHECK(!threats.ForPost(0).Valid());
	threats.Observe(a);
	CHECK(threats.ForPost(0)==a);
	threats.Advance(7.f);
	CHECK(!threats.ForPost(0).Valid());

	LadderApronRoute::Obstacles blocks{};
	blocks[2]=kGateArc.Footprint(); blocks[3]=kGateRam.Footprint(); AppendFieldScreens(blocks,true);
	LadderApronRoute route(blocks);
	for (std::size_t wing=0;wing<2;++wing) {
		const auto& screen=kHighridgeFootScreens[wing];
		const auto point=FieldScreenShelter(screen);
		const auto panel=std::string(screen.id)+".Panel.";
		CHECK(Covers(screen,true,true,panel+"0"));
		CHECK(Covers(screen,true,true,panel+"1"));
		CHECK(Covers(screen,true,true,panel+"2"));
		CHECK(!Covers(screen,false,true,panel+"1"));
		CHECK(!Covers(screen,true,false,panel+"1"));
		CHECK(!Covers(screen,true,true,panel+"10"));
		CHECK(!Covers(screen,true,true,std::string(screen.id)+".Foot.0"));
		CHECK(!Covers(screen,true,true,std::string(kHighridgeFootScreens[wing^1u].id)+".Panel.1"));
		CHECK(InLocalQueue(wing,point) && !InLocalQueue(wing^1u,point));
		CHECK(!InLocalQueue(wing,{point.x,point.y,kLadderCampZ}));
		CHECK(!InLocalQueue(wing,{point.x,point.y,kFrontOuterZ}));
		unsigned eligible=0;
		const auto anchor=LadderQueueAnchor(kClimbingRoutes[wing],true);
		for (unsigned n=0;n<48;++n) {
			const auto p=LadderQueueTarget(anchor,n,0.f,true);
			if (!InLocalQueue(wing,p)) continue;
			const auto go=route.Next(p,point);
			const auto back=route.Next(point,p);
			if (go && back) ++eligible;
		}
		CHECK(eligible>1); // a real queue can feed this location, not just a probe
		unsigned clearArcherLines=0;
		for (const auto& slot:BuildRoster(Side::Defenders)) {
			if (slot.role!=Role::Archer || slot.zone!=(wing==0 ? Zone::West : Zone::East)) continue;
			auto from=SpawnFeet(slot); from.y+=1.25f; // current battle bow launch height
			const auto to=Torso(point);
			bool panelHit=false, other=false;
			ForEachFieldScreenSolid(screen,[&](bool face,unsigned,const Bounds& box) { panelHit|=face && Hits(from,to,box); });
			ForEachFrontBattlement([&](BattlementPart,std::size_t,unsigned,const Bounds& box) { other|=Hits(from,to,box); });
			for (const auto& box:kCurtainSolids) other|=Hits(from,to,box);
			clearArcherLines+=panelHit && !other;
		}
		CHECK(clearArcherLines>0); // wall geometry cannot make cover orders dead code
	}
}
}

int main() {
	for (const auto& screen:kFieldScreens) CheckScreen(screen);
	for (const auto& screen:kHighridgeFootScreens) CheckScreen(screen,true);
	CheckHighridgeHandoff();
	CheckQueueShelter();
	std::printf("Castle field screens: %u/%u authored checks passed.\n",checks-failures,checks);
	return failures ? 1 : 0;
}
