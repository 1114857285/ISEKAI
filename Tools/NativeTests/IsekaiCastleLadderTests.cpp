#include "../../IsekaiCastleLadder.h"
#include "../../IsekaiCastleLadderApproach.h"
#include "../../IsekaiCastleLadderApproachTurns.h"
#include "../../IsekaiCastleLadderCue.h"
#include "../../IsekaiCastleBattleHud.h"
#include "../../LocalStationArrival.h"

#include <cmath>
#include <cstdlib>
#include <iostream>

using namespace IsekaiCastleLadder;
static unsigned checks = 0;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static LinkSpec Design(std::size_t count = 2) {
	LinkSpec spec{};
	spec.key = { 41, 3, { 70, 4 }, 1 };
	spec.lowerOwner = 1001;
	spec.upperOwner = 1002;
	spec.channelCount = count;
	for (std::size_t i=0; i<MaxChannels; ++i) {
		const float x = 1.25f * static_cast<float>(i);
		spec.channels[i] = { {x,0,0}, {x,.02f,.46f}, {x,4.98f,1.20f}, {x,5,1.80f} };
	}
	return spec;
}
static GeometryReceipt Proof(const LinkSpec& spec, std::uint64_t step = 200) {
	GeometryReceipt proof{ spec.key, step, spec.lowerOwner, spec.upperOwner,
		spec.capsuleRadius,spec.capsuleHeight,spec.skin,{} };
	for (auto& c : proof.channels) c = { true,true,true,true };
	return proof;
}
static Observation At(const LinkSpec& spec, Actor actor, Point feet, std::uint64_t step,
	std::uint64_t support = 0) {
	return { spec.key, actor, step, feet, support, true, support != 0, true };
}
static std::optional<Ticket> Admit(TraversalLink& link, const LinkSpec& spec, Actor actor,
	std::size_t channel, Direction direction, std::uint64_t step = 200) {
	const bool up = direction == Direction::Ascend;
	return link.TryReserve(spec.key,actor,direction,At(spec,actor,
		up ? spec.channels[channel].lowerLanding : spec.channels[channel].upperLanding,
		step,up ? spec.lowerOwner : spec.upperOwner));
}

static void BindingAndCapacity() {
	const auto spec = Design(MaxChannels);
	TraversalLink link;
	CHECK(!link.Publish(spec,{}));
	auto proof = Proof(spec);
	--proof.key.round;
	CHECK(!link.Publish(spec,proof));
	proof = Proof(spec);
	proof.channels[3].descendClear = false;
	CHECK(!link.Publish(spec,proof));
	proof = Proof(spec);
	proof.radius -= .01f;
	CHECK(!link.Publish(spec,proof));
	proof = Proof(spec);
	proof.upperOwner = spec.lowerOwner;
	CHECK(!link.Publish(spec,proof));
	auto bad = spec;
	bad.channels[3].foot.x -= .38f;
	CHECK(!link.Publish(bad,Proof(bad)));
	bad = spec;
	bad.channelCount = MaxChannels+1;
	CHECK(!link.Publish(bad,Proof(bad)));
	CHECK(link.Publish(spec,Proof(spec)) && link.Open());
	CHECK(!Admit(link,spec,{2,1},0,Direction::Ascend,199));
	CHECK(!Admit(link,spec,spec.key.device,0,Direction::Ascend));
	CHECK(!link.TryReserve(spec.key,{2,1},Direction::Ascend,At(spec,{2,1},{0,0,.42f},200,spec.lowerOwner)));
	CHECK(!link.TryReserve(spec.key,{2,1},Direction::Ascend,At(spec,{2,1},{0,0,0},200,spec.upperOwner)));
	const auto one = Admit(link,spec,{2,1},0,Direction::Ascend);
	CHECK(one && link.CountReserved() == 1);
	CHECK(!Admit(link,spec,{2,2},1,Direction::Ascend));
	CHECK(!Admit(link,spec,{7,1},1,Direction::Descend));
	CHECK(!Admit(link,spec,{7,1},0,Direction::Ascend));
	CHECK(Admit(link,spec,{3,1},1,Direction::Ascend));
	CHECK(Admit(link,spec,{4,1},2,Direction::Ascend));
	CHECK(Admit(link,spec,{5,1},3,Direction::Ascend));
	CHECK(link.CountReserved() == MaxChannels);
	CHECK(!Admit(link,spec,{7,1},0,Direction::Ascend));
	CHECK(link.Find({3,1}) && !link.Find({3,2}));
}

static void AcceptSlightlyBehindEntry() {
	const auto spec = Design(1);
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const Actor actor{11,1};
	const auto ticket = link.TryReserve(spec.key,actor,Direction::Ascend,
		At(spec,actor,{0,0,-.11f},200,spec.lowerOwner));
	CHECK(ticket);
	CHECK(link.Advance(*ticket,At(spec,actor,{0,0,-.09f},201,spec.lowerOwner)) == Status::Moving);
	CHECK(link.Advance(*ticket,At(spec,actor,{0,0,-.09f},202,spec.lowerOwner)) == Status::Held);
}

