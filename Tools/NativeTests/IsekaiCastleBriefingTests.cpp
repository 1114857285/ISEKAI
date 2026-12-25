#include "../../IsekaiCastleBriefing.h"
#include "../../IsekaiHighridgeBriefing.h"
#include "../../IsekaiMistbankBriefing.h"
#include "../../IsekaiSiegeHighridgeWardRoute.h"

#include <cstdio>

static int CheckHighridge() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	using namespace IsekaiHighridgeBriefing;
	const auto covers=[](Bounds b,Point p) {
		return p.x>b.lower.x && p.x<b.upper.x && p.z>b.lower.z && p.z<b.upper.z;
	};
	std::array<unsigned,static_cast<std::size_t>(Region::CampSolid)+1u> counts{};
	bool inExtent=true;
	ForEachShape([&](Shape s) {
		++counts[static_cast<std::size_t>(s.kind)];
		inExtent&=s.bounds.lower.x>=kExtent.left && s.bounds.upper.x<=kExtent.right &&
			s.bounds.lower.z>=kExtent.south && s.bounds.upper.z<=kExtent.north;
	});
	const auto count=[&](Region r) { return counts[static_cast<std::size_t>(r)]; };
	if (!inExtent || count(Region::MasonryTarget)!=1 || count(Region::RoomFloor)!=8 ||
		count(Region::CourtStair)!=2 || count(Region::SideStair)!=2 || count(Region::AssaultLadder)!=2 ||
		count(Region::CampWalk)!=std::size(kHighridgeCampWalks) || count(Region::CampSolid)!=11 ||
		count(Region::ServiceWalk)!=std::size(IsekaiSiegeTestMaps::HighridgeRearServiceLinks)) return 10;
	const auto covered=[&](Point p,Region kind) {
		bool hit=false;
		ForEachShape([&](Shape s) { if (s.kind==kind) hit|=covers(s.bounds,p); });
		return hit;
	};
	for (Point p:std::array<Point,3>{{{-11.5f,0.f,kCampZ+4.58f},{11.78f,0.f,kCampZ},{0.f,0.f,kCampWalkWestRear.z}}})
		if (!covered(p,Region::CampWalk) || covered(p,Region::CampSolid)) return 27;
	for (const auto& leg:IsekaiSiegeTestMaps::HighridgeRearServiceLinks) {
		const Point p{(leg.a.x+leg.b.x)*.5f,0.f,(leg.a.z+leg.b.z)*.5f};
		if (!covered(p,Region::ServiceWalk) || covered(p,Region::RoomFloor) || covered(p,Region::RoomWall)) return 28;
	}
	if (covered({0,0,kNorthZ+.20f},Region::Curtain) || !covered({0,0,73},Region::Curtain) ||
		covered({kGateX,0,kFrontZ},Region::Curtain) || !covered({kBreachX,0,kFrontZ},Region::MasonryTarget)) return 11;
	for (const auto& room:kRooms)
		if (covered(room.door,Region::RoomWall)) return 12;
	if (covered(IsekaiCastleInterior::kHighridgeDutySouthDoor,Region::RoomWall) ||
		!covered({-27.f,0.f,kRooms[IsekaiCastleInterior::kDuty].inside.lower.z},Region::RoomWall)) return 26;
	if (covered(IsekaiCastleInterior::kHighridgeStoreNorthDoor,Region::RoomWall) ||
		!covered({26.f,0.f,kRooms[IsekaiCastleInterior::kStore].inside.upper.z},Region::RoomWall)) return 13;
	if (covered(IsekaiCastleInterior::kHighridgeKeepNorthDoor,Region::RoomWall) ||
		!covered({-2.5f,0.f,kRooms[IsekaiCastleInterior::kKeep].inside.upper.z},Region::RoomWall)) return 24;
	for (const auto& site:IsekaiSiegeCastleDetail::kSites)
		for (std::size_t i=0;i<site.doorCount;++i) {
			const auto door=site.doors[i];
			if (covered(IsekaiSiegeCastleDetail::DoorPoint(site,door,.20f),Region::RoomWall)) return 14;
		}
	for (const auto split:IsekaiSiegeHighridgeWard::kInteriorDivisions) {
		const Point doorway{split.axisX,0.f,(split.openingNorth+split.openingSouth)*.5f};
		if (!covered(doorway,Region::RoomFloor) || covered(doorway,Region::RoomWall) ||
			!covered({split.axisX,0.f,split.openingSouth-.20f},Region::RoomWall) ||
			!covered({split.axisX,0.f,split.openingNorth+.20f},Region::RoomWall)) return 29;
	}
	const auto markers=Markers();
	for (std::size_t i=0;i<2;++i) {
		const auto foot=IsekaiHighridgeSideStairs::Foot(i);
		const auto top=IsekaiHighridgeSideStairs::Deck(i);
		const auto mark=markers[i+4];
		if (mark.index!=5 || mark.world.x!=foot.x || mark.world.z!=foot.z ||
			!covered({(foot.x+top.x)*.5f,0.f,foot.z},Region::SideStair) ||
			!covered({StairAxisX(static_cast<unsigned>(i)+1u),0.f,kCourtStairFront+kCourtStairTread},Region::CourtStair)) return 15;
	}
	if (markers[6].index!=6 || !covered(markers[6].world,Region::RoomFloor)) return 16;
	if (markers[7].index!=7 || !OnHighridgeDefenseArcDeck(markers[7].world) ||
		!covered(markers[7].world,Region::Curtain)) return 25;
	if (LayoutBriefing(850,338,448,kExtent,kMinimumHeight).Ready()) return 17;
	for (const float width:{560.f,845.f,1240.f}) {
		const auto card=LayoutBriefing(width,338,470,kExtent,kMinimumHeight);
		if (!card.Ready() || kLegendTitleHeight+6.f*kLegendRowHeight>card.notes.h) return 18;
		const auto project=[&](Point a) { return ProjectBriefing(card.map,a,kExtent); };
		for (const auto split:IsekaiSiegeHighridgeWard::kInteriorDivisions) {
			const auto nearSide=project({split.axisX,0.f,split.openingSouth});
			const auto farSide=project({split.axisX,0.f,split.openingNorth});
			if (nearSide.y-farSide.y<2.f) return 30;
		}
		const auto fits=[&](BriefingPoint p,float padding) {
			return p.x-padding>=card.map.x && p.x+padding<=card.map.x+card.map.w &&
				p.y-padding>=card.map.y && p.y+padding<=card.map.y+card.map.h;
		};
		const auto n=project(kNorthLabel),a=project(kRulerStart),b=project(kRulerEnd);
		if (!fits(n,6.f) || !fits(b,4.f) || !fits({(a.x+b.x)*.5f,a.y-8.5f},14.f)) return 19;
		const auto origin=project({0,0,0}),north=project({0,0,20});
		if (std::abs((b.x-a.x)-(origin.y-north.y))>.001f) return 20;
		for (std::size_t i=0;i<markers.size();++i) {
			auto p=project(markers[i].world);
			p.x+=markers[i].offset.x; p.y+=markers[i].offset.y;
			if (!fits(p,6.f)) return 21;
			for (std::size_t j=0;j<i;++j) {
				auto q=project(markers[j].world);
				q.x+=markers[j].offset.x; q.y+=markers[j].offset.y;
				if (std::abs(p.x-q.x)<12.f && std::abs(p.y-q.y)<12.f) return 22;
			}
		}
		for (const auto side:{Side::Attackers,Side::Defenders})
			if (!fits(project(BriefingSideEntry(side,true)),7.f)) return 23;
	}
	return 0;
}

