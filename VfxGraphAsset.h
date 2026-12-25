/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#pragma once

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

enum class VfxParticleShape : uint32_t {
	SoftDisc,
	Spark,
	Smoke,
	Ring,
	Slash,
	TextureAtlas,
	Ribbon,
	MeshProxy,
	SourceMesh // indexed, static original geometry; never a procedural fallback.
};

enum class VfxBlendMode : uint32_t {
	Additive,
	Alpha,
	Premultiplied
};

enum class VfxFacingMode : uint32_t {
	CameraBillboard,
	WorldPlane
};

enum class VfxSortMode : uint32_t {
	None,
	DepthBackToFront,
	AgeAscending,
	AgeDescending
};

enum VfxEmitterModuleFlags : uint32_t {
	VfxEmitterModule_None = 0,
	VfxEmitterModule_CurlNoise = 1u << 0,
	VfxEmitterModule_Vortex = 1u << 1,
	VfxEmitterModule_DynamicMaterial = 1u << 2,
	VfxEmitterModule_Orbit = 1u << 3
};

struct VfxFloatKey {
	float time = 0.0f;
	float value = 0.0f;
};

struct VfxColorKey {
	float time = 0.0f;
	DirectX::XMFLOAT4 value = { 1.0f, 1.0f, 1.0f, 1.0f };
};

struct VfxVector2Key {
	float time = 0.0f;
	DirectX::XMFLOAT2 value = { 0.0f, 0.0f };
};

struct VfxFloatCurve {
	std::vector<VfxFloatKey> keys;
	float defaultValue = 1.0f;

	float Evaluate(float normalizedTime) const;
	bool Empty() const { return keys.empty(); }
};

struct VfxColorCurve {
	std::vector<VfxColorKey> keys;
	DirectX::XMFLOAT4 defaultValue = { 1.0f, 1.0f, 1.0f, 1.0f };

	DirectX::XMFLOAT4 Evaluate(float normalizedTime) const;
	bool Empty() const { return keys.empty(); }
};

struct VfxVector2Curve {
	std::vector<VfxVector2Key> keys;
	DirectX::XMFLOAT2 defaultValue = { 0.0f, 0.0f };

	DirectX::XMFLOAT2 Evaluate(float normalizedTime) const;
	bool Empty() const { return keys.empty(); }
};

struct VfxMaterialDesc {
	// Bit uploaded unchanged as a float-exact integer to params3.w (CPU and GPU instances).
	static constexpr uint32_t DiscreteSubUV = 1u << 16;
	static constexpr uint32_t StaticUnlitBaseColor = 1u << 17;
	static constexpr uint32_t SourceAlphaMask = 1u << 18;
	static constexpr uint32_t SourceOpaque = 1u << 19;
	float sourceAlphaCutoff = 0.5f;
	std::string name;
	std::string texturePath;
	std::string noiseTexturePath;
	std::string normalTexturePath;
	std::string flowTexturePath;
	int atlasColumns = 4;
	int atlasRows = 4;
	int atlasIndex = 0;
	VfxBlendMode blendMode = VfxBlendMode::Additive;
	float emissive = 1.0f;
	float bloomScale = 1.0f;
	float depthFade = 0.0f;
	float softness = 1.0f;
	float noiseScale = 2.0f;
	float dissolveStrength = 0.0f;
	float distortionStrength = 0.0f;
	DirectX::XMFLOAT2 uvScroll = { 0.0f, 0.0f };
	uint32_t materialFlags = 0;
	bool twoSided = true;
};

// Optional source-native channels. Legacy authored effects continue to use
// startSize/aspect/sizeOverLife; those values are NOT multipliers of these.
struct VfxSourceParticleDesc {
	bool spriteSize = false, meshScale = false, emission = false, lifetime = false;
	bool uniformRandom = true, infinite = false;
	DirectX::XMFLOAT2 spriteA{}, spriteB{}; // full billboard width/height in world metres
	DirectX::XMFLOAT3 meshA{1,1,1}, meshB{1,1,1}; // dimensionless in exported glTF axes
	DirectX::XMFLOAT3 updateRandomA{1,1,1}, updateRandomB{1,1,1};
	VfxVector2Curve spriteScaleOverLife{{},{1,1}};
	VfxColorCurve meshScaleOverLife; // xyz only; empty = identity.
};

