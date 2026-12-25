#pragma once

#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleFieldCover.h"
#include "IsekaiCastleLadder.h"
#include "IsekaiCastleLadderApproach.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>
#include <optional>

namespace IsekaiCastleMap {

// A small planar guide for authored castle walk areas, not a navigation mesh
// or traversal permit. The regular capsule motor remains the authority.
template<class Domain,std::size_t BoxCount,std::size_t GoalFieldCapacity=0>
class CastlePlanarRoute {
	static constexpr std::size_t MaxCorners=4u*BoxCount;
	struct PlanarCorner { float x=0.f, z=0.f; };
public:
	using Obstacles=std::array<std::optional<Bounds>,BoxCount>;
	class RoutePlan {
		friend class CastlePlanarRoute;
		std::array<PlanarCorner,MaxCorners> via_{};
		PlanarCorner goal_{};
		std::size_t count_=0;
		std::size_t leg_=0;
	};
	static constexpr float Clearance=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters+kGateApproachSkin;
	static constexpr float CornerMargin=.40f;
	static constexpr float Reached=.19f;

	explicit CastlePlanarRoute(const Obstacles& obstacles,Domain domain={}) : domain_(domain) {
		UpdateObstacles(obstacles);
	}

	// Topology is reusable only for the same full input (including finite Y
	// validation). No movement tolerance and no use of yesterday's graph.
	bool UpdateObstacles(const Obstacles& obstacles) {
		const auto samePoint=[](Point a,Point b) { return a.x==b.x && a.y==b.y && a.z==b.z; };
		const auto sameBox=[&](const std::optional<Bounds>& a,const std::optional<Bounds>& b) {
			return !a || !b ? a.has_value()==b.has_value() :
				samePoint(a->lower,b->lower) && samePoint(a->upper,b->upper);
		};
		if (std::equal(obstacles.begin(),obstacles.end(),boxes_.begin(),sameBox)) return false;
		boxes_=obstacles;
		prepared_=false;
		cornerCount_=0;
		goalFieldCount_=nextGoalField_=0;
		valid_=true;
		for (const auto& solid:boxes_) if (solid)
			valid_=valid_ && Finite(solid->lower) && Finite(solid->upper) &&
				solid->lower.x<solid->upper.x && solid->lower.z<solid->upper.z;
		return true;
	}
	bool HasPreparedGraph() const { return prepared_; }
	std::size_t GoalFieldBuildCount() const { return goalFieldBuilds_; }
	std::size_t GoalFieldReuseCount() const { return goalFieldReuses_; }

	// Repair one existing walking order after crowd displacement into the
	// navigation skin, not into a solid. A recovery leg never starts a new
	// route or relaxes the normal path/goal clearance.
	std::optional<Point> RetreatFromPlanningMargin(Point feet,float bodyRadius) const {
		if (!valid_ || !Finite(feet) || !InDomain(feet) || !(bodyRadius>0.f && bodyRadius<Clearance)) return {};
		auto contact=boxes_.size();
		for (std::size_t i=0;i<boxes_.size();++i) {
			if (!boxes_[i] || !GatePathHits(feet,feet,*boxes_[i],Clearance)) continue;
			if (contact!=boxes_.size() || GatePathHits(feet,feet,*boxes_[i],bodyRadius)) return {};
			contact=i;
		}
		return contact<boxes_.size() ? Escape(feet,contact,bodyRadius) : std::nullopt;
	}

	// Borrow the two current goal cost fields only for this assignment pass.
	// A blocked straight line builds at most one reverse search per goal;
	// the candidate list never causes its own repeated goal searches.
	template<class UseCosts>
	void WithApproachCosts(const std::array<std::optional<Point>,2>& goals,UseCosts&& use) {
		std::array<TailCosts,2> tail;
		std::array<bool,2> searched{}, usable{};
		for (std::size_t i=0; i<goals.size(); ++i)
			usable[i]=valid_ && goals[i] && Finite(*goals[i]) && InDomain(*goals[i]) && Clear(*goals[i],*goals[i]);
		use([&](Point feet) {
			std::array<float,2> score{Infinity,Infinity};
			if (!valid_ || !Finite(feet) || !InDomain(feet) || !Clear(feet,feet)) return score;
			for (std::size_t i=0; i<goals.size(); ++i) {
				if (!usable[i]) continue;
				const auto goal=*goals[i];
				if (Clear(feet,goal)) score[i]=DistanceSq(feet,goal); // original ranking on unobstructed ground
				else {
					if (!searched[i]) {
						GoalField scratch;
						tail[i]=ReadGoalField(goal,scratch).costs;
						searched[i]=true;
					}
					const auto turn=BestTurn(feet,tail[i]);
					score[i]=turn.total*turn.total;
				}
			}
			return score;
		});
	}