static int CheckMistbank() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiMistbankBriefing;
	using namespace IsekaiSiegeTestMaps;
	const auto covered=[](Point point,Region kind) {
		bool hit=false;
		ForEachShape([&](Shape s) {
			const auto& b=s.bounds;
			if (s.kind==kind && point.x>b.lower.x && point.x<b.upper.x &&
				point.z>b.lower.z && point.z<b.upper.z) hit=true;
		});
		return hit;
	};
	unsigned houses=0,rooms=0;
	bool inExtent=true;
	ForEachShape([&](Shape s) {
		const auto& b=s.bounds;
		inExtent&=kExtent.left<=b.lower.x && b.lower.x<b.upper.x && b.upper.x<=kExtent.right &&
			kExtent.south<=b.lower.z && b.lower.z<b.upper.z && b.upper.z<=kExtent.north;
		houses+=s.kind==Region::Parcel;
		rooms+=s.kind==Region::RoomFloor;
	});
	unsigned expectedHouses=0;
	for (const auto& parcel:CityParcels) expectedHouses+=parcel.count;
	if (!inExtent || houses!=expectedHouses || rooms!=kRooms.size()+IsekaiMistbankWard::kBuildings.size()) return 41;
	for (std::size_t i=1;i<std::size(CityWalls);++i) {
		const auto a=CityWalls[i-1],b=CityWalls[i];
		if (!covered({(a.x+b.x)*.5f,0.f,(a.z+b.z)*.5f},Region::Curtain)) return 42;
	}
	if (covered({0.f,0.f,40.f},Region::Curtain) ||
		covered({kGateX,0.f,kFrontZ},Region::Curtain) ||
		!covered({kBreachX,0.f,kFrontZ},Region::MasonryTarget)) return 43;
	const auto roadsMatch=[&](const auto& roads,Region kind) {
		for (const auto& r:roads)
			if ((r.a.x!=r.b.x && r.a.z!=r.b.z) || !covered({(r.a.x+r.b.x)*.5f,0.f,(r.a.z+r.b.z)*.5f},kind)) return false;
		return true;
	};
	if (!roadsMatch(CityRoads,Region::Road) || !roadsMatch(MistbankWardLinks,Region::DoorApproach)) return 44;
	for (const auto& building:IsekaiMistbankWard::kBuildings) {
		const auto& site=building.shell;
		if (!covered(RoomCenter(site),Region::RoomFloor) || covered(RoomCenter(site),Region::Parcel)) return 45;
		for (unsigned i=0;i<site.doorCount;++i) {
			const auto& door=site.doors[i];
			const auto inside=IsekaiSiegeCastleDetail::DoorPoint(site,door,.20f);
			const auto outside=IsekaiSiegeCastleDetail::DoorPoint(site,door,-.20f);
			if (covered(inside,Region::RoomWall) || !covered(inside,Region::RoomFloor) ||
				!covered(outside,Region::DoorApproach)) return 46;
		}
	}
	for (const auto& stair:IsekaiMistbankRampart::kAccess)
		if (!covered({stair.stairX,0.f,IsekaiMistbankRampart::kStairFootZ-1.f},Region::Stair) ||
			!covered(IsekaiMistbankRampart::Pickup(stair),Region::Supply)) return 47;
	if (!covered(IsekaiMistbankRampart::kBatteryService,Region::Battery)) return 48;

	const auto within=[](BriefingRect b,BriefingRect frame) {
		constexpr float epsilon=.001f;
		return b.x>=frame.x-epsilon && b.y>=frame.y-epsilon && b.w>0 && b.h>0 &&
			b.x+b.w<=frame.x+frame.w+epsilon && b.y+b.h<=frame.y+frame.h+epsilon;
	};
	const auto overlap=[](BriefingRect a,BriefingRect b) {
		return a.x+a.w>b.x && b.x+b.w>a.x && a.y+a.h>b.y && b.y+b.h>a.y;
	};
	for (const auto viewport:std::array<BriefingPoint,5>{{{640,590},{960,540},{1280,720},{1920,1080},{2560,1600}}}) {
		const float panelW=(std::min)(viewport.x*.88f,1240.f),panelH=(std::min)(viewport.y*.88f,760.f);
		const float top=234.f+(std::clamp)(panelH-368.f,62.f,104.f),bottom=panelH-116.f;
		const auto layout=LayoutBriefing(panelW,top,bottom,kExtent,kMinimumHeight);
		for (bool defending:{false,true}) for (unsigned language=0;language<3;++language) {
			// Run the actual menu rectangle/label composition with an inert
			// collector. This asserts layout, not rendered font coverage.
			const auto local=[&](const char* zh,const char* en,const char* ja) {
				return std::string(language==0 ? zh : language==1 ? en : ja);
			};
			unsigned fills=0,labels=0,notes=0,scale=0,north=0,side=0,errors=0;
			std::array<BriefingRect,13> symbols{};
			unsigned symbolCount=0;
			const auto eligible=BriefingRect{30.f,top,panelW-60.f,bottom-top};
			const auto mode=Draw(panelW,top,bottom,defending,local,
				[&](BriefingRect b,Ink) { ++fills; if (!within(b,eligible)) ++errors; },
				[&](BriefingRect b,const std::string& s,Ink,float,bool symbol) {
					++labels;
					if (s.empty() || !within(b,eligible)) ++errors;
					if (s=="100 m") ++scale;
					if (s=="N") ++north;
					if (s==(defending ? "D" : "A")) ++side;
					if (symbol) {
						if (!within(b,layout.map) || symbolCount>=symbols.size()) ++errors;
						else symbols[symbolCount++]=b;
					} else if (layout.Ready()) {
						++notes;
						if (!within(b,layout.notes)) ++errors;
					}
				});
			if (errors) return 49;
			if (layout.Ready()) {
				if (mode!=Detail::Overview || fills<=houses || notes!=7 || scale!=1 || north!=1 || side!=1 ||
					symbolCount!=Markers().size()+3) return 50;
				for (unsigned i=0;i<symbolCount;++i)
					for (unsigned j=0;j<i;++j)
						if (overlap(symbols[i],symbols[j])) return 51;
				const auto a=ProjectBriefing(layout.map,kScaleStart,kExtent);
				const auto b=ProjectBriefing(layout.map,kScaleEnd,kExtent);
				const auto c=ProjectBriefing(layout.map,{kScaleStart.x,0.f,kScaleStart.z+100.f},kExtent);
				if (std::fabs((b.x-a.x)-(a.y-c.y))>.001f) return 52;
			} else if (mode!=Detail::TextOnly || labels!=1 || fills) return 53;
		}
	}
	return 0;
}

