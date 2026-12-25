#pragma once
#include "CubeRigClipSampling.h"
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <istream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

// Pure rigid skeleton and V2 sampling shared by player, NPC, battlefield and
// offline tests. Contains no ECS, renderer, asset cache, action clock or LOD.
namespace CubeRigAnimation {
	enum class CubeRigNodeId : uint8_t {
		None,
		Root,
		Hips,
		Spine,
		Chest,
		Neck,
		Head,
		LeftClavicle,
		LeftShoulder,
		LeftElbow,
		LeftWrist,
		LeftHandSocket,
		RightClavicle,
		RightShoulder,
		RightElbow,
		RightWrist,
		RightHandSocket,
		LeftHip,
		LeftKnee,
		LeftAnkle,
		LeftFootSocket,
		RightHip,
		RightKnee,
		RightAnkle,
		RightFootSocket,
		BackSocket,
		WeaponGrip,
		WeaponTip,
		ShieldGrip,
		ShieldFront,
		Count
	};

	struct CubeRigNodeSpec {
		CubeRigNodeId id = CubeRigNodeId::None;
		CubeRigNodeId parent = CubeRigNodeId::None;
		const char* name = "";
		DirectX::XMFLOAT3 restLocalPosition = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 restLocalRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 localTrackAxis = { 0.0f, 1.0f, 0.0f };
		float segmentLength = 0.0f;
	};

	struct CubeRigV1LocalNodePose {
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
		DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
		bool valid = false;
	};

	struct CubeRigV1ModelNodePose {
		DirectX::XMFLOAT4X4 matrix = {};
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		bool valid = false;
	};

	struct CubeRigV1Pose {
		CubeRigV1LocalNodePose local[static_cast<size_t>(CubeRigNodeId::Count)] = {};
		CubeRigV1ModelNodePose model[static_cast<size_t>(CubeRigNodeId::Count)] = {};
	};

	struct CubeRigClipV2Key {
		float time = 0.0f;
		DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
		DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	};

	struct CubeRigClipV2Track {
		std::vector<CubeRigClipV2Key> keys;
		// Load-time data only. Endpoint samples still read the original keys.
		std::vector<DirectX::XMFLOAT4> interpolationRotations;
		CubeRigClipSampling::LoopDelta loopDelta;
		float firstSampleTime = 0.0f;
		float sampleInterval = 0.0f;
		float inverseSampleInterval = 0.0f;
		bool uniformlySampled = false;
		bool sharesAssetTimeline = false;
	};

	struct CubeRigClipV2Marker {
		float time = 0.0f;
		std::string name;
	};

	struct CubeRigClipV2Asset {
		bool attempted = false;
		bool loaded = false;
		std::string name;
		std::string path;
		float duration = 0.0f;
		float sampleRate = 0.0f;
		float rootMotionDistance = 0.0f;
		bool looping = false;
		bool canCloseLoop = false;
		std::array<CubeRigClipV2Track, static_cast<size_t>(CubeRigNodeId::Count)> tracks;
		std::vector<CubeRigClipV2Marker> markers;
		size_t commonTimeline = static_cast<size_t>(CubeRigNodeId::Count);
	};

	constexpr float kCubeRigV1WeaponBladeLength = 1.46f;
	constexpr float kCubeRigV1ShieldFrontOffset = 0.16f;

