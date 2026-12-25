/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once
#include <vector>
#include <string>
#include <DirectXMath.h>

struct CgltfMorphTargetData {
    std::vector<DirectX::XMFLOAT4> positionDeltas;
    std::vector<DirectX::XMFLOAT4> normalDeltas;
};

struct CgltfMeshData {
    std::vector<DirectX::XMFLOAT4> positions;
    std::vector<DirectX::XMFLOAT4> texcoords;
    std::vector<DirectX::XMFLOAT4> normals;
    std::vector<DirectX::XMFLOAT4> tangents;
    std::vector<DirectX::XMFLOAT4> boneIndices;
    std::vector<DirectX::XMFLOAT4> boneWeights;
    std::vector<CgltfMorphTargetData> morphTargets;
    std::vector<float> defaultMorphWeights;
    std::vector<unsigned int> indices;
    std::string name;
    int materialIndex = -1;
    int sourceMeshIndex = -1;
    int primitiveIndex = -1;
};

struct CgltfImageData {
    std::string name;
    std::string uri;
    std::string mimeType;
    bool embedded = false;
    size_t dataSize = 0;
    std::vector<unsigned char> bytes;
};

enum class CgltfMaterialWorkflow {
    MetallicRoughness,
    SpecularGlossiness
};

inline const char* CgltfMaterialWorkflowName(CgltfMaterialWorkflow workflow) {
    switch (workflow) {
    case CgltfMaterialWorkflow::MetallicRoughness: return "MetallicRoughness";
    case CgltfMaterialWorkflow::SpecularGlossiness: return "SpecularGlossiness";
    default: return "Unknown";
    }
}

enum class CgltfAlphaMode {
    Opaque,
    Mask,
    Blend
};

inline const char* CgltfAlphaModeName(CgltfAlphaMode mode) {
    switch (mode) {
    case CgltfAlphaMode::Opaque: return "Opaque";
    case CgltfAlphaMode::Mask: return "Mask";
    case CgltfAlphaMode::Blend: return "Blend";
    default: return "Unknown";
    }
}

struct CgltfTextureBinding {
    int imageIndex = -1;
    int texCoord = 0;
    float scale = 1.0f;
    float strength = 1.0f;
    bool hasTransform = false;
    float offsetU = 0.0f;
    float offsetV = 0.0f;
    float scaleU = 1.0f;
    float scaleV = 1.0f;
    float rotation = 0.0f;
};

