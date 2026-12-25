#pragma once

#include "IsekaiCastleSceneGeometry.h"
#include "IsekaiCastleFrontPresence.h"
#include "IsekaiCastleFrontContact.h"
#include "IsekaiCastleWallArcherSidearm.h"
#include "IsekaiMistbankStreetOrders.h"
#include "IsekaiMistbankWallPursuit.h"

#include <memory>

namespace IsekaiCastleBattle {
// Per-visit policy only. The host owns actor availability and accepts a
// walking intent through the standard motor; this class never moves bodies.
struct MistbankOrders {
	using Contacts=IsekaiMistbankDistrict::ContactSlots<kRosterSize>;
	using Router=IsekaiMistbankDistrict::Router;
	using StreetRouter=IsekaiMistbankDistrict::StreetRouter;
	using Point=IsekaiCastleMap::Point;
	static constexpr auto kSupportRooms=IsekaiMistbankDistrict::kRooms;
	struct StreetSupport {
		std::size_t actor=kRosterSize,primary=kRosterSize,target=kRosterSize;
		std::size_t watchedDoor=0;
		Point post{};
		StreetRouter::RoutePlan path{};
	};
	static Point LocalFeet(const DirectX::XMFLOAT3& p) {
		return {p.x-IsekaiCastleMap::kWorldOriginX,p.y,p.z-IsekaiCastleMap::kWorldOriginZ};
	}
	MistbankOrders() {
		const auto map=IsekaiCastleMap::Geometry::Describe(IsekaiSiegeTestMaps::Map::City);
		walls=IsekaiMistbankDistrict::CollectWalls(map.primitives,[](const auto& p) {
			return p.colliderRole==PhysicsColliderRole::Wall;
		});
		if (walls) router=std::make_unique<Router>(*walls);
	}

