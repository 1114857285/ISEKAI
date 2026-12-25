#pragma once

#include "IsekaiCastleCourtDefense.h"
#include "IsekaiCastleCourtStairGeometry.h"
#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastlePerimeterChase.h"
#include "IsekaiCastleRoomArchitecture.h"

#include <algorithm>
#include <cstdint>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>

namespace IsekaiCastleMap {

inline constexpr float kStairDeckCrossZ = .20f, kStairDeckMouthZ = 4.65f;
inline constexpr float kStairDeckExitZ = 3.90f, kStairCourtMouthZ = 23.10f;
inline constexpr float kStairResponseLineSpacing=.88f, kStairLineAlign=.41f;

inline constexpr float StairRouteX(unsigned lane,int line) {
	return StairAxisX(lane)+(line<0 ? -kStairResponseLineSpacing : line>0 ? kStairResponseLineSpacing : 0.f);
}
inline constexpr bool OnWingLanding(Point p,unsigned lane) {
	if (lane!=1 && lane!=2) return false;
	const auto& landing=kCurtainSolids[5+lane]; // 1 west, 2 east
	return p.x>landing.lower.x+.34f && p.x<landing.upper.x-.34f &&
		p.z>kStairDeckCrossZ && p.z<landing.upper.z-.34f;
}

inline std::optional<Point> ConnectWingToMainDeck(Point feet) {
	if (feet.z<kStairDeckCrossZ+.22f) return std::nullopt;
	const unsigned lane=feet.x<0.f ? 1u : 2u;
	if (!OnWingLanding(feet,lane)) return std::nullopt;
	const float x=StairAxisX(lane);
	return Point{x,feet.y,std::fabs(feet.x-x)>.41f ? feet.z : kStairDeckCrossZ};
}

inline constexpr unsigned StairForDeckX(float x, bool breachOpen) {
	// The deck disappears over the breach. Each separated section still has
	// its own stair; do not send a central guard west across the gap.
	return x < (breachOpen ? kBreachX : 0.f) ? 1u : 2u;
}

// Only the front wall and its two attached landings are split here. The
// rear wall walk remains connected and is not classified as unreachable.
inline constexpr unsigned SplitFrontStair(Point feet) {
	if (!(feet.y>=kWallWalkY-.18f && feet.y<=kWallWalkY+.18f && feet.z>=kFrontOuterZ &&
		feet.z<=kCourtStairFront && feet.x>=kCurtainSolids[0].lower.x && feet.x<=kCurtainSolids[1].upper.x)) return 0;
	if (feet.x<=kBreachBay.lower.x) return 1u;
	if (feet.x>=kBreachBay.upper.x) return 2u;
	return 0;
}

inline constexpr bool DescendSplitFront(unsigned localStair,bool breached,
	const std::array<unsigned,2>& settledFrontDefenders,bool courtDefenders) {
	return breached && localStair>=1 && localStair<=2 && !settledFrontDefenders[localStair-1] &&
		(courtDefenders || settledFrontDefenders[2-localStair]);
}

inline constexpr unsigned ChooseSplitFrontFromCourt(float feetX,const std::array<unsigned,2>& settledFrontDefenders) {
	if (settledFrontDefenders[0] && settledFrontDefenders[1]) return StairForDeckX(feetX,false);
	return settledFrontDefenders[0] ? 1u : settledFrontDefenders[1] ? 2u : 0u;
}

enum class CourtStairPhase { Approach, Traverse, ClearDeck };
struct CourtStairOrder {
	unsigned lane = 0; // 1 west, 2 east
	bool ascend = false;
	CourtStairPhase phase = CourtStairPhase::Approach;
	int line = 0; // Three optional centre lines on the same authored stair.
	std::optional<Point> approachBypass{}; // A short, live-checked walk on the court floor.
};

inline constexpr CourtStairOrder DirectedCourtStair(unsigned lane,bool ascend) {
	// Opposite NPC flows start in different columns of the same staircase.
	// No collider, slot, or restriction is added to the centre or to the player.
	return {lane,ascend,CourtStairPhase::Approach,ascend ? 1 : -1};
}

// Track a walking command, not elapsed combat time. Modest lateral motion
// without getting closer to a stable waypoint does not count as progress.
class CourtStairApproachProgress {
public:
	bool Observe(const CourtStairOrder& order,Point feet,Point waypoint,bool controlsFree,
		std::uint64_t step,float dt) {
		if (order.phase!=CourtStairPhase::Approach) { *this={}; return false; }
		if ((order.lane!=1 && order.lane!=2) || !order.ascend || !controlsFree || !step ||
			!std::isfinite(dt) || dt<=0.f || !std::isfinite(feet.x) || !std::isfinite(feet.z) ||
			!std::isfinite(waypoint.x) || !std::isfinite(waypoint.z)) {
			Interrupt();
			return false;
		}
		const auto distance=[](Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z); };
		if (lastStep_ && step!=lastStep_+1) Interrupt();
		const float gap=distance(feet,waypoint);
		if (gap<=.32f) { Interrupt(); return false; } // motor arrival/slowing, not a blocked approach
		lastStep_=step;
		if (lane_!=order.lane || line_!=order.line || distance(waypoint,wanted_)>.28f) {
			lane_=order.lane; line_=order.line; wanted_=waypoint; best_=gap; seconds_=0.f;
			return false;
		}
		if (gap+.24f<=best_) { best_=gap; seconds_=0.f; return false; }
		seconds_+=dt;
		if (seconds_<3.0f || redirects_>=2) return false;
		seconds_=0.f; best_=gap;
		return true;
	}
	void Interrupt() { lane_=0; seconds_=0.f; lastStep_=0; }
	void Redirected() { ++redirects_; Interrupt(); }
private:
	Point wanted_{};
	std::uint64_t lastStep_=0;
	float best_=0.f, seconds_=0.f;
	unsigned lane_=0, redirects_=0;
	int line_=0;
};

