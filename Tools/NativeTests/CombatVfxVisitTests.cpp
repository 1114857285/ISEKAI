#include "../../CombatVfxSceneScope.h"
#include "../../DebugRuntimeSettings.h"
#include "../../EffectsSystem.h"

#include <cstdio>
#include <cstdlib>

// Testing the production CPU queue and reset serial with default settings;
// there is no game/debug host, scene, device or GPU dispatch in this test.
DebugRuntimeSettings& GetDebugRuntimeSettings() {
	static DebugRuntimeSettings defaults{};
	return defaults;
}

static void Require(bool condition, const char* what) {
	if (condition) return;
	std::fprintf(stderr,"FAIL: %s\n",what);
	std::exit(1);
}

int main() {
	using Domain=EcsGameplayEventDomain;
	constexpr CombatVfxSceneScope field{10,0}, first{10,70}, second{10,71}, newWorld{11,0};
	Require(!(field==first) && !(first==second) && !(field==newWorld) && first==first,
		"blade and event-rate caches distinguish field, visit and world");

	CombatVfxHistoryCursor cursor;
	cursor.RebindWorld(field.worldEpoch);
	Require(cursor.Consume(field,1,Domain::Campaign,0), "ordinary impact visible");
	Require(!cursor.Consume(first,2,Domain::Campaign,0), "late field impact hidden during battle");
	Require(!cursor.Consume(first,3,Domain::CloudbreakPractice,0), "unsigned battle effect refused");
	Require(!cursor.Consume(first,4,Domain::CloudbreakPractice,69), "retired siege engine cannot spawn");
	Require(cursor.Consume(first,5,Domain::CloudbreakPractice,70), "current shot and final impact remain visible");
	Require(!cursor.Consume(first,5,Domain::CloudbreakPractice,70), "final impact is not replayed");
	Require(!cursor.Consume(field,6,Domain::CloudbreakPractice,70), "old effect after withdrawal stays gone");
	Require(cursor.Sequence()==6, "rejected records still advance the cursor");
	cursor.RebindWorld(second.worldEpoch);
	Require(cursor.Sequence()==6, "new visit does not rewind world events");
	Require(!cursor.Consume(second,7,Domain::CloudbreakPractice,70), "late shot from previous side cannot start");
	Require(cursor.Consume(second,8,Domain::CloudbreakPractice,71), "current rematch effect admitted");
	Require(!cursor.Consume(newWorld,9,Domain::Campaign,0), "unbound world rejected");
	cursor.RebindWorld(newWorld.worldEpoch);
	Require(cursor.Sequence()==0 && cursor.Consume(newWorld,1,Domain::Campaign,0),
		"new world accepts its own events from sequence one");
	Require(cursor.Consume(newWorld,2,Domain::CompanionPractice,0), "old companion practice still uses its normal view");

	EffectsSystem effects;
	const auto spawn=[&] {
		EffectEvent event{};
		event.type=EffectEventType::MagicAreaImpact;
		effects.Emit(event);
		Require(effects.EmitWeaponTrailSegment({0,0,0},{0,1,0},{1,0,0},{1,1,1,1},.05f,.2f),
			"production ribbon submits its initial endpoints");
		Require(effects.GetStats().queuedEvents==1 && effects.HasRenderableParticles(), "real queue and transient work populated");
	};
	spawn();
	const auto gpuBefore=effects.GetGpuResetSerial();
	effects.Clear();
	Require(effects.GetGpuResetSerial()==gpuBefore+1, "real CPU clear invalidates the previous GPU pool generation");
	Require(effects.IsEnabled() && effects.GetStats().queuedEvents==0 && !effects.HasRenderableParticles() &&
		effects.GetParticles().empty() && effects.GetGpuSpawnBatches().empty() && effects.GetLights().empty(),
		"old queued events, submitted ripples and lights do not survive clear");
	spawn();
	std::puts("Cloudbreak combat VFX scope and production CPU reset passed (no scene, GPU or input).");
}