static void FinalAlignmentFitsOriginalEntryGate() {
	using namespace IsekaiLocalStationArrival;
	const auto spec = Design(1);
	const auto mouth = spec.channels[0].lowerLanding;
	const Actor actor{22,4};
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	CHECK(link.ReadApproachAccess(spec.key,0,Direction::Ascend)==ApproachAccess::Entry);
	const float standard = StopMeters(Mode::Standard);
	const float aligned = StopMeters(Mode::FinalAlignment);
	CHECK(standard == .14f && aligned == .07f);
	CHECK(RemainingTravel(standard,Mode::Standard)==0.f);
	CHECK(std::fabs(RemainingTravel(standard,Mode::FinalAlignment)-.07f)<.00001f);
	CHECK(RemainingTravel(aligned,Mode::FinalAlignment)==0.f);
	CHECK(RemainingTravel(.03f,Mode::FinalAlignment)==0.f);
	const DeckEdgeSupport east{4173,-2.842f};
	// Real interrupted body: feet touch the deck but its center is outside.
	CHECK(DeckEdgeProbeZ(east,.34f,-3.16133f,-3.132f,0.f)==east.insetZ);
	CHECK(!DeckEdgeProbeZ({},.34f,-3.16133f,-3.132f,0.f));
	CHECK(!DeckEdgeProbeZ(east,.34f,-3.31f,-3.28f,0.f));
	CHECK(!DeckEdgeProbeZ(east,.34f,-3.14f,-3.16f,0.f));
	CHECK(!DeckEdgeProbeZ(east,.34f,-3.14f,-3.14f,0.f));
	CHECK(!DeckEdgeProbeZ(east,.34f,-3.14f,-3.12f,.025f));
	CHECK(!DeckEdgeProbeZ(east,.34f,-2.87f,-2.83f,0.f)); // center now has authority
	CHECK(MatchesDeckEdgeFloor(east,4173,0.f,1.f));
	CHECK(!MatchesDeckEdgeFloor(east,4171,0.f,1.f));
	CHECK(!MatchesDeckEdgeFloor(east,4173,.08f,1.f));
	CHECK(!MatchesDeckEdgeFloor(east,4173,0.f,.55f));

	// Models an allowed support height and foot-contact gap without claiming a native raycast.
	constexpr float groundHeight=.02f, feetHeight=.06f;
	CHECK(groundHeight<=.024f && std::fabs(feetHeight-groundHeight)<=.052f);
	const auto sample = [&](float distance) {
		return At(spec,actor,{mouth.x,mouth.y+feetHeight,mouth.z-distance},200,spec.lowerOwner);
	};
	CHECK(!link.CanReserve(spec.key,actor,Direction::Ascend,sample(standard)));
	CHECK(link.CanReserve(spec.key,actor,Direction::Ascend,sample(aligned)));
	CHECK(link.CountReserved()==0);
	auto denied = sample(aligned); denied.supportOwner = spec.upperOwner;
	CHECK(!link.CanReserve(spec.key,actor,Direction::Ascend,denied));
	denied = sample(aligned); denied.sweepClear = false;
	CHECK(!link.CanReserve(spec.key,actor,Direction::Ascend,denied));
	denied = sample(aligned); denied.grounded = false;
	CHECK(!link.CanReserve(spec.key,actor,Direction::Ascend,denied));
	denied = sample(aligned); denied.physicsStep = 199;
	CHECK(!link.CanReserve(spec.key,actor,Direction::Ascend,denied));
	const auto ticket = link.TryReserve(spec.key,actor,Direction::Ascend,sample(aligned));
	CHECK(ticket && link.CountReserved()==1);
	CHECK(link.Cancel(*ticket) && link.ConsumeDrop(*ticket) && link.CountReserved()==0);
	std::cout << "Cloudbreak ladder final alignment: walking stop is inside the original entry gate.\n";
}

static void DiscoverableIsNotMountable() {
	const auto spec = Design();
	TraversalLink link;
	const Actor actor{7,1};
	const auto lower = spec.channels[0].lowerLanding;
	const auto other = spec.channels[1].lowerLanding;
	CHECK(!link.CanApproach(spec.key,actor,Direction::Ascend,lower));
	CHECK(link.Publish(spec,Proof(spec)));
	CHECK(link.ChannelReadyForApproach(spec.key,0,Direction::Ascend));
	CHECK(link.ChannelReadyForApproach(spec.key,1,Direction::Descend));
	CHECK(!link.ChannelReadyForApproach(spec.key,MaxChannels,Direction::Ascend));
	CHECK(!link.CanApproach(spec.key,actor,Direction::Ascend,{lower.x,lower.y,lower.z-.30f}));
	CHECK(link.CanApproach(spec.key,actor,Direction::Ascend,lower));
	CHECK(link.CountReserved() == 0);
	CHECK(!link.TryReserve(spec.key,actor,Direction::Ascend,At(spec,actor,lower,200)));
	const auto blocker = Admit(link,spec,{8,1},0,Direction::Ascend);
	CHECK(blocker);
	CHECK(link.Occupant(0) && link.Occupant(0)->actor==blocker->actor);
	CHECK(!link.Occupant(1) && !link.Occupant(MaxChannels));
	CHECK(!link.ChannelReadyForApproach(spec.key,0,Direction::Ascend));
	CHECK(link.ChannelReadyForApproach(spec.key,1,Direction::Ascend));
	CHECK(!link.ChannelReadyForApproach(spec.key,1,Direction::Descend));
	CHECK(!link.CanApproach(spec.key,actor,Direction::Ascend,lower));
	CHECK(link.CanApproach(spec.key,actor,Direction::Ascend,other));
	CHECK(!link.CanApproach(spec.key,actor,Direction::Descend,spec.channels[1].upperLanding));
	CHECK(link.Cancel(*blocker) && !link.CanApproach(spec.key,actor,Direction::Ascend,other));
	CHECK(!link.ChannelReadyForApproach(spec.key,1,Direction::Ascend));
	CHECK(link.ConsumeDrop(*blocker) && link.CanApproach(spec.key,actor,Direction::Ascend,lower));
	const auto descending=Admit(link,spec,{12,2},1,Direction::Descend);
	CHECK(descending && !link.ChannelReadyForApproach(spec.key,0,Direction::Ascend));
	CHECK(link.ChannelReadyForApproach(spec.key,0,Direction::Descend));
	CHECK(link.Cancel(*descending) && link.ConsumeDrop(*descending));
	CHECK(link.Invalidate(spec.key) && !link.CanApproach(spec.key,actor,Direction::Ascend,lower));
}

