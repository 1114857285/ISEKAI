#pragma once

#include "LegionResidentMotion.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

namespace LegionResidentMotion {
// Only used by the isolated, visible shadow audit. Every publication carries
// one exact simulated step. Mixed/repeated actor rows are not draw inputs.
class Capture {
public:
	static constexpr uint32_t NotFound = UINT32_MAX;
	enum class PoseBindCause : uint32_t {
		Bound, WrongSource, UntrackedActor, NoCurrentMotor, BodyWithoutMotor,
		LifeChanged, BodyLinkMissing, NativeRootChanged, NativeRootBitDifference, Count
	};
	struct PoseBinding {
		uint32_t motionIndex{NotFound}, residentIndex{NotFound};
		PoseBindCause cause{PoseBindCause::WrongSource};
	};
	struct StationaryActionStartWitness {
		uint64_t visit{}, step{};
		uint32_t epoch{}, entity{}, generation{}, life{NotFound};
		float root[3]{};
	};
	void TrackVisit(uint64_t visit) {
		if (visit_ == visit) return;
		visit_ = visit;
		step_ = 0;
		++residentEpoch_;
		identities_.clear();
		lifecyclePending_.clear();
		rosterGenerations_.clear();
		airbornePending_.clear();
		groundVelocityCancels_.clear();
		stationaryActionStartsLogged_ = 0;
		hardBodyTraceClaimed_ = false;
	}
	// Called once at the authorized encounter spawn callback, before anyone
	// advances. A later physics visit may adopt this exact roster, not rescan
	// moved actors and pretend it was their spawn boundary.
	bool StageSpawnRoster(uint32_t encounter, std::vector<SpawnActor> actors) {
		stagedRoster_.clear();
		stagedEncounter_ = 0;
		if (!encounter || actors.empty() || actors.size() > MaxResidentActors) return false;
		std::sort(actors.begin(), actors.end(), [](const auto& a, const auto& b) { return a.entity < b.entity; });
		for (uint32_t i = 0; i < actors.size(); ++i)
			if (!ValidSpawn(actors[i]) || (i && actors[i-1].entity == actors[i].entity)) return false;
		stagedRoster_ = std::move(actors);
		stagedEncounter_ = encounter;
		return true;
	}
	bool AdoptSpawnRoster(uint64_t visit, uint32_t encounter) {
		if (!visit || visit != visit_ || !encounter || encounter != stagedEncounter_) return false;
		// Same PhysicsWorld can host a restarted encounter; its old rows cannot
		// be reused even if an ECS id or archive party id is identical.
		++residentEpoch_;
		identities_.clear();
		lifecyclePending_.clear();
		rosterGenerations_.clear();
		airbornePending_.clear();
		groundVelocityCancels_.clear();
		stationaryActionStartsLogged_ = 0;
		hardBodyTraceClaimed_ = false;
		for (const auto& actor : stagedRoster_) {
			const auto slot = static_cast<uint32_t>(identities_.size());
			identities_.emplace(actor.entity, std::pair{slot, 0u});
			rosterGenerations_.emplace(actor.entity, actor.generation);
			QueueLifecycle(actor, slot, 0u, LifecycleSpawn);
		}
		stagedRoster_.clear();
		stagedEncounter_ = 0;
		return true;
	}
	bool QueueRevivedRoot(uint64_t visit, const SpawnActor& actor) {
		if (!visit || visit != visit_ || !ValidSpawn(actor)) return false;
		const auto i = identities_.find(actor.entity);
		if (i == identities_.end() || !i->second.second || i->second.second == UINT32_MAX) return false;
		QueueLifecycle(actor, i->second.first, i->second.second, LifecycleRevival);
		return true;
	}
	bool RecordMedicalRevive(const SpawnActor& actor) {
		if (!Active() || !ValidSpawn(actor)) return false;
		const auto origin = rosterGenerations_.find(actor.entity);
		const auto life = identities_.find(actor.entity);
		if (origin == rosterGenerations_.end() || origin->second != actor.generation ||
			life == identities_.end() || life->second.second >= UINT32_MAX - 1u) return false;
		++life->second.second;
		// Native medical revival occurs inside the step, after its starting
		// capsule list. Invalidate all old-life rows now; only the next step
		// may consume this real root (never backdate it to the swept start).
		QueueLifecycle(actor, life->second.first, life->second.second, LifecycleMedicalRevival, WitnessSourceStep());
		return true;
	}
	void BuildLifecycleBatch(uint64_t visit, uint64_t sourceStep, uint32_t epoch, std::vector<LifecycleSeed>& rows) const {
		rows.clear();
		if (visit != visit_ || !visit || epoch != residentEpoch_ || sourceStep != step_ || !sealed_) return;
		for (const auto& [id, row] : lifecyclePending_) {
			const uint64_t boundary = (static_cast<uint64_t>(row.stepHi) << 32) | row.stepLo;
			const auto current = identities_.find(id);
			if (boundary < sourceStep && current != identities_.end() && current->second.second == row.life)
				rows.push_back(row);
		}
		std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return a.residentIndex < b.residentIndex; });
	}
	void AckLifecycleBatch(uint64_t visit, uint32_t epoch, const std::vector<LifecycleSeed>& rows) {
		if (visit != visit_ || !visit || epoch != residentEpoch_) return;
		for (const auto& row : rows) {
			const auto current = lifecyclePending_.find(row.entity);
			if (current != lifecyclePending_.end() &&
				std::memcmp(&current->second, &row, sizeof(row)) == 0) lifecyclePending_.erase(current);
		}
	}
	void BeginFrame(bool sample, uint64_t exactBodyTraceSourceStep = 0) {
		sample_ = sample && visit_ != 0;
		for (auto it = airbornePending_.begin(); it != airbornePending_.end();) {
			if (it->second.source < step_) it = airbornePending_.erase(it);
			else ++it;
		}
		exactBodyTraceSourceStep_ = exactBodyTraceSourceStep;
		bodies_.clear(); requests_.clear(); index_.clear(); bodySolve_.clear();
		groundVelocityCancels_.clear();
		world_ = nullptr; admitted_ = sealed_ = false; steps_ = commits_ = 0;
		traceHardBodyBatch_ = false;
	}
	void CommitWorldStep(uint64_t visit) {
		if (!visit_ || visit_ != visit) return;
		++step_;
		if (sample_) ++commits_;
	}
	// Capacity battles can revive a corpse at its formation slot without
	// replacing the ECS Entity. Break this identity before it acts again.
	void EndActorLife(uint64_t visit, uint32_t id) {
		if (!visit_ || visit_ != visit) return;
		const auto it = identities_.find(id);
		if (it != identities_.end() && it->second.second < UINT32_MAX) ++it->second.second;
	}
	std::vector<MotionBody>* PrepareWorld(const void* world) {
		if (!sample_ || steps_ || sealed_) return nullptr;
		world_ = world;
		admitted_ = false;
		return &bodies_;
	}
	void AcceptWorld(bool backed) { admitted_ = backed; }
	void BeginStep(const void* world) {
		if (!sample_) return;
		if (++steps_ != 1 || world != world_) admitted_ = false;
		if (admitted_) requests_.reserve(2048);
	}
	bool Active() const { return admitted_ && !sealed_; }
	bool TraceThisHardBodyBatch() const {
		return Active() && CanTraceHardBodyBatch(WitnessSourceStep());
	}
	uint64_t ExactBodyTraceSourceStep() const { return exactBodyTraceSourceStep_; }
	uint64_t WitnessVisit() const { return visit_; }
	uint64_t WitnessSourceStep() const { return step_ + 1; }
	std::vector<BodySolveRow>* PrepareBodySolve(size_t count) {
		if (!Active() || count < 2 || count > MaxHardBodyActors) return nullptr;
		bodySolve_.clear();
		bodySolve_.reserve(count);
		return &bodySolve_;
	}
	void RecordAirborneImpulse(uint32_t entity, uint32_t generation, const AirborneImpact& impact) {
		if (!Active()) return;
		const auto origin = rosterGenerations_.find(entity);
		const auto identity = identities_.find(entity);
		if (origin == rosterGenerations_.end() || origin->second != generation ||
			identity == identities_.end() || identity->second.second == UINT32_MAX ||
			(impact.sources != ImpactMelee && impact.sources != ImpactProjectile) ||
			!std::isfinite(impact.duration) || !(impact.duration > 0.0f) ||
			!std::isfinite(impact.kick[0]) || !std::isfinite(impact.kick[1]) || !std::isfinite(impact.kick[2])) return;
		const auto source = WitnessSourceStep();
		const auto old = airbornePending_.find(entity);
		if (old != airbornePending_.end() && old->second.source == source &&
			old->second.generation == generation && old->second.life == identity->second.second) {
			AccumulateAirborneImpact(old->second, impact);
			return;
		}
		AirborneEvent event{};
		event.source = source;
		event.generation = generation;
		event.life = identity->second.second;
		AccumulateAirborneImpact(event, impact);
		airbornePending_.insert_or_assign(entity, event);
	}
	void RecordGroundVelocityCancel(uint32_t entity, uint32_t generation) {
		if (!Active()) return;
		const auto origin = rosterGenerations_.find(entity);
		const auto identity = identities_.find(entity);
		if (origin == rosterGenerations_.end() || origin->second != generation ||
			identity == identities_.end() || identity->second.second == UINT32_MAX) return;
		groundVelocityCancels_.insert_or_assign(Key(entity, generation), identity->second.second);
	}
	// Only the native action-start branch can supply this witnessed no-op.
	// No generic binding fallback, velocity, or continuation success bit.
	StationaryActionStartWitness ObserveStationaryActionStart(const SpawnActor& actor) const {
		if (!Active() || steps_ != 1u || !ValidSpawn(actor)) return {};
		const auto origin = rosterGenerations_.find(actor.entity);
		const auto identity = identities_.find(actor.entity);
		if (origin == rosterGenerations_.end() || origin->second != actor.generation ||
			identity == identities_.end() || identity->second.second == NotFound) return {};
		return {visit_, WitnessSourceStep(), residentEpoch_, actor.entity, actor.generation, identity->second.second,
			{actor.root[0], actor.root[1], actor.root[2]}};
	}
	bool AppendStationaryActionStart(const StationaryActionStartWitness& before, const SpawnActor& after) {
		if (!Active() || steps_ != 1u || !before.visit || before.visit != visit_ || before.step != WitnessSourceStep() ||
			before.epoch != residentEpoch_ || before.entity != after.entity || before.generation != after.generation ||
			!ValidSpawn(after) || std::memcmp(before.root, after.root, sizeof(before.root)) != 0) return false;
		const auto origin = rosterGenerations_.find(after.entity);
		const auto identity = identities_.find(after.entity);
		if (origin == rosterGenerations_.end() || origin->second != after.generation ||
			identity == identities_.end() || before.life == NotFound || before.life != identity->second.second ||
			std::any_of(requests_.begin(), requests_.end(), [&](const auto& row) {
				return row.residentIndex == identity->second.first;
			})) return false;
		MotionRequest carry{};
		carry.entity = after.entity;
		carry.generation = after.generation;
		carry.flags = StationaryActionHold;
		std::memcpy(carry.root, before.root, sizeof(carry.root));
		std::memcpy(carry.reference, after.root, sizeof(carry.reference));
		const auto count = requests_.size();
		Append(carry); // Already tracked; still applies same-step medical ownership and capacity.
		return Active() && requests_.size() == count + 1u;
	}
	bool ClaimStationaryActionStartWitnessLog() {
		if (!Active() || steps_ != 1u || stationaryActionStartsLogged_ >= 32u) return false;
		++stationaryActionStartsLogged_;
		return true;
	}
	void AppendAirborne(uint32_t entity, uint32_t generation, const AirbornePoseWitness& sample) {
		if (!Active()) return;
		const auto origin = rosterGenerations_.find(entity);
		const auto identity = identities_.find(entity);
		if (origin == rosterGenerations_.end() || origin->second != generation ||
			identity == identities_.end() || identity->second.second == UINT32_MAX) return;
		MotionRequest row{};
		row.entity = entity;
		row.generation = generation;
		row.flags = AirborneMotion | (sample.groundingEnabled ? AirborneGrounding : 0u) |
			((sample.disposition & 15u) << AirborneDispositionShift);
		std::memcpy(row.root, sample.before, sizeof(row.root));
		std::memcpy(row.reference, sample.reference, sizeof(row.reference));
		// Tagged union within the existing stride. Ground-only fields do
		// not carry the native pose or ground result into the solver.
		const auto impulse = airbornePending_.find(entity);
		if (impulse != airbornePending_.end() && impulse->second.source == step_ &&
			impulse->second.generation == generation && impulse->second.life == identity->second.second) {
			const auto& event = impulse->second;
			const auto& initial = event.combined;
			row.flags |= AirborneImpulse;
			if (initial.startsFlight) row.flags |= AirborneNewFlight;
			std::memcpy(row.center, initial.kick, sizeof(row.center));
			row.probeUp = initial.duration;
			// A rejected or unstamped device projectile still has a separate
			// native-source diagnostic. The device path uses its own projectile
			// event, plus only the part of the melee prefix not overwritten:
			// vertical max and elapsed-time budget max, never native XZ.
			if (event.unsupportedOrder) row.flags |= AirborneUnsupportedKickOrder;
			else if (initial.sources & ImpactProjectile) {
				row.flags |= AirborneProjectileKick;
				if (initial.sources & ImpactMelee) {
					row.flags |= AirborneMeleePrefix;
					row.move[0] = event.melee.kick[1];
					row.move[1] = event.melee.duration;
				}
				row.velocity.before[0] = event.projectile.kick[0];
				row.velocity.before[1] = event.projectile.kick[1];
				row.velocity.direction[0] = event.projectile.kick[2];
				row.velocity.direction[1] = event.projectile.duration;
			}
		}
		row.probeDown = sample.probePhase;
		row.offsetY = sample.groundOffset;
		row.snapUp = sample.drag;
		row.minNormalY = sample.minNormalY;
		row.velocity.dt = sample.dt;
		std::memcpy(row.half, sample.after.velocity, sizeof(row.half));
		row.snapDown = sample.after.groundY;
		row.centerOffsetY = sample.after.airTime;
		row.velocity.travelLimit = sample.after.remaining;
		Append(row);
	}
	void Append(MotionRequest request) {
		if (!Active()) return;
		const auto birth = lifecyclePending_.find(request.entity);
		if (birth != lifecyclePending_.end() && birth->second.reason == LifecycleMedicalRevival &&
			birth->second.generation == request.generation &&
			((static_cast<uint64_t>(birth->second.stepHi) << 32) | birth->second.stepLo) == WitnessSourceStep()) return;
		auto it = identities_.find(request.entity);
		if (it == identities_.end() && identities_.size() < MaxResidentActors) {
			const auto offset = static_cast<uint32_t>(identities_.size());
			it = identities_.emplace(request.entity, std::pair{offset, 0u}).first;
		}
		if (it == identities_.end() || it->second.second == UINT32_MAX || requests_.size() == MaxResidentActors) {
			admitted_ = false;
			return;
		}
		request.residentIndex = it->second.first;
		request.life = it->second.second;
		if ((request.flags & IntegrateGroundVelocity) && !(request.flags & (PrescribedGroundReaction | AirborneMotion))) {
			const auto cancel = groundVelocityCancels_.find(Key(request.entity, request.generation));
			if (cancel != groundVelocityCancels_.end() && cancel->second == request.life) {
				request.flags |= CancelGroundVelocity;
				groundVelocityCancels_.erase(cancel);
			}
		}
		requests_.push_back(request);
	}
	void Seal() {
		sealed_ = true;
		if (!admitted_ || steps_ != 1 || commits_ != 1 || requests_.empty()) return;
		requests_.erase(std::remove_if(requests_.begin(), requests_.end(), [&](const auto& row) {
			const auto current = identities_.find(row.entity);
			return current == identities_.end() || row.life != current->second.second;
		}), requests_.end());
		index_.reserve(requests_.size());
		std::bitset<MaxResidentActors> written;
		for (uint32_t i = 0; i < requests_.size(); ++i) {
			const auto slot = requests_[i].residentIndex;
			// No two threads within a dispatch may write the same state slot,
			// even if the ECS generation changed mid-sample.
			if (written[slot]) { index_.clear(); return; }
			written[slot] = true;
			index_.emplace_back(Key(requests_[i].entity, requests_[i].generation), i);
		}
		std::sort(index_.begin(), index_.end());
		// A capsule can receive a correction without ever running locomotion.
		// Only exact, attested non-movement in the actual start/end pair may
		// request a device hold. It still cannot seed a missing GPU actor.
		std::vector<std::pair<uint64_t, uint32_t>> passive;
		for (auto& row : bodySolve_) {
			auto index = FindByIdentity(row.entity, row.generation);
			if (index == NotFound) {
				const auto identity = identities_.find(row.entity);
				const auto birth = lifecyclePending_.find(row.entity);
				if (identity == identities_.end() || written[identity->second.first] ||
					requests_.size() == MaxResidentActors ||
					(birth != lifecyclePending_.end() && birth->second.reason == LifecycleMedicalRevival &&
						((static_cast<uint64_t>(birth->second.stepHi) << 32) | birth->second.stepLo) == step_) ||
					std::memcmp(row.start, row.end, sizeof(row.start)) != 0) continue;
				MotionRequest carry{};
				std::memcpy(carry.root, row.start, sizeof(carry.root));
				std::memcpy(carry.reference, row.end, sizeof(carry.reference));
				carry.entity = row.entity;
				carry.generation = row.generation;
				carry.flags = BodyPassiveCarry;
				carry.residentIndex = identity->second.first;
				carry.life = identity->second.second;
				index = static_cast<uint32_t>(requests_.size());
				requests_.push_back(carry);
				written[carry.residentIndex] = true;
				passive.emplace_back(Key(carry.entity, carry.generation), index);
			}
			const auto& r = requests_[index];
			// Only consume the GPU motor result if it is the producer of
			// this body's exact pre-contact CPU reference.
			if (!(r.flags & AirborneMotion) &&
				row.end[0] == r.reference[0] && row.end[1] == r.reference[1] && row.end[2] == r.reference[2]) {
				row.motionIndex = index;
				row.reserved = r.residentIndex;
			}
		}
		if (!passive.empty()) {
			index_.insert(index_.end(), passive.begin(), passive.end());
			std::sort(index_.begin(), index_.end());
		}
		traceHardBodyBatch_ = CanTraceHardBodyBatch(step_);
		hardBodyTraceClaimed_ = hardBodyTraceClaimed_ || traceHardBodyBatch_;
	}
	uint32_t Find(uint32_t id, uint32_t generation, float x, float y, float z, bool exactBits = false) const {
		return FindPose(id, generation, x, y, z, exactBits, nullptr);
	}
	// Diagnostics only: classify why an actual per-pair witness did not bind
	// without substituting a prior step or another pose. Unlike the renderer's
	// query, this API insists on the just-committed native source identity.
	PoseBinding FindRecordedPoseBinding(uint64_t visit, uint64_t sourceStep, uint32_t id, uint32_t generation,
		const float (&nativeRoot)[3]) const {
		PoseBinding binding;
		if (!sealed_ || !visit || visit != visit_ || !sourceStep || sourceStep != step_ || !Ready()) return binding;
		binding.motionIndex = FindPose(id, generation, nativeRoot[0], nativeRoot[1], nativeRoot[2], true, &binding.cause);
		if (binding.motionIndex != NotFound) binding.residentIndex = requests_[binding.motionIndex].residentIndex;
		return binding;
	}
	View RecordFrame(ID3D12GraphicsCommandList* cmd) const {
		if (index_.empty()) return {};
		return Record(cmd, requests_.data(), static_cast<uint32_t>(requests_.size()), bodies_.data(),
			static_cast<uint32_t>(bodies_.size()), step_, visit_, residentEpoch_, bodySolve_.data(),
			static_cast<uint32_t>(bodySolve_.size()), traceHardBodyBatch_);
	}
	bool Ready() const { return !index_.empty(); }
	bool ReadyForVisit(uint64_t visit) const { return visit && visit == visit_ && Ready(); }
