/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include "Direct3D12.h"
#include "DxrStaticScene.h"
#include "GltfPreviewMaterialFactory.h"
#include "RenderScene.h"
#include <chrono>
#include <string>
#include <utility>
#include <vector>

struct RenderFrameContext;
struct ShadowRenderContext;
struct GltfPreviewRendererState;
struct GltfRenderInstancePrivateState;
class TransparentDrawQueue;
namespace IsekaiVirtualGeometry { struct GeometryGpuDrawFrame; }
struct MainViewVisibility;

struct GltfVirtualGeometryPrep {
	int width{},height{};
	DXGI_FORMAT shadowFormat=DXGI_FORMAT_D32_FLOAT;
	int depthBias{};
	float slopeBias{};
	bool allowReceiverFootprint{};
};

struct GltfRenderInstanceRuntime {
	float animationTime = 0.0f;
	bool overrideAnimationTime = false;
	bool visible = true;
	GltfRenderInstancePrivateState* privateState = nullptr;
};

struct GltfPreviewModelBounds {
	bool valid = false;
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
	float height = 0.0f;
	float radius = 0.0f;
};

struct GltfPreviewDrawInstance {
	GltfRenderInstanceDesc desc = {};
	GltfRenderInstanceRuntime* runtime = nullptr;
	bool mainStaticVisibility = false; // Main pass only; never used by shadows.
};

// One evaluation of the imported target's animation and skeleton. Mesh skin
// matrices and equipment socket matrices must not be sampled on separate clocks.
struct GltfAuthoredPoseSample {
	std::vector<std::vector<DirectX::XMFLOAT4X4>> palettes;
	std::vector<std::pair<std::string, DirectX::XMFLOAT4X4>> joints;
	std::vector<std::vector<float>> morphWeights;
	float sampleTime = 0.f;
	float duration = 0.f;
	float secondarySampleTime = 0.f;
	float secondaryWeight = 0.f;
	const DirectX::XMFLOAT4X4* FindJoint(const char* exactName) const {
		if (!exactName) return nullptr;
		for (const auto& joint : joints) if (joint.first == exactName) return &joint.second;
		return nullptr;
	}
};

struct GltfAuthoredPoseBlend {
	const char* exactClip = nullptr;
	float seconds = 0.f;
	float nativeWindow = 0.f;
	bool loop = false;
	float weight = 0.f; // 0 = primary, 1 = secondary
	bool (*includesJoint)(const std::string&) = nullptr;
};

// Sequential CPU lanes. submit is a subset of fallback; itemCandidates is
// the upper-bound scan workload, not GPU draw calls or visible triangles.
struct GltfForwardCpuSample {
	using Clock=std::chrono::steady_clock;
	Clock::duration prepare{},fallback{},upload{},submit{},deferred{};
	size_t batches=0,instances=0,itemCandidates=0,rigidOpaqueBatches=0,fallbackSubmissions=0;
	size_t identityPaletteReuses=0,paletteBuilds=0;
};

// Actual CPU upload/accounting only; not proof of GPU completion or pixels.
struct GltfInstanceTintUploadStats {
	size_t pageCount = 0;
	size_t allocatedBytes = 0;
	unsigned long long uploadedRecords = 0;
	unsigned long long recycledPages = 0;
	unsigned long long rejectedRecords = 0;
	unsigned long long invalidTintDrawCalls = 0;
};

