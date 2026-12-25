// Compile-only C++17 contracts for the same transitions used by EcsWorld.
// No World, physics scene, render loop or synthetic contact is executed.
#include "../../TntPractice.h"
#include <type_traits>
#include <utility>

namespace {
using namespace isekai::tnt;
constexpr EcsEntity hero{11, 2}, nia{12, 4}, caster{13, 6}, rival{16, 8};

constexpr EcsTntPracticeState Prepare() {
	EcsTntPracticeState s{};
	s.sessionId = 12;
	s.player = hero;
	s.nia = nia;
	s.tnt = caster;
	Arm(s, rival, {8.f, 2.f, -3.f}, 95, 6, 100);
	return s;
}

constexpr bool Natural(unsigned hz) {
	auto s = Prepare();
	const float dt = 1.f / hz;
	if (Advance(s, dt, 100) || Advance(s, 0.f, 101) || Advance(s, -dt, 102) ||
		s.remaining != kWaitSeconds || !s.armed || s.burstAge != -1.f) return false;
	const unsigned steps = 14 * hz / 10;
	for (unsigned i = 1; i < steps; ++i)
		if (Advance(s, dt, 102 + i) || !s.armed) return false;
	if (!Advance(s, dt, 102 + steps) || s.armed || s.empowered || s.triggeredByPlayer ||
		s.remaining != 0.f || s.burstAge != 0.f || s.burstFrame != 102 + steps) return false;
	return !Advance(s, dt, 103 + steps) && s.burstAge == dt && s.serial == 95 &&
		s.hits == 0 && s.damageDealt == 0.f && Reaction(s, hero, 3.f, 2.f) == Response::None;
}

constexpr bool JointHitAndRecast() {
	auto s = Prepare();
	if (Reaction(s, nia, 96.f, 96.f) != Response::None || Reaction(s, hero, 96.f, 97.f) != Response::None ||
		Reaction(s, {nia.id, nia.generation + 1}, 96.f, 78.f) != Response::None ||
		Reaction(s, {hero.id, hero.generation + 1}, 96.f, 78.f) != Response::None ||
		Reaction(s, caster, 96.f, 78.f) != Response::None || Reaction(s, rival, 96.f, 78.f) != Response::None)
		return false;
	Respond(s, Reaction(s, nia, 96.f, 78.f));
	if (!s.empowered || s.remaining != s.duration || Reaction(s, nia, 78.f, 60.f) != Response::None)
		return false;
	Respond(s, Reaction(s, hero, 78.f, 64.f));
	if (!s.triggeredByPlayer || s.remaining != kEarlySeconds || !s.empowered ||
		Advance(s, .12f, 101) || Reaction(s, hero, 64.f, 50.f) != Response::None ||
		!Advance(s, .04f, 102) || s.burstFrame != 102 || !s.empowered || !s.triggeredByPlayer) return false;
	s.hits = 2;
	s.damageDealt = 46.f;
	Arm(s, {10, 2}, {0.f, 0.f, 0.f}, 109, 7, 205);
	if (s.sessionId != 12 || !Same(s.player, hero) || !Same(s.nia, nia) || !Same(s.tnt, caster) ||
		s.serial != 109 || s.actionSerial != 7 || s.target.id != 10 || s.castFrame != 205 ||
		!s.armed || s.remaining != kWaitSeconds || s.empowered || s.triggeredByPlayer ||
		s.burstFrame || s.burstAge >= 0.f || s.hits || s.damageDealt != 0.f) return false;
	s.remaining = .03f;
	Respond(s, Reaction(s, hero, 5.f, 0.f));
	return s.remaining == .03f && !s.triggeredByPlayer && Advance(s, .04f, 206);
}

static_assert(std::is_same_v<decltype(std::declval<const EcsWorld&>().ReadTntPractice()), EcsTntPracticeState>);
static_assert(EcsCombatDamageSourceContext{}.delivery == EcsImpactDelivery::Projectile);
static_assert(EcsTntPracticeState{}.sessionId == 0 && !EcsTntPracticeState{}.armed);
static_assert(!Same({}, {}) && !Same({1, 0}, {1, 0}));
static_assert(Inside(Prepare(), {8.f, 2.f, -3.f}) && Inside(Prepare(), {9.48f, 2.f, -3.f}));
static_assert(!Inside(Prepare(), {8.f, 2.f, -3.f + 1.75f * kWaitSeconds}));
static_assert(Inside(Prepare(), {8.f, 2.f, -3.f + 1.75f * (kWaitSeconds - .30f)}));
static_assert(!Inside(Prepare(), {9.8f, 2.f, -1.2f}) && !Inside(Prepare(), {8.f, 5.f, -3.f}));
static_assert(Natural(30) && Natural(60) && Natural(120));
static_assert(JointHitAndRecast());
} // namespace
