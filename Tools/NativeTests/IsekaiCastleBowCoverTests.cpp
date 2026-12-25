#include "../../IsekaiCastleBowCover.h"
#include "../../IsekaiCastleBattlements.h"

#include <cstdio>
#include <limits>

namespace {
using namespace IsekaiCastleMap;
using namespace IsekaiCastleBattle;
constexpr float kTestCapsuleRadius=.34f, kTestHurtCenterY=.92f, kTestPad=kTestCapsuleRadius+kGateApproachSkin;
unsigned checks=0;
#define CHECK(x) do { ++checks; if (!(x)) { std::printf("Bow cover failure line %d: %s\n",__LINE__,#x); return false; } } while (false)

bool SegmentHits(Point from,Point to,Bounds b) {
	float lo=0.f,hi=1.f;
	const auto axis=[&](float a,float z,float min,float max) {
		const float d=z-a;
		if (std::fabs(d)<.00001f) return a>=min && a<=max;
		const float entry=(min-a)/d,exit=(max-a)/d;
		lo=(std::max)(lo,(std::min)(entry,exit)); hi=(std::min)(hi,(std::max)(entry,exit));
		return lo<=hi;
	};
	return axis(from.x,to.x,b.lower.x,b.upper.x) && axis(from.y,to.y,b.lower.y,b.upper.y) && axis(from.z,to.z,b.lower.z,b.upper.z);
}

bool AuthoredClear(Point from,Point to) {
	from.y+=kTestHurtCenterY; to.y+=kTestHurtCenterY;
	for (const auto& b:kCurtainSolids) if (SegmentHits(from,to,b)) return false;
	bool hitParapet=false;
	ForEachFrontBattlement([&](BattlementPart,std::size_t,unsigned,const Bounds& volume) {
		hitParapet=hitParapet || SegmentHits(from,to,volume);
	});
	if (hitParapet) return false;
	if (SegmentHits(from,to,kGateRam.Footprint()) || SegmentHits(from,to,kGateArc.Footprint())) return false;
	return true;
}

bool ThreeFilesAreDistinctAndHaveUsefulLines() {
	const auto roster=BuildRoster(Side::Defenders);
	std::array<unsigned,3> visible{};
	std::array<Point,24> posted{};
	std::size_t count=0;
	for (const auto& slot:roster) if (HasAssaultBowPost(slot)) {
		const auto home=SpawnFeet(slot), post=AssaultBowPost(slot);
		CHECK(InField(post.x,post.z) && post.y>kCourtY-.001f && post.y<kCourtY+.001f);
		CHECK(post.z>-24 && post.z<-19);
		for (std::size_t i=0;i<count;++i) CHECK(std::hypot(post.x-posted[i].x,post.z-posted[i].z)>1.25f);
		CHECK(count<posted.size()); posted[count++]=post;
		if (slot.zone!=Zone::Gate) {
			const auto& route=kClimbingRoutes[slot.zone==Zone::West ? 0u : 1u];
			CHECK(std::fabs(post.x-route.foot.x)>6.5f); // wider than the staged waiting files
		}
		bool any=false;
		for (const auto& target:roster) if (target.side==Side::Defenders && target.formation==Formation::WallWalk) {
			const auto t=SpawnFeet(target);
			CHECK(std::hypot(t.x-home.x,t.z-home.z)>kAssaultBowRange);
			if (std::hypot(t.x-post.x,t.z-post.z)<kAssaultBowRange && AuthoredClear(post,t)) any=true;
		}
		if (any) ++visible[slot.zone==Zone::Gate ? 0u : slot.zone==Zone::West ? 1u : 2u];
	}
	CHECK(count==24);
	if (visible[0]<4 || visible[1]<4 || visible[2]<4)
		std::printf("Authored posts with open wall lines: %u/%u/%u\n",visible[0],visible[1],visible[2]);
	CHECK(visible[0]>=4 && visible[1]>=4 && visible[2]>=4);
	return true;
}

bool BothWingsCanSeeALegalLadderTarget() {
	const auto roster=BuildRoster(Side::Defenders);
	std::array<unsigned,2> firingFiles{}, centreCover{};
	CHECK(!LadderCoverFocus(2).Enabled());
	for (std::size_t wing=0;wing<2;++wing) {
		const auto focus=LadderCoverFocus(wing);
		const auto landing=ToWorld(LadderUpperLanding(wing,0.f));
		const auto farLanding=ToWorld(LadderUpperLanding(1-wing,0.f));
		CHECK(std::isfinite(focus.Score(landing.x,landing.y,landing.z)));
		CHECK(!std::isfinite(focus.Score(landing.x,kCourtY,landing.z)));
		CHECK(!std::isfinite(focus.Score(farLanding.x,farLanding.y,farLanding.z)));
		for (const auto& slot:roster) if (AssaultBowWing(slot)==wing ||
			(HasAssaultBowPost(slot) && slot.zone==Zone::Gate)) {
			const auto post=AssaultBowPost(slot);
			for (const auto& target:roster) if (target.side==Side::Defenders && target.formation==Formation::WallWalk) {
				const auto local=SpawnFeet(target), global=ToWorld(local);
				if (!std::isfinite(focus.Score(global.x,global.y,global.z))) continue;
				if (std::hypot(local.x-post.x,local.z-post.z)<=kAssaultBowRange && AuthoredClear(post,local)) {
					++(slot.zone==Zone::Gate ? centreCover : firingFiles)[wing];
					break;
				}
			}
		}
	}
	std::printf("Authored same-wing ladder-cover lines: west=%u east=%u\n",firingFiles[0],firingFiles[1]);
	CHECK(firingFiles[0]!=0 && firingFiles[1]!=0);
	std::printf("Authored centre-file coverage to ladder sectors: west=%u east=%u\n",centreCover[0],centreCover[1]);
	CHECK(centreCover[0]!=0);
	return true;
}

bool CrenellationsKeepCoverButCanExposeWallArchers() {
	constexpr float maxOrdinaryStep=.38f;
	CHECK(kBattlementSillHeight>maxOrdinaryStep+.10f);
	CHECK(kBattlementFullHeight<kPlayerMeters && kBattlementFullHeight>kFrontParapetHeight);
	const auto blocked=[](Point from,Point to) {
		bool hit=false;
		ForEachFrontBattlement([&](BattlementPart,std::size_t,unsigned,const Bounds& b) {
			hit=hit || SegmentHits(from,to,b);
		});
		return hit;
	};
	std::array<float,kFrontParapetSpans.size()> lastPierEnd{};
	std::array<unsigned,kFrontParapetSpans.size()> pierCount{};
	bool coherent=true;
	ForEachFrontBattlement([&](BattlementPart part,std::size_t span,unsigned index,const Bounds& b) {
		const auto s=kFrontParapetSpans[span];
		coherent&=b.lower.x>=s[0] && b.upper.x<=s[1] && b.upper.x>b.lower.x &&
			b.lower.z==kFrontOuterZ && b.upper.z==kFrontOuterZ+kFrontParapetDepth;
		if (part==BattlementPart::Pier) {
			const unsigned count=FrontBattlementBayCount(s[1]-s[0]);
			const float center=index==count ? s[1] : s[0]+(s[1]-s[0])*static_cast<float>(index)/static_cast<float>(count);
			coherent&=b.lower.y==kWallWalkY+kBattlementSillHeight && b.upper.y==kWallWalkY+FrontBattlementPierHeight(center) &&
				(index==0 || b.lower.x-lastPierEnd[span]>1.18f);
			lastPierEnd[span]=b.upper.x;
			++pierCount[span];
		}
	});
	CHECK(coherent);
	for (std::size_t i=0;i<pierCount.size();++i) CHECK(pierCount[i]>=2 && lastPierEnd[i]==kFrontParapetSpans[i][1]);
	for (const auto& route:kClimbingRoutes) for (const float side:{-.55f,.55f}) {
		const float x=route.crest.x+side;
		for (const float margin:{-.38f,0.f,.38f}) {
			const float y=kWallWalkY+.78f;
			CHECK(!blocked({x+margin,y,-3.4f},{x+margin,y,kLadderUpperLandingZ}));
		}
	}
	// Authored copy of actual StationaryRangedAcquire endpoints from PID 11512.
	// Conversion changes the origin only: these points are already eye/aim
	// positions, not feet. The old solid rail blocked every shot at 4471.
	constexpr Point target{-25.4902f,9.3200f,-2.1218f};
	constexpr std::array<Point,8> previousSources{{
		{-30.3892f,3.3194f,-22.9739f},{-29.8955f,3.3198f,-20.8411f},
		{-27.0933f,3.3198f,-20.8668f},{-27.5898f,3.3196f,-22.9860f},
		{-28.9907f,3.3194f,-22.9838f},{-28.5552f,3.3197f,-21.0078f},
		{-25.7119f,3.3190f,-20.9526f},{-26.2080f,3.3196f,-23.0889f}}};
	unsigned openings=0;
	for (const auto& from:previousSources) {
		const auto s=kFrontParapetSpans[0];
		CHECK(SegmentHits(from,target,{{s[0],kWallWalkY,kFrontOuterZ},
			{s[1],kWallWalkY+kFrontParapetHeight,kFrontOuterZ+kFrontParapetDepth}}));
		bool clear=!blocked(from,target);
		for (const auto& wall:kCurtainSolids) clear=clear && !SegmentHits(from,target,wall);
		openings+=clear ? 1u : 0u;
	}
	CHECK(openings>=4 && openings<previousSources.size());
	constexpr Point solidFrom{-32.f+.20f,kWallWalkY+.80f,-3.5f};
	CHECK(blocked(solidFrom,{solidFrom.x,solidFrom.y,-2.0f}));
	constexpr Point sillFrom{-27.f,kWallWalkY+.30f,-3.5f};
	CHECK(blocked(sillFrom,{sillFrom.x,sillFrom.y,-2.0f}));
	std::printf("Replayed western shot lines: old 0 / %zu; crenellated %u / %zu.\n",
		previousSources.size(),openings,previousSources.size());
	return true;
}

bool ReportedThreatsAreLocalAndTemporary() {
	for (std::size_t wing=0;wing<2;++wing) {
		const auto upper=LadderUpperLanding(wing,0.f);
		CHECK(LadderCoveredImpact(wing,{upper.x,upper.y+.65f,upper.z}));
		CHECK(!LadderCoveredImpact(1-wing,{upper.x,upper.y+.65f,upper.z}));
		CHECK(!LadderCoveredImpact(wing,{upper.x,kCourtY+.90f,upper.z}));
		CHECK(!LadderCoveredImpact(wing,{upper.x,upper.y+.65f,upper.z+2.5f}));
	}
	LadderBowThreats west,east;
	const LadderBowThreats::Actor a{71,4},b{71,5},c{18,9};
	west.Observe(a); west.Advance(1.f); west.Observe(b);
	CHECK(west.ForPost(0)==b && west.ForPost(1)==a && !east.ForPost(0).Valid());
	west.Advance(2.6f);
	CHECK(west.ForPost(0)==b && west.ForPost(1)==b);
	west.Observe(c); west.Observe({});
	CHECK(west.ForPost(0)==c && west.ForPost(1)==b);
	west.Advance(3.6f);
	CHECK(!west.ForPost(0).Valid() && !west.ForPost(1).Valid());
	// The first report is no longer an active order, but a second hit in
	// the same nine-second tactical window distinguishes a recurring threat.
	west={}; west.Observe(a); west.Advance(6.5f);
	CHECK(!west.ForPost(0).Valid());
	west.Observe(a); west.Observe(b); west.Observe(c);
	CHECK(west.ForPost(0)==a && west.ForPost(1)==c);
	CHECK(!east.ForPost(0).Valid());
	west.Advance(4.f);
	CHECK(west.ForPost(0)==a);
	west.Advance(2.1f);
	CHECK(!west.ForPost(0).Valid());
	west.Advance(3.f); west.Observe(a); west.Observe(b);
	CHECK(west.ForPost(0)==b && west.ForPost(1)==a); // no stale repeat or generation alias
	return true;
}

bool HeldLandingRequestsOnlyBoundedCover() {
	using IsekaiCastleLadder::Direction;
	using IsekaiCastleLadder::Phase;
	IsekaiCastleLadder::Channel geometry{};
	geometry.crest={8139.55f,8.61f,-3.36f};
	const IsekaiCastleLadder::Point recorded{8139.54785f,8.28295f,-3.52795f};
	CHECK(IsLadderLandingPressureSample(Direction::Ascend,Phase::Climb,recorded,geometry));
	CHECK(IsLadderLandingPressureSample(Direction::Ascend,Phase::Dismount,recorded,geometry));
	CHECK(!IsLadderLandingPressureSample(Direction::Ascend,Phase::Approach,recorded,geometry));
	CHECK(!IsLadderLandingPressureSample(Direction::Descend,Phase::Climb,recorded,geometry));
	CHECK(!IsLadderLandingPressureSample(Direction::Ascend,Phase::Climb,{recorded.x,7.65f,recorded.z},geometry));
	CHECK(!IsLadderLandingPressureSample(Direction::Ascend,Phase::Climb,{recorded.x-1.f,recorded.y,recorded.z},geometry));
	CHECK(!IsLadderLandingPressureSample(Direction::Ascend,Phase::Climb,{recorded.x,recorded.y,-5.05f},geometry));
	constexpr LadderBowThreats::Actor guard{71,2}, replacement{71,3}, archer{8,1};
	LandingBlockPressure west,east;
	for (std::uint64_t step=1;step<LandingBlockPressure::RequiredSteps;++step)
		CHECK(!east.Observe(7,step,guard).Valid());
	CHECK(!east.Observe(7,23,guard).Valid()); // duplicate doesn't advance
	CHECK(east.Observe(7,24,guard)==guard);
	CHECK(!east.Observe(7,25,guard).Valid()); // once per continuous block
	CHECK(!west.Observe(7,26,guard).Valid()); // never broadcast to other wing
	CHECK(!east.Observe(7,26,replacement).Valid());
	for (std::uint64_t step=27;step<49;++step)
		CHECK(!east.Observe(7,step,replacement).Valid());
	CHECK(!east.Observe(7,50,replacement).Valid()); // a missing step starts over
	CHECK(!east.Observe(8,51,guard).Valid());
	CHECK(!east.Observe(8,52,{}).Valid()); // clear at the real next motor query
	CHECK(!east.Observe(8,53,guard).Valid());
	CHECK(ChooseLadderCoverThreat(0,true,archer,guard)==guard);
	CHECK(ChooseLadderCoverThreat(1,true,archer,guard)==archer);
	CHECK(ChooseLadderCoverThreat(2,false,archer,guard)==archer);
	CHECK(ChooseLadderCoverThreat(0,true,archer,{})==archer);
	LadderBowThreats local;
	local.Observe(guard);
	CHECK(local.ForPost(0)==guard);
	local.Advance(LadderBowThreats::LifetimeSeconds);
	CHECK(!local.ForPost(0).Valid());
	return true;
}

bool CrestCoverIsLocalToTheLiveChannelAndItsTicket() {
	using namespace IsekaiCastleLadder;
	const Channel eastLeft{{8138.45f,2.40f,-7.2f},{8138.45f,2.40f,-6.40f},
		{8138.45f,8.61f,-3.36f},{8138.45f,8.40f,-1.55f}};
	const IsekaiCastleLadder::Point oldBlocker{8138.28564f,8.40000f,-2.84925f};
	CHECK(std::isfinite(CrestCoverTargetScore(oldBlocker,eastLeft,true)));
	CHECK(!std::isfinite(CrestCoverTargetScore(oldBlocker,eastLeft,false)));
	CHECK(!std::isfinite(CrestCoverTargetScore({oldBlocker.x,2.40f,oldBlocker.z},eastLeft,true)));
	CHECK(!std::isfinite(CrestCoverTargetScore({oldBlocker.x,8.40f,2.00f},eastLeft,true)));
	CHECK(!std::isfinite(CrestCoverTargetScore({oldBlocker.x-38.f,8.40f,oldBlocker.z},eastLeft,true)));
	CHECK(CrestCoverTargetScore(oldBlocker,eastLeft,true)<CrestCoverTargetScore({8139.30f,8.4f,-2.7f},eastLeft,true));
	CHECK(!std::isfinite(CrestCoverTargetScore({(std::numeric_limits<float>::quiet_NaN)(),8.4f,-2.7f},eastLeft,true)));
	CHECK(IsCrestCoverPost(0,true) && IsCrestCoverPost(6,true));
	CHECK(!IsCrestCoverPost(0,false) && !IsCrestCoverPost(1,true) && !IsCrestCoverPost(8,true));
	CHECK(CrestCoverChannel(0,{true,true})==0 && CrestCoverChannel(2,{true,true})==1);
	CHECK(CrestCoverChannel(4,{true,true})==0 && CrestCoverChannel(6,{true,true})==1);
	CHECK(CrestCoverChannel(0,{false,true})==1 && CrestCoverChannel(2,{true,false})==0);
	CHECK(CrestCoverChannel(0,{false,false})==2);
	const Ticket ticket{{2,6,{4573,1},1},{4434,1},5,0,Direction::Ascend};
	CHECK(SameCrestCoverTicket(ticket,ticket));
	auto different=ticket; different.key.round++;
	CHECK(!SameCrestCoverTicket(ticket,different));
	different=ticket; different.key.revision++;
	CHECK(!SameCrestCoverTicket(ticket,different));
	different=ticket; different.actor.generation++;
	CHECK(!SameCrestCoverTicket(ticket,different));
	different=ticket; different.channel++;
	CHECK(!SameCrestCoverTicket(ticket,different));
	different=ticket; different.direction=Direction::Descend;
	CHECK(!SameCrestCoverTicket(ticket,different));
	different=ticket; different.serial++;
	CHECK(!SameCrestCoverTicket(ticket,different) && !SameCrestCoverTicket(ticket,{}));
	return true;
}

bool CentreCoverIsAssignedOnlyToAReachablePinnedFront() {
	const auto roster=BuildRoster(Side::Defenders);
	unsigned borrowed=0;
	for (const auto& slot:roster) if (HasAssaultBowPost(slot)) {
		const auto post=AssaultBowPost(slot);
		if (const auto home=AssaultBowWing(slot)) {
			CHECK(SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{true,true},{true,true})==home);
			CHECK(!SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{false,false},{true,true}));
			continue;
		}
		CHECK(!SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{true,true},{false,false}));
		CHECK(!SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{true,true},{false,true}));
		CHECK(!SelectAssaultBowCoverWing(slot,post,1.f,{true,true},{true,true}));
		CHECK(!SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{false,true},{true,false}));
		const auto selected=SelectAssaultBowCoverWing(slot,post,kAssaultBowRange,{true,true},{true,true});
		if (selected) { CHECK(*selected==0 && slot.formationIndex%2u==1u); ++borrowed; }
	}
	CHECK(borrowed==4);
	return true;
}

