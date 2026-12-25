/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#pragma once

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <memory>

#include "VfxGraphAsset.h"
#include "ViewFrustumCulling.h"

enum class EffectEventType {
	AttackSwing,
	HitImpact,
	HeavyHitImpact,
	AttackSlamFinisher,
	DeathBurst,
	BloodSpray,
	DodgeDust,
	LockOnMarker,
	RouteGuidePulse,
	InteractHighlight,
	EnemyTelegraph,
	EncounterPulse,
	HealBurst,
	CheckpointFog,
	HandFlameLightning,
	SlashPackFire,
	SlashPackElectric,
	SlashPackMystic,
	ArrowTrail,
	ArrowImpact,
	MagicProjectileTrail,
	MagicBoltImpact,
	MagicAreaImpact,
	EliteCleave,
	EliteLaunchImpact,
	EliteMeleeMobility,
	EliteMagicTrail,
	EliteMagicImpact,
	EliteMeteorTrail,
	EliteMeteorImpact,
	EliteArrowTrail,
	EliteArrowImpact,
	PlayerRiftstepSlash,
	PlayerKingsCleave,
	PlayerStarwheelCyclone,
	PlayerHeavenfallBreaker,
	PlayerAfterimageReversal,
	DeathBloodPool,
	BattlefieldRally,
	BattlefieldHeal,
	BattlefieldHealTarget,
	BattlefieldReviveTarget,
	BattlefieldRevive,
	Count,
	// Explicit graph playback has no gameplay preset, readability boost or event dispatch slot.
	AuthoredGraphPreview = 0xff
};

static constexpr size_t kEffectEventTypeCount = static_cast<size_t>(EffectEventType::Count);
static constexpr uint32_t kEffectParticleNoEmitterIndex = 0xffffffffu;

enum class EffectParticleShape : uint32_t {
	SoftDisc = 0,
	Spark = 1,
	Smoke = 2,
	Ring = 3,
	Slash = 4,
	TextureAtlas = 5,
	Ribbon = 6,
	MeshProxy = 7
};

enum class EffectParticleBlendMode : uint32_t {
	Additive = 0,
	Alpha = 1
};

enum class EffectParticleFacingMode : uint32_t {
	CameraBillboard = 0,
	WorldPlane = 1
};

struct EffectEvent {
	EffectEventType type = EffectEventType::HitImpact;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT4 color = { 1.0f, 0.74f, 0.18f, 1.0f };
	float intensity = 1.0f;
	float lifetime = 0.35f;
	float scale = 1.0f;
	// Optional world-space gameplay coverage. Graph effects use this to expand
	// their spatial layout without turning the particles into one large sprite.
	float coverageRadius = 0.0f;
	bool sphericalVelocity = false;
	uint32_t ownerEntityId = 0;
	uint32_t targetEntityId = 0;
	// Explicit finite owner window for infinite Niagara emitters. Zero = authored graph
	// preview interval; independent of the life of particles emitted inside that window.
	float sourceEmissionSeconds = 0;
	// Still run the exact graph/material particles and fallback. A composed
	// impact can reserve its focal emphasis instead of adding a second light.
	bool transientPointLight = true;
};

struct EffectPreset {
	bool loaded = false;
	int count = -1;
	DirectX::XMFLOAT4 colorPrimary = { 1.0f, 0.74f, 0.18f, 1.0f };
	DirectX::XMFLOAT4 colorSecondary = { 1.0f, 0.92f, 0.38f, 1.0f };
	DirectX::XMFLOAT4 colorRing = { 1.0f, 0.64f, 0.18f, 0.45f };
	float lifetimeScale = 1.0f;
	float sizeScale = 1.0f;
	float velocityScale = 1.0f;
	float gravityScale = 1.0f;
	float dampingScale = 1.0f;
	float bloomScale = 1.0f;
	float alphaScale = 1.0f;
	float ringScale = 1.0f;
	float aspectScale = 1.0f;
	float softness = 1.0f;
};