private:
	struct AirborneEvent {
		uint64_t source{};
		uint32_t generation{}, life{};
		AirborneImpact combined{{}, 0.0f, false, 0u}, melee{{}, 0.0f, false, 0u}, projectile{{}, 0.0f, false, 0u};
		bool unsupportedOrder{};
	};
	static void FoldKick(AirborneImpact& previous, const AirborneImpact& current) {
		if (!previous.sources) { previous = current; return; }
		previous.kick[0] = current.kick[0];
		previous.kick[1] = (std::max)(previous.kick[1], current.kick[1]);
		previous.kick[2] = current.kick[2];
		previous.duration = (std::max)(previous.duration, current.duration);
		previous.sources |= current.sources;
	}
	static void AccumulateAirborneImpact(AirborneEvent& event, const AirborneImpact& incoming) {
		// All normal melee hooks run before the ordered projectile phase.
		// There is no motion between them, nor a second start of this life.
		if ((incoming.sources == ImpactMelee && (event.combined.sources & ImpactProjectile)) ||
			(incoming.startsFlight && event.combined.sources)) event.unsupportedOrder = true;
		FoldKick(event.combined, incoming);
		FoldKick(incoming.sources == ImpactMelee ? event.melee : event.projectile, incoming);
	}
	bool CanTraceHardBodyBatch(uint64_t sourceStep) const {
		// With no override, retain the first qualifying batch. When sampling a
		// specific native step, a missing batch must not slide to a later step.
		return !hardBodyTraceClaimed_ && bodySolve_.size() >= 2 &&
			(!exactBodyTraceSourceStep_ || exactBodyTraceSourceStep_ == sourceStep);
	}
	static bool ValidSpawn(const SpawnActor& a) {
		return a.entity && a.generation && std::isfinite(a.root[0]) && std::isfinite(a.root[1]) && std::isfinite(a.root[2]);
	}
	void QueueLifecycle(const SpawnActor& a, uint32_t slot, uint32_t life, uint32_t reason) {
		QueueLifecycle(a, slot, life, reason, step_);
	}
	void QueueLifecycle(const SpawnActor& a, uint32_t slot, uint32_t life, uint32_t reason, uint64_t boundary) {
		lifecyclePending_.insert_or_assign(a.entity, LifecycleSeed{
			{a.root[0], a.root[1], a.root[2]}, a.entity, a.generation, slot, life, reason,
			static_cast<uint32_t>(boundary), static_cast<uint32_t>(boundary >> 32u), 0u, 0u});
	}
	uint32_t FindPose(uint32_t id, uint32_t generation, float x, float y, float z, bool exactBits,
		PoseBindCause* cause) const {
		const auto result = [cause](PoseBindCause why, uint32_t index = NotFound) {
			if (cause) *cause = why;
			return index;
		};
		const auto findBody = [this, id] {
			return std::lower_bound(bodySolve_.begin(), bodySolve_.end(), id,
				[](const auto& row, uint32_t entity) { return row.entity < entity; });
		};
		const auto i = FindByIdentity(id, generation);
		if (i == NotFound) {
			if (!cause) return NotFound;
			const auto body = findBody();
			if (body != bodySolve_.end() && body->entity == id && body->generation == generation)
				return result(PoseBindCause::BodyWithoutMotor);
			return result(identities_.find(id) == identities_.end() ? PoseBindCause::UntrackedActor : PoseBindCause::NoCurrentMotor);
		}
		const auto& r = requests_[i];
		const auto identity = identities_.find(id);
		if (identity == identities_.end() || r.life != identity->second.second) return result(PoseBindCause::LifeChanged);
		const auto body = findBody();
		const float* reference = r.reference;
		if (body != bodySolve_.end() && body->entity == id) {
			if (body->generation != generation || body->motionIndex != i) return result(PoseBindCause::BodyLinkMissing);
			reference = body->reference;
		}
		// A later hit or non-replayed action write still wins over the audit.
		if (exactBits) {
			const float witness[3]{x, y, z};
			if (std::memcmp(witness, reference, sizeof(witness)) != 0) {
				if (cause && x == reference[0] && y == reference[1] && z == reference[2])
					return result(PoseBindCause::NativeRootBitDifference);
				return result(PoseBindCause::NativeRootChanged);
			}
		} else if (x != reference[0] || y != reference[1] || z != reference[2]) return result(PoseBindCause::NativeRootChanged);
		return result(PoseBindCause::Bound, i);
	}
	uint32_t FindByIdentity(uint32_t id, uint32_t generation) const {
		const auto key = Key(id, generation);
		const auto it = std::lower_bound(index_.begin(), index_.end(), std::pair<uint64_t,uint32_t>{key,0});
		if (it == index_.end() || it->first != key) return NotFound;
		return it->second;
	}
	static uint64_t Key(uint32_t id, uint32_t generation) { return (static_cast<uint64_t>(generation) << 32) | id; }
	uint64_t visit_{}, step_{};
	uint64_t exactBodyTraceSourceStep_{};
	uint32_t steps_{}, commits_{}, residentEpoch_{};
	uint32_t stationaryActionStartsLogged_{};
	bool sample_{}, hardBodyTraceClaimed_{}, traceHardBodyBatch_{};
	const void* world_{};
	bool admitted_{}, sealed_{};
	std::vector<MotionBody> bodies_;
	std::vector<MotionRequest> requests_;
	std::vector<BodySolveRow> bodySolve_;
	std::vector<std::pair<uint64_t, uint32_t>> index_;
	std::unordered_map<uint32_t, std::pair<uint32_t, uint32_t>> identities_;
	uint32_t stagedEncounter_{};
	std::vector<SpawnActor> stagedRoster_;
	std::unordered_map<uint32_t, LifecycleSeed> lifecyclePending_;
	std::unordered_map<uint32_t, uint32_t> rosterGenerations_;
	std::unordered_map<uint32_t, AirborneEvent> airbornePending_;
	std::unordered_map<uint64_t, uint32_t> groundVelocityCancels_;
};
inline Capture& GetCapture() { static Capture capture; return capture; }
}
