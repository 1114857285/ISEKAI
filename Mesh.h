/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once
#include "Direct3D12.h"
#include "CgltfLoader.h"
extern ID3D12RootSignature* gSkinedMeshRootSignature;
void ShutdownSkinnedMeshComputeResources();
#include "Material.h"
struct StaticMeshVertexData {
	DirectX::XMFLOAT4 mPosition;
	DirectX::XMFLOAT4 mTexcoord;
	DirectX::XMFLOAT4 mNormal;
};
struct StaticMeshVertexDataEx : public StaticMeshVertexData {
	DirectX::XMFLOAT4 mTangent;
};
struct D3D12SubMesh : public SubMesh {
	ID3D12Resource * mIBO;
	D3D12_INDEX_BUFFER_VIEW mIBOView;
	GpuResourceHandle mIBOHandle;
	GpuResourceOwnerKind mGpuOwnerKind;
	D3D12SubMesh() {
		mIBO = nullptr;
		mIBOHandle = {};
		mGpuOwnerKind = GpuResourceOwnerKind::FeatureOwned;
	}
	void SetGpuOwnerKind(GpuResourceOwnerKind owner);
	GpuResourceOwnerKind GetGpuOwnerKind() const;
	GpuResourceHandle GetIBOHandle() const;
	void ReleaseOwnedGpuResources(const char* reason = "StaticSubMesh");
};
class StaticMeshComponent {
public:
	StaticMeshVertexData* mVertexData;
	int mVertexCount;
	int mVertexDataSize;
	ID3D12Resource* mVBO;
	D3D12_VERTEX_BUFFER_VIEW mVBOView;
	GpuResourceHandle mVBOHandle;
	GpuResourceOwnerKind mGpuOwnerKind;
	std::unordered_map<std::string, D3D12SubMesh*> mSubMeshes;
	Material* mMaterial;
	void SetPosition(int index, float x, float y, float z, float w = 1.0f);
	void SetTexcoord(int index, float x, float y, float z = 1.0f, float w = 1.0f);
	void SetNormal(int index, float x, float y, float z, float w = 0.0f);
	bool InitFromFile(ID3D12GraphicsCommandList* inCmdList, const char* inFilePath);
	bool InitFromFile2(ID3D12GraphicsCommandList* inCmdList, const char* inFilePath);
	bool InitSkyboxCube(ID3D12GraphicsCommandList* inCmdList);
	void SetGpuOwnerKind(GpuResourceOwnerKind owner);
	GpuResourceOwnerKind GetGpuOwnerKind() const;
	GpuResourceHandle GetVBOHandle() const;
	void ReleaseOwnedGpuResources(const char* reason = "StaticMesh");
	StaticMeshComponent();
	void Render(ID3D12GraphicsCommandList* inCmdList);
	void RenderInstanced(ID3D12GraphicsCommandList* inCmdList, UINT instanceCount);
};
class FullScreenQuadMeshComponent : public StaticMeshComponent {
public:
	void Init(ID3D12GraphicsCommandList* inCommandList);
};
struct SkinedMeshVertexData {
	DirectX::XMFLOAT4 mPosition;
	DirectX::XMFLOAT4 mTexcoord;
	DirectX::XMFLOAT4 mNormal;
	DirectX::XMFLOAT4 mTangent;
	DirectX::XMFLOAT4 mBone;
	DirectX::XMFLOAT4 mWeights;
};
struct BaseConstantBufferData {
	DirectX::XMFLOAT4X4 mProjectionMatrix;
	DirectX::XMFLOAT4X4 mViewMatrix;
	DirectX::XMFLOAT4X4 mTranslateMatrix;
	DirectX::XMFLOAT4X4 mRotateMatrix;
	DirectX::XMFLOAT4X4 mScaleMatrix;
};
struct SkinedMeshConstantBufferData : public BaseConstantBufferData {
	DirectX::XMFLOAT4X4 mTPoseInverseMatrix[128];
	DirectX::XMFLOAT4X4 mBoneMatrix[128];
};
struct BaseVec4ConstantBufferData {
	DirectX::XMFLOAT4 mCameraPosition;
	DirectX::XMFLOAT4 mReserved[4095];
};

enum SkinedRenderableFlags : unsigned int {
	SkinedRenderableFlag_None = 0,
	SkinedRenderableFlag_HasMorph = 1u << 0,
	SkinedRenderableFlag_HasSkin = 1u << 1,
	SkinedRenderableFlag_AlphaBlend = 1u << 2
};