static void PromptUsesReservationConditionsWithoutTakingChannel() {
	const auto spec = Design(1);
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const Actor actor{5,9};
	for (auto direction : {Direction::Ascend,Direction::Descend}) {
		const bool up = direction == Direction::Ascend;
		const auto& lane = spec.channels[0];
		const auto feet = up ? lane.lowerLanding : lane.upperLanding;
		const auto owner = up ? spec.lowerOwner : spec.upperOwner;
		const auto valid = At(spec,actor,feet,240,owner);
		const auto denied = [&](const Observation& contact) {
			CHECK(link.CanApproach(spec.key,actor,direction,feet));
			CHECK(!link.CanReserve(spec.key,actor,direction,contact));
			CHECK(!link.TryReserve(spec.key,actor,direction,contact));
			CHECK(link.CountReserved() == 0);
		};
		auto bad = valid; bad.supportOwner = up ? spec.upperOwner : spec.lowerOwner; denied(bad);
		bad = valid; bad.sweepClear = false; denied(bad);
		bad = valid; bad.grounded = false; denied(bad);
		bad = valid; bad.physicsStep = 199; denied(bad);
		CHECK(link.CanReserve(spec.key,actor,direction,valid));
		CHECK(link.CanReserve(spec.key,actor,direction,valid) && link.CountReserved() == 0);
		const auto issued = link.TryReserve(spec.key,actor,direction,valid);
		CHECK(issued && !link.CanReserve(spec.key,actor,direction,valid));
		CHECK(link.Cancel(*issued) && link.ConsumeDrop(*issued));
	}
}

static void ObserveSuccess(Direction direction) {
	const auto spec = Design(1);
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const Actor actor{19,7};
	const auto ticket = Admit(link,spec,actor,0,direction);
	CHECK(ticket && link.Order(*ticket)->phase == Phase::Approach);
	const bool up = direction == Direction::Ascend;
	Point feet = up ? spec.channels[0].lowerLanding : spec.channels[0].upperLanding;
	std::uint64_t tick = 200;
	CHECK(link.Advance(*ticket,At(spec,actor,feet,tick,spec.lowerOwner)) == Status::Rejected);
	bool climbed = false, dismounted = false, reachedExitWithoutGround = false, finished = false;
	for (unsigned i=0; i<120 && !finished; ++i) {
		const auto order = link.Order(*ticket);
		CHECK(order);
		const auto dx = order->targetFeet.x-feet.x, dy = order->targetFeet.y-feet.y, dz = order->targetFeet.z-feet.z;
		const float distance = std::sqrt(dx*dx+dy*dy+dz*dz);
		const float factor = distance > .12f ? .12f/distance : 1.f;
		feet.x += dx*factor; feet.y += dy*factor; feet.z += dz*factor;
		climbed |= order->phase == Phase::Climb;
		dismounted |= order->phase == Phase::Dismount;
		const bool atLand = dismounted && distance <= .12f;
		++tick;
		if (atLand && !reachedExitWithoutGround) {
			CHECK(link.Advance(*ticket,At(spec,actor,feet,tick,up ? spec.lowerOwner : spec.upperOwner)) == Status::Held);
			CHECK(!link.Evidence().last.Valid());
			reachedExitWithoutGround = true;
			CHECK(link.Order(*ticket)->phase == Phase::Dismount);
			continue;
		}
		const auto obs = At(spec,actor,feet,tick,atLand ? (up ? spec.upperOwner : spec.lowerOwner) : 0);
		const auto status = link.Advance(*ticket,obs);
		CHECK(status == Status::Moving || status == Status::Held || status == Status::Finished);
		finished = status == Status::Finished;
	}
	CHECK(climbed && dismounted && reachedExitWithoutGround && finished);
	CHECK(link.CountReserved() == 0 && !link.Order(*ticket));
	CHECK(link.Advance(*ticket,At(spec,actor,feet,++tick,spec.upperOwner)) == Status::Rejected);
	const auto evidence = link.Evidence();
	CHECK(evidence.ascended == (up ? 1u : 0u) && evidence.descended == (up ? 0u : 1u) && evidence.interrupted == 0u);
	CHECK(evidence.last.actor == actor && evidence.last.serial == ticket->serial && evidence.lastObservedStep+1u == tick);
	CHECK(evidence.exitSupportOwner == (up ? spec.upperOwner : spec.lowerOwner));
}

// Replay the authored feet path against the fallback motor's per-axis
// displacement filter. This is numerical coverage, not a physics run.
struct ReplayResult { bool finished = false; float worstShallowError = 0.f; };
static ReplayResult ReplayCloudbreakLane(unsigned lane, Direction direction, float hz, bool useLadderMinimum,
	bool legacyTransfer=false) {
	const auto& route = IsekaiCastleMap::kClimbingRoutes[lane];
	const auto toFeet = [](IsekaiCastleMap::Point p) {
		p.x += .55f;
		const auto world = IsekaiCastleMap::ToWorld(p);
		return Point{world.x,world.y,world.z};
	};
	auto lower = route.foot;
	lower.z -= IsekaiCastleMap::kLadderLowerLandingSetback;
	auto spec = Design(1);
	const auto upper=legacyTransfer ? route.clearExit : IsekaiCastleMap::LadderUpperLanding(lane,0.f);
	spec.channels[0] = {toFeet(lower),toFeet(route.foot),toFeet(route.crest),toFeet(upper)};
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const Actor actor{25,6};
	const auto ticket = Admit(link,spec,actor,0,direction);
	CHECK(ticket);
	const bool up = direction == Direction::Ascend;
	const auto path = detail::Points(spec.channels[0],direction);
	const auto exitOwner = up ? spec.upperOwner : spec.lowerOwner;
	auto feet = path.front();
	const float dt = 1.f/hz;
	const float floor = detail::MotorMinimumTravel(.001f,useLadderMinimum);
	ReplayResult replay{};
	bool reachedClimb = false;
	for (unsigned i=1; i<static_cast<unsigned>(20.f*hz); ++i) {
		const auto order = link.Order(*ticket);
		CHECK(order);
		const auto travel = detail::MotorDelta(*order,feet,dt);
		CHECK(detail::Dot(travel,travel) <= detail::DistanceSq(order->targetFeet,feet)+.000001f);
		if (std::hypot(travel.x,travel.z) > floor) { feet.x += travel.x; feet.z += travel.z; }
		if (std::fabs(travel.y) > floor) feet.y += travel.y;
		if (!up && order->phase == Phase::Approach) {
			const float progress = (feet.z-path[0].z)/(path[1].z-path[0].z);
			const float expected = path[0].y+(path[1].y-path[0].y)*progress;
			replay.worstShallowError = (std::max)(replay.worstShallowError,std::fabs(feet.y-expected));
		}
		reachedClimb |= order->phase == Phase::Climb;
		const bool landing = order->phase == Phase::Dismount && detail::Near(feet,path.back(),.05f);
		const auto status = link.Advance(*ticket,At(spec,actor,feet,200+i,landing ? exitOwner : 0));
		if (const auto next=link.Order(*ticket); up && order->phase==Phase::Climb && next && next->phase==Phase::Dismount)
			CHECK(detail::Near(feet,path[2],.025f));
		if (status == Status::DropRequired) {
			if (!useLadderMinimum) CHECK(order->phase == Phase::Approach);
			CHECK(link.ConsumeDrop(*ticket));
			return replay;
		}
		CHECK(status != Status::Rejected);
		if (status == Status::Finished) {
			CHECK(reachedClimb && landing && !link.CountReserved());
			replay.finished = true;
			return replay;
		}
	}
	return replay;
}