	struct NoHitSuspension { bool operator()(std::size_t,bool) const { return false; } };
	template<class Members,class Available,class CanBeTarget,class HitSuspended=NoHitSuspension>
	void Prepare(const Members& members,const Roster& roster,Available available,CanBeTarget canBeTarget,float dt,
		HitSuspended hitSuspended={}) {
		using namespace IsekaiMistbankDistrict;
		std::array<std::optional<std::size_t>,kRosterSize> venues{};
		std::array<std::optional<std::size_t>,kRosterSize> supportedVenues{};
		std::array<std::optional<Post>,kRosterSize> posts{};
		std::array<bool,IsekaiMistbankDistrict::kRooms> homeThreatened{};
		for (std::size_t i=0;i<members.size();++i) {
			const auto& m=members[i];
			if (last[i] && m.ai && m.ai->localStationActive) {
				const auto p=*last[i];
				const auto goal=m.ai->localStation;
				if (goal.x==p.x && goal.y==p.y && goal.z==p.z) m.ai->localStationActive=false;
			}
			last[i].reset();
			const bool groundedCourt=m.grounded && m.standing.place==FrontPlace::Court;
			duty[i]=router && groundedCourt ? available(i) : ContactDuty::Unavailable;
			eligible[i]=duty[i]!=ContactDuty::Unavailable;
			if (i>=kAttackerCount && (eligible[i] || !m.grounded)) posts[i]=ReservePost(roster[i]);
			const auto feet=LocalFeet(m.feet);
			// Location UI can use the instantaneous geometry; tactical roles
			// retain an already occupied room until its portal is cleared.
			const auto venue=egress[i].Observe(feet,groundedCourt ? Venue(feet) : std::nullopt);
			supportedVenues[i]=venue;
			// A change of street sector alone is not a change of cover.
			sightRoom[i]=venue && !IsStreetVenue(*venue) ? venue : std::nullopt;
			ingress[i].Observe(feet,venue);
			if (groundedCourt && canBeTarget(i)) {
				venues[i]=venue;
				if (i<kAttackerCount && venue && *venue<homeThreatened.size()) homeThreatened[*venue]=true;
			}
		}
		if (!router) return;
		for (std::size_t room=0;room<homeThreatened.size();++room) {
			if (homeThreatened[room]) continue;
			// Only an existing room contact survives a short hit launch.
			// Do not create new room work based on an airborne position.
			const auto target=contact.slots[kVenueCount+room].target;
			if (target>=kAttackerCount || target>=members.size() || members[target].grounded ||
				!canBeTarget(target) || !hitSuspended(target,false)) continue;
			const auto feet=LocalFeet(members[target].feet);
			homeThreatened[room]=Venue(FloorPoint(feet.x,feet.z))==room;
		}
		const auto allowsVenue=[&](std::size_t actor,std::size_t venue) {
			const auto& post=posts[actor];
			return MayRespondTo(post,venue,post && homeThreatened[post->index]);
		};
		const auto meleeReach=[&](std::size_t i) {
			if (duty[i]==ContactDuty::BowReserve) return IsekaiCastleMap::kWallArcherSwordRange;
			const auto* ai=members[i].ai;
			const float range=ai ? ai->attackRange : 0.f;
			return (std::min)(range,1.85f); // same cap as the ordinary close-contact offer
		};
		for (std::size_t index=0;index<Contacts::Size;++index) {
			auto& slot=contact.slots[index];
			const auto venue=index%kVenueCount;
			if (slot.actor>=members.size()) {
				if (slot.retryTight && (slot.target>=members.size() || venues[slot.target]!=venue)) slot={};
				continue;
			}
			const bool actorHeld=!members[slot.actor].grounded && hitSuspended(slot.actor,true);
			const bool targetHeld=slot.target<members.size() && !members[slot.target].grounded &&
				canBeTarget(slot.target) && hitSuspended(slot.target,false);
			if (!allowsVenue(slot.actor,venue) || (!actorHeld && !eligible[slot.actor]) ||
				(slot.target>=members.size() || (!targetHeld && venues[slot.target]!=venue))) {
				slot={};
				continue;
			}
			if (actorHeld || targetHeld) {
				if (!slot.suspendedByHit) slot.path={}; // a launch may move either end off the cached corridor
				slot.suspendedByHit=true;
				continue;
			}
			const bool wasSuspended=slot.suspendedByHit;
			slot.suspendedByHit=false;
			if (!slot.endpointLive) continue;
			const auto target=LocalFeet(members[slot.target].feet);
			const auto alsoMoved=target.x!=slot.observedTarget.x || target.y!=slot.observedTarget.y || target.z!=slot.observedTarget.z;
			if (!WithinContactReach(slot.goal,target,meleeReach(slot.actor)) ||
				((wasSuspended || alsoMoved) && !ClearContactLine(slot.goal,target,*walls))) {
				slot.endpointLive=false;
				slot.path={};
			} else slot.observedTarget=target;
		}
		// Support has the same two bands as Contacts but reserves no slots
		// for streets or single-door gate rooms.
		const auto venueBase=[](std::size_t detail) { return detail<kSupportRooms ? 0u : kVenueCount; };
		const auto onSide=[&](std::size_t actor,std::size_t base) {
			return actor<members.size() && ((actor<kAttackerCount)==(base==0u));
		};
		const auto roomEngagement=[&](std::size_t base,std::size_t room) {
			const auto& main=contact.slots[base+room];
			return onSide(main.actor,base) && main.target<members.size() && !onSide(main.target,base) &&
				!main.suspendedByHit && duty[main.actor]==ContactDuty::Infantry &&
				venues[main.target]==room && supportedVenues[main.actor]==room &&
				ingress[main.actor].DoorFor(room).has_value();
		};
		const auto canSupportRoom=[&](std::size_t actor,std::size_t base,std::size_t room) {
			if (!onSide(actor,base) || duty[actor]!=ContactDuty::Infantry || !allowsVenue(actor,room) ||
				contact.AssignedElsewhere(actor,Contacts::Size)) return false;
			const auto here=supportedVenues[actor];
			return here && IsStreetVenue(*here);
		};
		// A real exit can carry the existing flank assignment into the street.
		// Do this after pruning obsolete contact slots but before the room hold
		// expires. No street-contact endpoint/route is inherited from the hold.
		for (std::size_t detail=0;detail<streetSupport.size();++detail) {
			const auto base=venueBase(detail),room=detail%kSupportRooms;
			auto& help=streetSupport[detail];
			if (help.target>=members.size() || onSide(help.target,base) || !canSupportRoom(help.actor,base,room)) continue;
			const auto& exit=egress[help.target].Now();
			if (!exit || exit->room!=room || exit->door!=help.watchedDoor || !IsStreetVenue(exit->street) ||
				venues[help.target]!=exit->street || !allowsVenue(help.actor,exit->street)) continue;
			auto& streetContact=contact.slots[base+exit->street];
			if (streetContact.actor<members.size()) continue; // never steal an active street pursuit
			streetContact={};
			streetContact.actor=help.actor;
			streetContact.target=help.target;
			help={};
		}
		const auto pruneSupport=[&] {
			for (std::size_t detail=0;detail<streetSupport.size();++detail) {
				const auto base=venueBase(detail),room=detail%kSupportRooms;
				auto& help=streetSupport[detail];
				const auto& main=contact.slots[base+room];
				if (help.actor<members.size() && (!roomEngagement(base,room) || !canSupportRoom(help.actor,base,room) ||
					help.primary!=main.actor || help.target!=main.target)) help={};
			}
		};
		pruneSupport();
		review-=dt;
		if (review>0.f) return;
		review=.18f;
		const auto reviewOne=[&](std::size_t index,bool repair) {
			const bool pursueDefenders=index<kVenueCount;
			const auto venue=index%kVenueCount;
			auto& slot=contact.slots[index];
			if (slot.suspendedByHit || slot.endpointLive || (slot.actor<members.size())!=repair) return false;
			const auto firstTarget=pursueDefenders ? kAttackerCount : 0;
			const auto lastTarget=pursueDefenders ? members.size() : kAttackerCount;
			// Stable existing contact; otherwise deterministically rotate
			// alternatives after an unreachable target, not every frame.
			auto target=slot.target;
			if (target>=members.size()) {
				for (std::size_t j=firstTarget;j<lastTarget;++j) {
					const auto candidate=firstTarget+(j-firstTarget+retry[index])%(lastTarget-firstTarget);
					if (venues[candidate]==venue) { target=candidate; break; }
				}
			}
			if (target>=members.size()) return false;
			const auto at=LocalFeet(members[target].feet);
			const auto firstActor=pursueDefenders ? 0 : kAttackerCount;
			const auto lastActor=pursueDefenders ? kAttackerCount : members.size();
			const auto canAssign=[&](std::size_t i) {
				return eligible[i] && allowsVenue(i,venue) && !contact.AssignedElsewhere(i,index);
			};
			bool free=false;
			for (std::size_t i=firstActor;i<lastActor && !free;++i) free=canAssign(i);
			if (!free) return false; // no candidate means no graph work, or loss of this review turn
			const auto offered=PlanContactGoals(at,*walls,slot.retryTight);
			const auto& goals=offered.positions;
			auto bestActor=members.size();
			Router::ApproachChoice best{};
			const auto usable=[&](const Router::ApproachChoice& approach,std::size_t actor) {
				return std::isfinite(approach.costSq) && approach.index<goals.size() && goals[approach.index] &&
					WithinContactReach(*goals[approach.index],at,meleeReach(actor));
			};
			// One reverse distance field for the entire local detail, not
			// one search per soldier or eight searches per facing choice.
			router->WithApproachOptions(goals,[&](const auto& cost) {
				if (slot.actor<members.size()) {
					const auto retained=cost(LocalFeet(members[slot.actor].feet));
					if (usable(retained,slot.actor)) {
						best=retained;
						bestActor=slot.actor;
						if (duty[slot.actor]==ContactDuty::Infantry) return;
					}
				}
				for (std::size_t i=firstActor;i<lastActor;++i) {
					if (!canAssign(i)) continue;
					const auto approach=cost(LocalFeet(members[i].feet));
					const auto incumbent=bestActor<members.size() ? duty[bestActor] : ContactDuty::Unavailable;
					if (!PreferContactRoute(duty[i],approach.costSq,incumbent,best.costSq) || !usable(approach,i)) continue;
					best=approach;
					bestActor=i;
				}
			});
			if (bestActor>=members.size()) {
				if (!offered.tight) {
					// Keep only this first failed query for the next budgeted
					// pass. Do not publish walking toward an unreachable goal.
					slot.target=target;
					slot.retryTight=true;
				} else {
					retry[index]=(target-firstTarget+1)%(lastTarget-firstTarget);
					slot={};
				}
			} else {
				if (slot.actor!=bestActor || slot.target!=target) slot={};
				slot.actor=bestActor;
				slot.target=target;
				slot.goal=*goals[best.index];
				slot.observedTarget=at;
				slot.endpointLive=true;
				slot.retryTight=false;
			}
			return true;
		};
		const auto reviewBand=[&](bool repair) {
			for (std::size_t attempt=0;attempt<Contacts::Size;++attempt)
				if (reviewOne(repair ? contact.NextRepair() : contact.NextReview(),repair)) return true;
			return false;
		};
		const auto reviewSupport=[&] {
			// An active contact and witnessed ingress remain prerequisites.
			// One multi-goal field serves all unassigned street infantry.
			for (std::size_t visit=0;visit<streetSupport.size();++visit) {
				const auto detail=nextSupport;
				nextSupport=(nextSupport+1)%streetSupport.size();
				const auto base=venueBase(detail),room=detail%kSupportRooms;
				const auto& main=contact.slots[base+room];
				if (streetSupport[detail].actor<members.size() || !main.endpointLive || !roomEngagement(base,room)) continue;
				const auto isSpare=[&](std::size_t i) {
					return canSupportRoom(i,base,room) && std::none_of(streetSupport.begin(),streetSupport.end(),
						[&](const auto& support) { return support.actor==i; });
				};
				auto firstSpare=base==0u ? 0u : kAttackerCount;
				const auto lastSpare=base==0u ? (std::min)(kAttackerCount,members.size()) : members.size();
				while (firstSpare<lastSpare && !isSpare(firstSpare)) ++firstSpare;
				if (firstSpare>=lastSpare) continue; // no help in this ward does not starve the other side
				const auto entrance=*ingress[main.actor].DoorFor(room);
				const auto goals=OtherDoorPosts(room,entrance);
				if (!goals[0] && !goals[1]) continue;
				if (!street) street=std::make_unique<StreetRouter>(StreetOnlyObstacles(*walls));
				auto chosen=members.size();
				StreetRouter::ApproachChoice best{};
				street->WithApproachOptions(goals,[&](const auto& cost) {
					for (std::size_t i=firstSpare;i<lastSpare;++i) if (isSpare(i)) {
						const auto option=cost(LocalFeet(members[i].feet));
						if (option.costSq<best.costSq) { chosen=i; best=option; }
					}
				});
				if (chosen<members.size() && best.index<goals.size() && goals[best.index])
					streetSupport[detail]={chosen,main.actor,main.target,1u-entrance,*goals[best.index],{}};
				return true; // This review used its one search, even if no route exists.
			}
			return false;
		};
		// Start with primary work. After it uses a review, give valid side
		// support one opportunity before the next primary search. Continuous
		// replans elsewhere can no longer starve an already engaged room.
		const bool offeredSupportFirst=supportReviewOwed;
		supportReviewOwed=false;
		if (offeredSupportFirst && reviewSupport()) return;
		// Advance this rotation only on the primary branch. Otherwise a
		// repeating primary/support pair would always prefer the same band.
		const bool first=repairFirst;
		repairFirst=!repairFirst;
		if (reviewBand(first) || reviewBand(!first)) {
			supportReviewOwed=true;
			pruneSupport(); // primary can reclaim a side detail in this review
			return;
		}
		if (!offeredSupportFirst) reviewSupport();
	}