Bounds BowTestCarriage(unsigned lane,float z,bool raised=false) {
	const Point feet{kClimbingRoutes[lane].foot.x,kCourtY,z};
	if (raised) return GateApproachWork{feet,{lane ? 1.42f : -1.42f,.58f,-.12f},{.17f,.58f,.51f}}.Footprint();
	return KeepLadderCrewLanes(GateApproachWork{feet,{0,kLadderCarryHalfY,kLadderCarryCenterZ},
		{kLadderCarryHalfX,kLadderCarryHalfY,kLadderCarryHalfZ}}.Footprint(),feet);
}

bool FollowBowRoute(Point feet,Point post,const LadderApronRoute::Obstacles& works) {
	LadderApronRoute apron(works);
	LadderApronIntent intent;
	for (unsigned frame=0;frame<440;++frame) {
		if (std::hypot(post.x-feet.x,post.z-feet.z)<.25f) return true;
		const auto next=AssaultBowStep(feet,post,true,works,apron,intent);
		CHECK(next && next->y==feet.y && LadderApronRoute::OnApron(*next));
		for (const auto& b:works) if (b) CHECK(!GatePathHits(feet,*next,*b,kTestPad));
		const float distance=std::hypot(next->x-feet.x,next->z-feet.z);
		CHECK(distance>.14f);
		const float fraction=(std::min)(distance-.14f,.18f)/distance;
		feet={Blend(feet.x,next->x,fraction),feet.y,Blend(feet.z,next->z,fraction)};
	}
	std::printf("Unfinished bow route at (%.2f,%.2f) to (%.2f,%.2f)\n",feet.x,feet.z,post.x,post.z);
	return false;
}