static void CloudbreakShallowTransfer() {
	CHECK(detail::PhaseEndRadius(Phase::Climb,Direction::Ascend,.15f)==.025f);
	CHECK(detail::PhaseEndRadius(Phase::Climb,Direction::Descend,.15f)==.15f);
	CHECK(detail::PhaseEndRadius(Phase::Approach,Direction::Ascend,.15f)==.15f);
	// Preserve the former shallow target as a separate numerical witness for
	// the fallback motion floor, even though the signed real deck is nearer.
	CHECK(detail::MotorMinimumTravel(.001f,false) == .001f);
	CHECK(detail::MotorMinimumTravel(.004f,false) == .004f);
	CHECK(detail::MotorMinimumTravel(.001f,true) == .0001f);
	for (unsigned lane=0; lane<2; ++lane) {
		for (float hz : {60.f,120.f}) {
			const auto old=ReplayCloudbreakLane(lane,Direction::Descend,hz,false,true);
			CHECK(old.worstShallowError>.08f);
		}
		CHECK(!ReplayCloudbreakLane(lane,Direction::Descend,240.f,false,true).finished);
		for (float hz : {30.f,60.f,120.f,240.f}) {
			CHECK(ReplayCloudbreakLane(lane,Direction::Ascend,hz,true).finished);
			const auto repaired = ReplayCloudbreakLane(lane,Direction::Descend,hz,true);
			CHECK(repaired.finished && repaired.worstShallowError < .002f);
		}
	}
}

static void SupportedLandingWhileBlocked() {
	using namespace IsekaiCastleMap;
	for (unsigned wing=0;wing<2;++wing) {
		auto spec=Design(1);
		const auto& route=kClimbingRoutes[wing];
		const auto local=[](IsekaiCastleMap::Point p) { return IsekaiCastleLadder::Point{p.x,p.y,p.z}; };
		const auto foot=local(route.foot);
		spec.channels[0]={{foot.x,foot.y,foot.z-kLadderLowerLandingSetback},foot,local(route.crest),local(LadderUpperLanding(wing,0.f))};
		const auto path=detail::Points(spec.channels[0],Direction::Ascend);
		const auto between=[](IsekaiCastleLadder::Point a,IsekaiCastleLadder::Point b,float t) {
			return IsekaiCastleLadder::Point{a.x+(b.x-a.x)*t,a.y+(b.y-a.y)*t,a.z+(b.z-a.z)*t};
		};
		const Actor actor{71,1};
		for (unsigned mode=0;mode<5;++mode) {
			TraversalLink link;
			CHECK(link.Publish(spec,Proof(spec)));
			const auto ticket=Admit(link,spec,actor,0,Direction::Ascend);
			CHECK(ticket);
			std::uint64_t now=200;
			const auto walk=[&](size_t leg,float stop) {
				const auto target=between(path[leg],path[leg+1],stop);
				const auto count=static_cast<unsigned>(std::ceil(std::sqrt(detail::DistanceSq(path[leg],target))/.13f));
				for (unsigned s=1;s<=count;++s) {
					const auto feet=between(path[leg],target,static_cast<float>(s)/count);
					CHECK(link.Advance(*ticket,At(spec,actor,feet,++now))!=Status::DropRequired);
				}
				return target;
			};
			walk(0,1.f); walk(1,1.f);
			const auto near=walk(2,.94f);
			CHECK(link.Order(*ticket)->phase==Phase::Dismount);
			auto held=At(spec,actor,{near.x,near.y,near.z},++now,spec.upperOwner);
			held.feet.y=path[3].y;
			held.sweepClear=false;
			if (mode==2) held.supportOwner=spec.lowerOwner;
			if (mode==3) held.feet.z+=.023f;
			if (mode==4) held.grounded=false;
			if (mode>=2) {
				CHECK(link.Advance(*ticket,held)==Status::DropRequired);
				CHECK(link.ConsumeDrop(*ticket));
				CHECK(link.Evidence().lastStop==StopReason::MovedWhileBlocked && !link.Evidence().ascended);
				continue;
			}
			CHECK(link.Advance(*ticket,held)==Status::Held && !link.Evidence().ascended);
			if (mode==0) {
				const auto ready=At(spec,actor,path[3],++now,spec.upperOwner);
				CHECK(link.Advance(*ticket,ready)==Status::Finished && link.Evidence().ascended==1);
			} else {
				link.ExpireStalled(spec.key,now+spec.maxStepsWithoutProgress);
				CHECK(link.ConsumeDrop(*ticket));
				CHECK(link.Evidence().lastStop==StopReason::Obstructed && !link.Evidence().ascended);
			}
		}
	}
}

