#pragma once
#include "GameplayTestLevel.h"
#include "CubeRigAnimationRuntime.h"
namespace CubeMesh {
using namespace CubeRigAnimation;
	struct NodeCopy {
		CubeRigV2BattlefieldNode output;
		CubeRigNodeId source;
	};
	inline constexpr NodeCopy kNodeCopies[] = {
		{ CubeRigV2BattlefieldNode::Hips, CubeRigNodeId::Hips },
		{ CubeRigV2BattlefieldNode::Spine, CubeRigNodeId::Spine },
		{ CubeRigV2BattlefieldNode::Chest, CubeRigNodeId::Chest },
		{ CubeRigV2BattlefieldNode::Neck, CubeRigNodeId::Neck },
		{ CubeRigV2BattlefieldNode::Head, CubeRigNodeId::Head },
		{ CubeRigV2BattlefieldNode::LeftClavicle, CubeRigNodeId::LeftClavicle },
		{ CubeRigV2BattlefieldNode::LeftShoulder, CubeRigNodeId::LeftShoulder },
		{ CubeRigV2BattlefieldNode::LeftElbow, CubeRigNodeId::LeftElbow },
		{ CubeRigV2BattlefieldNode::LeftWrist, CubeRigNodeId::LeftWrist },
		{ CubeRigV2BattlefieldNode::RightClavicle, CubeRigNodeId::RightClavicle },
		{ CubeRigV2BattlefieldNode::RightShoulder, CubeRigNodeId::RightShoulder },
		{ CubeRigV2BattlefieldNode::RightElbow, CubeRigNodeId::RightElbow },
		{ CubeRigV2BattlefieldNode::RightWrist, CubeRigNodeId::RightWrist },
		{ CubeRigV2BattlefieldNode::LeftHip, CubeRigNodeId::LeftHip },
		{ CubeRigV2BattlefieldNode::LeftKnee, CubeRigNodeId::LeftKnee },
		{ CubeRigV2BattlefieldNode::LeftAnkle, CubeRigNodeId::LeftAnkle },
		{ CubeRigV2BattlefieldNode::LeftFoot, CubeRigNodeId::LeftFootSocket },
		{ CubeRigV2BattlefieldNode::RightHip, CubeRigNodeId::RightHip },
		{ CubeRigV2BattlefieldNode::RightKnee, CubeRigNodeId::RightKnee },
		{ CubeRigV2BattlefieldNode::RightAnkle, CubeRigNodeId::RightAnkle },
		{ CubeRigV2BattlefieldNode::RightFoot, CubeRigNodeId::RightFootSocket },
		{ CubeRigV2BattlefieldNode::WeaponGrip, CubeRigNodeId::WeaponGrip },
		{ CubeRigV2BattlefieldNode::ShieldGrip, CubeRigNodeId::ShieldGrip }
	};
constexpr CubeRigV2BattlefieldNode SkinNode(CubeRigNodeId id) noexcept {
    for (const auto& m : kNodeCopies) if (m.source==id) return m.output;
    return CubeRigV2BattlefieldNode::Count;
}
static_assert([]() constexpr {
    if (std::size(kNodeCopies)!=static_cast<size_t>(CubeRigV2BattlefieldNode::Count)) return false;
    for (size_t i=0;i<std::size(kNodeCopies);++i) if (static_cast<size_t>(kNodeCopies[i].output)!=i||
        SkinNode(kNodeCopies[i].source)!=kNodeCopies[i].output) return false;
    return true;
}(),"Every renderer joint must have exactly one canonical binding");
inline bool PublishSkin(const CubeRigV1Pose& sampledPose,CubeRigV2BattlefieldPose& outPose) {
	for (const NodeCopy& copy : kNodeCopies) {
		const auto& model = sampledPose.model[CubeRigNodeIndex(copy.source)];
		if (!model.valid) {
			return false;
		}
		CubeRigV2BattlefieldNodePose& output = outPose.nodes[static_cast<size_t>(copy.output)];
		output.modelMatrix = model.matrix;
		output.valid = true;
	}
	outPose.valid = true;
	return true;
}
}
