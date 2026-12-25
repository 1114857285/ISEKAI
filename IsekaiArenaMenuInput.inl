// AI_NAV_ARENA_MENU_INPUT
// Interaction branch for the ordinary arena panel.
// Private GameUiSystem.cpp fragment; included at the original scope.

	if (mPanel == Panel::Arena) {
		// Castle uses its authored roster; the regular arena keeps each draft and
		// the original action indices shared by keyboard, pointer and observations.
		const ArenaMenuState menu = ReadArenaMenuState(mPanelFocus, focus);
		const auto isCastle = [&]() { return mArenaModeIndex == kArenaCastleMode; };
		const auto canSelectMode = [&]() { return !menu.castleActive && !menu.busy; };
		const bool castleAtStart = isCastle();
		const int arenaRowCount = castleAtStart ? 11 : kArenaTntPracticeRow + 1;
		const int visibleRows = castleAtStart ? kArenaCastleMapRow : static_cast<int>(isekai::arena::Rows(mArenaPage));
		const size_t rosterOffset = isekai::arena::Offset(mArenaPage);
		const int key = input.keyboardPressedVirtualKey;
		const int arrowY = key == VK_UP ? -1 : key == VK_DOWN ? 1 : 0;
		const int arrowX = key == VK_LEFT ? -1 : key == VK_RIGHT ? 1 : 0;
		const bool confirm = input.interactPressed || key == VK_RETURN;
		mSelectedIndex = (std::clamp)(mSelectedIndex, 0, arenaRowCount - 1);
		const int verticalStep = arrowY != 0 ? arrowY : (input.moveY > 0.25f ? -1 : input.moveY < -0.25f ? 1 : 0);
		if (verticalStep == 0) {
			mMoveRepeatTimer = 0.0f;
		}
		else if (arrowY != 0 || mMoveRepeatTimer <= 0.0f) {
			if (castleAtStart) {
				mSelectedIndex = StepSiegeArenaRow(mSelectedIndex,verticalStep);
			} else {
				if (mSelectedIndex >= kArenaPracticeRow)
					mSelectedIndex = kArenaPracticeRow + ArenaPracticeCardIndex(mSelectedIndex);
				MoveSelection(verticalStep, arenaRowCount);
				if (mSelectedIndex >= kArenaPracticeRow)
					mSelectedIndex = kArenaPracticeRows[mSelectedIndex - kArenaPracticeRow];
				if (mSelectedIndex > visibleRows && mSelectedIndex < 7)
					mSelectedIndex = verticalStep < 0 ? visibleRows : 7;
			}
			mMoveRepeatTimer = 0.18f;
		}
		const auto clampRoster = [](int value) {
			return isekai::arena::ClampRosterCount(value);
		};
		const auto arenaFeedback = [this](const char* zh, const char* en, const char* ja) {
			mFeedbackText = mLanguage == GameUiLanguage::English ? en
				: (mLanguage == GameUiLanguage::Japanese ? ja : zh);
			mFeedbackTimer = 2.0f;
		};
		const bool arenaRosterSelected = !castleAtStart && mSelectedIndex >= 1 && mSelectedIndex <= visibleRows;
		const bool castleSideSelected = castleAtStart && mSelectedIndex == 1;
		const bool castleMapSelected = castleAtStart && mSelectedIndex == kArenaCastleMapRow;
		const auto cycleCastleMap = [&](int direction) {
			mArenaCastleMap=static_cast<uint8_t>(IsekaiSiegeTestMaps::Cycle(static_cast<IsekaiSiegeTestMaps::Map>(mArenaCastleMap),direction));
		};
		const int axisStep = ConsumeArenaHorizontalAxis(
			mSelectedIndex == 0 || arenaRosterSelected || castleSideSelected || castleMapSelected ? input.moveX : 0.0f,
			deltaTime, arenaRosterSelected, mArenaHorizontalHeldDirection, mArenaHorizontalRepeatTimer);
		const int horizontalStep = arrowX != 0 ? arrowX : axisStep;
		if (mSelectedIndex == 0) {
			if (horizontalStep != 0 && canSelectMode()) {
				mArenaModeIndex = StepArenaMode(mArenaModeIndex, horizontalStep);
			}
		}
		else if (castleSideSelected && !menu.busy && horizontalStep != 0) {
			mArenaCastleDefending = horizontalStep > 0;
		}
		else if (castleMapSelected && canSelectMode() && !menu.battleActive && horizontalStep != 0) {
			cycleCastleMap(horizontalStep);
		}
		else if (arenaRosterSelected) {
			const size_t rosterIndex = rosterOffset + static_cast<size_t>(mSelectedIndex - 1);
			if (input.keyboardPressedVirtualKey == 'Q' || input.keyboardPressedVirtualKey == 'q') {
				mArenaEditingEnemy = !mArenaEditingEnemy;
			}
			if (horizontalStep > 0) {
				int& count = mArenaEditingEnemy ? mArenaEnemyCounts[rosterIndex] : mArenaAllyCounts[rosterIndex];
				count = clampRoster(count + 1);
			}
			else if (horizontalStep < 0) {
				int& count = mArenaEditingEnemy ? mArenaEnemyCounts[rosterIndex] : mArenaAllyCounts[rosterIndex];
				count = clampRoster(count - 1);
			}
		}
		int mouseActionIndex = -1;
		bool arenaModePointerHandled = false;
		const bool arenaPointerMoved = input.mousePositionValid &&
			(!mArenaPointerInitialized || std::fabs(input.mouseX - mArenaPointerX) > 1.0f ||
			 std::fabs(input.mouseY - mArenaPointerY) > 1.0f);
		if (input.mousePositionValid && (arenaPointerMoved || input.mousePrimaryPressed)) {
			mArenaPointerInitialized = true;
			mArenaPointerX = input.mouseX;
			mArenaPointerY = input.mouseY;
		}
		// A stationary pointer must not steal selection back from keyboard/gamepad.
		// Track actual movement; explicit clicks retain normal pointer priority.
		const bool arenaPointerSelection = input.mousePositionValid &&
			(input.mousePrimaryPressed || (arenaPointerMoved && std::fabs(input.moveX) < 0.25f &&
			 std::fabs(input.moveY) < 0.25f && arrowX == 0 && arrowY == 0 && !confirm));
		if (arenaPointerSelection) {
			const float vw = static_cast<float>((std::max)(1, input.viewportWidth));
			const float vh = static_cast<float>((std::max)(1, input.viewportHeight));
			const float panelW = (std::min)(vw * 0.88f, 1240.0f);
			const float panelH = (std::min)(vh * 0.88f, 760.0f);
			const float panelX = (vw - panelW) * 0.5f;
			const float panelY = (vh - panelH) * 0.5f;
			for (const int row : kArenaPracticeRows) {
				if (!isCastle() && PointInsideRect(input.mouseX, input.mouseY,
					ArenaPracticeCardX(panelX, panelW, row), panelY + kArenaPracticeTop, ArenaPracticeCardWidth(row), kArenaPracticeHeight)) {
					mSelectedIndex = row;
					if (input.mousePrimaryPressed) mouseActionIndex = row;
				}
			}
			const float modeY = panelY + 108.0f;
			const float modeW = (panelW - 90.0f) / kArenaModeCount;
			for (int mode = 0; mode < kArenaModeCount; ++mode) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					panelX + 30.0f + static_cast<float>(mode) * (modeW + 15.0f), modeY,
					modeW, 58.0f) && input.mousePrimaryPressed) {
					if (canSelectMode()) mArenaModeIndex = mode;
					mSelectedIndex = 0;
					arenaModePointerHandled = true;
					break;
				}
			}
			const int tabs = static_cast<int>(isekai::arena::Page::Count);
			const float tabW = (panelW * 0.50f - 36.0f) / tabs;
			for (int tab = 0; !isCastle() && tab < tabs; ++tab) {
				if (input.mousePrimaryPressed && PointInsideRect(input.mouseX, input.mouseY,
					panelX + 30.0f + tab * tabW, panelY + 174.0f, tabW - 3.0f, 32.0f)) {
					mArenaPage = static_cast<isekai::arena::Page>(tab);
					mSelectedIndex = 1;
					arenaModePointerHandled = true;
				}
			}
			const float rowsTop = panelY + 216.0f;
			const float rowH = 52.0f;
			for (int row = 0; !isCastle() && row < visibleRows; ++row) {
				const float rowY = rowsTop + static_cast<float>(row) * rowH;
				if (!PointInsideRect(input.mouseX, input.mouseY, panelX + 30.0f, rowY, panelW - 60.0f, rowH - 5.0f)) continue;
				mSelectedIndex = row + 1;
				const float cellW = panelW * 0.19f;
				const float cellXs[] = { panelX + panelW * 0.52f, panelX + panelW * 0.74f };
				const int side = input.mouseX >= cellXs[1] ? 1 : 0;
				mArenaEditingEnemy = side == 1;
				const float cellX = cellXs[side];
				const bool minus = input.mouseX >= cellX + 4.0f && input.mouseX < cellX + 34.0f;
				const bool plus = input.mouseX >= cellX + cellW - 34.0f && input.mouseX < cellX + cellW - 4.0f;
				if (input.mousePrimaryPressed && (plus || minus)) {
					const size_t slot = rosterOffset + static_cast<size_t>(row);
					int& count = side == 1 ? mArenaEnemyCounts[slot] : mArenaAllyCounts[slot];
					count = clampRoster(count + (plus ? 1 : -1));
				}
				break;
			}
			if (isCastle()) {
				const float mapW=ArenaCastleMapWidth(panelW);
				for (std::size_t i=0;i<kArenaSiegeMaps.size();++i) {
					if (!PointInsideRect(input.mouseX,input.mouseY,panelX+30.f+i*(mapW+15.f),
						panelY+kArenaCastleMapTop,mapW,kArenaCastleMapHeight)) continue;
					mSelectedIndex=kArenaCastleMapRow;
					if (input.mousePrimaryPressed) {
						if (canSelectMode() && !menu.battleActive) mArenaCastleMap=static_cast<uint8_t>(kArenaSiegeMaps[i]);
						arenaModePointerHandled=true;
					}
					break;
				}
				const float sideW = (panelW - 78.0f) * 0.5f;
				for (int side = 0; side < 2; ++side) {
					if (!PointInsideRect(input.mouseX, input.mouseY, panelX + 30.0f + side * (sideW + 18.0f),
						panelY + kArenaCastleSideTop, sideW, ArenaCastleSideHeight(panelH))) continue;
					mSelectedIndex = 1;
					if (input.mousePrimaryPressed) {
						if (!menu.busy) mArenaCastleDefending = side == 1;
						arenaModePointerHandled = true;
					}
					break;
				}
			}
			const float actionsY = panelY + panelH - 68.0f;
			const float actionW = (panelW - 90.0f) / 4.0f;
			for (int action = 0; action < 4; ++action) {
				if (PointInsideRect(input.mouseX, input.mouseY,
					panelX + 30.0f + static_cast<float>(action) * (actionW + 15.0f), actionsY,
					actionW, 44.0f)) {
					mSelectedIndex = 7 + action;
					if (input.mousePrimaryPressed) {
						mouseActionIndex = mSelectedIndex;
					}
					break;
				}
			}
		}
		const bool practiceShortcut = !isCastle() && !menu.busy && (key == 'T' || key == 'Y');
		if (practiceShortcut) mSelectedIndex = key == 'Y' ? kArenaTntPracticeRow : kArenaPracticeRow;
		const bool activated = !arenaModePointerHandled && (confirm || mouseActionIndex >= 0 || practiceShortcut);
		if (activated) {
			if (mSelectedIndex == 0) {
				if (horizontalStep == 0 && canSelectMode()) mArenaModeIndex = StepArenaMode(mArenaModeIndex, 1);
			}
			else if (isCastle() && mSelectedIndex == 1) {
				if (horizontalStep == 0 && !menu.busy) mArenaCastleDefending = !mArenaCastleDefending;
			}
			else if (isCastle() && mSelectedIndex == kArenaCastleMapRow) {
				if (horizontalStep==0 && canSelectMode() && !menu.battleActive) cycleCastleMap(1);
			}
			else if (mSelectedIndex >= 1 && mSelectedIndex <= visibleRows) {
				mArenaPage = isekai::arena::NextPage(mArenaPage);
				mSelectedIndex = (std::min)(mSelectedIndex, static_cast<int>(isekai::arena::Rows(mArenaPage)));
			}
			else if (mSelectedIndex >= kArenaPracticeRow && mSelectedIndex <= kArenaTntPracticeRow) {
				if (isCastle() || menu.busy || !menu.current) return result;
				// The configuration belongs to this request; leave the player's custom rosters intact.
				result.action.kind = mPanelFocus.arenaBattleActive
					? GameUiActionKind::ArenaRestart : GameUiActionKind::ArenaLaunch;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.arenaMode = 0;
				result.action.arenaCompanionPractice = true;
				result.action.arenaAdventurerBoss = mSelectedIndex == kArenaAdventurerBossRow;
				result.action.arenaTntPractice = mSelectedIndex == kArenaTntPracticeRow;
				ClosePanel();
				result.closedPanel = true;
			}
			else if (mSelectedIndex >= 7 && mSelectedIndex <= 8) {
				if (isCastle()) {
					const bool restart = mSelectedIndex == 8;
					if (!menu.CanStartCastle(restart)) return result;
					result.action.kind = restart ? GameUiActionKind::ArenaRestart : GameUiActionKind::ArenaLaunch;
					result.action.actor = focus.actor;
					result.action.target = focus.target;
					result.action.arenaMode = kArenaCastleMode;
					result.action.arenaCastleDefending = mArenaCastleDefending;
					result.action.arenaCastleMap = mArenaCastleMap;
					ClosePanel();
					result.closedPanel = true;
					return result;
				}
				if (menu.busy) return result;
				const auto activeAllies = ArenaAllyCounts(), activeEnemies = ArenaEnemyCounts();
				const bool countPlayer = mArenaModeIndex == kArenaEncounterMode;
				if (!isekai::arena::SupportsRoster(isekai::arena::RosterTotal(activeAllies),
					isekai::arena::RosterTotal(activeEnemies), countPlayer)) {
					if (countPlayer) arenaFeedback("至少配置一名敌人。", "Add at least one enemy.", "敵を1体以上配置してください。");
					else arenaFeedback("双方至少各配置一名单位。", "Add at least one unit to each side.", "双方に最低1体ずつ配置してください。");
					return result;
				}
				result.action.kind = mSelectedIndex == 7
					? GameUiActionKind::ArenaLaunch : GameUiActionKind::ArenaRestart;
				result.action.actor = interactionFocus.actor;
				result.action.target = interactionFocus.target;
				result.action.arenaMode = static_cast<uint8_t>(mArenaModeIndex);
				result.action.arenaAllyCounts = activeAllies;
				result.action.arenaEnemyCounts = activeEnemies;
				ClosePanel();
				result.closedPanel = true;
			}
			else if (mSelectedIndex == 9) {
				if (menu.busy || (isCastle() && !menu.castleActive)) return result;
				result.action.kind = GameUiActionKind::ArenaClear;
				result.action.actor = interactionFocus.actor;
				ClosePanel();
				result.closedPanel = true;
			}
			else if (mSelectedIndex == 10) {
				ClosePanel();
				result.closedPanel = true;
			}
		}
		return result;
	}