static void InvalidationAndBadTravel() {
	CHECK(ClassifyControlInterruption(true,true,true)==StopReason::CombatHitReaction);
	CHECK(ClassifyControlInterruption(false,true,true)==StopReason::ForcedMotion);
	CHECK(ClassifyControlInterruption(false,false,true)==StopReason::ActionConflict);
	CHECK(ClassifyControlInterruption(false,false,false)==StopReason::ControlInterrupted);
	const auto spec = Design(1);
	const Actor actor{12,3};
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const auto one = Admit(link,spec,actor,0,Direction::Ascend);
	CHECK(one);
	CHECK(link.Advance(*one,At(spec,{12,4},spec.channels[0].foot,201)) == Status::Rejected);
	CHECK(link.Advance(*one,At(spec,actor,spec.channels[0].upperLanding,201,spec.upperOwner)) == Status::DropRequired);
	CHECK(!link.Order(*one) && link.Find(actor));
	CHECK(!Admit(link,spec,{13,3},0,Direction::Ascend,202));
	CHECK(link.ConsumeDrop(*one) && !link.ConsumeDrop(*one));
	CHECK(link.Evidence().interrupted == 1u && !link.Evidence().ascended && !link.Evidence().descended);
	CHECK(link.Evidence().last.serial == one->serial && !link.Evidence().exitSupportOwner);
	CHECK(link.Evidence().lastPhase==Phase::Approach && link.Evidence().lastStop==StopReason::OutsideCorridor);

	const auto two = Admit(link,spec,actor,0,Direction::Ascend,203);
	CHECK(two && two->serial != one->serial && !link.Cancel(*one));
	CHECK(link.Advance(*two,At(spec,actor,{0,0,.12f},204)) == Status::Moving);
	CHECK(link.Advance(*two,At(spec,actor,{0,0,.05f},205)) == Status::DropRequired);
	CHECK(link.ConsumeDrop(*two));

	const auto three = Admit(link,spec,actor,0,Direction::Ascend,206);
	CHECK(three);
	auto blocked = At(spec,actor,spec.channels[0].lowerLanding,207,spec.lowerOwner);
	blocked.sweepClear = false;
	CHECK(link.Advance(*three,blocked) == Status::Held);
	link.ExpireStalled(spec.key,207+spec.maxStepsWithoutProgress);
	CHECK(!link.Order(*three) && link.ConsumeDrop(*three));
	CHECK(link.Evidence().lastStop==StopReason::Obstructed);
	const auto& approachDrops=link.Evidence().drops[static_cast<std::size_t>(Phase::Approach)];
	CHECK(approachDrops[static_cast<std::size_t>(StopReason::OutsideCorridor)]==1u);
	CHECK(approachDrops[static_cast<std::size_t>(StopReason::Reversed)]==1u);
	CHECK(approachDrops[static_cast<std::size_t>(StopReason::Obstructed)]==1u);

	const auto four = Admit(link,spec,actor,0,Direction::Ascend,400);
	CHECK(four);
	auto replacement = spec;
	++replacement.key.revision;
	CHECK(!link.Invalidate(replacement.key));
	CHECK(link.Invalidate(spec.key) && !link.Open() && !link.Order(*four));
	CHECK(!link.Publish(replacement,Proof(replacement,402)));
	CHECK(link.Advance(*four,At(spec,actor,spec.channels[0].lowerLanding,401)) == Status::DropRequired);
	CHECK(link.ConsumeDrop(*four));
	CHECK(link.Evidence().lastStop==StopReason::RouteClosed);
	CHECK(!link.Publish(spec,Proof(spec,403)));
	CHECK(!link.Publish(replacement,Proof(replacement,200)));
	CHECK(link.Publish(replacement,Proof(replacement,404)));
	CHECK(link.Evidence().interrupted == 4u); // Revision within the visit doesn't clear the report.
	CHECK(!Admit(link,spec,actor,0,Direction::Ascend,404));
	const auto five = Admit(link,replacement,actor,0,Direction::Descend,404);
	CHECK(five);
	auto death = At(replacement,actor,replacement.channels[0].upperLanding,405);
	death.alive = false;
	CHECK(link.Advance(*five,death) == Status::DropRequired);
	CHECK(link.ConsumeDrop(*five));
	CHECK(link.Evidence().lastStop==StopReason::LostActor);
	const auto six = Admit(link,replacement,{12,4},0,Direction::Descend,406);
	CHECK(six && !link.Cancel(*five));
	CHECK(link.Cancel(*six,StopReason::CombatHitReaction) && !link.Order(*six) && link.ConsumeDrop(*six));
	CHECK(link.Evidence().ascentCombatDrops==0u); // Descent and geometry failures don't ration ascent.
	const auto seven = Admit(link,replacement,{12,4},0,Direction::Ascend,407);
	CHECK(seven && link.Cancel(*seven,StopReason::CombatHitReaction) && link.ConsumeDrop(*seven));
	CHECK(!link.ConsumeDrop(*seven) && link.Evidence().ascentCombatDrops==1u);
	auto nextRound=replacement;
	++nextRound.key.round;
	CHECK(link.Publish(nextRound,Proof(nextRound,408)));
	CHECK(!link.Evidence().last.Valid() && !link.Evidence().interrupted && !link.Evidence().ascentCombatDrops);
}

static void DestroyedLadderReleasesBothRidersWithoutASuccess() {
	const auto spec=Design();
	TraversalLink link;
	CHECK(link.Publish(spec,Proof(spec)));
	const Actor west{31,2}, east{32,4};
	const auto a=Admit(link,spec,west,0,Direction::Ascend);
	const auto b=Admit(link,spec,east,1,Direction::Ascend);
	CHECK(a && b && link.CountReserved()==2);
	CHECK(link.Advance(*a,At(spec,west,{0,0,.06f},201))==Status::Moving);
	CHECK(link.Advance(*b,At(spec,east,{1.25f,0,.06f},201))==Status::Moving);
	CHECK(link.Invalidate(spec.key));
	CHECK(!link.Order(*a) && !link.Order(*b));
	CHECK(!Admit(link,spec,{33,1},0,Direction::Ascend,202));
	CHECK(!link.Find({west.id,west.generation+1}));
	CHECK(link.Advance(*a,At(spec,west,spec.channels[0].upperLanding,202,spec.upperOwner))==Status::DropRequired);
	CHECK(link.ConsumeDrop(*a) && !link.ConsumeDrop(*a) && link.CountReserved()==1);
	CHECK(link.Find(east) && link.ConsumeDrop(*b) && !link.CountReserved());
	CHECK(link.Evidence().interrupted==2u && !link.Evidence().ascended && !link.Evidence().descended);
	CHECK(!link.Evidence().exitSupportOwner && !link.Open());
}

