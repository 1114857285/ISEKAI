/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <memory>

#define AI_NATIVE_GLTF_INSTANCE_TINT_VERSION 1

#include <DirectXMath.h>
#include <cstdint>
#include <string>
#include <vector>

#include "PrimitiveMeshFactory.h"
#include "RigidSurfaceCut.h"

struct RenderAssetHandle {
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
};

struct RenderObjectHandle {
	uint32_t id = 0;
	bool IsValid() const { return id != 0; }
};

enum class RenderObjectKind {
	Unknown,
	Skybox,
	StaticPbr,
	StaticModel,
	GltfPreview,
	PrimitiveMesh
};

enum PrimitiveMaterialFlags : uint32_t {
	PrimitiveMaterialFlag_None = 0,
	PrimitiveMaterialFlag_RotationMarker = 1u << 0,
	PrimitiveMaterialFlag_BaseColorTexture = 1u << 1,
	PrimitiveMaterialFlag_NormalTexture = 1u << 2,
	PrimitiveMaterialFlag_RoughnessTexture = 1u << 3,
	PrimitiveMaterialFlag_MetallicTexture = 1u << 4,
	PrimitiveMaterialFlag_AoTexture = 1u << 5,
	PrimitiveMaterialFlag_EmissiveTexture = 1u << 6,
	PrimitiveMaterialFlag_ClampTextureUv = 1u << 7,
	PrimitiveMaterialFlag_SurfaceStain = 1u << 8,
	// Project-authored low-resolution material grain for block terrain and roads.
	// The material kind is encoded in textureTiling as 16 + kind; no copyrighted
	// bitmap texture or extra floating geometry is required.
	PrimitiveMaterialFlag_BlockSurface = 1u << 9,
	// Direct character instances encode a four-bit surface tile in bits 10–13.
	// The draw flag is set only when the shared character texture pair is bound.
	PrimitiveMaterialFlag_CharacterSurfaceShift = 10u,
	PrimitiveMaterialFlag_CharacterSurfaceMask = 15u << PrimitiveMaterialFlag_CharacterSurfaceShift,
	PrimitiveMaterialFlag_CharacterAtlas = 1u << 14,
	PrimitiveMaterialFlag_CharacterNormalReviewOff = 1u << 15,
	PrimitiveMaterialFlag_CharacterPanelUv = 1u << 16,
	PrimitiveMaterialFlag_CharacterCylinderUv = 1u << 17,
	PrimitiveMaterialFlag_CharacterPaintPieceShift = 18u,
	PrimitiveMaterialFlag_CharacterPaintPieceMask = 7u << PrimitiveMaterialFlag_CharacterPaintPieceShift,
	// View-only coverage for crowd fragments right against the player camera.
	// Set in the forward direct draw; never persisted or used by shadow draws.
	PrimitiveMaterialFlag_CameraNearCrowdCoverage = 1u << 22u
};

enum class PrimitiveLightingModel : uint32_t {
	Unlit = 0,
	LegacyLit = 1,
	PbrIbl = 2
};

enum class PrimitiveShaderVariant : uint32_t {
	Default = 0,
	PbrIbl = 1,
	Unlit = 2
};

struct PrimitiveRenderDesc {
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 baseColor = { 0.72f, 0.78f, 0.82f, 1.0f };
	float roughness = 0.75f;
	float metallic = 0.0f;
	float alpha = 1.0f;
	uint32_t materialFlags = 0;
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	float textureTiling = 1.0f;
	// x=amount, y=stable pattern seed [0,1), z=wetness, w=weapon stain flag.
	DirectX::XMFLOAT4 surfaceStain = { 0.0f, 0.0f, 0.0f, 0.0f };
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
	bool visible = true;
};

struct GltfRenderAssetDesc {
	std::wstring sourcePath;
};

struct StaticModelRenderAssetDesc {
	uint32_t runtimeAssetId = 0;
	std::wstring sourcePath;
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	std::vector<PrimitiveMeshMaterialSlot> materialSlots;
	PrimitiveLightingModel lightingModel = PrimitiveLightingModel::PbrIbl;
	PrimitiveShaderVariant shaderVariant = PrimitiveShaderVariant::PbrIbl;
};

struct GltfRenderIkTargetDesc {
	DirectX::XMFLOAT3 targetPosition = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 targetNormal = { 0.0f, 1.0f, 0.0f };
	float weight = 0.0f;
	bool enabled = false;
};

struct GltfRenderIkDesc {
	bool enabled = false;
	bool footIkEnabled = false;
	bool lookAtEnabled = false;
	float maxFootOffset = 0.0f;
	float maxLookYawPitch = 0.0f;
	bool blocksSharedPalette = false;
	GltfRenderIkTargetDesc leftFoot = {};
	GltfRenderIkTargetDesc rightFoot = {};
	GltfRenderIkTargetDesc lookAt = {};
};

struct GltfRenderRagdollDesc {
	bool enabled = false;
	float time = 0.0f;
	float strength = 0.0f;
	float boneStrength = 0.45f;
	float seed = 0.0f;
	float settle = 0.0f;
	// Ragdoll bone pose is evaluated in character-local space.
	DirectX::XMFLOAT3 fallDirection = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 groundNormal = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 torsoRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 headRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 leftArmRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rightArmRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 leftLegRotation = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 rightLegRotation = { 0.0f, 0.0f, 0.0f };
};

