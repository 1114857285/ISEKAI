#pragma once

#include "LegionResidentProjectileWorldAbi.h"

#include <vector>

namespace LegionResidentProjectileCapture {
inline constexpr std::uint32_t ProjectilePhase = 1;
// The opt-in shadow witness does not determine the actual number of gameplay
// projectiles. Capacity misses are reported rather than called parity.
inline constexpr std::uint32_t MaxFlights = 512;

// Comparison-only receipt from the original query. Never bind this struct as
// an input to the solver, as a selector result or as gameplay authority.
struct ShaftExpected {
	std::uint32_t status{}, ownerLo{}, ownerHi{}, role{}, shape{};
	float meters{}, position[3]{}, normal[3]{}, travelMeters{};
};

struct Batch {
	std::uint64_t visit{}, step{};
	const void* world{};
	LegionResidentProjectileWorldAbi::Catalog catalog{};
	LegionResidentProjectileWorldAbi::Terrain terrain{};
	std::vector<LegionResidentProjectileWorldAbi::Body> bodies;
	std::vector<LegionResidentProjectileBodyAbi::Segment> segments;
	std::vector<ShaftExpected> shaftExpected;
	std::uint32_t skippedUnsupported{}, droppedCapacity{};
};

enum class Status {
	Absent, Collecting, Ready, NoEligibleFlights, SnapshotUnavailable, DuplicateInvocation, WorldChanged,
};

// One owner thread, one native projectile stage, one known visit/step/world.
// Nothing is authoritative here. All data is fenced by the caller's frame
// admission plus the immutable geometry publication used by that same stage.
class Capture {
public:
	bool Begin(const void* world, std::uint64_t visit, std::uint64_t step) {
		if (!world || !visit || !step) return false;
		if (batch_.visit == visit && batch_.step == step) {
			status_ = Status::DuplicateInvocation;
			return false;
		}
		batch_.visit = visit;
		batch_.step = step;
		batch_.world = world;
		batch_.catalog = {};
		batch_.terrain = {};
		batch_.bodies.clear();
		batch_.segments.clear();
		batch_.shaftExpected.clear();
		batch_.skippedUnsupported = batch_.droppedCapacity = 0u;
		status_ = Status::Collecting;
		return true;
	}
	void SkipUnsupported() { if (status_ == Status::Collecting) ++batch_.skippedUnsupported; }

	template<class Export>
	Batch* PrepareFlight(Export&& exportWorld) {
		if (status_ != Status::Collecting) return nullptr;
		if (batch_.segments.size() >= MaxFlights) {
			++batch_.droppedCapacity;
			return nullptr;
		}
		if (!batch_.catalog.revision) {
			if (!exportWorld(batch_.bodies, batch_.terrain, batch_.catalog) ||
				!batch_.catalog.revision || batch_.catalog.complete != 1u ||
				batch_.bodies.size() != batch_.catalog.bodyCount) {
				status_ = Status::SnapshotUnavailable;
				return nullptr;
			}
			batch_.segments.reserve(MaxFlights);
			batch_.shaftExpected.reserve(MaxFlights);
		}
		return &batch_;
	}

	void Append(const LegionResidentProjectileBodyAbi::Segment& flight, const ShaftExpected& expected) {
		if (status_ != Status::Collecting || batch_.segments.size() >= MaxFlights) return;
		batch_.segments.push_back(flight);
		batch_.shaftExpected.push_back(expected);
	}

	void Seal(std::uint32_t currentRevision) {
		if (status_ != Status::Collecting) return;
		status_ = batch_.segments.empty() ? Status::NoEligibleFlights :
			currentRevision == batch_.catalog.revision ? Status::Ready : Status::WorldChanged;
	}

	Status StatusForStep(std::uint64_t visit, std::uint64_t step) const {
		return visit && step && batch_.visit == visit && batch_.step == step ? status_ : Status::Absent;
	}
	const Batch* ForStep(std::uint64_t visit, std::uint64_t step) const {
		return StatusForStep(visit, step) == Status::Ready ? &batch_ : nullptr;
	}
private:
	Batch batch_;
	Status status_ = Status::Absent;
};

inline Capture& GetCapture() {
	static Capture capture;
	return capture;
}
}