static void CollapsedWingDoesNotHideTheUsableWingOrClaimANewRoundLoss() {
	using namespace IsekaiCastleBattle;
	const auto west=Design();
	auto east=Design(1);
	++east.key.device.id;
	TraversalLink a,b;
	CHECK(a.Publish(west,Proof(west)) && b.Publish(east,Proof(east)));
	const auto hanging=Admit(a,west,{44,2},0,Direction::Ascend);
	CHECK(hanging && a.Advance(*hanging,At(west,hanging->actor,{0,0,.10f},201))==Status::Moving);
	const auto boardAt=[&](LadderRouteFacts x,LadderRouteFacts y) {
		return RouteBoard{RouteStatus::Sealed,RouteStatus::Blocked,ReadLadderRouteStatus(x),ReadLadderRouteStatus(y)};
	};
	for (unsigned mask=0;mask<16;++mask) {
		const LadderRouteFacts removed{true,false,(mask&1u) ? LadderPublication::Open : LadderPublication::Unpublished,
			(mask&2u)!=0,true,(mask&4u)!=0,(mask&8u)!=0};
		CHECK(ReadLadderRouteStatus(removed)==RouteStatus::Lost);
		auto unbound=removed;
		unbound.bound=false;
		CHECK(ReadLadderRouteStatus(unbound)==RouteStatus::Unknown && !NoEntryCanOpen(boardAt(removed,unbound),{}));
	}
	CHECK(a.Invalidate(west.key) && !a.Order(*hanging));
	const LadderRouteFacts closed{true,true,LadderPublication::Retired,true,true,false,false};
	const LadderRouteFacts open{true,true,LadderPublication::Open,b.ChannelReadyForApproach(east.key,0,Direction::Ascend),
		true,false,false};
	CHECK(ReadLadderRouteStatus(closed)==RouteStatus::Lost && ReadLadderRouteStatus(open)==RouteStatus::Open);
	CHECK(!NoEntryCanOpen(boardAt(closed,open),{}));
	const auto eastClimber=Admit(b,east,{45,1},0,Direction::Ascend,202);
	CHECK(eastClimber && b.Order(*eastClimber) && a.ConsumeDrop(*hanging));
	auto busy=open;
	busy.accepting=b.ChannelReadyForApproach(east.key,0,Direction::Ascend);
	CHECK(ReadLadderRouteStatus(busy)==RouteStatus::Busy && !NoEntryCanOpen(boardAt(closed,busy),{}));
	CHECK(b.Invalidate(east.key));
	const auto inaccessible=boardAt(closed,closed);
	CHECK(NoEntryCanOpen(inaccessible,{}) && !NoEntryCanOpen(inaccessible,{true,true}));
	CHECK(b.ConsumeDrop(*eastClimber));
	++east.key.round;
	CHECK(b.Publish(east,Proof(east,210)));
	CHECK(!b.Cancel(*eastClimber) && b.Evidence().interrupted==0);
}

static void ApproachTurnsYieldToReadySoldiers() {
	using Turns=IsekaiCastleMap::LadderApproachTurns<3>;
	using FloorPoint=IsekaiCastleMap::Point;
	const std::array left{true,false};
	for (const unsigned hz:{30u,60u,120u,240u}) {
		Turns queue;
		std::array<std::optional<FloorPoint>,3> feet{FloorPoint{0,0,0},FloorPoint{3,0,0},std::nullopt};
		const auto inspect=[&](std::size_t i){ return feet[i]; };
		const auto score=[&](std::size_t i)->std::optional<std::array<float,2>> {
			if (!inspect(i)) return {};
			return std::array{float(i+1),float(3-i)};
		};
		queue.Fill(left,score);
		CHECK(queue.Head(0)==0 && queue.Head(1)==Turns::None);
		float wallClock=0.f;
		const float dt=1.f/static_cast<float>(hz);
		for (unsigned n=0;n<hz*2 && queue.Head(0)==0;++n) {
			// Rock slightly back and forth, but never make net headway.
			queue.RecordWalkingIntent(0,*feet[0],{10,0,0});
			feet[0]->x=n%2 ? .015f : -.015f;
			queue.Advance(dt,left,inspect);
			queue.Fill(left,score);
			wallClock+=dt;
		}
		CHECK(wallClock>=Turns::StallSeconds-.001f && wallClock<Turns::StallSeconds+2.f*dt+.001f);
		CHECK(queue.Head(0)==1 && queue.StalledHandoffs()==1);
		feet[1].reset(); // The replacement is hit or leaves the route before climbing.
		CHECK(queue.Advance(dt,left,inspect));
		queue.Fill(left,score);
		CHECK(queue.Head(0)==Turns::None); // Old head cannot immediately retake the walking turn.
		feet[2]=FloorPoint{4,0,0}; // A reserve becomes grounded again.
		queue.Fill(left,score);
		CHECK(queue.Head(0)==2);
		// Follow a legitimate detour away from the final mouth: progress is
		// measured toward the commanded corner rather than the mouth.
		for (unsigned n=0;n<hz*3;++n) {
			queue.RecordWalkingIntent(0,*feet[2],{-10,0,0});
			feet[2]->x-=dt;
			CHECK(!queue.Advance(dt,left,inspect));
			queue.Fill(left,score);
			CHECK(queue.Head(0)==2);
		}
		CHECK(queue.StalledHandoffs()==1);
		queue.Finish(0); // Existing climb or a real channel change consumes the approach only.
		queue.Fill(left,score);
		CHECK(queue.Head(0)==0);
		queue={};
		CHECK(queue.Head(0)==Turns::None && !queue.StalledHandoffs());
		queue.Fill(left,score);
		CHECK(queue.Head(0)==0);
	}
}