	std::optional<Point> Issued(std::size_t actor,Point feet,const Slot& slot,float bodyRadius=0.f) {
		if (!router || actor>=eligible.size() || !eligible[actor]) return {};
		const auto nextOnFloor=[&](Point destination,Router::RoutePlan& path) -> std::optional<Point> {
			using namespace IsekaiMistbankDistrict;
			if (const auto next=router->Next(feet,destination,&path)) return FloorWaypoint(feet,*next);
			// Keep the existing assignment after incidental crowd contact with
			// one planning skin. No route from true penetration or another floor.
			if (!OnFloor(feet)) return {};
			if (const auto back=router->RetreatFromPlanningMargin(feet,bodyRadius)) {
				path={}; // rejoin from actual feet, never advance the old corridor
				return FloorWaypoint(feet,*back);
			}
			return {};
		};
		for (auto& c:contact.slots) if (c.actor==actor) {
			if (c.suspendedByHit || !c.endpointLive) return {}; // no air target or expired endpoint
			if (const auto next=nextOnFloor(c.goal,c.path)) return next;
			c.endpointLive=false;
			c.path={}; // recover through the same budget if displaced off a corridor
			return {};
		}
		for (auto& support:streetSupport) if (street && support.actor==actor) {
			if (const auto next=street->Next(feet,support.post,&support.path))
				return IsekaiMistbankDistrict::FloorWaypoint(feet,*next);
			if (const auto retreat=street->RetreatFromPlanningMargin(feet,bodyRadius)) {
				support.path={};
				return IsekaiMistbankDistrict::FloorWaypoint(feet,*retreat);
			}
			support={};
			return {};
		}
		if (const auto post=IsekaiMistbankDistrict::ReservePost(slot))
			return nextOnFloor(post->feet,postPaths[post->index]);
		return {};
	}

