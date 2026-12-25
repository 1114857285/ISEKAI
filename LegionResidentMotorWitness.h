#pragma once
#include "LegionResidentMotion.h"
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>

namespace LegionResidentMotion::MotorWitness {
// This byte layout spans the opt-in copy points, before body apply overwrites
// the current root. The next adjacent sample still carries that body write.
struct ActorRow {
	float root[3]; std::uint32_t entity, generation, life, stepLo, stepHi;
	float lastNativeRoot[3]; std::uint32_t visitLo, visitHi, hasVelocity;
	float velocity[2], lastNativeVelocity[2]; std::uint32_t epoch, pad;
};
static_assert(sizeof(ActorRow) == 80 && offsetof(ActorRow, velocity) == 56 && offsetof(ActorRow, epoch) == 72);
inline constexpr std::size_t ActorBytes = sizeof(ActorRow) * MaxResidentActors;
inline constexpr std::size_t ResultOffset = 2u * ActorBytes;
inline constexpr std::size_t StartOffset = ResultOffset + sizeof(MotionResult) * MaxResidentActors;
inline constexpr std::size_t AfterBodyOffset = StartOffset + sizeof(MotionResult) * MaxResidentActors;
inline constexpr std::size_t BufferBytes = AfterBodyOffset + ActorBytes;
inline constexpr std::uint32_t MaxCapturedStep = 64, MaxBodyCapturedStep = 8, MaxPrinted = 8;
constexpr bool CapturesMotor(std::uint64_t step, std::uint64_t selected) {
	if (!step) return false;
	return selected > MaxCapturedStep ? (step == selected || step == selected - 1) : step <= MaxCapturedStep;
}
constexpr bool CapturesBody(std::uint64_t step, std::uint64_t selected) {
	if (!step) return false;
	return selected > MaxCapturedStep ? CapturesMotor(step, selected) : step <= MaxBodyCapturedStep;
}
static_assert(CapturesMotor(108, 109) && CapturesBody(109, 109) && !CapturesMotor(64, 109) && !CapturesBody(110, 109));
static_assert(CapturesBody(8, 1) && !CapturesBody(9, 1) && CapturesMotor(64, 61) && !CapturesMotor(65, 61));

inline std::uint32_t Bits(float f) { std::uint32_t result; std::memcpy(&result, &f, sizeof(result)); return result; }
template<std::size_t N> bool Within(const float (&a)[N], const float (&b)[N]) {
	for (std::size_t i = 0; i < N; ++i)
		if (!std::isfinite(a[i]) || !std::isfinite(b[i]) || std::fabs(a[i] - b[i]) > 0.00025f) return false;
	return true;
}
template<std::size_t N> bool NumericallyEqual(const float (&a)[N], const float (&b)[N]) {
	for (std::size_t i = 0; i < N; ++i) if (a[i] != b[i]) return false;
	return true;
}
template<std::size_t N> bool NumericallyEqualSelected(const float* selected, const float (&reference)[N]) {
	for (std::size_t i = 0; i < N; ++i) if (selected[i] != reference[i]) return false;
	return true;
}

inline void Print(const unsigned char* data, const MotionRequest* requests, std::uint32_t count, std::uint32_t epoch,
	unsigned long long visit, unsigned long long step, unsigned long long recording, unsigned long long fence, bool includesBody) {
	std::uint32_t checked{}, invalid{}, motionMismatch{}, velocityMismatch{}, printed{};
	std::uint32_t externalPrinted{};
	// Classify the first differing input/observable stage without ignoring
	// small drift: a neighbour can magnify a single position ULP in hard body.
	enum RootStage { InheritedRoot, InheritedSpeed, RequestedMove, AppliedMove, RootStageCount };
	constexpr const char* Names[RootStageCount] = {"root_in", "velocity_in", "move_request", "move_applied"};
	std::uint32_t rootInvalid{}, rootRows{}, rootIn{}, rootOut{}, rootCounts[RootStageCount]{};
	std::uint32_t bodyChecked{}, bodyInvalid{}, bodyOut{}, bodyOnly{}, bodyChanged{}, bodyPrinted{};
	constexpr std::uint32_t Mask = ExpectedFirstHit | ExpectedPenetration | ExpectedSupport | ExpectedPreSupport;
	for (std::uint32_t i = 0; i < count; ++i) {
		const auto& q = requests[i];
		// Flight uses a different producer/branch mask and does not publish
		// a hard-body start. Its parity is tracked by the airborne receipt.
		if (q.flags & (BodyPassiveCarry | StationaryActionHold | AirborneMotion)) continue;
		++checked;
		if (q.residentIndex >= MaxResidentActors) { ++invalid; continue; }
		ActorRow before{}, after{};
		MotionResult out{};
		const auto offset = q.residentIndex * sizeof(ActorRow);
		std::memcpy(&before, data + offset, sizeof(before));
		std::memcpy(&after, data + ActorBytes + offset, sizeof(after));
		std::memcpy(&out, data + ResultOffset + i * sizeof(out), sizeof(out));
		const auto sameLife = [&](const ActorRow& a) {
			return a.entity == q.entity && a.generation == q.generation && a.life == q.life && a.epoch == epoch &&
				(a.visitLo | (std::uint64_t(a.visitHi) << 32u)) == visit;
		};
		const auto atStep = [](const ActorRow& a) { return a.stepLo | (std::uint64_t(a.stepHi) << 32u); };
		const bool integrates = (q.flags & IntegrateGroundVelocity) != 0u;
		if (!sameLife(after) || atStep(after) != step || after.hasVelocity != (integrates ? 1u : 0u) ||
			out.entity != q.entity || out.generation != q.generation) { ++invalid; continue; }
		const bool continued = sameLife(before) && atStep(before) == step - 1u && (atStep(before) != 0u || before.pad == 1u);
		const bool reaction = integrates && (q.flags & PrescribedGroundReaction) != 0u;
		const bool cancel = integrates && !reaction && (q.flags & CancelGroundVelocity) != 0u;
		const bool velocityContinued = integrates && !reaction && !cancel && continued && before.hasVelocity != 0u;
		const float reactionImpulse[2] = {q.velocity.reactionDirection[0] * q.velocity.reactionSpeed,
			q.velocity.reactionDirection[1] * q.velocity.reactionSpeed};
		const float zero[2]{};
		const float* gpuIn = reaction ? reactionImpulse : (cancel ? zero : (velocityContinued ? before.velocity : q.velocity.before));
		const float* gpuRoot = continued ? before.root : q.root;
		const bool externalRoot = continued && !NumericallyEqual(before.lastNativeRoot, q.root);
		const bool externalVelocity = velocityContinued && !NumericallyEqual(before.lastNativeVelocity, q.velocity.before);
		if (externalVelocity && externalPrinted++ < MaxPrinted) std::printf(
			"[LegionMotorExternalVelocity] visit=%llu step=%llu recording=%llu fence=%llu entity=%u generation=%u life=%u "
			"rootChanged=%u lastCpu=%08x,%08x currentCpu=%08x,%08x currentGpu=%08x,%08x\n",
			visit, step, recording, fence, q.entity, q.generation, q.life, externalRoot ? 1u : 0u,
			Bits(before.lastNativeVelocity[0]), Bits(before.lastNativeVelocity[1]),
			Bits(q.velocity.before[0]), Bits(q.velocity.before[1]), Bits(gpuIn[0]), Bits(gpuIn[1]));
		MotionResult start{};
		std::memcpy(&start, data + StartOffset + i * sizeof(start), sizeof(start));
		if (start.entity != q.entity || start.generation != q.generation || !NumericallyEqualSelected(gpuRoot, start.root) ||
			start.flags != (continued && !externalRoot ? 1u : 0u)) ++rootInvalid;
		else {
			++rootRows;
			const bool differsBefore = start.root[0] != q.root[0] || start.root[2] != q.root[2];
			const bool differsAfter = out.root[0] != q.reference[0] || out.root[2] != q.reference[2];
			const bool sameRequest = start.ownerLo == Bits(q.move[0]) && start.ownerHi == Bits(q.move[1]);
			if (differsBefore) ++rootIn;
			if (differsAfter) ++rootOut;
			if (differsBefore || differsAfter) {
				const auto phase = differsBefore ? InheritedRoot : !NumericallyEqualSelected(gpuIn, q.velocity.before) ? InheritedSpeed :
					!sameRequest ? RequestedMove : AppliedMove;
				if (++rootCounts[phase] <= 3u) std::printf(
					"[LegionMotorRootWitness] visit=%llu step=%llu recording=%llu fence=%llu entity=%u generation=%u phase=%s "
					"motion=%u carry=%u outside=%u flags=%u,%u rootCpu=%08x,%08x,%08x rootGpu=%08x,%08x,%08x "
					"priorCpu=%08x,%08x,%08x dstCpu=%08x,%08x,%08x dstGpu=%08x,%08x,%08x "
					"moveCpu=%08x,%08x moveGpu=%08x,%08x vCpu=%08x,%08x vGpu=%08x,%08x "
					"direction=%08x,%08x speed=%08x dt=%08x accel=%08x braking=%08x accelScale=%08x brakeScale=%08x limit=%08x\n",
					visit, step, recording, fence, q.entity, q.generation, Names[phase], integrates ? 1u : 0u,
					continued ? 1u : 0u, externalRoot || externalVelocity ? 1u : 0u, q.flags & Mask, out.flags & Mask,
					Bits(q.root[0]), Bits(q.root[1]), Bits(q.root[2]), Bits(start.root[0]), Bits(start.root[1]), Bits(start.root[2]),
					Bits(before.lastNativeRoot[0]), Bits(before.lastNativeRoot[1]), Bits(before.lastNativeRoot[2]),
					Bits(q.reference[0]), Bits(q.reference[1]), Bits(q.reference[2]), Bits(out.root[0]), Bits(out.root[1]), Bits(out.root[2]),
					Bits(q.move[0]), Bits(q.move[1]), start.ownerLo, start.ownerHi,
					Bits(q.velocity.before[0]), Bits(q.velocity.before[1]), Bits(gpuIn[0]), Bits(gpuIn[1]),
					Bits(q.velocity.direction[0]), Bits(q.velocity.direction[1]), Bits(q.velocity.desiredSpeed), Bits(q.velocity.dt),
					Bits(q.velocity.acceleration), Bits(q.velocity.braking), Bits(q.velocity.accelerationScale), Bits(q.velocity.brakingScale),
					Bits(q.velocity.travelLimit));
			}
		}
		if ((out.flags & Mask) != (q.flags & Mask) || q.expectedOwnerLo != out.ownerLo || q.expectedOwnerHi != out.ownerHi ||
			!Within(out.root, q.reference)) ++motionMismatch;
		if (includesBody) {
			ActorRow body{};
			std::memcpy(&body, data + AfterBodyOffset + offset, sizeof(body));
			if (!sameLife(body) || atStep(body) != step || !NumericallyEqual(body.velocity, after.velocity)) ++bodyInvalid;
			else {
				++bodyChecked;
				const auto differentXZ = [](const float (&left)[3], const float (&right)[3]) {
					return left[0] != right[0] || left[2] != right[2];
				};
				const bool changed = differentXZ(body.lastNativeRoot, q.reference) || differentXZ(body.root, out.root);
				const bool delta = differentXZ(body.root, body.lastNativeRoot);
				const bool only = delta && changed && !differentXZ(out.root, q.reference);
				if (changed) ++bodyChanged;
				if (delta) ++bodyOut;
				if (only && ++bodyOnly <= 4u) {
					++bodyPrinted;
					std::printf("[LegionMotorBodyWitness] visit=%llu step=%llu recording=%llu fence=%llu entity=%u generation=%u life=%u "
						"inCpu=%08x,%08x,%08x inGpu=%08x,%08x,%08x motorCpu=%08x,%08x,%08x motorGpu=%08x,%08x,%08x "
						"bodyCpu=%08x,%08x,%08x bodyGpu=%08x,%08x,%08x\n",
						visit, step, recording, fence, q.entity, q.generation, q.life,
						Bits(q.root[0]), Bits(q.root[1]), Bits(q.root[2]), Bits(gpuRoot[0]), Bits(gpuRoot[1]), Bits(gpuRoot[2]),
						Bits(q.reference[0]), Bits(q.reference[1]), Bits(q.reference[2]), Bits(out.root[0]), Bits(out.root[1]), Bits(out.root[2]),
						Bits(body.lastNativeRoot[0]), Bits(body.lastNativeRoot[1]), Bits(body.lastNativeRoot[2]),
						Bits(body.root[0]), Bits(body.root[1]), Bits(body.root[2]));
				}
			}
		}
		if (!integrates || Within(after.velocity, q.velocity.after)) continue;
		++velocityMismatch;
		if (printed == MaxPrinted) continue;
		++printed;
		std::printf("[LegionMotorWitness] visit=%llu step=%llu recording=%llu fence=%llu entity=%u generation=%u continued=%u velocityContinued=%u "
			"expectFlags=%u actualFlags=%u expectOwner=%u,%u actualOwner=%u,%u vBeforeCpu=%08x,%08x vBeforeGpu=%08x,%08x vAfterCpu=%08x,%08x vAfterGpu=%08x,%08x "
			"ref=%08x,%08x,%08x actual=%08x,%08x,%08x direction=%08x,%08x desired=%08x dt=%08x acceleration=%08x braking=%08x accelScale=%08x brakeScale=%08x limit=%08x "
			"rootBeforeCpu=%08x,%08x,%08x rootBeforeGpu=%08x,%08x,%08x priorNativeV=%08x,%08x externalRoot=%u externalVelocity=%u\n",
			visit, step, recording, fence, q.entity, q.generation, continued ? 1u : 0u, velocityContinued ? 1u : 0u,
			q.flags & Mask, out.flags & Mask, q.expectedOwnerLo, q.expectedOwnerHi, out.ownerLo, out.ownerHi,
			Bits(q.velocity.before[0]), Bits(q.velocity.before[1]), Bits(gpuIn[0]), Bits(gpuIn[1]), Bits(q.velocity.after[0]), Bits(q.velocity.after[1]),
			Bits(after.velocity[0]), Bits(after.velocity[1]), Bits(q.reference[0]), Bits(q.reference[1]), Bits(q.reference[2]), Bits(out.root[0]), Bits(out.root[1]), Bits(out.root[2]),
			Bits(q.velocity.direction[0]), Bits(q.velocity.direction[1]), Bits(q.velocity.desiredSpeed), Bits(q.velocity.dt), Bits(q.velocity.acceleration), Bits(q.velocity.braking),
			Bits(q.velocity.accelerationScale), Bits(q.velocity.brakingScale), Bits(q.velocity.travelLimit), Bits(q.root[0]), Bits(q.root[1]), Bits(q.root[2]),
			Bits(gpuRoot[0]), Bits(gpuRoot[1]), Bits(gpuRoot[2]), Bits(before.lastNativeVelocity[0]), Bits(before.lastNativeVelocity[1]),
			externalRoot ? 1u : 0u, externalVelocity ? 1u : 0u);
	}
	std::printf("[LegionMotorWitnessSummary] visit=%llu step=%llu recording=%llu fence=%llu checked=%u invalid=%u motionMismatch=%u velocityMismatch=%u printed=%u\n",
		visit, step, recording, fence, checked, invalid, motionMismatch, velocityMismatch, printed);
	std::printf("[LegionMotorRootWitnessSummary] visit=%llu step=%llu recording=%llu fence=%llu checked=%u invalid=%u in=%u out=%u "
		"rootIn=%u speedIn=%u request=%u apply=%u\n",
		visit, step, recording, fence, rootRows, rootInvalid, rootIn, rootOut,
		rootCounts[InheritedRoot], rootCounts[InheritedSpeed], rootCounts[RequestedMove], rootCounts[AppliedMove]);
	if (includesBody)
		std::printf("[LegionMotorBodyWitnessSummary] visit=%llu step=%llu recording=%llu fence=%llu checked=%u invalid=%u changed=%u out=%u only=%u printed=%u\n",
			visit, step, recording, fence, bodyChecked, bodyInvalid, bodyChanged, bodyOut, bodyOnly, bodyPrinted);
}
}
