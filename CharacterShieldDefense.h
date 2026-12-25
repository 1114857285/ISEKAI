#pragma once

#include "CombatSweepMath.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <variant>

// Shield gameplay is runtime combat state, not a faction, profession or AI
// formation role. These decisions have no renderer or PhysicsWorld dependency.
namespace CharacterShieldDefense {
inline constexpr std::uint32_t kEquipmentBit = 0x2u;
inline constexpr float kStandardDurability = 52.0f;
inline constexpr float kContactPulseSeconds = 0.18f;
inline constexpr float kContactNoticeSeconds = 0.90f; // presentation readout; the spark may finish earlier
inline constexpr float kMinFacingDot = 0.5735764f; // cos(55 degrees)
inline constexpr float kMaxArrowSweepRadiusMeters = 0.025f;
inline constexpr float kGuardLocalBoundRadiusMeters = 0.93f; // encloses either guard volume about the socket

struct State {
	float maximum = 0.0f;
	float remaining = 0.0f;
	float contactPulse = 0.0f;
};

inline constexpr State Standard() { return { kStandardDurability, kStandardDurability, 0.0f }; }
inline constexpr bool Broken(const State& shield) { return shield.maximum > 0.0f && shield.remaining <= 0.0f; }

// The ordinary arena owns only the defensive runtime state, not the player's
// equipment. A replaced/retired visit must never keep authorizing a guard.
inline constexpr bool PlayerGuardAuthorized(bool legacyPractice, bool ownedSiegeScope,
	std::uint64_t activeVisit, std::uint64_t issuedVisit) {
	return legacyPractice || (ownedSiegeScope && issuedVisit != 0 && issuedVisit == activeVisit);
}

inline constexpr State FreshArenaShield(const State& saved, bool shieldEquipped) {
	if (!shieldEquipped) return saved;
	return saved.maximum > 0.f ? State{saved.maximum,saved.maximum,0.f} : Standard();
}

template<class Bindings>
inline constexpr int ChoosePracticeGuardKey(const Bindings& bindings) {
	for (const int candidate : { 'F', 'V', 'B', 'N', 'U', 'C', 'T', 'Y' }) {
		bool occupied = false;
		for (const int bound : bindings) if (bound == candidate) { occupied = true; break; }
		if (!occupied) return candidate;
	}
	return 0;
}

inline constexpr bool PracticePlayerIntent(bool enabled, bool held, bool gameplayAllowed, bool competingAction) {
	return enabled && held && gameplayAllowed && !competingAction;
}

inline constexpr bool PracticePlayerReady(bool requested, int equippedWeaponSlot, bool grounded) {
	return requested && equippedWeaponSlot == 1 && grounded;
}

inline constexpr bool CanRaise(const State& shield, bool equipped, bool available,
	bool handsFree, bool steady) {
	return equipped && available && handsFree && steady && shield.maximum > 0.0f && shield.remaining > 0.0f;
}

inline bool IsFrontal(float forwardX, float forwardZ, float sourceX, float sourceZ) {
	const float forwardLength = std::hypot(forwardX, forwardZ), sourceLength = std::hypot(sourceX, sourceZ);
	return std::isfinite(forwardLength) && std::isfinite(sourceLength) && forwardLength > 1.0e-5f && sourceLength > 1.0e-5f &&
		(forwardX / forwardLength) * (sourceX / sourceLength) +
		(forwardZ / forwardLength) * (sourceZ / sourceLength) >= kMinFacingDot;
}

// Socket space on the 1.8 m rig. Rendering and collision consume the same
// defensive parts; the back straps and handle intentionally are not a plate.
enum class PlateShape : std::uint8_t { Standard, Timber };
inline constexpr float kStandardHandleZ = -.115f;
inline constexpr float kTimberStrapZ = -.051f;
inline constexpr float GripDepth(PlateShape shape) {
	return shape == PlateShape::Timber ? kTimberStrapZ : kStandardHandleZ;
}
inline constexpr std::uint32_t kTimberFinishEquipmentBit = 0x400000u;
inline constexpr PlateShape PlateShapeForEquipment(std::uint32_t mask) {
	return mask & kTimberFinishEquipmentBit ? PlateShape::Timber : PlateShape::Standard;
}
enum class PartMesh : std::uint8_t { Box, Pyramid, Wedge, Cylinder };
enum class PartFinish : std::uint8_t { Plate, Rim, Boss, Spine, TimberCenter, TimberEdge };
struct PartVector { float x, y, z; };
struct PlatePart { PartMesh mesh; PartFinish finish; PartVector center, size; float pitch = 0.f, roll = 0.f; };
inline constexpr float kShieldPi = 3.14159265358979323846f;
inline constexpr std::array<PlatePart, 7> kStandardParts{{
	{ PartMesh::Box, PartFinish::Plate, {0.f,.15f,0.f}, {.50f,.48f,.12f} },
	{ PartMesh::Pyramid, PartFinish::Plate, {0.f,-.22f,0.f}, {.42f,.38f,.13f}, 0.f,kShieldPi },
	{ PartMesh::Box, PartFinish::Rim, {0.f,.405f,0.f}, {.56f,.075f,.14f} },
	{ PartMesh::Wedge, PartFinish::Rim, {-.245f,.09f,0.f}, {.085f,.66f,.14f}, 0.f,-.08f },
	{ PartMesh::Wedge, PartFinish::Rim, {.245f,.09f,0.f}, {.085f,.66f,.14f}, 0.f,kShieldPi-.08f },
	{ PartMesh::Cylinder, PartFinish::Boss, {0.f,.05f,.075f}, {.22f,.16f,.22f}, kShieldPi*.5f },
	{ PartMesh::Box, PartFinish::Spine, {0.f,.05f,.132f}, {.075f,.48f,.025f} }
}};
inline constexpr std::array<PlatePart, 4> kTimberParts{{
	{ PartMesh::Box, PartFinish::TimberEdge, {-.154f,.05f,0.f}, {.149f,.43f,.098f} },
	{ PartMesh::Box, PartFinish::TimberCenter, {0.f,.05f,0.f}, {.171f,.52f,.098f} },
	{ PartMesh::Box, PartFinish::TimberEdge, {.154f,.05f,0.f}, {.149f,.43f,.098f} },
	{ PartMesh::Cylinder, PartFinish::Boss, {0.f,.05f,.067f}, {.175f,.13f,.175f}, kShieldPi*.5f }
}};

template<class F>
inline void ForEachPlatePart(PlateShape shape, F&& visit) {
	if (shape == PlateShape::Timber) for (const auto& part : kTimberParts) visit(part);
	else for (const auto& part : kStandardParts) visit(part);
}

struct PlateContact { bool hit = false; float t = 1.0f; };

struct GuardVolume { PartVector center, half; };
// Deliberately forgiving game geometry, in socket-local meters. It is only
// queried once an actor is raising a live shield and the threat is frontal.
inline constexpr GuardVolume RaisedGuardVolume(PlateShape shape) {
	return shape == PlateShape::Timber ? GuardVolume{{0,.05f,.02f},{.45f,.51f,.29f}}
		: GuardVolume{{0,.03f,.02f},{.54f,.59f,.32f}};
}

inline constexpr PartVector ShieldFeedbackAnchor(PlateShape shape) {
	return {0.f,.05f,shape == PlateShape::Timber ? .132f : .155f}; // visible front boss
}

template<class V>
inline CombatSweepMath::TimedContact<V> SweepBladeGuard(const V& oldBase, const V& oldTip,
	const V& base, const V& tip, float radius, PlateShape shape) {
	using namespace CombatSweepMath;
	const auto volume = RaisedGuardVolume(shape);
	const V center{volume.center.x, volume.center.y, volume.center.z};
	auto hit = FirstSweptBladeContact(Subtract(oldBase, center), Subtract(oldTip, center),
		Subtract(base, center), Subtract(tip, center), radius,
		AxisAlignedBoxPlanes(V{volume.half.x,volume.half.y,volume.half.z}));
	if (hit.hit) hit.point = {hit.point.x + center.x, hit.point.y + center.y, hit.point.z + center.z};
	return hit;
}

// Straight approach from the attacker's side to an actual body witness. Also
// handles a blade that starts its damaging window inside or behind the guard.
template<class V>
inline PlateContact SweepGuardVolume(const V& from, const V& to, float radius, PlateShape shape) {
	const auto volume = RaisedGuardVolume(shape);
	const auto finite = [](const V& p) { return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z); };
	if (!finite(from) || !finite(to) || !std::isfinite(radius) || radius < 0.f || to.z >= from.z - 1.0e-6f) return {};
	const float origins[] = {from.x - volume.center.x, from.y - volume.center.y, from.z - volume.center.z};
	const float direction[] = {to.x - from.x, to.y - from.y, to.z - from.z};
	const float half[] = {volume.half.x + radius, volume.half.y + radius, volume.half.z + radius};
	if (origins[2] < -half[2]) return {}; // cannot rescue a strike which originates behind the defense
	float first = 0.f, last = 1.f;
	for (int axis = 0; axis < 3; ++axis) {
		if (std::fabs(direction[axis]) < 1.0e-7f) {
			if (std::fabs(origins[axis]) > half[axis]) return {};
			continue;
		}
		float nearT = (-half[axis] - origins[axis]) / direction[axis];
		float farT = (half[axis] - origins[axis]) / direction[axis];
		if (nearT > farT) std::swap(nearT, farT);
		first = (std::max)(first, nearT);
		last = (std::min)(last, farT);
		if (first > last) return {};
	}
	return {true, first};
}