	std::optional<std::size_t> BowContact(std::size_t actor) const {
		if (actor>=duty.size() || duty[actor]!=IsekaiMistbankDistrict::ContactDuty::BowReserve) return {};
		for (const auto& slot:contact.slots)
			if (slot.actor==actor && slot.endpointLive && !slot.suspendedByHit) return slot.target;
		return {};
	}

	// Ordinary city shooting is not a reserve's melee pursuit. Reuse the
	// existing short-list budget and do not seed any route or contact slot.
	template<class Score,class Clear>
	std::size_t WardBowTarget(std::size_t actor,bool ready,unsigned survivingDefenders,std::uint64_t step,
		bool refresh,Score score,Clear clear,std::size_t* released=nullptr) {
		if (released) *released=FrontContact::None;
		if (actor>=wardBows.size()) return FrontContact::None;
		auto& bow=wardBows[actor];
		if (!ready || survivingDefenders<2u || !step) {
			bow={};
			return FrontContact::None;
		}
		if (bow.step==step) return FrontContact::None;
		const bool continuous=bow.step && step-bow.step==1u;
		if (!continuous) bow={};
		bow.step=step;
		const auto old=bow.peer;
		const bool newSightContext=continuous && (bow.fromRoom!=sightRoom[actor] ||
			(old<kRosterSize && bow.toRoom!=sightRoom[old]));
		const bool reacquired=continuous && old==FrontContact::None && bow.contact.Current(score)!=FrontContact::None;
		// An indoor/outdoor boundary can change the shot despite identical
		// range and support. Reuse the bounded shortlist and its native query.
		if (!continuous || refresh || newSightContext || reacquired)
			bow.contact.Refresh(kAttackerCount,kRosterSize,score,clear);
		bow.peer=bow.contact.Current(score);
		if (newSightContext && old<kRosterSize && bow.peer!=old) {
			if (released) *released=old;
			bow.waitForSight=bow.peer==FrontContact::None;
			if (const auto room=sightRoom[old]; bow.waitForSight && !bow.fromRoom && !sightRoom[actor] &&
				room && ingress[old].DoorFor(*room) && *room<kSupportRooms) {
				bow.roomContact=old;
				bow.occludedRoom=room;
				bow.turnedAwayAt=step;
			}
		}
		if (bow.peer!=FrontContact::None) {
			bow.waitForSight=false;
			bow.occludedRoom.reset();
			if (bowMove.actor==actor) bowMove={};
		}
		bow.fromRoom=sightRoom[actor];
		bow.toRoom=bow.peer<kRosterSize ? sightRoom[bow.peer] : std::nullopt;
		return bow.peer;
	}
	bool WardBowWaitingForSight(std::size_t actor,std::uint64_t step) const {
		return actor<wardBows.size() && step && wardBows[actor].step==step && wardBows[actor].waitForSight;
	}

