#pragma once

#include "IsekaiSiegeTestMaps.h"

namespace IsekaiSiegeTestMaps {
// A launcher preference chooses a card only. Diagnostics that change the
// roster or outcome must check the map actually selected in the arena.
inline constexpr bool AllowsCloudbreakDrill(Map mounted, bool campaignWrites, bool bridgeEnabled) {
	return mounted==Map::Original && !campaignWrites && !bridgeEnabled;
}
}
