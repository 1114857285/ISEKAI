#pragma once

#include "LegionResidentMotion.h"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace LegionResidentMotion::HardFirst {
// Originals of the three solver SRVs and its output, sampled before Apply
// overwrites the motor. The native t0 input is already on the CPU.
inline constexpr std::uint32_t MaxWorld = 512u;
inline constexpr std::size_t BoundOffset = 0;
inline constexpr std::size_t MotorOffset = BoundOffset + MaxHardBodyActors * sizeof(BodySolveRow);
inline constexpr std::size_t SolvedOffset = MotorOffset + MaxResidentActors * sizeof(MotionResult);
inline constexpr std::size_t WorldOffset = SolvedOffset + MaxHardBodyActors * sizeof(MotionResult);
inline constexpr std::size_t BufferBytes = WorldOffset + MaxWorld * sizeof(MotionBody);
inline constexpr std::uint32_t Valid = 1u, Match = 0x80000000u, PassiveUnavailable = 1u << 29u, NoRow = 0xffffffffu;
inline constexpr float PositionGateMetres = .00025f; // HardBodyAuditPositionMetres in the live solver
static_assert(BufferBytes == 248u * 1024u);

enum class Mode : std::uint32_t { Off, Threshold, Bit };
inline constexpr bool IsCaptureMode(Mode mode) { return mode == Mode::Threshold || mode == Mode::Bit; }
inline constexpr bool ShouldMap(Mode mode, std::uint32_t thresholdMismatches, std::uint32_t bitMismatches) {
	return (mode == Mode::Bit && bitMismatches) || (mode == Mode::Threshold && thresholdMismatches);
}

struct Scope {
	std::uint64_t visit{}, step{}, recording{}, fence{};
	std::uint32_t epoch{}, physicalSlot{}, bodies{}, motors{}, world{};
	bool dxil{}, fp64{};
	Mode mode{Mode::Threshold};
};

struct Scan {
	std::uint32_t first{NoRow}, mismatches{}, invalid{}, bitMismatches{};
	bool startChanged{}, endChanged{}, usedMotor{};
};

struct Search {
	Scope last{};
	std::uint64_t firstStep{}, gapSteps{}, batches{};
	bool armedLogged{}, closed{};
	bool Observe(const Scope& s) {
		if (closed || !IsCaptureMode(s.mode) || !s.visit || !s.step || !s.recording || !s.fence || !s.epoch ||
			(batches && s.mode != last.mode) ||
			s.recording <= last.recording || s.fence <= last.fence) return false;
		if (!batches || s.visit != last.visit || s.epoch != last.epoch) {
			firstStep = s.step;
			gapSteps = batches = 0;
		} else {
			if (s.step <= last.step) return false;
			gapSteps += s.step - last.step - 1u;
		}
		++batches;
		last = s;
		return true;
	}
};

template<class T>
T Row(const unsigned char* buffer, std::size_t offset, std::uint32_t index) {
	T value{};
	std::memcpy(&value, buffer + offset + std::size_t(index) * sizeof(T), sizeof(T));
	return value;
}
inline bool Finite(const float (&a)[3]) {
	return std::isfinite(a[0]) && std::isfinite(a[1]) && std::isfinite(a[2]);
}
inline bool Differs(const float (&a)[3], const float (&b)[3]) {
	return std::memcmp(a, b, sizeof(a)) != 0;
}

// Validate the summary from the original apply pass against the archived
// byte-identical inputs/results; a truncated or misbound span never witnesses
// a divergence. Native-only/passive rows remain labelled as such.
inline bool Inspect(const Scope& s, const BodySolveRow* native, std::size_t nativeCount, const unsigned char* buffer,
	std::size_t bytes, std::uint32_t tested, std::uint32_t mismatches, std::uint32_t invalid, std::uint32_t bitMismatches, Scan& out) {
	out = {};
	if (!IsCaptureMode(s.mode) || s.bodies < 2u || s.bodies > MaxHardBodyActors || !s.motors ||
		s.motors > MaxResidentActors || s.world > MaxWorld ||
		!native || !buffer || nativeCount != s.bodies || bytes != BufferBytes || tested != s.bodies || mismatches > tested ||
		invalid > tested - mismatches || (s.mode == Mode::Bit && (bitMismatches > tested - invalid || bitMismatches < mismatches))) return false;
	for (std::uint32_t i = 0; i < s.bodies; ++i) {
		const auto& n = native[i];
		const auto b = Row<BodySolveRow>(buffer, BoundOffset, i);
		const auto r = Row<MotionResult>(buffer, SolvedOffset, i);
		// BodyStartBind may modify only start.x/y/z. All other inputs,
		// including the stable body/actor index, must match before replay.
		constexpr auto offset = offsetof(BodySolveRow, entity);
		if (!n.entity || !n.generation || (i && native[i - 1u].entity >= n.entity) ||
			std::memcmp(reinterpret_cast<const unsigned char*>(&n) + offset,
				reinterpret_cast<const unsigned char*>(&b) + offset, sizeof(n) - offset) != 0 ||
			!Finite(n.start) || !Finite(b.start) || !Finite(n.end) || !Finite(n.reference)) return false;
		const bool valid = (r.flags & Valid) && r.entity == n.entity && r.generation == n.generation && Finite(r.root);
		if (!valid) { ++out.invalid; continue; }
		const bool outside = std::fabs(r.root[0] - n.reference[0]) > PositionGateMetres ||
			std::fabs(r.root[1] - n.reference[1]) > PositionGateMetres ||
			std::fabs(r.root[2] - n.reference[2]) > PositionGateMetres;
		if (outside == ((r.flags & Match) != 0u)) return false;
		const bool differs = Differs(r.root, n.reference);
		if (outside) ++out.mismatches;
		if (differs) ++out.bitMismatches;
		if (out.first != NoRow || !(s.mode == Mode::Bit ? differs : outside)) continue;
		out.first = i;
		out.startChanged = Differs(n.start, b.start);
		if (b.motionIndex == NoRow) continue;
		if (b.motionIndex >= s.motors) return false;
		const auto m = Row<MotionResult>(buffer, MotorOffset, b.motionIndex);
		if (m.entity != n.entity || m.generation != n.generation || !Finite(m.root)) return false;
		out.usedMotor = (m.flags & PassiveUnavailable) == 0u;
		out.endChanged = out.usedMotor && Differs(n.end, m.root);
	}
	return out.mismatches == mismatches && out.invalid == invalid &&
		(s.mode != Mode::Bit || out.bitMismatches == bitMismatches);
}

