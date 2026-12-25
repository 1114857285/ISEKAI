#pragma once

#include "IsekaiSiegeTestMapId.h"
#include "RuntimeEnvironment.h"

namespace IsekaiSiegeTestMaps {
// Launcher preference can highlight a map. It never identifies a mounted visit.
inline Map Preferred() {
	static const auto map=Parse(GetEnvironmentPath(L"DX12_ISEKAI_SIEGE_TEST_MAP"));
	return map;
}
}