	// One archer at a time can take a street re-angle, only off a witnessed
	// loss of sight. Its order does not own any infantry/doorway/engine slot.
	template<class ValidTarget,class CheckPosition>
	std::optional<Point> ReangleWardBow(std::size_t actor,std::uint64_t step,Point feet,float reach,
		float walkSpeed,float dt,bool free,
		ValidTarget validTarget,CheckPosition checkPosition) {
		using namespace IsekaiMistbankDistrict;
		if (bowMove.actor<kRosterSize && step>bowMove.step && step-bowMove.step>1u) bowMove={};
		const auto stop=[&]() -> std::optional<Point> {
			if (bowMove.actor==actor) bowMove={};
			return {};
		};
		if (!free || !walls || !WardBowWaitingForSight(actor,step) || !std::isfinite(reach) || reach<=0.f ||
			!std::isfinite(walkSpeed) || walkSpeed<=0.f || !std::isfinite(dt) || dt<=0.f) return stop();
		const auto where=Venue(feet);
		const auto& bow=wardBows[actor];
		const auto stopDistance=IsekaiLocalStationArrival::StopMeters(IsekaiLocalStationArrival::Mode::FinalAlignment);
		if (!where || !IsStreetVenue(*where) || !bow.occludedRoom || *bow.occludedRoom>=kSupportRooms || bow.roomContact>=kRosterSize ||
			sightRoom[bow.roomContact]!=bow.occludedRoom || !validTarget(bow.roomContact)) return stop();
		if (bowMove.actor!=actor) {
			if (bowMove.actor<kRosterSize || bow.turnedAwayAt!=step || bowPlanStep==step) return {};
			const auto& shell=IsekaiMistbankWard::kBuildings[*bow.occludedRoom].shell;
			// This is a local change of angle, not an order to chase through town.
			const float range=(std::min)(reach,(std::max)(shell.right-shell.left,shell.north-shell.south));
			auto goals=DoorFiringAngles(*bow.occludedRoom);
			for (auto& goal:goals) if (goal) {
				const float sq=(goal->x-feet.x)*(goal->x-feet.x)+(goal->z-feet.z)*(goal->z-feet.z);
				if (!(sq>stopDistance*stopDistance && sq<=range*range)) goal.reset();
			}
			if (std::none_of(goals.begin(),goals.end(),[](const auto& p){return p.has_value();})) return {};
			bowPlanStep=step;
			for (auto& goal:goals) if (goal && !checkPosition(*goal,bow.roomContact)) goal.reset();
			if (std::none_of(goals.begin(),goals.end(),[](const auto& p){return p.has_value();})) return {};
			if (!street) street=std::make_unique<StreetRouter>(StreetOnlyObstacles(*walls));
			StreetRouter::ApproachChoice best{};
			street->WithApproachOptions(goals,[&](const auto& cost) { best=cost(feet); });
			if (!(best.costSq<=range*range) || best.index>=goals.size() || !goals[best.index]) return {};
			bowMove={actor,bow.roomContact,step,*goals[best.index],{},2.f*std::sqrt(best.costSq)/walkSpeed};
		}
		if (bowMove.target!=bow.roomContact || bowMove.step>step) return stop();
		if (bowMove.step<step) bowMove.lease-=dt;
		bowMove.step=step;
		if (!(bowMove.lease>0.f) ||
			std::hypot(feet.x-bowMove.goal.x,feet.z-bowMove.goal.z)<=stopDistance) return stop();
		if (const auto next=street->Next(feet,bowMove.goal,&bowMove.path)) {
			if (const auto leg=FloorWaypoint(feet,*next)) {
				if (const auto lane=Venue(*leg); lane && IsStreetVenue(*lane)) return leg;
			}
		}
		return stop();
	}
	static void ReleaseWardBowFocus(EcsSimpleEnemyAiComponent& ai,
		const EcsCombatActionStateComponent* action,EcsEntity old) {
		// Keep the original committed action target and any explicit orders.
		if (!old.IsValid() || !action || action->current!=EcsCombatActionId::None ||
			action->queued!=EcsCombatActionId::None || ai.explicitWorldTarget.IsValid() ||
			ai.cachedTarget.id!=old.id || ai.cachedTarget.generation!=old.generation) return;
		ai.cachedTarget={};
		ai.targetRefreshTimer=0.f;
	}

