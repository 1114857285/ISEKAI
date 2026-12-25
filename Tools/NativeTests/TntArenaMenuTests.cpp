// Offline menu contract. Include the production input branch with a small
// container for its surrounding panel state; no game or rendering context.
#include "../../GameUiSystem.h"
#include "../../GameplayTestLevel.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace {
#include "../../IsekaiArenaMenuPolicy.inl"

struct Menu {
	enum class Panel { Arena, Closed } mPanel = Panel::Arena;
	GameUiFocusContext mPanelFocus{};
	GameUiLanguage mLanguage = GameUiLanguage::English;
	int mArenaModeIndex = 0, mSelectedIndex = 0, mArenaHorizontalHeldDirection = 0;
	float mMoveRepeatTimer = 0, mFeedbackTimer = 0, mArenaHorizontalRepeatTimer = 0;
	float mArenaPointerX = 0, mArenaPointerY = 0;
	bool mArenaPointerInitialized = false, mArenaEditingEnemy = false, mArenaCastleDefending = false;
	uint8_t mArenaCastleMap = 0;
	std::string mFeedbackText;
	isekai::arena::Page mArenaPage = isekai::arena::Page::Troops;
	isekai::arena::Counts mArenaAllyCounts = isekai::arena::initialAllies;
	isekai::arena::Counts mArenaEnemyCounts = isekai::arena::initialEnemies;

	Menu() {
		mPanelFocus.actor = {11, 7};
		mPanelFocus.target = {22, 2};
		mPanelFocus.arenaNodeId = 17;
		mPanelFocus.isekaiActive = mPanelFocus.arena = true;
	}
	void ClosePanel() { mPanel = Panel::Closed; }
	void MoveSelection(int direction, int n) { mSelectedIndex = (mSelectedIndex + direction + n) % n; }
	auto ArenaAllyCounts() const { return isekai::arena::SelectedDraft(mArenaAllyCounts, mArenaPage); }
	auto ArenaEnemyCounts() const { return isekai::arena::SelectedDraft(mArenaEnemyCounts, mArenaPage); }
	static int ConsumeArenaHorizontalAxis(float, float, bool, int&, float&) { return 0; }
	static bool PointInsideRect(float x, float y, float left, float top, float w, float h) {
		return x >= left && x <= left + w && y >= top && y <= top + h;
	}
	GameUiTickResult Tick(const GameUiInput& input, const GameUiFocusContext& focus) {
		const auto& interactionFocus = focus;
		const float deltaTime = 1.f / 60.f;
		GameUiTickResult result{};
#include "../../IsekaiArenaMenuInput.inl"
		return result;
	}
	GameUiPendingAction Key(int key) {
		GameUiInput input{};
		input.keyboardPressedVirtualKey = key;
		return Tick(input, mPanelFocus).action;
	}
};
}

int main() {
	int checks = 0, failed = 0;
	auto check = [&](bool ok, const char* message) {
		++checks;
		if (!ok) { ++failed; std::fprintf(stderr, "FAIL: %s\n", message); }
	};
	Menu keyboard;
	keyboard.mArenaEnemyCounts[1] = 9;
	keyboard.Key(VK_UP);
	check(keyboard.mSelectedIndex == kArenaAdventurerBossRow, "up from mode still selects Copperback");
	keyboard.Key(VK_UP);
	check(keyboard.mSelectedIndex == kArenaPracticeRow, "second up still selects Nia");
	keyboard.Key(VK_UP);
	check(keyboard.mSelectedIndex == kArenaTntPracticeRow, "third up selects the new drill");
	auto action = keyboard.Key(VK_RETURN);
	check(action.IsValid() && action.kind == GameUiActionKind::ArenaLaunch && action.arenaMode == 0 &&
		action.arenaTntPractice && action.arenaCompanionPractice && !action.arenaAdventurerBoss,
		"confirmed keyboard practice launches the trio only");
	check(keyboard.mArenaEnemyCounts[1] == 9 && keyboard.mArenaAllyCounts == isekai::arena::initialAllies,
		"custom roster preserved");
	Menu shortcut;
	action = shortcut.Key('T');
	check(action.arenaCompanionPractice && !action.arenaTntPractice && !action.arenaAdventurerBoss,
		"T remains the ordinary Nia drill");
	Menu direct;
	action = direct.Key('Y');
	check(action.arenaCompanionPractice && action.arenaTntPractice && !action.arenaAdventurerBoss,
		"Y launches the trio");
	Menu forward;
	for (int i = 0; i < 11; ++i) forward.Key(VK_DOWN);
	for (int row : kArenaPracticeRows) {
		check(forward.mSelectedIndex == row, "down follows card order");
		forward.Key(VK_DOWN);
	}
	check(forward.mSelectedIndex == 0, "navigation wraps to the battle mode");
	for (int width : {960, 1280, 1920, 2560}) {
		GameUiInput input{};
		input.viewportWidth = width;
		input.viewportHeight = width * 9 / 16;
		input.mousePositionValid = input.mousePrimaryPressed = true;
		const float w = (std::min)(width * .88f, 1240.f), x = (width - w) * .5f;
		const float h = (std::min)(input.viewportHeight * .88f, 760.f);
		input.mouseY = (input.viewportHeight - h) * .5f + kArenaPracticeTop + kArenaPracticeHeight * .5f;
		float right = x;
		for (int row : kArenaPracticeRows) {
			const float left = ArenaPracticeCardX(x, w, row);
			check(left > right && left + ArenaPracticeCardWidth(row) < x + w, "separate practice hitboxes inside panel");
			right = left + ArenaPracticeCardWidth(row);
			input.mouseX = (left + right) * .5f;
			Menu mouse;
			mouse.mPanelFocus.arenaBattleActive = true;
			auto click = mouse.Tick(input, mouse.mPanelFocus);
			check(click.closedPanel && click.action.kind == GameUiActionKind::ArenaRestart &&
				click.action.arenaCompanionPractice && click.action.arenaTntPractice == (row == kArenaTntPracticeRow) &&
				click.action.arenaAdventurerBoss == (row == kArenaAdventurerBossRow), "distinct restart by click");
		}
		input.mouseX = ArenaPracticeCardX(x, w, kArenaTntPracticeRow) + 12.f;
		Menu blocked;
		auto live = blocked.mPanelFocus;
		live.arenaBattleCommandsBlocked = true;
		check(!blocked.Tick(input, live).action.IsValid(), "busy gate");
		live = blocked.mPanelFocus;
		++live.target.generation;
		check(!blocked.Tick(input, live).action.IsValid(), "stale target gate");
		blocked.mArenaModeIndex = kArenaCastleMode;
		check(!blocked.Tick(input, blocked.mPanelFocus).action.IsValid(), "no practice card in siege");
		check(!blocked.Key('Y').IsValid(), "no trio shortcut in siege");
	}
	GameplayVoxelActorDesc actor{};
	check(actor.equipmentMaskOverride.value_or(8u) == 8u, "ordinary arcanist gets the existing kit");
	actor.equipmentMaskOverride = 0u;
	check(actor.equipmentMaskOverride.value_or(8u) == 0u, "explicitly unarmed caster");
	std::printf("Arena menu and kit policy: %d/%d offline checks.\n", checks - failed, checks);
	return failed ? 1 : 0;
}