	struct ApproachChoice {
		std::size_t index=(std::numeric_limits<std::size_t>::max)();
		float costSq=(std::numeric_limits<float>::infinity)();
	};
	// Several accepting destinations for one order, e.g. opposite sides of
	// the same opponent. One reverse search starts at all valid terminals;
	// assignment may query any number of starts without another graph solve.
	template<std::size_t N,class UseChoices>
	void WithApproachOptions(const std::array<std::optional<Point>,N>& goals,UseChoices&& use) {
		std::array<bool,N> usable{};
		for (std::size_t g=0;g<N;++g)
			usable[g]=valid_ && goals[g] && Finite(*goals[g]) && InDomain(*goals[g]) && Clear(*goals[g],*goals[g]);
		TailCosts tail;
		SuccessorList via,terminal;
		bool searched=false;
		use([&](Point feet) {
			ApproachChoice best;
			if (!valid_ || !Finite(feet) || !InDomain(feet) || !Clear(feet,feet)) return best;
			float blockedLowerBound=Infinity;
			for (std::size_t g=0;g<N;++g) if (usable[g]) {
				const float distance=DistanceSq(feet,*goals[g]);
				if (!(distance<best.costSq)) continue;
				if (Clear(feet,*goals[g])) best={g,distance};
				else blockedLowerBound=(std::min)(blockedLowerBound,distance);
			}
			if (!(blockedLowerBound<best.costSq)) return best;
			if (!searched) {
				searched=true;
				PrepareCorners();
				tail.fill(Infinity); via.fill(cornerCount_); terminal.fill(N);
				for (std::size_t i=0;i<cornerCount_;++i) for (std::size_t g=0;g<N;++g) if (usable[g]) {
					const float distance=Distance(corners_[i],*goals[g]);
					if (distance<tail[i] && Clear(corners_[i],*goals[g])) { tail[i]=distance; terminal[i]=g; }
				}
				PropagateTailCosts(tail,via);
			}
			const auto turn=BestTurn(feet,tail);
			const float cost=turn.total*turn.total;
			if (turn.index==cornerCount_ || !(cost<best.costSq)) return best;
			auto last=turn.index;
			while (via[last]<cornerCount_) last=via[last];
			return terminal[last]<N ? ApproachChoice{terminal[last],cost} : best;
		});
	}