	// Firing from current footing is separate from walking to a sword
	// contact. The host supplies live range/loadout and a native obstruction
	// probe. Select only one reserve, and never take an infantry route slot.
	struct DirectBowShot { std::size_t actor,target; };
	template<class Score,class ReadClearLine>
	std::optional<DirectBowShot> SelectDirectBow(unsigned survivingDefenders,
		std::optional<std::size_t> groundedCourtDefender,Score score,ReadClearLine clear) const {
		using IsekaiMistbankDistrict::ContactDuty;
		if (survivingDefenders!=1 || !groundedCourtDefender ||
			*groundedCourtDefender<kAttackerCount || *groundedCourtDefender>=kRosterSize) return {};
		struct Candidate { std::size_t actor; float distanceSq; };
		std::array<Candidate,kAttackerCount> candidates{};
		std::size_t count=0;
		for (std::size_t i=0;i<kAttackerCount;++i) if (duty[i]==ContactDuty::BowReserve && eligible[i]) {
			const float value=score(i,*groundedCourtDefender);
			if (std::isfinite(value) && value>=0.f) candidates[count++]={i,value};
		}
		std::sort(candidates.begin(),candidates.begin()+count,[](const Candidate& a,const Candidate& b) {
			return a.distanceSq==b.distanceSq ? a.actor<b.actor : a.distanceSq<b.distanceSq;
		});
		for (std::size_t i=0;i<count;++i)
			if (clear(candidates[i].actor,*groundedCourtDefender))
				return DirectBowShot{candidates[i].actor,*groundedCourtDefender};
		return {};
	}

