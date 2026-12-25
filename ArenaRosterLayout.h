#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

// Stable indices in the formal arena request and its two player-owned drafts.
enum class GameplayArenaRosterArchetype : uint8_t {
	Goblin, Bandit, Slime, Guard, Ranger, Arcanist,
	OrcGreatsword, HalflingVanguard, FoxfolkRanger,
	AxeWarden, FrostInvoker, ReedPriest, Husk, Woodcutter, LevyBow, Count
};
inline constexpr size_t kGameplayArenaRosterArchetypeCount =
	static_cast<size_t>(GameplayArenaRosterArchetype::Count);

namespace isekai::arena {
inline constexpr size_t regularCount = static_cast<size_t>(GameplayArenaRosterArchetype::OrcGreatsword);
inline constexpr size_t frontierOffset = static_cast<size_t>(GameplayArenaRosterArchetype::AxeWarden);
inline constexpr size_t vocationCount = frontierOffset - regularCount;
enum class Page : uint8_t { Troops, Adventurers, Frontier, Count };
inline constexpr size_t Offset(Page page) {
	return page == Page::Frontier ? frontierOffset : page == Page::Adventurers ? regularCount : 0;
}
inline constexpr size_t Rows(Page page) {
	return page == Page::Frontier ? kGameplayArenaRosterArchetypeCount - frontierOffset :
		page == Page::Adventurers ? vocationCount : regularCount;
}
inline constexpr Page NextPage(Page page) {
	return static_cast<Page>((static_cast<unsigned>(page) + 1u) % static_cast<unsigned>(Page::Count));
}
using Counts = std::array<int, kGameplayArenaRosterArchetypeCount>;
inline constexpr int kMaxPerArchetype = 12;
inline constexpr int ClampRosterCount(int count) {
	return count < 0 ? 0 : count > kMaxPerArchetype ? kMaxPerArchetype : count;
}
inline constexpr uint32_t RosterTotal(const Counts& counts) {
	uint32_t total = 0;
	for (const int count : counts) total += static_cast<uint32_t>(ClampRosterCount(count));
	return total;
}
// Roster vectors and observations remain NPC-only. The ordinary encounter
// additionally has a separately owned player on the friendly side.
inline constexpr uint32_t SideHeadcount(uint32_t rosterCount, bool countPlayer) {
	return rosterCount + (countPlayer ? 1u : 0u);
}
inline constexpr bool SupportsRoster(uint32_t allies, uint32_t enemies, bool countPlayer) {
	return enemies > 0 && SideHeadcount(allies, countPlayer) > 0;
}
inline constexpr Counts initialAllies{2, 1, 0, 0, 0, 0, 0, 1, 1, 1, 0, 1, 0, 0, 1};
inline constexpr Counts initialEnemies{2, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
inline constexpr Counts SelectedDraft(const Counts& counts, Page page) {
	Counts active{};
	for (size_t i = Offset(page); i < Offset(page) + Rows(page); ++i) active[i] = counts[i];
	return active;
}
}