	std::optional<Point> Next(Point feet,Point goal,RoutePlan* plan=nullptr) {
		const auto forget=[&] { if (plan) plan->count_=plan->leg_=0; };
		if (!valid_ || !Finite(feet) || !Finite(goal) || !InDomain(feet) || !InDomain(goal) || !Clear(goal,goal)) {
			forget();
			return {};
		}
		goal.y=feet.y;
		if (Clear(feet,goal)) { forget(); return goal; }
		for (std::size_t n=0;n<boxes_.size();++n)
			if (boxes_[n] && GatePathHits(feet,feet,*boxes_[n],Clearance)) {
				forget(); // an outward recovery leg is not a route to this goal
				if constexpr (Domain::AllowOverlapRetreat) return Escape(feet,n);
				return {};
			}
		if (plan) if (const auto next=Follow(*plan,feet,goal)) return next;
		forget();

		GoalField scratch;
		const auto& field=ReadGoalField(goal,scratch);
		const auto turn=BestTurn(feet,field.costs);
		if (turn.index==cornerCount_) return {};
		if (plan) {
			plan->goal_={goal.x,goal.z};
			// Successors point only to already settled vertices of this search.
			// Keep coordinates, not indices into the next fixed step's graph.
			for (std::size_t i=turn.index;i<cornerCount_;i=field.via[i])
				plan->via_[plan->count_++]={corners_[i].x,corners_[i].z};
		}
		return Point{corners_[turn.index].x,feet.y,corners_[turn.index].z};
	}

private:
	using TailCosts=std::array<float,MaxCorners>;
	using SuccessorList=std::array<std::size_t,MaxCorners>;
	struct GoalField { PlanarCorner goal; TailCosts costs; SuccessorList via; };
	// Only the reverse search is shared. The destination has already passed
	// finite/domain checks, and all reverse edges and costs depend on X/Z only.
	// Each live start still validates its own clear leg and ordered tie-break.
	const GoalField& ReadGoalField(Point goal,GoalField& scratch) {
		GoalField* field=&scratch;
		if constexpr (GoalFieldCapacity>0) {
			for (std::size_t i=0;i<goalFieldCount_;++i) {
				if (goalFields_[i].goal.x!=goal.x || goalFields_[i].goal.z!=goal.z) continue;
				++goalFieldReuses_;
				return goalFields_[i];
			}
			field=&goalFields_[nextGoalField_];
			nextGoalField_=(nextGoalField_+1u)%GoalFieldCapacity;
			goalFieldCount_=(std::min)(goalFieldCount_+1u,GoalFieldCapacity);
		}
		field->goal={goal.x,goal.z};
		BuildGoalField(goal,field->costs,field->via);
		++goalFieldBuilds_;
		return *field;
	}
	void BuildGoalField(Point goal,TailCosts& tail,SuccessorList& via) {
		PrepareCorners(); // Shared by all blocked legs for these exact live boxes.
		tail.fill(Infinity);
		via.fill(cornerCount_);
		for (std::size_t i=0;i<cornerCount_;++i)
			if (Clear(corners_[i],goal)) tail[i]=Distance(corners_[i],goal);
		PropagateTailCosts(tail,via);
	}
	void PropagateTailCosts(TailCosts& tail,SuccessorList& via) const {
		std::array<bool,MaxCorners> done{};
		for (std::size_t pass=0;pass<cornerCount_;++pass) {
			std::size_t nearest=cornerCount_;
			for (std::size_t i=0;i<cornerCount_;++i)
				if (!done[i] && std::isfinite(tail[i]) && (nearest==cornerCount_ || tail[i]<tail[nearest])) nearest=i;
			if (nearest==cornerCount_) break;
			done[nearest]=true;
			for (std::size_t i=0;i<cornerCount_;++i) if (!done[i]) {
				const float distance=tail[nearest]+edges_[nearest][i];
				if (distance<tail[i]) {
					tail[i]=distance;
					via[i]=nearest;
				}
			}
		}
	}
	struct RankedTurn { std::size_t index; float total; };
	RankedTurn BestTurn(Point feet,const TailCosts& tail) const {
		RankedTurn best{cornerCount_,Infinity};
		for (std::size_t i=0;i<cornerCount_;++i) {
			if (!std::isfinite(tail[i])) continue;
			const float first=Distance(feet,corners_[i]);
			if (first<=Reached || first+tail[i]>=best.total || !Clear(feet,corners_[i])) continue;
			best={i,first+tail[i]};
		}
		return best;
	}
	std::optional<Point> Follow(RoutePlan& plan,Point feet,Point goal) const {
		if (!plan.count_ || plan.goal_.x!=goal.x || plan.goal_.z!=goal.z) return {};
		const auto at=[&](std::size_t i) { return Point{plan.via_[i].x,feet.y,plan.via_[i].z}; };
		std::size_t leg=plan.leg_;
		while (leg<plan.count_ && Distance(feet,at(leg))<=Reached) ++leg;
		if (leg==plan.count_) return {}; // direct from these feet was already checked
		// A still-reachable corner can lead into a dead or newly blocked leg.
		// Advance only if actual feet can join the successor and the remainder
		// is still clear. Never revalidate (or walk back to) a completed leg.
		auto from=feet;
		for (std::size_t i=leg;i<plan.count_;++i) {
			const auto to=at(i);
			if (!InDomain(to) || !Clear(from,to)) return {};
			from=to;
		}
		if (!Clear(from,goal)) return {};
		plan.leg_=leg;
		return at(leg);
	}
	static constexpr float Infinity=(std::numeric_limits<float>::infinity)();
	bool InDomain(Point p) const { return domain_.Contains(p,Clearance); }
	static bool Finite(Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); }
	static float DistanceSq(Point a,Point b) {
		const float dx=a.x-b.x,dz=a.z-b.z;
		return dx*dx+dz*dz;
	}
	static float Distance(Point a,Point b) { return std::sqrt(DistanceSq(a,b)); }
	bool Clear(Point a,Point b,std::size_t omit=std::tuple_size_v<Obstacles>) const {
		for (std::size_t i=0;i<boxes_.size();++i)
			if (i!=omit && boxes_[i] && GatePathHits(a,b,*boxes_[i],Clearance)) return false;
		return true;
	}
	std::optional<Point> Escape(Point p,std::size_t blocker,float bodyRadius=0.f) const {
		const auto& b=*boxes_[blocker];
		constexpr float inset=Clearance+CornerMargin;
		const std::array<Point,4> outward{{{b.lower.x-inset,p.y,p.z},{b.upper.x+inset,p.y,p.z},
			{p.x,p.y,b.lower.z-inset},{p.x,p.y,b.upper.z+inset}}};
		float best=Infinity;
		std::optional<Point> next;
		for (const auto point:outward) {
			const float cost=Distance(p,point);
			if (cost>=best || !InDomain(point) || !Clear(point,point) || !Clear(p,point,blocker) ||
				(bodyRadius>0.f && GatePathHits(p,point,b,bodyRadius))) continue;
			best=cost;
			next=point;
		}
		return next; // Outward intent only; the native motor can reject it.
	}
	void PrepareCorners() {
		if (prepared_) return;
		prepared_=true;
		constexpr float inset=Clearance+CornerMargin;
		for (const auto& solid:boxes_) if (solid) {
			for (const float x:{solid->lower.x-inset,solid->upper.x+inset})
				for (const float z:{solid->lower.z-inset,solid->upper.z+inset}) {
					const Point p{x,0.f,z};
					if (InDomain(p) && Clear(p,p)) corners_[cornerCount_++]=p;
				}
		}
		for (std::size_t i=0;i<cornerCount_;++i) for (std::size_t j=0;j<i;++j)
			edges_[i][j]=edges_[j][i]=Clear(corners_[i],corners_[j]) ? Distance(corners_[i],corners_[j]) : Infinity;
	}

