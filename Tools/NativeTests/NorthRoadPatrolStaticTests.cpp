// Compile with C++17+ and UTF-8; no game or native scene is executed.
#include "../../IsekaiNorthRoadPatrol.h"

#include <initializer_list>

using namespace IsekaiNorthRoadPatrol;

namespace {
constexpr bool NoPrematureOrDuplicateRewards() {
	// All 128 desk/archive sequences over seven interactions, with a save/load
	// round trip before every input. This tests only the domain stage codec.
	for (unsigned bits = 0; bits < 128; ++bits) {
		Stage stage = Stage::Available;
		int gold = 0;
		for (unsigned i = 0; i < 7; ++i) {
			stage = DecodeStage(static_cast<int>(stage));
			const auto target = (bits & (1u << i)) ? Target::Archive : Target::Desk;
			const auto outcome = Interact(stage, target);
			const int delta = static_cast<int>(outcome.next) - static_cast<int>(stage);
			if (delta < 0 || delta > 1 || outcome.rewardGold < 0 ||
				(outcome.rewardGold > 0 && (stage != Stage::RecordRetrieved || target != Target::Desk))) {
				return false;
			}
			gold += outcome.rewardGold;
			stage = outcome.next;
			if (gold != (RoadNoticePosted(stage) ? kRewardGold : 0)) return false;
		}
	}
	return true;
}

constexpr bool AllLanguagePromptsExist() {
	for (int savedStage = 0; savedStage < 4; ++savedStage) {
		for (const auto lang : { GameUiLanguage::SimplifiedChinese, GameUiLanguage::English, GameUiLanguage::Japanese }) {
			if (Name(lang).empty() || RoadStatus(DecodeStage(savedStage), lang).empty() ||
				Text(CommitFailed(DecodeStage(savedStage)).feedback, lang).empty()) return false;
			for (const auto target : { Target::Desk, Target::Archive }) {
				const auto stage = DecodeStage(savedStage);
				if (Prompt(stage, target, lang).empty() || Text(Interact(stage, target).feedback, lang).empty()) return false;
			}
		}
	}
	return true;
}

static_assert(NoPrematureOrDuplicateRewards());
static_assert(AllLanguagePromptsExist());
static_assert(Interact(Stage::Available, Target::Archive).next == Stage::Available);
static_assert(Interact(Stage::SlipIssued, Target::Desk).feedback == Feedback::RecordNeeded);
static_assert(Interact(Stage::SlipIssued, Target::Archive).next == Stage::RecordRetrieved);
static_assert(Interact(Stage::RecordRetrieved, Target::Desk).rewardGold == kRewardGold);
static_assert(Interact(Stage::Completed, Target::Desk).rewardGold == 0);
static_assert(Interact(DecodeStage(4), Target::Desk).feedback == Feedback::Unavailable);
static_assert(Interact(DecodeStage(-1), Target::Archive).rewardGold == 0);
static_assert(CommitFailed(Stage::RecordRetrieved).next == Stage::RecordRetrieved);
static_assert(CommitFailed(Stage::RecordRetrieved).cue == Cue::Denied);
static_assert(!RoadNoticePosted(CommitFailed(Stage::RecordRetrieved).next));
}
