#pragma once

#include "IsekaiCastleBattleRules.h"
#include "IsekaiSiegeTestMapId.h"

#include <cmath>
#include <optional>
#include <string>

namespace IsekaiCastleBattle {

// Order of the ordinary visit's native gates. A later check must not invent
// a result when an earlier prerequisite was not published or did not pass.
enum class AdmissionStage {
	Waiting, NativeQueries, ClosedGate, WestLadder, EastLadder,
	IntactWall, FixtureIdentity, Geometry, Formation, Release, Ready
};

inline bool HasArrivalFooting(bool grounded,float feetY,float motorGroundY) {
	return grounded && std::isfinite(feetY) && std::isfinite(motorGroundY) &&
		std::fabs(feetY-motorGroundY)<=.075f;
}

// A failed native attempt may need real fixed steps to clear. Keep the
// original deadline, but don't re-run all spatial validation every step.
class AdmissionProbeSchedule {
public:
	static constexpr double Deadline=1.4, RetryGap=.12;
	bool Advance(float fixedDt,bool hasFooting) {
		if (Expired() || !std::isfinite(fixedDt) || fixedDt<=0.f) return false;
		elapsed_+=fixedDt;
		if (!hasFooting) { groundedSamples_=0; return false; }
		if (groundedSamples_<2) ++groundedSamples_;
		if (!Settled() || (elapsed_<nextProbe_ && !Expired())) return false;
		nextProbe_=elapsed_+RetryGap;
		++checks_;
		return true; // the deadline step gets one final fresh attempt, never an old receipt
	}
	bool Settled() const { return groundedSamples_>=2; }
	bool Expired() const { return elapsed_+1.e-7>=Deadline; }
	unsigned Checks() const { return checks_; }
private:
	double elapsed_=0, nextProbe_=0;
	unsigned groundedSamples_=0, checks_=0;
};

template<class Gate,class West,class East>
constexpr AdmissionStage ProbeAdmissionWorksInOrder(bool queries,Gate gate,West west,East east) {
	if (!queries) return AdmissionStage::NativeQueries;
	if (!gate()) return AdmissionStage::ClosedGate;
	if (!west()) return AdmissionStage::WestLadder;
	if (!east()) return AdmissionStage::EastLadder;
	return AdmissionStage::Ready;
}

constexpr AdmissionStage FirstWorksGate(bool queries, bool closedGate, bool west, bool east) {
	return ProbeAdmissionWorksInOrder(queries,[=] { return closedGate; },[=] { return west; },[=] { return east; });
}

constexpr bool IsCurrentAdmissionProbe(std::uint64_t attemptStep,std::uint64_t observedStep) {
	return attemptStep != 0 && attemptStep == observedStep;
}

// Diagnostic values only: no native receipt, object handle, or way to grant entry.
struct AdmissionFailureSample {
	std::uint64_t step = 0;
	AdmissionStage stage = AdmissionStage::Waiting;
	std::string reason;
	std::uint64_t contactOwner = 0;
	std::size_t failedSlot = kRosterSize;
	unsigned rosterFailure = 0;
};

class AdmissionFailureHistory {
public:
	bool Record(std::uint64_t probeStep, AdmissionStage stage, const char* reason = nullptr,
		std::uint64_t owner = 0, std::size_t slot = kRosterSize, unsigned rosterFailure = 0) {
		// No original probe took place in Waiting / NativeQueries; do not
		// overwrite measured failures with the status at time of reporting.
		if (probeStep<=latest_.step || stage<AdmissionStage::ClosedGate || stage>=AdmissionStage::Ready) return false;
		latest_={probeStep,stage,reason ? reason : "not_observed",owner,slot,rosterFailure};
		if (!first_.step) first_=latest_;
		return true;
	}
	const AdmissionFailureSample& First() const { return first_; }
	const AdmissionFailureSample& Latest() const { return latest_; }
private:
	AdmissionFailureSample first_{}, latest_{};
};

constexpr const char* AdmissionStageKey(AdmissionStage stage) {
	switch (stage) {
	case AdmissionStage::Waiting: return "waiting";
	case AdmissionStage::NativeQueries: return "native_queries";
	case AdmissionStage::ClosedGate: return "closed_gate";
	case AdmissionStage::WestLadder: return "west_ladder";
	case AdmissionStage::EastLadder: return "east_ladder";
	case AdmissionStage::IntactWall: return "intact_wall";
	case AdmissionStage::FixtureIdentity: return "fixture_identity";
	case AdmissionStage::Geometry: return "geometry";
	case AdmissionStage::Formation: return "formation";
	case AdmissionStage::Release: return "release";
	case AdmissionStage::Ready: return "ready";
	}
	return "unknown";
}

enum class AdmissionEntryIssue : std::uint8_t {
	None, HostUnavailable, StaleArenaMarker, RematchOrigin, RematchQueue,
	TravelRevision, Terrain, GatehouseArt, RoomShellArt, SiegeArt, InteriorArt,
	GameplayScope, BattlefieldMount, SiegeFixtures, MasonryFixture, PlayerChanged, SourceDeploymentChanged
};

// The same entity and world can survive undeploy/redeploy while resources
// are preparing. The original menu confirmation belongs to its old deployment.
constexpr AdmissionEntryIssue InspectSourceDeployment(std::optional<std::uint64_t> reserved,
	std::uint64_t live, bool deployed) {
	if (!deployed || !reserved || *reserved!=live) return AdmissionEntryIssue::SourceDeploymentChanged;
	return CanBeginTravel(live) ? AdmissionEntryIssue::None : AdmissionEntryIssue::TravelRevision;
}

constexpr const char* AdmissionEntryIssueKey(AdmissionEntryIssue issue) {
	switch (issue) {
	case AdmissionEntryIssue::HostUnavailable: return "stale_entry_or_host_unavailable";
	case AdmissionEntryIssue::StaleArenaMarker: return "stale_arena_marker";
	case AdmissionEntryIssue::RematchOrigin: return "rematch_origin_not_rebound";
	case AdmissionEntryIssue::RematchQueue: return "rematch_entrance_unavailable";
	case AdmissionEntryIssue::TravelRevision: return "player_movement_visit_exhausted";
	case AdmissionEntryIssue::Terrain: return "terrain_load";
	case AdmissionEntryIssue::GatehouseArt: return "gatehouse_asset_load";
	case AdmissionEntryIssue::RoomShellArt: return "room_shell_asset_load";
	case AdmissionEntryIssue::SiegeArt: return "siege_asset_load";
	case AdmissionEntryIssue::InteriorArt: return "interior_asset_load";
	case AdmissionEntryIssue::GameplayScope: return "gameplay_scope_already_owned";
	case AdmissionEntryIssue::BattlefieldMount: return "battlefield_mount";
	case AdmissionEntryIssue::SiegeFixtures: return "siege_fixtures";
	case AdmissionEntryIssue::MasonryFixture: return "masonry_fixture";
	case AdmissionEntryIssue::PlayerChanged: return "player_movement_visit_changed_during_mount";
	case AdmissionEntryIssue::SourceDeploymentChanged: return "player_movement_visit_changed_during_preparation";
	default: return nullptr;
	}
}

enum class AdmissionReturnKind : std::uint8_t { None, Cancelled, Blocked, BeforeDeployment, RematchCancelled };
struct AdmissionReturnNotice {
	std::uint64_t visit=0, world=0;
	EntityRef player{};
	std::uint32_t arenaNode=0;
	std::optional<IsekaiSiegeTestMaps::Map> map;
	Side side=Side::Attackers;
	AdmissionReturnKind kind=AdmissionReturnKind::None;
	AdmissionStage stage=AdmissionStage::Waiting;
	AdmissionEntryIssue issue=AdmissionEntryIssue::None;