struct GltfAnimationPlaybackDesc {
	bool valid = false;
	int primaryClipIndex = 0;
	std::string primaryClipNameHint;
	float primaryTime = 0.0f;
	int secondaryClipIndex = 0;
	std::string secondaryClipNameHint;
	float secondaryTime = 0.0f;
	float blendWeight = 1.0f;
	bool loop = true;
};

struct GltfRenderRootMotionDesc {
	bool removeFromPose = false;
	bool lockY = true;
};

struct GltfRenderClothDesc {
	bool enabled = false;
	bool blocksSharedPalette = false;
	float time = 0.0f;
	float strength = 0.0f;
	float velocityInfluence = 1.0f;
	float swayInfluence = 1.0f;
	float maxAngleRadians = 0.22f;
	float yawRadians = 0.0f;
	DirectX::XMFLOAT3 velocityWorld = { 0.0f, 0.0f, 0.0f };
};

struct GltfRenderInstanceDesc {
	RenderAssetHandle asset = {};
	DirectX::XMFLOAT4X4 worldTransform = {};
	// Per-instance linear RGB multiplier. Never changes shared glTF materials,
	// authored alpha, emission or source assets; identity preserves old draws.
	DirectX::XMFLOAT3 tintLinear = { 1.0f, 1.0f, 1.0f };
	uint64_t instanceKey = 0;
	bool visible = true;
	float animationTime = 0.0f;
	bool overrideAnimationTime = false;
	int animationClipIndex = 0;
	GltfAnimationPlaybackDesc animationPlayback = {};
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	GltfRenderRootMotionDesc rootMotion = {};
	GltfRenderClothDesc cloth = {};
	// Optional current native pose, indexed by loaded asset skin and joint.
	std::shared_ptr<const std::vector<std::vector<DirectX::XMFLOAT4X4>>> authoredSkinPalettes;
	// Mesh-node indexed, sampled together with the authored palette.
	std::shared_ptr<const std::vector<std::vector<float>>> authoredMorphWeights;
	RigidSurfaceCut::Snapshot surfaceCuts;
};

struct RenderSubmission {
	RenderObjectHandle object = {};
	RenderAssetHandle asset = {};
	RenderObjectKind kind = RenderObjectKind::Unknown;
	uint32_t ownerEntityId = 0;
	DirectX::XMFLOAT4X4 worldTransform = {};
	DirectX::XMFLOAT3 tintLinear = { 1.0f, 1.0f, 1.0f };
	uint64_t instanceKey = 0;
	bool visible = true;
	float animationTime = 0.0f;
	bool overrideAnimationTime = false;
	int animationClipIndex = 0;
	GltfAnimationPlaybackDesc animationPlayback = {};
	GltfRenderIkDesc ik = {};
	GltfRenderRagdollDesc ragdoll = {};
	GltfRenderRootMotionDesc rootMotion = {};
	GltfRenderClothDesc cloth = {};
	std::shared_ptr<const std::vector<std::vector<DirectX::XMFLOAT4X4>>> authoredSkinPalettes;
	std::shared_ptr<const std::vector<std::vector<float>>> authoredMorphWeights;
	PrimitiveRenderDesc primitive = {};
	const char* debugName = nullptr;
	RigidSurfaceCut::Snapshot surfaceCuts;
};

class RenderScene {
public:
	RenderScene();

	void ResetFrame();
	RenderAssetHandle RegisterGltfAsset(const GltfRenderAssetDesc& desc);
	RenderAssetHandle RegisterStaticModelAsset(const StaticModelRenderAssetDesc& desc);
	RenderObjectHandle SubmitSkybox(const char* debugName = "Skybox");
	RenderObjectHandle SubmitStaticPbr(const char* debugName = "StaticPBR");
	RenderObjectHandle SubmitStaticPbr(const DirectX::XMFLOAT4X4& worldTransform, const char* debugName = "StaticPBR", uint32_t ownerEntityId = 0);
	RenderObjectHandle SubmitStaticModel(RenderAssetHandle asset, const DirectX::XMFLOAT4X4& worldTransform, const PrimitiveRenderDesc& desc, const char* debugName = "StaticModel", uint32_t ownerEntityId = 0);
	RenderObjectHandle SubmitGltfPreview(const GltfRenderInstanceDesc& desc, const char* debugName = "GltfPreview", uint32_t ownerEntityId = 0);
	RenderObjectHandle SubmitPrimitiveMesh(const DirectX::XMFLOAT4X4& worldTransform, const PrimitiveRenderDesc& desc, const char* debugName = "PrimitiveMesh", uint32_t ownerEntityId = 0);
	void AppendPrimitiveMeshSubmissions(const std::vector<RenderSubmission>& submissions);

	const std::vector<RenderSubmission>& GetSubmissions() const;
	std::vector<RenderSubmission>& GetMutableFrameSubmissions();
	const RenderSubmission* FindFirst(RenderObjectKind kind) const;
	const StaticModelRenderAssetDesc* FindStaticModelAsset(RenderAssetHandle asset) const;
	size_t GetSubmissionCount(RenderObjectKind kind) const;

private:
	RenderObjectHandle Submit(RenderObjectKind kind,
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
		uint32_t ownerEntityId = 0);

	uint32_t mNextAssetId = 1;
	uint32_t mNextObjectId = 1;
	std::vector<GltfRenderAssetDesc> mGltfAssets;
	std::vector<StaticModelRenderAssetDesc> mStaticModelAssets;
	std::vector<RenderSubmission> mSubmissions;
};
