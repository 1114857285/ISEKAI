#pragma once

#include <array>
#include <cstddef>

namespace IsekaiCastleBattle {

enum class UseFocus { Clear, Climbing, Mount, WaitAtMouth, OrderLadder, WaitForCrew, Operate, StationUnavailable, AwaitLanding,
	CollectArrows, WallSupplyUnavailable };
struct UseFacts {
	bool climbing=false, mouth=false, mount=false, ladder=false, order=false, station=false, operate=false;
	bool awaitingLanding=false;
};

constexpr UseFocus ResolveUseFocus(UseFacts facts) {
	if (facts.awaitingLanding) return UseFocus::AwaitLanding;
	if (facts.climbing) return UseFocus::Climbing;
	if (facts.mouth) return facts.mount ? UseFocus::Mount : UseFocus::WaitAtMouth;
	if (facts.ladder) return facts.order ? UseFocus::OrderLadder : UseFocus::WaitForCrew;
	if (facts.station) return facts.operate ? UseFocus::Operate : UseFocus::StationUnavailable;
	return UseFocus::Clear;
}
constexpr bool CanWithdrawAt(UseFocus focus,bool inputSuppressed,bool hasPlayer,bool armed) {
	return focus==UseFocus::Clear && !inputSuppressed && hasPlayer && armed;
}
// A single key hold cannot move from one action/context to another. This
// includes walking away from a locked ladder with the key still down.
constexpr bool UpdateWithdrawArmed(bool armed,bool keyHeld,UseFocus focus,bool inputSuppressed) {
	return !keyHeld || (armed && focus==UseFocus::Clear && !inputSuppressed);
}

enum class ArrowReserve { None, WestWall, EastWall, Armoury };
constexpr ArrowReserve ArrowReserveForRack(std::size_t rack, bool armouryEnabled) {
	if (rack==0) return ArrowReserve::WestWall;
	if (rack==1) return ArrowReserve::EastWall;
	if (rack==2 && armouryEnabled) return ArrowReserve::Armoury;
	return ArrowReserve::None;
}
template<class Legacy,class City>
constexpr unsigned ReadArrowReserveStock(std::size_t rack,bool cityBay,Legacy&& legacy,City&& city) {
	// A city bay and an original wall rack can share the same wing number.
	// Do not substitute legacy stock if the city lookup is unavailable.
	if (cityBay) return rack<2u ? city(rack) : 0u;
	return legacy(rack);
}
template<class Choose>
constexpr auto ArrowReserveName(ArrowReserve site,Choose choose) {
	switch (site) {
	case ArrowReserve::WestWall: return choose("西翼箭库", "WEST ARROW RESERVE", "西翼の矢備蓄");
	case ArrowReserve::EastWall: return choose("东翼箭库", "EAST ARROW RESERVE", "東翼の矢備蓄");
	case ArrowReserve::Armoury: return choose("军械库箭箱", "ARMOURY ARROW CHEST", "兵器庫の矢箱");
	default: return choose("", "", "");
	}
}

// Friendly orders, not a detector of enemy presence or a proof of arrival.
enum class CounterpushNotice { None, RallyAtGate, RallyAtBreach, PushFromGate, PushFromBreach, Recall };
template<class Choose>
constexpr auto CounterpushNoticeText(CounterpushNotice notice,Choose choose) {
	switch (notice) {
	case CounterpushNotice::RallyAtGate: return choose("正门：集结预备队","RALLY AT MAIN GATE","正門：予備隊集結");
	case CounterpushNotice::RallyAtBreach: return choose("西墙：集结预备队","RALLY AT WEST BREACH","西の破口：予備隊集結");
	case CounterpushNotice::PushFromGate: return choose("预备队从正门出击","SORTIE VIA MAIN GATE","予備隊：正門から出撃");
	case CounterpushNotice::PushFromBreach: return choose("预备队从西墙缺口出击","SORTIE VIA WEST BREACH","予備隊：西の破口から出撃");
	case CounterpushNotice::Recall: return choose("出击队正在回防","SORTIE RETURNING","出撃隊が帰還中");
	default: return choose("","","");
	}
}

enum class RouteStatus { Unknown, Sealed, Waiting, Working, Open, Busy, NeedsCrew, Blocked, Lost };
using RouteBoard=std::array<RouteStatus,4>; // gate, west wall, west ladder, east ladder
constexpr RouteStatus StructureStatus(bool signedTarget,bool open,bool failed,bool transitioning) {
	if (failed) return RouteStatus::Blocked;
	if (open) return RouteStatus::Open;
	if (!signedTarget) return RouteStatus::Unknown;
	return transitioning ? RouteStatus::Working : RouteStatus::Sealed;
}
constexpr RouteStatus LadderStatus(bool available,bool open,bool accepting,bool started,bool waitingCrew,bool blocked) {
	if (!available) return RouteStatus::Lost;
	if (open) return accepting ? RouteStatus::Open : RouteStatus::Busy;
	if (waitingCrew) return RouteStatus::NeedsCrew;
	if (blocked) return RouteStatus::Blocked;
	return started ? RouteStatus::Working : RouteStatus::Waiting;
}
enum class LadderPublication { Unpublished, Open, Retired };
struct LadderRouteFacts {
	bool bound=false, gearAvailable=false;
	LadderPublication publication=LadderPublication::Unpublished;
	bool accepting=false, started=false, waitingCrew=false, blocked=false;
};
constexpr RouteStatus ReadLadderRouteStatus(LadderRouteFacts facts) {
	// Unbound or stale data cannot establish that a route was lost. A bound
	// device that disappears, however, is not an unknown route in this visit.
	if (!facts.bound) return RouteStatus::Unknown;
	return LadderStatus(facts.gearAvailable && facts.publication!=LadderPublication::Retired,
		facts.publication==LadderPublication::Open,facts.accepting,facts.started,facts.waitingCrew,facts.blocked);
}
struct EntryOpeningFacts {
	bool ramCanOpenGate=false;
	bool liveGate=false, liveWestWall=false;
	bool arcCanFire=false, arcInFlight=false;
	bool arcCanDeploy=false;
	bool gateWaitingForClearance=false,westWaitingForClearance=false;
};

constexpr bool CountsAsOpeningFlight(bool active,bool signedArcRelease,bool attackingFaction,bool cinder) {
	return active && signedArcRelease && attackingFaction && cinder;
}

constexpr bool NoEntryCanOpen(const RouteBoard& board,EntryOpeningFacts works) {
	if ((board[0]==RouteStatus::Blocked && works.gateWaitingForClearance) ||
		(board[1]==RouteStatus::Blocked && works.westWaitingForClearance)) return false;
	const bool gateTarget=board[0]==RouteStatus::Sealed && works.liveGate;
	const bool westTarget=board[1]==RouteStatus::Sealed && works.liveWestWall;
	if ((gateTarget && works.ramCanOpenGate) ||
		((gateTarget || westTarget) && (works.arcCanFire || works.arcInFlight || works.arcCanDeploy)))
		return false;
	const auto sealed=[](RouteStatus v) { return v==RouteStatus::Sealed || v==RouteStatus::Blocked; };
	return sealed(board[0]) && sealed(board[1]) && board[2]==RouteStatus::Lost && board[3]==RouteStatus::Lost;
}

} // namespace IsekaiCastleBattle
