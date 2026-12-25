#include "../../IsekaiCastleCounterpush.h"
#include "../../IsekaiCastleFrontPresence.h"
#include "../../IsekaiMistbankStreetOrders.h"

#include <cstdio>
#include <cstdlib>
#include <string_view>

using namespace IsekaiCastleMap;
static unsigned checks=0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { \
	std::fprintf(stderr,"counterpush recall line %d: %s\n",__LINE__,#__VA_ARGS__); std::exit(1); \
} } while (false)

static void VerifyMistbankDuty() {
	using namespace IsekaiCastleBattle;
	const auto roster=BuildRoster(Side::Defenders);
	constexpr std::size_t count=kRosterSize-kAttackerCount;
	std::array<std::size_t,count> free{};
	std::array<std::size_t,IsekaiMistbankDistrict::kRooms> room{};
	std::size_t freeCount=0,roomCount=0;
	for (std::size_t j=0;j<count;++j) {
		const auto& slot=roster[j+kAttackerCount];
		if (!CourtWallResponseEligible(slot)) continue;
		if (IsekaiMistbankDistrict::ReservePost(slot)) {
			CHECK(roomCount<room.size());
			room[roomCount++]=j;
			CHECK(!IsekaiMistbankDistrict::CanLendToCounterpush(slot,false));
		} else {
			free[freeCount++]=j;
			CHECK(IsekaiMistbankDistrict::CanLendToCounterpush(slot,false));
			CHECK(!IsekaiMistbankDistrict::CanLendToCounterpush(slot,true));
		}
	}
	CHECK(roomCount==room.size() && freeCount>=5);
	using CandidateCosts=std::array<std::array<float,3>,count>;
	const auto match=[&](bool includeFree) {
		CandidateCosts costs{};
		for (auto& row:costs) row.fill((std::numeric_limits<float>::infinity)());
		const auto add=[&](std::size_t j,bool climbing,float estimate){
			if (IsekaiMistbankDistrict::CanLendToCounterpush(roster[j+kAttackerCount],climbing))
				costs[j].fill(estimate);
		};
		// Posted guards and committed riders are cheaper than the free
		// officers in the fixture. They must be absent before matching.
		for (const auto j:room) add(j,false,1.f);
		add(free[0],true,2.f); // ascending
		add(free[1],true,2.f); // descending
		if (includeFree) for (std::size_t n=2;n<5;++n) add(free[n],false,6.f);
		return MatchCounterpushFile(costs);
	};
	const auto blocked=match(false);
	CHECK(std::all_of(blocked.begin(),blocked.end(),[=](auto j){return j==count;}));
	const auto cleared=match(true);
	CHECK(std::count_if(cleared.begin(),cleared.end(),[=](auto j){return j<count;})==3);
	for (std::size_t i=2;i<5;++i)
		CHECK(std::count(cleared.begin(),cleared.end(),free[i])==1);
	CounterpushFacts facts{};
	facts.front.attackers=facts.front.outsideAttackers=16;
	facts.front.defenders=40; facts.front.wallDefenders=12; facts.front.courtDefenders=28;
	facts.openings[0]={true,4,4,4,0};
	CounterpushDecision order;
	order.Advance(facts,4.f,true);
	CHECK(!order.GuardFront() && !order.Front());
	facts.openings[0].readyReserves=3;
	order.Advance(facts,1.f,true);
	CHECK(order.Notice()==CounterpushNotice::RallyAtGate);
	order.Advance(facts,2.f,true);
	CHECK(order.Notice()==CounterpushNotice::PushFromGate);
	facts.openings[0].usable=false;
	order.Advance(facts,.25f,false);
	CHECK(order.Notice()==CounterpushNotice::Recall);
}

