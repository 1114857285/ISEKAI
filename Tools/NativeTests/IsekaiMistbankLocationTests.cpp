#include "../../IsekaiCastleBattleHud.h"
#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiMistbankLocation.h"

#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace IsekaiMistbankLocation;

static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank location:%d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while (false)

int main() {
	using namespace IsekaiCastleMap;
	using IsekaiSiegeTestMaps::Map;
	const auto scene=Geometry::Describe(Map::City);
	const auto root=[&](std::string_view key) {
		const auto found=std::find_if(scene.primitives.begin(),scene.primitives.end(),[&](const auto& part){return part.name==key;});
		CHECK(found!=scene.primitives.end() && found->colliderRole==PhysicsColliderRole::Ground);
		return Observation{{found->position.x-kWorldOriginX,found->position.y+found->scale.y*.5f,
			found->position.z-kWorldOriginZ},found->position.y+found->scale.y*.5f,1.f,true,false,
			Support::OwnedStructure,found->name};
	};
	const auto ground=[&](float x,float z) {
		const auto y=IsekaiSiegeTestMaps::TriangleHeight(Map::City,x,z);
		return Observation{{x,y,z},y,1.f,true,false,Support::Terrain};
	};
	for (std::size_t i=0;i<kWardRooms.size();++i) {
		const auto name=std::string(IsekaiMistbankWard::kBuildings[i].shell.name)+".Floor";
		auto sample=root(name);
		CHECK(Resolve(sample)==kWardRooms[i]);
		CHECK(Resolve(ground(sample.feet.x,sample.feet.z))==Venue::Unknown);
		sample.grounded=false;
		CHECK(Resolve(sample)==Venue::Unknown);
		sample.grounded=true; sample.transferring=true;
		CHECK(Resolve(sample)==Venue::Unknown);
		sample.transferring=false; sample.support=Support::Unverified;
		CHECK(Resolve(sample)==Venue::Unknown); // A correctly spelled but unowned name is insufficient.
	}
	CHECK(Resolve(root("Mistbank.CivicHall.HearingDais"))==Venue::Civic);
	CHECK(Resolve(root(IsekaiMistbankRampart::kBatteryDeckName))==Venue::DefenseBattery);
	for (std::size_t i=0;i<IsekaiMistbankRampart::kAccess.size();++i) {
		const auto& access=IsekaiMistbankRampart::kAccess[i];
		const auto stair=std::string(access.id)+".Stair.Tread.0";
		CHECK(Resolve(root(stair))==(i==0 ? Venue::WestStair : Venue::EastStair));
		CHECK(ArrowBay(Resolve(root(access.supplyDeck)))==i);
		CHECK(!ArrowBay(Resolve(ground(access.bayX,kFrontZ))));
	}
	CHECK(Resolve(root("Cloudbreak.CourtStair.0.0"))==Venue::WestStair);
	CHECK(Resolve(root("SiegeTest.Curtain.1.Walk"))==Venue::Rampart);
	CHECK(Resolve(root("SiegeTest.Corner.1.Walk"))==Venue::Rampart);
	CHECK(Resolve(root("Cloudbreak.Curtain.0.Deck"))==Venue::Rampart);
	auto decoy=root("SiegeTest.Curtain.1.Walk");
	decoy.normalY=.4f;
	CHECK(Resolve(decoy)==Venue::Unknown);
	decoy.normalY=1.f; decoy.feet.y+=.25f;
	CHECK(Resolve(decoy)==Venue::Unknown);
	decoy.feet.y=decoy.supportY; decoy.part="SiegeTest.Curtain.Ghost.Walk";
	CHECK(Resolve(decoy)==Venue::Unknown);
	decoy.part="Unlisted.Roof";
	CHECK(Resolve(decoy)==Venue::Unknown);
	decoy.part="SiegeTest.Curtain.1.Walk"; decoy.supportY=(std::numeric_limits<float>::quiet_NaN)();
	CHECK(Resolve(decoy)==Venue::Unknown);
	CHECK(Resolve(ground(0,700))==Venue::Unknown);
	auto breach=ground(kBreachX,kFrontZ);
	breach.support=Support::BreachRubble;
	CHECK(Resolve(breach)==Venue::Breach);
	breach.support=Support::BreachDeck; breach.feet.y=breach.supportY=kWallWalkY;
	CHECK(Resolve(breach)==Venue::Rampart);

	const std::array<std::pair<Point,Venue>,10> streets{{
		{{0,0,-46},Venue::SouthApproach}, {{0,0,14},Venue::GateCourt},
		{{9,0,55},Venue::SouthStreet}, {{21,0,169},Venue::MarketStreet}, {{21,0,268},Venue::NorthStreet},
		{{-125,0,268},Venue::WestLane}, {{128,0,268},Venue::EastLane}, {{190,0,120},Venue::OutsideWalls},
		{{-26,0,14},Venue::Guardroom}, {{23,0,9},Venue::Stores}
	}};
	for (const auto& [p,venue]:streets) CHECK(Resolve(ground(p.x,p.z))==venue);
	CHECK(Resolve(ground(0,33))==Venue::Command);
	for (unsigned language=0;language<3;++language) {
		const auto text=[&](const char* zh,const char* en,const char* ja) {return std::string_view(language==0 ? zh : language==1 ? en : ja);};
		CHECK(Name(Venue::Unknown,text).empty());
		for (unsigned i=1;i<=static_cast<unsigned>(Venue::Breach);++i)
			CHECK(!Name(static_cast<Venue>(i),text).empty());
	}
	std::array legacy{96u,72u,40u};
	std::array city{WallArrowSupply{5u},WallArrowSupply{19u}};
	const auto stock=[&](std::size_t wing,bool cityBay) {
		return IsekaiCastleBattle::ReadArrowReserveStock(wing,cityBay,
			[&](std::size_t i) {return legacy.at(i);},[&](std::size_t i) {return city.at(i).Stock();});
	};
	CombatArrowQuiver quiver(20u);
	CHECK(quiver.CommitRelease(false) && quiver.CommitRelease(false));
	CHECK(stock(0,false)==96u && stock(0,true)==5u && stock(1,true)==19u);
	const auto taken=city[0].TakeManually(true,true,quiver);
	CHECK(taken==2u && stock(0,true)==3u && stock(0,false)==96u && stock(1,true)==19u);
	CHECK(stock(2,true)==0u && stock(2,false)==40u);
	std::printf("Mistbank locations and reserve identity: %u authored support and stock contracts; no physics scene.\n",checks);
}