int main() {
	using namespace IsekaiCastleBattle;
	using namespace IsekaiCastleMap;
	const auto compact=LayoutBriefing(848,312,412);
	const auto normal=LayoutBriefing(1126.4f,312,517.6f);
	const auto full=LayoutBriefing(1240,312,644);
	if (compact.Ready() || LayoutBriefing(535,312,644).Ready()) return 1;
	for (const auto& card:{normal,full,LayoutBriefing(560,312,424)}) {
		if (!card.Ready() || card.map.y+card.map.h>=card.frame.y+card.frame.h ||
			card.map.x+card.map.w>=card.notes.x || card.notes.x+card.notes.w>=card.frame.x+card.frame.w) return 2;
		const auto within=[&](Point point) {
			const auto xy=ProjectBriefing(card.map,point);
			return xy.x>=card.map.x+7.f && xy.x<=card.map.x+card.map.w-7.f &&
				xy.y>=card.map.y+7.f && xy.y<=card.map.y+card.map.h-7.f;
		};
		for (const auto point:kBriefingRoutes) if (!within(point)) return 3;
		for (const auto& supply:kWallSupplySites) if (!within(supply.bin.base)) return 4;
		const auto a=BriefingSideEntry(Side::Attackers),d=BriefingSideEntry(Side::Defenders);
		if (!within(a) || !within(d) || a.z>=kFrontOuterZ || d.z<=kFrontInnerZ) return 5;
		if (ProjectBriefing(card.map,d).y>=ProjectBriefing(card.map,a).y) return 6;
		const auto west=ProjectBriefing(card.map,kBriefingRoutes[2]),east=ProjectBriefing(card.map,kBriefingRoutes[3]);
		if (!(west.x<east.x && kBriefingRoutes[2].x<kGateX && kGateX<kBriefingRoutes[3].x)) return 7;
	}
	const auto highridge=CheckHighridge();
	if (highridge) { std::fprintf(stderr,"Highridge briefing check failed: %d\n",highridge); return highridge; }
	const auto mistbank=CheckMistbank();
	if (mistbank) { std::fprintf(stderr,"Mistbank briefing check failed: %d\n",mistbank); return mistbank; }
	std::puts("Siege briefing: original, Highridge and Mistbank source layouts, three-language draw geometry, city streets and door apertures.");
}