// Sourced surfaces do not fit the procedural quad/cube GPU pool. Simulate only
// this bounded set locally; the renderer batches immutable indexed geometry.
struct EffectSourceSurface {
	static constexpr size_t Capacity = 256;
	struct Curves {
		VfxColorCurve color; VfxFloatCurve size;
		VfxVector2Curve spriteScale; VfxColorCurve meshScale;
	};
	std::shared_ptr<const Curves> curves; // shared by this emission batch, never copied per frame
	std::string meshPath, texturePath;
	DirectX::XMFLOAT3 position{}, velocity{}, right{}, up{}, forward{};
	DirectX::XMFLOAT4 factor{1,1,1,1};
	float age = 0, lifetime = 1, startSize = 1, endSize = 1, sizeMultiplier = 1, aspect = 1;
	float angle = 0, spin = 0, gravity = 0, drag = 0, alphaCutoff = -1;
	float meshPivotRadius = 0;
	DirectX::XMFLOAT3 sourceBirth{1,1,1}, updateFactor{1,1,1};
	bool nativeDimensions = false;
	DirectX::XMFLOAT3 DrawScale(float normalizedAge) const;
	uint32_t emitterIndex = UINT32_MAX, emitterNameHash = 0;
	bool mesh = false, diagnostic = false, worldPlane = false, twoSided = true, opaque = false;
	bool gameplayVeil = false; // visible this frame only, resubmitted by authoritative gameplay
};

