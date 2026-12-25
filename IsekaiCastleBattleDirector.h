#pragma once

#include "IsekaiCastleAssaultFlow.h"
#include "IsekaiCastleFrontPresence.h"

#include <cstdint>
#include <limits>

namespace IsekaiCastleBattle {

enum class BattleFocus { Approach, OpenedFront, WallContact, CourtyardContact, Closing };

enum class LadderAssaultState : unsigned char { Unavailable, Working, Open };

inline constexpr LadderAssaultState ReadLadderAssaultState(const AssaultRoutes& routes,std::size_t lane,
	bool activeWork) {
	if (lane>=2 || !(routes.verified.gateOpen || routes.verified.rubbleOpen) || !routes.planned.ladderGear[lane])
		return LadderAssaultState::Unavailable;
	if (routes.verified.ladderGear[lane]) return LadderAssaultState::Open;
	return activeWork && !routes.stalledLadders[lane] ? LadderAssaultState::Working : LadderAssaultState::Unavailable;
}

struct LadderAssaultCandidate {
	IsekaiCastleMap::Point feet{};
	bool availableOutside=false; // Alive, grounded, and hasn't entered a ground choke.
};

// Three combat-interrupted ascents within one short tactical window, with
// no verified arrival in between. In-flight movement keeps its native owner.
class LadderAscentPressure {
public:
	static constexpr float WoundWindow=9.f;
	bool Observe(bool open,std::uint64_t arrivals,std::uint64_t combatDrops,float dt) {
		if (!open || arrivals!=arrivals_ || combatDrops<drops_) remaining_={};
		else {
			if (std::isfinite(dt) && dt>0.f)
				for (auto& t:remaining_) t=(std::max)(0.f,t-dt);
			const auto count=(std::min)(combatDrops-drops_,static_cast<std::uint64_t>(remaining_.size()));
			for (std::uint64_t i=0;i<count;++i) {
				remaining_[2]=remaining_[1];
				remaining_[1]=remaining_[0];
				remaining_[0]=WoundWindow;
			}
		}
		arrivals_=arrivals;
		drops_=combatDrops;
		return remaining_.back()>0.f;
	}
private:
	std::array<float,3> remaining_{};
	std::uint64_t arrivals_=0, drops_=0;
};

struct ClosingWallAssignment {
	std::size_t actor=kAttackerCount, lane=0;
	constexpr bool operator==(const ClosingWallAssignment& b) const { return actor==b.actor && lane==b.lane; }
	constexpr bool operator!=(const ClosingWallAssignment& b) const { return !(*this==b); }
};

inline constexpr bool HasClosingWallFront(const FrontPopulation& front) {
	return front.attackers>0 && front.attackers<=12 && front.defenders>0 &&
		front.defenders==front.wallDefenders && front.outsideAttackers>0;
}

inline constexpr bool NeedsClosingWallAssault(const FrontPopulation& front,float secondsWithoutCasualty) {
	return HasClosingWallFront(front) && secondsWithoutCasualty>=24.f &&
		!front.wallAttackers && !front.transitingAttackers && !front.transitingDefenders;
}

template<class ReachableCosts>
std::optional<ClosingWallAssignment> SelectClosingWallAssault(const std::array<bool,2>& open,
	ReachableCosts&& costFor) {
	std::optional<ClosingWallAssignment> best;
	float bestCost=std::numeric_limits<float>::infinity();
	for (std::size_t actor=0;actor<kAttackerCount;++actor) {
		const auto costs=costFor(actor); // No cost for players, the committed, or unreachable routes.
		if (!costs) continue;
		for (std::size_t lane=0;lane<open.size();++lane) {
			const auto cost=(*costs)[lane];
			if (open[lane] && cost>=0.f && cost<bestCost) { best=ClosingWallAssignment{actor,lane}; bestCost=cost; }
		}
	}
	return best;
}

// Tactical task allocation, not ladder admission: the existing native queue
// still owns channels, clearance and the transition to the upper landing.
class LadderAssaultSplit {
public:
	using States=std::array<LadderAssaultState,2>;
	using Candidates=std::array<LadderAssaultCandidate,kAttackerCount>;
	void Plan(const States& states,const Roster& slots,const Candidates& candidates,
		const std::array<bool,2>& reinforcementLimited={}) {
		counts_={};
		std::size_t available=0;
		for (std::size_t i=0;i<orders_.size();++i) {
			const bool eligible=CanRecruit(slots[i],candidates[i]);
			if (eligible) ++available;
			if (!orders_[i]) continue;
			const auto lane=static_cast<std::size_t>(*orders_[i]);
			if (!eligible || states[lane]==LadderAssaultState::Unavailable) orders_[i].reset();
			else ++counts_[lane];
		}
		// Stay on the assigned front until it fails or the soldier reaches it.
		// Do not yank back committed squads as their neighbors finish crossing.
		if (available<12) return;
		for (std::size_t lane=0;lane<states.size();++lane) {
			if (states[lane]==LadderAssaultState::Unavailable) continue;
			const std::size_t cap=states[lane]==LadderAssaultState::Open ? (reinforcementLimited[lane] ? 2 : 6) : 4;
			const auto target=(std::min)(cap,available/6);
			const auto mouth=IsekaiCastleMap::kClimbingRoutes[lane].foot;
			const auto home=lane==0 ? Zone::West : Zone::East;
			while (counts_[lane]<target) {
				std::size_t chosen=orders_.size();
				float best=0.f;
				for (std::size_t i=0;i<orders_.size();++i) {
					if (orders_[i] || !CanRecruit(slots[i],candidates[i])) continue;
					const auto feet=candidates[i].feet;
					const float dx=feet.x-mouth.x,dz=feet.z-mouth.z,dist=dx*dx+dz*dz;
					const bool homeSquad=slots[i].zone==home;
					// Never bring an opposite wing across the whole battlefield to
					// satisfy a quota; nearby reserve can fill an empty home squad.
					if (!std::isfinite(dist) || dist>(homeSquad ? 39.f*39.f : 18.f*18.f)) continue;
					const float score=dist+(homeSquad ? 0.f : 18.f*18.f);
					if (chosen==orders_.size() || score<best) { chosen=i; best=score; }
				}
				if (chosen==orders_.size()) break;
				orders_[chosen]=static_cast<Approach>(lane);
				++counts_[lane];
			}
		}
	}
	std::optional<Approach> Order(std::size_t index,const States& live) const {
		if (index>=orders_.size() || !orders_[index] ||
			live[static_cast<std::size_t>(*orders_[index])]==LadderAssaultState::Unavailable) return {};
		return orders_[index];
	}
	const auto& Counts() const { return counts_; }
private:
	static bool CanRecruit(const Slot& slot,const LadderAssaultCandidate& candidate) {
		return candidate.availableOutside && slot.side==Side::Attackers && slot.role==Role::Assault && !slot.player;
	}
	std::array<std::optional<Approach>,kAttackerCount> orders_{};
	std::array<unsigned,2> counts_{};
};

// One read model per fixed step. A breached gate doesn't erase simultaneous
// ladder pressure or grant access to a different geometry owner.
struct BattleDirectorFrame {
	FrontPopulation population{};
	AssaultRoutes routes{};
	BattleFocus focus=BattleFocus::Approach;
	bool wallThreat=false, courtThreat=false;

