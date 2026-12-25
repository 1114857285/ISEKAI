#pragma once

#include "LegionResidentProjectileBodyAbi.h"

#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace LegionResidentProjectileGuardAbi {
using LegionResidentProjectileBodyAbi::Key;

// Actual guard geometry and pose provenance, not the CPU's hit or access
// result. Copy the native inverse matrix row-major from XMStoreFloat4x4.
// GPU maps the supplied resident root back to capturedRoot by translation;
// source pose/orientation/range and ordering remain immutable for this phase.
struct Plate {
	Key key;
	float worldToSocket[4][4];
	float capturedRoot[3]; std::uint32_t flags;
	float facingXZ[2], incomingXZ[2];
	float scale, facingLength, incomingLength; std::uint32_t shape;
	std::uint32_t actorEntity, actorGeneration, actorRevision, actorOrdinal;
	std::uint32_t flightOrdinal, segmentRevision, sourceOrdinal, coverSourceOwner;
};

enum : std::uint32_t {
	PlateReady = 1u,
	Standard = 0u, Timber = 1u,
	Unavailable = 0u, Miss = 1u, Hit = 2u,
	CoverDenied = 0xffffffffu,
};

// facingLength and incomingLength are std::hypot of the supplied planar
// vectors; copying those input lengths avoids changing the native library's
// normalization at its cone boundary. Never copy the native decision or t.
// coverSourceOwner is the native LOS filter: 0 means no excluded source
// owner, CoverDenied means its current deployment explicitly forbids access.
static_assert(sizeof(Plate) == 176 && std::is_trivially_copyable_v<Plate> && std::is_standard_layout_v<Plate>);
static_assert(offsetof(Plate, worldToSocket) == 32 && offsetof(Plate, capturedRoot) == 96 &&
	offsetof(Plate, facingXZ) == 112 && offsetof(Plate, incomingXZ) == 120 && offsetof(Plate, scale) == 128 &&
	offsetof(Plate, actorEntity) == 144 && offsetof(Plate, flightOrdinal) == 160 && offsetof(Plate, coverSourceOwner) == 172);
}