static void VerifyOccupiedGroundEntry() {
	using namespace IsekaiCastleBattle;
	using Map=IsekaiSiegeTestMaps::Map;
	for (const auto map:{Map::Castle,Map::City}) for (const auto opening:{CourtFront::Gate,CourtFront::WestBreach}) {
		const bool gate=opening==CourtFront::Gate;
		const auto other=gate ? CourtFront::WestBreach : CourtFront::Gate;
		const float x=CounterpushLanes(opening)[1].x,z=kFrontOuterZ+.20f;
		const Point inMouth{x,IsekaiSiegeTestMaps::TriangleHeight(map,x,z),z};
		const Point outside{x,IsekaiSiegeTestMaps::TriangleHeight(map,x,kFrontOuterZ-.2f),kFrontOuterZ-.2f};
		const auto* perimeter=map==Map::Castle ? &IsekaiHighridgePerimeter::For(true) : nullptr;
		CHECK(ReadFrontPresence(inMouth,true,false,true,perimeter,map==Map::City).place==FrontPlace::Outside);
		CHECK(CounterpushGroundPassageOccupied(inMouth,true,gate,!gate));
		CHECK(CounterpushGroundPassageOccupied(inMouth,true,true,true));
		CHECK(!CounterpushGroundPassageOccupied(inMouth,true,!gate,gate));
		CHECK(!CounterpushGroundPassageOccupied(inMouth,false,true,true));
		CHECK(!CounterpushGroundPassageOccupied(outside,true,true,true));
		CHECK(CounterpushThreat(outside,opening)); // outside still provokes the original counterattack
		CHECK(!CounterpushGroundPassageOccupied({x,kWallWalkY,z},true,true,true));
		CHECK(!CounterpushGroundPassageOccupied({27.f,inMouth.y,z},true,true,true));
		CounterpushFacts f{};
		f.front.attackers=f.front.outsideAttackers=16;
		f.front.defenders=40;
		f.front.wallDefenders=12;
		f.front.courtDefenders=28;
		// A viable sortie uses the *other* opening, not the invaded passage.
		f.openings[static_cast<unsigned>(other)]={true,4,4,4,3};
		CHECK(CounterpushCanPrepare(f));
		CounterpushDecision command,baseline;
		command.Advance(f,2.75f,true);
		baseline=command;
		baseline.Advance(f,.25f,true);
		CHECK(baseline.Front()==other);
		CHECK(command.GuardFront()==other && !command.Front());
		f.attackerInGroundPassage=CounterpushGroundPassageOccupied(inMouth,true,true,true);
		CHECK(!CounterpushCanPrepare(f) && CounterpushHomeThreatened(f));
		command.ProtectOccupiedHome(f); // no timer advance or global population changes
		CHECK(command.Notice()==CounterpushNotice::None && !command.GuardFront());
		command.Advance(f,4.f,true);
		CHECK(!command.Front() && !command.GuardFront());
		f.attackerInGroundPassage=CounterpushGroundPassageOccupied(outside,true,true,true);
		command.Advance(f,.25f,true);
		CHECK(command.GuardFront()==other && !command.Front()); // lost rally time is not inherited
		command.Advance(f,2.75f,true);
		CHECK(command.Front()==other && !command.Recalling());
		f.attackerInGroundPassage=true;
		command.ProtectOccupiedHome(f);
		CHECK(command.Front()==other && command.Recalling() && command.Notice()==CounterpushNotice::Recall);
		command.Advance(f,.25f,false);
		CHECK(command.Front()==other && command.Recalling());
		command.Advance(f,.25f,true);
		CHECK(command.Notice()==CounterpushNotice::None && !command.Front());
	}
}