struct SkinedMeshSubMesh {
	SkinedMeshVertexData* mVertexData;
	unsigned int* mIndexes;
	std::string mDebugName;
	int mVertexCount;
	int mIndexCount;
	int mMaterialIndex = -1;
	int mSourceMeshIndex = -1;
	int mPrimitiveIndex = -1;
	DirectX::XMFLOAT4 mLocalCenter;
	DirectX::XMFLOAT4 mLocalBoundsMin;
	DirectX::XMFLOAT4 mLocalBoundsMax;
	unsigned int mRenderableFlags = SkinedRenderableFlag_None;
	ID3D12Resource* mVBO, * mIBO;
	D3D12_VERTEX_BUFFER_VIEW mVBOView;
	D3D12_INDEX_BUFFER_VIEW mIBOView;
	GpuResourceHandle mVBOHandle;
	GpuResourceHandle mIBOHandle;
	GpuResourceOwnerKind mGpuOwnerKind;
	std::vector<SkinedMeshVertexData> mBaseMorphVertexData;
	std::vector<CgltfMorphTargetData> mMorphTargets;
	std::vector<float> mDefaultMorphWeights;
	std::vector<float> mLastMorphWeights;
	std::vector<float> mScratchMorphWeights;
	std::vector<size_t> mActiveMorphTargetIndices;
	void* mMappedMorphVertexData = nullptr;
	bool mUseCpuMorphVBO = false;
	bool mUseGpuMorphCompute = false;
	ID3D12Resource* mMorphBaseVertexBuffer = nullptr;
	ID3D12Resource* mMorphDeltaBuffer = nullptr;
	ID3D12DescriptorHeap* mMorphDescriptorHeap = nullptr;
	D3D12_RESOURCE_STATES mMorphOutputState = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
	bool mMorphWarningLogged = false;
	bool mLastGpuMorphDispatched = false;
	PipelineStateObject* mPipelineStateObject;
	ID3D12DescriptorHeap* mTextureDescriptorHeap;
	ID3D12Resource* mTexture;
	GpuResourceHandle mTextureHandle;
	GpuResourceHandle mTextureDescriptorHeapHandle;
	GpuResourceHandle mPipelineStateHandle;
	GpuResourceHandle mPipelineDescriptorHeapHandle;
	SkinedMeshSubMesh();
	void SetGpuOwnerKind(GpuResourceOwnerKind owner);
	GpuResourceOwnerKind GetGpuOwnerKind() const;
	GpuResourceHandle GetVBOHandle() const;
	GpuResourceHandle GetIBOHandle() const;
	GpuResourceHandle GetTextureHandle() const;
	GpuResourceHandle GetTextureDescriptorHeapHandle() const;
	GpuResourceHandle GetPipelineStateHandle() const;
	GpuResourceHandle GetPipelineDescriptorHeapHandle() const;
	void ReleaseOwnedGpuResources(const char* reason = "SkinnedSubMesh");
	bool HasMorphTargets() const;
	bool HasCpuMorphTargets() const;
	bool PrepareVertexView(D3D12_VERTEX_BUFFER_VIEW& view, bool useImmutableMorphBase = false) const;
	bool HasGpuMorphTargets() const;
	bool ApplyMorphWeights(const std::vector<float>* weightsOverride);
	bool ApplyMorphWeightsGpu(ID3D12GraphicsCommandList* cmd, const std::vector<float>* weightsOverride);
	bool DidLastGpuMorphDispatch() const { return mLastGpuMorphDispatched; }
	void Render(ID3D12GraphicsCommandList* inCmdList, bool useImmutableMorphBase = false);
	void RenderInstanced(ID3D12GraphicsCommandList* inCmdList, UINT instanceCount);
};
struct SkinedMeshRenderItem {
	int mSubMeshIndex = -1;
	int mNodeIndex = -1;
	int mSkinIndex = -1;
	int mMaterialIndex = -1;
	DirectX::XMFLOAT4X4 mWorldMatrix;
};
struct AnimationFrame {
	DirectX::XMFLOAT4X4 mBones[128];
};
class SkinedMeshComponent {
public:
	std::vector<SkinedMeshSubMesh*> mSubMeshes;
	std::vector<SkinedMeshRenderItem> mRenderItems;
	int mFrameRate;
	int mFrameCount;
	int mMeshCount;
	int mBoneCount;
	DirectX::XMFLOAT4X4 mTPoseInverse[128];
	std::vector<AnimationFrame*> mAnimationFrames;
	AnimationFrame* mCurrentAnimationFrame;
	float mAnimationTime;
	bool mPlayAnimation;
	bool mUseDoubleSidedMaterial = false;
	int mPrimaryMaterialIndex = -1;
	std::vector<CgltfImageData> mGltfImages;
	std::vector<CgltfMaterialData> mGltfMaterials;
	std::vector<CgltfNodeData> mGltfNodes;
	std::vector<CgltfSkinData> mGltfSkins;
	std::vector<CgltfAnimationData> mGltfAnimations;
	std::vector<CgltfRuntimeSkeletonData> mRuntimeSkeletons;
	std::vector<CgltfRuntimeAnimationClipData> mRuntimeAnimationClips;
	void InitFromFile(ID3D12GraphicsCommandList* inCmdList,const char* inFilePath);
	bool InitFromCgltf(ID3D12GraphicsCommandList* inCmdList, const wchar_t* inFilePath,
		bool loadMorphTargets = false, bool orderedMorphDispatch = false);
	bool AppendAnimationClipsFromCgltf(const wchar_t* inFilePath);
	void ReleaseOwnedGpuResources(const char* reason = "SkinnedMesh");
	void Update(float inDeltaTime);
};
DXGI_FORMAT GetDXGIFormatFromWICFormat(WICPixelFormatGUID& wicFormatGUID);
WICPixelFormatGUID GetConvertToWICFormat(WICPixelFormatGUID& wicFormatGUID);
int GetDXGIFormatBitsPerPixel(DXGI_FORMAT& dxgiFormat);
int LoadImageDataFromFile(BYTE** imageData, D3D12_RESOURCE_DESC& resourceDescription, LPCWSTR filename, int& bytesPerRow);
