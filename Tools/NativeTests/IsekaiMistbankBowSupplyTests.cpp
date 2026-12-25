#include "../../IsekaiCastleSceneGeometry.h"
#include "../../IsekaiCastleWallArcherSidearm.h"
#include "../../IsekaiHighridgeWatchPosts.h"

#include <cstdio>
#include <cstdlib>

namespace {
namespace Bow=IsekaiMistbankBowSupply;
namespace Rampart=IsekaiMistbankRampart;
using namespace IsekaiCastleMap;
using namespace IsekaiCastleBattle;
using IsekaiSiegeTestMaps::Map;
unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"Mistbank bow supply line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while(false)

bool Same(Point a,Point b) { return a.x==b.x && a.y==b.y && a.z==b.z; }
using Bow::Footing;
using Bow::Status;

void WalkDescriptor(const GameplayTestLevelDesc& map,Bow::Post post,Point a,Point b) {
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
	constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
	const unsigned count=static_cast<unsigned>(std::ceil(std::hypot(b.x-a.x,b.z-a.z)*8.f));
	for (unsigned i=0;i<=count;++i) for (const float lane:{-.19f,0.f,.19f}) {
		const float t=static_cast<float>(i)/static_cast<float>(count);
		const Point p{a.x+(b.x-a.x)*t+(a.x==b.x ? lane : 0.f),a.y,
			a.z+(b.z-a.z)*t+(a.z==b.z ? lane : 0.f)};
		const auto point=ToWorld(p);
		bool hasSupport=false,blocked=false;
		for (const auto& item:map.primitives) {
			const float top=item.position.y+item.scale.y*.5f;
			const float dx=std::fabs(point.x-item.position.x)-item.scale.x*.5f;
			const float dz=std::fabs(point.z-item.position.z)-item.scale.z*.5f;
			const bool ground=item.colliderRole==PhysicsColliderRole::Ground;
			if (dx<=.001f && dz<=.001f)
				hasSupport=hasSupport || Bow::Support(post.wing,true,ground,item.name,top,1.f)!=Footing::None;
			if (!ground && top>point.y+.035f && item.position.y-item.scale.y*.5f<point.y+height &&
				dx<radius && dz<radius) blocked=true;
		}
		CHECK(Rampart::OnDeck(p) && hasSupport && !blocked);
	}
}

void Exercise(Bow::Post post) {
	using Cue=ManualWallSupplyCue;
	constexpr WallSupplyUser self{41,1},nextSelf{41,2},visitor{42,1};
	WallArrowSupply stock(17);
	CombatArrowQuiver arrows(12),player(12);
	for (unsigned i=0;i<10;++i) CHECK(arrows.CommitRelease(false) && player.CommitRelease(false));
	const auto mouth=Bow::Mouth(post);
	const auto take=Rampart::Pickup(Rampart::kAccess[post.wing]);
	Bow::Trip trip;
	Bow::ApproachLane lane;
	const auto step=[&](Point p,Footing floor,bool free=true,bool enemy=false,float dt=.1f) {
		return trip.Step(post,stock,lane,self,arrows,p,floor,free,enemy,dt);
	};
	CHECK(step(post.feet,Footing::Curtain,false).status==Status::HoldPost);
	const auto approach=step(post.feet,Footing::Curtain);
	CHECK(approach.status==Status::Move && Same(approach.point,Bow::CurtainLeg(post.feet,mouth)) && !stock.Holder().Valid());
	CHECK(stock.TakeManually(true,true,player)==8 && stock.Stock()==9 && player.Remaining()==10);
	CHECK(Same(step(mouth,Footing::Curtain).point,take) && stock.Holder()==self);
	CHECK(stock.ManualCue(true,true,player)==Cue::Reserved);
	CHECK(step(take,Footing::Curtain,true,false,1.f).status==Status::Move && stock.Stock()==9);
	CHECK(step(take,Footing::Alcove,false).status==Status::UseRack && arrows.Remaining()==2);
	CHECK(step(take,Footing::Alcove,true,false,.5f).status==Status::UseRack && stock.Stock()==9);
	CHECK(step(take,Footing::Alcove,false).status==Status::UseRack);
	CHECK(step(take,Footing::Alcove,true,false,.24f).status==Status::UseRack && stock.Stock()==9);
	CHECK(Same(step(take,Footing::Alcove,true,false,.45f).point,mouth));
	CHECK(stock.Stock()==1 && arrows.Remaining()==10 && stock.Holder()==self);
	CHECK(Same(step(take,Footing::Alcove).point,mouth) && stock.Stock()==1);
	CHECK(Same(step(mouth,Footing::Curtain).point,Bow::CurtainLeg(mouth,post.feet)) && !stock.Holder().Valid());
	CHECK(step(post.feet,Footing::Curtain).status==Status::HoldPost);

	for (unsigned i=0;i<8;++i) CHECK(arrows.CommitRelease(false));
	CHECK(step(post.feet,Footing::Curtain).status==Status::Move);
	CHECK(Same(step(mouth,Footing::Curtain).point,take) && stock.Holder()==self);
	CHECK(step(take,Footing::Alcove,true,true).status==Status::Yield && !stock.Holder().Valid());
	CHECK(stock.Stock()==1 && arrows.Remaining()==2 && stock.CanClaim(visitor,arrows));
	CHECK(stock.Claim(visitor,arrows));
	trip.Cancel(stock,lane); // stale cleanup cannot clear the next reservation
	CHECK(stock.Holder()==visitor);
	stock.Release(visitor);
	CHECK(Same(step(take,Footing::Alcove).point,mouth)); // interrupted archer exits before retrying
	CHECK(step(post.feet,Footing::Curtain).status==Status::Move);
	CHECK(step(mouth,Footing::Curtain).status==Status::Move && stock.Holder()==self);
	CHECK(trip.Step(post,stock,lane,nextSelf,arrows,take,Footing::Alcove,true,false,.1f).status==Status::Yield);
	CHECK(!stock.Holder().Valid() && stock.Stock()==1);
	CHECK(stock.TakeManually(true,true,player)==1 && stock.Stock()==0);
	CHECK(step(post.feet,Footing::Curtain).status==Status::HoldPost);
}

void ExerciseRotation(const std::array<Bow::Post,Bow::kPostsPerWing>& posts) {
	const auto lead=posts[0],second=posts[1],third=posts[2];
	constexpr WallSupplyUser a{71,1},b{72,1},c{73,1};
	WallArrowSupply stock(24);
	Bow::ApproachLane lane;
	std::array<Bow::Trip,3> trips{};
	std::array<CombatArrowQuiver,3> arrows{CombatArrowQuiver(12),CombatArrowQuiver(12),CombatArrowQuiver(12)};
	for (auto& q:arrows) for (unsigned n=0;n<10;++n) CHECK(q.CommitRelease(false));
	const auto mouth=Bow::Mouth(lead);
	const auto take=Rampart::Pickup(Rampart::kAccess[lead.wing]);
	const auto step=[&](std::size_t i,WallSupplyUser user,Point feet,Footing footing,bool blocked=false,bool threat=false) {
		return trips[i].Step(posts[i],stock,lane,user,arrows[i],feet,footing,true,threat,.75f,blocked);
	};
	CHECK(step(0,a,lead.feet,Footing::Curtain,true).status==Status::HoldPost); // another defender hasn't exited yet
	CHECK(step(0,a,lead.feet,Footing::Curtain).status==Status::Move);
	CHECK(step(1,b,second.feet,Footing::Curtain).status==Status::HoldPost);
	CHECK(step(2,c,third.feet,Footing::Curtain).status==Status::HoldPost);
	CHECK(!stock.Holder().Valid());
	CHECK(Same(step(0,a,mouth,Footing::Curtain,true).point,mouth) && !stock.Holder().Valid());
	CHECK(Same(step(0,a,mouth,Footing::Curtain).point,take) && stock.Holder()==a);
	CHECK(Same(step(0,a,take,Footing::Alcove).point,mouth) && stock.Stock()==16);
	CHECK(step(0,a,mouth,Footing::Curtain).status==Status::Move && !stock.Holder().Valid());
	CHECK(step(1,b,second.feet,Footing::Curtain).status==Status::HoldPost); // don't walk into the returning archer
	CHECK(step(0,a,lead.feet,Footing::Curtain).status==Status::HoldPost);
	CHECK(step(1,b,second.feet,Footing::Curtain).status==Status::Move);
	trips[0].Cancel(stock,lane);
	CHECK(step(2,c,third.feet,Footing::Curtain).status==Status::HoldPost); // stale cleanup is not the owner
	CHECK(Same(step(1,b,mouth,Footing::Curtain).point,take) && stock.Holder()==b);
	CHECK(step(1,b,take,Footing::Alcove,false,true).status==Status::Yield);
	CHECK(!stock.Holder().Valid() && stock.Stock()==16 && arrows[1].Remaining()==2);
	CHECK(step(2,c,third.feet,Footing::Curtain,true).status==Status::HoldPost);
	CHECK(step(2,c,third.feet,Footing::Curtain).status==Status::Move);
	CHECK(Same(step(2,c,mouth,Footing::Curtain).point,take) && stock.Holder()==c);
	CHECK(Same(step(2,c,take,Footing::Alcove).point,mouth) && stock.Stock()==8 && arrows[2].Remaining()==10);
	CHECK(step(2,c,mouth,Footing::Curtain).status==Status::Move);
	// A blocked return cannot hold the AI approach forever.
	CHECK(trips[2].Step(third,stock,lane,c,arrows[2],mouth,Footing::Curtain,true,false,
		kWallArrowVisitSeconds).status==Status::Move);
	CHECK(step(1,b,second.feet,Footing::Curtain).status==Status::Move);
}
}