static void VerifyLiveGarrison() {
	using namespace IsekaiCastleBattle;
	using Map=IsekaiSiegeTestMaps::Map;
	const auto roster=BuildRoster(Side::Defenders);
	for (const auto map:{Map::Castle,Map::City}) for (const auto front:{CourtFront::Gate,CourtFront::WestBreach}) {
		const auto index=static_cast<unsigned>(front);
		CounterpushFacts facts{};
		facts.front.attackers=facts.front.outsideAttackers=16;
		facts.front.defenders=40;
		facts.front.wallDefenders=12;
		facts.front.courtDefenders=28;
		const auto& opening=facts.openings[index];
		const auto sample=[&](unsigned ready,bool occupy,bool grounded) {
			facts.openings[index]={true,4,0,0,3};
			for (const auto& slot:roster) if (const auto duty=CourtReserveDuty(slot); duty && duty->front==front) {
				if (duty->post>=3u) continue; // same three real guard posts for each case
				auto feet=CourtGuardPost(*duty);
				if (!occupy && duty->post==2u) feet.z+=1.5f;
				feet.y=IsekaiSiegeTestMaps::TriangleHeight(map,feet.x,feet.z);
				CHECK(OnCourtyardResponseFloor(feet,true));
				const auto* perimeter=map==Map::Castle ? &IsekaiHighridgePerimeter::For(front==CourtFront::WestBreach) : nullptr;
				CHECK(ReadFrontPresence(feet,true,false,front==CourtFront::WestBreach,perimeter,map==Map::City).place==FrontPlace::Court);
				ObserveCounterpushGuard(facts,*duty,feet,
					grounded || duty->post!=2u,duty->post<ready);
			}
		};
		CHECK(CounterpushCanPrepare(facts));
		sample(2,true,true); // third is standing in the correct spot, but cannot hold this post
		CHECK(opening.availableGuards==2 && opening.postedGuards==2);
		CounterpushDecision noGarrison;
		noGarrison.Advance(facts,4.f,true);
		CHECK(!noGarrison.Front() && !noGarrison.GuardFront());
		sample(3,false,true); // reachable backup not yet occupying its assigned spot
		CHECK(opening.availableGuards==3 && opening.postedGuards==2);
		noGarrison.Advance(facts,4.f,true);
		CHECK(!noGarrison.Front() && noGarrison.GuardFront()==front);
		sample(3,true,false); // same third guard over the post, still in the air
		CHECK(opening.availableGuards==2 && opening.postedGuards==2);
		sample(3,true,true);
		CHECK(opening.availableGuards==3 && opening.postedGuards==3);
		noGarrison.Advance(facts,2.75f,true);
		CHECK(!noGarrison.Front());
		noGarrison.Advance(facts,.25f,true);
		CHECK(noGarrison.Front()==front && !noGarrison.Recalling());
		sample(2,true,true);
		noGarrison.Advance(facts,.25f,false);
		CHECK(noGarrison.Front()==front && !noGarrison.Recalling()); // keep the original active-sortie allowance
		sample(1,true,true);
		CHECK(opening.availableGuards==1 && opening.postedGuards==1);
		noGarrison.Advance(facts,.25f,false);
		CHECK(noGarrison.Front()==front && noGarrison.Recalling());
		noGarrison.Advance(facts,.25f,true);
		CHECK(!noGarrison.Front() && !noGarrison.GuardFront());

		const CourtGuardDuty third{front,2};
		auto wrongFloor=CourtGuardPost(third);
		wrongFloor.y+=.27f; // old wider vertical tolerance treated this as at the post
		CounterpushFacts invalid{};
		ObserveCounterpushGuard(invalid,third,wrongFloor,true,true);
		CHECK(!invalid.openings[index].availableGuards && !invalid.openings[index].postedGuards);
		CHECK(!facts.openings[1u-index].postedGuards && !facts.openings[1u-index].availableGuards);
	}
}