bool MarchDoesNotCutThroughFriendlyWorks() {
	const auto roster=BuildRoster(Side::Attackers);
	for (const auto& slot:roster) if (HasAssaultBowPost(slot)) {
		const auto post=AssaultBowPost(slot);
		constexpr float absent=1000.f;
		constexpr std::array depths{kLadderStagingZ,-20.f,-16.f,-10.f,-6.4f,absent};
		for (float west:depths) for (float east:depths) {
			const LadderApronRoute::Obstacles works{{west==absent ? std::optional<Bounds>{} : BowTestCarriage(0,west),
				east==absent ? std::optional<Bounds>{} : BowTestCarriage(1,east),kGateArc.Footprint(),kGateRam.Footprint()}};
			CHECK(FollowBowRoute(SpawnFeet(slot),post,works));
		}
	}
	return true;
}

bool DisplacedBowsUseTheRealFixturesAndOutsideRecovery() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto center=AssaultBowPost(roster[36]);
	const Point displaced{8.f,kCourtY,-26.f};
	const Point besideRam{4.60f,kCourtY,-3.8f};
	const Point besideWest{-23.f,kCourtY,-3.0f};
	const LadderApronRoute::Obstacles works{{BowTestCarriage(0,-6.4f,true),BowTestCarriage(1,-17.f),
		kGateArc.Footprint(),kGateRam.Footprint()}};
	CHECK(GatePathHits(displaced,BypassCarriages(displaced,center,{},kTestPad),*works[2],kTestPad));
	CHECK(GatePathHits(besideRam,BypassCarriages(besideRam,center,{},kTestPad),*works[3],kTestPad));
	CHECK(FollowBowRoute(displaced,center,works));
	CHECK(FollowBowRoute(besideRam,center,works));
	const Point acrossBrace{-18.f,kCourtY,-3.75f};
	const auto west=AssaultBowPost(roster[84]);
	CHECK(GatePathHits(acrossBrace,BypassCarriages(acrossBrace,west,{},kTestPad),*works[0],kTestPad));
	CHECK(FollowBowRoute(acrossBrace,west,works));
	LadderApronRoute apron(works);
	LadderApronIntent intent;
	const auto first=AssaultBowStep(displaced,center,true,works,apron,intent);
	CHECK(first && (first->x!=center.x || first->z!=center.z) && !GatePathHits(displaced,*first,*works[2],kTestPad));
	const auto same=AssaultBowStep(displaced,center,true,works,apron,intent);
	CHECK(same && same->x==first->x && same->z==first->z);
	auto retired=works; retired[2].reset();
	LadderApronRoute clear(retired);
	const auto direct=AssaultBowStep(displaced,center,true,retired,clear,intent);
	CHECK(direct && direct->x==center.x && direct->z==center.z);
	CHECK(!AssaultBowStep(displaced,center,false,works,apron,intent));
	CHECK(!AssaultBowStep({-1.f,kCourtY,kFrontOuterZ+.30f},west,true,works,apron,intent));
	const auto retreat=AssaultBowStep(besideWest,west,true,works,apron,intent);
	CHECK(retreat && retreat->x==besideWest.x && LadderApronRoute::OnApron(*retreat));
	CHECK(FollowBowRoute(*retreat,west,works));
	auto obstruction=works;
	obstruction[0]=GateApproachWork{{besideWest.x,kCourtY,-3.65f},{0,.25f,0},{.35f,.25f,.20f}}.Footprint();
	LadderApronRoute blocked(obstruction);
	CHECK(!AssaultBowStep(besideWest,west,true,obstruction,blocked,intent));
	return true;
}