	std::optional<Approach> EntryFor(const Slot& slot,std::optional<Approach> marching,
		std::optional<Approach> diverted,std::optional<Approach> flank={}) const {
		if (slot.role!=Role::Assault || slot.player || slot.side!=Side::Attackers ||
			!(routes.verified.gateOpen || routes.verified.rubbleOpen)) return AssignOutsideEntry(slot,routes,marching,diverted);
		if (flank && static_cast<std::size_t>(*flank)<2 && routes.planned.ladderGear[static_cast<std::size_t>(*flank)])
			return flank; // The caller passes a live, bounded reservation.
		auto mainForce=routes;
		mainForce.verified.ladderGear={};
		return AssignOutsideEntry(slot,mainForce,marching,diverted);
	}
	bool AssignWallContact(const Slot& slot,FrontPresence standing) const {
		return wallThreat && standing.place==FrontPlace::Wall && slot.side==Side::Defenders && !slot.player &&
			(slot.role==Role::WallGuard || (slot.role==Role::Archer && slot.formation==Formation::WallWalk));
	}
};

inline constexpr BattleDirectorFrame ReadBattleDirector(const FrontPopulation& living,const AssaultRoutes& routes,
	const ClosingOrders& closing) {
	const bool wall=living.wallAttackers>0, court=living.courtAttackers>0;
	const auto& open=routes.verified;
	const bool opened=open.ladderGear[0] || open.ladderGear[1] || open.gateOpen || open.rubbleOpen;
	const auto focus=closing.marchSupport || closing.sendDeckToCourt || closing.sendReserveOntoWall ? BattleFocus::Closing :
		court ? BattleFocus::CourtyardContact : wall ? BattleFocus::WallContact : opened ? BattleFocus::OpenedFront : BattleFocus::Approach;
	return {living,routes,focus,wall,court};
}

inline constexpr const char* BattleFocusKey(BattleFocus focus) {
	switch (focus) {
	case BattleFocus::Approach: return "approach";
	case BattleFocus::OpenedFront: return "opened_front";
	case BattleFocus::WallContact: return "wall_contact";
	case BattleFocus::CourtyardContact: return "courtyard_contact";
	case BattleFocus::Closing: return "closing";
	}
	return "unavailable";
}

// Additional visual-only remnants for this large battle, not a projectile cap.
inline constexpr std::size_t kCloudbreakEmbeddedArrowVisualBudget=320;

} // namespace IsekaiCastleBattle

namespace IsekaiCastleMap {

inline constexpr Zone LadderCompany(std::size_t lane) { return lane==0 ? Zone::West : Zone::East; }

inline bool WallReliefContact(Point defender,Point enemy,bool breachOpen) {
	const float dx=defender.x-enemy.x,dz=defender.z-enemy.z;
	return dx*dx+dz*dz<=36.f && std::fabs(defender.y-enemy.y)<.55f &&
		IsekaiCastleBattle::CanReturnToFrontWallPost(defender,enemy,breachOpen) &&
		(!breachOpen || !GatePathHits(defender,enemy,kBreachBay,.39f));
}

inline Point LadderSpareCrewPost(const Slot& slot,std::size_t lane,Point cart) {
	const bool left=SpawnFeet(slot).x<kClimbingRoutes[lane].foot.x;
	const float side=left ? -1.f : 1.f;
	// Keep reserves outside both active work seats and the rear of the cart.
	const float distance=3.15f+.9f*static_cast<float>(slot.formationIndex/2u);
	return {cart.x+side*distance,cart.y,cart.z+kLadderCarryCenterZ-kLadderCarryHalfZ-1.30f};
}

} // namespace IsekaiCastleMap