static void WalkingTurnDoesNotModifyRealRiders() {
	using Turns=IsekaiCastleMap::LadderApproachTurns<3>;
	using FloorPoint=IsekaiCastleMap::Point;
	const auto spec=Design();
	TraversalLink link;
	Turns queue;
	const auto allowed=[&] {
		return std::array{link.ChannelReadyForApproach(spec.key,0,Direction::Ascend),
			link.ChannelReadyForApproach(spec.key,1,Direction::Ascend)};
	};
	const auto where=[](std::size_t)->std::optional<FloorPoint> { return FloorPoint{0,0,0}; };
	const auto cost=[](std::size_t i)->std::optional<std::array<float,2>> { return std::array{float(i),float(3-i)}; };
	queue.Fill(allowed(),cost);
	CHECK(queue.Head(0)==Turns::None && queue.Head(1)==Turns::None);
	CHECK(link.Publish(spec,Proof(spec)));
	queue.Fill(allowed(),cost);
	CHECK(queue.Head(0)==0 && queue.Head(1)==2 && !link.CountReserved());
	const auto rider=Admit(link,spec,{7,5},0,Direction::Ascend);
	CHECK(rider && link.CountReserved()==1);
	CHECK(queue.Advance(.1f,allowed(),where));
	queue.Fill(allowed(),cost);
	CHECK(queue.Head(0)==Turns::None && queue.Head(1)==2);
	CHECK(link.Occupant(0) && link.Occupant(0)->serial==rider->serial && !link.Occupant(1));
	CHECK(!queue.ReleaseUnreachable(0,0) && !queue.ReleaseUnreachable(1,0));
	CHECK(!queue.ReleaseUnreachable(2,2) && !queue.ReleaseUnreachable(1,Turns::None));
	CHECK(queue.ReleaseUnreachable(1,2) && !queue.ReleaseUnreachable(1,2));
	CHECK(queue.Head(1)==Turns::None && queue.UnreachableHandoffs()==1 && !queue.StalledHandoffs());
	const auto stillOnLadder=link.Occupant(0);
	CHECK(link.CountReserved()==1 && stillOnLadder && stillOnLadder->serial==rider->serial && link.Order(*rider));
	queue.Fill(allowed(),cost); // clear route again: no time-out penalty for the released head
	CHECK(queue.Head(0)==Turns::None && queue.Head(1)==2);
	CHECK(link.Invalidate(spec.key));
	CHECK(queue.Advance(.1f,allowed(),where));
	queue.Fill(allowed(),cost);
	CHECK(queue.Head(0)==Turns::None && queue.Head(1)==Turns::None);
	CHECK(link.Occupant(0) && link.Occupant(0)->serial==rider->serial && !link.Order(*rider));
	CHECK(link.ConsumeDrop(*rider));
	queue={};
	CHECK(!queue.UnreachableHandoffs() && !queue.StalledHandoffs());
}

static void DirectionalMouthCueNeverGrantsTraversal() {
	using namespace IsekaiCastleBattle;
	using Cue=LadderMouthCue;
	const auto west=Design();
	auto east=west;
	for (auto& path:east.channels) {
		path.lowerLanding.x+=20.f;
		path.upperLanding.x+=20.f;
	}
	const std::array<const LinkSpec*,2> live{&west,&east};
	for (std::size_t lane=0;lane<live.size();++lane) for (std::size_t channel=0;channel<2;++channel) {
		const auto& path=live[lane]->channels[channel];
		const auto up=NearestLadderMouth(path.lowerLanding,live);
		const auto down=NearestLadderMouth(path.upperLanding,live);
		CHECK(up && up->lane==lane && up->channel==channel && up->aligned && up->direction==Direction::Ascend);
		CHECK(down && down->lane==lane && down->channel==channel && down->aligned && down->direction==Direction::Descend);
	}
	const auto discover=NearestLadderMouth({0,5,2.10f},live);
	CHECK(discover && discover->direction==Direction::Descend && !discover->aligned);
	CHECK(!NearestLadderMouth({0,-.87f,0},live));
	CHECK(!NearestLadderMouth(west.channels[0].lowerLanding,{nullptr,&east}));
	CHECK(!NearestLadderMouth({0,std::numeric_limits<float>::infinity(),0},live));
	CHECK(LadderMouthSupport(west,Direction::Ascend)==west.lowerOwner);
	CHECK(LadderMouthSupport(west,Direction::Descend)==west.upperOwner);

	LadderMouthFacts facts{};
	CHECK(ClassifyLadderMouth(facts)==Cue::Hidden);
	facts.found=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Unavailable);
	facts.valid=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::GroundFirst);
	facts.grounded=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::FinishAction);
	facts.control=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Align);
	facts.aligned=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Unavailable);
	facts.occupied=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Busy);
	facts.opposing=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::OppositeFlow);
	facts.opposing=false;
	facts.canApproach=true; // same-direction occupant in the other channel
	CHECK(ClassifyLadderMouth(facts)==Cue::WrongFooting);
	facts.correctSupport=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Obstructed);
	facts.clear=true;
	CHECK(ClassifyLadderMouth(facts)==Cue::Unavailable);

	TraversalLink link;
	const Actor human{7,1};
	CHECK(link.Publish(west,Proof(west)));
	const auto receipt=At(west,human,west.channels[0].upperLanding,201,west.upperOwner);
	facts.reservable=link.CanReserve(west.key,human,Direction::Descend,receipt);
	CHECK(ClassifyLadderMouth(facts)==Cue::Ready && link.CountReserved()==0);
	const auto climber=Admit(link,west,{8,1},1,Direction::Ascend);
	CHECK(climber && !link.TryReserve(west.key,human,Direction::Descend,receipt));
	CHECK(link.Invalidate(west.key) && !link.TryReserve(west.key,human,Direction::Descend,receipt));
}

