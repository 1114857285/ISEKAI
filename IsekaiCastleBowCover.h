#pragma once

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleLadderApronRoute.h"
#include "StationaryRangedAcquisition.h"

namespace IsekaiCastleMap {

inline constexpr float kAssaultBowRange=27.f;
inline constexpr float kBowSettleMeters=.48f, kBowResumeMeters=.94f;

inline StationaryRangedAcquisition::FocusVolume LadderCoverFocus(std::size_t wing) {
	if (wing>=kClimbingRoutes.size()) return {};
	const auto landing=ToWorld(LadderUpperLanding(wing,0.f));
	return {landing.x,landing.y,landing.z+.65f,7.0f,.70f};
}

// A defender can touch the rider's capsule just before the motor reaches
// Dismount. Treat that upper handoff like the landing only when the same
// real ascent is already close to its own crest, not during the long climb.
inline bool IsLadderLandingPressureSample(IsekaiCastleLadder::Direction direction,
	IsekaiCastleLadder::Phase phase,IsekaiCastleLadder::Point feet,const IsekaiCastleLadder::Channel& channel) {
	using IsekaiCastleLadder::Direction;
	using IsekaiCastleLadder::Phase;
	if (direction!=Direction::Ascend) return false;
	if (phase==Phase::Dismount) return true;
	return phase==Phase::Climb && feet.y>=channel.crest.y-.50f &&
		feet.y<=channel.crest.y+.30f && std::fabs(feet.x-channel.crest.x)<=.42f &&
		std::fabs(feet.z-channel.crest.z)<=.62f;
}

// This is a priority for a real wall defender, not a shot clearance test.
// The physical upper handoff is the section from this channel's crest to
// its own landing, not the whole wing or the courtyard beneath it.
inline float CrestCoverTargetScore(IsekaiCastleLadder::Point feet,
	const IsekaiCastleLadder::Channel& channel,bool groundedOnWall) {
	using namespace IsekaiCastleLadder;
	const float reject=StationaryRangedAcquisition::kNoPreference;
	if (!groundedOnWall || !detail::Finite(feet) || !detail::Finite(channel.crest) ||
		!detail::Finite(channel.upperLanding) || std::fabs(feet.y-channel.upperLanding.y)>.38f) return reject;
	const auto from=channel.crest,to=channel.upperLanding;
	const float dx=to.x-from.x,dz=to.z-from.z,span=dx*dx+dz*dz;
	if (!(span>.04f)) return reject;
	const float t=((feet.x-from.x)*dx+(feet.z-from.z)*dz)/span;
	if (t<-.23f || t>1.55f) return reject;
	const float s=(std::clamp)(t,0.f,1.f),x=feet.x-from.x-dx*s,z=feet.z-from.z-dz*s;
	const float score=x*x+z*z;
	return score<=1.35f*1.35f ? score : reject;
}

inline bool SameCrestCoverTicket(const IsekaiCastleLadder::Ticket& a,const IsekaiCastleLadder::Ticket& b) {
	return a.Valid() && b.Valid() && a.key==b.key && a.actor==b.actor && a.serial==b.serial &&
		a.channel==b.channel && a.direction==b.direction;
}

inline constexpr bool IsCrestCoverPost(unsigned post,bool homeFile) {
	return homeFile && post<8u && post%2u==0u;
}

// Four posts per wing remain split between the two real ladder channels.
// With only one active channel they may cover that channel together; the
// other half of the wing and the centre keep their existing acquisition.
inline std::size_t CrestCoverChannel(unsigned post,const std::array<bool,2>& valid) {
	const auto preferred=static_cast<std::size_t>((post/2u)%2u);
	return valid[preferred] ? preferred : valid[1u-preferred] ? 1u-preferred : valid.size();
}

inline constexpr bool HasAssaultBowPost(const Slot& slot) {
	return !slot.player && slot.side==IsekaiCastleBattle::Side::Attackers &&
		slot.role==IsekaiCastleBattle::Role::Archer && slot.formation==Formation::CoverLine &&
		slot.zone!=Zone::Courtyard && slot.formationIndex<8;
}

inline std::optional<std::size_t> AssaultBowWing(const Slot& slot) {
	if (!HasAssaultBowPost(slot)) return {};
	if (slot.zone==Zone::West) return 0;
	if (slot.zone==Zone::East) return 1;
	return {};
}

// Prefer the unit's own front. A subset of the centre file can cover a
// pinned active flank from its current post, but the crest must be in its
// ordinary range. This only seeds target selection; it never authorizes a shot.
inline std::optional<std::size_t> SelectAssaultBowCoverWing(const Slot& slot,Point feet,float range,
	const std::array<bool,2>& active,const std::array<bool,2>& pinned) {
	if (!HasAssaultBowPost(slot)) return {};
	if (const auto home=AssaultBowWing(slot)) return active[*home] ? home : std::nullopt;
	if (slot.zone!=Zone::Gate || slot.formationIndex%2u==0u || !std::isfinite(range) || range<=0.f) return {};
	std::optional<std::size_t> selected;
	float best=range*range;
	for (std::size_t i=0;i<active.size();++i) {
		if (!active[i] || !pinned[i]) continue;
		const auto crest=LadderUpperLanding(i,0.f);
		const float x=feet.x-crest.x,y=feet.y-crest.y,z=feet.z-crest.z;
		const float distance=x*x+y*y+z*z;
		if (distance<best) { best=distance; selected=i; }
	}
	return selected;
}

// Local reports of actual hits on climbers. A one-off report is brief; a
// confirmed recurring threat can survive a short gap between climbers. The
// secondary file still has a different option. This never authorizes a shot.
class LadderBowThreats {
public:
	using Actor=IsekaiSiege::EntityRef;
	static constexpr float LifetimeSeconds=3.5f;
	static constexpr float RepeatHistorySeconds=9.f;
	static constexpr float RepeatLifetimeSeconds=6.f;
	void Advance(float dt) {
		if (!std::isfinite(dt) || dt<=0.f) return;
		bool refresh=false;
		for (auto& threat:reports_) {
			if (!threat.actor.Valid()) continue;
			const bool before=threat.Fresh();
			threat.age+=dt;
			if (threat.age>=RepeatHistorySeconds) threat={};
			refresh|=before && !threat.Fresh();
		}
		if (refresh) Rank();
	}
	void Observe(Actor shooter) {
		if (!shooter.Valid()) return;
		Threat* dest=nullptr;
		for (auto& t:reports_) if (t.actor==shooter) { dest=&t; break; }
		if (!dest) {
			// Prefer a spare or expired entry, then evict the weakest report.
			dest=&reports_.front();
			for (auto& t:reports_) if (Higher(*dest,t)) dest=&t;
			*dest={};
		}
		dest->actor=shooter;
		dest->hits=(std::min)(dest->hits+1u,3u);
		dest->order=++serial_;
		dest->age=0.f;
		Rank();
	}
	Actor ForPost(unsigned post) const {
		return post%2 && next_.Valid() ? next_ : first_;
	}
	Actor RepeatedPriority() const { return firstRepeated_ ? first_ : Actor{}; }
private:
	struct Threat {
		Actor actor{}; float age=0.f; unsigned hits=0,order=0;
		bool Fresh() const { return actor.Valid() && age<(hits>1 ? RepeatLifetimeSeconds : LifetimeSeconds); }
	};
	static bool Higher(const Threat& a,const Threat& b) {
		if (a.Fresh()!=b.Fresh()) return a.Fresh();
		if (!a.Fresh()) return a.order>b.order;
		if ((a.hits>1)!=(b.hits>1)) return a.hits>1;
		return a.order>b.order;
	}
	void Rank() {
		Threat first{},next{};
		for (const auto& t:reports_) if (t.Fresh()) {
			if (Higher(t,first)) { next=first; first=t; }
			else if (Higher(t,next)) next=t;
		}
		first_=first.actor;
		next_=next.actor;
		firstRepeated_=first.hits>1;
	}
	std::array<Threat,6> reports_{};
	Actor first_{},next_{};
	bool firstRepeated_=false;
	unsigned serial_=0;
};

// Consecutive fixed-step observations only. One body brushing the approach
// must not repeatedly redirect the ranged file. A new ticket, blocker
// generation or gap starts its own observation window.
class LandingBlockPressure {
public:
	using Actor=IsekaiSiege::EntityRef;
	static constexpr unsigned RequiredSteps=24;
	Actor Observe(std::uint64_t ticket,std::uint64_t step,Actor peer) {
		if (!ticket || !step || !peer.Valid()) { *this={}; return {}; }
		if (ticket==ticket_ && step<=lastStep_) return {};
		if (ticket!=ticket_ || !(peer==peer_) || step-lastStep_!=1u) {
			ticket_=ticket;
			lastStep_=step;
			peer_=peer;
			streak_=1;
			return {};
		}
		lastStep_=step;
		if (streak_<RequiredSteps && ++streak_==RequiredSteps) return peer_;
		return {};
	}
private:
	std::uint64_t ticket_=0,lastStep_=0;
	Actor peer_{};
	unsigned streak_=0;
};

inline LadderBowThreats::Actor ChooseLadderCoverThreat(unsigned post,bool homeFile,
	LadderBowThreats::Actor arrowThreat,LadderBowThreats::Actor landingThreat) {
	return homeFile && post%2u==0 && landingThreat.Valid() ? landingThreat : arrowThreat;
}

inline bool LadderCoveredImpact(std::size_t wing,Point localImpact) {
	if (wing>=kClimbingRoutes.size()) return false;
	const auto& route=kClimbingRoutes[wing];
	return std::fabs(localImpact.x-route.crest.x)<=2.3f &&
		localImpact.z>=route.foot.z-.60f && localImpact.z<=kLadderUpperLandingZ+1.20f &&
		localImpact.y>=kCourtY+1.80f && localImpact.y<=kWallWalkY+2.05f;
}

// Four positions per file in two staggered rows. The wing files are beyond
// both sides' signed staging strips. The centre belongs west of the gate
// advance and the arc engine rather than occupying either work position.
inline Point AssaultBowPost(const Slot& s) {
	const unsigned slotColumn=s.formationIndex%4, row=s.formationIndex/4;
	const unsigned column=s.zone==Zone::West ? 3-slotColumn : slotColumn;
	const float offset=1.4f*static_cast<float>(column)+.55f*static_cast<float>(row);
	const float side=s.zone==Zone::West ? -1.f : 1.f;
	const float x=s.zone==Zone::Gate ? -10.70f+offset : side*(25.75f+offset);
	const float z=-20.55f-2.15f*static_cast<float>(row);
	return {x,SampleTerrainTriangle(x,z),z};
}

// Firing holds are released when the actor is appreciably displaced. Keep
// minor body-separation adjustments from restarting the march every step.
inline bool HoldsAssaultBowPost(Point feet,Point post,bool grounded,bool alreadyHolding) {
	if (!grounded || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) ||
		std::fabs(feet.y-post.y)>.22f) return false;
	const float d=alreadyHolding ? kBowResumeMeters : kBowSettleMeters;
	const float x=feet.x-post.x,z=feet.z-post.z;
	return x*x+z*z<=d*d;
}