	std::optional<Router::Obstacles> walls;
	std::unique_ptr<Router> router;
	std::unique_ptr<StreetRouter> street;
	Contacts contact;
	std::array<StreetSupport,2*kSupportRooms> streetSupport{};
	IsekaiMistbankWallPursuit::Orders wallPursuits{};
	std::array<IsekaiMistbankDistrict::RoomIngressHistory,kRosterSize> ingress{};
	std::array<IsekaiMistbankDistrict::RoomEgressHistory,kRosterSize> egress{};
	std::size_t nextSupport=0;
	std::array<std::optional<Point>,kRosterSize> last{};
	std::array<Router::RoutePlan,IsekaiMistbankDistrict::kRooms> postPaths{};
	std::array<bool,kRosterSize> eligible{};
	std::array<IsekaiMistbankDistrict::ContactDuty,kRosterSize> duty{};
	std::array<std::size_t,Contacts::Size> retry{};
	std::array<std::optional<std::size_t>,kRosterSize> sightRoom{};
	struct WardBow {
		std::uint64_t step=0;
		FrontContact contact;
		std::size_t peer=FrontContact::None;
		std::optional<std::size_t> fromRoom,toRoom;
		bool waitForSight=false;
		std::size_t roomContact=FrontContact::None;
		std::uint64_t turnedAwayAt=0;
		std::optional<std::size_t> occludedRoom;
	};
	std::array<WardBow,kAttackerCount> wardBows{};
	struct WardBowMove {
		std::size_t actor=kRosterSize,target=kRosterSize;
		std::uint64_t step=0;
		Point goal{};
		StreetRouter::RoutePlan path{};
		float lease=0.f;
	} bowMove;
	std::uint64_t bowPlanStep=0;
	float review=0.f;
	bool repairFirst=true;
	bool supportReviewOwed=false;
};
}