static void WaitingFollowerDoesNotReserveTheLadder() {
	using Turns=IsekaiCastleMap::LadderApproachTurns<2>;
	using MapPoint=IsekaiCastleMap::Point;
	const auto spec=Design();
	TraversalLink link;
	Turns queue;
	const auto status=[&](std::size_t channel) { return link.ReadApproachAccess(spec.key,channel,Direction::Ascend); };
	const auto walking=[&] { return std::array{status(0)!=ApproachAccess::Unavailable,false}; };
	const auto cost=[](std::size_t i) -> std::optional<std::array<float,2>> { return std::array{float(i),0.f}; };
	const auto lower=spec.channels[0].lowerLanding;
	const auto mark=IsekaiCastleMap::LadderStandbyPoint({lower.x,lower.y,lower.z});
	const auto posted=[&](std::size_t) -> std::optional<MapPoint> { return mark; };
	CHECK(status(0)==ApproachAccess::Unavailable && link.Publish(spec,Proof(spec)));
	const auto first=Admit(link,spec,{51,1},0,Direction::Ascend);
	const Actor follower{52,1};
	CHECK(first && status(0)==ApproachAccess::Standby && status(1)==ApproachAccess::Entry);
	CHECK(!link.ChannelReadyForApproach(spec.key,0,Direction::Ascend));
	CHECK(!Admit(link,spec,follower,0,Direction::Ascend));
	CHECK(!link.TryReserve(spec.key,follower,Direction::Ascend,At(spec,follower,{mark.x,mark.y,mark.z},201,spec.lowerOwner)));
	queue.Fill(walking(),cost);
	CHECK(queue.Head(0)==0 && !queue.RecordStandby(0,1));
	for (unsigned n=0;n<120;++n) {
		CHECK(queue.RecordStandby(0,0) && !queue.Advance(.02f,walking(),posted));
		CHECK(queue.Head(0)==0 && !queue.StalledHandoffs() && link.CountReserved()==1);
	}
	// Run an authored numeric climb; only its real rule outcome frees the seat.
	auto feet=lower;
	std::uint64_t step=200;
	for (;link.CountReserved() && step<320;) {
		const auto order=link.Order(*first);
		CHECK(order && status(0)==ApproachAccess::Standby);
		const auto d=detail::Delta(order->targetFeet,feet);
		const float distance=std::sqrt(detail::Dot(d,d));
		const float scale=distance>.12f ? .12f/distance : 1.f;
		feet={feet.x+d.x*scale,feet.y+d.y*scale,feet.z+d.z*scale};
		const bool landed=order->phase==Phase::Dismount && detail::Near(feet,spec.channels[0].upperLanding,.05f);
		const auto outcome=link.Advance(*first,At(spec,first->actor,feet,++step,landed ? spec.upperOwner : 0));
		CHECK(outcome==Status::Moving || outcome==Status::Held || outcome==Status::Finished);
	}
	CHECK(!link.CountReserved() && link.Evidence().ascended==1 && status(0)==ApproachAccess::Entry);
	CHECK(queue.Head(0)==0 && link.ChannelReadyForApproach(spec.key,0,Direction::Ascend));
	CHECK(!link.TryReserve(spec.key,follower,Direction::Ascend,At(spec,follower,{mark.x,mark.y,mark.z},step+1,spec.lowerOwner)));
	const auto next=Admit(link,spec,follower,0,Direction::Ascend,step+1);
	CHECK(next && next->serial!=first->serial && next->actor==follower);
	CHECK(link.Cancel(*next) && status(0)==ApproachAccess::Unavailable && status(1)==ApproachAccess::Unavailable);
	CHECK(queue.Advance(.02f,walking(),posted) && queue.Head(0)==Turns::None);
	CHECK(link.ConsumeDrop(*next));
	const auto down=Admit(link,spec,{53,1},1,Direction::Descend,step+2);
	CHECK(down && status(0)==ApproachAccess::Unavailable && status(1)==ApproachAccess::Unavailable);
	queue.Fill(walking(),cost);
	CHECK(queue.Head(0)==Turns::None);
	CHECK(link.Invalidate(spec.key) && status(1)==ApproachAccess::Unavailable);

	// A historical arrival is not an indefinite exemption from stall or death.
	const std::array one{true,false};
	queue.Fill(one,cost);
	CHECK(queue.RecordStandby(0,0));
	CHECK(!queue.Advance(.02f,one,posted));
	for (unsigned i=0;i<80 && queue.Head(0)!=Turns::None;++i) queue.Advance(.02f,one,posted);
	CHECK(queue.Head(0)==Turns::None && queue.StalledHandoffs()==1);
	queue.Fill(one,cost);
	CHECK(queue.Head(0)==1 && queue.RecordStandby(0,1));
	CHECK(queue.Advance(.02f,one,[](std::size_t)->std::optional<MapPoint> { return {}; }));
	CHECK(queue.Head(0)==Turns::None && queue.StalledHandoffs()==1);
}

int main() {
	BindingAndCapacity();
	AcceptSlightlyBehindEntry();
	FinalAlignmentFitsOriginalEntryGate();
	DiscoverableIsNotMountable();
	PromptUsesReservationConditionsWithoutTakingChannel();
	DirectionalMouthCueNeverGrantsTraversal();
	ObserveSuccess(Direction::Ascend);
	ObserveSuccess(Direction::Descend);
	CloudbreakShallowTransfer();
	SupportedLandingWhileBlocked();
	InvalidationAndBadTravel();
	DestroyedLadderReleasesBothRidersWithoutASuccess();
	CollapsedWingDoesNotHideTheUsableWingOrClaimANewRoundLoss();
	ApproachTurnsYieldToReadySoldiers();
	WalkingTurnDoesNotModifyRealRiders();
	WaitingFollowerDoesNotReserveTheLadder();
	std::cout << "Castle ladder policy: " << checks << " rule assertions passed; no runtime or physics invoked.\n";
}
