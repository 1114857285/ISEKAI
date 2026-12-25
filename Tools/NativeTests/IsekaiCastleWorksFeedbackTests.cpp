#include "../../IsekaiCastleWorksFeedback.h"
#include "../../IsekaiCastleMasonryPublication.h"
#include "../../IsekaiCastleGatePublication.h"
#include "../../IsekaiCastleBattleHud.h"
#include "../../IsekaiCastleWorkMarch.h"
#include "../../IsekaiHighridgeWardFeedback.h"
#include "../../IsekaiSiegeTestMaps.h"

#include <cstdio>
#include <limits>
#include <string_view>

namespace {
using namespace IsekaiCastleBattle;
unsigned checks=0;
#define CHECK(x) do { ++checks; if(!(x)) { std::printf("Works feedback failure line %d: %s\n",__LINE__,#x); return false; } } while(false)

constexpr std::array<WorksEntityKey,kWorksAssets> keys{{{101,4},{102,4},{103,4},{104,4},{105,4},{106,4},{107,4},{108,4}}};

bool NativeReceiptsOnly() {
	WorksFeedback read;
	constexpr WorksDamage first{39,9,keys[0],true,true,true,100,32,68};
	CHECK(!read.Observe(first,keys));
	read.Begin(9,38);
	const auto valid=read.Observe(first,keys);
	CHECK(valid && valid->asset==WorksAsset::Ram && !valid->firstLoss);
	CHECK(read.Cursor()==39 && !read.RecentLosses() && !read.LossMask());
	CHECK(!read.Observe(first,keys));
	for (unsigned caseNo=0;caseNo<10;++caseNo) {
		auto bad=first;
		bad.sequence=40+caseNo;
		bad.after=0;
		bad.amount=bad.before;
		switch(caseNo) {
		case 0: --bad.targetVisit; break;
		case 1: ++bad.target.generation; break;
		case 2: bad.nativeDamage=false; break;
		case 3: bad.contact=false; break;
		case 4: bad.healthDelta=false; break;
		case 5: bad.after=bad.before; break;
		case 6: bad.after=-.1f; break;
		case 7: --bad.amount; break;
		case 8: bad.before=std::numeric_limits<float>::quiet_NaN(); break;
		case 9: ++bad.target.id; ++bad.target.generation; break;
		}
		CHECK(!read.Observe(bad,keys));
		CHECK(read.Cursor()==bad.sequence && read.LossMask()==0 && read.RecentLosses()==0);
	}
	CHECK(read.AdvanceCursor(55) && !read.AdvanceCursor(54));
	return true;
}

bool LiveAndSettlementUseTheSameLoss() {
	WorksFeedback read;
	read.Begin(72,100);
	for (std::size_t i=0;i<kWorksAssets;++i) {
		const unsigned offset=static_cast<unsigned>(i)*2u;
		const auto hit=read.Observe({101+offset,72,keys[i],true,true,true,13,0,13},keys);
		CHECK(hit && hit->asset==static_cast<WorksAsset>(i) && hit->firstLoss);
		CHECK(!read.Observe({102+offset,72,keys[i],true,true,true,13,0,13},keys));
		CHECK(read.RecentLosses()==(i<5 ? i+1 : i==7 ? 6 : 5));
	}
	CHECK(read.LossMask()==255 && read.LatestLoss()==WorksAsset::DefenseArc);
	read.Tick(std::numeric_limits<float>::quiet_NaN());
	read.Tick(-5);
	read.Tick(3.25f);
	CHECK(read.RecentLosses()==6);
	read.Tick(.25f);
	CHECK(read.RecentLosses()==0 && read.LatestLoss()==WorksAsset::Count && read.LossMask()==255);
	read.Begin(73,114);
	CHECK(read.LossMask()==0 && read.RecentLosses()==0 && read.Cursor()==114);
	CHECK(!read.Observe({115,72,keys[2],true,true,true,10,0,10},keys));
	CHECK(read.Observe({116,73,keys[2],true,true,true,10,0,10},keys));
	CHECK(read.RecentLosses()==1 && read.LatestLoss()==WorksAsset::WestLadder && read.LossMask()==4);
	return true;
}

bool WestWallRequiresCurrentContactAndPublication() {
	using namespace IsekaiCastleBreach;
	constexpr EntityRef wall{107,4};
	constexpr MasonryHitEvidence lethal{41,9,701,EcsGameplayEventDomain::CloudbreakPractice,
		wall,true,true,true,22,0,22};
	CHECK(IsCurrentMasonryLethalHit(lethal,9,40,wall));
	CHECK(!IsCurrentMasonryLethalHit(lethal,9,41,wall)); // already consumed, even in same visit
	CHECK(!IsCurrentMasonryLethalHit(lethal,10,40,wall)); // rematch visit changed
	CHECK(!IsCurrentMasonryLethalHit(lethal,9,40,{wall.id,wall.generation+1}));
	for (unsigned change=0;change<10;++change) {
		auto hit=lethal;
		switch (change) {
		case 0: hit.domain=EcsGameplayEventDomain::Campaign; break;
		case 1: hit.domain=EcsGameplayEventDomain::CompanionPractice; break;
		case 2: hit.creation=0; break;
		case 3: hit.scopedContact=false; break; // generic death notification
		case 4: hit.hasContact=false; break;
		case 5: hit.hasDelta=false; break;
		case 6: hit.durabilityAfter=.5f; break;
		case 7: hit.damage=10.f; break;
		case 8: hit.durabilityBefore=std::numeric_limits<float>::infinity(); break;
		case 9: ++hit.target.id; break;
		}
		CHECK(!IsCurrentMasonryLethalHit(hit,9,40,wall));
	}
	for (bool pending:{false,true}) for (bool signedContact:{false,true}) for (bool probePass:{false,true}) {
		bool shapeIntact=true, publishedIntact=true, failed=false;
		unsigned trace=0;
		const auto result=ResolveMasonryOpening(pending,[&] {
			trace=trace*10+1;
			if (signedContact) shapeIntact=false;
			return signedContact;
		},[&] {
			trace=trace*10+2;
			publishedIntact=shapeIntact;
		},[&] {
			trace=trace*10+3;
			if (publishedIntact) return false;
			if (!probePass) shapeIntact=failed=true; // native inspector rolls back
			return probePass;
		},[&] {
			trace=trace*10+4;
			failed=true;
		});
		const auto open=pending && signedContact && probePass;
		CHECK(trace==(pending ? signedContact ? probePass ? 123u : 1232u : 14u : 0u));
		CHECK(result==(pending ? open ? MasonryOpening::Opened : MasonryOpening::Blocked : MasonryOpening::NoChange));
		CHECK(publishedIntact==!open);
		CHECK(StructureStatus(true,open,failed,false)==(pending ? open ? RouteStatus::Open : RouteStatus::Blocked : RouteStatus::Sealed));
		if (result==MasonryOpening::Blocked) {
			const RouteBoard noEntrances{{RouteStatus::Blocked,RouteStatus::Blocked,RouteStatus::Lost,RouteStatus::Lost}};
			CHECK(NoEntryCanOpen(noEntrances,{}));
			auto another=noEntrances;
			another[0]=RouteStatus::Open;
			CHECK(!NoEntryCanOpen(another,{}));
		}
	}
	return true;
}

bool WestWallRechecksAfterTrackedWorkIsClear() {
	using namespace IsekaiCastleBreach;
	MasonryProbeBlocker one{};
	one.Observe(true,false,0);
	CHECK(one.SingleOwner()==0);
	one.Observe(false,true,117);
	one.Observe(false,true,117);
	CHECK(one.SingleOwner()==117);
	for (const auto owner:{std::uint64_t(117),std::uint64_t(118),std::uint64_t(0)}) {
		auto mixed=one;
		mixed.Observe(false,owner!=117,owner); // bad support, other body, missing floor
		CHECK(mixed.SingleOwner()==0);
		mixed.Observe(false,true,117);
		CHECK(mixed.SingleOwner()==0);
	}
	const MasonryRetryWork retry{{117,2},480};
	CHECK(retry.Pending() && (retry.work==EntityRef{117,2}));
	CHECK(!MasonryRetryWork{}.Ready(481,true,true) && !retry.Ready(480,true,true) && !retry.Ready(479,true,true));
	using namespace IsekaiCastleMap;
	constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters,skin=kGateApproachSkin;
	const auto hull=[&](float z,float pitch=0.f) { return MarchHull({kBreachX,kCourtY,z},pitch,kGateArc.offset,kGateArc.half); };
	const auto in=ClassifyBreachWorkPassage(hull(kBreachProbeOutsideZ),radius,skin);
	const auto partlyOut=ClassifyBreachWorkPassage(hull(kBreachProbeOutsideZ-kGateArc.half.z,.10f),radius,skin);
	const auto out=ClassifyBreachWorkPassage(hull(kBreachProbeOutsideZ-2.f*kGateArc.half.z),radius,skin);
	CHECK(in==WorkSweepOccupancy::InSweep && partlyOut==WorkSweepOccupancy::InSweep && out==WorkSweepOccupancy::OutsideSweeps);
	CHECK(!ObserveMasonryWorkFailure(117,{118,2},480,in).Pending());
	CHECK(!ObserveMasonryWorkFailure(117,{117,0},480,in).Pending());
	CHECK(!ObserveMasonryWorkFailure(117,{117,2},0,in).Pending());
	CHECK(!ObserveMasonryWorkFailure(0,{117,2},480,in).Pending());
	using Map=IsekaiSiegeTestMaps::Map;
	for (const auto map:IsekaiSiegeTestMaps::kMenuMaps) {
		const bool shared=SupportsPassageWorkRecovery(map);
		CHECK(shared==(map==Map::Castle || map==Map::City));
		// Same named local probe lanes, each map on its own terrain triangles.
		for(float lane:kVerifiedBreachLanes) for(float z:{kBreachProbeOutsideZ,kBreachProbeCourtZ}) {
			const auto x=kBreachX+lane;
			CHECK(IsekaiSiegeTestMaps::InPlayArea(map,x,z));
			CHECK(std::fabs(IsekaiSiegeTestMaps::TriangleHeight(map,x,z)-SampleTerrainTriangle(x,z))<.017f);
		}
		for (const auto ref:{EntityRef{},EntityRef{117,2},EntityRef{118,2}}) {
			const auto observed=ObserveMasonryWorkFailure(one.SingleOwner(),shared?ref:EntityRef{},480,in);
			const bool registered=shared && ref==EntityRef{117,2};
			CHECK(observed.Pending()==registered);
			CHECK(!observed.Ready(480,false,true,out));
			CHECK(!observed.Ready(481,false,true,partlyOut));
			CHECK(observed.Ready(481,false,true,out)==registered);
			CHECK(observed.Ready(481,true,true,WorkSweepOccupancy::Unknown)==registered);
		}
	}
	CHECK(ClassifyGateWorkPassage(hull(kBreachProbeOutsideZ))==WorkSweepOccupancy::OutsideSweeps);
	CHECK(ClassifyBreachWorkPassage(kGateRam.Footprint(),radius,skin)==WorkSweepOccupancy::OutsideSweeps);
	CHECK(ClassifyBreachWorkPassage(hull(kBreachProbeOutsideZ),radius,0.f)==WorkSweepOccupancy::Unknown);
	CHECK(!retry.Ready(481,false,true,out)); // no initial in-sweep hull receipt
	const MasonryRetryWork moved{retry.work,retry.failedStep,in==WorkSweepOccupancy::InSweep};
	CHECK(!moved.Ready(480,false,true,out) && !moved.Ready(481,false,false,out));
	CHECK(!moved.Ready(481,false,true,partlyOut) && !moved.Ready(481,false,true,WorkSweepOccupancy::Unknown));
	CHECK(moved.Ready(481,false,true,out)); // same live, still-registered body; no retirement needed
	for (bool retires:{false,true}) for (bool leaves:{false,true}) for (bool nativeQuery:{false,true}) for (bool freshProbe:{false,true}) {
		const bool pending=moved.Ready(481,retires,nativeQuery,leaves ? out : partlyOut);
		CHECK(pending==((retires || leaves) && nativeQuery));
		unsigned publishes=0,measured=0,rejects=0;
		bool wallIntact=true,wallPublished=true;
		const auto result=ResolveMasonryOpening(pending,[&] { wallIntact=false; return true; },
			[&] { ++publishes; wallPublished=wallIntact; },[&] {
				++measured;
				if (!freshProbe) wallIntact=true; // native inspector preserves the old closed shape
				return freshProbe;
			},[&] { ++rejects; });
		CHECK(result==(pending ? freshProbe ? MasonryOpening::Opened : MasonryOpening::Blocked : MasonryOpening::NoChange));
		CHECK(wallPublished==!(pending && freshProbe) && publishes==(pending ? freshProbe ? 1u : 2u : 0u));
		CHECK(rejects==0 && measured==(pending ? 1u : 0u));
	}
	const RouteBoard noEntrances{{RouteStatus::Blocked,RouteStatus::Blocked,RouteStatus::Lost,RouteStatus::Lost}};
	CHECK(NoEntryCanOpen(noEntrances,{}));
	EntryOpeningFacts armed{};
	armed.westWaitingForClearance=retry.Pending();
	CHECK(!NoEntryCanOpen(noEntrances,armed));
	armed={};
	armed.gateWaitingForClearance=true;
	CHECK(!NoEntryCanOpen(noEntrances,armed));
	return true;
}
}