struct VfxEmitterDesc {
	std::string name;
	bool renderEnabled = true;
	// Source identity only; foreign paths must never be used as local render resources.
	std::string sourceRenderer;
	std::string sourceMaterialCoverage; // Distinguishes an exported UV surface from original UE graph parity.
	std::string sourceColorCoverage;
	std::vector<std::string> sourceMeshSlots;
	std::vector<std::string> sourceMeshMaterialSlots;
	VfxSourceParticleDesc sourceParticle;
	int burstCount = 0;
	float spawnRate = 0.0f;
	float duration = 0.35f;
	float lifetimeMin = 0.15f;
	float lifetimeMax = 0.45f;
	float velocityMin = 0.0f;
	float velocityMax = 1.0f;
	float velocityConeDeg = 45.0f;
	float gravity = 0.0f;
	float drag = 2.0f;
	float startSize = 0.08f;
	float endSize = 0.02f;
	float angularVelocity = 0.0f;
	float aspectRatio = 1.0f;
	int ribbonSegments = 1;
	float ribbonLength = 0.0f;
	float ribbonTaper = 0.0f;
	float ribbonArc = 0.08f;
	float ribbonNoise = 0.0f;
	float ribbonUvScale = 1.0f;
	bool beamMode = false;
	float beamLength = 0.0f;
	float beamTangentStrength = 0.0f;
	float beamEndpointJitter = 0.0f;
	std::string meshPath;
	float meshScale = 1.0f;
	float meshSpin = 0.0f;
	bool meshRandomYaw = true;
	VfxSortMode sortMode = VfxSortMode::DepthBackToFront;
	int atlasFrameCount = 1;
	float flipbookFps = 0.0f;
	bool flipbookRandomStart = false;
	DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 localJitter = { 0.0f, 0.0f, 0.0f };
	VfxParticleShape shape = VfxParticleShape::SoftDisc;
	VfxFacingMode facingMode = VfxFacingMode::CameraBillboard;
	uint32_t moduleFlags = VfxEmitterModule_None;
	float curlNoiseStrength = 0.0f;
	float curlNoiseFrequency = 1.0f;
	float vortexStrength = 0.0f;
	float vortexRadius = 1.0f;
	float orbitStrength = 0.0f;
	float dynamicMaterialScale = 1.0f;
	VfxMaterialDesc material;
	VfxFloatCurve sizeOverLife;
	VfxColorCurve colorOverLife;
	VfxFloatCurve emissiveOverLife;
	VfxFloatCurve dissolveOverLife;
	VfxFloatCurve distortionOverLife;
	VfxVector2Curve uvScrollOverLife;
};

struct VfxSystemDesc {
	std::string name;
	float duration = 0.65f;
	std::vector<VfxEmitterDesc> emitters;

	bool Empty() const { return emitters.empty(); }
};

struct VfxImportReport {
	std::string sourcePath;
	size_t objectCount = 0;
	size_t emitterCount = 0;
	size_t rendererCount = 0;
	size_t curveCount = 0;
	size_t materialRefCount = 0;
	size_t textureRefCount = 0;
	bool jsonSidecarUsed = false;
	std::string jsonSidecarPath;
	std::vector<std::string> materialRefs;
	std::vector<std::string> textureRefs;
	std::vector<std::string> rendererHints;
	std::vector<std::string> moduleHints;
	std::vector<std::string> staticMeshRefs;
	std::vector<std::string> materialLayerSummaries;
	std::vector<std::string> textureAuditSummaries;
	std::vector<std::string> runtimeCoverageSummaries;
	std::vector<std::string> warnings;
	std::vector<std::string> errors;

	bool HasErrors() const { return !errors.empty(); }
	std::string Summary() const;
};

struct VfxImportDirectorySummary {
	size_t filesScanned = 0;
	size_t filesImported = 0;
	std::vector<VfxImportReport> reports;
};

bool LoadVfxSystemFromDxVfx(const char* path, VfxSystemDesc& outSystem, VfxImportReport* report = nullptr);
bool WriteVfxSystemToDxVfx(const char* path, const VfxSystemDesc& system, VfxImportReport* report = nullptr);
bool WriteNewVfxImportPreview(const char* path, const VfxSystemDesc& system, VfxImportReport& report);
bool ImportVfxSystemFromT3D(const char* path, VfxSystemDesc& outSystem, VfxImportReport* report = nullptr);
// Explicit comparison opt-ins. Neither is used by ordinary imports or gameplay.
bool MakeSourceMeshComparison(VfxSystemDesc& system, VfxImportReport& report, bool geometryOnly);
VfxImportDirectorySummary ImportVfxSystemsFromT3DDirectory(const char* directory, const char* importedDirectory, bool writeDxVfx);

const char* VfxParticleShapeName(VfxParticleShape shape);
const char* VfxBlendModeName(VfxBlendMode mode);
const char* VfxFacingModeName(VfxFacingMode mode);
const char* VfxSortModeName(VfxSortMode mode);
