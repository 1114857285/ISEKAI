#pragma once

#include "IsekaiCastleBriefing.h"
#include "IsekaiCastleRoomArchitecture.h"
#include "IsekaiMistbankRampart.h"

#include <string>

namespace IsekaiMistbankBriefing {
using namespace IsekaiCastleMap;
using IsekaiCastleBattle::BriefingExtent;
using IsekaiCastleBattle::BriefingPoint;

inline constexpr BriefingExtent kExtent{-210.f,210.f,-85.f,336.f};
inline constexpr float kMinimumHeight=132.f,kTitleHeight=24.f,kRowHeight=15.f;
inline constexpr Point kNorth{180.f,0.f,310.f};
inline constexpr Point kScaleStart{88.f,0.f,-58.f},kScaleEnd{188.f,0.f,-58.f};

enum class Region { Road, DoorApproach, Curtain, MasonryTarget, Parcel, RoomFloor, RoomWall, Stair, Supply, Battery };
struct Shape { Region kind; Bounds bounds; };

// These road lists are axis-aligned in the city descriptor. A diagonal input
// must not become a false rectangular walkable area on the briefing.
inline constexpr Bounds RoadStrip(IsekaiSiegeTestMaps::Road r) {
	const auto dx=r.a.x==r.b.x ? r.width*.5f : 0.f;
	const auto dz=r.a.z==r.b.z ? r.width*.5f : 0.f;
	return {{(std::min)(r.a.x,r.b.x)-dx,0.f,(std::min)(r.a.z,r.b.z)-dz},
		{(std::max)(r.a.x,r.b.x)+dx,0.f,(std::max)(r.a.z,r.b.z)+dz}};
}

template<class Emit>
void ForEachShape(Emit&& emit) {
	using namespace IsekaiSiegeTestMaps;
	for (auto r:CityRoads) emit(Shape{Region::Road,RoadStrip(r)});
	for (auto r:MistbankWardLinks) emit(Shape{Region::DoorApproach,RoadStrip(r)});
	for (std::size_t i=0;i<std::size(CityParcels);++i)
		for (unsigned house=0;house<CityParcels[i].count;++house) {
			const auto p=ParcelHouse(CityParcels[i],static_cast<unsigned>(i),house);
			emit(Shape{Region::Parcel,{{p.x-p.width*.5f,0.f,p.z-p.depth*.5f},
				{p.x+p.width*.5f,0.f,p.z+p.depth*.5f}}});
		}
	// Match the native shared south wall. Do not draw the overhead lintel as
	// blocking the ground gate or restore the old small fort's inner curtain.
	for (const std::size_t i:{0u,1u,8u}) emit(Shape{Region::Curtain,kCurtainSolids[i]});
	for (std::size_t i=1;i<std::size(CityWalls);++i) {
		const auto a=CurtainCorner(CityWalls[i-1],false),b=CurtainCorner(CityWalls[i],false);
		emit(Shape{Region::Curtain,{{(std::min)(a.lower.x,b.lower.x),0.f,(std::min)(a.lower.z,b.lower.z)},
			{(std::max)(a.upper.x,b.upper.x),0.f,(std::max)(a.upper.z,b.upper.z)}}});
	}
	emit(Shape{Region::MasonryTarget,kBreachBay});
	for (std::size_t i=0;i<kRooms.size();++i) {
		emit(Shape{Region::RoomFloor,kRooms[i].inside});
		const auto shell=IsekaiCastleRoomArchitecture::Describe(i,false);
		for (std::size_t j=0;j<shell.count;++j) {
			const auto& part=shell.parts[j];
			if (part.kind==IsekaiCastleRoomArchitecture::Kind::Stone && part.bounds.lower.y<=0.f)
				emit(Shape{Region::RoomWall,IsekaiCastleRoomArchitecture::At(shell.anchor,part.bounds)});
		}
	}
	for (const auto& building:IsekaiMistbankWard::kBuildings) {
		const auto& site=building.shell;
		emit(Shape{Region::RoomFloor,{{site.left,0.f,site.south},{site.right,0.f,site.north}}});
		IsekaiSiegeCastleDetail::ForEachWall(site,[&](auto,unsigned,const Bounds& wall) {
			if (wall.lower.y<site.floor) emit(Shape{Region::RoomWall,wall});
		});
		IsekaiMistbankWard::ForEachFurnishing(building.use,[&](const auto& part) {
			if (part.kind==IsekaiMistbankWard::FurnishingKind::Partition)
				emit(Shape{Region::RoomWall,{{part.left,0.f,part.south},{part.right,0.f,part.north}}});
		});
	}
	for (const auto& stair:IsekaiMistbankRampart::kAccess) {
		emit(Shape{Region::Stair,IsekaiMistbankRampart::StairFootprint(stair)});
		emit(Shape{Region::Supply,IsekaiMistbankRampart::SupplyDeck(stair)});
	}
	emit(Shape{Region::Battery,IsekaiMistbankRampart::kBatteryDeck});
}

struct Marker { Point world; unsigned number; BriefingPoint offset; };
inline constexpr Point RoomCenter(const IsekaiSiegeCastleDetail::Site& b) {
	return {(b.left+b.right)*.5f,b.floor,(b.south+b.north)*.5f};
}
inline constexpr std::array<Marker,10> Markers() {
	using namespace IsekaiMistbankRampart;
	return {{{{0.f,0.f,kCampZ},1,{-26,-3}},
		{IsekaiCastleBattle::kBriefingRoutes[0],2,{11,5}},
		{{kAccess[0].stairX,0.f,kStairFootZ},3,{-12,-11}},
		{{kAccess[1].stairX,0.f,kStairFootZ},3,{12,-11}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[0].shell),4,{-10,-9}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[1].shell),4,{14,4}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[2].shell),4,{-14,0}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[3].shell),5,{8,3}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[4].shell),5,{0,0}},
		{RoomCenter(IsekaiMistbankWard::kBuildings[5].shell),5,{0,0}}}};
}

