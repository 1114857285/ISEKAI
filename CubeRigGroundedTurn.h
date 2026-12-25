#pragma once

#include "CubeRigAirContact.h"
#include <array>

namespace isekai::character {
enum class GroundTurnDirection : uint8_t { None, Left, Right };
struct GroundTurnFrame {
	AirContactFamily family=AirContactFamily::None;
	GroundTurnDirection side=GroundTurnDirection::None;
	float sweep=0.f, weight=0.f;
	bool Active() const { return side!=GroundTurnDirection::None && weight>0.f; }
};

struct GroundTurnTake {
	const char* path=nullptr;
	unsigned endFrame=0;
	std::array<unsigned,5> turningKeys{};
	unsigned referenceEndFrame=0; // 0 uses the published end of the clip
	float ReferenceEndSeconds() const { return (referenceEndFrame ? referenceEndFrame : endFrame)/30.f; }
	float Seconds(float sweep) const {
		if (!std::isfinite(sweep)) return 0.f;
		const auto x=std::clamp(sweep,0.f,1.f)*4.f;
		const auto i=(std::min)(static_cast<unsigned>(x),3u);
		return (turningKeys[i]+(turningKeys[i+1]-turningKeys[i])*(x-i))/30.f;
	}
};

constexpr GroundTurnTake GroundTurnClip(AirContactFamily family,GroundTurnDirection side) {
	if (side==GroundTurnDirection::None) return {};
	const bool left=side==GroundTurnDirection::Left;
	// Source keys where the pelvis crosses approximately 0, 22.5, 45,
	// 67.5 and 88 degrees. The takes have unequal lead-ins and speed.
	if (family==AirContactFamily::Bow) return left ? GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/standing_turn_90_left.cuberigclip",
		38,{0,6,14,25,37}} : GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_longbow_pack/standing_turn_90_right.cuberigclip",
		33,{0,8,16,25,32}};
	if (family==AirContactFamily::Staff) return left ? GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_turn_left_90.cuberigclip",
		56,{0,12,20,28,48}} : GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_magic_pack/standing_turn_right_90.cuberigclip",
		49,{0,11,19,26,37}};
	if (family==AirContactFamily::HandAxe) return left ? GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_turn_left_90.cuberigclip",
		53,{0,20,36,44,50}} : GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/pro_melee_axe_pack/standing_turn_right_90.cuberigclip",
		49,{0,12,19,26,41}};
	if (family==AirContactFamily::SwordShield || family==AirContactFamily::GreatSword) return left ? GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/basic_locomotion_pack/left_turn_90.cuberigclip",
		28,{0,7,16,20,27}} : GroundTurnTake{
		"Res/Gameplay/CubeRig/Library/Clips/basic_locomotion_pack/right_turn_90.cuberigclip",
		28,{0,10,15,18,23},23}; // the full right take continues beyond 100 degrees
	return {};
}

constexpr bool GroundTurnSupports(AirContactFamily family) {
	return GroundTurnClip(family,GroundTurnDirection::Left).path &&
		GroundTurnClip(family,GroundTurnDirection::Right).path;
}

constexpr bool UsesBattlefieldGroundTurn(bool isNearLod,bool strategic,bool nearFootwork,
	bool releasedSiegeNpc,AirContactFamily family) {
	return isNearLod && !strategic && (nearFootwork || releasedSiegeNpc) && GroundTurnSupports(family);
}

inline bool GroundTurnAIStopped(bool hold,float driveX,float driveZ,float actualX,float actualZ) {
	return hold && driveX*driveX+driveZ*driveZ<=.06f*.06f &&
		actualX*actualX+actualZ*actualZ<=.15f*.15f;
}

inline float GroundTurnSmooth(float t) {
	t=std::clamp(t,0.f,1.f);
	return t*t*(3.f-2.f*t);
}

// Render-only. No requested/camera yaw, ground motion, or authored Root
// transform is authoritative. Loss of eligibility cancels the whole cue.
class GroundTurnState {
public:
	GroundTurnFrame Update(AirContactFamily family,float bodyYaw,bool eligible,float dt) {
		constexpr float quarter=1.570796327f, full=4.f*quarter;
		if (!eligible || !GroundTurnSupports(family) || !std::isfinite(bodyYaw) ||
			!std::isfinite(dt) || dt<0.f || dt>.10f) { *this={}; return {}; }
		if (family!=frame_.family) {
			*this={};
			frame_.family=family;
			yaw_=bodyYaw;
			return frame_;
		}
		if (dt==0.f) return frame_;
		const float angle=std::remainder(bodyYaw-yaw_,full);
		yaw_=bodyYaw;
		if (std::fabs(angle)>quarter) {
			frame_.side=GroundTurnDirection::None;
			frame_.sweep=frame_.weight=quiet_=0.f;
			return frame_;
		}
		if (std::fabs(angle)>.002f) {
			const auto side=angle<0.f ? GroundTurnDirection::Left : GroundTurnDirection::Right;
			if (side!=frame_.side || frame_.sweep>=1.f) frame_.sweep=0.f;
			frame_.sweep=(std::min)(1.f,frame_.sweep+std::fabs(angle)/quarter);
			frame_.side=side;
			quiet_=0.f;
		} else quiet_+=dt;
		constexpr float release=.16f;
		if (quiet_>=release || frame_.side==GroundTurnDirection::None) {
			frame_.side=GroundTurnDirection::None;
			frame_.sweep=frame_.weight=0.f;
			return frame_;
		}
		frame_.weight=GroundTurnSmooth((frame_.sweep-.07f)/.16f)*
			GroundTurnSmooth((1.f-frame_.sweep)/.20f)*GroundTurnSmooth(1.f-quiet_/release);
		return frame_;
	}
private:
	GroundTurnFrame frame_{};
	float yaw_=0.f, quiet_=0.f;
};
}