template<class T>
void PrintRow(const char* type, const Scope& s, std::uint32_t i, const T& row) {
	static_assert(sizeof(T) % sizeof(std::uint32_t) == 0 && sizeof(T) <= sizeof(BodySolveRow));
	std::array<std::uint32_t, sizeof(T) / sizeof(std::uint32_t)> words{};
	std::memcpy(words.data(), &row, sizeof(T));
	constexpr char hex[] = "0123456789abcdef";
	char record[(sizeof(T) / sizeof(std::uint32_t)) * 9u]{};
	for (std::size_t w = 0; w < words.size(); ++w) {
		for (std::size_t n = 0; n < 8; ++n) record[w * 9u + n] = hex[(words[w] >> (28u - n * 4u)) & 15u];
		if (w + 1u < words.size()) record[w * 9u + 8u] = ' ';
	}
	std::printf("[LegionHardFirst%s] visit=%llu step=%llu recording=%llu index=%u words=%s\n", type,
		static_cast<unsigned long long>(s.visit), static_cast<unsigned long long>(s.step),
		static_cast<unsigned long long>(s.recording), i, record);
}

inline void Print(const Scope& s, const Search& search, const Scan& scan, const BodySolveRow* native,
	const unsigned char* buffer, std::uint32_t motorMismatches) {
	const auto v = static_cast<unsigned long long>(s.visit), step = static_cast<unsigned long long>(s.step);
	const auto recording = static_cast<unsigned long long>(s.recording), fence = static_cast<unsigned long long>(s.fence);
	const auto& witness = native[scan.first];
	std::printf("[LegionHardFirst] visit=%llu step=%llu epoch=%u slot=%u recording=%llu fence=%llu firstObservedStep=%llu "
		"observedBatches=%llu gapSteps=%llu bodies=%u motors=%u world=%u mismatches=%u invalid=%u motorMismatches=%u "
		"firstOrdinal=%u entity=%u generation=%u motorBound=%u startChanged=%u endChanged=%u dxil=%u fp64=%u mode=%u bitMismatches=%u\n",
		v, step, s.epoch, s.physicalSlot, recording, fence, static_cast<unsigned long long>(search.firstStep),
		static_cast<unsigned long long>(search.batches), static_cast<unsigned long long>(search.gapSteps),
		s.bodies, s.motors, s.world, scan.mismatches, scan.invalid, motorMismatches, scan.first, witness.entity, witness.generation,
		unsigned(scan.usedMotor), unsigned(scan.startChanged), unsigned(scan.endChanged), unsigned(s.dxil), unsigned(s.fp64),
		static_cast<unsigned>(s.mode), s.mode == Mode::Bit ? scan.bitMismatches : 0u);
	for (std::uint32_t i = 0; i < s.bodies; ++i) {
		PrintRow("Native", s, i, native[i]);
		PrintRow("Bound", s, i, Row<BodySolveRow>(buffer, BoundOffset, i));
		PrintRow("Solved", s, i, Row<MotionResult>(buffer, SolvedOffset, i));
	}
	for (std::uint32_t i = 0; i < s.motors; ++i) PrintRow("Motor", s, i, Row<MotionResult>(buffer, MotorOffset, i));
	for (std::uint32_t i = 0; i < s.world; ++i) PrintRow("World", s, i, Row<MotionBody>(buffer, WorldOffset, i));
	std::printf("[LegionHardFirstDone] visit=%llu step=%llu epoch=%u recording=%llu fence=%llu rows=%u\n",
		v, step, s.epoch, recording, fence, s.bodies * 3u + s.motors + s.world);
}
}