inline bool OnCourtStairContactSurface(Point p,unsigned lane) {
	if ((lane!=1 && lane!=2) || !std::isfinite(p.x) || !std::isfinite(p.y) || !std::isfinite(p.z) ||
		std::fabs(p.x-StairAxisX(lane))>kCourtStairHalfWidth ||
		p.z<kStairDeckExitZ-.30f || p.z>kStairCourtMouthZ+.35f) return false;
	constexpr float lastRiser=kCourtStairFront+kCourtStairTread*kCourtStairSteps;
	float surface=kWallWalkY;
	if (p.z>=lastRiser) surface=kCourtY;
	else if (p.z>=kCourtStairFront) {
		const auto tread=static_cast<unsigned>((p.z-kCourtStairFront)/kCourtStairTread);
		surface=kWallWalkY-kCourtStairRise*static_cast<float>(tread);
	}
	// A native step can straddle the lip of the neighbouring tread. This
	// tolerance only selects a combat intent; it does not confer support.
	return std::fabs(p.y-surface)<=kCourtStairRise+.035f;
}

// Caller must have observed real grounding. Contact surface includes both
// approaches; the solid deck and courtyard there aren't stair occupancy.
inline unsigned GroundedCourtTread(Point feet) {
	if (!(feet.y>kCourtY+.18f)) return 0;
	const unsigned lane=feet.x<0.f ? 1u : 2u;
	if (!OnCourtStairContactSurface(feet,lane)) return 0;
	if (feet.z<kCourtStairFront && !(feet.y<kWallWalkY-.18f)) return 0;
	return lane;
}