	inline constexpr CubeRigNodeSpec kCubeRigV1NodeSpecs[] = {
		{ CubeRigNodeId::Root, CubeRigNodeId::None, "Root", { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.0f },
		{ CubeRigNodeId::Hips, CubeRigNodeId::Root, "Hips", { 0.0f, 1.00f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.0f },
		{ CubeRigNodeId::Spine, CubeRigNodeId::Hips, "Spine", { 0.0f, 0.18f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.18f },
		{ CubeRigNodeId::Chest, CubeRigNodeId::Spine, "Chest", { 0.0f, 0.20f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.20f },
		{ CubeRigNodeId::Neck, CubeRigNodeId::Chest, "Neck", { 0.0f, 0.22f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.22f },
		{ CubeRigNodeId::Head, CubeRigNodeId::Neck, "Head", { 0.0f, 0.20f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.20f },
		{ CubeRigNodeId::LeftClavicle, CubeRigNodeId::Chest, "LeftClavicle", { -0.30f, 0.15f, 0.02f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { -1.0f, 0.0f, 0.0f }, 0.30f },
		{ CubeRigNodeId::LeftShoulder, CubeRigNodeId::LeftClavicle, "LeftShoulder", { -0.18f, -0.03f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.18f },
		{ CubeRigNodeId::LeftElbow, CubeRigNodeId::LeftShoulder, "LeftElbow", { 0.0f, -0.36f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.36f },
		{ CubeRigNodeId::LeftWrist, CubeRigNodeId::LeftElbow, "LeftWrist", { 0.0f, -0.34f, 0.03f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.34f },
		{ CubeRigNodeId::LeftHandSocket, CubeRigNodeId::LeftWrist, "LeftHandSocket", { 0.0f, -0.08f, 0.02f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.08f },
		{ CubeRigNodeId::RightClavicle, CubeRigNodeId::Chest, "RightClavicle", { 0.30f, 0.15f, 0.02f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 1.0f, 0.0f, 0.0f }, 0.30f },
		{ CubeRigNodeId::RightShoulder, CubeRigNodeId::RightClavicle, "RightShoulder", { 0.18f, -0.03f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.18f },
		{ CubeRigNodeId::RightElbow, CubeRigNodeId::RightShoulder, "RightElbow", { 0.0f, -0.36f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.36f },
		{ CubeRigNodeId::RightWrist, CubeRigNodeId::RightElbow, "RightWrist", { 0.0f, -0.34f, 0.03f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.34f },
		{ CubeRigNodeId::RightHandSocket, CubeRigNodeId::RightWrist, "RightHandSocket", { 0.0f, -0.08f, 0.02f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.08f },
		{ CubeRigNodeId::LeftHip, CubeRigNodeId::Hips, "LeftHip", { -0.17f, -0.08f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.08f },
		{ CubeRigNodeId::LeftKnee, CubeRigNodeId::LeftHip, "LeftKnee", { 0.0f, -0.41f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.41f },
		{ CubeRigNodeId::LeftAnkle, CubeRigNodeId::LeftKnee, "LeftAnkle", { 0.0f, -0.38f, 0.06f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.38f },
		{ CubeRigNodeId::LeftFootSocket, CubeRigNodeId::LeftAnkle, "LeftFootSocket", { 0.0f, -0.04f, 0.10f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, 0.10f },
		{ CubeRigNodeId::RightHip, CubeRigNodeId::Hips, "RightHip", { 0.17f, -0.08f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.08f },
		{ CubeRigNodeId::RightKnee, CubeRigNodeId::RightHip, "RightKnee", { 0.0f, -0.41f, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.41f },
		{ CubeRigNodeId::RightAnkle, CubeRigNodeId::RightKnee, "RightAnkle", { 0.0f, -0.38f, 0.06f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, -1.0f, 0.0f }, 0.38f },
		{ CubeRigNodeId::RightFootSocket, CubeRigNodeId::RightAnkle, "RightFootSocket", { 0.0f, -0.04f, 0.10f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, 0.10f },
		{ CubeRigNodeId::BackSocket, CubeRigNodeId::Chest, "BackSocket", { 0.0f, -0.04f, -0.26f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, -1.0f }, 0.26f },
		{ CubeRigNodeId::WeaponGrip, CubeRigNodeId::RightHandSocket, "WeaponGrip", { 0.04f, 0.0f, 0.08f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, 0.08f },
		{ CubeRigNodeId::WeaponTip, CubeRigNodeId::WeaponGrip, "WeaponTip", { 0.0f, kCubeRigV1WeaponBladeLength, 0.0f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 1.0f, 0.0f }, kCubeRigV1WeaponBladeLength },
		{ CubeRigNodeId::ShieldGrip, CubeRigNodeId::LeftHandSocket, "ShieldGrip", { -0.05f, 0.10f, 0.22f }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, 0.22f },
		{ CubeRigNodeId::ShieldFront, CubeRigNodeId::ShieldGrip, "ShieldFront", { 0.0f, 0.0f, kCubeRigV1ShieldFrontOffset }, { 0.0f, 0.0f, 0.0f, 1.0f }, { 0.0f, 0.0f, 1.0f }, kCubeRigV1ShieldFrontOffset },
	};

	// FK is one parent-first pass; reject duplicate, skipped, cyclic or
	// out-of-order joints at compile time instead of sampling stale ancestors.
	static_assert([]() constexpr {
		if (std::size(kCubeRigV1NodeSpecs) + 1 != static_cast<size_t>(CubeRigNodeId::Count)) return false;
		for (size_t i = 0; i < std::size(kCubeRigV1NodeSpecs); ++i) {
			const auto& joint = kCubeRigV1NodeSpecs[i];
			const auto parent = static_cast<size_t>(joint.parent);
			if (static_cast<size_t>(joint.id) != i + 1 || parent >= i + 1 || (i == 0) != (parent == 0)) return false;
		}
		return true;
	}(), "CubeRig hierarchy must be contiguous with one root and parent-before-child order");
	inline const CubeRigNodeSpec* FindCubeRigNodeSpec(CubeRigNodeId id) {
		const size_t index = static_cast<size_t>(id);
		return index > 0 && index <= std::size(kCubeRigV1NodeSpecs) ? &kCubeRigV1NodeSpecs[index - 1] : nullptr;
	}
	inline const char* CubeRigNodeName(CubeRigNodeId id) {
		const auto* spec = FindCubeRigNodeSpec(id);
		return spec ? spec->name : "None";
	}

	inline size_t CubeRigNodeIndex(CubeRigNodeId id) {
		return static_cast<size_t>(id);
	}

	inline bool CubeRigNodeIndexValid(CubeRigNodeId id) {
		const size_t index = CubeRigNodeIndex(id);
		return id != CubeRigNodeId::None && index < CubeRigNodeIndex(CubeRigNodeId::Count);
	}

	inline DirectX::XMFLOAT4 CubeRigNormalizeQuaternionOrIdentity(const DirectX::XMFLOAT4& q) {
		const float lengthSq = q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w;
		if (!std::isfinite(lengthSq) || lengthSq <= 1.0e-8f) {
			return { 0.0f, 0.0f, 0.0f, 1.0f };
		}
		DirectX::XMFLOAT4 result = {};
		DirectX::XMStoreFloat4(&result, DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&q)));
		return result;
	}

	inline DirectX::XMFLOAT4 CubeRigSlerpNormalizedShortest(
		DirectX::FXMVECTOR qFrom, DirectX::FXMVECTOR normalizedTo,float weight) {
		DirectX::XMVECTOR qTo=normalizedTo;
		if (DirectX::XMVectorGetX(DirectX::XMVector4Dot(qFrom, qTo)) < 0.0f) {
			qTo = DirectX::XMVectorNegate(qTo);
		}
		DirectX::XMFLOAT4 result = {};
		DirectX::XMStoreFloat4(
			&result,
			DirectX::XMQuaternionNormalize(DirectX::XMQuaternionSlerp(qFrom, qTo, weight)));
		return result;
	}

	inline DirectX::XMFLOAT4 CubeRigSlerpShortest(
		const DirectX::XMFLOAT4& from,const DirectX::XMFLOAT4& to,float weight) {
		return CubeRigSlerpNormalizedShortest(DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&from)),
			DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&to)),weight);
	}

	inline float CubeRigClamp01(float value) {
		if (!std::isfinite(value)) {
			return 0.0f;
		}
		return (std::max)(0.0f, (std::min)(1.0f, value));
	}

	inline float CubeRigLerp(float from, float to, float weight) {
		return from + (to - from) * weight;
	}

	inline CubeRigNodeId CubeRigNodeIdFromName(const std::string& name) {
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (_stricmp(spec.name, name.c_str()) == 0) {
				return spec.id;
			}
		}
		return CubeRigNodeId::None;
	}

	inline bool ReadCubeRigClipV2(CubeRigClipV2Asset& asset, std::istream& input) {
		std::string token;
		int version = 0;
		if (!(input >> token >> version) || token != "CUBERIG_CLIP" || version != 2) {
			std::printf("[CubeRigClipV2] Invalid header: %s\n", asset.path.c_str());
			return false;
		}
		CubeRigNodeId currentNode = CubeRigNodeId::None;
		bool parseValid = true;
		bool endFound = false;
		std::array<bool, static_cast<size_t>(CubeRigNodeId::Count)> seen = {};
		while (parseValid && input >> token) {
			if (token == "clip") {
				input >> asset.name;
			}
			else if (token == "source") {
				std::string ignored;
				std::getline(input, ignored);
			}
			else if (token == "sourceFrames") {
				float ignoredStart = 0.0f;
				float ignoredEnd = 0.0f;
				input >> ignoredStart >> ignoredEnd;
			}
			else if (token == "sourceFps" || token == "motionScale") {
				float ignored = 0.0f;
				input >> ignored;
			}
			else if (token == "duration") {
				input >> asset.duration;
			}
			else if (token == "sampleRate") {
				input >> asset.sampleRate;
			}
			else if (token == "looping") {
				int looping = 0;
				input >> looping;
				asset.looping = looping != 0;
			}
			else if (token == "rootMotionDistance") {
				input >> asset.rootMotionDistance;
			}
			else if (token == "space") {
				std::string space;
				input >> space;
				parseValid = space == "cubeRigLocalQuaternion";
			}
			else if (token == "marker") {
				CubeRigClipV2Marker marker = {};
				input >> marker.time >> marker.name;
				if (std::isfinite(marker.time) && !marker.name.empty()) {
					asset.markers.push_back(std::move(marker));
				}
			}
			else if (token == "node") {
				std::string nodeName;
				input >> nodeName;
				if (currentNode != CubeRigNodeId::None) { parseValid = false; continue; }
				currentNode = CubeRigNodeIdFromName(nodeName);
				parseValid = CubeRigNodeIndexValid(currentNode) && !seen[CubeRigNodeIndex(currentNode)];
				if (parseValid) seen[CubeRigNodeIndex(currentNode)] = true;
			}
			else if (token == "endnode") {
				parseValid = currentNode != CubeRigNodeId::None;
				currentNode = CubeRigNodeId::None;
			}
			else if (token == "key") {
				CubeRigClipV2Key key = {};
				std::string positionLabel;
				std::string rotationLabel;
				input >> key.time
					>> positionLabel
					>> key.position.x >> key.position.y >> key.position.z
					>> rotationLabel
					>> key.rotation.x >> key.rotation.y >> key.rotation.z >> key.rotation.w;
				const bool finite = std::isfinite(key.time) &&
					std::isfinite(key.position.x) && std::isfinite(key.position.y) && std::isfinite(key.position.z) &&
					std::isfinite(key.rotation.x) && std::isfinite(key.rotation.y) &&
					std::isfinite(key.rotation.z) && std::isfinite(key.rotation.w);
				const float normSq = DirectX::XMVectorGetX(DirectX::XMVector4LengthSq(DirectX::XMLoadFloat4(&key.rotation)));
				parseValid = input && CubeRigNodeIndexValid(currentNode) &&
					positionLabel == "pos" && rotationLabel == "rot" && finite && std::isfinite(normSq) && normSq > 1.0e-8f;
				if (parseValid && CubeRigNodeIndexValid(currentNode)) {
					auto& keys = asset.tracks[CubeRigNodeIndex(currentNode)].keys;
					if (!keys.empty() && key.time <= keys.back().time) { parseValid = false; continue; }
					key.rotation = CubeRigNormalizeQuaternionOrIdentity(key.rotation);
					keys.push_back(key);
				}
			}
			else if (token == "endclip") {
				endFound = currentNode == CubeRigNodeId::None;
				break;
			}
			else {
				parseValid = false;
			}
		}

		if (!parseValid || !endFound || !std::isfinite(asset.duration) || asset.duration <= 0.0f) {
			std::printf("[CubeRigClipV2] Parse failed: %s\n", asset.path.c_str());
			return false;
		}
		asset.canCloseLoop = asset.looping;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			CubeRigClipV2Track& track = asset.tracks[CubeRigNodeIndex(spec.id)];
			const std::vector<CubeRigClipV2Key>& keys = track.keys;
			if (keys.size() < 2 || keys.front().time < -0.0001f || keys.back().time > asset.duration + 0.001f) {
				std::printf("[CubeRigClipV2] Incomplete track %s in %s\n", spec.name, asset.path.c_str());
				return false;
			}
			// CubeRig clips are already offline-baked assets. Record their dense,
			// uniform frame layout once at load time so runtime sampling can index
			// adjacent frames directly instead of binary-searching every bone track.
			track.firstSampleTime = keys.front().time;
			track.sampleInterval = (keys.back().time - keys.front().time) /
				static_cast<float>(keys.size() - 1u);
			track.uniformlySampled = std::isfinite(track.sampleInterval) && track.sampleInterval > 0.000001f;
			if (track.uniformlySampled) {
				const float timeTolerance = (std::max)(0.0001f, track.sampleInterval * 0.0025f);
				for (size_t keyIndex = 1; keyIndex < keys.size(); ++keyIndex) {
					const float expectedTime = track.firstSampleTime +
						track.sampleInterval * static_cast<float>(keyIndex);
					if (std::abs(keys[keyIndex].time - expectedTime) > timeTolerance) {
						track.uniformlySampled = false;
						break;
					}
				}
			}
			track.inverseSampleInterval = track.uniformlySampled ? 1.0f / track.sampleInterval : 0.0f;
			if (asset.canCloseLoop && spec.id != CubeRigNodeId::Root) {
				asset.canCloseLoop = CubeRigClipSampling::Measure(
					keys.front().position, keys.front().rotation,
					keys.back().position, keys.back().rotation, track.loopDelta);
			}
			// Baked sockets and bind-pose bones often repeat an identical rigid
			// transform at every key. Collapse them only after validating all keys.
			const auto& a = keys.front();
			const bool constant = std::all_of(keys.begin() + 1, keys.end(), [&](const CubeRigClipV2Key& b) {
				return a.position.x == b.position.x && a.position.y == b.position.y && a.position.z == b.position.z &&
					a.rotation.x == b.rotation.x && a.rotation.y == b.rotation.y &&
					a.rotation.z == b.rotation.z && a.rotation.w == b.rotation.w;
			});
			if (constant) {
				std::vector<CubeRigClipV2Key>(1u, a).swap(track.keys);
				track.uniformlySampled = false;
			}
		}
		// Bones in a baked take usually have exactly the same timeline. Prove
		// the key times match before sharing bracket/weight calculations, not
		// merely the nominal rate (shortened and irregular tracks remain legal).
		asset.commonTimeline=asset.tracks.size();
		size_t commonTracks=0;
		for (const auto& spec : kCubeRigV1NodeSpecs) {
			const auto index=CubeRigNodeIndex(spec.id);
			auto& track=asset.tracks[index];
			track.sharesAssetTimeline=false;
			track.interpolationRotations.clear();
			if (track.keys.size()<2) continue;
			track.interpolationRotations.resize(track.keys.size());
			for (size_t i=0;i<track.keys.size();++i) {
				DirectX::XMStoreFloat4(&track.interpolationRotations[i],
					DirectX::XMQuaternionNormalize(DirectX::XMLoadFloat4(&track.keys[i].rotation)));
			}
			if (asset.commonTimeline==asset.tracks.size()) asset.commonTimeline=index;
			const auto& timeline=asset.tracks[asset.commonTimeline];
			track.sharesAssetTimeline=track.uniformlySampled==timeline.uniformlySampled &&
				track.keys.size()==timeline.keys.size() && std::equal(track.keys.begin(),track.keys.end(),timeline.keys.begin(),
					[](const CubeRigClipV2Key& a,const CubeRigClipV2Key& b){return std::memcmp(&a.time,&b.time,sizeof(float))==0;});
			if (track.sharesAssetTimeline) ++commonTracks;
		}
		if (commonTracks<2) asset.commonTimeline=asset.tracks.size();
		asset.loaded = true;
		std::printf(
			"[CubeRigClipV2] Loaded %s duration=%.3f root=%.3f\n",
			asset.name.c_str(),
			asset.duration,
			asset.rootMotionDistance);
		return true;
	}

	inline float CubeRigClipV2LocomotionPhaseTime(
		const CubeRigClipV2Asset& asset,
		float normalizedPhase) {
		if (!asset.loaded || asset.duration <= 0.0f) {
			return 0.0f;
		}
		const float phase = std::fmod((std::max)(0.0f, normalizedPhase), 1.0f);
		float leftPlant = -1.0f;
		float rightPlant = -1.0f;
		for (const CubeRigClipV2Marker& marker : asset.markers) {
			if (_stricmp(marker.name.c_str(), "LeftFootPlant") == 0) {
				leftPlant = marker.time;
			}
			else if (_stricmp(marker.name.c_str(), "RightFootPlant") == 0) {
				rightPlant = marker.time;
			}
		}
		if (leftPlant < 0.0f || rightPlant < 0.0f) {
			return phase * asset.duration;
		}

		const auto wrapTime = [&](float time) {
			float wrapped = std::fmod(time, asset.duration);
			if (wrapped < 0.0f) {
				wrapped += asset.duration;
			}
			return wrapped;
		};
		leftPlant = wrapTime(leftPlant);
		rightPlant = wrapTime(rightPlant);
		float leftToRight = wrapTime(rightPlant - leftPlant);
		if (leftToRight <= 0.001f || leftToRight >= asset.duration - 0.001f) {
			// Coincident plant estimates do not establish two contacts; keep a
			// continuous unwarped stride instead of replaying half the cycle.
			return wrapTime(leftPlant + phase * asset.duration);
		}
		const float rightToLeft = asset.duration - leftToRight;
		const float sampleTime = phase < 0.5f
			? leftPlant + leftToRight * (phase * 2.0f)
			: rightPlant + rightToLeft * ((phase - 0.5f) * 2.0f);
		return wrapTime(sampleTime);
	}

	struct CubeRigTrackSampleSpan { size_t first=0,second=0; float weight=0.f; };

	// Call only for a nonempty, validated/ordered track. A collapsed span
	// represents precisely the old endpoint path, not an interpolation at t=0.
	inline CubeRigTrackSampleSpan ResolveCubeRigTrackSampleSpan(const CubeRigClipV2Track& track,float sampleTime) {
		if (sampleTime <= track.keys.front().time || track.keys.size() == 1) {
			return {};
		}
		if (sampleTime >= track.keys.back().time) {
			const size_t last=track.keys.size()-1;
			return {last,last,0.f};
		}
		std::vector<CubeRigClipV2Key>::const_iterator next;
		std::vector<CubeRigClipV2Key>::const_iterator previous;
		if (track.uniformlySampled) {
			const float framePosition = (sampleTime - track.firstSampleTime) * track.inverseSampleInterval;
			const size_t previousIndex = (std::min)(
				track.keys.size() - 2u,
				static_cast<size_t>((std::max)(0.0f, std::floor(framePosition))));
			previous = track.keys.begin() + previousIndex;
			next = previous + 1;
		}
		else {
			next = std::lower_bound(
				track.keys.begin() + 1,
				track.keys.end(),
				sampleTime,
				[](const CubeRigClipV2Key& key, float time) { return key.time < time; });
			previous = next - 1;
		}
		const float interval = (std::max)(0.000001f, next->time - previous->time);
		const float weight = CubeRigClamp01((sampleTime - previous->time) / interval);
		return {static_cast<size_t>(previous-track.keys.begin()),static_cast<size_t>(next-track.keys.begin()),weight};
	}

	inline bool SampleCubeRigTrackSpan(const CubeRigClipV2Track& track,const CubeRigTrackSampleSpan& span,
		CubeRigV1LocalNodePose& outPose) {
		const auto& a=track.keys[span.first];
		const auto& b=track.keys[span.second];
		const float weight=span.weight;
		if (span.first==span.second) {
			outPose.position=a.position;
			outPose.rotation=a.rotation;
			outPose.scale={1.f,1.f,1.f};
			outPose.valid=true;
			return true;
		}
		outPose.position = {
			CubeRigLerp(a.position.x,b.position.x,weight),
			CubeRigLerp(a.position.y,b.position.y,weight),
			CubeRigLerp(a.position.z,b.position.z,weight)
		};
		outPose.rotation=track.interpolationRotations.size()==track.keys.size()
			? CubeRigSlerpNormalizedShortest(DirectX::XMLoadFloat4(&track.interpolationRotations[span.first]),
				DirectX::XMLoadFloat4(&track.interpolationRotations[span.second]),weight)
			: CubeRigSlerpShortest(a.rotation,b.rotation,weight);
		outPose.scale = { 1.0f, 1.0f, 1.0f };
		outPose.valid = true;
		return true;
	}

	inline bool SampleCubeRigClipV2Track(const CubeRigClipV2Track& track,float sampleTime,CubeRigV1LocalNodePose& outPose) {
		if (track.keys.empty()) return false;
		return SampleCubeRigTrackSpan(track,ResolveCubeRigTrackSampleSpan(track,sampleTime),outPose);
	}

	inline bool SampleCubeRigClipV2Pose(
		const CubeRigClipV2Asset& asset,
		float timeSeconds,
		bool removeHorizontalRootMotion,
		CubeRigV1Pose& outPose,
		CubeRigClipSampling::Playback usage = CubeRigClipSampling::Playback::AuthoredCycle) {
		if (!asset.loaded || asset.duration <= 0.0f) {
			return false;
		}
		const float sampleTime = CubeRigClipSampling::Seconds(timeSeconds, asset.duration, asset.looping, usage);
		const bool loopPose = asset.canCloseLoop && usage == CubeRigClipSampling::Playback::AuthoredCycle;
		const float loopWeight = loopPose ? CubeRigClipSampling::ClosureWeight(sampleTime / asset.duration) : 0.0f;
		const bool shared=asset.commonTimeline<asset.tracks.size() && !asset.tracks[asset.commonTimeline].keys.empty();
		const auto common=shared ? ResolveCubeRigTrackSampleSpan(asset.tracks[asset.commonTimeline],sampleTime)
			: CubeRigTrackSampleSpan{};
		bool sampled = true;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& track=asset.tracks[i];
			CubeRigV1LocalNodePose local = {};
			const auto ok=shared && track.sharesAssetTimeline && common.second<track.keys.size()
				? SampleCubeRigTrackSpan(track,common,local) : SampleCubeRigClipV2Track(track,sampleTime,local);
			if (!ok) {
				sampled = false;
				continue;
			}
			if (removeHorizontalRootMotion && spec.id == CubeRigNodeId::Root) {
				local.position.x = spec.restLocalPosition.x;
				local.position.z = spec.restLocalPosition.z;
			}
			if (loopPose) {
				CubeRigClipSampling::Apply(track.loopDelta, loopWeight,
					local.position, local.rotation);
			}
			outPose.local[i] = local;
			outPose.model[i] = {};
		}
		return sampled;
	}

	inline DirectX::XMMATRIX CubeRigLocalPoseMatrix(const CubeRigV1LocalNodePose& pose) {
		const DirectX::XMFLOAT4 rotation = CubeRigNormalizeQuaternionOrIdentity(pose.rotation);
		const DirectX::XMMATRIX scale = DirectX::XMMatrixScaling(pose.scale.x, pose.scale.y, pose.scale.z);
		const DirectX::XMMATRIX rotate = DirectX::XMMatrixRotationQuaternion(DirectX::XMLoadFloat4(&rotation));
		const DirectX::XMMATRIX translate = DirectX::XMMatrixTranslation(pose.position.x, pose.position.y, pose.position.z);
		return scale * rotate * translate;
	}

	template<class MakeLocalMatrix>
	inline bool EvaluateCubeRigV1ModelPoseUsing(CubeRigV1Pose& pose,MakeLocalMatrix makeLocalMatrix) {
		bool valid = true;
		for (const CubeRigNodeSpec& spec : kCubeRigV1NodeSpecs) {
			if (!CubeRigNodeIndexValid(spec.id)) {
				valid = false;
				continue;
			}
			const size_t index = CubeRigNodeIndex(spec.id);
			pose.model[index].valid = false;
			if (!pose.local[index].valid) {
				valid = false;
				continue;
			}

			DirectX::XMMATRIX modelMatrix = makeLocalMatrix(pose.local[index]);
			if (spec.parent != CubeRigNodeId::None) {
				if (!CubeRigNodeIndexValid(spec.parent)) {
					valid = false;
					continue;
				}
				const size_t parentIndex = CubeRigNodeIndex(spec.parent);
				if (!pose.model[parentIndex].valid) {
					valid = false;
					continue;
				}
				modelMatrix = modelMatrix * DirectX::XMLoadFloat4x4(&pose.model[parentIndex].matrix);
			}

			CubeRigV1ModelNodePose& model = pose.model[index];
			DirectX::XMStoreFloat4x4(&model.matrix, modelMatrix);
			model.position = { model.matrix._41, model.matrix._42, model.matrix._43 };
			model.valid = true;
		}
		return valid;
	}

	inline bool EvaluateCubeRigV1ModelPose(CubeRigV1Pose& pose) {
		return EvaluateCubeRigV1ModelPoseUsing(pose,CubeRigLocalPoseMatrix);
	}
} // namespace CubeRigAnimation