inline std::optional<Point> AssaultBowStep(Point feet,Point post,bool grounded,const LadderApronRoute::Obstacles& liveWorks,
	LadderApronRoute& apron,LadderApronIntent& intent) {
	if (!grounded || !std::isfinite(feet.x) || !std::isfinite(feet.y) || !std::isfinite(feet.z) ||
		!InField(feet.x,feet.z) || !LadderApronRoute::OnApron(post)) { intent={}; return {}; }
	if (LadderApronRoute::OnApron(feet)) return intent.Step(apron,feet,post);
	intent={};
	// A displaced bow can be outside the wall but just beyond the corner
	// guide's safe domain. Back into it along the same X, never cross a jamb.
	if (feet.z>=kFrontOuterZ) return {};
	const Point recover{feet.x,feet.y,kFrontOuterZ-.80f};
	if (!LadderApronRoute::OnApron(recover)) return {};
	for (const auto& box:liveWorks)
		if (box && GatePathHits(feet,recover,*box,LadderApronRoute::Clearance)) return {};
	return recover;
}

constexpr bool KeepAssaultBowCover(const Slot& slot,bool onDeck,bool insideCourt,
	const IsekaiCastleBattle::AssaultRoutes& routes) {
	// Late support orders hand over only to an actual verified route. An
	// intact-but-unraised ladder is not enough to cancel ranged support.
	return HasAssaultBowPost(slot) && !onDeck && !insideCourt &&
		!IsekaiCastleBattle::AssignOutsideEntry(slot,routes);
}
}
