/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "RenderScene.h"


namespace {
	DirectX::XMFLOAT4X4 IdentityFloat4x4() {
		DirectX::XMFLOAT4X4 result;
		DirectX::XMStoreFloat4x4(&result, DirectX::XMMatrixIdentity());
		return result;
	}
}

RenderScene::RenderScene() {
	mSubmissions.reserve(32);
	mGltfAssets.reserve(8);
	mStaticModelAssets.reserve(8);
}

void RenderScene::ResetFrame() {
	mSubmissions.clear();
}

RenderAssetHandle RenderScene::RegisterGltfAsset(const GltfRenderAssetDesc& desc) {
	RenderAssetHandle handle = {};
	handle.id = mNextAssetId++;
	mGltfAssets.push_back(desc);
	return handle;
}

RenderAssetHandle RenderScene::RegisterStaticModelAsset(const StaticModelRenderAssetDesc& desc) {
	RenderAssetHandle handle = {};
	handle.id = mNextAssetId++;
	StaticModelRenderAssetDesc storedDesc = desc;
	storedDesc.runtimeAssetId = handle.id;
	mStaticModelAssets.push_back(storedDesc);
	return handle;
}

RenderObjectHandle RenderScene::SubmitSkybox(const char* debugName) {
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	return Submit(RenderObjectKind::Skybox, {}, IdentityFloat4x4(), 0, true, 0.0f, false, 0, ik, ragdoll, debugName);
}

RenderObjectHandle RenderScene::SubmitStaticPbr(const char* debugName) {
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	return Submit(RenderObjectKind::StaticPbr, {}, IdentityFloat4x4(), 0, true, 0.0f, false, 0, ik, ragdoll, debugName);
}

RenderObjectHandle RenderScene::SubmitStaticPbr(const DirectX::XMFLOAT4X4& worldTransform, const char* debugName, uint32_t ownerEntityId) {
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	return Submit(RenderObjectKind::StaticPbr, {}, worldTransform, 0, true, 0.0f, false, 0, ik, ragdoll, debugName, ownerEntityId);
}

RenderObjectHandle RenderScene::SubmitStaticModel(RenderAssetHandle asset, const DirectX::XMFLOAT4X4& worldTransform, const PrimitiveRenderDesc& desc, const char* debugName, uint32_t ownerEntityId) {
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	RenderObjectHandle handle = Submit(RenderObjectKind::StaticModel,
		asset,
		worldTransform,
		0,
		desc.visible,
		0.0f,
		false,
		0,
		ik,
		ragdoll,
		debugName,
		ownerEntityId);
	mSubmissions.back().primitive = desc;
	return handle;
}

RenderObjectHandle RenderScene::SubmitGltfPreview(const GltfRenderInstanceDesc& desc, const char* debugName, uint32_t ownerEntityId) {
	RenderObjectHandle handle = Submit(RenderObjectKind::GltfPreview,
		desc.asset,
		desc.worldTransform,
		desc.instanceKey,
		desc.visible,
		desc.animationTime,
		desc.overrideAnimationTime,
		desc.animationClipIndex,
		desc.ik,
		desc.ragdoll,
		debugName,
		ownerEntityId);
	mSubmissions.back().animationPlayback = desc.animationPlayback;
	mSubmissions.back().authoredSkinPalettes = desc.authoredSkinPalettes;
	mSubmissions.back().authoredMorphWeights = desc.authoredMorphWeights;
	mSubmissions.back().surfaceCuts = desc.surfaceCuts;
	mSubmissions.back().tintLinear = desc.tintLinear;
	mSubmissions.back().rootMotion = desc.rootMotion;
	mSubmissions.back().ragdoll = desc.ragdoll;
	mSubmissions.back().cloth = desc.cloth;
	return handle;
}

RenderObjectHandle RenderScene::SubmitPrimitiveMesh(const DirectX::XMFLOAT4X4& worldTransform, const PrimitiveRenderDesc& desc, const char* debugName, uint32_t ownerEntityId) {
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	RenderObjectHandle handle = Submit(RenderObjectKind::PrimitiveMesh,
		{},
		worldTransform,
		0,
		desc.visible,
		0.0f,
		false,
		0,
		ik,
		ragdoll,
		debugName,
		ownerEntityId);
	mSubmissions.back().primitive = desc;
	return handle;
}

void RenderScene::AppendPrimitiveMeshSubmissions(const std::vector<RenderSubmission>& submissions) {
	if (submissions.empty()) {
		return;
	}
	mSubmissions.reserve(mSubmissions.size() + submissions.size());
	for (const RenderSubmission& source : submissions) {
		RenderSubmission submission = source;
		submission.object.id = mNextObjectId++;
		submission.kind = RenderObjectKind::PrimitiveMesh;
		mSubmissions.push_back(submission);
	}
}

const std::vector<RenderSubmission>& RenderScene::GetSubmissions() const {
	return mSubmissions;
}

std::vector<RenderSubmission>& RenderScene::GetMutableFrameSubmissions() {
	return mSubmissions;
}

const RenderSubmission* RenderScene::FindFirst(RenderObjectKind kind) const {
	for (const RenderSubmission& submission : mSubmissions) {
		if (submission.kind == kind && submission.visible) {
			return &submission;
		}
	}
	return nullptr;
}

const StaticModelRenderAssetDesc* RenderScene::FindStaticModelAsset(RenderAssetHandle asset) const {
	if (!asset.IsValid()) {
		return nullptr;
	}
	for (const StaticModelRenderAssetDesc& desc : mStaticModelAssets) {
		if (desc.runtimeAssetId == asset.id) {
			return &desc;
		}
	}
	return nullptr;
}

size_t RenderScene::GetSubmissionCount(RenderObjectKind kind) const {
	size_t count = 0;
	for (const RenderSubmission& submission : mSubmissions) {
		if (submission.kind == kind && submission.visible) {
			++count;
		}
	}
	return count;
}

RenderObjectHandle RenderScene::Submit(RenderObjectKind kind,
	RenderAssetHandle asset,
	const DirectX::XMFLOAT4X4& worldTransform,
	uint64_t instanceKey,
	bool visible,
	float animationTime,
	bool overrideAnimationTime,
	int animationClipIndex,
	const GltfRenderIkDesc& ik,
	const GltfRenderRagdollDesc& ragdoll,
	const char* debugName,
	uint32_t ownerEntityId) {
	RenderObjectHandle handle = {};
	handle.id = mNextObjectId++;

	RenderSubmission submission = {};
	submission.object = handle;
	submission.asset = asset;
	submission.kind = kind;
	submission.ownerEntityId = ownerEntityId;
	submission.worldTransform = worldTransform;
	submission.instanceKey = instanceKey;
	submission.visible = visible;
	submission.animationTime = animationTime;
	submission.overrideAnimationTime = overrideAnimationTime;
	submission.animationClipIndex = animationClipIndex;
	submission.animationPlayback.primaryClipIndex = animationClipIndex;
	submission.animationPlayback.primaryTime = animationTime;
	submission.animationPlayback.secondaryClipIndex = animationClipIndex;
	submission.animationPlayback.secondaryTime = animationTime;
	submission.animationPlayback.blendWeight = 1.0f;
	submission.animationPlayback.loop = true;
	submission.ik = ik;
	submission.ragdoll = ragdoll;
	submission.debugName = debugName;
	mSubmissions.push_back(submission);
	return handle;
}
