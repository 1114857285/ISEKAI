#pragma once

#include "IsekaiCastleVisitRelease.h"

namespace IsekaiCastleBattle {

// Instructions only; the visit receipt and entry interlock own all permissions.
template<class Text>
inline const char* CleanupRecoveryText(bool persistenceEnabled,Text&& text) {
	if (persistenceEnabled) return text("清场未确认。有存档就重新载入，否则退出并重开。",
		"Cleanup unverified. Load a save if available, or exit and relaunch.",
		"戦場の片付けは未確認です。セーブがあれば読み込み、なければ終了して再起動してください。");
	return text("清场未确认。请退出游戏，再从竞技场入口启动。",
		"Cleanup unverified. Exit the game, then relaunch the arena.",
		"戦場の片付けは未確認です。ゲームを終了し、闘技場を起動し直してください。");
}

template<class Text>
inline const char* ReturnRecoveryText(VisitReturnStatus status,bool persistenceEnabled,bool admissionFailed,Text&& text) {
	switch (status) {
	case VisitReturnStatus::Returned:
		return admissionFailed ? text("已回到竞技场入口，可重试。","Back at the arena entrance. You can retry.",
			"闘技場の入口に戻りました。再試行できます。") :
			text("已返回竞技场入口。","Returned to the arena entrance.","闘技場の入口に戻りました。");
	case VisitReturnStatus::AwaitingDestination:
		return text("正在返回大地图，请等待。","Returning to the world map. Please wait.","大マップへ帰還中です。お待ちください。");
	default: return CleanupRecoveryText(persistenceEnabled,text);
	}
}

template<class Text>
inline const char* MountRollbackRecoveryText(const VisitMountRollbackReceipt& receipt,bool persistenceEnabled,Text&& text) {
	return receipt.AllowsRetry() ? text("仍在竞技场入口，可重试。","Still at the arena entrance. You can retry.",
		"闘技場の入口にいます。再試行できます。") : CleanupRecoveryText(persistenceEnabled,text);
}

} // namespace IsekaiCastleBattle
