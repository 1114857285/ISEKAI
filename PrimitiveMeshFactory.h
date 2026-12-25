/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#pragma once

#include <DirectXMath.h>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// Target interface for the next phase: real placeable primitive meshes.
// DebugDraw wire primitives stay transient; PrimitiveMeshFactory outputs normal renderable mesh data.
enum class PrimitiveMeshKind {
	Cube,
	Sphere,
	Capsule,
	Cylinder,
	Cone,
	Plane,
	Grid,
	// Keep new values after Grid so existing serialized numeric kinds stay stable.
	Wedge,
	Pyramid,
	Octahedron,
	CharacterBevelBox,
	CharacterSkull,
	CharacterHair,
	CharacterTunic,
	CharacterCoat,
	CharacterCuirass,
	CharacterLimb,
	CharacterCrest,
	CharacterMuzzle,
	CharacterGel,
	CharacterBoot,
	CultureSkull,
	CultureTunic,
	CultureBoot,
	CultureDogDropLeft, CultureDogDropRight,
	CultureDogPrickLeft, CultureDogPrickRight,
	CultureFoxLeft, CultureFoxRight,
	CultureDemonLeft, CultureDemonRight,
	CultureDogDropTail, CultureDogPrickTail, CultureFoxTail, CultureFoxTip,
	CultureSleeve, CultureForearm, CultureUpperTrousers, CultureLowerTrousers,
	CulturePelvis, CultureHand, CultureGripHand,
	CultureBootHeel, CultureBootToe, CultureBootWideHeel, CultureBootWideToe,
	CultureMidPelvis, CultureMidHand, CultureMidBoot,
	CultureMidBootHeel, CultureMidBootToe, CultureMidBootWideHeel, CultureMidBootWideToe,
	CultureHairBob, CultureHairCrop, CultureHairBobFar, CultureHairCropFar,
	SiegeQuiverShell, SiegeQuiverFletching,
	HeroHairSweep, HeroHairNia, HeroTunic, HeroShoulder, HeroSleeve, HeroTravelVest,
	HeroSkull, HeroHairLock, HeroEyeGraphic, HeroIrisGraphic
#ifdef ISEKAI_GY31_ARENA
	// Appended only in the GY31 edition. Do not renumber serialized game meshes.
	, TrialHelm, TrialScout, TrialVanguard, TrialComet, TrialCollar, TrialMantle,
	TrialShoulder, TrialBracer, TrialValley, TrialCityRidge
#endif
	// Runtime-only stone proxies. Existing game and arena values stay stable.
	, FractureSpall, FractureShard, FractureSlab
};

inline constexpr std::size_t kPrimitiveMeshKindCount = static_cast<std::size_t>(PrimitiveMeshKind::FractureSlab) + 1;

struct PrimitiveMeshBuildDesc {
	PrimitiveMeshKind kind = PrimitiveMeshKind::Cube;
	DirectX::XMFLOAT3 size = { 1.0f, 1.0f, 1.0f };
	float radius = 0.5f;
	float height = 1.0f;
	uint32_t segments = 24;
	bool generateTangents = true;
	bool generateUv = true;
};

struct PrimitiveMeshVertex {
	DirectX::XMFLOAT3 position = {};
	DirectX::XMFLOAT3 normal = {};
	DirectX::XMFLOAT4 tangent = { 1.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT2 texcoord = {};
};

struct PrimitiveMeshMaterialSlot {
	uint32_t startIndex = 0;
	uint32_t indexCount = 0;
	DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
	std::wstring baseColorTexturePath;
	std::wstring normalTexturePath;
	std::wstring roughnessTexturePath;
	std::wstring metallicTexturePath;
	std::wstring aoTexturePath;
	std::wstring emissiveTexturePath;
	std::string materialName;
	bool clampTextureUv = false;
	DirectX::XMFLOAT4 textureUvClampRect = { 0.0f, 0.0f, 1.0f, 1.0f };
};

struct PrimitiveMeshCollisionPart {
	uint32_t startIndex = 0;
	uint32_t indexCount = 0;
	DirectX::XMFLOAT3 localCenter = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 localHalfExtents = { 0.5f, 0.5f, 0.5f };
	std::string name;
};

struct PrimitiveMeshData {
	std::vector<PrimitiveMeshVertex> vertices;
	std::vector<uint32_t> indices;
	std::vector<PrimitiveMeshMaterialSlot> materialSlots;
	std::vector<PrimitiveMeshCollisionPart> collisionParts;
};

class PrimitiveMeshFactory {
public:
	// Implementation comes next phase with EcsPrimitiveRenderableComponent + Collider integration.
	static PrimitiveMeshData Build(const PrimitiveMeshBuildDesc& desc);
	// Along the central front/back facet in the same normalized frame as Build.
	static float CharacterProfileSurfaceZ(PrimitiveMeshKind kind,float normalizedY,bool front);
};