template<class Text>
auto Legend(bool defending,Text&& text) {
	return std::array{
		defending ? text("1 攻方营地 · 器械从此推进", "1 SIEGE CAMP · ENGINES ADVANCE FROM HERE", "1 攻撃側の野営地・兵器の出発点") :
			text("1 南营地 · 随攻城器械推进", "1 SOUTH CAMP · ADVANCE WITH THE ENGINES", "1 南の野営地・兵器と進む"),
		text("2 正门、西破口、双梯 · 开通后可走", "2 GATE, WEST BREACH, LADDERS · WHEN OPEN", "2 正門・西の破口・両梯子・開通後に通行"),
		defending ? text("3 双侧长阶 · 墙顶箭箱与守城台", "3 WALL STAIRS · ARROW STORES AND BATTERY", "3 両側の長階段・城壁の矢箱と投石台") :
			text("3 双侧长阶 · 墙头可下到街道", "3 TWO WALL STAIRS · DOWN TO THE STREETS", "3 両側の長階段・城壁から通りへ"),
		text("4 货检屋、市场厅、布坊 · 均可穿过", "4 TOLL, MARKET, TEXTILE · ALL PASSABLE", "4 検査所・市場・織物工房・通り抜け可"),
		text("5 北横街 · 粮仓、市政厅、值更所", "5 NORTH STREET · GRANARY, HALL, WATCH", "5 北横街・穀倉・市庁舎・詰所"),
		text("实心街坊为外观；编号不是占点目标", "PLAIN BLOCKS ARE FACADES · NO CAPTURE POINTS", "無印の街区は外観のみ・番号は占領目標ではない")};
}

struct Ink { float r,g,b,a=1.f; };
enum class Detail { Hidden, TextOnly, Overview };

inline constexpr Ink ColorFor(Region region) {
	switch (region) {
	case Region::Road: return {.48f,.43f,.33f};
	case Region::DoorApproach: return {.65f,.53f,.35f};
	case Region::Curtain: return {.68f,.65f,.54f};
	case Region::MasonryTarget: return {.77f,.43f,.29f};
	case Region::Parcel: return {.34f,.32f,.26f};
	case Region::RoomFloor: return {.84f,.68f,.40f};
	case Region::RoomWall: return {.51f,.35f,.20f};
	case Region::Stair: return {.54f,.83f,.72f};
	case Region::Supply: return {.38f,.65f,.51f};
	case Region::Battery: return {.81f,.56f,.36f};
	}
	return {};
}

