#pragma once

#include "IsekaiCastleBowCover.h"
#include "IsekaiCastleLadderApproach.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "IsekaiSiegeRound.h"

#include <string_view>

namespace IsekaiHighridgeLadderShelter {
using namespace IsekaiCastleMap;
using Actor=IsekaiSiege::EntityRef;
using Map=IsekaiSiegeTestMaps::Map;

inline constexpr const FieldScreen* QueueScreen(Map map,std::size_t wing) {
	if (wing>=kHighridgeFootScreens.size()) return nullptr;
	if (map==Map::Castle) return &kHighridgeFootScreens[wing];
	if (map==Map::City) return &kMistbankFootScreens[wing];
	return nullptr;
}

inline Point Torso(Point shelter) {
	return {shelter.x,shelter.y+1.80f*.60f,shelter.z};
}

inline bool InLocalQueue(Map map,std::size_t wing,Point feet) {
	const auto* board=QueueScreen(map,wing);
	if (!board || !std::isfinite(feet.y) || !LadderApronRoute::OnApron(feet)) return false;
	const auto& site=*board;
	const auto& ladder=kClimbingRoutes[wing];
	const auto shelter=FieldScreenShelter(site);
	const auto footprint=FieldScreenFootprint(site);
	const auto queue=LadderQueueAnchor(ladder,true);
	const float side=wing==0 ? -1.f : 1.f;
	// A local pocket between the back of the screen and the ladder's existing
	// open queue; never divert a company still coming up from camp.
	return side*feet.x>=side*ladder.foot.x-kLadderCrewX &&
		side*(feet.x-site.x)<=kFieldScreenWidthMeters*.5f+LadderApronRoute::Clearance &&
		feet.z>=shelter.z-kFieldScreenWidthMeters &&
		feet.z<=(std::max)(queue.z,footprint.upper.z);
}
inline bool InLocalQueue(std::size_t wing,Point feet) { return InLocalQueue(Map::Castle,wing,feet); }

// Ground reports are only used by the city's shelter seats; they do not
// retarget the squads that suppress a confirmed shooter from the ladders.
inline std::optional<std::size_t> CityGroundThreatWing(Map map,Point feet,bool grounded,
	const std::array<bool,2>& ready) {
	if (map!=Map::City || !grounded) return {};
	for (std::size_t wing=0;wing<ready.size();++wing)
		if (ready[wing] && InLocalQueue(map,wing,feet)) return wing;
	return {};
}

inline std::optional<std::size_t> CityAssaultBowShelterWing(Map map,const Slot& slot,
	Point feet,bool groundedOutside,bool hasBow) {
	if (map!=Map::City || !groundedOutside || !hasBow || !std::isfinite(feet.y) ||
		!LadderApronRoute::OnApron(feet)) return {};
	const auto wing=AssaultBowWing(slot);
	if (!wing) return {};
	const auto post=AssaultBowPost(slot);
	const auto shelter=FieldScreenShelter(kMistbankFootScreens[*wing]);
	// The infantry pocket stops before both of the eastern firing rows.
	// Bind a bow's local cover request to its actual post-to-screen transfer.
	const auto between=[](float at,float a,float b) {
		return at>=(std::min)(a,b)-kBowResumeMeters && at<=(std::max)(a,b)+kBowResumeMeters;
	};
	return between(feet.x,post.x,shelter.x) && between(feet.z,post.z,shelter.z) &&
		std::fabs(feet.y-SampleTerrainTriangle(feet.x,feet.z))<=.22f ? wing : std::nullopt;
}

inline constexpr bool CanOfferAssaultBowShelter(bool recentGroundPressure,bool inCommittedRoute,bool freeToMove) {
	return recentGroundPressure && !inCommittedRoute && freeToMove;
}

inline constexpr bool CanRecordCityPlayerArrow(Map map,bool groundReport,bool defendingPlayer,bool actualBowRelease,
	std::uint64_t shot,std::uint64_t visitBaseline,std::uint64_t latestShot) {
	return map==Map::City && groundReport && defendingPlayer && actualBowRelease && shot>visitBaseline && shot>latestShot;
}

// Retain the last evidenced firing line only while the source is still in
// that footprint. A relocated player must create new pressure from the new line.
inline bool PlayerArrowLineCurrent(Point feet,Point releasesAt,float halfWidth,float halfDepth) {
	return std::isfinite(halfWidth) && std::isfinite(halfDepth) && halfWidth>0.f && halfDepth>0.f &&
		std::fabs(feet.x-releasesAt.x)<=halfWidth && std::fabs(feet.z-releasesAt.z)<=halfDepth &&
		std::fabs(feet.y-releasesAt.y)<=.22f;
}

// Missing or no longer qualified shooters can be skipped. A live shooter
// whose lane is not covered is a real negative, not missing evidence.
template<class Read>
bool FirstUsableShelterEvidence(const std::array<Actor,4>& reports,Read read) {
	for (std::size_t i=0;i<reports.size();++i) {
		const auto actor=reports[i];
		if (!actor.Valid() || std::find(reports.begin(),reports.begin()+i,actor)!=reports.begin()+i) continue;
		if (const auto proof=read(actor); proof.has_value()) return *proof;
	}
	return false;
}

inline bool Covers(const FieldScreen& site,bool liveStructureOwner,bool wall,std::string_view name) {
	if (!liveStructureOwner || !wall) return false;
	const std::string_view prefix=site.id;
	if (name.size()<=prefix.size() || name.substr(0,prefix.size())!=prefix) return false;
	const auto part=name.substr(prefix.size());
	return part==".Panel.0" || part==".Panel.1" || part==".Panel.2";
}

inline constexpr bool CanOffer(bool ladderReady,bool appointedHead,bool localGroundMelee) {
	return ladderReady && !appointedHead && localGroundMelee;
}

// A scene-authorized single waiting place, not a traversal reservation. Only
// a current successful order refreshes it. Dead, moving, interrupted or
// promoted owners cannot keep it by leaving a stale ECS id in the roster.
class Seat {
public:
	bool Allows(Actor actor) const { return actor.Valid() && (!owner_.Valid() || owner_==actor); }
	void Refresh(Actor actor) { if (Allows(actor)) { owner_=actor; observed_=true; } }
	void EndStep() { if (!observed_) owner_={}; observed_=false; }
private:
	Actor owner_{};
	bool observed_=false;
};
}
