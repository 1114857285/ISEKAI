#pragma once

#include "CharacterAnimationStateMachine.h"
#include "CubeRigAnimationRuntime.h"
#include "CubeRigLibraryDetail.h"
#include "GameplayTestLevel.h"

// Allocated only for the local player and eligible visible Near adventurers. It must
// never be cached with reusable pose samples or passed into a hitbox query.
struct CubeRigV2AdventurerAnimationState {
	isekai::character::AnimationTransitionState transition = {};
	CubeRigAnimation::CubeRigV1Pose previousOutput = {};
	CubeRigAnimation::CubeRigV1Pose entryPose = {};
	float poseBlendWeight = 1.0f;
	CubeRigLibrary::DigitTransition digits;
	bool captureDigits = false;
};

bool SampleCubeRigV2AdventurerPose(
	const CubeRigV2BattlefieldPoseRequest& request,
	const isekai::character::AnimationPresentationIdentity& identity,
	double presentationSeconds,
	CubeRigV2AdventurerAnimationState& state,
	CubeRigV2BattlefieldPose& output);
