#include "../../ArenaRosterLayout.h"

#include <cstdio>

int main() {
	using namespace isekai::arena;
	int checks = 0;
	int failures = 0;
	const auto check = [&](bool passed, const char* label) {
		++checks;
		if (passed) return;
		++failures;
		std::fprintf(stderr, "FAILED: %s\n", label);
	};
	Counts solo{};
	Counts opponents{};
	opponents[static_cast<size_t>(GameplayArenaRosterArchetype::Bandit)] = 1;
	const auto alliedNpc = RosterTotal(solo);
	const auto enemyNpc = RosterTotal(opponents);
	check(alliedNpc == 0 && enemyNpc == 1, "spawn vectors contain no player entry");
	check(SupportsRoster(alliedNpc, enemyNpc, true), "ordinary solo versus one can launch");
	check(SupportsRoster(alliedNpc, 12, true), "ordinary solo can face a configured group");
	check(!SupportsRoster(alliedNpc, 0, true), "no empty solo round");
	check(!SupportsRoster(2, 0, true), "no empty enemy side in ordinary group play");
	check(!SupportsRoster(alliedNpc, enemyNpc, false), "legion, companion and the roster lab still require an NPC ally");
	check(SupportsRoster(3, enemyNpc, false), "existing NPC rosters remain legal without counting player");
	check(SupportsRoster(3, enemyNpc, true), "existing ordinary group rosters remain legal");
	check(SideHeadcount(alliedNpc, true) == 1, "solo active or retreat count is 1/1");
	check(SideHeadcount(alliedNpc, false) == 0, "solo defeated count is 0/1");
	check(SideHeadcount(3, true) == 4 && SideHeadcount(3, false) == 3, "ordinary group count includes player exactly once");
	check(RosterTotal(SelectedDraft(initialAllies, Page::Troops)) == 3 &&
		RosterTotal(SelectedDraft(initialEnemies, Page::Troops)) == 3, "existing initial troop counts stay unchanged");
	check(RosterTotal(SelectedDraft(opponents, Page::Adventurers)) == 0, "other page counts never populate selected roster");
	opponents[0] = -1;
	opponents[1] = 100;
	check(RosterTotal(opponents) == 12, "menu and engine use the same per-unit bounds");
	std::printf("Arena roster policy: %d/%d checks passed.\n", checks - failures, checks);
	return failures ? 1 : 0;
}