	// The same stable entrance may have a different visual entity after
	// scenery remount. Never attach an old result to a new player/world.
	constexpr bool IsVisibleAt(std::uint64_t currentWorld,EntityRef actor,std::uint32_t node) const {
		const bool beforeDeployment=kind==AdmissionReturnKind::BeforeDeployment;
		const bool hasResult=beforeDeployment ? stage==AdmissionStage::Waiting && AdmissionEntryIssueKey(issue)!=nullptr :
			issue==AdmissionEntryIssue::None && (kind==AdmissionReturnKind::Cancelled ||
				(kind==AdmissionReturnKind::RematchCancelled && stage==AdmissionStage::Waiting) ||
				(kind==AdmissionReturnKind::Blocked && stage!=AdmissionStage::Ready));
		return hasResult && visit!=0 && world==currentWorld && player.Valid() && actor==player && IsSide(side) &&
			map && IsekaiSiegeTestMaps::IsKnown(*map) &&
			arenaNode!=0 && arenaNode==node;
	}
};

template<class Text>
std::string AdmissionFailureMessage(IsekaiSiegeTestMaps::Map map,const char* detail,Text&& text) {
	std::string message=IsekaiSiegeTestMaps::Name(map,text);
	message+=text("未开战：", " did not deploy: ", "は未開戦：");
	message+=detail;
	return message;
}

template<class Text>
std::string AdmissionHistoryPrefix(IsekaiSiegeTestMaps::Map map,Side side,Text&& text) {
	std::string message=text("上次 ","Last: ","前回：");
	message+=IsekaiSiegeTestMaps::Name(map,text);
	message+=side==Side::Defenders ? text(" · 守方："," · Defending: ","・守備：") :
		text(" · 攻方："," · Attacking: ","・攻撃：");
	return message;
}

constexpr bool DeploysOnFortressDeck(const Slot& slot) {
	if (slot.side != Side::Defenders) return false;
	return slot.formation == Formation::WallWalk || slot.formation == Formation::WallGuard ||
		slot.formation == Formation::EngineDetail;
}

constexpr bool MatchesDeploymentSurface(const Slot& slot, bool onTerrain, bool onFortressDeck) {
	return DeploysOnFortressDeck(slot) ? onFortressDeck && !onTerrain : onTerrain && !onFortressDeck;
}

}