class GltfPreviewRenderer {
public:
	bool Init(
		ID3D12GraphicsCommandList* cmd,
		const std::wstring& modelPath,
		const GltfPreviewIblResources& iblResources,
		bool bakedSceneTake = false, bool authoredMorphCorrections = false);
	bool AppendAnimationClips(const std::wstring& animationPath);
	// A positive nativeWindow maps native action time to this clip. Without
	// one, the caller's time is clip-local seconds (locomotion loop).
	bool SampleAuthoredPose(const char* exactClip, float seconds, float nativeWindow,
		bool loop, GltfAuthoredPoseSample& sample, const GltfAuthoredPoseBlend* blend = nullptr,
		bool sampleMorphs = false) const;
	bool ReadAuthoredBindJoint(const char* exactJoint, DirectX::XMFLOAT4X4& out) const;
	// Baked scene take: use all evaluated nodes (including each rig's moving
	// non-joint parents), while preserving the loaded asset's draw space.
	bool SampleBakedSceneSkinPalettes(float seconds,
		std::vector<std::vector<DirectX::XMFLOAT4X4>>& palettes) const;
	// Replace named *model-space* skin matrices in this render sample only.
	// Keeps the same skin/bind palette and leaves untouched joints byte-identical.
	bool ApplyAuthoredModelPoseOverrides(GltfAuthoredPoseSample& sample,
		const std::vector<std::pair<std::string,DirectX::XMFLOAT4X4>>& overrides) const;
	// Bridge from an actually submitted pose. Interpolate parent-relative
	// transforms and rebuild skins, never interpolate model-space matrices.
	bool BlendAuthoredPoseFromSnapshot(GltfAuthoredPoseSample& sample,
		const std::vector<std::pair<std::string,DirectX::XMFLOAT4X4>>& previous,
		float previousWeight) const;
	bool IsReady() const;
	bool IsRigidAsset() const;
	// Bind authored geometry to named model-space native joint deltas. The
	// loaded skin's own inverse bind, weights and materials remain authoritative.
	bool BuildAuthoredSkinPalettes(
		const std::vector<std::pair<std::string, DirectX::XMFLOAT4X4>>& jointDeltas,
		std::vector<std::vector<DirectX::XMFLOAT4X4>>& palettes) const;
	static bool PrepareFixtureDxrShaders();
	bool AppendStaticOpaqueWorldTriangles(const GltfRenderInstanceDesc& instance,
		std::vector<DxrStaticScene::Triangle>& out, std::string& reason) const;
	bool GetModelBounds(GltfPreviewModelBounds& outBounds) const;
	GltfInstanceTintUploadStats GetInstanceTintUploadStats() const;
	// Read-only draw-input evidence, not visibility or exact triangle coverage.
	// Rejects animated, skinned, morphing and unsupported matrix branches.
	bool GetStaticDrawLocalBounds(GltfPreviewModelBounds& outBounds, std::string& outUnavailableReason) const;
	bool GetRigidMainDrawLocalBounds(GltfPreviewModelBounds& outBounds) const;
	bool GetRigidShadowLocalBounds(GltfPreviewModelBounds& outBounds) const;
	int GetRuntimeAnimationClipCount() const;
	bool GetRuntimeAnimationClipName(int clipIndex, std::string& outName) const;
	bool SampleRootMotionDelta(
		int clipIndex,
		const std::string& clipNameHint,
		float previousTime,
		float currentTime,
		bool loop,
		DirectX::XMFLOAT3& outLocalDelta,
		float* outDurationSeconds = nullptr,
		int* outResolvedClipIndex = nullptr) const;
	bool SampleJointWorldPosition(
		const GltfRenderInstanceDesc& instanceDesc,
		const char* const* jointNameHints,
		size_t jointNameHintCount,
		DirectX::XMFLOAT3& outWorldPosition,
		std::string* outResolvedJointName = nullptr) const;
	void Draw(const RenderFrameContext& ctx, TransparentDrawQueue* transparentQueue = nullptr);
	void Draw(const RenderFrameContext& ctx, const GltfRenderInstanceDesc& instanceDesc, GltfRenderInstanceRuntime& runtime,
		TransparentDrawQueue* transparentQueue = nullptr);
	void DrawBatch(const RenderFrameContext& ctx, const std::vector<GltfPreviewDrawInstance>& instances,
		TransparentDrawQueue* transparentQueue = nullptr, GltfForwardCpuSample* cpuSample = nullptr,
		bool reuseRigidAssetState = false, const MainViewVisibility* visibility = nullptr,
		size_t* mainClustersOmitted = nullptr);
	size_t DrawShadow(const ShadowRenderContext& ctx, const std::vector<GltfPreviewDrawInstance>& instances);
	static constexpr unsigned MaxStagedVirtualGeometryAssets=2;
	static bool StagedVirtualGeometryCatalogRequested();
	bool IsStagedVirtualGeometryCandidate() const;
	bool HasVirtualGeometryCandidate() const;
	unsigned StagedVirtualGeometryPlacementLimit() const;
	bool PrepareVirtualGeometry(const RenderFrameContext&,const GltfRenderInstanceDesc&,const GltfVirtualGeometryPrep&,unsigned placementLane=0,unsigned activePlacementMask=1);
	bool FinalizeVirtualGeometry(ID3D12GraphicsCommandList*,bool* receiverRestricted=nullptr,bool recordUnrestrictedShadowAudit=false,unsigned placementLane=0);
	// Scoped diagnostic: the caller supplies the ordinary full-view viewport/scissor and live forward DSV.
	bool DrawVirtualGeometryMainDepth(const RenderFrameContext&,const GltfRenderInstanceDesc&);
	// Caller binds an independent scratch DSV/viewport. This API never draws the legacy asset.
	bool DrawUnrestrictedIvgShadowAudit(const ShadowRenderContext&,const GltfRenderInstanceDesc&);
	void ReleaseInstanceRuntime(GltfRenderInstanceRuntime& runtime);
	void Shutdown();

private:
	bool MeasureStaticDrawBounds(GltfPreviewModelBounds&, std::string&,
		std::vector<GltfPreviewModelBounds>* clusters) const;
	void DrawInternal(
		const RenderFrameContext& ctx,
		const GltfRenderInstanceDesc& instanceDesc,
		GltfRenderInstanceRuntime& runtime,
		const std::vector<unsigned char>* skipItemMask, GltfForwardCpuSample* cpuSample = nullptr,
		const std::vector<size_t>* rigidOpaqueOrder = nullptr,
		const IsekaiVirtualGeometry::GeometryGpuDrawFrame* virtualDraw = nullptr);
	GltfPreviewRendererState* mState = nullptr;
};