// The UI supplies only the existing rectangle/text drawing operations, so
// the actual menu draw geometry can also be checked without a device or game.
template<class Text,class Fill,class Label>
Detail Draw(float panelW,float top,float bottom,bool defending,Text&& text,Fill&& fill,Label&& label) {
	using namespace IsekaiCastleBattle;
	constexpr Ink frame{.22f,.19f,.16f}, paper{.12f,.15f,.14f}, textInk{.94f,.89f,.72f}, route{1.f,.76f,.36f};
	const auto side=defending ? Ink{.50f,.92f,.76f} : Ink{1.f,.62f,.40f};
	const auto card=LayoutBriefing(panelW,top,bottom,kExtent,kMinimumHeight);
	if (!card.Ready()) {
		if (!(std::isfinite(panelW) && std::isfinite(top) && std::isfinite(bottom) &&
			panelW>=300.f && bottom-top>=20.f)) return Detail::Hidden;
		label(BriefingRect{32.f,top,panelW-64.f,20.f},
			text("雾堤城：南门、双侧长阶、市集、北横街",
				"MISTBANK: SOUTH GATE, TWO WALL STAIRS, MARKET, NORTH STREET",
				"霧堤市：南門・両側の長階段・市場・北横街"),textInk,.59f,false);
		return Detail::TextOnly;
	}
	fill(card.frame,frame);
	fill(card.map,paper);
	const auto project=[&](Point p) -> BriefingPoint { return ProjectBriefing(card.map,p,kExtent); };
	ForEachShape([&](Shape shape) {
		const auto& b=shape.bounds;
		const auto a=project({b.lower.x,0.f,b.upper.z}), c=project({b.upper.x,0.f,b.lower.z});
		fill(BriefingRect{a.x,a.y,c.x-a.x,c.y-a.y},ColorFor(shape.kind));
	});
	for (const auto& point:kBriefingRoutes) {
		const auto at=project(point);
		fill(BriefingRect{at.x-.9f,at.y-.9f,1.8f,1.8f},route);
	}
	for (const auto& site:IsekaiMistbankRampart::kAccess) {
		const auto p=project(IsekaiMistbankRampart::Pickup(site));
		fill(BriefingRect{p.x-1.15f,p.y-1.15f,2.3f,2.3f},ColorFor(Region::Stair));
	}
	const BriefingPoint n=project(kNorth);
	const BriefingPoint a=project(kScaleStart);
	const BriefingPoint b=project(kScaleEnd);
	label(BriefingRect{n.x-6.f,n.y-6.f,12.f,12.f},"N",textInk,.85f,true);
	fill(BriefingRect{a.x,a.y,b.x-a.x,1.35f},textInk);
	for (const auto p:{a,b}) fill(BriefingRect{p.x,p.y-2.f,1.35f,4.f},textInk);
	label(BriefingRect{(a.x+b.x)*.5f-18.f,a.y-14.f,36.f,12.f},"100 m",textInk,.77f,true);
	for (const auto& marker:Markers()) {
		const auto at=project(marker.world);
		const BriefingPoint badge{at.x+marker.offset.x,at.y+marker.offset.y};
		if (marker.offset.x!=0.f)
			fill(BriefingRect{(std::min)(badge.x,at.x),at.y-.4f,std::fabs(badge.x-at.x),.8f},route);
		if (marker.offset.y!=0.f)
			fill(BriefingRect{badge.x-.4f,(std::min)(badge.y,at.y),.8f,std::fabs(badge.y-at.y)},route);
		fill(BriefingRect{at.x-1.5f,at.y-1.5f,3.f,3.f},route);
		const BriefingRect box{badge.x-6.f,badge.y-6.f,12.f,12.f};
		fill(box,paper);
		label(box,std::to_string(marker.number),route,.92f,true);
	}
	const BriefingPoint spawn=project(BriefingSideEntry(defending ? Side::Defenders : Side::Attackers));
	const BriefingRect spawnTag{spawn.x-5.f,spawn.y-5.f,10.f,10.f};
	fill(spawnTag,paper);
	label(spawnTag,defending ? "D" : "A",side,.86f,true);
	const auto title=defending ? text("雾堤城全图 · D 守方起点","MISTBANK CITY · D DEFENDER START","霧堤市全図・D 守備側の開始点") :
		text("雾堤城全图 · A 攻方起点","MISTBANK CITY · A ATTACKER START","霧堤市全図・A 攻撃側の開始点");
	label(BriefingRect{card.notes.x,card.notes.y,card.notes.w,kTitleHeight},title,side,.65f,false);
	const auto legend=Legend(defending,text);
	for (std::size_t row=0;row<legend.size();++row)
		label(BriefingRect{card.notes.x,card.notes.y+kTitleHeight+static_cast<float>(row)*kRowHeight,
			card.notes.w,kRowHeight},legend[row],textInk,.58f,false);
	return Detail::Overview;
}
}