static bool WardContactUsesCurrentDamageOnly() {
	using namespace IsekaiHighridgeWardFeedback;
	Report state;
	constexpr Hit west{9,25,Street::West,true,true,true,100.f,81.f};
	CHECK(!state.Observe(west) && !state.Read(9,true));
	state.Begin(9,24);
	CHECK(state.Observe(west) && state.Read(9,true)==Bit(Street::West));
	CHECK(!state.Observe(west) && !state.Read(8,true) && !state.Read(9,false));
	for (unsigned i=0;i<10;++i) {
		auto ignored=west;
		ignored.sequence=26+i; ignored.street=Street::East;
		switch (i) {
		case 0: ++ignored.visit; break;
		case 1: ignored.street={}; break;
		case 2: ignored.street=static_cast<Street>(31); break;
		case 3: ignored.directImpact=false; break;
		case 4: ignored.contact=false; break;
		case 5: ignored.opposingRoster=false; break;
		case 6: ignored.after=ignored.before; break;
		case 7: ignored.after=ignored.before+1.f; break;
		case 8: ignored.after=-1.f; break;
		case 9: ignored.after=std::numeric_limits<float>::quiet_NaN(); break;
		}
		CHECK(!state.Observe(ignored) && state.Read(9,true)==Bit(Street::West));
	}
	state.Advance(2.f);
	CHECK(state.Observe({9,36,Street::East,true,true,true,19.f,0.f}));
	CHECK(state.Observe({9,37,Street::Rear,true,true,true,10.f,2.f}));
	CHECK(state.Read(9,true)==(Bit(Street::West)|Bit(Street::East)|Bit(Street::Rear)));
	state.Advance(3.f);
	CHECK(state.Read(9,true)==(Bit(Street::East)|Bit(Street::Rear)));
	CHECK(!state.Observe(west));
	state.Advance(std::numeric_limits<float>::infinity());
	CHECK(state.Read(9,true)==(Bit(Street::East)|Bit(Street::Rear)));
	state.Advance(2.f);
	CHECK(!state.Read(9,true));
	CHECK(state.Observe({9,38,Street::Rear,true,true,true,10.f,1.f}));
	state.Begin(10,38);
	CHECK(!state.Read(10,true) && !state.Observe({9,39,Street::West,true,true,true,3.f,1.f}));
	CHECK(state.Observe({10,40,Street::West,true,true,true,3.f,1.f}) && state.Read(10,true)==Bit(Street::West));
	for (int lang=0;lang<3;++lang) {
		const auto choose=[&](const char* zh,const char* en,const char* ja) { return std::string_view(lang==0 ? zh : lang==1 ? en : ja); };
		CHECK(!Title(choose).empty());
		for (const auto street:kStreets) CHECK(!Name(street,choose).empty());
	}
	return true;
}

int main() {
	if (!NativeReceiptsOnly() || !LiveAndSettlementUseTheSameLoss() || !WestWallRequiresCurrentContactAndPublication() ||
		!WestWallRechecksAfterTrackedWorkIsClear() || !WardContactUsesCurrentDamageOnly()) return 1;
	std::printf("Cloudbreak native-receipt feedback rules passed: %u checks (no runtime launched).\n",checks);
	return 0;
}
