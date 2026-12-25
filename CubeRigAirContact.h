#pragma once

#include "CubeRigAnimationSet.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace isekai::character {
enum class AirContactFamily : uint8_t { None, Neutral, Bow, SwordShield, GreatSword, Staff, HandAxe };
enum class AirContactPhase : uint8_t { None, Fall, Land, RunLand };
enum class AirContactSupport : uint8_t { Invalid, Rising, Descending, Floor };

struct AirContactTake {
	const char* path=nullptr;
	float duration=0.f;
	bool looping=false;
	float first=0.f;
	float last=0.f;
	constexpr float Span() const { return (last>0.f ? last : duration)-first; }
	constexpr float Seconds(float progress) const { return first+Span()*progress; }
};

constexpr AirContactFamily AirContactFor(CubeRigV2AnimationSet set,bool standardAmbient) {
	if (set==CubeRigV2AnimationSet::Ambient && standardAmbient) return AirContactFamily::Neutral;
	if (set==CubeRigV2AnimationSet::Archer) return AirContactFamily::Bow;
	if (set==CubeRigV2AnimationSet::SwordShield) return AirContactFamily::SwordShield;
	if (set==CubeRigV2AnimationSet::GreatSword) return AirContactFamily::GreatSword;
	if (set==CubeRigV2AnimationSet::Mage || set==CubeRigV2AnimationSet::Priest ||
		set==CubeRigV2AnimationSet::FrostInvoker || set==CubeRigV2AnimationSet::ReedPriest) return AirContactFamily::Staff;
	if (set==CubeRigV2AnimationSet::HandAxe) return AirContactFamily::HandAxe;
	return AirContactFamily::None;
}

constexpr bool AirContactKeepsWeaponStance(AirContactFamily family) {
	return family==AirContactFamily::Staff || family==AirContactFamily::HandAxe;
}

constexpr bool UsesBattlefieldAirContact(bool isNearLod,bool strategic,AirContactFamily family) {
	// A line soldier can use an authored take without joining the per-actor
	// Adventurer graph or enabling near foot plants and directional blending.
	return isNearLod && !strategic && family!=AirContactFamily::None;
}

