#include "../../IsekaiSnowfallWarmShedService.h"

// Compile-time contracts only; no runtime, physics, rendered input or save.
using namespace IsekaiSnowfallWarmShedService;

constexpr auto noCoal = Interact(Stage::CoalAtShelf,Target::Hearth,38.0f,100.0f);
static_assert(noCoal.next == Stage::CoalAtShelf && noCoal.feedback == Feedback::NoCoal && !noCoal.stoked);
static_assert(noCoal.staminaAfter == 38.0f && noCoal.restored == 0.0f);

constexpr auto take = Interact(Stage::CoalAtShelf,Target::CoalShelf,38.0f,100.0f);
static_assert(take.next == Stage::CoalCarried && take.feedback == Feedback::CoalTaken && !take.stoked);
static_assert(take.staminaAfter == 38.0f && take.restored == 0.0f);
constexpr auto duplicateTake = Interact(take.next,Target::CoalShelf,39.0f,100.0f);
static_assert(duplicateTake.next == Stage::CoalCarried && duplicateTake.feedback == Feedback::AlreadyCarrying);

// Same incoming session stage after a transition; character vitals may have
// changed naturally outside Snowfall (not evidence of real portal traversal).
constexpr auto afterReturn = Interact(duplicateTake.next,Target::Hearth,41.0f,100.0f);
static_assert(afterReturn.next == Stage::FireStoked && afterReturn.feedback == Feedback::StokedRecover && afterReturn.stoked);
static_assert(afterReturn.staminaAfter == 65.0f && afterReturn.restored == 24.0f);

constexpr auto almostFull = Interact(take.next,Target::Hearth,98.0f,100.0f);
static_assert(almostFull.staminaAfter == 100.0f && almostFull.restored == 2.0f && almostFull.stoked);
constexpr auto full = Interact(take.next,Target::Hearth,100.0f,100.0f);
static_assert(full.next == Stage::FireStoked && full.feedback == Feedback::StokedAtFull && full.stoked && full.restored == 0.0f);
constexpr auto duplicateFire = Interact(afterReturn.next,Target::Hearth,56.0f,100.0f);
static_assert(duplicateFire.next == Stage::FireStoked && duplicateFire.feedback == Feedback::FireAlreadyStoked && !duplicateFire.stoked);
static_assert(duplicateFire.staminaAfter == 56.0f && duplicateFire.restored == 0.0f);
static_assert(Interact(afterReturn.next,Target::CoalShelf,56.0f,100.0f).feedback == Feedback::ShelfSpent);

constexpr auto invalidStats = Interact(take.next,Target::Hearth,3.0f,0.0f);
static_assert(invalidStats.next == Stage::CoalCarried && invalidStats.feedback == Feedback::Unavailable && !invalidStats.stoked);
static_assert(Interact(take.next,Target::Hearth,1.0f,std::numeric_limits<float>::infinity()).feedback == Feedback::Unavailable);
static_assert(Interact(take.next,Target::Hearth,std::numeric_limits<float>::quiet_NaN(),100.0f).feedback == Feedback::Unavailable);
static_assert(Interact(take.next,Target::Hearth,101.0f,100.0f).feedback == Feedback::Unavailable);
static_assert(Interact(take.next,static_cast<Target>(123),1.0f,100.0f).feedback == Feedback::Unavailable);
static_assert(!ValidStage(static_cast<Stage>(123)));

constexpr bool CoversPlayerText(GameUiLanguage lang) {
	for (Stage state : {Stage::CoalAtShelf, Stage::CoalCarried, Stage::FireStoked}) {
		if (Prompt(state,Target::CoalShelf,lang).empty() || Prompt(state,Target::Hearth,lang).empty()) return false;
	}
	for (unsigned i = 0; i <= static_cast<unsigned>(Feedback::Unavailable); ++i) {
		if (Text(static_cast<Feedback>(i),lang).empty()) return false;
	}
	return Text(Feedback::StokedRecover,lang) != Text(Feedback::StokedAtFull,lang);
}
static_assert(CoversPlayerText(GameUiLanguage::SimplifiedChinese));
static_assert(CoversPlayerText(GameUiLanguage::English));
static_assert(CoversPlayerText(GameUiLanguage::Japanese));