struct CgltfMaterialData {
    std::string name;
    bool doubleSided = false;
    bool usesSpecularGlossiness = false;
    CgltfMaterialWorkflow workflow = CgltfMaterialWorkflow::MetallicRoughness;
    CgltfAlphaMode alphaMode = CgltfAlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    DirectX::XMFLOAT4 baseColorFactor = { 1.0f, 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT3 emissiveFactor = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT3 specularFactor = { 0.04f, 0.04f, 0.04f };
    DirectX::XMFLOAT3 specularColorFactor = { 1.0f, 1.0f, 1.0f };
    float metallicFactor = 1.0f;
    float roughnessFactor = 1.0f;
    float glossinessFactor = 0.0f;
    float specularScalar = 1.0f;
    float ior = 1.5f;
    float emissiveStrength = 1.0f;
    float normalScale = 1.0f;
    float occlusionStrength = 1.0f;
    CgltfTextureBinding baseColorTexture;
    CgltfTextureBinding metallicRoughnessTexture;
    CgltfTextureBinding normalTexture;
    CgltfTextureBinding occlusionTexture;
    CgltfTextureBinding emissiveTexture;
    CgltfTextureBinding specularGlossinessTexture;
    CgltfTextureBinding specularTexture;
    CgltfTextureBinding specularColorTexture;
    bool hasSpecularExtension = false;
    bool hasIorExtension = false;
    std::string unsupportedExtensions;
    int baseColorImage = -1;
    int metallicRoughnessImage = -1;
    int specularGlossinessImage = -1;
    int normalImage = -1;
    int occlusionImage = -1;
    int emissiveImage = -1;
    int specularImage = -1;
    int specularColorImage = -1;
};

struct CgltfNodeData {
    std::string name;
    int parentIndex = -1;
    int meshIndex = -1;
    int skinIndex = -1;
    bool hasTranslation = false;
    bool hasRotation = false;
    bool hasScale = false;
    bool hasMatrix = false;
    std::vector<int> children;
    DirectX::XMFLOAT3 translation = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
    DirectX::XMFLOAT3 scale = { 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT4X4 matrix = {};
    DirectX::XMFLOAT4X4 localMatrix = {};
    DirectX::XMFLOAT4X4 worldMatrix = {};
    std::vector<float> morphWeights;
};

struct CgltfMeshInstanceData {
    int nodeIndex = -1;
    int sourceMeshIndex = -1;
    int firstPrimitiveIndex = -1;
    int primitiveCount = 0;
    int skinIndex = -1;
    DirectX::XMFLOAT4X4 worldMatrix = {};
};

enum class CgltfSkinPaletteMode {
    SourceWorld,
    SourceMeshLocal,
    RecomputedFallback
};

inline const char* CgltfSkinPaletteModeName(CgltfSkinPaletteMode mode) {
    switch (mode) {
    case CgltfSkinPaletteMode::SourceWorld: return "SourceWorld";
    case CgltfSkinPaletteMode::SourceMeshLocal: return "SourceMeshLocal";
    case CgltfSkinPaletteMode::RecomputedFallback: return "RecomputedFallback";
    default: return "Unknown";
    }
}

struct CgltfSkinData {
    std::string name;
    int skeletonNodeIndex = -1;
    std::vector<int> jointNodeIndices;
    std::vector<DirectX::XMFLOAT4X4> inverseBindMatrices;
    std::vector<DirectX::XMFLOAT4X4> jointBindWorldMatrices;
    std::vector<DirectX::XMFLOAT4X4> bindPosePalette;
    std::vector<DirectX::XMFLOAT4X4> runtimeInverseBindMatrices;
    std::vector<unsigned char> weightedJoints;
    DirectX::XMFLOAT4X4 meshBindTransformInverse = {};
    bool hasMeshBindTransformInverse = false;
    bool bindPosePaletteValid = false;
    bool usesRecomputedRuntimeInverseBind = false;
    CgltfSkinPaletteMode paletteMode = CgltfSkinPaletteMode::SourceWorld;
    int weightedJointCount = 0;
    float maxBindPoseIdentityError = 0.0f;
    float maxWeightedBindPoseIdentityError = 0.0f;
    float runtimeInverseBindMaxIdentityError = 0.0f;
    int bindPoseScoreVertexCount = 0;
    float bindPoseScoreRadius = 0.0f;
    float selectedBindPoseAverageError = 0.0f;
    float selectedBindPoseMaxError = 0.0f;
    float sourceWorldBindPoseAverageError = 0.0f;
    float sourceWorldBindPoseMaxError = 0.0f;
    float sourceMeshLocalBindPoseAverageError = 0.0f;
    float sourceMeshLocalBindPoseMaxError = 0.0f;
    float recomputedBindPoseAverageError = 0.0f;
    float recomputedBindPoseMaxError = 0.0f;
    int maxBindPoseErrorJointIndex = -1;
    int maxWeightedBindPoseErrorJointIndex = -1;
};

struct CgltfAnimationChannelData {
    int targetNodeIndex = -1;
    std::string targetPath;
    std::string interpolation;
    int keyCount = 0;
    int outputValueCount = 0;
    int outputComponentCount = 0;
    float startTime = 0.0f;
    float endTime = 0.0f;
    int morphTargetCount = 0;
    std::vector<float> inputTimes;
    std::vector<DirectX::XMFLOAT4> outputValues;
    std::vector<float> outputScalars;
};

struct CgltfAnimationData {
    std::string name;
    float startTime = 0.0f;
    float duration = 0.0f;
    std::vector<CgltfAnimationChannelData> channels;
};

struct CgltfRuntimeJointData {
    std::string name;
    int nodeIndex = -1;
    int parentJointIndex = -1;
    DirectX::XMFLOAT3 localBindTranslation = { 0.0f, 0.0f, 0.0f };
    DirectX::XMFLOAT4 localBindRotation = { 0.0f, 0.0f, 0.0f, 1.0f };
    DirectX::XMFLOAT3 localBindScale = { 1.0f, 1.0f, 1.0f };
    DirectX::XMFLOAT4X4 localBindMatrix = {};
    DirectX::XMFLOAT4X4 rootPreTransformMatrix = {};
    DirectX::XMFLOAT4X4 jointWorldMatrix = {};
    DirectX::XMFLOAT4X4 inverseBindMatrix = {};
    float bindPoseIdentityError = 0.0f;
};

struct CgltfRuntimeSkeletonData {
    std::string name;
    int skinIndex = -1;
    std::vector<CgltfRuntimeJointData> joints;
    std::vector<int> nodeToJoint;
    CgltfSkinPaletteMode paletteMode = CgltfSkinPaletteMode::SourceWorld;
    DirectX::XMFLOAT4X4 meshBindTransformInverse = {};
    bool hasMeshBindTransformInverse = false;
    float maxBindPoseIdentityError = 0.0f;
    int maxErrorJointIndex = -1;
};

struct CgltfRuntimeAnimationChannelData {
    int targetNodeIndex = -1;
    int targetJointIndex = -1;
    std::string targetPath;
    std::string interpolation;
    int keyCount = 0;
    int outputValueCount = 0;
    int outputComponentCount = 0;
    float startTime = 0.0f;
    float endTime = 0.0f;
    int morphTargetCount = 0;
    std::vector<float> inputTimes;
    std::vector<DirectX::XMFLOAT4> outputValues;
    std::vector<float> outputScalars;
};

struct CgltfRuntimeAnimationClipData {
    std::string name;
    int sourceAnimationIndex = -1;
    int skeletonIndex = -1;
    float startTime = 0.0f;
    float endTime = 0.0f;
    float duration = 0.0f;
    int mappedChannelCount = 0;
    int unmappedChannelCount = 0;
    int translationChannelCount = 0;
    int rotationChannelCount = 0;
    int scaleChannelCount = 0;
    std::vector<CgltfRuntimeAnimationChannelData> channels;
};

struct CgltfRuntimeAnimationPaletteResult {
    bool success = false;
    bool finite = false;
    float sampleTime = 0.0f;
    float secondarySampleTime = 0.0f;
    float secondaryWeight = 0.0f;
    float paletteMaxAbs = 0.0f;
    int sampledChannelCount = 0;
    int mappedChannelCount = 0;
    std::vector<DirectX::XMFLOAT4X4> jointModelMatrices;
    std::vector<DirectX::XMFLOAT4X4> palette;
};

struct CgltfRootMotionPoseOptions {
    bool removeFromPose = false;
    bool lockY = true;
    int rootJointIndex = -1;
};

// Optional same-target-skeleton blend. The caller owns both source clocks.
struct CgltfRuntimePoseBlend {
    int clipIndex = -1;
    float timeSeconds = 0.0f;
    float weight = 0.0f; // 0 = primary, 1 = secondary
    bool (*includesJoint)(const std::string&) = nullptr;
};

struct CgltfRootMotionDeltaResult {
    bool valid = false;
    int skeletonIndex = -1;
    int clipIndex = -1;
    int rootJointIndex = -1;
    bool wrapped = false;
    float previousSampleTime = 0.0f;
    float currentSampleTime = 0.0f;
    DirectX::XMFLOAT3 localDelta = { 0.0f, 0.0f, 0.0f };
};

struct CgltfRuntimeNodeAnimationResult {
    bool success = false;
    bool finite = false;
    float sampleTime = 0.0f;
    int sampledChannelCount = 0;
    int mappedChannelCount = 0;
    int morphWeightChannelCount = 0;
    std::vector<DirectX::XMFLOAT4X4> nodeWorldMatrices;
    std::vector<unsigned char> nodeWorldAnimated;
    std::vector<std::vector<float>> nodeMorphWeights;
    std::vector<unsigned char> nodeMorphWeightsAnimated;
};

struct CgltfModelData {
    std::vector<CgltfMeshData> meshes;
    std::vector<CgltfImageData> images;
    std::vector<CgltfMaterialData> materials;
    std::vector<CgltfNodeData> nodes;
    std::vector<CgltfMeshInstanceData> meshInstances;
    std::vector<CgltfSkinData> skins;
    std::vector<CgltfAnimationData> animations;
    std::vector<CgltfRuntimeSkeletonData> runtimeSkeletons;
    std::vector<CgltfRuntimeAnimationClipData> runtimeAnimationClips;
    std::string error;
    bool LoadGLB(const wchar_t* path, bool allowAnimationOnly = false, bool loadMorphTargets = false);
    bool LoadGLTF(const wchar_t* path);
};

bool BuildCgltfRuntimeAnimationPalette(
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips,
    int skeletonIndex,
    int clipIndex,
    float timeSeconds,
    size_t maxPaletteMatrices,
    CgltfRuntimeAnimationPaletteResult& outResult,
    const CgltfRootMotionPoseOptions* rootMotionPose = nullptr,
    const CgltfRuntimePoseBlend* blend = nullptr);

bool SampleCgltfRuntimeRootMotionDelta(
    const std::vector<CgltfRuntimeSkeletonData>& runtimeSkeletons,
    const std::vector<CgltfRuntimeAnimationClipData>& runtimeAnimationClips,
    int skeletonIndex,
    int clipIndex,
    float previousTimeSeconds,
    float currentTimeSeconds,
    bool loop,
    CgltfRootMotionDeltaResult& outResult);

// Sample one glTF weights channel in its own source clock.
bool SampleCgltfMorphWeightChannel(const CgltfAnimationChannelData& channel, float timeSeconds,
    std::vector<float>& outWeights);

bool BuildCgltfRuntimeNodeAnimationWorldMatrices(
    const std::vector<CgltfNodeData>& nodes,
    const std::vector<CgltfAnimationData>& animations,
    int animationIndex,
    float timeSeconds,
    CgltfRuntimeNodeAnimationResult& outResult,
    const CgltfRootMotionPoseOptions* rootMotionPose = nullptr);
