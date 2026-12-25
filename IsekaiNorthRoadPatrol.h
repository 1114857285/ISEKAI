#pragma once

#include "GameUiLocalization.h"

#include <string_view>

// Project-owned North Road patrol; eligibility comes from ordinary interaction
// with the bound desk/archive, not from timers, a quest UI or SDK test actions.
namespace IsekaiNorthRoadPatrol {

// Values stored with the same campaign progress/wallet transaction.
enum class Stage : unsigned char { Available = 0, SlipIssued = 1, RecordRetrieved = 2, Completed = 3, Invalid = 255 };
enum class Target { Desk, Archive };
enum class Feedback {
	SlipIssued,
	RecordNeeded,
	ArchivePublicNote,
	RecordRetrieved,
	RecordAlreadyHeld,
	Completed,
	DeskAfterCompletion,
	ArchiveAfterCompletion,
	Unavailable,
	WriteFailed,
};
enum class Cue { None, Paper, Denied, Confirm };
inline constexpr int kRewardGold = 12;

struct Response {
	Stage next;
	Feedback feedback;
	Cue cue;
	int rewardGold;

	constexpr bool ChangesStage(Stage current) const noexcept { return next != current; }
};

[[nodiscard]] constexpr Stage DecodeStage(int stored) noexcept {
	switch (stored) {
	case 0: return Stage::Available;
	case 1: return Stage::SlipIssued;
	case 2: return Stage::RecordRetrieved;
	case 3: return Stage::Completed;
	default: return Stage::Invalid;
	}
}

[[nodiscard]] constexpr bool RoadNoticePosted(Stage stage) noexcept { return stage == Stage::Completed; }

[[nodiscard]] constexpr Response CommitFailed(Stage current) noexcept {
	return { current, Feedback::WriteFailed, Cue::Denied, 0 };
}

// Returns a transition proposal. Do not grant currency separately from stage
// persistence; the normal campaign owner applies and saves both together.
// Route/completion visuals and Confirm are emitted only after that commit.
[[nodiscard]] constexpr Response Interact(Stage stage, Target target) noexcept {
	if (stage == Stage::Invalid || (target != Target::Desk && target != Target::Archive)) {
		return { stage, Feedback::Unavailable, Cue::Denied, 0 };
	}
	if (target == Target::Desk) {
		switch (stage) {
		case Stage::Available: return { Stage::SlipIssued, Feedback::SlipIssued, Cue::Paper, 0 };
		case Stage::SlipIssued: return { stage, Feedback::RecordNeeded, Cue::Paper, 0 };
		case Stage::RecordRetrieved: return { Stage::Completed, Feedback::Completed, Cue::Confirm, kRewardGold };
		case Stage::Completed: return { stage, Feedback::DeskAfterCompletion, Cue::None, 0 };
		default: return { stage, Feedback::Unavailable, Cue::Denied, 0 };
		}
	}
	switch (stage) {
	case Stage::Available: return { stage, Feedback::ArchivePublicNote, Cue::Paper, 0 };
	case Stage::SlipIssued: return { Stage::RecordRetrieved, Feedback::RecordRetrieved, Cue::Paper, 0 };
	case Stage::RecordRetrieved: return { stage, Feedback::RecordAlreadyHeld, Cue::None, 0 };
	case Stage::Completed: return { stage, Feedback::ArchiveAfterCompletion, Cue::None, 0 };
	default: return { stage, Feedback::Unavailable, Cue::Denied, 0 };
	}
}

namespace Detail {
constexpr std::string_view InLanguage(GameUiLanguage language, const char* zh, const char* en, const char* ja) noexcept {
	switch (language) {
	case GameUiLanguage::SimplifiedChinese: return zh;
	case GameUiLanguage::Japanese: return ja;
	default: return en;
	}
}
} // namespace Detail

[[nodiscard]] constexpr std::string_view Name(GameUiLanguage lang) noexcept {
	return Detail::InLanguage(lang, "北路巡查", "North Road Patrol", "北街道の巡回");
}

[[nodiscard]] constexpr std::string_view RoadStatus(Stage stage, GameUiLanguage lang) noexcept {
	return RoadNoticePosted(stage)
		? Detail::InLanguage(lang, "路况已公示", "Road report posted", "街道情報を掲示済み")
		: Detail::InLanguage(lang, "路况待核", "Road report pending", "街道情報は確認待ち");
}

[[nodiscard]] constexpr std::string_view Prompt(Stage stage, Target target, GameUiLanguage lang) noexcept {
	using Detail::InLanguage;
	if (stage == Stage::Invalid) return {};
	switch (target) {
	case Target::Desk:
		switch (stage) {
		case Stage::Available: return InLanguage(lang, "领取巡查单", "Take patrol slip", "巡回票を受け取る");
		case Stage::SlipIssued: return InLanguage(lang, "询问档案位置", "Ask about the archive", "資料室の場所を聞く");
		case Stage::RecordRetrieved: return InLanguage(lang, "交回路况记录", "Turn in road record", "街道記録を提出する");
		case Stage::Completed: return InLanguage(lang, "阅读路况公示", "Read posted report", "掲示を読む");
		default: return {};
		}
	case Target::Archive:
		switch (stage) {
		case Stage::Available: return InLanguage(lang, "查看公开路况", "Read public notes", "公開の街道情報を読む");
		case Stage::SlipIssued: return InLanguage(lang, "取出路况记录", "Retrieve road record", "街道記録を取り出す");
		case Stage::RecordRetrieved: return InLanguage(lang, "查看档案索引", "Check archive index", "資料目録を見る");
		case Stage::Completed: return InLanguage(lang, "查看归档记录", "Read filed record", "保管済みの記録を読む");
		default: return {};
		}
	default:
		return {};
	}
}

[[nodiscard]] constexpr std::string_view Text(Feedback feedback, GameUiLanguage lang) noexcept {
	using Detail::InLanguage;
	switch (feedback) {
	case Feedback::SlipIssued: return InLanguage(lang, "领到巡查单。档案间在背风庭另一侧。", "Patrol slip received. The archive is across the sheltered yard.", "巡回票を受領。風よけの中庭の向こうに資料室がある。");
	case Feedback::RecordNeeded: return InLanguage(lang, "档案间还留着路况原簿。穿过背风庭就到了。", "The original is still in the archive, across the sheltered yard.", "原簿はまだ資料室にある。風よけの中庭を渡った先だ。");
	case Feedback::ArchivePublicNote: return InLanguage(lang, "公开记录：北坡有融雪。要带走本期原簿，可到领单棚登记。", "Public note: snowmelt on the north slope. Take a slip at the desk to carry out this month's original.", "公開情報：北斜面に雪解け水。原簿を持ち出すなら受付で巡回票を。");
	case Feedback::RecordRetrieved: return InLanguage(lang, "取到路况原簿。领单棚会把它抄成旅人能看的公示。", "Road record retrieved. The desk will post a copy for travellers.", "街道の原簿を入手。受付で旅人向けの掲示に書き写してもらおう。");
	case Feedback::RecordAlreadyHeld: return InLanguage(lang, "原簿已取出，带回领单棚即可。", "You have the original. Return it to the patrol desk.", "原簿は持っている。受付へ届けよう。");
	case Feedback::Completed: return InLanguage(lang, "路况已公示，报酬已入账。北坡融雪，行车宜走主路。", "Report posted and pay received. North slope thawing; carts should take the main road.", "街道情報を掲示し、報酬を受領。北斜面は雪解け中。荷車は本道へ。");
	case Feedback::DeskAfterCompletion: return InLanguage(lang, "北坡融雪，行车宜走主路。", "North slope thawing; carts should take the main road.", "北斜面は雪解け中。荷車は本道へ。");
	case Feedback::ArchiveAfterCompletion: return InLanguage(lang, "原簿已归档，抄件现在贴在领单棚。", "The original is filed. A copy is posted at the desk.", "原簿は保管済み。写しは受付に掲示されている。");
	case Feedback::Unavailable: return InLanguage(lang, "巡查记录暂不可用。", "Patrol records are unavailable.", "巡回記録は利用できない。");
	case Feedback::WriteFailed: return InLanguage(lang, "这次没能登记。巡查进度不变，可再试一次。", "It could not be recorded. Patrol progress is unchanged; you can try again.", "記録できなかった。進捗は変わらないので、もう一度試せる。");
	default: return {};
	}
}

} // namespace IsekaiNorthRoadPatrol