bool LinksAndDisplacementCanHandOrdersBack() {
	const auto roster=BuildRoster(Side::Attackers);
	const auto slot=roster[36];
	const auto p=AssaultBowPost(slot);
	const AssaultRoutes waiting{{{true,true},false,false},{},true,true};
	const AssaultRoutes actual{{{true,true},false,false},{{true,false},false,false},true,true};
	const AssaultRoutes stillCover{{{true,true},false,false},{{true,false},false,false},true,false};
	CHECK(KeepAssaultBowCover(slot,false,false,waiting));
	CHECK(!KeepAssaultBowCover(slot,false,false,actual));
	CHECK(KeepAssaultBowCover(slot,false,false,stillCover));
	CHECK(!KeepAssaultBowCover(slot,true,false,stillCover) && !KeepAssaultBowCover(slot,false,true,stillCover));
	CHECK(!KeepAssaultBowCover(roster[0],false,false,waiting) && !KeepAssaultBowCover(roster[48],false,false,waiting));
	AssaultRoutes probe{};
	probe.supportProbe=true;
	std::array<unsigned,3> moving{},covering{};
	for (const auto& bow:roster) if (HasAssaultBowPost(bow)) {
		probe.verified={};
		CHECK(KeepAssaultBowCover(bow,false,false,probe));
		probe.verified.gateOpen=probe.verified.rubbleOpen=true;
		const auto file=AssaultBowWing(bow).value_or(2u);
		const auto route=AssignOutsideEntry(bow,probe);
		if (route) {
			CHECK(*route==(bow.zone==Zone::West ? Approach::Rubble : Approach::Gate));
			CHECK(!KeepAssaultBowCover(bow,false,false,probe));
			++moving[file];
		} else { CHECK(KeepAssaultBowCover(bow,false,false,probe)); ++covering[file]; }
	}
	CHECK((moving==std::array<unsigned,3>{4,4,4} && covering==moving));
	CHECK(HoldsAssaultBowPost(p,p,true,false));
	CHECK(!HoldsAssaultBowPost(p,p,false,true));
	CHECK(!HoldsAssaultBowPost({p.x,p.y+.5f,p.z},p,true,true));
	CHECK(!HoldsAssaultBowPost({p.x+.67f,p.y,p.z},p,true,false) && HoldsAssaultBowPost({p.x+.67f,p.y,p.z},p,true,true));
	CHECK(!HoldsAssaultBowPost({p.x+1.1f,p.y,p.z},p,true,true));
	return true;
}
}

int main() {
	if (!ThreeFilesAreDistinctAndHaveUsefulLines() || !BothWingsCanSeeALegalLadderTarget() ||
		!CrenellationsKeepCoverButCanExposeWallArchers() || !ReportedThreatsAreLocalAndTemporary() ||
		!HeldLandingRequestsOnlyBoundedCover() || !CrestCoverIsLocalToTheLiveChannelAndItsTicket() ||
		!CentreCoverIsAssignedOnlyToAReachablePinnedFront() || !MarchDoesNotCutThroughFriendlyWorks() ||
		!DisplacedBowsUseTheRealFixturesAndOutsideRecovery() || !LinksAndDisplacementCanHandOrdersBack()) return 1;
	std::printf("Cloudbreak assault bow cover: %u pure authored checks; no game, NPCs or native scene run.\n",checks);
	return 0;
}