struct EffectParticle {
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 color = { 1.0f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 colorStart = { 1.0f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 colorMid = { 1.0f, 1.0f, 1.0f, 1.0f };
	DirectX::XMFLOAT4 colorEnd = { 1.0f, 1.0f, 1.0f, 0.0f };
	float age = 0.0f;
	float lifetime = 0.35f;
	float startSize = 0.12f;
	float midSize = 0.08f;
	float endSize = 0.02f;
	float sizeMidTime = 0.42f;
	float colorMidTime = 0.45f;
	bool useColorOverLife = false;
	bool useSizeOverLife = false;
	bool useEmissiveOverLife = false;
	bool useDissolveOverLife = false;
	bool useDistortionOverLife = false;
	float gravity = 0.0f;
	float damping = 2.0f;
	float bloomBoost = 1.0f;
	float rotationRadians = 0.0f;
	float angularVelocity = 0.0f;
	float aspectRatio = 1.0f;
	float softness = 1.0f;
	float depthFade = 0.0f;
	uint32_t atlasIndex = 0;
	uint32_t atlasNextIndex = 0;
	uint32_t atlasBaseIndex = 0;
	uint32_t atlasFrameCount = 1;
	uint32_t textureSlot = 0;
	uint32_t noiseTextureSlot = 0;
	uint32_t normalTextureSlot = 0;
	uint32_t flowTextureSlot = 0;
	uint32_t materialFlags = 0;
	uint32_t atlasColumns = 4;
	uint32_t atlasRows = 4;
	float flipbookFps = 0.0f;
	float flipbookStartFrame = 0.0f;
	float atlasFrameBlend = 0.0f;
	uint32_t ribbonId = 0;
	uint32_t ribbonSegmentIndex = 0;
	uint32_t ribbonSegmentCount = 0;
	DirectX::XMFLOAT3 ribbonNextPosition = { 0.0f, 0.0f, 0.0f };
	float ribbonUvScale = 1.0f;
	uint32_t meshProxyKind = 0;
	uint8_t densityCopies = 0;
	uint8_t priority = 1;
	float meshScale = 1.0f;
	float noiseScale = 1.0f;
	float dissolveStrength = 0.0f;
	float distortionStrength = 0.0f;
	float emissiveStart = 1.0f;
	float emissiveMid = 1.0f;
	float emissiveEnd = 1.0f;
	float emissiveMidTime = 0.45f;
	float dissolveStart = 0.0f;
	float dissolveMid = 0.0f;
	float dissolveEnd = 0.0f;
	float dissolveMidTime = 0.55f;
	float distortionStart = 0.0f;
	float distortionMid = 0.0f;
	float distortionEnd = 0.0f;
	float distortionMidTime = 0.45f;
	bool useUvScrollOverLife = false;
	DirectX::XMFLOAT2 uvScrollStart = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 uvScrollMid = { 0.0f, 0.0f };
	DirectX::XMFLOAT2 uvScrollEnd = { 0.0f, 0.0f };
	float uvScrollMidTime = 0.45f;
	DirectX::XMFLOAT2 uvScroll = { 0.0f, 0.0f };
	uint32_t moduleFlags = VfxEmitterModule_None;
	float curlNoiseStrength = 0.0f;
	float curlNoiseFrequency = 1.0f;
	float vortexStrength = 0.0f;
	float vortexRadius = 1.0f;
	float orbitStrength = 0.0f;
	float dynamicMaterialScale = 1.0f;
	DirectX::XMFLOAT3 moduleOrigin = { 0.0f, 0.0f, 0.0f };
	uint32_t moduleSeed = 0;
	float randomPhase = 0.0f;
	float pulseStrength = 0.0f;
	EffectParticleShape shape = EffectParticleShape::SoftDisc;
	EffectParticleBlendMode blendMode = EffectParticleBlendMode::Additive;
	EffectParticleFacingMode facingMode = EffectParticleFacingMode::CameraBillboard;
	VfxSortMode sortMode = VfxSortMode::DepthBackToFront;
	DirectX::XMFLOAT3 axisRight = { 1.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 axisUp = { 0.0f, 1.0f, 0.0f };
	uint32_t sourceEmitterIndex = kEffectParticleNoEmitterIndex;
	uint32_t sourceEmitterNameHash = 0;
};

// One authored emitter command can create many particles on the GPU. Legacy
// procedural paths may still submit count=1 commands, but compound .dxvfx
// graphs no longer expand every burst particle on the CPU.
struct EffectParticleSpawnBatch {
	EffectParticle particleTemplate = {};
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 tangent = { 1.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 forward = { 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 localOffset = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 localJitter = { 0.0f, 0.0f, 0.0f };
	float velocityMin = 0.0f;
	float velocityMax = 0.0f;
	float velocityConeRadians = 0.0f;
	float coverageRadius = 0.0f;
	float coverageInnerRatio = 0.0f;
	float coverageOuterRatio = 1.0f;
	uint32_t count = 1u;
	uint32_t seed = 0u;
	uint32_t sourceSpriteProgram = UINT32_MAX;
	float sourceEventScale = 1.0f;
	bool sphericalVelocity = false;
	bool coverageScatter = false;
	bool exactState = false;
};

struct EffectLight {
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 color = { 1.0f, 1.0f, 1.0f };
	float radius = 4.0f;
	float intensity = 10.0f;
	float age = 0.0f;
	float lifetime = 0.25f;
};

struct EffectBoundsAabb {
	bool available = false;
	DirectX::XMFLOAT3 min = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 max = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 extent = { 0.0f, 0.0f, 0.0f };
	float paddingWorldUnits = 0.0f;
};

struct EffectEmitterLiveBounds {
	bool available = false;
	uint32_t emitterIndex = kEffectParticleNoEmitterIndex;
	uint32_t emitterNameHash = 0;
	size_t activeParticles = 0;
	EffectBoundsAabb worldBounds = {};
	float confidence = 0.0f;
};

struct EffectsLiveBoundsSnapshot {
	bool available = false;
	uint64_t sequence = 0;
	size_t activeParticles = 0;
	size_t emitterCount = 0;
	std::vector<EffectEmitterLiveBounds> emitters;
};

struct EffectsStats {
	bool enabled = false;
	size_t queuedEvents = 0;
	size_t activeParticles = 0;
	size_t spawnedParticles = 0;
	size_t culledParticles = 0;
	size_t deferredParticles = 0;
	size_t spawnBudgetDeferrals = 0;
	size_t offscreenEventSkips = 0;
	size_t offscreenGraphEmitterSkips = 0;
	size_t offscreenModuleSkips = 0;
	size_t hitSparks = 0;
	size_t dodgeDust = 0;
	size_t routeGuidePulses = 0;
	size_t attackTrails = 0;
	size_t lockOnMarkers = 0;
	size_t enemyTelegraphs = 0;
	size_t encounterPulses = 0;
	size_t healBursts = 0;
	size_t checkpointFogs = 0;
	size_t shockwaves = 0;
	size_t smokePuffs = 0;
	size_t slashBursts = 0;
	size_t bloodSprays = 0;
	size_t alphaParticles = 0;
	size_t additiveParticles = 0;
	size_t presetFilesLoaded = 0;
	size_t presetFilesMissing = 0;
	size_t graphFilesLoaded = 0;
	size_t graphFilesMissing = 0;
	size_t graphEmitterSpawns = 0;
	size_t activeGraphInstances = 0;
	size_t graphContinuousSpawns = 0;
	size_t ribbonStripSegments = 0;
	size_t vertexCount = 0;
	size_t vertexBufferBytes = 0;
	size_t activeLights = 0;
	size_t spawnedLights = 0;
	bool bufferGrew = false;
	bool gpuDriven = false;
	bool gpuIndirect = false;
};

class EffectsSystem {
public:
	void BeginFrame(float deltaTime, bool enabled, size_t maxParticles);
	void SetViewFrustumCullData(const ViewFrustumCullData& frustum) { mViewFrustum = frustum; }
	void Emit(const EffectEvent& event);
	void SubmitGameplayVeil(const DirectX::XMFLOAT3& center, const DirectX::XMFLOAT3& normal,
		float width, float height, const DirectX::XMFLOAT4& tint);
	// Exact world-space tip history. Already-emitted segments remain in world
	// space; no procedural arc, attachment offset or deferred re-emission.
	bool EmitWeaponTrailSegment(const DirectX::XMFLOAT3& previousTip,
		const DirectX::XMFLOAT3& tip, const DirectX::XMFLOAT3& bladeAxis,
		const DirectX::XMFLOAT4& color, float width, float lifetime);
	bool EmitGraphFile(const char* path, const EffectEvent& event);
	void Update(float deltaTime);
	void Clear();

	const std::vector<EffectParticle>& GetParticles() const { return mParticles; }
	const std::vector<EffectSourceSurface>& GetSourceSurfaces() const { return mSourceSurfaces; }
	const std::vector<DirectX::XMFLOAT4>& GetSourceSpritePrograms() const { return mSourceSpritePrograms; }
	const std::vector<EffectParticleSpawnBatch>& GetGpuSpawnBatches() const { return mGpuSpawnBatches; }
	const std::vector<EffectLight>& GetLights() const { return mLights; }
	const EffectsStats& GetStats() const { return mStats; }
	const EffectsLiveBoundsSnapshot& GetLiveBoundsSnapshot() const { return mLiveBoundsSnapshot; }
	float GetFrameDeltaTime() const { return mFrameDeltaTime; }
	size_t GetMaxParticles() const { return mMaxParticles; }
	uint64_t GetGpuResetSerial() const { return mGpuResetSerial; }
	bool IsEnabled() const { return mEnabled; }
	bool HasRenderableParticles() const {
		return mEnabled && (!mSourceSurfaces.empty() || !mParticles.empty() || !mGpuSpawnBatches.empty() ||
			!mDeferredParticles.empty() || !mDeferredSpawnBatches.empty() || mGpuActivityRemaining > 0.0f);
	}

private:
	struct ActiveGraphInstance {
		VfxSystemDesc graph;
		EffectEvent event;
		std::vector<float> spawnAccumulators;
		float ownerEnd = 0;
		float age = 0.0f;
		uint32_t seed = 0;
	};
	struct DeferredParticle {
		EffectParticle particle;
		uint64_t readySerial = 0;
	};
	struct DeferredSpawnBatch {
		EffectParticleSpawnBatch batch;
		uint64_t readySerial = 0;
	};

	void ConsumeEvents();
	void LoadPresetAssetsIfNeeded();
	const EffectPreset& PresetFor(EffectEventType type) const;
	void SpawnHitImpact(const EffectEvent& event, bool heavy, bool death);
	void SpawnBloodSpray(const EffectEvent& event);
	void SpawnDeathBloodPool(const EffectEvent& event);
	void SpawnDodgeDust(const EffectEvent& event);
	void SpawnRouteGuidePulse(const EffectEvent& event);
	void SpawnAttackTrail(const EffectEvent& event);
	void SpawnArrowTrail(const EffectEvent& event);
	void SpawnArrowImpact(const EffectEvent& event);
	void SpawnHealBurst(const EffectEvent& event);
	void SpawnBattlefieldMedicalBurst(const EffectEvent& event, bool revive);
	void SpawnCheckpointFog(const EffectEvent& event);
	void SpawnSimpleMarker(const EffectEvent& event);
	bool StartGraphEvent(const EffectEvent& event, const VfxSystemDesc& graph);
	bool SpawnGraphEvent(const EffectEvent& event, const VfxSystemDesc& graph);
	void SpawnGraphEmitterParticles(const EffectEvent& event, const VfxEmitterDesc& emitter, size_t emitterIndex, int count, uint32_t& seed);
	void RouteEmitterParticles(const EffectEvent& event, const VfxEmitterDesc& emitter, size_t emitterIndex, int count, uint32_t& seed);
	void UpdateGraphInstances(float deltaTime);
	uint32_t InternSourceSpriteProgram(const VfxEmitterDesc& emitter);
	void AddParticle(const EffectParticle& particle);
	bool SubmitParticleForGpu(const EffectParticle& particle);
	bool SubmitSpawnBatchForGpu(const EffectParticleSpawnBatch& batch);
	void AddSpawnBatch(const EffectParticleSpawnBatch& batch);
	void DrainDeferredParticles();
	void DrainDeferredSpawnBatches();
	void RebuildLiveBoundsSnapshot();
	void SpawnLightForEvent(const EffectEvent& event);
	void AddLight(const EffectLight& light);

	std::vector<EffectEvent> mEvents;
	std::vector<EffectParticle> mParticles;
	std::vector<EffectSourceSurface> mSourceSurfaces;
	// Append-only while the GPU pool is live: older particles retain valid addresses.
	std::vector<DirectX::XMFLOAT4> mSourceSpritePrograms;
	std::vector<uint32_t> mSourceProgramStarts;
	std::vector<DeferredParticle> mDeferredParticles;
	std::vector<EffectParticleSpawnBatch> mGpuSpawnBatches;
	std::vector<DeferredSpawnBatch> mDeferredSpawnBatches;
	std::vector<EffectLight> mLights;
	std::vector<ActiveGraphInstance> mGraphInstances;
	EffectsLiveBoundsSnapshot mLiveBoundsSnapshot = {};
	ViewFrustumCullData mViewFrustum = {};
	std::vector<size_t> mEmitterBoundsLookup;
	uint64_t mLiveBoundsSnapshotSequence = 0;
	uint64_t mUpdateSerial = 0;
	uint64_t mGpuResetSerial = 1;
	float mLiveBoundsRefreshAccumulator = 1.0f / 15.0f;
	float mFrameDeltaTime = 0.0f;
	float mGpuActivityRemaining = 0.0f;
	size_t mFrameSubmittedParticleCount = 0u;
	std::array<EffectPreset, kEffectEventTypeCount> mPresets = {};
	std::array<VfxSystemDesc, kEffectEventTypeCount> mGraphs = {};
	std::array<bool, kEffectEventTypeCount> mGraphLoaded = {};
	EffectsStats mStats = {};
	size_t mPresetFilesLoaded = 0;
	size_t mPresetFilesMissing = 0;
	size_t mGraphFilesLoaded = 0;
	size_t mGraphFilesMissing = 0;
	size_t mMaxParticles = 393216;
	uint32_t mNextRibbonId = 1;
	bool mPresetsLoaded = false;
	bool mEnabled = true;
};
