#pragma once

#include "EcsWorld.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

// Opt-in observer for the original legion v4. It never writes an ECS
// component, changes the stream, re-runs a query, or consumes GPU state.
namespace LegionNativePoseWitness {
constexpr unsigned MaxFixedSteps = 12;
constexpr unsigned MaxActors = 4096;
constexpr unsigned MaxEntityId = 65536;
constexpr unsigned MaxSamplesPerPhase = 16;
constexpr unsigned InvalidIndex = UINT32_MAX;

inline bool Finite(const DirectX::XMFLOAT3& v) {
	return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

inline unsigned Axes(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	return (a.x != b.x ? 1u : 0u) | (a.y != b.y ? 2u : 0u) | (a.z != b.z ? 4u : 0u);
}

class Witness {
public:
	bool BeginFrame(uint64_t frame, uint64_t visit) {
		if (!frame || !visit) return false;
		if (visit != visit_) step_ = 0;
		if (visit != visit_ || (frame_ && frame != frame_ + 1u)) {
			rows_.clear();
			index_.clear();
			world_ = nullptr;
			worldEpoch_ = 0;
		}
		frame_ = frame;
		visit_ = visit;
		phase_ = nullptr;
		phases_.clear();
		motorComparisons_ = motorChanged_ = nativeChanged_ = preludeCompared_ = motorSamples_ = duplicates_ = omissions_ = 0;
		return step_ < MaxFixedSteps;
	}

	bool BeginFixedStep(const EcsWorld& world) {
		const auto epoch = world.GetWorldLifetimeEpoch();
		if (world_ && (world_ != &world || worldEpoch_ != epoch)) {
			rows_.clear();
			index_.clear();
			step_ = 0;
		}
		world_ = &world;
		worldEpoch_ = epoch;
		phase_ = nullptr;
		if (step_ >= MaxFixedSteps) return false;
		++step_;
		Inspect(world, "fixed_begin");
		return true;
	}

	bool Matches(const EcsWorld& world) const {
		return world_ == &world && worldEpoch_ == world.GetWorldLifetimeEpoch() && step_ && step_ <= MaxFixedSteps;
	}

	void SetPhase(const char* phase) { phase_ = phase; }
	const char* CurrentPhase() const { return phase_; }

	void ObserveDirty(EcsEntity actor, const DirectX::XMFLOAT3& next) {
		if (!phase_) return;
		if (Row* row = Find(actor)) Observe(*row, next, phase_, "dirty_write");
	}

	// The motor's traceBefore is already after this ground probe. Preserve
	// the pre-probe position so the next-input comparison uses the actual
	// start of the same envelope as v4, and report both axes independently.
	void GroundPreludeBegin(EcsEntity actor, const DirectX::XMFLOAT3& before) {
		Row* row = GetOrCreate(actor);
		if (!row) return;
		Observe(*row, before, "ground_prelude_input", "phase_boundary");
		row->preludeInput = before;
		row->preludeStep = step_;
		row->preludeComplete = false;
	}
	void GroundPreludeEnd(EcsEntity actor, const DirectX::XMFLOAT3& after) {
		Row* row = Find(actor);
		if (!row || row->preludeStep != step_) return;
		Observe(*row, after, "native_ground_prelude", "phase_boundary");
		row->preludeOutput = after;
		row->preludeComplete = Finite(row->preludeInput) && Finite(after);
	}

	void Inspect(const EcsWorld& world, const char* phase) {
		if (!phase || rows_.empty()) return;
		Phase& stats = GetPhase(phase);
		for (Row& row : rows_) {
			if (!Watchable(row)) continue;
			const auto* transform = world.IsAlive(row.actor) ? world.GetTransform(row.actor) : nullptr;
			if (!transform) { ++stats.missing; continue; }
			++stats.checked;
			Observe(row, transform->position, phase, "phase_boundary");
		}
	}

	void MotorInput(EcsEntity actor, const DirectX::XMFLOAT3& position) {
		Row* row = GetOrCreate(actor);
		if (!row) return;
		if (row->lastInputStep == step_) {
			// Do not infer a consecutive-step transition from two calls in one step.
			++duplicates_;
		} else if (row->motorStep + 1 == step_ && row->outputValid && Finite(position)) {
			Observe(*row, position, "motor_input", "motor_input");
			++motorComparisons_;
			const bool pairedPrelude = row->preludeStep == step_ && row->preludeComplete && !Axes(row->preludeOutput, position);
			if (pairedPrelude) ++preludeCompared_;
			const auto& nativeStart = pairedPrelude ? row->preludeInput : position;
			const unsigned motorMask = Axes(row->motorOutput, position);
			const unsigned nativeMask = Axes(row->motorOutput, nativeStart);
			if (motorMask) ++motorChanged_;
			if (nativeMask) ++nativeChanged_;
			if (motorMask || nativeMask) {
				if (motorSamples_++ < MaxSamplesPerPhase) {
					const auto& a = row->motorOutput;
					std::printf("[LegionNativeMotorDelta] frame=%llu visit=%llu step=%u entity=%u:%u prevFrame=%llu prevStep=%u firstPhase=%s firstSource=%s firstStep=%u axes=0x%x motorAxes=0x%x prelude=%u prev=(%.9g,%.9g,%.9g) input=(%.9g,%.9g,%.9g) motorInput=(%.9g,%.9g,%.9g)\n",
						static_cast<unsigned long long>(frame_), static_cast<unsigned long long>(visit_), step_, actor.id, actor.generation,
						static_cast<unsigned long long>(row->motorFrame), row->motorStep,
						row->firstPhase ? row->firstPhase : "unattributed", row->firstSource ? row->firstSource : "none",
						row->firstStep, nativeMask, motorMask, pairedPrelude ? 1u : 0u, a.x, a.y, a.z,
						nativeStart.x, nativeStart.y, nativeStart.z, position.x, position.y, position.z);
				}
			}
		}
		row->lastInputStep = step_;
		row->inMotor = true; // Its own writes are the next motor output, not external writes.
	}

	void MotorOutput(EcsEntity actor, const DirectX::XMFLOAT3& position) {
		Row* row = Find(actor);
		if (!row || !row->inMotor || row->lastInputStep != step_) return;
		row->inMotor = false;
		row->motorStep = step_;
		row->motorFrame = frame_;
		row->motorOutput = row->last = position;
		row->firstPhase = row->firstSource = nullptr;
		row->firstStep = 0;
		row->outputValid = Finite(position);
	}

	void EndFrame(const EcsWorld& world) {
		if (!Matches(world)) return;
		Inspect(world, "frame_end");
		for (const Phase& p : phases_) {
			if (!p.checked && !p.changed && !p.invalid && !p.missing) continue;
			std::printf("[LegionNativePosePhase] frame=%llu visit=%llu step=%u phase=%s checked=%u changed=%u first=%u dirty=%u boundary=%u invalid=%u missing=%u\n",
				static_cast<unsigned long long>(frame_), static_cast<unsigned long long>(visit_), step_, p.name, p.checked, p.changed, p.first, p.dirty,
				p.changed - p.dirty, p.invalid, p.missing);
		}
		std::printf("[LegionNativePoseFrame] frame=%llu visit=%llu step=%u tracked=%zu compared=%u changed=%u motorChanged=%u preludes=%u repeats=%u omitted=%u\n",
			static_cast<unsigned long long>(frame_), static_cast<unsigned long long>(visit_), step_, rows_.size(), motorComparisons_, nativeChanged_, motorChanged_,
			preludeCompared_, duplicates_, omissions_);
		phase_ = nullptr;
	}

private:
	struct Row {
		EcsEntity actor{};
		DirectX::XMFLOAT3 motorOutput{}, last{}, preludeInput{}, preludeOutput{};
		uint64_t motorFrame = 0;
		unsigned motorStep = 0, lastInputStep = 0, firstStep = 0, preludeStep = 0;
		const char* firstPhase = nullptr;
		const char* firstSource = nullptr;
		bool inMotor = false, outputValid = false, preludeComplete = false;
	};
	struct Phase {
		const char* name = nullptr;
		unsigned checked = 0, changed = 0, first = 0, dirty = 0, invalid = 0, missing = 0;
	};

	bool Watchable(const Row& row) const {
		return !row.inMotor && row.outputValid && row.motorStep && row.motorStep + 1 >= step_;
	}

	Row* Find(EcsEntity actor) {
		if (!actor.IsValid() || actor.id >= index_.size()) return nullptr;
		const auto index = index_[actor.id];
		if (index == InvalidIndex) return nullptr;
		auto& row = rows_[index];
		return row.actor.generation == actor.generation ? &row : nullptr;
	}

	Row* GetOrCreate(EcsEntity actor) {
		if (Row* row = Find(actor)) return row;
		if (!actor.IsValid() || actor.id >= MaxEntityId) { ++omissions_; return nullptr; }
		if (actor.id >= index_.size()) index_.resize(actor.id + 1, InvalidIndex);
		auto& index = index_[actor.id];
		if (index != InvalidIndex) { // Recycled entity ID must not inherit old motion.
			rows_[index] = Row{actor};
			return &rows_[index];
		}
		if (rows_.size() == MaxActors) { ++omissions_; return nullptr; }
		index = static_cast<unsigned>(rows_.size());
		rows_.push_back(Row{actor});
		return &rows_.back();
	}

	Phase& GetPhase(const char* name) {
		for (auto& p : phases_) if (p.name == name || std::strcmp(p.name, name) == 0) return p;
		phases_.push_back({name});
		return phases_.back();
	}

	void Observe(Row& row, const DirectX::XMFLOAT3& next, const char* phase, const char* source) {
		if (!Watchable(row)) return;
		if (!Finite(next)) { ++GetPhase(phase).invalid; return; }
		const auto before = row.last;
		const unsigned mask = Axes(before, next);
		if (!mask) return;
		row.last = next;
		Phase& stats = GetPhase(phase);
		++stats.changed;
		if (std::strcmp(source, "dirty_write") == 0) ++stats.dirty;
		if (row.firstPhase) return;
		row.firstPhase = phase;
		row.firstSource = source;
		row.firstStep = step_;
		if (stats.first++ >= MaxSamplesPerPhase) return;
		std::printf("[LegionNativePoseFirst] frame=%llu visit=%llu step=%u entity=%u:%u motorFrame=%llu motorStep=%u phase=%s source=%s axes=0x%x before=(%.9g,%.9g,%.9g) after=(%.9g,%.9g,%.9g)\n",
			static_cast<unsigned long long>(frame_), static_cast<unsigned long long>(visit_), step_, row.actor.id, row.actor.generation,
			static_cast<unsigned long long>(row.motorFrame), row.motorStep, phase, source, mask,
			before.x, before.y, before.z, next.x, next.y, next.z);
	}

	const EcsWorld* world_ = nullptr;
	uint64_t worldEpoch_ = 0, frame_ = 0, visit_ = 0;
	unsigned step_ = 0, motorComparisons_ = 0, motorChanged_ = 0, nativeChanged_ = 0, preludeCompared_ = 0;
	unsigned motorSamples_ = 0, duplicates_ = 0, omissions_ = 0;
	const char* phase_ = nullptr;
	std::vector<unsigned> index_;
	std::vector<Row> rows_;
	std::vector<Phase> phases_;
};

// No construction or memory access on the ordinary path beyond the nullable
// flag. All phase names supplied by the scheduler/Scene are static strings.
inline Witness* active = nullptr;
inline void BeginFrame(uint64_t frame, uint64_t visit) {
	active = nullptr;
	if (!frame || !visit) return;
	static Witness witness;
	if (witness.BeginFrame(frame, visit)) active = &witness;
}
inline void BeginFixedStep(const EcsWorld& world) {
	if (active && !active->BeginFixedStep(world)) active = nullptr;
}
inline Witness* For(const EcsWorld& world) { return active && active->Matches(world) ? active : nullptr; }
inline void SetPhase(const EcsWorld& world, const char* phase) { if (auto* w = For(world)) w->SetPhase(phase); }
inline void Inspect(const EcsWorld& world, const char* phase) { if (auto* w = For(world)) w->Inspect(world, phase); }
inline void EndFrame(const EcsWorld& world) {
	if (auto* w = For(world)) w->EndFrame(world);
	active = nullptr;
}
}