// For ordinary melee only, a confirmed body contact inside the active
// defender's front arc can be caught even if wind-up/tunnelling skips the
// plate. Place a LOS witness on the game guard, not on the moving art socket.
// Arrows/area actions do not call this. The caller still checks real cover.
template<class V>
inline bool TryFrontalMeleeGuardWitness(const V& torso, const V& facing,
	const V& sourceRoot, float scale, PlateShape shape, V& witness) {
	if (!std::isfinite(scale) || scale <= 0.f ||
		!IsFrontal(facing.x, facing.z, sourceRoot.x - torso.x, sourceRoot.z - torso.z) || !std::isfinite(torso.y)) return false;
	const float length = std::hypot(facing.x, facing.z);
	const float x = facing.x / length, z = facing.z / length;
	const auto volume = RaisedGuardVolume(shape);
	const float inFront = (sourceRoot.x-torso.x)*x + (sourceRoot.z-torso.z)*z;
	const float depth = (std::min)((volume.center.z+volume.half.z)*scale,.5f*inFront);
	witness = { torso.x+x*depth, torso.y+volume.center.y*scale, torso.z+z*depth };
	return true;
}

inline bool PlateFirst(PlateContact plate, float bodyOrEarlierT) {
	// A coincident world or body hit wins to avoid hits caused only by rounding.
	return plate.hit && plate.t + 1.0e-5f < bodyOrEarlierT;
}