int main() {
	using Notice=IsekaiCastleBattle::CounterpushNotice;
	LadderApronRoute::Obstacles empty{};
	LadderApronRoute apron(empty);
	for (const auto front:{CourtFront::Gate,CourtFront::WestBreach}) {
		const bool gate=front==CourtFront::Gate, breach=!gate;
		const auto lane=CounterpushLanes(front)[1];
		const auto other=CounterpushLanes(gate ? CourtFront::WestBreach : CourtFront::Gate)[1];
		const Point outside{lane.x,kCourtY,kGuardReentryAlignZ-2.f};
		const Point throat{lane.x,kCourtY,kFrontOuterZ+.20f};
		const Point justIn{lane.x,kCourtY,kCourtGuardFront+.02f};
		const Point exit{lane.x,kCourtY,GroundEntryExitZ(front)-.10f};
		CHECK(OnCourtyardResponseFloor(justIn,true) && !CounterpushReturnedToCourt(justIn,true));
		CHECK(!CounterpushReturnedToCourt(justIn,true,front));
		CHECK(CounterpushReturnedToCourt(exit,true,front) && !CounterpushReturnedToCourt(exit,false,front));
		CHECK(!CounterpushReturnedToCourt({exit.x,kWallWalkY,exit.z},true,front));
		const auto over=PlanCounterpushRecall(throat,true,gate,breach,empty,apron,lane);
		CHECK(over && over->front==front && over->goal.z==GroundEntryExitZ(front));
		const auto retain=PlanCounterpushRecall(justIn,true,false,false,empty,apron,other,front);
		CHECK(retain && retain->front==front && retain->goal.x==justIn.x && retain->goal.z==GroundEntryExitZ(front));
		CHECK(!PlanCounterpushRecall(exit,true,gate,breach,empty,apron,lane,front));
		CHECK(!PlanCounterpushRecall(throat,true,false,false,empty,apron,lane)); // can't invent an outside passage
		const auto alternative=PlanCounterpushRecall(outside,true,!gate,!breach,empty,apron,lane);
		CHECK(alternative && alternative->front==other.front);
		const Point alternateInterior{other.x,kCourtY,kCourtGuardFront+.03f};
		const auto actual=PlanCounterpushRecall(alternateInterior,true,gate,breach,empty,apron,lane,alternative->front);
		CHECK(actual && actual->front==alternative->front && actual->goal.z==GroundEntryExitZ(other.front));
		auto blocked=empty;
		blocked[0]=Bounds{{justIn.x-.12f,kCourtY,justIn.z+.30f},{justIn.x+.12f,kCourtY+2.f,justIn.z+.60f}};
		CHECK(!PlanCounterpushRecall(justIn,true,gate,breach,blocked,apron,lane,front));
		CHECK(!CounterpushReturnedToCourt(justIn,true,front)); // blocked inward leg cannot finish recall

		CounterpushFacts f{};
		f.front.attackers=f.front.outsideAttackers=16;
		f.front.defenders=40; f.front.wallDefenders=12; f.front.courtDefenders=28;
		f.openings[static_cast<unsigned>(front)]={true,4,4,4,3};
		const auto rally=gate ? Notice::RallyAtGate : Notice::RallyAtBreach;
		const auto push=gate ? Notice::PushFromGate : Notice::PushFromBreach;
		CounterpushDecision command;
		CHECK(command.Notice()==Notice::None && !command.EndIfDetachmentLost(false));
		command.Advance(f,.25f,true);
		CHECK(command.GuardFront()==front && command.Notice()==rally && !command.EndIfDetachmentLost(false));
		for (int i=1;i<12;++i) command.Advance(f,.25f,true);
		CHECK(command.Front()==front && !command.Recalling() && command.Notice()==push);
		// The strategic snapshot is still favorable. Before fixing this, the
		// guard could keep waiting for the old sortie until its 18 s timeout.
		auto lost=command;
		lost.Advance(f,.25f,true);
		CHECK(lost.Front()==front && lost.Notice()==push);
		CHECK(lost.EndIfDetachmentLost(false));
		CHECK(!lost.Front() && !lost.GuardFront() && !lost.Recalling() && lost.Notice()==Notice::None);
		for (int i=0;i<19;++i) lost.Advance(f,.25f,true);
		CHECK(lost.Notice()==Notice::None);
		lost.Advance(f,.25f,true);
		CHECK(!lost.Front() && lost.Notice()==rally); // cooldown finishes; a fresh rally is still needed
		CHECK(!command.EndIfDetachmentLost(true)); // one surviving member still owns its order
		++f.front.courtAttackers; --f.front.outsideAttackers;
		command.Advance(f,.25f,CounterpushReturnedToCourt(justIn,true,front));
		CHECK(command.Front()==front && command.Recalling() && command.Notice()==Notice::Recall);
		CHECK(!command.EndIfDetachmentLost(true));
		auto recallLost=command;
		CHECK(recallLost.EndIfDetachmentLost(false) && recallLost.Notice()==Notice::None && !recallLost.GuardFront());
		command.Advance(f,.25f,CounterpushReturnedToCourt(exit,true,front));
		CHECK(!command.Front() && !command.Recalling() && command.Notice()==Notice::None);
	}
	for (std::size_t lang=0;lang<3;++lang) {
		const auto loc=[lang](const char* zh,const char* en,const char* ja) {
			return std::array<std::string_view,3>{zh,en,ja}[lang];
		};
		using IsekaiCastleBattle::CounterpushNoticeText;
		constexpr auto states=std::array{Notice::RallyAtGate,Notice::RallyAtBreach,Notice::PushFromGate,Notice::PushFromBreach,Notice::Recall};
		CHECK(CounterpushNoticeText(Notice::None,loc).empty());
		for (std::size_t i=0;i<states.size();++i) {
			const auto label=CounterpushNoticeText(states[i],loc);
			CHECK(!label.empty() && label.size()<=48 && label.find('\n')==std::string_view::npos);
			for (std::size_t j=0;j<i;++j) CHECK(label!=CounterpushNoticeText(states[j],loc));
		}
	}
	VerifyMistbankDuty();
	VerifyOccupiedGroundEntry();
	VerifyLiveGarrison();
	std::printf("Castle counterpush: %u source checks for both exits, lost detachments, recall and three-language cues\n",checks);
}
