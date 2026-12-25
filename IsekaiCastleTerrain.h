#pragma once

#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleVista.h"
#include "IsekaiSiegeTestMapScene.h"
#include "PhysicsWorld.h"
#include "TerrainRenderer.h"

#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

// Game-owned binding for the authored Cloudbreak map. This does not create a
// scene, authorize SDK Actors, or open the Arena. The host gates publication
// to the named castle visit and clears the castle terrain on exit.
namespace IsekaiCastleTerrain {
namespace Detail {

struct DestroyRenderer {
	void operator()(TerrainRenderer* instance) const {
		if (instance) { instance->Shutdown(); delete instance; }
	}
};
using OwnedRenderer = std::unique_ptr<TerrainRenderer, DestroyRenderer>;
// Publish only when both native render and collision cooks are verified.
inline OwnedRenderer renderer;
inline PhysicsTerrainDesc physics;
inline ForwardRenderTargetLayout publishedTargets;
inline IsekaiSiegeTestMaps::Map publishedMap=IsekaiSiegeTestMaps::Map::Original;
struct PendingTerrain {
	ForwardRenderTargetLayout targets;
	std::uint64_t visit=0;
	IsekaiSiegeTestMaps::Map map=IsekaiSiegeTestMaps::Map::Original;
	TerrainAsset core{}, vista{};
	PhysicsTerrainDesc field{};
	OwnedRenderer candidate;
	enum class Stage { AuthorCore, AuthorVista, Mesh, Uploads, Pipeline, Verify } stage=Stage::AuthorCore;
	unsigned uploadCalls=0;
	bool pipelineWaitAnnounced=false;
};
inline std::optional<PendingTerrain> preparing;

inline void Require(bool condition, const char* diagnostic) {
	if (!condition) throw std::runtime_error(diagnostic);
}

inline float LinearByte(unsigned code) {
	const float srgb = static_cast<float>(code) / 255.f;
	return srgb <= .04045f ? srgb / 12.92f : std::pow((srgb+.055f)/1.055f, 2.4f);
}

inline TerrainLayerDesc Layer(const char* name, unsigned rgb, float roughness, float tiles) {
	TerrainLayerDesc result{};
	result.name = name;
	result.baseColor = {LinearByte(rgb >> 16), LinearByte((rgb >> 8) & 0xffu), LinearByte(rgb & 0xffu), 1.f};
	result.roughness = roughness;
	result.textureTiling = tiles;
	result.textureStrength = .93f;
	result.normalStrength = .68f;
	result.roughnessTextureStrength = .82f;
	result.aoStrength = .74f;
	return result;
}

inline void PopulatePbrPaths(TerrainLayerDesc& layer, const char* prefix) {
	const std::string stem = prefix;
	layer.baseColorTexturePath = stem + "_Color.png";
	layer.normalTexturePath = stem + "_NormalDX.png";
	layer.roughnessTexturePath = stem + "_Roughness.png";
	layer.aoTexturePath = stem + "_AmbientOcclusion.png";
}

inline TerrainAsset AuthorAsset(IsekaiSiegeTestMaps::Map map,bool vista) {
	using namespace IsekaiCastleMap;
	const auto profile=IsekaiSiegeTestMaps::ProfileFor(map);
	const bool expanded=map!=IsekaiSiegeTestMaps::Map::Original;
	TerrainAsset asset{};
	asset.debugName = expanded ? profile.id : vista ? "Cloudbreak.RidgeAndVista" : "Cloudbreak.AuthoredRidge";
	asset.procedural = false;
	asset.manualLayerWeights = true;
	asset.cookSettings = {1, 1, true};
	const auto resolution=vista ? profile.vista : profile.core;
	const auto halfSpan=IsekaiSiegeTestMaps::HalfSpan(resolution);
	asset.source.width = asset.source.height = resolution;
	asset.source.spacing = kFieldSpacing;
	asset.source.heightScale = 1.f;
	asset.layers[0] = Layer("Hill pasture", 0x566949, .91f, 64.f);
	asset.layers[1] = Layer("Compacted track", 0x8c7253, .94f, 78.f);
	asset.layers[2] = Layer("Exposed bedrock", 0x6f7471, .86f, 46.f);
	asset.layers[3] = Layer("Courtyard setts", 0x858078, .84f, 86.f);
	PopulatePbrPaths(asset.layers[0], "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG");
#ifdef ISEKAI_GY31_ARENA
	// Reuse the fine gravel of Ground037 at the track's own scale. Road
	// colour comes mainly from the ochre wash, not the grassy surface map.
	// Ship all authored channels: siege does not allow procedural fallback.
	PopulatePbrPaths(asset.layers[1], "Res/Terrain/Textures/grass_1K-PNG/Ground037_1K-PNG");
	asset.layers[1].textureStrength = .28f;
	asset.layers[1].normalStrength = .43f;
#else
	asset.layers[1].baseColorTexturePath = "Res/Terrain/Textures/ForestRootsGround01_ALBEDO_1K.png";
	asset.layers[1].normalTexturePath = "Res/Terrain/Textures/ForestRootsGround01_NORMAL_DX_1K.png";
	asset.layers[1].roughnessTexturePath = "Res/Terrain/Textures/ForestRootsGround01_ROUGH_1K.png";
	asset.layers[1].aoTexturePath = "Res/Terrain/Textures/ForestRootsGround01_AO_1K.png";
#endif
	PopulatePbrPaths(asset.layers[2], "Res/Terrain/Textures/Rock063_2K-PNG/Rock063_2K-PNG");
	PopulatePbrPaths(asset.layers[3], "Res/Terrain/Textures/PavingStones054_1K-PNG/PavingStones054_1K-PNG");
	// The native terrain shader divides repeat count by world span.
	for (auto& layer:asset.layers) layer.textureTiling *= halfSpan/kFieldHalfSpan;

	const auto checkTexture = [](const std::string& path) {
		if (path.rfind("builtin:", 0) == 0) return;
		std::error_code fsError;
		if (!std::filesystem::is_regular_file(path, fsError)) throw std::runtime_error("missing authored terrain map: " + path);
	};
	for (const auto& layer : asset.layers) {
		checkTexture(layer.baseColorTexturePath);
		checkTexture(layer.normalTexturePath);
		checkTexture(layer.roughnessTexturePath);
		checkTexture(layer.aoTexturePath);
	}

	const size_t count = static_cast<size_t>(resolution)*resolution;
	asset.source.heights.reserve(count);
	asset.source.layerWeights.reserve(count);
	for (unsigned z = 0; z < resolution; ++z) {
		for (unsigned x = 0; x < resolution; ++x) {
			const float localX = x*kFieldSpacing - halfSpan, localZ = z*kFieldSpacing - halfSpan;
			const float worldLocalZ=localZ+profile.centerZ;
			const float h=expanded ? (vista ? IsekaiSiegeTestMaps::VistaHeight(map,localX,worldLocalZ) :
				IsekaiSiegeTestMaps::Height(map,localX,worldLocalZ)) :
				vista ? IsekaiCastleVista::Height(localX,localZ) : AuthoredHeight(localX,localZ);
			const auto w=expanded ? (vista ? IsekaiSiegeTestMaps::VistaWeights(map,localX,worldLocalZ) :
				IsekaiSiegeTestMaps::Weights(map,localX,worldLocalZ)) :
				vista ? IsekaiCastleVista::Weights(localX,localZ) : SurfaceWeights(localX,localZ);
			const float sum = w.grass + w.compactedTrack + w.exposedStone + w.courtSetts;
			Require(std::isfinite(h) && std::isfinite(sum) && std::fabs(sum - 1.f) <= .00001f &&
				w.grass >= 0.f && w.compactedTrack >= 0.f && w.exposedStone >= 0.f && w.courtSetts >= 0.f,
				"invalid authored height or material weight");
			asset.source.heights.push_back(h);
			asset.source.layerWeights.push_back({w.grass, w.compactedTrack, w.exposedStone, w.courtSetts});
		}
	}
	return asset;
}

inline void VerifyRenderMesh(const TerrainCookedMesh& mesh, const TerrainAsset& authored,
	const TerrainAsset& combatCore,const PhysicsTerrainDesc& field,IsekaiSiegeTestMaps::Map map) {
	using namespace IsekaiCastleMap;
	const auto profile=IsekaiSiegeTestMaps::ProfileFor(map);
	const auto n=profile.vista, coreN=profile.core, shift=(n-coreN)/2;
	const auto halfSpan=IsekaiSiegeTestMaps::HalfSpan(n);
	Require(mesh.width == n && mesh.height == n && mesh.spacing == kFieldSpacing &&
		mesh.vertices.size() == n*n && mesh.indices.size() == (n-1)*(n-1)*6,
		"render vista mesh dimensions differ");
	for (size_t i = 0; i < mesh.vertices.size(); ++i) {
		const auto& v = mesh.vertices[i];
		const auto& p = v.position;
		const auto& w = authored.source.layerWeights[i];
		Require(p.x == kWorldOriginX + (static_cast<float>(i%n)*kFieldSpacing-halfSpan) &&
			p.z == kWorldOriginZ+profile.centerZ + (static_cast<float>(i/n)*kFieldSpacing-halfSpan) &&
			p.y == authored.source.heights[i], "render vista point differs from authored grid");
		Require(std::fabs(v.layerWeights.x - w.x) <= .00001f && std::fabs(v.layerWeights.y - w.y) <= .00001f &&
			std::fabs(v.layerWeights.z - w.z) <= .00001f && std::fabs(v.layerWeights.w - w.w) <= .00001f,
			"renderer changed paint layer weights");
	}
	for (unsigned z=0;z<coreN;++z) for (unsigned x=0;x<coreN;++x) {
		const size_t core=z*coreN+x;
		const auto& v=mesh.vertices[(z+shift)*n+x+shift];
		const auto& w=combatCore.source.layerWeights[core];
		const auto& actual=authored.source.layerWeights[(z+shift)*n+x+shift];
		Require(v.position.x == field.origin.x+x*kFieldSpacing &&
			v.position.z == field.origin.z+z*kFieldSpacing &&
			v.position.y == field.heights[core] && v.position.y==combatCore.source.heights[core] &&
			actual.x==w.x && actual.y==w.y && actual.z==w.z && actual.w==w.w,
			"visual vista changed signed combat-core geometry or paint");
	}
	// BuildTerrainCookedMesh with renderMatchesCollision keeps the same two
	// upward-facing 00→11 facets as the native heightfield and chunk upload.
	for (unsigned z = 0; z + 1 < n; ++z) {
		for (unsigned x = 0; x + 1 < n; ++x) {
			const unsigned a = z*n+x;
			const std::array<unsigned, 6> expected{a, a+n+1, a+1, a, a+n, a+n+1};
			const size_t index = (z*(n-1)+x)*6;
			for (size_t j = 0; j < expected.size(); ++j)
				Require(mesh.indices[index+j] == expected[j], "render facet uses the wrong diagonal or winding");
		}
	}
}
} // namespace Detail

inline const PhysicsTerrainDesc* PhysicsSurface() {
	const auto binding=IsekaiSiegeTestMaps::ActiveVisit();
	return binding && Detail::renderer && Detail::renderer->IsReady() &&
		Detail::publishedMap==binding->map ? &Detail::physics : nullptr;
}

inline void CancelPreparation() { Detail::preparing.reset(); }
inline bool PreparingFor(std::uint64_t visit) {
	return visit && Detail::preparing && Detail::preparing->visit==visit;
}
inline void CancelPreparationFor(std::uint64_t visit) {
	if (PreparingFor(visit)) CancelPreparation();
}

inline TerrainRenderer::PreparationStep PrepareStep(ID3D12GraphicsCommandList* cmd, const TerrainRendererLightingResources& lighting,
	const ForwardRenderTargetLayout& targets) {
	using namespace IsekaiCastleMap;
	using namespace Detail;
	using Step = TerrainRenderer::PreparationStep;
	using Stage = PendingTerrain::Stage;
	const auto binding=IsekaiSiegeTestMaps::ActiveVisit();
	if (!binding) {
		CancelPreparation();
		std::fprintf(stderr,"[CloudbreakTerrain] no current visit owns terrain preparation\n");
		return Step::Failed;
	}
	const auto map=binding->map;
	const auto profile=IsekaiSiegeTestMaps::ProfileFor(map);
	const auto coreSpan=IsekaiSiegeTestMaps::HalfSpan(profile.core);
	// A previously published instance survives a failed refresh. There is no
	// generic or flat terrain fallback in this binding.
	if (PhysicsSurface() && targets == publishedTargets) {
		CancelPreparation();
		return Step::Ready;
	}
	try {
		Require(cmd != nullptr, "missing native terrain command list");
		if (!preparing || !(preparing->targets==targets) || preparing->visit!=binding->visit || preparing->map!=map) {
			preparing.emplace();
			preparing->targets=targets;
			preparing->visit=binding->visit;
			preparing->map=map;
		}
		auto& draft=*preparing;
		const auto log=[](const char* stage, unsigned upload=0) {
			std::printf("[CloudbreakTerrainPrepare] stage=%s upload=%u\n",stage,upload);
			std::fflush(stdout);
		};
		switch (draft.stage) {
		case Stage::AuthorCore: {
			log("author_collision");
			draft.core=AuthorAsset(map,false);
			auto cooked = BuildTerrainCollisionHeightfield(draft.core);
			Require(cooked.width == profile.core && cooked.height == profile.core &&
				cooked.spacing == kFieldSpacing && cooked.heights.size() == profile.core*profile.core &&
				cooked.origin.x == -coreSpan && cooked.origin.y == 0.f && cooked.origin.z == -coreSpan,
				"invalid native castle collision cook");
			auto& field=draft.field;
			field.ownerKey = kTerrainOwner;
			field.debugName = profile.id;
			field.origin = {kWorldOriginX+cooked.origin.x, cooked.origin.y, kWorldOriginZ+profile.centerZ+cooked.origin.z};
			field.spacing = cooked.spacing;
			field.sampleCount = cooked.width;
			field.heights = std::move(cooked.heights);
			field.supportsFallbackCharacters = true;
			field.orientedStaticGround = true;
			field.collisionMask = DefaultPhysicsCollisionMask(field.collisionLayer);
			field.sampleRevision = kSourceRevision+static_cast<std::uint64_t>(map)+
				(map==IsekaiSiegeTestMaps::Map::City ? 3u : 0u); // city frontage, stairs and north door aprons
			draft.stage=Stage::AuthorVista;
			return Step::Pending;
		}
		case Stage::AuthorVista:
			log("author_vista");
			draft.vista=AuthorAsset(map,true);
			draft.stage=Stage::Mesh;
			return Step::Pending;
		case Stage::Mesh:
			log("render_mesh");
			draft.candidate.reset(new TerrainRenderer{});
			// Keep the same translated mesh, signed paint, and authored PBR.
			Require(draft.candidate->Init(cmd, lighting, nullptr, &draft.vista, {kWorldOriginX, kWorldOriginZ+profile.centerZ}, 0, {},
				TerrainRenderer::PinnedMaterials::AuthoredPbrStochasticPasture,true,map==IsekaiSiegeTestMaps::Map::City),
				"native castle terrain mesh preparation failed");
			Require(draft.candidate->AdvanceAuthoredPbrForwardPipeline(targets)!=Step::Failed,
				"cannot queue native castle terrain forward binding");
			draft.stage=Stage::Uploads;
			return Step::Pending;
		case Stage::Uploads: {
			log("upload",++draft.uploadCalls);
			const auto result=draft.candidate->AdvanceAuthoredPbrUploads(cmd);
			Require(result!=Step::Failed,"native castle terrain upload failed");
			if (result==Step::Ready) draft.stage=Stage::Pipeline;
			return Step::Pending;
		}
		case Stage::Pipeline: {
			if (!draft.pipelineWaitAnnounced) {
				log("forward_pipeline");
				draft.pipelineWaitAnnounced=true;
			}
			const auto result=draft.candidate->AdvanceAuthoredPbrForwardPipeline(targets);
			Require(result!=Step::Failed,"native castle terrain forward binding failed");
			if (result==Step::Pending) return Step::Pending;
			draft.stage=Stage::Verify;
			return Step::Pending;
		}
		case Stage::Verify: break;
		}
		log("verify_and_publish");
		const auto& textureStats = draft.candidate->GetLastStats();
		Require(textureStats.layerTexturesEnabled && textureStats.layerTextureCount == 12 &&
			textureStats.layerTextureLoadedCount == 12 && textureStats.layerTextureProceduralCount == 0,
			"authored PBR terrain texture sets are incomplete");
		VerifyRenderMesh(draft.candidate->GetCookedMesh(), draft.vista, draft.core, draft.field,map);
		physics = std::move(draft.field);
		renderer = std::move(draft.candidate);
		publishedTargets = targets;
		publishedMap = map;
		CancelPreparation();
		std::printf("[CloudbreakTerrain] map=%s revision=%llu owner=%llu grid=%ux%u step=%.3fm vertices=%zu vista=%ux%u appearance=authored_pbr textureSrvs=%zu textureBytes=%zu\n",
			profile.id,
			static_cast<unsigned long long>(physics.sampleRevision), static_cast<unsigned long long>(physics.ownerKey),
			profile.core,profile.core,physics.spacing,physics.heights.size(),
			profile.vista,profile.vista,
			textureStats.layerTextureLoadedCount, textureStats.layerTextureGpuBytes);
		return Step::Ready;
	} catch (const std::exception& error) {
		std::fprintf(stderr, "[CloudbreakTerrain] castle terrain unavailable: %s\n", error.what());
		CancelPreparation();
		return Step::Failed;
	}
}

inline TerrainRenderer* SingleDrawRenderer() {
	return PhysicsSurface() ? Detail::renderer.get() : nullptr;
}

inline void Draw(const RenderFrameContext& context) {
	if (PhysicsSurface()) Detail::renderer->Draw(context);
}

inline size_t DrawShadow(const ShadowRenderContext& context, bool coalesceFullLod0 = false,
	TerrainShadowSubmissionStats* stats = nullptr) {
	return PhysicsSurface() ? Detail::renderer->DrawShadow(context, TerrainRenderer::ChunkSide::All, coalesceFullLod0, stats) : 0;
}

inline void Release() {
	CancelPreparation();
	Detail::renderer.reset();
	Detail::physics = {};
	Detail::publishedTargets = {};
}
} // namespace IsekaiCastleTerrain