inline bool MeleePlateFirst(PlateContact plate, float ownBodyT, bool frontal) {
	// When the same blade is already touching both this shield and its owner's
	// coarse body volume, prefer the real shield for a frontal strike.
	// Do not apply this exception to scenery, another actor, or a rear strike.
	return PlateFirst(plate, ownBodyT) || (plate.hit && frontal && std::fabs(plate.t - ownBodyT) <= 1.0e-5f);
}

// Whole blade resolves in substep time, not in entity registration order.
struct MeleeContactOrder { float time; bool plate; };
inline bool EarlierMeleeContact(MeleeContactOrder a, MeleeContactOrder b) {
	if (a.time != b.time) return a.time < b.time;
	return !a.plate && b.plate; // exact ties do not steal a confirmed body/world hit
}

// Analytical planes of the same unit convex primitives as PrimitiveMeshFactory.
// UnitBuildDesc uses a 32-sided cylinder. Cache transformed planes per shape;
// fixed updates don't rebuild hulls or traverse render triangles.
template<class V, std::size_t N>
inline std::array<CombatSweepMath::ClipPlane<V>, N> SocketPlanes(
	std::array<CombatSweepMath::ClipPlane<V>, N> planes, const PlatePart& part) {
	const float cp = std::cos(part.pitch), sp = std::sin(part.pitch);
	const float cr = std::cos(part.roll), sr = std::sin(part.roll);
	for (auto& plane : planes) {
		const float x = plane.normal.x / part.size.x, y = plane.normal.y / part.size.y, z = plane.normal.z / part.size.z;
		const float rx = x * cr - y * sr, ry = x * sr + y * cr;
		plane.normal = { rx, ry * cp - z * sp, ry * sp + z * cp };
		plane.offset += plane.normal.x * part.center.x + plane.normal.y * part.center.y + plane.normal.z * part.center.z;
	}
	return planes;
}

template<class V> using ShieldHull = std::variant<std::array<CombatSweepMath::ClipPlane<V>, 6>,
	std::array<CombatSweepMath::ClipPlane<V>, 7>, std::array<CombatSweepMath::ClipPlane<V>, 34>>;

