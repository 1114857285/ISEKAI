#pragma once

#include "IsekaiCastleRecap.h"
#include "IsekaiSiegeTestMapId.h"

namespace IsekaiCastleBattle {

// Visit-owned presentation. It neither decides a round nor holds its controls.
inline constexpr float kVictoryGestureSeconds=61.f/30.f;
inline constexpr unsigned kVictoryGestureGroups=4;
inline constexpr float kVictoryGestureStagger=.08f;

inline std::optional<Side> VerifiedVictorySide(const SettlementSnapshot& result,
	IsekaiSiegeTestMaps::Map map, RosterPreset preset, bool synthetic) {
	using IsekaiSiegeTestMaps::Map;
	if ((map!=Map::Castle && map!=Map::City) || preset!=RosterPreset::Standard || synthetic ||
		!result.roundId || !result.decisionStep || result.decisionStep!=result.lastVerifiedStep ||
		result.attackers.remaining>result.attackers.initial || result.defenders.remaining>result.defenders.initial ||
		!result.attackers.initial || !result.defenders.initial) return {};
	if (result.outcome==Outcome::AttackersWin && result.attackers.remaining && !result.defenders.remaining)
		return Side::Attackers;
	if (result.outcome==Outcome::DefendersWin && result.defenders.remaining && !result.attackers.remaining)
		return Side::Defenders;
	return {};
}

class VisitVictoryCue {
public:
	template<class ReadReadyActor>
	void Arm(const SettlementSnapshot& result, std::uint64_t epoch, IsekaiSiegeTestMaps::Map map,
		RosterPreset preset, bool synthetic, const Roster& slots, ReadReadyActor readReadyActor) {
		if (round_ || !epoch) return;
		const auto winner=VerifiedVictorySide(result,map,preset,synthetic);
		if (!winner) return;
		round_=result.roundId;
		epoch_=epoch;
		for (std::size_t i=0;i<slots.size();++i) {
			const auto& slot=slots[i];
			if (slot.side!=*winner || slot.player) continue;
			const auto entity=readReadyActor(i);
			if (entity.Valid()) members_[count_++]={Key(entity),slot.sideIndex%kVictoryGestureGroups};
		}
		std::sort(members_.begin(),members_.begin()+count_,[](const Member& a,const Member& b) {return a.key<b.key;});
	}

	void Advance(float dt) {
		constexpr float end=kVictoryGestureSeconds+(kVictoryGestureGroups-1)*kVictoryGestureStagger;
		if (count_ && std::isfinite(dt) && dt>0.f && elapsed_<end)
			elapsed_+=(std::min)(dt,end-elapsed_);
	}

	float Progress(std::uint64_t round,std::uint64_t epoch,EntityRef actor) const {
		if (!count_ || round!=round_ || epoch!=epoch_ || !actor.Valid()) return 0.f;
		const auto key=Key(actor);
		const auto end=members_.begin()+count_;
		const auto found=std::lower_bound(members_.begin(),end,key,
			[](const Member& member,std::uint64_t match) {return member.key<match;});
		if (found==end || found->key!=key) return 0.f;
		const float seconds=elapsed_-static_cast<float>(found->group)*kVictoryGestureStagger;
		return seconds>0.f && seconds<kVictoryGestureSeconds ? seconds/kVictoryGestureSeconds : 0.f;
	}

private:
	struct Member { std::uint64_t key=0; unsigned group=0; };
	static constexpr std::uint64_t Key(EntityRef actor) { return (std::uint64_t(actor.id)<<32)|actor.generation; }
	std::array<Member,kRosterSize> members_{};
	std::size_t count_=0;
	std::uint64_t round_=0,epoch_=0;
	float elapsed_=0.f;
};
} // namespace IsekaiCastleBattle