// Exact native root label for a single authored flight; a matching position
// alone cannot distinguish a character standing on a nearby object's top.
inline constexpr bool IsIndexedStairTread(std::string_view name,std::string_view prefix,unsigned count) {
	if (name.size()<=prefix.size() || name.substr(0,prefix.size())!=prefix) return false;
	const auto suffix=name.substr(prefix.size());
	if (suffix.size()>2 || (suffix.size()>1 && suffix.front()=='0')) return false;
	unsigned index=0;
	for (const auto ch:suffix) {
		if (ch<'0' || ch>'9') return false;
		index=index*10u+static_cast<unsigned>(ch-'0');
	}
	return index<count;
}

inline constexpr std::string_view CourtTreadPrefix(unsigned lane) {
	return lane==1u ? "Cloudbreak.CourtStair.0." : lane==2u ? "Cloudbreak.CourtStair.1." : "";
}

inline constexpr bool IsCourtTreadSupport(unsigned lane,std::string_view name) {
	const auto prefix=CourtTreadPrefix(lane);
	return !prefix.empty() && IsIndexedStairTread(name,prefix,kCourtStairSteps);
}

inline float CourtStairContactSq(Point self,Point opponent,unsigned lane,float attackRange) {
	constexpr float rejected=(std::numeric_limits<float>::infinity)();
	if (!std::isfinite(attackRange) || !(attackRange>0.f) || !OnCourtStairContactSurface(self,lane) ||
		!OnCourtStairContactSurface(opponent,lane) || std::fabs(self.y-opponent.y)>.55f) return rejected;
	const float reach=(std::min)(attackRange,1.85f);
	const float dx=self.x-opponent.x,dz=self.z-opponent.z;
	const float sq=dx*dx+dz*dz;
	return sq<=reach*reach ? sq : rejected;
}

enum class CourtStairRecovery { None, ReenterFromCourt, ReenterFromDeck, ResumeTreads, ReachedFloor, LostRoute };

inline bool OnSharedSouthUpperDeck(Point feet,bool breachOpen) {
	if (!(std::fabs(feet.y-kWallWalkY)<=.18f)) return false;
	const auto on=[&](Bounds box) {
		return feet.x>=box.lower.x && feet.x<=box.upper.x && feet.z>=box.lower.z && feet.z<=box.upper.z;
	};
	for (const auto part:{0u,1u,2u,6u,7u,8u}) if (on(kCurtainSolids[part])) return true;
	return !breachOpen && on(kBreachBay);
}

inline bool OnCourtStairUpperDeck(Point feet,bool breachOpen) {
	return OnSharedSouthUpperDeck(feet,breachOpen) || OnSideOrRearCurtain(feet);
}

// The caller supplies actually grounded feet, not a saved goal or predicted
// knockback endpoint. Reconciliation can change only this walking order.
inline CourtStairRecovery ReconcileCourtStair(CourtStairOrder& order,Point feet,bool breachOpen) {
	using Recovery=CourtStairRecovery;
	if ((order.lane!=1 && order.lane!=2) || !std::isfinite(feet.x) || !std::isfinite(feet.y) ||
		!std::isfinite(feet.z)) return Recovery::LostRoute;
	const bool onDeck=OnCourtStairUpperDeck(feet,breachOpen);
	if (const auto tread=GroundedCourtTread(feet); tread &&
		(order.phase!=CourtStairPhase::Traverse || order.lane!=tread)) {
		// Already standing on a connector: never steer back to its entry or
		// cut across the yard to an obsolete staircase. Keep travel direction.
		order.lane=tread;
		order.phase=CourtStairPhase::Traverse;
		return Recovery::ResumeTreads;
	}
	if (order.phase==CourtStairPhase::Approach) {
		if (order.ascend ? onDeck : OnCourtyardResponseFloor(feet,true)) return Recovery::ReachedFloor;
		return Recovery::None;
	}
	if (order.phase==CourtStairPhase::ClearDeck && onDeck) {
		const auto section=SplitFrontStair(feet);
		if ((breachOpen && section && section!=order.lane) ||
			(feet.z>kFrontInnerZ && !OnWingLanding(feet,order.lane))) return Recovery::ReachedFloor;
		return Recovery::None;
	}
	if (OnCourtStairContactSurface(feet,order.lane)) {
		if (order.phase!=CourtStairPhase::ClearDeck) return Recovery::None;
		order.phase=CourtStairPhase::Traverse;
		return Recovery::ResumeTreads;
	}
	if (OnCourtyardResponseFloor(feet,true)) {
		if (!order.ascend) return Recovery::ReachedFloor;
		order.phase=CourtStairPhase::Approach;
		return Recovery::ReenterFromCourt;
	}
	if (onDeck) {
		if (order.ascend) return Recovery::ReachedFloor;
		order.phase=CourtStairPhase::Approach;
		return Recovery::ReenterFromDeck;
	}
	return Recovery::LostRoute;
}