	Domain domain_{};
	Obstacles boxes_{};
	std::array<Point,MaxCorners> corners_{};
	std::array<std::array<float,MaxCorners>,MaxCorners> edges_{};
	std::array<GoalField,GoalFieldCapacity> goalFields_{};
	std::size_t goalFieldCount_=0,nextGoalField_=0,goalFieldBuilds_=0,goalFieldReuses_=0;
	std::size_t cornerCount_=0;
	bool valid_=true,prepared_=false;
};

struct LadderApronDomain {
	static constexpr bool AllowOverlapRetreat=true;
	static constexpr bool Contains(Point p,float pad) {
		return InField(p.x-pad,p.z-pad) && InField(p.x+pad,p.z+pad) && p.z<=kFrontOuterZ-pad;
	}
};
class LadderApronRoute : public CastlePlanarRoute<LadderApronDomain,4+kMaxFieldScreens,8> {
public:
	using CastlePlanarRoute::CastlePlanarRoute;
	LadderApronRoute() : CastlePlanarRoute(Obstacles{}) {}
	static constexpr bool OnApron(Point p) { return LadderApronDomain::Contains(p,Clearance); }
};

inline void AppendFieldScreens(LadderApronRoute::Obstacles& solids,IsekaiSiegeTestMaps::Map map) {
	constexpr auto first=std::tuple_size<LadderApronRoute::Obstacles>::value-kMaxFieldScreens;
	const auto count=FieldScreenCount(map);
	for (std::size_t i=0;i<kMaxFieldScreens;++i)
		solids[first+i]=i<count ? std::optional<Bounds>{FieldScreenFootprint(FieldScreenSite(i,map))} : std::nullopt;
}
inline void AppendFieldScreens(LadderApronRoute::Obstacles& solids,bool highridge=false) {
	AppendFieldScreens(solids,highridge ? IsekaiSiegeTestMaps::Map::Castle : IsekaiSiegeTestMaps::Map::Original);
}

