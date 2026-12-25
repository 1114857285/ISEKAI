// AI_NAV_ARENA_MENU_POLICY
// Shared row geometry, selection order and live arena launch gate.
// Private GameUiSystem.cpp fragment; included at the original scope.

	constexpr int kArenaEncounterMode = 0;
	constexpr int kArenaCastleMode = 2;
	constexpr int kArenaModeCount = 3;
	constexpr int kArenaCastleMapRow = 2;
	constexpr int kArenaPracticeRow = 11, kArenaAdventurerBossRow = 12, kArenaTntPracticeRow = 13;
	// Preserve the original up-from-mode sequence: Copperback, then Nia.
	// The screen and navigation order are independent of the stable row IDs.
	constexpr std::array kArenaPracticeRows{kArenaTntPracticeRow, kArenaPracticeRow, kArenaAdventurerBossRow};
	constexpr int ArenaPracticeCardIndex(int row) {
		for (int i = 0; i < static_cast<int>(kArenaPracticeRows.size()); ++i)
			if (kArenaPracticeRows[i] == row) return i;
		return -1;
	}
	constexpr float kArenaPracticeTop = 55.f, kArenaPracticeHeight = 42.f;
	constexpr float kArenaPracticeGap = 8.f;
	constexpr float ArenaPracticeCardWidth(int row) {
		return row == kArenaTntPracticeRow ? 228.f : row == kArenaPracticeRow ? 168.f : 128.f;
	}
	constexpr float ArenaPracticeCardX(float panelX, float panelW, int row) {
		float x = panelX + panelW - 36.f;
		for (int i = static_cast<int>(kArenaPracticeRows.size()) - 1; i >= 0; --i) {
			x -= ArenaPracticeCardWidth(kArenaPracticeRows[i]);
			if (kArenaPracticeRows[i] == row) return x;
			x -= kArenaPracticeGap;
		}
		return x;
	}
	constexpr auto& kArenaSiegeMaps=IsekaiSiegeTestMaps::kMenuMaps;
	constexpr float kArenaCastleMapTop = 174.0f, kArenaCastleMapHeight=48.0f;
	constexpr float ArenaCastleMapWidth(float panelW) {
		return (panelW-60.f-15.f*(kArenaSiegeMaps.size()-1))/kArenaSiegeMaps.size();
	}
	constexpr float kArenaCastleSideTop = 226.0f;
	constexpr float ArenaCastleSideHeight(float panelH) {
		return (std::clamp)(panelH - 368.0f, 62.0f, 104.0f);
	}
	// Stable action indices are shared with the arena observations. Navigate
	// the visible top-to-bottom order without renumbering those actions.
	constexpr int StepSiegeArenaRow(int current, int direction) {
		constexpr std::array order{0,kArenaCastleMapRow,1,7,8,9,10};
		for (std::size_t i=0;i<order.size();++i)
			if (order[i]==current)
				return order[(i+(direction<0 ? order.size()-1 : 1))%order.size()];
		return kArenaCastleMapRow;
	}
	static_assert(StepSiegeArenaRow(0,1)==kArenaCastleMapRow &&
		StepSiegeArenaRow(kArenaCastleMapRow,1)==1 &&
		StepSiegeArenaRow(1,1)==7 && StepSiegeArenaRow(7,-1)==1);

	constexpr int StepArenaMode(int mode, int step) {
		return (mode + step + kArenaModeCount) % kArenaModeCount;
	}
	static_assert(StepArenaMode(0, -1) == kArenaCastleMode &&
		StepArenaMode(1, 1) == kArenaCastleMode && StepArenaMode(kArenaCastleMode, 1) == 0);

	struct ArenaMenuState {
		bool current = false;
		bool battleActive = false;
		bool castleActive = false;
		bool castleAvailable = false;
		bool busy = false;

		constexpr bool CanStartCastle(bool restart) const {
			return current && !busy && castleAvailable && (restart ? castleActive : !battleActive);
		}
	};
	static_assert(!ArenaMenuState{}.CanStartCastle(false));
	static_assert(!ArenaMenuState{true, false, false, false, false}.CanStartCastle(false));
	static_assert(!ArenaMenuState{true, false, false, true, true}.CanStartCastle(false));
	static_assert(ArenaMenuState{true, false, false, true, false}.CanStartCastle(false));
	static_assert(!ArenaMenuState{true, true, false, true, false}.CanStartCastle(true));
	static_assert(ArenaMenuState{true, true, true, true, false}.CanStartCastle(true));

	ArenaMenuState ReadArenaMenuState(const GameUiFocusContext& opened, const GameUiFocusContext& live) {
		// While an open panel captures input, a target and its capability can disappear.
		// Only the host's current observation for this same node can grant launch.
		const bool current = live.isekaiActive && live.arena && live.arenaNodeId == opened.arenaNodeId &&
			live.actor.IsValid() && live.actor.id == opened.actor.id && live.actor.generation == opened.actor.generation &&
			live.target.id == opened.target.id && live.target.generation == opened.target.generation;
		return {current, current && live.arenaBattleActive,
			current && live.arenaBattleActive && live.arenaBattleMode == kArenaCastleMode,
			current && live.arenaCastleAvailable, current && live.arenaBattleCommandsBlocked};
	}
