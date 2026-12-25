#pragma once

#include <DirectXMath.h>

namespace IsekaiNorthRoadWatch {
inline constexpr float OriginX = 7760.0f;
inline constexpr float OriginZ = 0.0f;
inline constexpr float HalfExtent = 48.0f;
inline constexpr char Node[] = "NorthRoadWatch";
inline constexpr char Layer[] = "NorthRoadWatchLocalScene";
inline constexpr char DeskEntity[] = "Isekai.NorthRoadWatch.PatrolDesk";
inline constexpr char ArchiveEntity[] = "Isekai.NorthRoadWatch.RoadArchive";
inline constexpr char EnterPortal[] = "Isekai.Portal.EnterNorthRoadWatch";
inline constexpr char LeavePortal[] = "Isekai.Portal.ReturnOverworldFromNorthRoadWatch";

// The mapped switchback between the Sunmarket bend (-12,10) and Snowfall.
inline constexpr DirectX::XMFLOAT2 StrategicPosition{-15.0f, 13.5f};

inline constexpr bool Contains(float x, float z) {
    return x >= OriginX - HalfExtent && x <= OriginX + HalfExtent &&
        z >= OriginZ - HalfExtent && z <= OriginZ + HalfExtent;
}

inline DirectX::XMFLOAT3 World(float x, float y, float z) {
    return {OriginX + x, y, OriginZ + z};
}
}