template<class V>
inline ShieldHull<V> BuildPartHull(const PlatePart& part) {
	using Plane = CombatSweepMath::ClipPlane<V>;
	if (part.mesh == PartMesh::Box) return SocketPlanes(CombatSweepMath::AxisAlignedBoxPlanes(V{.5f,.5f,.5f}), part);
	// Include redundant support planes at acute tips: moving support planes
	// out by the blade radius must not lengthen a thin wedge like a miter joint.
	if (part.mesh == PartMesh::Pyramid) return SocketPlanes(std::array<Plane, 6>{{
		{{0,-1,0},.5f}, {{1,.5f,0},.25f}, {{-1,.5f,0},.25f}, {{0,.5f,1},.25f}, {{0,.5f,-1},.25f}, {{0,1,0},.5f}
	}}, part);
	if (part.mesh == PartMesh::Wedge) return SocketPlanes(std::array<Plane, 7>{{
		{{-1,0,0},.5f}, {{0,-1,0},.5f}, {{1,1,0},0.f}, {{0,0,1},.5f}, {{0,0,-1},.5f},
		{{1,0,0},.5f}, {{0,1,0},.5f}
	}}, part);
	std::array<Plane, 34> cylinder{};
	for (std::size_t i = 0; i < 32; ++i) {
		const float phase = (static_cast<float>(i) + .5f) * (kShieldPi / 16.f);
		cylinder[i] = {{ std::cos(phase), 0.f, std::sin(phase) }, .5f * std::cos(kShieldPi / 32.f)};
	}
	cylinder[32] = {{0,1,0},.5f};
	cylinder[33] = {{0,-1,0},.5f};
	return SocketPlanes(cylinder, part);
}

template<class V, std::size_t N>
inline std::array<ShieldHull<V>, N> BuildPlateHulls(const std::array<PlatePart, N>& parts) {
	std::array<ShieldHull<V>, N> hulls{};
	for (std::size_t i = 0; i < N; ++i) hulls[i] = BuildPartHull<V>(parts[i]);
	return hulls;
}

template<class V, class F>
inline void ForEachHull(PlateShape shape, F&& visit) {
	static const auto standard = BuildPlateHulls<V>(kStandardParts);
	static const auto timber = BuildPlateHulls<V>(kTimberParts);
	if (shape == PlateShape::Timber) for (const auto& hull : timber) std::visit(visit, hull);
	else for (const auto& hull : standard) std::visit(visit, hull);
}

template<class V>
inline PlateContact SweepPlate(const V& from, const V& to, float localRadius, PlateShape shape) {
	const auto finite = [](const V& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); };
	if (!finite(from) || !finite(to) || !std::isfinite(localRadius) || localRadius < 0.0f ||
		from.z < 0.0f || to.z >= from.z - 1.0e-6f) return {};
	const V delta{ to.x - from.x, to.y - from.y, to.z - from.z };
	PlateContact first{};
	ForEachHull<V>(shape, [&](const auto& planes) {
		float nearT = 0.0f, farT = 1.0f;
		for (const auto& plane : planes) {
			using CombatSweepMath::Dot;
			const float speed = Dot(plane.normal, delta);
			const float slack = plane.offset + localRadius * std::sqrt(Dot(plane.normal, plane.normal)) -
				Dot(plane.normal, from);
			if (std::fabs(speed) <= 1.0e-7f) {
				if (slack < 0.f) return;
				continue;
			}
			const float t = slack / speed;
			if (speed < 0.0f) nearT = (std::max)(nearT, t);
			else farT = (std::min)(farT, t);
			if (nearT > farT) return;
		}
		if (!first.hit || nearT < first.t) first = { true, nearT };
	});
	return first;
}

template<class V>
inline CombatSweepMath::TimedContact<V> SweepBladePlate(const V& oldBase, const V& oldTip,
	const V& base, const V& tip, float localRadius, PlateShape shape) {
	CombatSweepMath::TimedContact<V> first{};
	ForEachHull<V>(shape, [&](const auto& planes) {
		const auto hit = CombatSweepMath::FirstSweptBladeContact(
			oldBase, oldTip, base, tip, localRadius, planes);
		if (hit.hit && (!first.hit || hit.t < first.t)) first = hit;
	});
	return first;
}

struct Impact {
	float bodyDamage = 0.0f;
	float absorbed = 0.0f;
	bool broke = false;
	bool Blocked() const { return absorbed > 0.0f; }
	bool FullyBlocked() const { return Blocked() && bodyDamage <= 0.0f; }
};

inline Impact Intercept(State& shield, bool raised, bool covered, float damage) {
	Impact impact{ damage };
	if (!raised || !covered || !std::isfinite(damage) || damage <= 0.0f ||
		!std::isfinite(shield.remaining) || shield.remaining <= 0.0f) return impact;
	impact.absorbed = (std::min)(shield.remaining, damage);
	shield.remaining -= impact.absorbed;
	shield.contactPulse = kContactPulseSeconds;
	impact.bodyDamage -= impact.absorbed;
	impact.broke = Broken(shield);
	return impact;
}

inline Impact InterceptAtPlate(State& shield, float damage) {
	if (!std::isfinite(damage)) return { damage };
	return Intercept(shield, true, true, (std::min)(damage, shield.remaining));
}
}