constexpr AirContactTake AirContactClip(AirContactFamily family,AirContactPhase phase) {
	if (phase==AirContactPhase::RunLand && family==AirContactFamily::Bow) return {
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/fall_a_land_to_run_forward.cuberigclip",
		28.f/30.f,false,4.f/30.f,21.f/30.f};
	const bool fall=phase==AirContactPhase::Fall;
	if (fall || phase==AirContactPhase::Land) {
		// Only the end of the in-place take transfers cleanly. Earlier keys
		// contain source lift; the actual actor motor already owns that travel.
		// Share the contact key so a stationary touchdown continues the gesture.
		if (family==AirContactFamily::SwordShield) return {
			"Res/Gameplay/CubeRig/Library/Clips/pro_sword_and_shield_pack/sword_and_shield_jump_2.cuberigclip",
			29.f/30.f,false,(fall ? 22.f : 24.f)/30.f,fall ? 24.f/30.f : 0.f};
		if (family==AirContactFamily::GreatSword) return {
			"Res/Gameplay/CubeRig/Library/Clips/great_sword_pack/great_sword_jump_2.cuberigclip",
			.90f,false,(fall ? 18.f : 20.f)/30.f,fall ? 20.f/30.f : 0.f};
		// The root of each standing take is in place. Enter after the
		// authored lift and share the first planted key at the support edge.
		if (family==AirContactFamily::Staff) return {
			"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_jump.cuberigclip",
			71.f/30.f,false,(fall ? 36.f : 38.f)/30.f,(fall ? 38.f : 66.f)/30.f};
		if (family==AirContactFamily::HandAxe) return {
			"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_jump.cuberigclip",
			57.f/30.f,false,(fall ? 32.75f : 33.f)/30.f,(fall ? 33.f : 54.f)/30.f};
	}
	if (phase==AirContactPhase::Fall) {
		if (family==AirContactFamily::Neutral) return {
			"Res/Gameplay/CubeRig/Library/Clips/action_adventure_pack/falling_idle.cuberigclip",.70f,false};
		if (family==AirContactFamily::Bow) return {
			"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/fall_a_loop.cuberigclip",1.0666667f,true};
	}
	// The first key is still identical to the airborne stance. Start on the
	// second source key where the planted foot has reached the floor band.
	if (phase==AirContactPhase::Land && family==AirContactFamily::Bow) return {
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/fall_a_land_to_standing_idle_01.cuberigclip",.70f,false,1.f/30.f};
	return {};
}

constexpr AirContactSupport ReadAirContactSupport(bool grounded,float verticalVelocity) {
	if (grounded) return AirContactSupport::Floor;
	return verticalVelocity<0.f ? AirContactSupport::Descending : AirContactSupport::Rising;
}

// Forward Root-Z growth between keys 4 (first plant) and 21 (gait release)
// of the locked 30 Hz take. The pose sampler inverts its actual key curve.
inline constexpr float kBowRunLandDistance=.8946012f;

inline std::optional<float> ReadBowRunLandingTravel(bool wantsForward,bool jumpOrAim,float dx,float dz,
	float vx,float vz,float fx,float fz,float seconds,float runStart) {
	if (!wantsForward || jumpOrAim || !(seconds>0.f && seconds<=.10f) ||
		!std::isfinite(runStart) || !(runStart>0.f)) return {};
	const float metres=std::hypot(dx,dz), velocity=std::hypot(vx,vz), facing=std::hypot(fx,fz);
	if (!std::isfinite(metres) || !std::isfinite(velocity) || !std::isfinite(facing) || !(facing>0.f) ||
		metres> .70f || metres<=runStart*seconds || velocity<=runStart) return {};
	const float forward=(dx*fx+dz*fz)/facing;
	if (forward<.85f*metres || dx*vx+dz*vz<.85f*metres*velocity) return {}; // no back/side or unrelated shove
	return forward;
}

struct AirContactFrame {
	AirContactPhase phase=AirContactPhase::None;
	float progress=0.f;
};

// Presentation state only. Consumes one descent-to-floor edge; neither its
// phase nor the cooked clip can change the controller position or timeline.
class AirContactState {
public:
	AirContactFrame Update(AirContactFamily family,AirContactSupport support,bool stationary,float dt,
		std::optional<float> forwardRun={}) {
		if (family==AirContactFamily::None || support==AirContactSupport::Invalid ||
			!std::isfinite(dt) || dt<0.f || dt>.10f) { *this={}; return {}; }
		if (family_!=family) { *this={}; family_=family; }
		if (support==AirContactSupport::Rising) { phase_=AirContactPhase::None; time_=metres_=0.f; return {}; }
		if (support==AirContactSupport::Descending) {
			const auto take=AirContactClip(family,AirContactPhase::Fall);
			if (!take.path || !(take.Span()>0.f)) { *this={}; return {}; }
			time_=phase_==AirContactPhase::Fall ? time_+dt : 0.f;
			metres_=0.f;
			phase_=AirContactPhase::Fall;
			time_=take.looping ? std::fmod(time_,take.Span()) : (std::min)(time_,take.Span());
			return {phase_,time_/take.Span()};
		}
		if (family==AirContactFamily::Bow && (phase_==AirContactPhase::Fall || phase_==AirContactPhase::RunLand)) {
			if (!stationary && forwardRun && std::isfinite(*forwardRun) && *forwardRun>0.f && *forwardRun<=.70f && dt>0.f) {
				// The first grounded sample is the contact, not distance
				// already advanced: that step can still straddle the air edge.
				metres_=phase_==AirContactPhase::Fall ? 0.f : metres_+*forwardRun;
				if (metres_<kBowRunLandDistance) {
					phase_=AirContactPhase::RunLand;
					return {phase_,metres_/kBowRunLandDistance};
				}
				phase_=AirContactPhase::None;
				return {};
			}
			if (phase_==AirContactPhase::RunLand) {
				phase_=AirContactPhase::None; // interruption cannot invent a second landing
				return {};
			}
		}
		const auto take=AirContactClip(family,AirContactPhase::Land);
		if (!stationary || !take.path || phase_==AirContactPhase::None) {
			phase_=AirContactPhase::None; time_=0.f; return {};
		}
		time_=phase_==AirContactPhase::Fall ? 0.f : time_+dt;
		if (time_>=take.Span()) { phase_=AirContactPhase::None; return {}; }
		phase_=AirContactPhase::Land;
		return {phase_,time_/take.Span()};
	}
private:
	AirContactFamily family_=AirContactFamily::None;
	AirContactPhase phase_=AirContactPhase::None;
	float time_=0.f,metres_=0.f;
};
}
