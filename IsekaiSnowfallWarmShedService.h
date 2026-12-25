#pragma once

#include "GameUiLocalization.h"

#include <limits>
#include <string_view>

// Consumer-owned, optional warm-up. Own this service state in the current game
// session (or future save owner), not in a spawned coal prop, marker or portal.
// It does not simulate temperature, gate travel or introduce a global item.
namespace IsekaiSnowfallWarmShedService {
inline constexpr char CoalEntity[] = "Isekai.Snowfall.WarmShedA.Service.Coal";
inline constexpr char HearthEntity[] = "Isekai.Snowfall.WarmShedA.Service.Hearth";
inline constexpr float kWarmthRecovery = 24.0f;

enum class Stage { CoalAtShelf, CoalCarried, FireStoked };
enum class Target { CoalShelf, Hearth };
enum class Feedback {
	CoalTaken, AlreadyCarrying, ShelfSpent, NoCoal, StokedRecover, StokedAtFull, FireAlreadyStoked, Unavailable
};

struct Response {
	Stage next;
	Feedback feedback;
	float staminaAfter;
	float restored;
	bool stoked;
};

[[nodiscard]] constexpr bool ValidStage(Stage state) noexcept {
	return state == Stage::CoalAtShelf || state == Stage::CoalCarried || state == Stage::FireStoked;
}

// A pure decision on the authoritative inputs. The event owner commits next
// stage and real ECS stamina together, on the same ordinary interaction edge.
[[nodiscard]] constexpr Response Interact(Stage state, Target target, float stamina, float maxStamina) noexcept {
	if (!ValidStage(state)) return {state,Feedback::Unavailable,stamina,0.0f,false};
	switch (target) {
	case Target::CoalShelf:
		if (state == Stage::CoalAtShelf) return {Stage::CoalCarried,Feedback::CoalTaken,stamina,0.0f,false};
		return {state,state == Stage::CoalCarried ? Feedback::AlreadyCarrying : Feedback::ShelfSpent,stamina,0.0f,false};
	case Target::Hearth:
		if (state == Stage::CoalAtShelf) return {state,Feedback::NoCoal,stamina,0.0f,false};
		if (state == Stage::FireStoked) return {state,Feedback::FireAlreadyStoked,stamina,0.0f,false};
		// Ordered comparisons also reject NaN. Do not burn the one parcel for
		// corrupted/absent ECS stats, nor "fix" an unrelated stat by reducing it.
		if (!(maxStamina > 0.0f && maxStamina <= (std::numeric_limits<float>::max)() &&
			stamina >= 0.0f && stamina <= maxStamina)) return {state,Feedback::Unavailable,stamina,0.0f,false};
		{
			const float after = maxStamina-stamina <= kWarmthRecovery ? maxStamina : stamina+kWarmthRecovery;
			const float restored = after-stamina;
			return {Stage::FireStoked,restored > 0.0f ? Feedback::StokedRecover : Feedback::StokedAtFull,after,restored,true};
		}
	default:
		return {state,Feedback::Unavailable,stamina,0.0f,false};
	}
}

namespace Detail {
[[nodiscard]] constexpr std::string_view InLanguage(GameUiLanguage language, const char* zh, const char* en, const char* ja) noexcept {
	switch (language) {
	case GameUiLanguage::SimplifiedChinese: return zh;
	case GameUiLanguage::Japanese: return ja;
	default: return en;
	}
}
} // namespace Detail

[[nodiscard]] constexpr std::string_view Prompt(Stage state, Target target, GameUiLanguage lang) noexcept {
	using Detail::InLanguage;
	if (!ValidStage(state)) return {};
	switch (target) {
	case Target::CoalShelf:
		return state == Stage::CoalAtShelf ? InLanguage(lang,"领取炭包","Take a coal pouch","炭袋を受け取る") :
			InLanguage(lang,"查看补给架","Check supplies","備品棚を見る");
	case Target::Hearth:
		if (state == Stage::CoalCarried) return InLanguage(lang,"给炉子添炭","Stoke the hearth","炉に炭をくべる");
		return state == Stage::FireStoked ? InLanguage(lang,"看看炉火","Check the hearth","炉の火を見る") :
			InLanguage(lang,"查看暖炉","Check the hearth","暖炉を見る");
	default: return {};
	}
}

[[nodiscard]] constexpr std::string_view Text(Feedback feedback, GameUiLanguage lang) noexcept {
	using Detail::InLanguage;
	switch (feedback) {
	case Feedback::CoalTaken: return InLanguage(lang,"拿到一袋炭，可以给暖炉添火。","You take a coal pouch for the hearth.","炭袋を一つ手に入れた。暖炉に使える。");
	case Feedback::AlreadyCarrying: return InLanguage(lang,"手上已经有一袋炭。","You already have a coal pouch.","炭袋はもう持っている。");
	case Feedback::ShelfSpent: return InLanguage(lang,"备给旅人的这一袋炭已经用掉了。","The coal set aside for travellers has been used.","旅人用の炭はもう使った。");
	case Feedback::NoCoal: return InLanguage(lang,"炉火快熄了。隔壁备品间有炭。","The fire is low. There is coal in the room next door.","火が弱い。隣の備品室に炭がある。");
	case Feedback::StokedRecover: return InLanguage(lang,"添过炭，烤了烤手，耐力有所恢复。","You warm your hands by the stoked hearth and regain stamina.","炭をくべて手を温め、スタミナが回復した。");
	case Feedback::StokedAtFull: return InLanguage(lang,"添过炭，双手暖起来了。","You stoke the hearth and warm your hands.","炭をくべて手を温めた。");
	case Feedback::FireAlreadyStoked: return InLanguage(lang,"炉里的炭还在燃烧。","The hearth is still burning.","炉の炭はまだ燃えている。");
	case Feedback::Unavailable: return InLanguage(lang,"现在无法使用。","Unavailable right now.","今は使えない。");
	default: return {};
	}
}
} // namespace IsekaiSnowfallWarmShedService