int main() {
	const auto city=Geometry::Describe(Map::City);
	unsigned posts=0;
	std::array<std::array<Bow::Post,Bow::kPostsPerWing>,Rampart::kAccess.size()> files{};
	for (const auto& slot:BuildRoster(Side::Defenders)) {
		const auto post=Bow::Assigned(slot);
		if (!post) continue;
		++posts;
		CHECK(!slot.player && slot.side==Side::Defenders && slot.role==Role::Archer);
		CHECK(Same(IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,slot),post->feet));
		CHECK(!Same(IsekaiHighridgeWatchPosts::DeploymentFeet(Map::Castle,slot),post->feet));
		const auto& bay=Rampart::kAccess[post->wing];
		const auto mouth=Bow::Mouth(*post),take=Rampart::Pickup(bay);
		const Point onLane{post->feet.x,post->feet.y,kFrontZ};
		if (!Same(post->feet,onLane)) WalkDescriptor(city,*post,post->feet,onLane);
		WalkDescriptor(city,*post,onLane,mouth);
		WalkDescriptor(city,*post,mouth,take);
		const std::size_t leg=post->wing==0 ? 1u : std::size(IsekaiSiegeTestMaps::CityWalls)-1;
		bool blockedAtGap=false;
		Rampart::ForEachRail(leg,[&](Bounds box,bool teeth) {
			if (teeth && box.upper.z<=post->feet.z && post->feet.x>=box.lower.x && post->feet.x<=box.upper.x)
				blockedAtGap=true;
		});
		CHECK(!blockedAtGap);
		files[post->wing][post->file]=*post;
		CHECK(Bow::Support(post->wing,true,true,bay.supplyDeck,kWallWalkY,1.f)==Footing::Alcove);
		CHECK(Bow::Support(post->wing,false,true,bay.supplyDeck,kWallWalkY,1.f)==Footing::None);
		CHECK(Bow::Support(post->wing,true,true,Rampart::kAccess[1-post->wing].supplyDeck,kWallWalkY,1.f)==Footing::None);
		CHECK(Bow::Support(post->wing,true,true,bay.supplyDeck,kWallWalkY-.5f,1.f)==Footing::None);
		CHECK(Bow::Support(post->wing,true,true,bay.supplyDeck,kWallWalkY,.6f)==Footing::None);
		const auto& course=Rampart::Course(false);
		constexpr auto reach=kWallArcherKeepDistance;
		CHECK(course.LocalContact(take,take,reach));
		CHECK(course.LocalContact(mouth,take,reach) && course.LocalContact(take,mouth,reach));
		CHECK(!course.LocalContact({mouth.x,kWallWalkY-1.f,mouth.z},take,reach));
		CHECK(!course.LocalContact({mouth.x+2.f,kWallWalkY,mouth.z},take,reach));
		CHECK(!course.LocalContact(take,Rampart::Pickup(Rampart::kAccess[1-post->wing]),reach));
		Exercise(*post);
	}
	CHECK(posts==2*Bow::kPostsPerWing);
	for (const auto side:{Side::Attackers,Side::Defenders}) {
		const auto roster=BuildRoster(side);
		constexpr float width=2.f*IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+.07f;
		constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
		for (const auto& slot:roster) if (const auto post=Bow::Assigned(slot)) {
			for (const auto& other:roster) if (&slot!=&other) {
				const auto p=IsekaiHighridgeWatchPosts::DeploymentFeet(Map::City,other);
				CHECK(std::fabs(p.y-post->feet.y)>=height ||
					std::hypot(p.x-post->feet.x,p.z-post->feet.z)>=width);
			}
		}
	}
	for (const auto& wing:files) {
		for (std::size_t i=0;i<wing.size();++i) for (std::size_t j=i+1u;j<wing.size();++j)
			CHECK(std::fabs(wing[i].feet.x-wing[j].feet.x)>=IsekaiSiegeTestMaps::kMerlonPitch-.001f);
		ExerciseRotation(wing);
	}
	std::printf("Mistbank bow supply: %u checks passed (layout descriptors and deterministic stock/task logic)\n",checks);
}