inline constexpr Bounds CourtStairRoomHull(const Room& room) {
	const float wall=IsekaiCastleRoomArchitecture::kWallHalfThickness;
	auto b=room.inside;
	b.lower.x-=wall; b.lower.z-=wall;
	b.upper.x+=wall; b.upper.z+=wall;
	return b;
}

inline std::optional<Point> RouteCourtAscentAroundRooms(Point feet,Point goal) {
	// Rooms are treated as outdoor route exclusions, not as new colliders.
	// Do not route an outdoor order through a door or make an indoor plan.
	constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	const auto block=std::find_if(kRooms.begin(),kRooms.end(),[&](const Room& room) {
		return GatePathHits(feet,goal,CourtStairRoomHull(room),pad);
	});
	if (block==kRooms.end()) return goal; // no added work on the existing clear approach
	if (!OnCourtyardResponseFloor(feet,true)) return {};
	const auto inCourt=[pad](Point p) {
		return p.x>=kCurtainSolids[3].upper.x+pad && p.x<=kCurtainSolids[4].lower.x-pad &&
			p.z>=kFrontInnerZ+pad && p.z<=kNorthZ-pad;
	};
	const auto clear=[&](Point a,Point b) {
		if (!inCourt(a) || !inCourt(b)) return false;
		for (const auto& room:kRooms)
			if (GatePathHits(a,b,CourtStairRoomHull(room),pad)) return false;
		for (const auto lane:{1u,2u}) {
			const float axis=StairAxisX(lane);
			const Bounds treads{{axis-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
				{axis+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairTread*kCourtStairSteps}};
			if (GatePathHits(a,b,treads,pad)) return false;
		}
		return true;
	};
	// Keep a buffer beyond capsule clearance even when the motor stops
	// .14 m short of its target. Prefer a shorter valid one- or two-bend path.
	constexpr float inset=pad+.28f;
	const auto hull=CourtStairRoomHull(*block);
	const std::array<Point,4> corners{{
		{hull.lower.x-inset,feet.y,hull.lower.z-inset},
		{hull.upper.x+inset,feet.y,hull.lower.z-inset},
		{hull.lower.x-inset,feet.y,hull.upper.z+inset},
		{hull.upper.x+inset,feet.y,hull.upper.z+inset},
	}};
	const auto dist=[](Point a,Point b) { return std::hypot(a.x-b.x,a.z-b.z); };
	float best=(std::numeric_limits<float>::infinity)();
	std::optional<Point> next;
	for (const auto corner:corners) {
		const auto first=dist(feet,corner);
		if (first<=.15f || first>=best || !clear(feet,corner)) continue;
		const auto consider=[&](float length) { if (length<best) { best=length; next=corner; } };
		if (clear(corner,goal)) { consider(first+dist(corner,goal)); continue; }
		for (const auto second:corners) {
			if ((corner.x==second.x)==(corner.z==second.z)) continue; // adjacent corners only
			const float cost=first+dist(corner,second)+dist(second,goal);
			if (cost<best && clear(corner,second) && clear(second,goal)) consider(cost);
		}
	}
	return next; // No justified exterior segment: release to ordinary AI.
}

// Select normal walking goals in local metres. Advancement is based on
// measured feet and floor, never position writes or an elapsed timer.
inline std::optional<Point> StepCourtStair(CourtStairOrder& order, Point feet, bool breachOpen,
	CourtStairRecovery* recovery=nullptr) {
	const auto adjustment=ReconcileCourtStair(order,feet,breachOpen);
	if (recovery) *recovery=adjustment;
	if (order.phase!=CourtStairPhase::Approach || adjustment!=CourtStairRecovery::None) order.approachBypass.reset();
	if (adjustment==CourtStairRecovery::LostRoute || adjustment==CourtStairRecovery::ReachedFloor) return std::nullopt;
	constexpr float alignX = kStairLineAlign, alignZ = .18f;
	if (!order.ascend && order.phase == CourtStairPhase::Approach) {
		if (feet.y < kWallWalkY-.45f) return std::nullopt;
		if (breachOpen) order.lane = StairForDeckX(feet.x,true);
	}
	const float x=StairRouteX(order.lane,order.line);
	const auto next = [&](float tx,float z) { return Point{tx,feet.y,z}; };
	const bool onAxis=std::fabs(feet.x-x)<alignX;
	if (order.phase==CourtStairPhase::Approach) {
		if (order.ascend) {
			if (const auto bypass=order.approachBypass) {
				if (std::hypot(feet.x-bypass->x,feet.z-bypass->z)>.30f)
					return next(bypass->x,bypass->z);
				order.approachBypass.reset();
			}
			// Reach the low end before crossing a stair's footprint. A
			// diagonal to an outer line can clip the side of the second
			// riser, which is twice the authored walkable step.
			if (feet.z<kStairCourtMouthZ-.23f) {
				for (const auto lane:{1u,2u}) {
					const auto axis=StairAxisX(lane);
					const auto offset=feet.x-axis;
					if (std::fabs(offset)<=kCourtStairHalfWidth+.44f) {
						const float side=offset<-.12f ? -1.f : offset>.12f ? 1.f : lane==1 ? 1.f : -1.f;
						const float flank=axis+side*(kCourtStairHalfWidth+.78f);
						return RouteCourtAscentAroundRooms(feet,next(flank,feet.z));
					}
				}
				return RouteCourtAscentAroundRooms(feet,next(feet.x,kStairCourtMouthZ));
			}
			if (!onAxis || std::fabs(feet.z-kStairCourtMouthZ)>.42f || std::fabs(feet.y-kCourtY)>.28f)
				return RouteCourtAscentAroundRooms(feet,next(x,kStairCourtMouthZ));
		} else {
			if (OnSideOrRearCurtain(feet)) {
				// Reach the front along supported curtain corners first.
				// If intact, leave the nearer side before crossing the
				// continuous front deck towards the requested staircase.
				const auto entry=StairForDeckX(feet.x,breachOpen);
				if (const auto corner=PerimeterWalkCorner(feet,{StairAxisX(entry),kWallWalkY,kStairDeckCrossZ},breachOpen))
					return next(corner->x,corner->z);
			}
			// At the wall centre, z>0.85 is already open air. Change
			// wings at the continuous wall deck, then advance inward.
			if (!onAxis) {
				if (OnWingLanding(feet,order.lane)) return next(x,feet.z);
				if (std::fabs(feet.z-kStairDeckCrossZ)>alignZ) return next(feet.x,kStairDeckCrossZ);
				return next(x,kStairDeckCrossZ);
			}
			if (std::fabs(feet.z-kStairDeckMouthZ)>.42f) return next(x,kStairDeckMouthZ);
		}
		order.phase=CourtStairPhase::Traverse;
	}
	if (order.phase==CourtStairPhase::Traverse) {
		if (!onAxis) return next(x,feet.z); // Re-align on the supported tread before moving vertically again.
		if (!order.ascend) {
			if (std::fabs(feet.z-kStairCourtMouthZ)<.27f && feet.y<kCourtY+.12f) return std::nullopt;
			return next(x,kStairCourtMouthZ);
		}
		if (std::fabs(feet.z-kStairDeckExitZ)>=.27f || feet.y<=kWallWalkY-.13f)
			return next(x,kStairDeckExitZ);
		order.phase=CourtStairPhase::ClearDeck;
	}
	if (feet.y<kWallWalkY-.45f) return std::nullopt;
	if (onAxis && std::fabs(feet.z-kStairDeckCrossZ)<.22f) return std::nullopt;
	return next(x,kStairDeckCrossZ);
}

template<class CanStart>
std::optional<std::pair<CourtStairOrder,Point>> RedirectCourtApproach(
	const CourtStairOrder& current,Point feet,Point previousWaypoint,bool breached,
	bool otherStairServesTarget,bool centreAvailable,CanStart&& canStart) {
	if ((current.lane!=1 && current.lane!=2) || !current.ascend ||
		current.phase!=CourtStairPhase::Approach || !OnCourtyardResponseFloor(feet,true)) return {};
	const auto evaluate=[&](CourtStairOrder alternative) -> std::optional<std::pair<CourtStairOrder,Point>> {
		alternative.approachBypass.reset();
		const auto first=StepCourtStair(alternative,feet,breached);
		if (!first || alternative.phase!=CourtStairPhase::Approach) return {};
		const float x=first->x-previousWaypoint.x,z=first->z-previousWaypoint.z;
		if (x*x+z*z<.50f*.50f || !canStart(*first)) return {};
		return std::pair{alternative,*first};
	};
	if (current.line==0 || centreAvailable) {
		auto alternative=current;
		alternative.line=current.line==0 ? 1 : 0; // never claim the descent column
		if (auto selected=evaluate(alternative)) return selected;
	}
	return otherStairServesTarget ? evaluate(DirectedCourtStair(3-current.lane,true)) : std::nullopt;
}

template<class CanWalk>
std::optional<Point> FindCourtStairSideStep(Point feet,Point next,bool preferRight,CanWalk&& canWalk) {
	if (!OnCourtyardResponseFloor(feet,true)) return {};
	const float dx=next.x-feet.x,dz=next.z-feet.z,dist=std::hypot(dx,dz);
	if (!std::isfinite(dist) || dist<=.32f) return {};
	constexpr float pad=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	const float forwardX=dx/dist,forwardZ=dz/dist;
	for (const float side:{preferRight ? 1.f : -1.f,preferRight ? -1.f : 1.f}) {
		const Point candidate{feet.x+forwardX*.24f+forwardZ*side*.92f,feet.y,
			feet.z+forwardZ*.24f-forwardX*side*.92f};
		if (!OnCourtyardResponseFloor(candidate,true) || candidate.x<kCurtainSolids[3].upper.x+pad ||
			candidate.x>kCurtainSolids[4].lower.x-pad || candidate.z<kFrontInnerZ+pad || candidate.z>kNorthZ-pad)
			continue;
		bool blocked=false;
		for (const auto& room:kRooms)
			if (GatePathHits(feet,candidate,CourtStairRoomHull(room),pad)) { blocked=true; break; }
		if (blocked) continue;
		for (const auto lane:{1u,2u}) {
			const float axis=StairAxisX(lane);
			const Bounds treads{{axis-kCourtStairHalfWidth,kCourtY,kCourtStairFront},
				{axis+kCourtStairHalfWidth,kWallWalkY,kCourtStairFront+kCourtStairSteps*kCourtStairTread}};
			if (GatePathHits(feet,candidate,treads,pad)) { blocked=true; break; }
		}
		if (!blocked && canWalk(candidate)) return candidate;
	}
	return {};
}
}