// A grounded follower may approach its own marked lane, but must not cut
// across a neighbouring lane while its rider is at the foot. This is a
// walking waypoint only; the original real clearance/step still applies.
inline std::optional<Point> LadderSiblingYieldWaypoint(Point feet,Point goal,Point occupiedMouth,Point occupiedFoot,
	float combinedRadius) {
	const auto finite=[](Point p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (!finite(feet) || !finite(goal) || !finite(occupiedMouth) || !finite(occupiedFoot) ||
		!std::isfinite(combinedRadius) || combinedRadius<=0.f) return {};
	const Bounds occupied{{(std::min)(occupiedMouth.x,occupiedFoot.x),0.f,(std::min)(occupiedMouth.z,occupiedFoot.z)},
		{(std::max)(occupiedMouth.x,occupiedFoot.x),0.f,(std::max)(occupiedMouth.z,occupiedFoot.z)}};
	if (!GatePathHits(feet,goal,occupied,combinedRadius)) return {};
	// Walk back on this side first, then switch lanes behind both riders.
	// No sideways order from a body already touching the occupied corridor.
	const float rearZ=occupied.lower.z-combinedRadius-.45f;
	if (feet.z>rearZ+.15f) return Point{feet.x,feet.y,rearZ};
	return Point{goal.x,feet.y,feet.z};
}

struct LadderSiblingCorridor { Point mouth, foot; float combinedRadius; };
enum class LadderApronWalk : std::uint8_t { Ordinary, Yield, Hold };
struct LadderApronWalkLeg { LadderApronWalk kind; Point target; };

// `next` is the first leg selected by the actual planner (including a
// detour), not the possibly occluded final destination. A fallback planner
// detour to the yield waypoint is not authorized across the busy lane.
inline LadderApronWalkLeg ProtectLadderWalkingLeg(LadderApronRoute& apron,Point feet,Point next,
	const LadderSiblingCorridor* activeSibling) {
	if (!activeSibling) return {LadderApronWalk::Ordinary,next};
	const auto& lane=*activeSibling;
	const auto yield=LadderSiblingYieldWaypoint(feet,next,lane.mouth,lane.foot,lane.combinedRadius);
	if (!yield) return {LadderApronWalk::Ordinary,next};
	const auto checked=apron.Next(feet,*yield);
	if (!checked || checked->x!=yield->x || checked->z!=yield->z) return {LadderApronWalk::Hold,feet};
	return {LadderApronWalk::Yield,*checked};
}

inline bool StationWalkWouldCrossLadderRider(Point feet,Point goal,Point rider) {
	const float toward=(rider.x-feet.x)*(goal.x-feet.x)+(rider.z-feet.z)*(goal.z-feet.z);
	return std::isfinite(toward) && toward>.02f;
}

// Only sustained native peer rejection may request these yields. Queue heads
// retreat on their own track; walking non-heads can take one clear lateral
// step away from the rider. Neither case authorizes real capsule movement.
class LadderPeerYieldPressure {
public:
	using Ticket=IsekaiCastleLadder::Ticket;
	using Actor=IsekaiCastleLadder::Actor;
	static constexpr std::uint64_t ContactSteps=3, YieldSteps=36;
	void Observe(const Ticket& rider,Actor peer,std::uint64_t step,Point feet) {
		ObserveContact(rider,peer,step,feet,{});
	}
	void ObserveCrossing(const Ticket& rider,Actor peer,std::uint64_t step,Point feet,Point riderFeet) {
		if (!LadderApronRoute::OnApron(riderFeet) || !std::isfinite(riderFeet.y)) return;
		ObserveContact(rider,peer,step,feet,riderFeet);
	}
	Actor ActiveCrossingPeer(const Ticket& rider,std::uint64_t step) const {
		return crossing_ && Matches(rider,peer_) && Active(step) ? peer_ : Actor{};
	}
	std::optional<LadderApronWalkLeg> WalkCrossing(LadderApronRoute& apron,const Ticket& rider,
		Actor peer,std::uint64_t step,Point feet,Point riderFeet) const {
		if (!peer.Valid() || ActiveCrossingPeer(rider,step)!=peer || !LadderApronRoute::OnApron(feet) ||
			!std::isfinite(feet.y) || !std::isfinite(riderFeet.x) || !std::isfinite(riderFeet.y) ||
			!std::isfinite(riderFeet.z) || std::fabs(feet.y-riderFeet.y)>2.f ||
			// If the rider has moved onto the planned side, cancel rather
			// than send the follower across the occupied lane.
			crossingSign_*(feet.x-riderFeet.x)<-.02f) return {};
		if (crossingSign_*(crossingX_-feet.x)<=kLadderStandbyArrival)
			return LadderApronWalkLeg{LadderApronWalk::Hold,feet};
		const auto next=apron.Next(feet,{crossingX_,feet.y,feet.z});
		if (!next || next->x!=crossingX_ || next->z!=feet.z) return {};
		return LadderApronWalkLeg{LadderApronWalk::Yield,*next};
	}
	std::optional<LadderApronWalkLeg> Walk(LadderApronRoute& apron,const Ticket& currentRider,
		Actor peer,std::uint64_t step,Point feet) const {
		if (!Matches(currentRider,peer) || crossing_ || !Active(step) ||
			!LadderApronRoute::OnApron(feet) || !std::isfinite(feet.y)) return {};
		// Near the target, wait behind the contact point instead of alternating
		// between the blocked standby mark and the rear waypoint each step.
		if (feet.z<=rearZ_+kLadderStandbyArrival) return LadderApronWalkLeg{LadderApronWalk::Hold,feet};
		const auto next=apron.Next(feet,{feet.x,feet.y,rearZ_});
		if (!next || next->x!=feet.x || next->z!=rearZ_)
			return LadderApronWalkLeg{LadderApronWalk::Hold,feet};
		return LadderApronWalkLeg{LadderApronWalk::Yield,*next};
	}
private:
	bool Active(std::uint64_t step) const { return began_ && step>=began_ && step-began_<YieldSteps; }
	void ObserveContact(const Ticket& rider,Actor peer,std::uint64_t step,Point feet,std::optional<Point> crossingFrom) {
		if (!rider.Valid() || rider.direction!=IsekaiCastleLadder::Direction::Ascend || !peer.Valid() ||
			peer==rider.actor || !step || !LadderApronRoute::OnApron(feet) || !std::isfinite(feet.y)) return;
		if (step<=last_) return;
		const bool sameContact=Matches(rider,peer) && crossing_==crossingFrom.has_value();
		if (!sameContact || step-last_!=1u) {
			// Keep an active yield through the short contact-free interval
			// created when that very soldier starts moving away.
			if (sameContact && Active(step)) { last_=step; return; }
			rider_=rider; peer_=peer; streak_=0; began_=0; crossing_=crossingFrom.has_value();
		}
		last_=step;
		if (streak_<ContactSteps && ++streak_==ContactSteps) {
			began_=step;
			rearZ_=feet.z-kLadderStandbySetback*.40f;
			if (crossingFrom) {
				const float dx=feet.x-crossingFrom->x;
				crossingSign_=dx<-.001f ? -1.f : dx>.001f ? 1.f : rider.channel==0 ? -1.f : 1.f;
				crossingX_=feet.x+crossingSign_*kLadderStandbySetback*.40f;
			}
		}
	}
	bool Matches(const Ticket& rider,Actor peer) const {
		return rider.Valid() && rider.key==rider_.key && rider.actor==rider_.actor &&
			rider.channel==rider_.channel && rider.serial==rider_.serial && rider.direction==rider_.direction && peer==peer_;
	}
	Ticket rider_{};
	Actor peer_{};
	float rearZ_=0.f,crossingX_=0.f,crossingSign_=0.f;
	bool crossing_=false;
	std::uint64_t last_=0,began_=0,streak_=0;
};

inline constexpr Bounds KeepLadderCrewLanes(Bounds native,Point ladderFeet) {
	constexpr float half=kLadderCrewX+.34f;
	native.lower.x=(std::min)(native.lower.x,ladderFeet.x-half);
	native.upper.x=(std::max)(native.upper.x,ladderFeet.x+half);
	return native;
}

// Foot routing only: a moving cart's instantaneous corner is not a safe
// place to cross its nose. Keep the real rear and the signed destination
// nose; followers can switch sides behind the cart, not in front of it.
inline constexpr Bounds ReserveLadderMarchLane(Bounds native,Point feet,Point dock) {
	auto lane=KeepLadderCrewLanes(native,feet);
	const float nose=(std::max)(0.f,native.upper.z-feet.z);
	lane.upper.z=(std::max)(native.upper.z,dock.z+nose);
	return lane;
}

struct LadderApronIntent {
	LadderApronRoute::RoutePlan plan{};
	std::optional<Point> Step(LadderApronRoute& apron,Point feet,Point destination) {
		return apron.Next(feet,destination,&plan);
	}
};

} // namespace IsekaiCastleMap
