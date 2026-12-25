/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include "EffectsSystem.h"
#include "VfxSourceGeometryCache.h"
#include "DebugRuntimeSettings.h"
#include "RuntimeEnvironment.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <limits>
#include <sstream>
#include <string>
#include <utility>

using namespace DirectX;

namespace {
	constexpr float kTwoPi = 6.28318530718f;
	constexpr size_t kEffectEventQueueCapacity = 8192;
	constexpr size_t kEffectGraphInstanceCapacity = 2048;
	constexpr size_t kEffectParticleWarmCapacity = 8192;
	constexpr size_t kEffectDeferredParticleCapacity = 32768;
	constexpr size_t kEffectSpawnBatchWarmCapacity = 8192;
	constexpr size_t kEffectDeferredSpawnBatchCapacity = 8192;
	constexpr size_t kEffectFrameSpawnBudget = 4096;
	constexpr size_t kEffectFrameCriticalSpawnBudget = 6144;
	constexpr int kEffectGraphBurstParticlesPerEmitter = 4096;
	constexpr int kEffectGraphContinuousParticlesPerEmitterFrame = 512;
	constexpr size_t kEffectDensityCopyPressureStart = 65536;
	constexpr size_t kEffectModuleHalfRatePressure = 24576;
	constexpr size_t kEffectModuleQuarterRatePressure = 49152;
	constexpr float kEffectLiveBoundsRefreshInterval = 1.0f / 15.0f;

	size_t ResolveEffectFrameSpawnBudget(size_t maxParticles, uint8_t priority) {
		if (GetDebugRuntimeSettings().effectsFullFidelity) {
			// Preserve the authored timing of compound impacts. The preallocated GPU
			// pool remains the hard safety limit, so this does not create unbounded
			// allocations or return to per-particle object churn.
			return maxParticles;
		}
		return (std::min)(maxParticles, priority >= 2u
			? kEffectFrameCriticalSpawnBudget
			: kEffectFrameSpawnBudget);
	}
	constexpr uint32_t kAtlasSlash01 = 0;
	constexpr uint32_t kAtlasSlash02 = 1;
	constexpr uint32_t kAtlasSpark01 = 2;
	constexpr uint32_t kAtlasSpark03 = 3;
	constexpr uint32_t kAtlasSmoke01 = 4;
	constexpr uint32_t kAtlasSmoke05 = 5;
	constexpr uint32_t kAtlasCircle01 = 6;
	constexpr uint32_t kAtlasCircle03 = 7;
	constexpr uint32_t kAtlasMagic01 = 8;
	constexpr uint32_t kAtlasMagic03 = 9;
	constexpr uint32_t kAtlasStar02 = 10;
	constexpr uint32_t kAtlasStar05 = 11;
	constexpr uint32_t kAtlasTrace01 = 12;
	constexpr uint32_t kAtlasTrace03 = 13;
	constexpr uint32_t kAtlasFire01 = 14;
	constexpr uint32_t kAtlasDirt03 = 15;
	constexpr uint32_t kTextureSpark = 2;
	constexpr uint32_t kTextureSmokeCircle = 5;
	constexpr uint32_t kTextureMicroNoise = 52;
	constexpr uint32_t kTextureRaindropSplash = 55;
	constexpr uint32_t kTextureSand = 59;

	float Hash01(uint32_t& state) {
		state = state * 1664525u + 1013904223u;
		return static_cast<float>((state >> 8) & 0x00ffffffu) / static_cast<float>(0x01000000u);
	}

	uint32_t HashEmitterNameFnv1a(const std::string& name) {
		uint32_t hash = 2166136261u;
		for (unsigned char c : name) {
			hash ^= static_cast<uint32_t>(c);
			hash *= 16777619u;
		}
		return hash == 0 ? 2166136261u : hash;
	}

	XMFLOAT3 Add3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x + b.x, a.y + b.y, a.z + b.z };
	}

	XMFLOAT3 Sub3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	XMFLOAT3 Scale3(const XMFLOAT3& value, float scale) {
		return { value.x * scale, value.y * scale, value.z * scale };
	}

	XMFLOAT3 Color3From4(const XMFLOAT4& color) {
		return {
			(std::max)(0.0f, color.x),
			(std::max)(0.0f, color.y),
			(std::max)(0.0f, color.z)
		};
	}

	float MaxColorChannel(const XMFLOAT3& color) {
		return (std::max)(color.x, (std::max)(color.y, color.z));
	}

	float Dot3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	float Length3(const XMFLOAT3& value) {
		return std::sqrt((std::max)(0.0f, Dot3(value, value)));
	}

	XMFLOAT3 Cross3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return {
			a.y * b.z - a.z * b.y,
			a.z * b.x - a.x * b.z,
			a.x * b.y - a.y * b.x
		};
	}

	XMFLOAT3 Normalize3Or(const XMFLOAT3& value, const XMFLOAT3& fallback) {
		const float lenSq = value.x * value.x + value.y * value.y + value.z * value.z;
		if (lenSq <= 0.000001f) {
			return fallback;
		}
		const float invLen = 1.0f / std::sqrt(lenSq);
		return { value.x * invLen, value.y * invLen, value.z * invLen };
	}

	void ClampVelocity(EffectParticle& particle, float maxSpeed) {
		const float speed = Length3(particle.velocity);
		if (speed <= maxSpeed || speed <= 0.0001f) {
			return;
		}
		particle.velocity = Scale3(particle.velocity, maxSpeed / speed);
	}

	float WaveNoise(float x, float y, float z, float seed) {
		const float a = std::sin(x * 1.618f + y * 0.733f + z * 2.071f + seed * 0.017f);
		const float b = std::sin(x * -0.419f + y * 2.311f + z * 0.977f + seed * 0.031f);
		const float c = std::sin(x * 2.073f + y * -1.171f + z * 0.533f + seed * 0.047f);
		return (a + b * 0.7f + c * 0.45f) * 0.465f;
	}

	void ApplyParticleModules(EffectParticle& particle, float dt) {
		if (particle.moduleFlags == VfxEmitterModule_None || dt <= 0.0f) {
			return;
		}
		const float normalizedAge = particle.lifetime > 0.001f
			? (std::max)(0.0f, (std::min)(particle.age / particle.lifetime, 1.0f))
			: 1.0f;
		if ((particle.moduleFlags & VfxEmitterModule_CurlNoise) != 0 && particle.curlNoiseStrength > 0.0f) {
			const float freq = (std::max)(0.05f, particle.curlNoiseFrequency);
			const float seed = static_cast<float>(particle.moduleSeed & 0xffffu);
			const float px = particle.position.x * freq + particle.age * 0.85f;
			const float py = particle.position.y * freq + particle.age * 0.47f;
			const float pz = particle.position.z * freq - particle.age * 0.63f;
			const XMFLOAT3 field = {
				WaveNoise(py, pz, px, seed + 13.0f),
				WaveNoise(pz, px, py, seed + 29.0f) * 0.65f,
				WaveNoise(px, py, pz, seed + 47.0f)
			};
			const float fade = std::sin(normalizedAge * 3.14159265359f);
			particle.velocity = Add3(particle.velocity, Scale3(field, particle.curlNoiseStrength * fade * dt));
		}
		if ((particle.moduleFlags & VfxEmitterModule_Vortex) != 0 && std::fabs(particle.vortexStrength) > 0.0001f) {
			const XMFLOAT3 radial = Sub3(particle.position, particle.moduleOrigin);
			const XMFLOAT3 radialXZ = { radial.x, 0.0f, radial.z };
			const float radius = (std::max)(0.05f, particle.vortexRadius);
			const float distance = Length3(radialXZ);
			const float falloff = 1.0f - (std::min)(distance / radius, 1.0f);
			const XMFLOAT3 tangent = Normalize3Or({ -radialXZ.z, 0.0f, radialXZ.x }, { 1.0f, 0.0f, 0.0f });
			const XMFLOAT3 lift = { 0.0f, 0.35f * falloff, 0.0f };
			particle.velocity = Add3(particle.velocity, Scale3(Add3(tangent, lift), particle.vortexStrength * falloff * dt));
		}
		if ((particle.moduleFlags & VfxEmitterModule_Orbit) != 0 && std::fabs(particle.orbitStrength) > 0.0001f) {
			const XMFLOAT3 radial = Sub3(particle.position, particle.moduleOrigin);
			const XMFLOAT3 axis = { 0.0f, 1.0f, 0.0f };
			const XMFLOAT3 tangent = Normalize3Or(Cross3(axis, radial), { 1.0f, 0.0f, 0.0f });
			const float fade = 0.35f + 0.65f * (1.0f - normalizedAge);
			particle.velocity = Add3(particle.velocity, Scale3(tangent, particle.orbitStrength * fade * dt));
		}
		if ((particle.moduleFlags & VfxEmitterModule_DynamicMaterial) != 0) {
			const float scale = (std::max)(0.05f, particle.dynamicMaterialScale);
			particle.materialFlags |= 1u;
			particle.uvScroll.x += dt * 0.18f * scale;
			particle.uvScroll.y -= dt * 0.13f * scale;
			particle.dissolveStrength = (std::max)(particle.dissolveStrength, (0.12f + normalizedAge * 0.28f) * (std::min)(scale, 2.0f));
			particle.distortionStrength = (std::max)(particle.distortionStrength, (0.10f + std::sin(normalizedAge * 3.14159265359f) * 0.22f) * (std::min)(scale, 2.0f));
		}
		ClampVelocity(particle, 18.0f);
	}

	float FloatCurveMidTime(const VfxFloatCurve& curve, float fallback) {
		return curve.keys.size() > 1 ? curve.keys[1].time : fallback;
	}

	float Vector2CurveMidTime(const VfxVector2Curve& curve, float fallback) {
		return curve.keys.size() > 1 ? curve.keys[1].time : fallback;
	}

	// These samples depend only on authored data, never on a ribbon segment or
	// random state. Preserve Evaluate and later expression order exactly.
	template <typename Curve>
	auto SampleEmitterFixedCurve(const Curve& curve, float midTime) {
		using Value = decltype(curve.defaultValue);
		if (curve.Empty()) return std::array<Value, 3>{};
		return std::array<Value, 3>{ curve.Evaluate(0.0f), curve.Evaluate(midTime), curve.Evaluate(1.0f) };
	}

	void BuildBasisFromNormal(const XMFLOAT3& normal, XMFLOAT3& tangent, XMFLOAT3& bitangent) {
		tangent = std::fabs(normal.y) < 0.92f
			? Normalize3Or({ normal.z, 0.0f, -normal.x }, { 1.0f, 0.0f, 0.0f })
			: XMFLOAT3{ 1.0f, 0.0f, 0.0f };
		bitangent = Normalize3Or(Cross3(normal, tangent), { 0.0f, 0.0f, 1.0f });
	}

	XMFLOAT3 RandomDirectionInCone(uint32_t& seed, const XMFLOAT3& axis, float maxAngleRadians) {
		const XMFLOAT3 forward = Normalize3Or(axis, { 0.0f, 1.0f, 0.0f });
		XMFLOAT3 tangent = {};
		XMFLOAT3 bitangent = {};
		BuildBasisFromNormal(forward, tangent, bitangent);
		const float angle = (std::max)(0.0f, (std::min)(maxAngleRadians, 3.14159265359f));
		const float minCosTheta = std::cos(angle);
		const float cosTheta = 1.0f - Hash01(seed) * (1.0f - minCosTheta);
		const float sinTheta = std::sqrt((std::max)(0.0f, 1.0f - cosTheta * cosTheta));
		const float azimuth = Hash01(seed) * kTwoPi;
		return Normalize3Or(Add3(
			Scale3(forward, cosTheta),
			Add3(
				Scale3(tangent, std::cos(azimuth) * sinTheta),
				Scale3(bitangent, std::sin(azimuth) * sinTheta))), forward);
	}

	XMFLOAT3 RandomHemisphere(uint32_t& seed, const XMFLOAT3& normal, float spread) {
		const float angle = Hash01(seed) * kTwoPi;
		const float radial = std::sqrt(Hash01(seed)) * spread;
		XMFLOAT3 tangent = {};
		XMFLOAT3 bitangent = {};
		BuildBasisFromNormal(normal, tangent, bitangent);
		XMFLOAT3 direction = Add3(normal, Add3(
			Scale3(tangent, std::cos(angle) * radial),
			Scale3(bitangent, std::sin(angle) * radial)));
		return Normalize3Or(direction, normal);
	}

	std::string Trim(const std::string& value) {
		size_t begin = 0;
		while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
			++begin;
		}
		size_t end = value.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
			--end;
		}
		return value.substr(begin, end - begin);
	}

	std::string Lower(std::string value) {
		for (char& ch : value) {
			ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
		}
		return value;
	}

	bool ContainsNoCase(const std::string& value, const char* token) {
		if (!token || !token[0]) {
			return false;
		}
		return Lower(value).find(Lower(token)) != std::string::npos;
	}

	uint32_t MeshProxyKindForVfxMeshPath(const std::string& path) {
		const std::string lowerPath = Lower(path);
		if (lowerPath.find("cubedebris") != std::string::npos || lowerPath.find("voxeldebris") != std::string::npos) {
			return 6u;
		}
		if (lowerPath.find("helix") != std::string::npos) {
			return 2u;
		}
		if (lowerPath.find("cylinder") != std::string::npos) {
			return 3u;
		}
		if (lowerPath.find("halfsphere") != std::string::npos) {
			return 4u;
		}
		if (lowerPath.find("groundattack") != std::string::npos) {
			return 5u;
		}
		if (lowerPath.find("stone") != std::string::npos || lowerPath.find("rock") != std::string::npos) {
			return 1u;
		}
		return 0u;
	}

	float ClampScale(float value, float fallback, float minValue, float maxValue) {
		if (!std::isfinite(value)) {
			return fallback;
		}
		return (std::max)(minValue, (std::min)(value, maxValue));
	}

	float EffectsCountScale() {
		return ClampScale(GetDebugRuntimeSettings().effectsCountScale, 3.0f, 1.0f, 12.0f);
	}

	float EffectsParticleSizeScale() {
		return ClampScale(GetDebugRuntimeSettings().effectsParticleSizeScale, 3.0f, 1.0f, 6.0f);
	}

	bool UsesBattlefieldParticleSizeScale(EffectEventType type) {
		switch (type) {
		case EffectEventType::AttackSwing:
		case EffectEventType::HitImpact:
		case EffectEventType::HeavyHitImpact:
		case EffectEventType::AttackSlamFinisher:
		case EffectEventType::DeathBurst:
		case EffectEventType::BloodSpray:
		case EffectEventType::DodgeDust:
		case EffectEventType::HandFlameLightning:
		case EffectEventType::SlashPackFire:
		case EffectEventType::SlashPackElectric:
		case EffectEventType::SlashPackMystic:
		case EffectEventType::ArrowTrail:
		case EffectEventType::ArrowImpact:
		case EffectEventType::MagicProjectileTrail:
		case EffectEventType::MagicBoltImpact:
		case EffectEventType::MagicAreaImpact:
		case EffectEventType::EliteCleave:
		case EffectEventType::EliteLaunchImpact:
		case EffectEventType::EliteMeleeMobility:
		case EffectEventType::EliteMagicTrail:
		case EffectEventType::EliteMagicImpact:
		case EffectEventType::EliteMeteorTrail:
		case EffectEventType::EliteMeteorImpact:
		case EffectEventType::EliteArrowTrail:
		case EffectEventType::EliteArrowImpact:
		case EffectEventType::PlayerRiftstepSlash:
		case EffectEventType::PlayerKingsCleave:
		case EffectEventType::PlayerStarwheelCyclone:
		case EffectEventType::PlayerHeavenfallBreaker:
		case EffectEventType::PlayerAfterimageReversal:
		case EffectEventType::BattlefieldRally:
		case EffectEventType::BattlefieldHeal:
		case EffectEventType::BattlefieldHealTarget:
		case EffectEventType::BattlefieldReviveTarget:
		case EffectEventType::BattlefieldRevive:
			return true;
		default:
			return false;
		}
	}

	bool UsesGameplayCoverageScale(EffectEventType type) {
		switch (type) {
		case EffectEventType::MagicBoltImpact:
		case EffectEventType::MagicAreaImpact:
		case EffectEventType::EliteCleave:
		case EffectEventType::EliteMagicImpact:
		case EffectEventType::EliteMeteorImpact:
		case EffectEventType::EliteArrowImpact:
		case EffectEventType::PlayerRiftstepSlash:
		case EffectEventType::PlayerKingsCleave:
		case EffectEventType::PlayerStarwheelCyclone:
		case EffectEventType::PlayerHeavenfallBreaker:
		case EffectEventType::PlayerAfterimageReversal:
		case EffectEventType::BattlefieldRally:
		case EffectEventType::BattlefieldHeal:
		case EffectEventType::BattlefieldRevive:
			return true;
		default:
			return false;
		}
	}

	bool UsesCombatGraphReadability(EffectEventType type) {
		switch (type) {
		case EffectEventType::AttackSwing:
		case EffectEventType::HitImpact:
		case EffectEventType::HeavyHitImpact:
		case EffectEventType::AttackSlamFinisher:
		case EffectEventType::DeathBurst:
		case EffectEventType::BloodSpray:
		case EffectEventType::DodgeDust:
		case EffectEventType::HealBurst:
		case EffectEventType::HandFlameLightning:
		case EffectEventType::SlashPackFire:
		case EffectEventType::SlashPackElectric:
		case EffectEventType::SlashPackMystic:
		case EffectEventType::ArrowTrail:
		case EffectEventType::ArrowImpact:
		case EffectEventType::MagicProjectileTrail:
		case EffectEventType::MagicBoltImpact:
		case EffectEventType::MagicAreaImpact:
		case EffectEventType::EliteCleave:
		case EffectEventType::EliteLaunchImpact:
		case EffectEventType::EliteMeleeMobility:
		case EffectEventType::EliteMagicTrail:
		case EffectEventType::EliteMagicImpact:
		case EffectEventType::EliteMeteorTrail:
		case EffectEventType::EliteMeteorImpact:
		case EffectEventType::EliteArrowTrail:
		case EffectEventType::EliteArrowImpact:
		case EffectEventType::PlayerRiftstepSlash:
		case EffectEventType::PlayerKingsCleave:
		case EffectEventType::PlayerStarwheelCyclone:
		case EffectEventType::PlayerHeavenfallBreaker:
		case EffectEventType::PlayerAfterimageReversal:
		case EffectEventType::BattlefieldRally:
		case EffectEventType::BattlefieldHeal:
		case EffectEventType::BattlefieldHealTarget:
		case EffectEventType::BattlefieldReviveTarget:
		case EffectEventType::BattlefieldRevive:
			return true;
		default:
			return false;
		}
	}

	float GameplayCoverageSpatialScale(const EffectEvent& event) {
		if (!UsesGameplayCoverageScale(event.type) ||
			!std::isfinite(event.coverageRadius) || event.coverageRadius <= 0.01f) {
			return 1.0f;
		}
		// Authored battlefield graphs occupy roughly a two-metre footprint. Expand
		// emitter layout and ribbons to the gameplay radius while retaining a dense core.
		return (std::max)(1.0f, (std::min)(event.coverageRadius / 2.0f, 4.75f));
	}

	uint8_t ParticlePriorityForEvent(EffectEventType type) {
		switch (type) {
		case EffectEventType::HitImpact:
		case EffectEventType::HeavyHitImpact:
		case EffectEventType::AttackSlamFinisher:
		case EffectEventType::DeathBurst:
		case EffectEventType::BloodSpray:
		case EffectEventType::ArrowImpact:
		case EffectEventType::MagicBoltImpact:
		case EffectEventType::MagicAreaImpact:
		case EffectEventType::EliteCleave:
		case EffectEventType::EliteLaunchImpact:
		case EffectEventType::EliteMagicImpact:
		case EffectEventType::EliteMeteorImpact:
		case EffectEventType::EliteArrowImpact:
		case EffectEventType::PlayerRiftstepSlash:
		case EffectEventType::PlayerKingsCleave:
		case EffectEventType::PlayerStarwheelCyclone:
		case EffectEventType::PlayerHeavenfallBreaker:
		case EffectEventType::PlayerAfterimageReversal:
		case EffectEventType::BattlefieldRevive:
			return 2;
		case EffectEventType::AttackSwing:
		case EffectEventType::LockOnMarker:
		case EffectEventType::RouteGuidePulse:
		case EffectEventType::InteractHighlight:
		case EffectEventType::EnemyTelegraph:
		case EffectEventType::CheckpointFog:
		case EffectEventType::ArrowTrail:
		case EffectEventType::MagicProjectileTrail:
		case EffectEventType::EliteMeleeMobility:
		case EffectEventType::EliteMagicTrail:
		case EffectEventType::EliteMeteorTrail:
		case EffectEventType::EliteArrowTrail:
		case EffectEventType::DeathBloodPool:
			return 0;
		default:
			return 1;
		}
	}

	bool IsScalableBattlefieldParticleShape(VfxParticleShape shape) {
		return shape == VfxParticleShape::Spark ||
			shape == VfxParticleShape::Smoke ||
			shape == VfxParticleShape::TextureAtlas;
	}

	int DuplicateCountForShape(EffectParticleShape shape) {
		if (shape == EffectParticleShape::Ribbon ||
			shape == EffectParticleShape::Ring ||
			shape == EffectParticleShape::MeshProxy ||
			shape == EffectParticleShape::SoftDisc) {
			return 1;
		}
		const float scale = shape == EffectParticleShape::Smoke
			? (std::min)(EffectsCountScale(), 6.0f)
			: EffectsCountScale();
		return (std::max)(1, (std::min)(static_cast<int>(std::ceil(scale)), 12));
	}

	float DefaultPulseForShape(EffectParticleShape shape) {
		switch (shape) {
		case EffectParticleShape::Spark: return 0.55f;
		case EffectParticleShape::TextureAtlas: return 0.34f;
		case EffectParticleShape::Slash: return 0.26f;
		case EffectParticleShape::Smoke: return 0.16f;
		default: return 0.12f;
		}
	}

	float ConservativeParticleBoundsRadius(const EffectParticle& particle) {
		const float size = (std::max)(particle.startSize, (std::max)(particle.midSize, particle.endSize));
		const float aspect = (std::max)(1.0f, std::abs(particle.aspectRatio));
		const float meshScale = particle.shape == EffectParticleShape::MeshProxy ? (std::max)(1.0f, particle.meshScale) : 1.0f;
		return (std::max)(0.01f, size * 0.5f * aspect * meshScale + 0.025f);
	}

	bool ParseFloat(const std::string& text, float& outValue) {
		char* end = nullptr;
		const float value = std::strtof(text.c_str(), &end);
		if (end == text.c_str()) {
			return false;
		}
		outValue = value;
		return true;
	}

	bool ParseInt(const std::string& text, int& outValue) {
		char* end = nullptr;
		const long value = std::strtol(text.c_str(), &end, 10);
		if (end == text.c_str()) {
			return false;
		}
		outValue = static_cast<int>(value);
		return true;
	}

	bool ParseColor4(const std::string& text, XMFLOAT4& outColor) {
		std::istringstream stream(text);
		float r = 0.0f;
		float g = 0.0f;
		float b = 0.0f;
		float a = 1.0f;
		if (!(stream >> r >> g >> b)) {
			return false;
		}
		stream >> a;
		outColor = {
			ClampScale(r, outColor.x, 0.0f, 16.0f),
			ClampScale(g, outColor.y, 0.0f, 16.0f),
			ClampScale(b, outColor.z, 0.0f, 16.0f),
			ClampScale(a, outColor.w, 0.0f, 1.0f)
		};
		return true;
	}

	XMFLOAT4 ScaleAlpha(XMFLOAT4 color, float alphaScale) {
		color.w = (std::max)(0.0f, (std::min)(color.w * alphaScale, 1.0f));
		return color;
	}

	XMFLOAT4 Lerp4(const XMFLOAT4& a, const XMFLOAT4& b, float t) {
		const float u = (std::max)(0.0f, (std::min)(t, 1.0f));
		return {
			a.x + (b.x - a.x) * u,
			a.y + (b.y - a.y) * u,
			a.z + (b.z - a.z) * u,
			a.w + (b.w - a.w) * u
		};
	}

	float EvaluateThreePointFloat(float startValue, float midValue, float endValue, float midTime, float normalizedTime) {
		const float t = (std::max)(0.0f, (std::min)(normalizedTime, 1.0f));
		const float m = (std::max)(0.001f, (std::min)(midTime, 0.999f));
		if (t <= m) {
			return startValue + (midValue - startValue) * (t / m);
		}
		return midValue + (endValue - midValue) * ((t - m) / (1.0f - m));
	}

	XMFLOAT4 EvaluateThreePointColor(const EffectParticle& particle, float normalizedTime) {
		const float t = (std::max)(0.0f, (std::min)(normalizedTime, 1.0f));
		const float m = (std::max)(0.001f, (std::min)(particle.colorMidTime, 0.999f));
		if (t <= m) {
			return Lerp4(particle.colorStart, particle.colorMid, t / m);
		}
		return Lerp4(particle.colorMid, particle.colorEnd, (t - m) / (1.0f - m));
	}

	XMFLOAT2 EvaluateThreePointVector2(const XMFLOAT2& startValue, const XMFLOAT2& midValue, const XMFLOAT2& endValue, float midTime, float normalizedTime) {
		const float t = (std::max)(0.0f, (std::min)(normalizedTime, 1.0f));
		const float m = (std::max)(0.001f, (std::min)(midTime, 0.999f));
		const float u = t <= m ? (t / m) : ((t - m) / (1.0f - m));
		const XMFLOAT2& a = t <= m ? startValue : midValue;
		const XMFLOAT2& b = t <= m ? midValue : endValue;
		return {
			a.x + (b.x - a.x) * u,
			a.y + (b.y - a.y) * u
		};
	}

	void SetWorldPlane(EffectParticle& particle, const XMFLOAT3& axisRight, const XMFLOAT3& axisUp) {
		particle.facingMode = EffectParticleFacingMode::WorldPlane;
		particle.axisRight = Normalize3Or(axisRight, { 1.0f, 0.0f, 0.0f });
		particle.axisUp = Normalize3Or(axisUp, { 0.0f, 1.0f, 0.0f });
	}

	size_t EventPresetIndex(EffectEventType type) {
		const size_t index = static_cast<size_t>(type);
		return index < kEffectEventTypeCount ? index : 0;
	}

	const char* PresetPathFor(EffectEventType type) {
		switch (type) {
		case EffectEventType::AttackSwing: return "Res/Effects/attack_swing.dxeffect";
		case EffectEventType::HitImpact: return "Res/Effects/hit_impact.dxeffect";
		case EffectEventType::HeavyHitImpact: return "Res/Effects/heavy_hit_impact.dxeffect";
		case EffectEventType::AttackSlamFinisher: return "Res/Effects/attack_slam_finisher.dxeffect";
		case EffectEventType::DeathBurst: return "Res/Effects/death_burst.dxeffect";
		case EffectEventType::BloodSpray: return "Res/Effects/blood_spray.dxeffect";
		case EffectEventType::DodgeDust: return "Res/Effects/dodge_dust.dxeffect";
		case EffectEventType::LockOnMarker: return "Res/Effects/lock_on_marker.dxeffect";
		case EffectEventType::RouteGuidePulse: return "Res/Effects/route_guide_pulse.dxeffect";
		case EffectEventType::InteractHighlight: return "Res/Effects/interact_highlight.dxeffect";
		case EffectEventType::EnemyTelegraph: return "Res/Effects/enemy_telegraph.dxeffect";
		case EffectEventType::EncounterPulse: return "Res/Effects/encounter_pulse.dxeffect";
		case EffectEventType::HealBurst: return "Res/Effects/heal_burst.dxeffect";
		case EffectEventType::CheckpointFog: return "Res/Effects/checkpoint_fog.dxeffect";
		case EffectEventType::HandFlameLightning: return "Res/Effects/hand_flame_lightning.dxeffect";
		case EffectEventType::SlashPackFire: return "Res/Effects/slash_pack_fire.dxeffect";
		case EffectEventType::SlashPackElectric: return "Res/Effects/slash_pack_electric.dxeffect";
		case EffectEventType::SlashPackMystic: return "Res/Effects/slash_pack_mystic.dxeffect";
		case EffectEventType::ArrowTrail: return "Res/Effects/arrow_trail.dxeffect";
		case EffectEventType::ArrowImpact: return "Res/Effects/arrow_impact.dxeffect";
		default: return "";
		}
	}

	const char* GraphPathFor(EffectEventType type) {
		switch (type) {
		case EffectEventType::AttackSwing: return "Res/Effects/attack_swing.dxvfx";
		case EffectEventType::HitImpact: return "Res/Effects/hit_impact.dxvfx";
		case EffectEventType::HeavyHitImpact: return "Res/Effects/heavy_hit_impact.dxvfx";
		case EffectEventType::AttackSlamFinisher: return "Res/Effects/attack_slam_finisher.dxvfx";
		case EffectEventType::DeathBurst: return "Res/Effects/death_burst.dxvfx";
		case EffectEventType::BloodSpray: return "Res/Effects/blood_spray.dxvfx";
		case EffectEventType::DodgeDust: return "Res/Effects/dodge_dust.dxvfx";
		case EffectEventType::LockOnMarker: return "Res/Effects/lock_on_marker.dxvfx";
		case EffectEventType::RouteGuidePulse: return "Res/Effects/route_guide_pulse.dxvfx";
		case EffectEventType::InteractHighlight: return "Res/Effects/interact_highlight.dxvfx";
		case EffectEventType::EnemyTelegraph: return "Res/Effects/enemy_telegraph.dxvfx";
		case EffectEventType::EncounterPulse: return "Res/Effects/encounter_pulse.dxvfx";
		case EffectEventType::HealBurst: return "Res/Effects/heal_burst.dxvfx";
		case EffectEventType::CheckpointFog: return "Res/Effects/checkpoint_fog.dxvfx";
		case EffectEventType::HandFlameLightning: return "Res/Effects/hand_flame_lightning.dxvfx";
		case EffectEventType::SlashPackFire: return "Res/Effects/slash_pack_fire.dxvfx";
		case EffectEventType::SlashPackElectric: return "Res/Effects/slash_pack_electric.dxvfx";
		case EffectEventType::SlashPackMystic: return "Res/Effects/slash_pack_mystic.dxvfx";
		case EffectEventType::ArrowTrail: return "Res/Effects/arrow_trail.dxvfx";
		case EffectEventType::ArrowImpact: return "Res/Effects/arrow_impact.dxvfx";
		case EffectEventType::MagicProjectileTrail: return "Res/Effects/magic_projectile_trail.dxvfx";
		case EffectEventType::MagicBoltImpact: return "Res/Effects/magic_bolt_impact.dxvfx";
		case EffectEventType::MagicAreaImpact: return "Res/Effects/magic_area_impact.dxvfx";
		case EffectEventType::EliteCleave: return "Res/Effects/elite_cleave.dxvfx";
		case EffectEventType::EliteLaunchImpact: return "Res/Effects/elite_launch_impact.dxvfx";
		case EffectEventType::EliteMeleeMobility: return "Res/Effects/elite_melee_mobility.dxvfx";
		case EffectEventType::EliteMagicTrail: return "Res/Effects/elite_magic_trail.dxvfx";
		case EffectEventType::EliteMagicImpact: return "Res/Effects/elite_magic_impact.dxvfx";
		case EffectEventType::EliteMeteorTrail: return "Res/Effects/elite_meteor_trail.dxvfx";
		case EffectEventType::EliteMeteorImpact: return "Res/Effects/elite_meteor_impact.dxvfx";
		case EffectEventType::EliteArrowTrail: return "Res/Effects/elite_arrow_trail.dxvfx";
		case EffectEventType::EliteArrowImpact: return "Res/Effects/elite_arrow_impact.dxvfx";
		case EffectEventType::PlayerRiftstepSlash: return "Res/Effects/player_riftstep_slash.dxvfx";
		case EffectEventType::PlayerKingsCleave: return "Res/Effects/player_kings_cleave.dxvfx";
		case EffectEventType::PlayerStarwheelCyclone: return "Res/Effects/player_starwheel_cyclone.dxvfx";
		case EffectEventType::PlayerHeavenfallBreaker: return "Res/Effects/player_heavenfall_breaker.dxvfx";
		case EffectEventType::PlayerAfterimageReversal: return "Res/Effects/player_afterimage_reversal.dxvfx";
		case EffectEventType::BattlefieldRally: return "Res/Effects/battlefield_rally.dxvfx";
		case EffectEventType::BattlefieldHeal: return "Res/Effects/battlefield_heal.dxvfx";
		case EffectEventType::BattlefieldHealTarget: return "Res/Effects/battlefield_heal_target.dxvfx";
		case EffectEventType::BattlefieldReviveTarget: return "Res/Effects/battlefield_revive_target.dxvfx";
		case EffectEventType::BattlefieldRevive: return "Res/Effects/battlefield_revive.dxvfx";
		default: return "";
		}
	}

	std::string NormalizeProjectSlashPath(std::string path) {
		for (char& c : path) {
			if (c == '\\') {
				c = '/';
			}
		}
		return path;
	}

	std::string WidePathToSafeAscii(const std::wstring& value) {
		std::string result;
		result.reserve(value.size());
		for (wchar_t c : value) {
			if (c <= 0 || c > 0x7f) {
				return {};
			}
			result.push_back(static_cast<char>(c));
		}
		return result;
	}

	bool EndsWithNoCaseAscii(const std::string& value, const char* suffix) {
		const size_t suffixLength = std::strlen(suffix);
		if (value.size() < suffixLength) {
			return false;
		}
		const size_t start = value.size() - suffixLength;
		for (size_t i = 0; i < suffixLength; ++i) {
			const char a = static_cast<char>(std::tolower(static_cast<unsigned char>(value[start + i])));
			const char b = static_cast<char>(std::tolower(static_cast<unsigned char>(suffix[i])));
			if (a != b) {
				return false;
			}
		}
		return true;
	}

	bool IsSafeHitImpactDraftVfxPath(const std::string& path) {
		const std::string normalized = NormalizeProjectSlashPath(path);
		const char* prefix = "Res/Effects/_Drafts/";
		if (normalized.empty() ||
			normalized.size() > 260 ||
			normalized.find(':') != std::string::npos ||
			normalized.find("..") != std::string::npos ||
			normalized.find("//") != std::string::npos ||
			normalized.rfind(prefix, 0) != 0) {
			return false;
		}
		return EndsWithNoCaseAscii(normalized, ".draft.dxvfx");
	}

	std::string GraphPathForRuntime(EffectEventType type) {
		const char* fallback = GraphPathFor(type);
		if (type != EffectEventType::HitImpact) {
			return fallback;
		}
		const std::wstring rawOverride = GetEnvironmentPath(L"DX12_EFFECTS_HIT_IMPACT_DRAFT_VFX");
		if (rawOverride.empty()) {
			return fallback;
		}
		const std::string overridePath = NormalizeProjectSlashPath(WidePathToSafeAscii(rawOverride));
		if (!IsSafeHitImpactDraftVfxPath(overridePath)) {
			printf("[Effects] Rejected unsafe hit impact draft VFX override: %ls\n", rawOverride.c_str());
			return fallback;
		}
		printf("[Effects] Using hit impact draft VFX override: %s\n", overridePath.c_str());
		return overridePath;
	}

	uint32_t TextureSlotForVfxTexturePath(const std::string& path) {
		if (path.empty()) {
			return 0;
		}
		std::string lowerPath = Lower(path);
		std::replace(lowerPath.begin(), lowerPath.end(), '\\', '/');
		// Exact authored textures outrank legacy UE object-name aliases below.
		// For example, T_Rock2x2 is a sheet, not M_Rock2x2's material thumbnail.
		static const struct TextureBinding { uint32_t slot; std::string path; } bindings[] = {
#define ISEKAI_EFFECT_TEXTURE(id, name, file) { id, Lower(file) },
#include "Res/effects_texture_catalog.inc"
#undef ISEKAI_EFFECT_TEXTURE
		};
		for (size_t i = sizeof(bindings) / sizeof(bindings[0]); i > 0; --i) {
			if (lowerPath == bindings[i - 1].path) return bindings[i - 1].slot;
		}
		if (lowerPath.find("fractalnoise_02_512pix") != std::string::npos) {
			return 49;
		}
		if (lowerPath.find("fractalnoise_m_05") != std::string::npos) {
			return 50;
		}
		if (lowerPath.find("noise_fractal_04") != std::string::npos) {
			return 51;
		}
		if (lowerPath.find("micronoisetiled_06") != std::string::npos) {
			return 52;
		}
		if (lowerPath.find("ice_01_nrm") != std::string::npos) {
			return 53;
		}
		if (lowerPath.find("t_ice_4") != std::string::npos || lowerPath.find("ice_4") != std::string::npos) {
			return 54;
		}
		if (lowerPath.find("raindrop_splash_nrm") != std::string::npos) {
			return 12;
		}
		if (lowerPath.find("raindrop_splash") != std::string::npos) {
			return 55;
		}
		if (lowerPath.find("blured_noise_00") != std::string::npos || lowerPath.find("blurred_noise_00") != std::string::npos) {
			return 56;
		}
		if (lowerPath.find("sw_google_3_rect") != std::string::npos || lowerPath.find("sw_rect_512") != std::string::npos) {
			return 57;
		}
		if (lowerPath.find("voronoi_blur_00") != std::string::npos) {
			return 58;
		}
		if (lowerPath.find("sand_m_00") != std::string::npos) {
			return 59;
		}
		if (lowerPath.find("noise_03") != std::string::npos) {
			return 60;
		}
		if (lowerPath.find("react") != std::string::npos || lowerPath.find("flow") != std::string::npos || lowerPath.find("raindrop_normal") != std::string::npos || lowerPath.find("splash_nrm") != std::string::npos) {
			return 12;
		}
		if (lowerPath.find("mi_slashtrail_inst") != std::string::npos) {
			return 33;
		}
		if (lowerPath.find("mi_slashtrail_mystic") != std::string::npos) {
			return 34;
		}
		if (lowerPath.find("mi_slashtrail_rock") != std::string::npos) {
			return 35;
		}
		if (lowerPath.find("mi_slashtrail_wind") != std::string::npos) {
			return 36;
		}
		if (lowerPath.find("m_slashtrail_mystic") != std::string::npos) {
			return 25;
		}
		if (lowerPath.find("m_slashtrail_rock") != std::string::npos) {
			return 26;
		}
		if (lowerPath.find("m_slashtrail_distort_wind") != std::string::npos) {
			return 29;
		}
		if (lowerPath.find("m_slashtrail_distort_2") != std::string::npos) {
			return 28;
		}
		if (lowerPath.find("m_slashtrail_distort") != std::string::npos) {
			return 27;
		}
		if (lowerPath.find("m_helix_slash") != std::string::npos) {
			return 30;
		}
		if (lowerPath.find("m_sw_mesh_ccurve") != std::string::npos) {
			return 31;
		}
		if (lowerPath.find("mi_sw_mesh_2") != std::string::npos) {
			return 32;
		}
		if (lowerPath.find("mi_elecorb_01") != std::string::npos || lowerPath.find("m_elecorb") != std::string::npos) {
			return 37;
		}
		if (lowerPath.find("m_weapon_fire") != std::string::npos || lowerPath.find("mi_weapon_fire") != std::string::npos) {
			return 38;
		}
		if (lowerPath.find("m_weapon_electric") != std::string::npos || lowerPath.find("mi_weapon_electric") != std::string::npos) {
			return 39;
		}
		if (lowerPath.find("m_weapon_ice") != std::string::npos || lowerPath.find("mi_weapon_ice") != std::string::npos) {
			return 40;
		}
		if (lowerPath.find("m_weapon_dark") != std::string::npos || lowerPath.find("mi_weapon_dark") != std::string::npos) {
			return 41;
		}
		if (lowerPath.find("m_weapon_cosmo") != std::string::npos || lowerPath.find("mi_weapon_cosmo") != std::string::npos) {
			return 42;
		}
		if (lowerPath.find("mi_weapon_rocksand") != std::string::npos) {
			return 43;
		}
		if (lowerPath.find("mi_weapon_water") != std::string::npos) {
			return 44;
		}
		if (lowerPath.find("mi_weapon_wind") != std::string::npos) {
			return 45;
		}
		if (lowerPath.find("mi_smoke_01") != std::string::npos) {
			return 47;
		}
		if (lowerPath.find("m_smoke_01") != std::string::npos) {
			return 46;
		}
		if (lowerPath.find("water_grondattack") != std::string::npos || lowerPath.find("water_groundattack") != std::string::npos) {
			return 48;
		}
		if (lowerPath.find("m_slashtrail_fire") != std::string::npos || lowerPath.find("mi_slashtrail_fire") != std::string::npos) {
			return 14;
		}
		if (lowerPath.find("m_slashtrail_dark") != std::string::npos || lowerPath.find("mi_slashtrail_dark") != std::string::npos) {
			return 15;
		}
		if (lowerPath.find("m_slashtrail_ice") != std::string::npos || lowerPath.find("mi_slashtrail_ice") != std::string::npos || lowerPath.find("slashtrail_ice") != std::string::npos) {
			return 16;
		}
		if (lowerPath.find("m_slashtrail_wind") != std::string::npos || lowerPath.find("mi_slashtrail_wind") != std::string::npos) {
			return 17;
		}
		if (lowerPath.find("sw_aura") != std::string::npos) {
			return 18;
		}
		if (lowerPath.find("m_spark") != std::string::npos || lowerPath.find("mi_spark") != std::string::npos) {
			return 19;
		}
		if (lowerPath.find("m_electric") != std::string::npos || lowerPath.find("mi_electric") != std::string::npos || lowerPath.find("elecorb") != std::string::npos) {
			return 20;
		}
		if (lowerPath.find("glow_dark") != std::string::npos) {
			return 21;
		}
		if (lowerPath.find("m_water") != std::string::npos || lowerPath.find("mi_water") != std::string::npos || lowerPath.find("weapon_water") != std::string::npos) {
			return 22;
		}
		if (lowerPath.find("rock2x2") != std::string::npos || lowerPath.find("weapon_rocksand") != std::string::npos) {
			return 23;
		}
		if (lowerPath.find("oilfire_8x8") != std::string::npos || lowerPath.find("oilfire") != std::string::npos) {
			return 24;
		}
		if (lowerPath.find("m_slashtrail") != std::string::npos || lowerPath.find("mi_slashtrail") != std::string::npos) {
			return 13;
		}
		if (lowerPath.find("_nrm") != std::string::npos || lowerPath.find("normal") != std::string::npos) {
			return 11;
		}
		if (lowerPath.find("t_slash_ribbon") != std::string::npos) {
			return 1;
		}
		if (lowerPath.find("t_spark") != std::string::npos) {
			return 2;
		}
		if (lowerPath.find("electric") != std::string::npos) {
			return 3;
		}
		if (lowerPath.find("fire") != std::string::npos || lowerPath.find("oilfire") != std::string::npos) {
			return 4;
		}
		if (lowerPath.find("cloud") != std::string::npos || lowerPath.find("smoke") != std::string::npos) {
			return 5;
		}
		if (lowerPath.find("galaxy") != std::string::npos || lowerPath.find("voronoi") != std::string::npos || lowerPath.find("mystic") != std::string::npos) {
			return 6;
		}
		if (lowerPath.find("ice") != std::string::npos) {
			return 7;
		}
		if (lowerPath.find("water") != std::string::npos || lowerPath.find("raindrop") != std::string::npos) {
			return 8;
		}
		if (lowerPath.find("rock") != std::string::npos || lowerPath.find("sand") != std::string::npos) {
			return 9;
		}
		if (lowerPath.find("noise") != std::string::npos || lowerPath.find("fn_") != std::string::npos || lowerPath.find("rect") != std::string::npos) {
			return 10;
		}
		return 0;
	}

	uint32_t ResolveAuxTextureSlot(const std::string& path, uint32_t fallback) {
		const uint32_t slot = TextureSlotForVfxTexturePath(path);
		return slot != 0 ? slot : fallback;
	}

	EffectParticleShape ToEffectShape(VfxParticleShape shape) {
		switch (shape) {
		case VfxParticleShape::Spark: return EffectParticleShape::Spark;
		case VfxParticleShape::Smoke: return EffectParticleShape::Smoke;
		case VfxParticleShape::Ring: return EffectParticleShape::Ring;
		case VfxParticleShape::Slash: return EffectParticleShape::Slash;
		case VfxParticleShape::TextureAtlas: return EffectParticleShape::TextureAtlas;
		case VfxParticleShape::Ribbon: return EffectParticleShape::Ribbon;
		case VfxParticleShape::MeshProxy: return EffectParticleShape::MeshProxy;
		case VfxParticleShape::SoftDisc:
		default: return EffectParticleShape::SoftDisc;
		}
	}

	EffectParticleBlendMode ToEffectBlend(VfxBlendMode mode) {
		return mode == VfxBlendMode::Alpha ? EffectParticleBlendMode::Alpha : EffectParticleBlendMode::Additive;
	}

	float RandomRange(uint32_t& seed, float minValue, float maxValue) {
		return minValue + (maxValue - minValue) * Hash01(seed);
	}

	void ApplyPresetKeyValue(EffectPreset& preset, const std::string& key, const std::string& value) {
		const std::string lowerKey = Lower(Trim(key));
		const std::string trimmedValue = Trim(value);
		float f = 0.0f;
		int i = 0;
		if (lowerKey == "count" && ParseInt(trimmedValue, i)) {
			preset.count = (std::max)(-1, (std::min)(i, 512));
		}
		else if (lowerKey == "colorprimary" || lowerKey == "primarycolor") {
			ParseColor4(trimmedValue, preset.colorPrimary);
		}
		else if (lowerKey == "colorsecondary" || lowerKey == "secondarycolor") {
			ParseColor4(trimmedValue, preset.colorSecondary);
		}
		else if (lowerKey == "colorring" || lowerKey == "ringcolor") {
			ParseColor4(trimmedValue, preset.colorRing);
		}
		else if (lowerKey == "lifetimescale" && ParseFloat(trimmedValue, f)) {
			preset.lifetimeScale = ClampScale(f, 1.0f, 0.01f, 16.0f);
		}
		else if (lowerKey == "sizescale" && ParseFloat(trimmedValue, f)) {
			preset.sizeScale = ClampScale(f, 1.0f, 0.01f, 32.0f);
		}
		else if (lowerKey == "velocityscale" && ParseFloat(trimmedValue, f)) {
			preset.velocityScale = ClampScale(f, 1.0f, 0.0f, 32.0f);
		}
		else if (lowerKey == "gravityscale" && ParseFloat(trimmedValue, f)) {
			preset.gravityScale = ClampScale(f, 1.0f, -16.0f, 16.0f);
		}
		else if (lowerKey == "dampingscale" && ParseFloat(trimmedValue, f)) {
			preset.dampingScale = ClampScale(f, 1.0f, 0.0f, 16.0f);
		}
		else if (lowerKey == "bloomscale" && ParseFloat(trimmedValue, f)) {
			preset.bloomScale = ClampScale(f, 1.0f, 0.0f, 16.0f);
		}
		else if (lowerKey == "alphascale" && ParseFloat(trimmedValue, f)) {
			preset.alphaScale = ClampScale(f, 1.0f, 0.0f, 4.0f);
		}
		else if (lowerKey == "ringscale" && ParseFloat(trimmedValue, f)) {
			preset.ringScale = ClampScale(f, 1.0f, 0.01f, 32.0f);
		}
		else if (lowerKey == "aspectscale" && ParseFloat(trimmedValue, f)) {
			preset.aspectScale = ClampScale(f, 1.0f, 0.05f, 32.0f);
		}
		else if (lowerKey == "softness" && ParseFloat(trimmedValue, f)) {
			preset.softness = ClampScale(f, 1.0f, 0.05f, 8.0f);
		}
	}

	bool LoadPresetFile(const char* path, EffectPreset& outPreset) {
		if (!path || !path[0]) {
			return false;
		}
		std::ifstream file(path);
		if (!file.is_open()) {
			return false;
		}
		std::string line;
		while (std::getline(file, line)) {
			const size_t comment = line.find('#');
			if (comment != std::string::npos) {
				line = line.substr(0, comment);
			}
			const size_t equals = line.find('=');
			if (equals == std::string::npos) {
				continue;
			}
			ApplyPresetKeyValue(outPreset, line.substr(0, equals), line.substr(equals + 1));
		}
		outPreset.loaded = true;
		return true;
	}
}

void EffectsSystem::BeginFrame(float deltaTime, bool enabled, size_t maxParticles) {
	LoadPresetAssetsIfNeeded();
	mSourceSurfaces.erase(std::remove_if(mSourceSurfaces.begin(), mSourceSurfaces.end(),
		[](const EffectSourceSurface& surface) { return surface.gameplayVeil; }), mSourceSurfaces.end());
	const bool wasEnabled = mEnabled;
	mEnabled = enabled;
	mFrameDeltaTime = std::isfinite(deltaTime) ? (std::max)(0.0f, (std::min)(deltaTime, 0.10f)) : 0.0f;
	mMaxParticles = (std::max)(static_cast<size_t>(128), maxParticles);
	if (mEvents.capacity() < kEffectEventQueueCapacity) {
		mEvents.reserve(kEffectEventQueueCapacity);
	}
	if (mGraphInstances.capacity() < kEffectGraphInstanceCapacity) {
		mGraphInstances.reserve(kEffectGraphInstanceCapacity);
	}
	// Allocate the normal battlefield working set before the first explosion.
	// The old path grew this vector while processing the burst and copied every
	// live EffectParticle on the impact frame.
	const size_t warmParticleCapacity = (std::min)(mMaxParticles, kEffectParticleWarmCapacity);
	if (mParticles.capacity() < warmParticleCapacity) {
		mParticles.reserve(warmParticleCapacity);
	}
	if (mDeferredParticles.capacity() < kEffectDeferredParticleCapacity) {
		mDeferredParticles.reserve(kEffectDeferredParticleCapacity);
	}
	if (mGpuSpawnBatches.capacity() < kEffectSpawnBatchWarmCapacity) {
		mGpuSpawnBatches.reserve(kEffectSpawnBatchWarmCapacity);
	}
	if (mDeferredSpawnBatches.capacity() < kEffectDeferredSpawnBatchCapacity) {
		mDeferredSpawnBatches.reserve(kEffectDeferredSpawnBatchCapacity);
	}
	if (mLiveBoundsSnapshot.emitters.capacity() < 32u) {
		mLiveBoundsSnapshot.emitters.reserve(32u);
	}
	mEvents.clear();
	// The CPU vector is now a one-frame GPU spawn stream. Persistent particle
	// state lives in the renderer's fixed GPU pool and is never rebuilt/uploaded
	// from the CPU after the spawn frame.
	mParticles.clear();
	mGpuSpawnBatches.clear();
	mFrameSubmittedParticleCount = 0u;
	mStats.enabled = enabled;
	mStats.queuedEvents = 0;
	mStats.spawnedParticles = 0;
	mStats.culledParticles = 0;
	mStats.deferredParticles = mDeferredParticles.size();
	mStats.deferredParticles += mDeferredSpawnBatches.size();
	mStats.spawnBudgetDeferrals = 0;
	mStats.offscreenEventSkips = 0;
	mStats.offscreenGraphEmitterSkips = 0;
	mStats.offscreenModuleSkips = 0;
	mStats.hitSparks = 0;
	mStats.dodgeDust = 0;
	mStats.routeGuidePulses = 0;
	mStats.attackTrails = 0;
	mStats.lockOnMarkers = 0;
	mStats.enemyTelegraphs = 0;
	mStats.encounterPulses = 0;
	mStats.healBursts = 0;
	mStats.checkpointFogs = 0;
	mStats.shockwaves = 0;
	mStats.smokePuffs = 0;
	mStats.slashBursts = 0;
	mStats.bloodSprays = 0;
	mStats.alphaParticles = 0;
	mStats.additiveParticles = 0;
	mStats.presetFilesLoaded = mPresetFilesLoaded;
	mStats.presetFilesMissing = mPresetFilesMissing;
	mStats.graphFilesLoaded = mGraphFilesLoaded;
	mStats.graphFilesMissing = mGraphFilesMissing;
	mStats.graphEmitterSpawns = 0;
	mStats.activeGraphInstances = mGraphInstances.size();
	mStats.graphContinuousSpawns = 0;
	mStats.ribbonStripSegments = 0;
	mStats.activeLights = mLights.size();
	mStats.spawnedLights = 0;
	mStats.bufferGrew = false;
	if (!mEnabled) {
		if (wasEnabled) {
			++mGpuResetSerial;
		}
		mParticles.clear();
		mSourceSurfaces.clear();
		mDeferredParticles.clear();
		mGpuSpawnBatches.clear();
		mDeferredSpawnBatches.clear();
		mLights.clear();
		mGraphInstances.clear();
		mGpuActivityRemaining = 0.0f;
		mStats.activeLights = 0;
	}
}

void EffectsSystem::Emit(const EffectEvent& event) {
	if (!mEnabled) {
		return;
	}
	if (mEvents.size() >= kEffectEventQueueCapacity) {
		++mStats.culledParticles;
		return;
	}
	mEvents.push_back(event);
	mStats.queuedEvents = mEvents.size();
}

void EffectsSystem::SubmitGameplayVeil(const XMFLOAT3& center, const XMFLOAT3& normal,
	float width, float height, const XMFLOAT4& tint) {
	if (!mEnabled || mSourceSurfaces.size() >= EffectSourceSurface::Capacity || !(width > 0.f && height > 0.f)) return;
	EffectSourceSurface surface{};
	surface.position = center;
	surface.right = {normal.z, 0.f, -normal.x};
	surface.up = {0.f, 1.f, 0.f};
	surface.forward = normal;
	surface.worldPlane = surface.nativeDimensions = surface.gameplayVeil = true;
	surface.sourceBirth = {width, height, 1.f};
	surface.factor = tint;
	mSourceSurfaces.push_back(std::move(surface));
}

bool EffectsSystem::EmitWeaponTrailSegment(
	const XMFLOAT3& previousTip, const XMFLOAT3& tip, const XMFLOAT3& bladeAxis,
	const XMFLOAT4& color, float width, float lifetime) {
	const XMFLOAT3 delta = Sub3(tip, previousTip);
	const float lengthSquared = delta.x * delta.x + delta.y * delta.y + delta.z * delta.z;
	if (!mEnabled || !std::isfinite(lengthSquared) || lengthSquared < 0.000001f ||
		!std::isfinite(width) || !std::isfinite(lifetime)) return false;
	// Reserve both ends together for the CPU diagnostic path. The GPU consumes
	// the first endpoint and its explicit next position as one persistent strip.
	constexpr uint8_t priority = 2u;
	if (mFrameSubmittedParticleCount + 2u > ResolveEffectFrameSpawnBudget(mMaxParticles, priority)) {
		mStats.culledParticles += 2u;
		return false;
	}
	EffectParticle particle = {};
	particle.position = previousTip;
	particle.ribbonNextPosition = tip;
	particle.color = color;
	particle.lifetime = (std::max)(0.02f, lifetime);
	particle.startSize = (std::max)(0.005f, width);
	particle.endSize = 0.0f;
	particle.bloomBoost = 1.5f;
	particle.softness = 0.82f;
	particle.damping = 0.0f;
	particle.shape = EffectParticleShape::Ribbon;
	particle.blendMode = EffectParticleBlendMode::Additive;
	particle.facingMode = EffectParticleFacingMode::WorldPlane;
	particle.axisRight = Normalize3Or(delta, { 1.0f, 0.0f, 0.0f });
	particle.axisUp = Normalize3Or(bladeAxis, { 0.0f, 1.0f, 0.0f });
	particle.ribbonId = mNextRibbonId++;
	if (mNextRibbonId == 0u) mNextRibbonId = 1u;
	particle.ribbonSegmentCount = 2u;
	particle.densityCopies = 1u;
	particle.priority = priority;
	particle.sourceEmitterNameHash = 0x626c6164u; // blade
	SubmitParticleForGpu(particle);
	particle.position = tip;
	particle.ribbonSegmentIndex = 1u;
	SubmitParticleForGpu(particle);
	++mStats.attackTrails;
	++mStats.ribbonStripSegments;
	return true;
}

void EffectsSystem::Update(float deltaTime) {
	if (!mEnabled) {
		mStats.activeParticles = 0;
		mStats.activeLights = 0;
		mLiveBoundsSnapshot.available = false;
		mLiveBoundsSnapshot.activeParticles = 0;
		mLiveBoundsSnapshot.emitterCount = 0;
		mLiveBoundsSnapshot.emitters.clear();
		mLiveBoundsRefreshAccumulator = kEffectLiveBoundsRefreshInterval;
		return;
	}
	const float dt = std::isfinite(deltaTime) ? (std::max)(0.0f, (std::min)(deltaTime, 0.10f)) : 0.0f;
	mFrameDeltaTime = dt;
	for (auto& p : mSourceSurfaces) {
		p.age += dt;
		p.velocity = Scale3(p.velocity, std::exp(-p.drag * dt));
		p.velocity.y += p.gravity * dt;
		p.position = Add3(p.position, Scale3(p.velocity, dt));
		p.angle += p.spin * dt;
	}
	mSourceSurfaces.erase(std::remove_if(mSourceSurfaces.begin(), mSourceSurfaces.end(),
		[](const auto& p) { return p.age >= p.lifetime; }), mSourceSurfaces.end());
	mGpuActivityRemaining = (std::max)(0.0f, mGpuActivityRemaining - dt);
	++mUpdateSerial;
	DrainDeferredSpawnBatches();
	DrainDeferredParticles();
	ConsumeEvents();
	UpdateGraphInstances(dt);
	for (EffectLight& light : mLights) {
		light.age += dt;
	}
	mLights.erase(
		std::remove_if(mLights.begin(), mLights.end(), [](const EffectLight& light) {
			return light.age >= light.lifetime;
		}),
		mLights.end());
	// Persistent simulation, curve evaluation, lifecycle compaction and slot
	// recycling now run on the GPU. The CPU only snapshots this frame's spawn
	// stream for tooling; it no longer walks every living particle.
	mLiveBoundsRefreshAccumulator += dt;
	if (mParticles.empty() && mGpuSpawnBatches.empty() && mSourceSurfaces.empty()) {
		mLiveBoundsSnapshot.available = false;
		mLiveBoundsSnapshot.activeParticles = 0;
		mLiveBoundsSnapshot.emitterCount = 0;
		mLiveBoundsSnapshot.emitters.clear();
		mLiveBoundsRefreshAccumulator = kEffectLiveBoundsRefreshInterval;
	}
	else if (mLiveBoundsSnapshot.sequence == 0 ||
		mLiveBoundsRefreshAccumulator >= kEffectLiveBoundsRefreshInterval) {
		RebuildLiveBoundsSnapshot();
		mLiveBoundsRefreshAccumulator = 0.0f;
	}
	mStats.activeParticles = mFrameSubmittedParticleCount + mSourceSurfaces.size();
	mStats.deferredParticles = mDeferredParticles.size() + mDeferredSpawnBatches.size();
	mStats.activeLights = mLights.size();
	mStats.activeGraphInstances = mGraphInstances.size();
	mStats.queuedEvents = 0;
}

void EffectsSystem::Clear() {
	mEvents.clear();
	mParticles.clear();
	mSourceSurfaces.clear();
	mSourceSpritePrograms.clear();
	mSourceProgramStarts.clear();
	mDeferredParticles.clear();
	mGpuSpawnBatches.clear();
	mDeferredSpawnBatches.clear();
	mLights.clear();
	mGraphInstances.clear();
	mLiveBoundsSnapshot = {};
	mUpdateSerial = 0;
	mFrameDeltaTime = 0.0f;
	mGpuActivityRemaining = 0.0f;
	mFrameSubmittedParticleCount = 0u;
	++mGpuResetSerial;
	mLiveBoundsRefreshAccumulator = kEffectLiveBoundsRefreshInterval;
	mStats = {};
}

void EffectsSystem::ConsumeEvents() {
	for (const EffectEvent& event : mEvents) {
		// These events are visual-only and short lived. Cull before graph/light/
		// particle expansion so offscreen battlefield impacts do not consume the
		// global particle pool or CPU spawn budget. Coverage keeps large AOE and
		// meteor effects alive before their center reaches the viewport edge.
		const float eventBoundsRadius = (std::max)(
			6.0f * (std::max)(0.25f, event.scale),
			1.35f * (std::max)(0.0f, event.coverageRadius));
		if (!ViewFrustumIntersectsSphere(mViewFrustum, event.position, eventBoundsRadius)) {
			++mStats.offscreenEventSkips;
			continue;
		}
		if (event.transientPointLight) SpawnLightForEvent(event);
		const size_t graphIndex = EventPresetIndex(event.type);
		if (graphIndex < mGraphLoaded.size() && mGraphLoaded[graphIndex] && StartGraphEvent(event, mGraphs[graphIndex])) {
			continue;
		}
		switch (event.type) {
		case EffectEventType::HitImpact:
			SpawnHitImpact(event, false, false);
			break;
		case EffectEventType::HeavyHitImpact:
		case EffectEventType::AttackSlamFinisher:
			SpawnHitImpact(event, true, false);
			break;
		case EffectEventType::DeathBurst:
			SpawnHitImpact(event, true, true);
			break;
		case EffectEventType::BloodSpray:
			SpawnBloodSpray(event);
			break;
		case EffectEventType::DeathBloodPool:
			SpawnDeathBloodPool(event);
			break;
		case EffectEventType::DodgeDust:
			SpawnDodgeDust(event);
			break;
		case EffectEventType::RouteGuidePulse:
			SpawnRouteGuidePulse(event);
			break;
		case EffectEventType::AttackSwing:
		case EffectEventType::SlashPackFire:
		case EffectEventType::SlashPackElectric:
		case EffectEventType::SlashPackMystic:
			SpawnAttackTrail(event);
			break;
		case EffectEventType::ArrowTrail:
		case EffectEventType::MagicProjectileTrail:
		case EffectEventType::EliteMagicTrail:
		case EffectEventType::EliteMeteorTrail:
		case EffectEventType::EliteArrowTrail:
			SpawnArrowTrail(event);
			break;
		case EffectEventType::ArrowImpact:
		case EffectEventType::MagicBoltImpact:
		case EffectEventType::MagicAreaImpact:
		case EffectEventType::EliteMagicImpact:
		case EffectEventType::EliteMeteorImpact:
		case EffectEventType::EliteArrowImpact:
		case EffectEventType::EliteLaunchImpact:
			SpawnArrowImpact(event);
			break;
		case EffectEventType::LockOnMarker:
		case EffectEventType::InteractHighlight:
		case EffectEventType::EnemyTelegraph:
		case EffectEventType::EncounterPulse:
		case EffectEventType::BattlefieldRally:
		case EffectEventType::HandFlameLightning:
		case EffectEventType::EliteCleave:
		case EffectEventType::EliteMeleeMobility:
		case EffectEventType::PlayerRiftstepSlash:
		case EffectEventType::PlayerKingsCleave:
		case EffectEventType::PlayerStarwheelCyclone:
		case EffectEventType::PlayerHeavenfallBreaker:
		case EffectEventType::PlayerAfterimageReversal:
			SpawnSimpleMarker(event);
			break;
		case EffectEventType::HealBurst:
			SpawnHealBurst(event);
			break;
		case EffectEventType::BattlefieldHeal:
		case EffectEventType::BattlefieldHealTarget:
		case EffectEventType::BattlefieldReviveTarget:
			SpawnBattlefieldMedicalBurst(event, false);
			break;
		case EffectEventType::BattlefieldRevive:
			SpawnBattlefieldMedicalBurst(event, true);
			break;
		case EffectEventType::CheckpointFog:
			SpawnCheckpointFog(event);
			break;
		default:
			break;
		}
	}
	mEvents.clear();
}

void EffectsSystem::SpawnLightForEvent(const EffectEvent& event) {
	EffectLight light = {};
	light.position = event.position;
	light.color = Color3From4(event.color);
	light.radius = 4.0f * (std::max)(0.25f, event.scale);
	light.intensity = 10.0f * (std::max)(0.25f, event.intensity);
	light.lifetime = 0.25f;

	switch (event.type) {
	case EffectEventType::AttackSwing:
		light.color = { 1.0f, 0.62f, 0.24f };
		light.radius = 3.2f * (std::max)(0.35f, event.scale);
		light.intensity = 12.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.16f;
		break;
	case EffectEventType::HitImpact:
		light.color = { 1.0f, 0.54f, 0.18f };
		light.radius = 4.8f * (std::max)(0.45f, event.scale);
		light.intensity = 22.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.22f;
		break;
	case EffectEventType::HeavyHitImpact:
		light.color = { 1.0f, 0.42f, 0.14f };
		light.radius = 6.8f * (std::max)(0.50f, event.scale);
		light.intensity = 34.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.30f;
		break;
	case EffectEventType::AttackSlamFinisher:
		light.color = { 1.0f, 0.48f, 0.18f };
		light.radius = 8.5f * (std::max)(0.50f, event.scale);
		light.intensity = 44.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.42f;
		break;
	case EffectEventType::DeathBurst:
		light.color = { 0.95f, 0.18f, 0.08f };
		light.radius = 6.0f * (std::max)(0.50f, event.scale);
		light.intensity = 20.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.35f;
		break;
	case EffectEventType::BloodSpray:
		light.color = { 0.75f, 0.04f, 0.02f };
		light.radius = 3.0f * (std::max)(0.45f, event.scale);
		light.intensity = 8.0f * (std::max)(0.25f, event.intensity);
		light.lifetime = 0.18f;
		break;
	case EffectEventType::DodgeDust:
		light.color = { 0.72f, 0.55f, 0.34f };
		light.radius = 2.8f * (std::max)(0.40f, event.scale);
		light.intensity = 4.0f * (std::max)(0.25f, event.intensity);
		light.lifetime = 0.16f;
		break;
	case EffectEventType::HealBurst:
		light.color = { 0.42f, 1.0f, 0.54f };
		light.radius = 7.2f * (std::max)(0.50f, event.scale);
		light.intensity = 24.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.70f;
		break;
	case EffectEventType::BattlefieldRally:
		light.color = Color3From4(event.color);
		light.radius = 8.5f * (std::max)(0.50f, event.scale);
		light.intensity = 28.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.72f;
		break;
	case EffectEventType::BattlefieldHeal:
	case EffectEventType::BattlefieldHealTarget:
	case EffectEventType::BattlefieldReviveTarget:
	case EffectEventType::BattlefieldRevive:
		light.color = Color3From4(event.color);
		light.radius = (event.type == EffectEventType::BattlefieldRevive
			? 9.6f
			: (event.type == EffectEventType::BattlefieldHealTarget || event.type == EffectEventType::BattlefieldReviveTarget)
				? 3.2f : 7.4f) *
			(std::max)(0.50f, event.scale);
		light.intensity = (event.type == EffectEventType::BattlefieldRevive
			? 34.0f
			: (event.type == EffectEventType::BattlefieldHealTarget || event.type == EffectEventType::BattlefieldReviveTarget)
				? 14.0f : 22.0f) *
			(std::max)(0.35f, event.intensity);
		light.lifetime = event.type == EffectEventType::BattlefieldRevive
			? 0.92f
			: (event.type == EffectEventType::BattlefieldHealTarget || event.type == EffectEventType::BattlefieldReviveTarget)
				? 0.48f : 0.62f;
		break;
	case EffectEventType::CheckpointFog:
		light.color = { 0.95f, 0.70f, 0.38f };
		light.radius = 10.0f * (std::max)(0.50f, event.scale);
		light.intensity = 14.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.90f;
		break;
	case EffectEventType::EnemyTelegraph:
		light.color = { 1.0f, 0.20f, 0.08f };
		light.radius = 5.0f * (std::max)(0.50f, event.scale);
		light.intensity = 18.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.45f;
		break;
	case EffectEventType::HandFlameLightning:
		light.color = { 0.50f, 0.82f, 1.0f };
		light.radius = 5.8f * (std::max)(0.50f, event.scale);
		light.intensity = 28.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.45f;
		break;
	case EffectEventType::SlashPackFire:
		light.color = { 1.0f, 0.28f, 0.05f };
		light.radius = 7.0f * (std::max)(0.50f, event.scale);
		light.intensity = 42.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.40f;
		break;
	case EffectEventType::SlashPackElectric:
		light.color = { 0.36f, 0.72f, 1.0f };
		light.radius = 7.0f * (std::max)(0.50f, event.scale);
		light.intensity = 38.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.34f;
		break;
	case EffectEventType::SlashPackMystic:
		light.color = { 0.72f, 0.36f, 1.0f };
		light.radius = 7.5f * (std::max)(0.50f, event.scale);
		light.intensity = 34.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.45f;
		break;
	case EffectEventType::ArrowTrail:
		light.color = { 1.0f, 0.86f, 0.46f };
		light.radius = 2.0f * (std::max)(0.35f, event.scale);
		light.intensity = 10.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.10f;
		break;
	case EffectEventType::ArrowImpact:
		light.color = { 1.0f, 0.72f, 0.26f };
		light.radius = 5.2f * (std::max)(0.45f, event.scale);
		light.intensity = 30.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.22f;
		break;
	case EffectEventType::MagicProjectileTrail:
	case EffectEventType::EliteMagicTrail:
	case EffectEventType::EliteMeteorTrail:
	case EffectEventType::EliteArrowTrail:
		light.color = Color3From4(event.color);
		light.radius = 2.8f * (std::max)(0.35f, event.scale);
		light.intensity = 15.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.11f;
		break;
	case EffectEventType::MagicBoltImpact:
	case EffectEventType::MagicAreaImpact:
	case EffectEventType::EliteCleave:
	case EffectEventType::EliteLaunchImpact:
	case EffectEventType::EliteMagicImpact:
	case EffectEventType::EliteArrowImpact:
		light.color = Color3From4(event.color);
		light.radius = 6.8f * (std::max)(0.45f, event.scale);
		light.intensity = 36.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.30f;
		break;
	case EffectEventType::EliteMeteorImpact:
		// The meteor is the current battlefield damage ceiling. Give its compound
		// fire Graph a longer, wider illumination footprint without spawning another
		// CPU light or increasing particle simulation work.
		light.color = { 1.0f, 0.30f, 0.035f };
		light.radius = 10.8f * (std::max)(0.50f, event.scale);
		light.intensity = 58.0f * (std::max)(0.40f, event.intensity);
		light.lifetime = 0.58f;
		break;
	case EffectEventType::EliteMeleeMobility:
		light.color = Color3From4(event.color);
		light.radius = 2.6f * (std::max)(0.40f, event.scale);
		light.intensity = 14.0f * (std::max)(0.35f, event.intensity);
		light.lifetime = 0.10f;
		break;
	case EffectEventType::PlayerRiftstepSlash:
	case EffectEventType::PlayerAfterimageReversal:
		light.color = Color3From4(event.color);
		light.radius = 5.4f * (std::max)(0.45f, event.scale);
		light.intensity = 28.0f * (std::max)(0.40f, event.intensity);
		light.lifetime = 0.24f;
		break;
	case EffectEventType::PlayerKingsCleave:
	case EffectEventType::PlayerStarwheelCyclone:
	case EffectEventType::PlayerHeavenfallBreaker:
		light.color = Color3From4(event.color);
		light.radius = (event.type == EffectEventType::PlayerHeavenfallBreaker ? 8.8f : 7.2f) *
			(std::max)(0.45f, event.scale);
		light.intensity = (event.type == EffectEventType::PlayerHeavenfallBreaker ? 46.0f : 38.0f) *
			(std::max)(0.40f, event.intensity);
		light.lifetime = event.type == EffectEventType::PlayerHeavenfallBreaker ? 0.48f : 0.34f;
		break;
	case EffectEventType::RouteGuidePulse:
	case EffectEventType::LockOnMarker:
	case EffectEventType::InteractHighlight:
	case EffectEventType::EncounterPulse:
	default:
		return;
	}

	if (MaxColorChannel(light.color) <= 0.0f || light.radius <= 0.05f || light.intensity <= 0.0f) {
		return;
	}
	AddLight(light);
}

void EffectsSystem::AddLight(const EffectLight& light) {
	constexpr size_t kMaxEffectLights = 32;
	if (mLights.size() >= kMaxEffectLights) {
		auto weakest = std::min_element(mLights.begin(), mLights.end(), [](const EffectLight& a, const EffectLight& b) {
			return a.intensity * MaxColorChannel(a.color) < b.intensity * MaxColorChannel(b.color);
		});
		const float incomingScore = light.intensity * MaxColorChannel(light.color);
		if (weakest == mLights.end() || incomingScore <= weakest->intensity * MaxColorChannel(weakest->color)) {
			return;
		}
		*weakest = light;
	}
	else {
		mLights.push_back(light);
	}
	++mStats.spawnedLights;
	mStats.activeLights = mLights.size();
}

void EffectsSystem::LoadPresetAssetsIfNeeded() {
	if (mPresetsLoaded) {
		return;
	}
	mPresetsLoaded = true;
	const bool graphAssetsEnabled = GetEnvironmentFlag(L"DX12_EFFECTS_GRAPH", true);
	const EffectEventType types[] = {
		EffectEventType::AttackSwing,
		EffectEventType::HitImpact,
		EffectEventType::HeavyHitImpact,
		EffectEventType::AttackSlamFinisher,
		EffectEventType::DeathBurst,
		EffectEventType::BloodSpray,
		EffectEventType::DodgeDust,
		EffectEventType::LockOnMarker,
		EffectEventType::RouteGuidePulse,
		EffectEventType::InteractHighlight,
		EffectEventType::EnemyTelegraph,
		EffectEventType::EncounterPulse,
		EffectEventType::HealBurst,
		EffectEventType::CheckpointFog,
		EffectEventType::HandFlameLightning,
		EffectEventType::SlashPackFire,
		EffectEventType::SlashPackElectric,
		EffectEventType::SlashPackMystic,
		EffectEventType::ArrowTrail,
		EffectEventType::ArrowImpact,
		EffectEventType::MagicProjectileTrail,
		EffectEventType::MagicBoltImpact,
		EffectEventType::MagicAreaImpact,
		EffectEventType::EliteCleave,
		EffectEventType::EliteLaunchImpact,
		EffectEventType::EliteMeleeMobility,
		EffectEventType::EliteMagicTrail,
		EffectEventType::EliteMagicImpact,
		EffectEventType::EliteMeteorTrail,
		EffectEventType::EliteMeteorImpact,
		EffectEventType::EliteArrowTrail,
		EffectEventType::EliteArrowImpact,
		EffectEventType::PlayerRiftstepSlash,
		EffectEventType::PlayerKingsCleave,
		EffectEventType::PlayerStarwheelCyclone,
		EffectEventType::PlayerHeavenfallBreaker,
		EffectEventType::PlayerAfterimageReversal,
		EffectEventType::BattlefieldRally,
		EffectEventType::BattlefieldHeal,
		EffectEventType::BattlefieldHealTarget,
		EffectEventType::BattlefieldReviveTarget,
		EffectEventType::BattlefieldRevive
	};
	for (EffectEventType type : types) {
		EffectPreset preset = {};
		const char* path = PresetPathFor(type);
		if (LoadPresetFile(path, preset)) {
			mPresets[EventPresetIndex(type)] = preset;
			++mPresetFilesLoaded;
		}
		else {
			++mPresetFilesMissing;
		}
		if (graphAssetsEnabled) {
			VfxSystemDesc graph = {};
			VfxImportReport graphReport = {};
			const std::string graphPathStorage = GraphPathForRuntime(type);
			const char* graphPath = graphPathStorage.c_str();
			const size_t graphIndex = EventPresetIndex(type);
			if (LoadVfxSystemFromDxVfx(graphPath, graph, &graphReport)) {
				mGraphs[graphIndex] = graph;
				mGraphLoaded[graphIndex] = true;
				++mGraphFilesLoaded;
			}
			else {
				++mGraphFilesMissing;
			}
		}
	}
	printf("[Effects] Preset assets loaded=%zu missing=%zu path=Res/Effects/*.dxeffect graph=%zu graphMissing=%zu path=Res/Effects/*.dxvfx\n",
		mPresetFilesLoaded,
		mPresetFilesMissing,
		mGraphFilesLoaded,
		mGraphFilesMissing);
}

const EffectPreset& EffectsSystem::PresetFor(EffectEventType type) const {
	return mPresets[EventPresetIndex(type)];
}

bool EffectsSystem::EmitGraphFile(const char* path, const EffectEvent& event) {
	if (!path || path[0] == '\0') {
		return false;
	}
	LoadPresetAssetsIfNeeded();
	VfxSystemDesc graph = {};
	VfxImportReport report = {};
	if (!LoadVfxSystemFromDxVfx(path, graph, &report)) {
		printf("[Effects] Failed to load VFX graph '%s': %s\n", path, report.Summary().c_str());
		return false;
	}
	return StartGraphEvent(event, graph);
}

bool EffectsSystem::StartGraphEvent(const EffectEvent& event, const VfxSystemDesc& graph) {
	if (graph.emitters.empty()) {
		return false;
	}
	const bool spawnedBurst = SpawnGraphEvent(event, graph);
	bool hasContinuousEmitter = false;
	for (const VfxEmitterDesc& emitter : graph.emitters) {
		const float threshold=emitter.sourceParticle.emission?0.f:0.01f;
		if (emitter.renderEnabled && emitter.duration > threshold && (emitter.spawnRate > threshold ||
			(emitter.sourceParticle.infinite && emitter.burstCount > 0))) {
			hasContinuousEmitter = true;
			break;
		}
	}
	if (!hasContinuousEmitter || graph.duration <= 0.01f) {
		return spawnedBurst;
	}
	if (mGraphInstances.size() >= kEffectGraphInstanceCapacity) {
		++mStats.culledParticles;
		return spawnedBurst;
	}
	ActiveGraphInstance instance = {};
	instance.graph = graph;
	instance.event = event;
	instance.ownerEnd=graph.duration;
	if (std::isfinite(event.sourceEmissionSeconds) && event.sourceEmissionSeconds>0.0f &&
		std::any_of(graph.emitters.begin(),graph.emitters.end(),[](const auto& e){return e.renderEnabled && e.sourceParticle.infinite;})) {
		instance.ownerEnd=(std::max)(instance.ownerEnd,event.sourceEmissionSeconds);
	}
	instance.spawnAccumulators.assign(graph.emitters.size(), 0.0f);
	instance.seed = 0x9e3779b9u ^ (event.ownerEntityId * 2246822519u) ^ (event.targetEntityId * 3266489917u);
	mGraphInstances.push_back(std::move(instance));
	mStats.activeGraphInstances = mGraphInstances.size();
	return true;
}

bool EffectsSystem::SpawnGraphEvent(const EffectEvent& event, const VfxSystemDesc& graph) {
	if (graph.emitters.empty()) {
		return false;
	}
	bool spawnedAny = false;
	uint32_t seed = 0x811c9dc5u ^ (event.ownerEntityId * 16777619u) ^ (event.targetEntityId * 65537u);
	for (size_t emitterIndex = 0; emitterIndex < graph.emitters.size(); ++emitterIndex) {
		const VfxEmitterDesc& emitter = graph.emitters[emitterIndex];
		if (!emitter.renderEnabled) { continue; }
		const int authoredBurstCount = std::clamp(emitter.burstCount,0,emitter.sourceParticle.emission?kEffectGraphBurstParticlesPerEmitter:1024);
		const int burstCount = (std::max)(0, (std::min)(
			static_cast<int>(std::ceil(static_cast<float>(authoredBurstCount) * (emitter.sourceParticle.emission || event.type == EffectEventType::AuthoredGraphPreview ? 1.0f : EffectsCountScale()))),
			kEffectGraphBurstParticlesPerEmitter));
		if (burstCount <= 0) {
			continue;
		}
		RouteEmitterParticles(event, emitter, emitterIndex, burstCount, seed);
		spawnedAny = true;
	}
	return spawnedAny;
}

void EffectsSystem::RouteEmitterParticles(const EffectEvent& event, const VfxEmitterDesc& emitter, size_t emitterIndex, int count, uint32_t& seed) {
	const bool mesh = emitter.shape == VfxParticleShape::SourceMesh;
	const bool sourced = (emitter.material.materialFlags & VfxMaterialDesc::StaticUnlitBaseColor) != 0u;
	if (!mesh && !sourced) {
		SpawnGraphEmitterParticles(event, emitter, emitterIndex, count, seed);
		return;
	}
	const bool diagnostic = mesh && !sourced && event.type == EffectEventType::AuthoredGraphPreview &&
		emitter.sourceMaterialCoverage == "geometry_diagnostic_only";
	if ((!sourced && !diagnostic) || (mesh && emitter.meshPath.empty()) ||
		(sourced && emitter.material.texturePath.empty())) return;
	float pivotRadius=0;
	if (mesh) {
		const auto* g=VfxSource::VerifiedGeometry(emitter.meshPath);
		if (!g) return;
		for (int j=0;j<3;++j) {
			const float e=(std::max)(std::fabs(g->lo[j]),std::fabs(g->hi[j]));
			pivotRadius+=e*e;
		}
		pivotRadius=std::sqrt(pivotRadius);
	}
	const auto up = Normalize3Or(event.normal, {0, 1, 0});
	const auto aim = Normalize3Or(event.direction, {0, 0, 1});
	XMFLOAT3 fallbackRight{}, fallbackForward{};
	BuildBasisFromNormal(up, fallbackRight, fallbackForward);
	const auto right = Normalize3Or(Cross3(up, aim), fallbackRight);
	const auto forward = Normalize3Or(Cross3(right, up), fallbackForward);
	const auto frame = [&](const XMFLOAT3& v) { return Add3(Scale3(right, v.x), Add3(Scale3(up, v.y), Scale3(forward, v.z))); };
	std::shared_ptr<const EffectSourceSurface::Curves> curves;
	const auto& src=emitter.sourceParticle;
	const bool nativeDimensions=mesh ? src.meshScale : src.spriteSize;
	if (nativeDimensions || !emitter.colorOverLife.Empty() || (!mesh && !emitter.sizeOverLife.Empty())) {
		curves = std::make_shared<EffectSourceSurface::Curves>(EffectSourceSurface::Curves{
			emitter.colorOverLife,emitter.sizeOverLife,src.spriteScaleOverLife,src.meshScaleOverLife});
	}
	const size_t previousCount=mSourceSurfaces.size();
	for (int i = 0; i < count && mSourceSurfaces.size() < EffectSourceSurface::Capacity; ++i) {
		EffectSourceSurface p{};
		p.mesh = mesh; p.diagnostic = diagnostic;
		p.curves = curves; p.sizeMultiplier = event.scale;
		p.emitterIndex=static_cast<uint32_t>(emitterIndex); p.emitterNameHash=HashEmitterNameFnv1a(emitter.name);
		p.meshPivotRadius=pivotRadius;
		p.meshPath = emitter.meshPath; p.texturePath = emitter.material.texturePath;
		p.right = right; p.up = up; p.forward = forward;
		p.worldPlane = emitter.facingMode == VfxFacingMode::WorldPlane;
		p.twoSided = emitter.material.twoSided;
		p.opaque = (emitter.material.materialFlags & VfxMaterialDesc::SourceOpaque) != 0;
		auto offset = emitter.localOffset;
		offset.x += RandomRange(seed, -emitter.localJitter.x, emitter.localJitter.x);
		offset.y += RandomRange(seed, -emitter.localJitter.y, emitter.localJitter.y);
		offset.z += RandomRange(seed, -emitter.localJitter.z, emitter.localJitter.z);
		p.position = Add3(event.position, Scale3(frame(offset), event.scale));
		const auto direction = RandomDirectionInCone(seed, aim, emitter.velocityConeDeg * 0.01745329252f);
		p.velocity = Scale3(direction, RandomRange(seed, emitter.velocityMin, emitter.velocityMax));
		p.lifetime = (std::max)(0.01f, RandomRange(seed, emitter.lifetimeMin, emitter.lifetimeMax));
		p.startSize = event.scale * (mesh ? emitter.meshScale : emitter.startSize);
		p.endSize = mesh ? p.startSize : event.scale * emitter.endSize;
		p.aspect = emitter.aspectRatio;
		if (nativeDimensions) {
			// The GLB is already in metres. Mesh scale is unitless; SpriteSize.xy is full width/height.
			p.nativeDimensions=true;
			const XMFLOAT3 a=mesh ? src.meshA : XMFLOAT3{src.spriteA.x,src.spriteA.y,1};
			const XMFLOAT3 b=mesh ? src.meshB : XMFLOAT3{src.spriteB.x,src.spriteB.y,1};
			const float rx=Hash01(seed), ry=src.uniformRandom?rx:Hash01(seed), rz=src.uniformRandom?rx:Hash01(seed);
			p.sourceBirth=Scale3({a.x+(b.x-a.x)*rx,a.y+(b.y-a.y)*ry,a.z+(b.z-a.z)*rz},event.scale);
			// The compiled Update module uses UniqueID and emitter seed, not frame time.
			p.updateFactor={RandomRange(seed,src.updateRandomA.x,src.updateRandomB.x),
				RandomRange(seed,src.updateRandomA.y,src.updateRandomB.y),RandomRange(seed,src.updateRandomA.z,src.updateRandomB.z)};
		}
		p.angle = mesh && emitter.meshRandomYaw ? Hash01(seed) * kTwoPi : 0;
		p.spin = mesh ? emitter.meshSpin : emitter.angularVelocity;
		p.gravity = emitter.gravity; p.drag = (std::max)(0.0f, emitter.drag);
		p.factor = emitter.colorOverLife.Empty() ? emitter.colorOverLife.defaultValue : emitter.colorOverLife.Evaluate(0);
		p.alphaCutoff = (emitter.material.materialFlags & VfxMaterialDesc::SourceAlphaMask) ?
			std::clamp(emitter.material.sourceAlphaCutoff, 0.0f, 1.0f) : -1.0f;
		mSourceSurfaces.emplace_back(std::move(p));
	}
	const size_t submitted=mSourceSurfaces.size()-previousCount;
	mStats.spawnedParticles+=submitted;
	mStats.culledParticles+=static_cast<size_t>(count)-submitted;
	++mStats.graphEmitterSpawns;
}

XMFLOAT3 EffectSourceSurface::DrawScale(float t) const {
	if (!nativeDimensions) {
		const float size=(!mesh && curves && !curves->size.Empty()) ? sizeMultiplier*curves->size.Evaluate(t) : startSize+(endSize-startSize)*t;
		return {size*(mesh?1.f:aspect),size,size};
	}
	XMFLOAT3 scale{1,1,1};
	if (mesh && curves && !curves->meshScale.Empty()) {
		const auto v=curves->meshScale.Evaluate(t); scale={v.x,v.y,v.z};
	} else if (!mesh && curves && !curves->spriteScale.Empty()) {
		const auto v=curves->spriteScale.Evaluate(t); scale={v.x,v.y,1};
	}
	return {sourceBirth.x*scale.x*updateFactor.x,sourceBirth.y*scale.y*updateFactor.y,sourceBirth.z*scale.z*updateFactor.z};
}

uint32_t EffectsSystem::InternSourceSpriteProgram(const VfxEmitterDesc& emitter) {
	const auto& s=emitter.sourceParticle;
	const auto& keys=s.spriteScaleOverLife.keys;
	// GPU ABI: birth endpoints (metres), update random endpoints, lifetime/flags/count,
	// then unmodified XY keys. Do not lossy-resample a fast scale change to three keys.
	const XMFLOAT4 header[]={{s.spriteA.x,s.spriteA.y,s.spriteB.x,s.spriteB.y},
		{s.updateRandomA.x,s.updateRandomA.y,s.updateRandomB.x,s.updateRandomB.y},
		{emitter.lifetimeMin,emitter.lifetimeMax,s.uniformRandom?1.f:0.f,static_cast<float>(keys.size())}};
	for (const auto idx:mSourceProgramStarts) {
		if (std::memcmp(mSourceSpritePrograms.data()+idx,header,sizeof(header))!=0) continue;
		bool equal=true;
		for (size_t i=0;i<keys.size();++i) {
			const auto& k=mSourceSpritePrograms[idx+3+i]; const auto& v=keys[i];
			if (k.x!=v.time || k.y!=v.value.x || k.z!=v.value.y) { equal=false; break; }
		}
		if (equal) return idx;
	}
	if (mSourceSpritePrograms.size()+3+keys.size()>65536) return UINT32_MAX; // bounded; never substitute an unrelated curve
	const auto offset=static_cast<uint32_t>(mSourceSpritePrograms.size());
	mSourceProgramStarts.push_back(offset);
	mSourceSpritePrograms.insert(mSourceSpritePrograms.end(),std::begin(header),std::end(header));
	for (const auto& k:keys) mSourceSpritePrograms.emplace_back(k.time,k.value.x,k.value.y,0.f);
	return offset;
}

void EffectsSystem::SpawnGraphEmitterParticles(const EffectEvent& event, const VfxEmitterDesc& emitter, size_t emitterIndex, int count, uint32_t& seed) {
	if (count <= 0) {
		return;
	}
	const uint32_t sourceEmitterIndex = emitterIndex <= static_cast<size_t>(std::numeric_limits<uint32_t>::max() - 1u)
		? static_cast<uint32_t>(emitterIndex)
		: kEffectParticleNoEmitterIndex;
	const uint32_t sourceEmitterNameHash = HashEmitterNameFnv1a(emitter.name);
	const float intensity = (std::max)(0.05f, event.intensity);
	const XMFLOAT3 normal = Normalize3Or(event.normal, Normalize3Or(event.direction, { 0.0f, 1.0f, 0.0f }));
	const XMFLOAT3 forward = Normalize3Or(event.direction, normal);
	const float coverageSpatialScale = GameplayCoverageSpatialScale(event);
	const float particleSizeScale = UsesBattlefieldParticleSizeScale(event.type) && IsScalableBattlefieldParticleShape(emitter.shape)
		? EffectsParticleSizeScale()
		: 1.0f;
	XMFLOAT3 tangent = {};
	XMFLOAT3 bitangent = {};
	BuildBasisFromNormal(forward, tangent, bitangent);
	const float normalForwardDot = std::fabs(
		normal.x * forward.x + normal.y * forward.y + normal.z * forward.z);
	// Ground impacts deliberately point both direction and normal upward. In that
	// case use the generated bitangent for local depth so X/Z coverage stays on
	// the ground plane instead of collapsing onto a single vertical axis.
	const XMFLOAT3 localDepthAxis = normalForwardDot > 0.96f ? bitangent : forward;
	const bool meteorCoverageScatter =
		event.type == EffectEventType::EliteMeteorImpact &&
		std::isfinite(event.coverageRadius) && event.coverageRadius > 0.25f && (
			emitter.name == "meteor_ground_coverage_sparks" ||
			emitter.name == "meteor_ground_fire_clusters" ||
			emitter.name == "meteor_falling_embers" ||
			emitter.name == "meteor_ground_dust_fragments" ||
			emitter.name == "meteor_outer_dust_haze" ||
			emitter.name == "meteor_voxel_ground_debris");
	const bool medicalFieldCoverageScatter =
		event.type == EffectEventType::BattlefieldHeal &&
		std::isfinite(event.coverageRadius) && event.coverageRadius > 0.25f && (
			emitter.name == "medical_heal_field_sparks" ||
			emitter.name == "medical_heal_field_sigils" ||
			emitter.name == "medical_heal_field_motes");
	const bool eliteArrowCoverageScatter =
		event.type == EffectEventType::EliteArrowImpact &&
		std::isfinite(event.coverageRadius) && event.coverageRadius > 0.25f &&
		emitter.name == "elite_arrow_ground_fire_pockets";
	const bool coverageScatter = meteorCoverageScatter || medicalFieldCoverageScatter || eliteArrowCoverageScatter;
	float coverageInnerRatio = 0.0f;
	float coverageOuterRatio = 1.0f;
	if (emitter.name == "meteor_falling_embers") {
		coverageInnerRatio = 0.12f;
		coverageOuterRatio = 0.92f;
	}
	else if (emitter.name == "meteor_ground_fire_clusters") {
		// Keep the fire layer as separated flame pockets inside the blast instead
		// of stretching one billboard across the whole damage radius. Sparks and
		// translucent dust remain responsible for communicating the outer edge.
		coverageInnerRatio = 0.06f;
		coverageOuterRatio = 0.58f;
	}
	else if (emitter.name == "meteor_ground_dust_fragments") {
		coverageInnerRatio = 0.08f;
		coverageOuterRatio = 0.98f;
	}
	else if (emitter.name == "meteor_outer_dust_haze") {
		coverageInnerRatio = 0.35f;
		coverageOuterRatio = 1.30f;
	}
	else if (emitter.name == "meteor_voxel_ground_debris") {
		coverageInnerRatio = 0.16f;
		coverageOuterRatio = 0.96f;
	}
	else if (emitter.name == "elite_arrow_ground_fire_pockets") {
		// Multiple compact flames communicate the AOE footprint without scaling one
		// translucent texture into a cheap-looking ground card.
		coverageInnerRatio = 0.06f;
		coverageOuterRatio = 0.72f;
	}
	else if (emitter.name == "medical_heal_field_sparks") {
		coverageInnerRatio = 0.10f;
		coverageOuterRatio = 1.00f;
	}
	else if (emitter.name == "medical_heal_field_sigils") {
		coverageInnerRatio = 0.08f;
		coverageOuterRatio = 0.90f;
	}
	else if (emitter.name == "medical_heal_field_motes") {
		coverageInnerRatio = 0.18f;
		coverageOuterRatio = 1.05f;
	}
	// Cleave ribbons follow the weapon direction, while its impact particles
	// erupt from the ground like the meteor template instead of drilling forward.
	const bool groundRadialGraph = event.type == EffectEventType::EliteCleave ||
		event.type == EffectEventType::PlayerKingsCleave ||
		event.type == EffectEventType::PlayerStarwheelCyclone ||
		event.type == EffectEventType::PlayerHeavenfallBreaker;
	const XMFLOAT3 particleVelocityAxis = groundRadialGraph
		? normal
		: forward;
	// Immutable emitter decoding is shared by every ribbon segment and the GPU
	// batch template. Keep random sampling inside applyCommonEmitterState.
	const bool combatReadability = UsesCombatGraphReadability(event.type);
	const bool readableBaseLayer = combatReadability && ContainsNoCase(emitter.name, "readable_base");
	const uint32_t emitterTextureSlot = TextureSlotForVfxTexturePath(emitter.material.texturePath);
	const uint32_t emitterNoiseTextureSlot = ResolveAuxTextureSlot(
		emitter.material.noiseTexturePath,
		(emitter.material.dissolveStrength > 0.0f || !emitter.dissolveOverLife.Empty()) ? 10u : 0u);
	const uint32_t emitterNormalTextureSlot = ResolveAuxTextureSlot(
		emitter.material.normalTexturePath,
		(emitter.material.distortionStrength > 0.0f || !emitter.distortionOverLife.Empty()) ? 11u : 0u);
	const uint32_t emitterFlowTextureSlot = ResolveAuxTextureSlot(
		emitter.material.flowTexturePath,
		(emitter.material.distortionStrength > 0.0f || !emitter.distortionOverLife.Empty()) ? 12u : 0u);
	const uint32_t emitterMeshProxyKind = MeshProxyKindForVfxMeshPath(emitter.meshPath);
	const auto emitterSizeCurve = SampleEmitterFixedCurve(emitter.sizeOverLife, FloatCurveMidTime(emitter.sizeOverLife, 0.42f));
	const auto emitterColorCurve = SampleEmitterFixedCurve(emitter.colorOverLife,
		emitter.colorOverLife.keys.size() > 1 ? emitter.colorOverLife.keys[1].time : 0.45f);
	const auto emitterEmissiveCurve = SampleEmitterFixedCurve(emitter.emissiveOverLife, FloatCurveMidTime(emitter.emissiveOverLife, 0.45f));
	const auto emitterDissolveCurve = SampleEmitterFixedCurve(emitter.dissolveOverLife, FloatCurveMidTime(emitter.dissolveOverLife, 0.55f));
	const auto emitterDistortionCurve = SampleEmitterFixedCurve(emitter.distortionOverLife, FloatCurveMidTime(emitter.distortionOverLife, 0.45f));
	const auto emitterUvScrollCurve = SampleEmitterFixedCurve(emitter.uvScrollOverLife, Vector2CurveMidTime(emitter.uvScrollOverLife, 0.45f));
	const auto applyCommonEmitterState = [&](EffectParticle& particle, const VfxEmitterDesc& emitterDesc, uint32_t& localSeed, float ribbonT) {
		const bool fixedBudgetMeteor =
			event.type == EffectEventType::EliteMeteorTrail ||
			event.type == EffectEventType::EliteMeteorImpact;
		// The meteor's 1.5x presentation scale must expand its battlefield footprint,
		// not turn every translucent smoke/fire sprite into a screen-sized overlap.
		// Keep sparks and debris at the full intensity-derived size, while limiting
		// only the fill-heavy compound layers. Spatial coverage remains unchanged.
		const bool fillHeavyMeteorLayer = event.type == EffectEventType::EliteMeteorImpact &&
			(emitterDesc.shape == VfxParticleShape::Smoke || emitterDesc.shape == VfxParticleShape::TextureAtlas);
		const float sizeIntensity = fillHeavyMeteorLayer
			? (std::min)(intensity, 3.60f)
			: intensity;
		const float lifetimeScale = fixedBudgetMeteor
			? 1.0f
			: (event.lifetime > 0.01f ? event.lifetime / 0.35f : 1.0f);
		const float edge = 1.0f - std::fabs(ribbonT * 2.0f - 1.0f);
		const float ribbonScale = emitterDesc.ribbonTaper > 0.0f
			? (1.0f - emitterDesc.ribbonTaper) + emitterDesc.ribbonTaper * (std::max)(0.15f, edge)
			: 1.0f;
		particle.lifetime = (std::max)(0.01f, RandomRange(localSeed, emitterDesc.lifetimeMin, emitterDesc.lifetimeMax) * lifetimeScale);
		particle.useSizeOverLife = !emitterDesc.sizeOverLife.Empty();
		particle.sizeMidTime = emitterDesc.sizeOverLife.Empty()
			? 0.42f
			: ((emitterDesc.sizeOverLife.keys.size() > 1) ? emitterDesc.sizeOverLife.keys[1].time : 0.42f);
		const float readableBaseSizeScale = readableBaseLayer ? 1.32f : 1.0f;
		particle.startSize = (emitterDesc.sizeOverLife.Empty() ? emitterDesc.startSize : emitterSizeCurve[0]) * event.scale * sizeIntensity * ribbonScale * particleSizeScale * readableBaseSizeScale;
		particle.midSize = (emitterDesc.sizeOverLife.Empty() ? (particle.startSize + emitterDesc.endSize * event.scale * sizeIntensity * ribbonScale * particleSizeScale * readableBaseSizeScale) * 0.5f : emitterSizeCurve[1] * event.scale * sizeIntensity * ribbonScale * particleSizeScale * readableBaseSizeScale);
		particle.endSize = (emitterDesc.sizeOverLife.Empty() ? emitterDesc.endSize : emitterSizeCurve[2]) * event.scale * sizeIntensity * ribbonScale * particleSizeScale * readableBaseSizeScale;
		particle.gravity = emitterDesc.gravity;
		particle.damping = emitterDesc.drag;
		particle.bloomBoost = emitterDesc.material.emissive * emitterDesc.material.bloomScale;
		particle.rotationRadians = emitterDesc.shape == VfxParticleShape::Ribbon
			? RandomRange(localSeed, -0.08f, 0.08f)
			: Hash01(localSeed) * kTwoPi;
		particle.angularVelocity = emitterDesc.angularVelocity == 0.0f ? RandomRange(localSeed, -8.0f, 8.0f) : emitterDesc.angularVelocity;
		if (emitterDesc.shape == VfxParticleShape::Ribbon && emitterDesc.angularVelocity == 0.0f) {
			particle.angularVelocity *= 0.12f;
		}
		particle.aspectRatio = emitterDesc.aspectRatio;
		particle.softness = emitterDesc.material.softness;
		particle.depthFade = emitterDesc.material.depthFade;
		particle.atlasColumns = static_cast<uint32_t>((std::max)(1, (std::min)(emitterDesc.material.atlasColumns, 16)));
		particle.atlasRows = static_cast<uint32_t>((std::max)(1, (std::min)(emitterDesc.material.atlasRows, 16)));
		const uint32_t atlasTileCount = (std::max)(1u, particle.atlasColumns * particle.atlasRows);
		const uint32_t atlasBase = static_cast<uint32_t>((std::max)(0, emitterDesc.material.atlasIndex));
		particle.atlasBaseIndex = (std::min)(atlasBase, atlasTileCount - 1u);
		particle.atlasFrameCount = (std::max)(1u, (std::min)(static_cast<uint32_t>((std::max)(1, emitterDesc.atlasFrameCount)), atlasTileCount - particle.atlasBaseIndex));
		particle.textureSlot = emitterTextureSlot;
		particle.noiseTextureSlot = emitterNoiseTextureSlot;
		particle.normalTextureSlot = emitterNormalTextureSlot;
		particle.flowTextureSlot = emitterFlowTextureSlot;
		particle.materialFlags = emitterDesc.material.materialFlags;
		particle.noiseScale = (std::max)(0.01f, emitterDesc.material.noiseScale);
		particle.dissolveStrength = (std::max)(0.0f, (std::min)(emitterDesc.material.dissolveStrength, 1.0f));
		particle.distortionStrength = (std::max)(0.0f, (std::min)(emitterDesc.material.distortionStrength, 1.0f));
		particle.useEmissiveOverLife = !emitterDesc.emissiveOverLife.Empty();
		particle.emissiveMidTime = FloatCurveMidTime(emitterDesc.emissiveOverLife, 0.45f);
		particle.emissiveStart = emitterDesc.emissiveOverLife.Empty() ? particle.bloomBoost : emitterEmissiveCurve[0] * emitterDesc.material.bloomScale;
		particle.emissiveMid = emitterDesc.emissiveOverLife.Empty() ? particle.bloomBoost : emitterEmissiveCurve[1] * emitterDesc.material.bloomScale;
		particle.emissiveEnd = emitterDesc.emissiveOverLife.Empty() ? particle.bloomBoost : emitterEmissiveCurve[2] * emitterDesc.material.bloomScale;
		if (particle.useEmissiveOverLife) {
			particle.bloomBoost = particle.emissiveStart;
		}
		particle.useDissolveOverLife = !emitterDesc.dissolveOverLife.Empty();
		particle.dissolveMidTime = FloatCurveMidTime(emitterDesc.dissolveOverLife, 0.55f);
		particle.dissolveStart = emitterDesc.dissolveOverLife.Empty() ? particle.dissolveStrength : emitterDissolveCurve[0];
		particle.dissolveMid = emitterDesc.dissolveOverLife.Empty() ? particle.dissolveStrength : emitterDissolveCurve[1];
		particle.dissolveEnd = emitterDesc.dissolveOverLife.Empty() ? particle.dissolveStrength : emitterDissolveCurve[2];
		if (particle.useDissolveOverLife) {
			particle.dissolveStrength = particle.dissolveStart;
		}
		particle.useDistortionOverLife = !emitterDesc.distortionOverLife.Empty();
		particle.distortionMidTime = FloatCurveMidTime(emitterDesc.distortionOverLife, 0.45f);
		particle.distortionStart = emitterDesc.distortionOverLife.Empty() ? particle.distortionStrength : emitterDistortionCurve[0];
		particle.distortionMid = emitterDesc.distortionOverLife.Empty() ? particle.distortionStrength : emitterDistortionCurve[1];
		particle.distortionEnd = emitterDesc.distortionOverLife.Empty() ? particle.distortionStrength : emitterDistortionCurve[2];
		if (particle.useDistortionOverLife) {
			particle.distortionStrength = particle.distortionStart;
		}
		particle.uvScroll = emitterDesc.material.uvScroll;
		particle.useUvScrollOverLife = !emitterDesc.uvScrollOverLife.Empty();
		particle.uvScrollMidTime = Vector2CurveMidTime(emitterDesc.uvScrollOverLife, 0.45f);
		particle.uvScrollStart = emitterDesc.uvScrollOverLife.Empty() ? particle.uvScroll : emitterUvScrollCurve[0];
		particle.uvScrollMid = emitterDesc.uvScrollOverLife.Empty() ? particle.uvScroll : emitterUvScrollCurve[1];
		particle.uvScrollEnd = emitterDesc.uvScrollOverLife.Empty() ? particle.uvScroll : emitterUvScrollCurve[2];
		if (particle.useUvScrollOverLife) {
			particle.uvScroll = particle.uvScrollStart;
		}
		particle.moduleFlags = emitterDesc.moduleFlags;
		particle.curlNoiseStrength = (std::max)(0.0f, emitterDesc.curlNoiseStrength) * intensity;
		particle.curlNoiseFrequency = (std::max)(0.05f, emitterDesc.curlNoiseFrequency);
		particle.vortexStrength = emitterDesc.vortexStrength * intensity;
		particle.vortexRadius = (std::max)(0.05f, emitterDesc.vortexRadius * (std::max)(event.scale, coverageSpatialScale));
		particle.orbitStrength = emitterDesc.orbitStrength * intensity;
		particle.dynamicMaterialScale = (std::max)(0.05f, emitterDesc.dynamicMaterialScale);
		particle.moduleOrigin = event.position;
		particle.moduleSeed = localSeed ^ (static_cast<uint32_t>(particle.ribbonSegmentIndex + 1u) * 747796405u);
		particle.randomPhase = Hash01(localSeed) * kTwoPi;
		particle.pulseStrength = DefaultPulseForShape(ToEffectShape(emitterDesc.shape));
		particle.flipbookFps = emitterDesc.flipbookFps;
		particle.flipbookStartFrame = emitterDesc.flipbookRandomStart
			? std::floor(Hash01(localSeed) * static_cast<float>(particle.atlasFrameCount))
			: 0.0f;
		particle.atlasIndex = particle.atlasBaseIndex + (static_cast<uint32_t>(particle.flipbookStartFrame) % particle.atlasFrameCount);
		particle.atlasNextIndex = particle.atlasIndex;
		particle.atlasFrameBlend = 0.0f;
		particle.ribbonUvScale = (std::max)(0.05f, emitterDesc.ribbonUvScale);
		particle.meshProxyKind = emitterMeshProxyKind;
		particle.priority = ParticlePriorityForEvent(event.type);
		particle.meshScale = (std::max)(0.05f, emitterDesc.meshScale);
		particle.shape = ToEffectShape(emitterDesc.shape);
		// Graph density is scaled once at the emitter burst/rate level. Keep each
		// resulting particle at one density copy so the presentation multiplier does
		// not become a second CPU-side multiplier.
		particle.densityCopies = 1u;
		particle.blendMode = ToEffectBlend(emitterDesc.material.blendMode);
		particle.facingMode = emitterDesc.facingMode == VfxFacingMode::WorldPlane
			? EffectParticleFacingMode::WorldPlane
			: EffectParticleFacingMode::CameraBillboard;
		particle.sortMode = emitterDesc.sortMode;
		particle.sourceEmitterIndex = sourceEmitterIndex;
		particle.sourceEmitterNameHash = sourceEmitterNameHash;
		particle.useColorOverLife = !emitterDesc.colorOverLife.Empty();
		particle.colorMidTime = emitterDesc.colorOverLife.Empty()
			? 0.45f
			: ((emitterDesc.colorOverLife.keys.size() > 1) ? emitterDesc.colorOverLife.keys[1].time : 0.45f);
		particle.colorStart = emitterDesc.colorOverLife.Empty() ? event.color : emitterColorCurve[0];
		particle.colorMid = emitterDesc.colorOverLife.Empty() ? event.color : emitterColorCurve[1];
		particle.colorEnd = emitterDesc.colorOverLife.Empty() ? event.color : emitterColorCurve[2];
		if (combatReadability) {
			// Combat readability is a presentation invariant, not a particle-count knob.
			// Reinforce authored Graph alpha on the GPU template so dense battlefield
			// scenes keep their elemental silhouette without adding overdraw-heavy sheets.
			const float startBoost = readableBaseLayer ? 1.85f : 1.28f;
			const float midBoost = readableBaseLayer ? 2.10f : 1.38f;
			particle.colorStart.w = (std::min)(1.0f, particle.colorStart.w * startBoost);
			particle.colorMid.w = (std::min)(1.0f, particle.colorMid.w * midBoost);
			if (readableBaseLayer) {
				particle.colorStart.w = (std::max)(particle.colorStart.w, 0.96f);
				particle.colorMid.w = (std::max)(particle.colorMid.w, 0.84f);
				particle.bloomBoost = (std::max)(particle.bloomBoost, 2.25f);
				particle.emissiveStart = (std::max)(particle.emissiveStart, 2.25f);
				particle.emissiveMid = (std::max)(particle.emissiveMid, 1.65f);
			}
		}
		particle.color = particle.colorStart;
		if (emitterDesc.shape == VfxParticleShape::MeshProxy) {
			if (emitterDesc.meshRandomYaw) {
				particle.rotationRadians = Hash01(localSeed) * kTwoPi;
			}
			if (std::fabs(emitterDesc.meshSpin) > 0.0001f) {
				const float spinSign = Hash01(localSeed) < 0.5f ? -1.0f : 1.0f;
				particle.angularVelocity = emitterDesc.meshSpin * spinSign;
			}
		}
	};
	++mStats.graphEmitterSpawns;
	if (emitter.shape == VfxParticleShape::Ribbon || emitter.ribbonSegments > 1) {
		const int segments = (std::max)(1, (std::min)(emitter.ribbonSegments, 64));
		const float ribbonLength = (emitter.ribbonLength > 0.0f
			? emitter.ribbonLength
			: (std::max)(0.15f, emitter.startSize * emitter.aspectRatio * 1.35f)) * coverageSpatialScale;
		for (int ribbonIndex = 0; ribbonIndex < count; ++ribbonIndex) {
			const uint32_t ribbonId = mNextRibbonId++;
			if (mNextRibbonId == 0) {
				mNextRibbonId = 1;
			}
			mStats.ribbonStripSegments += static_cast<size_t>((std::max)(0, segments - 1));
			const float ribbonJitterTangent = RandomRange(seed, -emitter.localJitter.x, emitter.localJitter.x) * coverageSpatialScale;
			const float ribbonJitterNormal = RandomRange(seed, -emitter.localJitter.y, emitter.localJitter.y);
			const float ribbonJitterForward = RandomRange(seed, -emitter.localJitter.z, emitter.localJitter.z) * coverageSpatialScale;
			const float ribbonPhase = Hash01(seed) * kTwoPi;
			const float ribbonArc = (std::max)(0.0f, (std::min)(emitter.ribbonArc, 1.0f));
			const float ribbonNoise = (std::max)(0.0f, (std::min)(emitter.ribbonNoise, 1.0f));
			const bool beamMode = emitter.beamMode || emitter.beamLength > 0.0f;
			const float beamLength = emitter.beamLength > 0.0f ? emitter.beamLength * coverageSpatialScale : ribbonLength;
			const float beamTangentStrength = (std::max)(0.0f, (std::min)(emitter.beamTangentStrength, 2.0f));
			const float beamEndpointJitter = (std::max)(0.0f, (std::min)(emitter.beamEndpointJitter, 2.0f));
			EffectParticle previousSegment = {};
			bool hasPreviousSegment = false;
			for (int segment = 0; segment < segments; ++segment) {
				const float t = segments > 1 ? static_cast<float>(segment) / static_cast<float>(segments - 1) : 0.5f;
				const float centeredT = t - 0.5f;
				EffectParticle particle = {};
				const float arcWave = std::sin(t * 3.14159265359f);
				const float ribbonCurl = arcWave * ribbonLength * ribbonArc;
				const float detailWaveA = std::sin(t * 18.0f + ribbonPhase);
				const float detailWaveB = std::sin(t * 31.0f + ribbonPhase * 0.73f);
				const float detail = ribbonLength * ribbonNoise * 0.055f;
				const float endpointFade = 1.0f - std::fabs(centeredT) * 2.0f;
				const float beamTangentBend = std::sin(t * 3.14159265359f) * beamLength * beamTangentStrength * 0.18f;
				const float beamJitter = beamEndpointJitter * ribbonLength * 0.08f * endpointFade;
				const float offsetTangent = beamMode
					? (emitter.localOffset.x * coverageSpatialScale + ribbonJitterTangent + beamTangentBend + detailWaveA * (detail + beamJitter))
					: (emitter.localOffset.x * coverageSpatialScale + ribbonJitterTangent + centeredT * ribbonLength + detailWaveA * detail);
				const float offsetNormal = beamMode
					? (emitter.localOffset.y + ribbonJitterNormal + detailWaveB * (detail * 0.45f + beamJitter * 0.35f))
					: (emitter.localOffset.y + ribbonJitterNormal + ribbonCurl * 0.18f + detailWaveB * detail * 0.45f);
				const float offsetForward = beamMode
					? (emitter.localOffset.z * coverageSpatialScale + ribbonJitterForward + t * beamLength + detailWaveA * beamJitter * 0.45f)
					: (emitter.localOffset.z * coverageSpatialScale + ribbonJitterForward + ribbonCurl + detailWaveA * detail * 0.65f);
				particle.position = Add3(event.position, Add3(
					Scale3(tangent, offsetTangent),
					Add3(Scale3(normal, offsetNormal + 0.025f), Scale3(localDepthAxis, offsetForward))));
				const float segmentSpeed = RandomRange(seed, emitter.velocityMin, emitter.velocityMax) * intensity;
				particle.velocity = beamMode
					? Add3(Scale3(forward, segmentSpeed * 0.10f), Scale3(tangent, detailWaveA * segmentSpeed * 0.04f))
					: Add3(Scale3(forward, segmentSpeed * 0.35f), Scale3(tangent, centeredT * segmentSpeed * 0.18f));
				applyCommonEmitterState(particle, emitter, seed, t);
				particle.shape = EffectParticleShape::Ribbon;
				particle.ribbonId = ribbonId;
				particle.ribbonSegmentIndex = static_cast<uint32_t>(segment);
				particle.ribbonSegmentCount = static_cast<uint32_t>(segments);
				SetWorldPlane(particle, tangent, normal);
				if (hasPreviousSegment) {
					previousSegment.ribbonNextPosition = particle.position;
					AddParticle(previousSegment);
				}
				previousSegment = particle;
				hasPreviousSegment = true;
			}
			if (hasPreviousSegment) {
				previousSegment.ribbonNextPosition = previousSegment.position;
				AddParticle(previousSegment);
			}
		}
		return;
	}
	// Non-ribbon graph emitters are submitted as one compact GPU spawn command.
	// Random direction, speed, jitter and meteor coverage placement are expanded
	// by the compute shader instead of constructing every burst particle here.
	EffectParticle particleTemplate = {};
	particleTemplate.position = event.position;
	particleTemplate.velocity = particleVelocityAxis;
	applyCommonEmitterState(particleTemplate, emitter, seed, 0.5f);
	if (emitter.shape == VfxParticleShape::MeshProxy) {
		if (emitter.meshRandomYaw) {
			particleTemplate.rotationRadians = Hash01(seed) * kTwoPi;
		}
		if (std::fabs(emitter.meshSpin) > 0.0001f) {
			particleTemplate.angularVelocity = emitter.meshSpin * (Hash01(seed) < 0.5f ? -1.0f : 1.0f);
		}
	}
	if (particleTemplate.facingMode == EffectParticleFacingMode::WorldPlane) {
		SetWorldPlane(particleTemplate, tangent, normal);
	}
	EffectParticleSpawnBatch batch = {};
	batch.particleTemplate = particleTemplate;
	batch.origin = event.position;
	batch.tangent = tangent;
	batch.normal = normal;
	batch.forward = localDepthAxis;
	batch.localOffset = {
		emitter.localOffset.x * coverageSpatialScale,
		emitter.localOffset.y + 0.025f,
		emitter.localOffset.z * coverageSpatialScale
	};
	batch.localJitter = {
		emitter.localJitter.x * coverageSpatialScale,
		emitter.localJitter.y,
		emitter.localJitter.z * coverageSpatialScale
	};
	batch.velocityMin = emitter.velocityMin * intensity;
	batch.velocityMax = emitter.velocityMax * intensity;
	batch.velocityConeRadians = event.sphericalVelocity
		? 3.14159265359f
		: (std::max)(0.0f, (std::min)(emitter.velocityConeDeg, 180.0f)) * 0.01745329252f;
	batch.coverageRadius = event.coverageRadius;
	batch.coverageInnerRatio = coverageInnerRatio;
	batch.coverageOuterRatio = coverageOuterRatio;
	batch.count = static_cast<uint32_t>(count);
	if (emitter.sourceParticle.spriteSize && emitter.shape == VfxParticleShape::TextureAtlas) {
		batch.sourceSpriteProgram=InternSourceSpriteProgram(emitter);
		if (batch.sourceSpriteProgram==UINT32_MAX) { mStats.culledParticles+=batch.count; return; }
		batch.sourceEventScale=event.scale;
		batch.particleTemplate.lifetime=emitter.lifetimeMax; // CPU pool activity window covers every possible sample.
	}
	batch.seed = seed ^ (sourceEmitterIndex * 2246822519u) ^ sourceEmitterNameHash;
	batch.sphericalVelocity = event.sphericalVelocity;
	batch.coverageScatter = coverageScatter;
	AddSpawnBatch(batch);
	seed ^= batch.seed + batch.count * 3266489917u;
}

namespace {
	// Measure the intersection of the simulation step and the emitter's active
	// lifetime. A hitch over its end must not erase the last fraction of a burst.
	constexpr float ActiveEmissionSeconds(float before, float after, float emitterEnd, float graphEnd) {
		const float end = emitterEnd < graphEnd ? emitterEnd : graphEnd;
		const float last = after < end ? after : end;
		return last > before ? last - before : 0.0f;
	}
	static_assert(ActiveEmissionSeconds(.125f, .375f, .25f, 1.0f) == .125f);
	static_assert(ActiveEmissionSeconds(0.0f, 1.0f, .5f, .25f) == .25f);
	static_assert(ActiveEmissionSeconds(.25f, .5f, .25f, 1.0f) == 0.0f);
}

void EffectsSystem::UpdateGraphInstances(float deltaTime) {
	if (mGraphInstances.empty() || deltaTime <= 0.0f) {
		return;
	}
	for (ActiveGraphInstance& instance : mGraphInstances) {
		const float previousAge = instance.age;
		instance.age += deltaTime;
		const float eventBoundsRadius = (std::max)(
			6.0f * (std::max)(0.25f, instance.event.scale),
			1.35f * (std::max)(0.0f, instance.event.coverageRadius));
		if (!ViewFrustumIntersectsSphere(mViewFrustum, instance.event.position, eventBoundsRadius)) {
			++mStats.offscreenGraphEmitterSkips;
			continue;
		}
		const size_t emitterCount = instance.graph.emitters.size();
		if (instance.spawnAccumulators.size() != emitterCount) {
			instance.spawnAccumulators.assign(emitterCount, 0.0f);
		}
		for (size_t i = 0; i < emitterCount; ++i) {
			const VfxEmitterDesc& emitter = instance.graph.emitters[i];
			if (!emitter.renderEnabled) { continue; }
			const bool looping=emitter.sourceParticle.infinite;
			const float ownerEnd=looping && std::isfinite(instance.event.sourceEmissionSeconds) && instance.event.sourceEmissionSeconds>0.0f
				? instance.event.sourceEmissionSeconds : instance.graph.duration;
			if (looping && emitter.burstCount>0 && emitter.duration>0.0f && previousAge<ownerEnd) {
				// t=0 was handled by SpawnGraphEvent; the exclusive owner end cannot start a new loop.
				const float until=(std::min)(instance.age,std::nextafter(ownerEnd,0.f));
				const double loops=std::floor(until/emitter.duration)-std::floor(previousAge/emitter.duration);
				if (loops>0) {
					const int count=static_cast<int>((std::min)(loops*emitter.burstCount,static_cast<double>(kEffectGraphBurstParticlesPerEmitter)));
					RouteEmitterParticles(instance.event,emitter,i,count,instance.seed);
				}
			}
			const float activeSeconds = ActiveEmissionSeconds(previousAge, instance.age, looping?ownerEnd:emitter.duration, ownerEnd);
			const float threshold=emitter.sourceParticle.emission?0.f:0.01f;
			if (emitter.spawnRate <= threshold || emitter.duration <= threshold || activeSeconds <= 0.0f) {
				continue;
			}
			float& accumulator = instance.spawnAccumulators[i];
			accumulator += emitter.spawnRate * (emitter.sourceParticle.emission || instance.event.type == EffectEventType::AuthoredGraphPreview ? 1.0f : EffectsCountScale()) * activeSeconds;
			const int spawnCount = (std::max)(0, (std::min)(
				static_cast<int>(std::floor(accumulator)),
				kEffectGraphContinuousParticlesPerEmitterFrame));
			if (spawnCount <= 0) {
				continue;
			}
			accumulator -= static_cast<float>(spawnCount);
			RouteEmitterParticles(instance.event, emitter, i, spawnCount, instance.seed);
			mStats.graphContinuousSpawns += static_cast<size_t>(spawnCount);
		}
	}
	mGraphInstances.erase(
		std::remove_if(mGraphInstances.begin(), mGraphInstances.end(), [](const ActiveGraphInstance& instance) {
			return instance.age >= instance.ownerEnd;
		}),
		mGraphInstances.end());
}

void EffectsSystem::SpawnHitImpact(const EffectEvent& event, bool heavy, bool death) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float gravityScale = preset.loaded ? preset.gravityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float aspectScale = preset.loaded ? preset.aspectScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const int count = preset.count > 0 ? preset.count : (death ? 42 : (heavy ? 28 : 16));
	const float intensity = (std::max)(0.25f, event.intensity);
	const XMFLOAT3 normal = Normalize3Or(event.normal, Normalize3Or(event.direction, { 0.0f, 1.0f, 0.0f }));
	const XMFLOAT3 forward = Normalize3Or(event.direction, normal);
	XMFLOAT3 tangent = {};
	XMFLOAT3 bitangent = {};
	BuildBasisFromNormal(normal, tangent, bitangent);
	uint32_t seed = 2166136261u ^ (event.ownerEntityId * 16777619u) ^ (event.targetEntityId * 40503u);

	// Fallback impacts deliberately contain no flash card or ring. The readable
	// contact shape comes from a dense cluster of velocity-aligned spark cutouts.
	const XMFLOAT4 fallbackSparkColor = death
		? XMFLOAT4{ 0.48f, 0.72f, 1.0f, 0.70f }
		: (heavy ? XMFLOAT4{ 1.0f, 0.30f, 0.08f, 0.72f } : XMFLOAT4{ 1.0f, 0.84f, 0.34f, 0.62f });

	const int spokeCount = death ? 5 : (heavy ? 4 : 2);
	for (int spoke = 0; spoke < spokeCount; ++spoke) {
		const float phase = (static_cast<float>(spoke) / static_cast<float>(spokeCount)) * kTwoPi + Hash01(seed) * 0.35f;
		const XMFLOAT3 lateral = Add3(Scale3(tangent, std::cos(phase)), Scale3(bitangent, std::sin(phase)));
		const XMFLOAT3 spokeDir = event.sphericalVelocity
			? RandomDirectionInCone(seed, { 0.0f, 1.0f, 0.0f }, 3.14159265359f)
			: Normalize3Or(Add3(Scale3(forward, 0.54f), Scale3(lateral, 0.62f)), forward);
		EffectParticle spokeParticle = {};
		spokeParticle.position = Add3(event.position, Scale3(spokeDir, 0.06f + Hash01(seed) * 0.05f));
		spokeParticle.velocity = Scale3(spokeDir, (4.4f + Hash01(seed) * 4.2f) * intensity * velocityScale);
		spokeParticle.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, Hash01(seed)) : fallbackSparkColor, alphaScale * (heavy ? 1.00f : 0.86f));
		spokeParticle.lifetime = (heavy ? 0.080f : 0.058f) * (0.78f + Hash01(seed) * 0.42f) * lifetimeScale;
		spokeParticle.startSize = (heavy ? 0.023f : 0.017f) * event.scale * sizeScale;
		spokeParticle.endSize = spokeParticle.startSize * 0.04f;
		spokeParticle.aspectRatio = (death ? 13.0f : (heavy ? 11.5f : 9.5f)) * aspectScale;
		spokeParticle.rotationRadians = phase;
		spokeParticle.angularVelocity = (Hash01(seed) - 0.5f) * 3.0f;
		spokeParticle.gravity = -2.8f * gravityScale;
		spokeParticle.damping = 12.0f * dampingScale;
		spokeParticle.bloomBoost = (heavy ? 3.10f : 2.45f) * bloomScale;
		spokeParticle.softness = 0.22f;
		spokeParticle.shape = EffectParticleShape::Spark;
		spokeParticle.atlasIndex = 0;
		spokeParticle.textureSlot = kTextureSpark;
		AddParticle(spokeParticle);
	}

	if (heavy || death) {
		EffectParticle debrisMist = {};
		debrisMist.position = Add3(event.position, Scale3(normal, 0.025f));
		debrisMist.velocity = Scale3(normal, 0.45f * intensity * velocityScale);
		debrisMist.color = ScaleAlpha(death ? XMFLOAT4{ 0.35f, 0.48f, 0.72f, 0.22f } : XMFLOAT4{ 0.42f, 0.30f, 0.20f, 0.24f }, alphaScale);
		debrisMist.lifetime = (death ? 0.58f : 0.38f) * lifetimeScale;
		debrisMist.startSize = (heavy ? 0.060f : 0.072f) * event.scale * intensity * sizeScale;
		debrisMist.endSize = (death ? 0.34f : 0.27f) * event.scale * intensity * sizeScale;
		debrisMist.aspectRatio = 1.15f;
		debrisMist.rotationRadians = Hash01(seed) * kTwoPi;
		debrisMist.angularVelocity = (Hash01(seed) - 0.5f) * 1.0f;
		debrisMist.gravity = -0.25f * gravityScale;
		debrisMist.damping = 2.8f * dampingScale;
		debrisMist.bloomBoost = 0.22f * bloomScale;
		debrisMist.softness = 0.95f;
		debrisMist.shape = EffectParticleShape::Smoke;
		debrisMist.blendMode = EffectParticleBlendMode::Alpha;
		debrisMist.textureSlot = kTextureSmokeCircle;
		debrisMist.noiseTextureSlot = kTextureSand;
		AddParticle(debrisMist);
		++mStats.smokePuffs;
	}

	const int sparkleCount = count + (death ? 28 : (heavy ? 18 : 10));
	for (int i = 0; i < sparkleCount; ++i) {
		const float rnd = Hash01(seed);
		const XMFLOAT3 dir = event.sphericalVelocity
			? RandomDirectionInCone(seed, { 0.0f, 1.0f, 0.0f }, 3.14159265359f)
			: RandomHemisphere(seed, normal, death ? 1.55f : 1.20f);
		EffectParticle particle = {};
		particle.position = Add3(event.position, Scale3(dir, 0.04f * Hash01(seed)));
		const float speed = (heavy ? 7.6f : 5.8f) * (0.42f + Hash01(seed) * 1.05f) * intensity * velocityScale;
		particle.velocity = Add3(Scale3(dir, speed), { 0.0f, 0.28f + Hash01(seed) * 0.50f, 0.0f });
		if (preset.loaded) {
			particle.color = ScaleAlpha(Lerp4(preset.colorPrimary, preset.colorSecondary, rnd), alphaScale);
		}
		else if (death) {
			particle.color = { 0.55f + rnd * 0.20f, 0.72f + rnd * 0.18f, 1.00f, 0.82f };
		}
		else if (heavy) {
			particle.color = { 1.00f, 0.36f + rnd * 0.20f, 0.08f, 0.95f };
		}
		else {
			particle.color = { 1.00f, 0.72f + rnd * 0.22f, 0.16f, 0.88f };
		}
		particle.lifetime = (death ? 0.18f : (heavy ? 0.115f : 0.076f)) * (0.62f + Hash01(seed) * 0.62f) * lifetimeScale;
		particle.startSize = (heavy ? 0.024f : 0.016f) * event.scale * (0.72f + Hash01(seed) * 0.68f) * sizeScale;
		particle.endSize = particle.startSize * 0.035f;
		particle.aspectRatio = (heavy ? (9.0f + Hash01(seed) * 5.5f) : (7.5f + Hash01(seed) * 4.5f)) * aspectScale;
		particle.rotationRadians = Hash01(seed) * kTwoPi;
		particle.angularVelocity = (Hash01(seed) - 0.5f) * 10.0f;
		particle.gravity = (death ? -2.4f : -5.8f) * gravityScale;
		particle.damping = 11.5f * dampingScale;
		particle.bloomBoost = (heavy ? 3.20f : 2.55f) * bloomScale;
		particle.softness = 0.20f;
		particle.shape = EffectParticleShape::Spark;
		particle.atlasIndex = 0;
		particle.textureSlot = kTextureSpark;
		AddParticle(particle);
	}
	++mStats.hitSparks;
}

void EffectsSystem::SpawnBloodSpray(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(EffectEventType::BloodSpray);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float gravityScale = preset.loaded ? preset.gravityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float aspectScale = preset.loaded ? preset.aspectScale : 1.0f;
	const int dropletCount = preset.count > 0 ? preset.count : 13;
	const float intensity = (std::max)(0.35f, event.intensity);
	const XMFLOAT3 outDir = Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 normal = Normalize3Or(event.normal, { 0.0f, 1.0f, 0.0f });
	const XMFLOAT3 sprayAxis = Normalize3Or(Add3(Scale3(outDir, 0.82f), Scale3(normal, 0.28f)), normal);
	uint32_t seed = 2747636419u ^ (event.ownerEntityId * 2654435761u) ^ (event.targetEntityId * 374761393u);

	EffectParticle sheet = {};
	sheet.position = Add3(event.position, Scale3(sprayAxis, 0.13f));
	sheet.velocity = Scale3(sprayAxis, 2.45f * intensity * velocityScale);
	sheet.color = ScaleAlpha(preset.loaded ? preset.colorPrimary : XMFLOAT4{ 0.58f, 0.020f, 0.014f, 0.72f }, alphaScale);
	sheet.lifetime = 0.24f * lifetimeScale;
	sheet.startSize = 0.045f * event.scale * intensity * sizeScale;
	sheet.endSize = 0.0f;
	sheet.aspectRatio = 1.25f * aspectScale;
	sheet.rotationRadians = Hash01(seed) * kTwoPi;
	sheet.angularVelocity = (Hash01(seed) - 0.5f) * 3.4f;
	sheet.gravity = -2.8f * gravityScale;
	sheet.damping = 4.8f * dampingScale;
	sheet.bloomBoost = 0.0f;
	sheet.softness = preset.loaded ? preset.softness : 0.74f;
	sheet.shape = EffectParticleShape::TextureAtlas;
	sheet.textureSlot = kTextureRaindropSplash;
	sheet.atlasColumns = 1;
	sheet.atlasRows = 1;
	sheet.atlasIndex = 0;
	sheet.blendMode = EffectParticleBlendMode::Alpha;
	AddParticle(sheet);

	EffectParticle core = sheet;
	core.position = Add3(event.position, Scale3(sprayAxis, 0.035f));
	core.velocity = Scale3(sprayAxis, 1.15f * intensity * velocityScale);
	core.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 0.28f, 0.004f, 0.003f, 0.86f }, alphaScale);
	core.lifetime = 0.18f * lifetimeScale;
	core.startSize = 0.038f * event.scale * intensity * sizeScale;
	core.endSize = 0.12f * event.scale * intensity * sizeScale;
	core.aspectRatio = 1.2f;
	core.angularVelocity = 0.0f;
	core.gravity = -3.8f * gravityScale;
	core.damping = 5.2f * dampingScale;
	core.shape = EffectParticleShape::Smoke;
	core.blendMode = EffectParticleBlendMode::Alpha;
	core.textureSlot = kTextureSmokeCircle;
	core.noiseTextureSlot = kTextureMicroNoise;
	AddParticle(core);

	for (int i = 0; i < dropletCount; ++i) {
		const float rnd = Hash01(seed);
		const XMFLOAT3 dir = RandomHemisphere(seed, sprayAxis, 0.72f);
		EffectParticle drop = {};
		drop.position = Add3(event.position, Scale3(dir, 0.025f + Hash01(seed) * 0.055f));
		const float speed = (2.8f + Hash01(seed) * 6.2f) * intensity * velocityScale;
		drop.velocity = Add3(Scale3(dir, speed), { 0.0f, 0.24f + Hash01(seed) * 0.52f, 0.0f });
		drop.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, rnd) : XMFLOAT4{ 0.48f + rnd * 0.16f, 0.012f, 0.007f, 0.86f }, alphaScale);
		drop.lifetime = (0.19f + Hash01(seed) * 0.31f) * lifetimeScale;
		drop.startSize = (0.005f + Hash01(seed) * 0.006f) * event.scale * sizeScale;
		drop.endSize = 0.0f;
		drop.aspectRatio = (7.2f + Hash01(seed) * 4.0f) * aspectScale;
		drop.rotationRadians = Hash01(seed) * kTwoPi;
		drop.angularVelocity = (Hash01(seed) - 0.5f) * 6.5f;
		drop.gravity = -8.8f * gravityScale;
		drop.damping = 2.2f * dampingScale;
		drop.bloomBoost = 0.0f;
		drop.softness = preset.loaded ? preset.softness : 0.74f;
		drop.shape = EffectParticleShape::Spark;
		drop.textureSlot = kTextureSpark;
		drop.atlasIndex = 0;
		drop.blendMode = EffectParticleBlendMode::Alpha;
		AddParticle(drop);
	}

	++mStats.bloodSprays;
}

void EffectsSystem::SpawnDeathBloodPool(const EffectEvent& event) {
	const float scale = (std::max)(0.55f, event.scale);
	uint32_t seed = 2246822519u ^
		(event.ownerEntityId * 3266489917u) ^
		(event.targetEntityId * 668265263u);
	const int stainCount = 6 + static_cast<int>(seed & 1u);
	for (int i = 0; i < stainCount; ++i) {
		const float angle = Hash01(seed) * kTwoPi;
		const float radialT = i == 0 ? 0.0f : std::pow(Hash01(seed), 0.68f);
		const float radius = radialT * (0.34f + Hash01(seed) * 0.28f) * scale;
		const float size = (i == 0
			? 0.42f + Hash01(seed) * 0.10f
			: 0.13f + Hash01(seed) * 0.19f) * scale;

		EffectParticle stain = {};
		stain.position = Add3(event.position, {
			std::cos(angle) * radius,
			0.012f + static_cast<float>(i) * 0.0007f,
			std::sin(angle) * radius
		});
		stain.velocity = { 0.0f, 0.0f, 0.0f };
		stain.lifetime = 18.0f + Hash01(seed) * 10.0f;
		stain.useColorOverLife = true;
		stain.colorMidTime = 0.82f;
		stain.colorStart = { 0.30f, 0.006f, 0.004f, 0.30f };
		stain.colorMid = { 0.20f, 0.003f, 0.002f, 0.34f };
		stain.colorEnd = { 0.07f, 0.001f, 0.001f, 0.0f };
		stain.color = stain.colorStart;
		stain.useSizeOverLife = true;
		stain.sizeMidTime = 0.08f;
		stain.startSize = size * 0.72f;
		stain.midSize = size;
		stain.endSize = size * 1.03f;
		stain.aspectRatio = 0.68f + Hash01(seed) * 1.02f;
		stain.rotationRadians = Hash01(seed) * kTwoPi;
		stain.angularVelocity = 0.0f;
		stain.gravity = 0.0f;
		stain.damping = 0.0f;
		stain.bloomBoost = 0.0f;
		stain.softness = 0.88f;
		stain.depthFade = 0.025f;
		stain.shape = EffectParticleShape::TextureAtlas;
		stain.textureSlot = kTextureRaindropSplash;
		stain.atlasColumns = 1;
		stain.atlasRows = 1;
		stain.atlasIndex = 0;
		stain.blendMode = EffectParticleBlendMode::Alpha;
		stain.densityCopies = 1u;
		stain.priority = 0u;
		SetWorldPlane(stain, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
		AddParticle(stain);
	}
}

void EffectsSystem::SpawnDodgeDust(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float gravityScale = preset.loaded ? preset.gravityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float aspectScale = preset.loaded ? preset.aspectScale : 1.0f;
	const int count = preset.count > 0 ? preset.count : static_cast<int>(6 + 4 * (std::max)(0.5f, event.intensity));
	const XMFLOAT3 backward = Scale3(Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f }), -1.0f);
	const XMFLOAT3 sideAxis = Normalize3Or({ backward.z, 0.0f, -backward.x }, { 1.0f, 0.0f, 0.0f });
	uint32_t seed = 1469598103u ^ (event.ownerEntityId * 109951u);
	for (int i = 0; i < count; ++i) {
		const XMFLOAT3 dir = RandomHemisphere(seed, { backward.x, 0.25f, backward.z }, 1.25f);
		EffectParticle particle = {};
		particle.position = Add3(event.position, { (Hash01(seed) - 0.5f) * 0.35f, -0.45f + Hash01(seed) * 0.18f, (Hash01(seed) - 0.5f) * 0.35f });
		particle.velocity = Scale3(dir, (0.85f + Hash01(seed) * 1.35f) * velocityScale);
		particle.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, Hash01(seed)) : XMFLOAT4{ 0.54f, 0.48f, 0.36f, 0.28f }, alphaScale * 0.72f);
		particle.lifetime = (0.22f + Hash01(seed) * 0.20f) * lifetimeScale;
		particle.startSize = (0.16f + Hash01(seed) * 0.13f) * event.scale * sizeScale;
		particle.endSize = particle.startSize * 2.05f;
		particle.aspectRatio = (1.00f + Hash01(seed) * 0.55f) * aspectScale;
		particle.rotationRadians = Hash01(seed) * kTwoPi;
		particle.angularVelocity = (Hash01(seed) - 0.5f) * 2.2f;
		particle.gravity = -0.12f * gravityScale;
		particle.damping = 3.4f * dampingScale;
		particle.bloomBoost = 0.15f * bloomScale;
		particle.softness = preset.loaded ? (std::max)(0.82f, preset.softness * 0.80f) : 0.95f;
		particle.shape = EffectParticleShape::Smoke;
		particle.atlasIndex = kAtlasSmoke01;
		particle.blendMode = EffectParticleBlendMode::Alpha;
		particle.textureSlot = kTextureSmokeCircle;
		particle.noiseTextureSlot = kTextureSand;
		AddParticle(particle);
	}

	for (int i = 0; i < 3; ++i) {
		const float side = static_cast<float>(i - 1);
		EffectParticle wake = {};
		wake.position = Add3(Add3(event.position, Scale3(sideAxis, side * 0.14f * event.scale)), { 0.0f, -0.44f * event.scale, 0.0f });
		wake.velocity = Add3(Scale3(backward, (0.95f + 0.22f * static_cast<float>(i)) * velocityScale), Scale3(sideAxis, side * 0.12f));
		wake.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, 0.35f) : XMFLOAT4{ 0.54f, 0.47f, 0.34f, 0.24f }, alphaScale * 0.62f);
		wake.lifetime = (0.18f + 0.04f * static_cast<float>(i)) * lifetimeScale;
		wake.startSize = (0.055f + 0.018f * static_cast<float>(i)) * event.scale * sizeScale;
		wake.endSize = 0.01f;
		wake.aspectRatio = (5.0f + 0.8f * static_cast<float>(i)) * aspectScale;
		wake.rotationRadians = std::atan2(backward.z, backward.x) + (side * 0.08f);
		wake.angularVelocity = 0.0f;
		wake.gravity = -0.05f * gravityScale;
		wake.damping = 5.5f * dampingScale;
		wake.bloomBoost = 0.0f;
		wake.softness = 0.84f;
		wake.shape = EffectParticleShape::Spark;
		wake.textureSlot = kTextureSpark;
		wake.atlasIndex = 0;
		wake.blendMode = EffectParticleBlendMode::Alpha;
		SetWorldPlane(wake, sideAxis, backward);
		AddParticle(wake);
	}
	++mStats.dodgeDust;
	mStats.smokePuffs += static_cast<size_t>(count);
}

void EffectsSystem::SpawnRouteGuidePulse(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float ringScale = preset.loaded ? preset.ringScale : 1.0f;
	EffectParticle beacon = {};
	beacon.position = Add3(event.position, { 0.0f, 1.15f, 0.0f });
	beacon.velocity = { 0.0f, 0.10f, 0.0f };
	beacon.color = ScaleAlpha(preset.loaded ? preset.colorPrimary : event.color, alphaScale);
	beacon.color.w = (std::max)(0.15f, beacon.color.w);
	beacon.lifetime = (std::max)(0.18f, event.lifetime) * lifetimeScale;
	beacon.startSize = 0.55f * event.scale * sizeScale;
	beacon.endSize = 1.65f * event.scale * sizeScale;
	beacon.gravity = 0.0f;
	beacon.damping = 0.0f;
	beacon.bloomBoost = 1.25f * bloomScale;
	beacon.shape = EffectParticleShape::TextureAtlas;
	beacon.atlasIndex = kAtlasStar05;
	AddParticle(beacon);

	EffectParticle floor = beacon;
	floor.position = Add3(event.position, { 0.0f, 0.12f, 0.0f });
	floor.color = ScaleAlpha(preset.loaded ? preset.colorRing : floor.color, alphaScale * 0.55f);
	floor.startSize = 1.10f * event.scale * sizeScale;
	floor.endSize = 2.30f * event.scale * sizeScale * ringScale;
	floor.bloomBoost = 0.85f * bloomScale;
	floor.shape = EffectParticleShape::TextureAtlas;
	floor.atlasIndex = kAtlasCircle01;
	floor.softness = preset.loaded ? preset.softness : 0.75f;
	SetWorldPlane(floor, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
	AddParticle(floor);

	for (int i = 0; i < 3; ++i) {
		const float t = static_cast<float>(i) / 2.0f;
		EffectParticle chevron = {};
		chevron.position = Add3(event.position, { 0.0f, 0.45f + t * 0.65f, 0.0f });
		chevron.velocity = { 0.0f, 0.18f + t * 0.08f, 0.0f };
		chevron.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, t) : XMFLOAT4{ 0.20f, 0.85f, 1.0f, 0.34f }, alphaScale * (0.70f - t * 0.12f));
		chevron.lifetime = (0.22f + t * 0.06f) * lifetimeScale;
		chevron.startSize = (0.12f + t * 0.04f) * event.scale * sizeScale;
		chevron.endSize = chevron.startSize * 0.25f;
		chevron.aspectRatio = 3.4f;
		chevron.rotationRadians = -1.5708f;
		chevron.angularVelocity = 0.0f;
		chevron.gravity = 0.0f;
		chevron.damping = 0.0f;
		chevron.bloomBoost = 0.92f * bloomScale;
		chevron.shape = EffectParticleShape::TextureAtlas;
		chevron.atlasIndex = kAtlasTrace03;
		AddParticle(chevron);
	}
	++mStats.shockwaves;
	++mStats.routeGuidePulses;
}

void EffectsSystem::SpawnAttackTrail(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float aspectScale = preset.loaded ? preset.aspectScale : 1.0f;
	const XMFLOAT3 forward = Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 side = Normalize3Or({ forward.z, 0.0f, -forward.x }, { 1.0f, 0.0f, 0.0f });
	const int count = (std::max)(9, preset.count > 0 ? preset.count : 11);
	uint32_t seed = 889523592u ^ (event.ownerEntityId * 334214467u);

	EffectParticle distortionWake = {};
	distortionWake.position = Add3(event.position, Add3(Scale3(forward, 0.72f * event.scale), { 0.0f, 0.58f * event.scale, 0.0f }));
	distortionWake.velocity = Scale3(forward, 0.45f * velocityScale);
	distortionWake.color = { 0.62f, 0.78f, 1.0f, 0.10f };
	distortionWake.lifetime = 0.26f * lifetimeScale;
	distortionWake.startSize = 0.46f * event.scale * sizeScale;
	distortionWake.endSize = 1.22f * event.scale * sizeScale;
	distortionWake.aspectRatio = 2.35f * aspectScale;
	distortionWake.rotationRadians = -0.25f;
	distortionWake.gravity = 0.0f;
	distortionWake.damping = 2.8f * dampingScale;
	distortionWake.bloomBoost = 0.22f * bloomScale;
	distortionWake.softness = 1.35f;
	distortionWake.shape = EffectParticleShape::Smoke;
	distortionWake.blendMode = EffectParticleBlendMode::Alpha;
	distortionWake.distortionStrength = 0.18f;
	distortionWake.useDistortionOverLife = true;
	distortionWake.distortionStart = 0.02f;
	distortionWake.distortionMid = 0.26f;
	distortionWake.distortionEnd = 0.0f;
	distortionWake.distortionMidTime = 0.36f;
	SetWorldPlane(distortionWake, side, { 0.0f, 1.0f, 0.0f });
	AddParticle(distortionWake);

	for (int i = 0; i < count; ++i) {
		const float denom = static_cast<float>((std::max)(1, count - 1));
		const float t = static_cast<float>(i) / denom;
		const float arcPhase = std::sin(t * 3.14159f);
		const float arc = (t - 0.5f) * 1.55f;
		const float height = 0.22f + arcPhase * 0.46f;
		const float forwardOffset = 0.30f + t * 0.82f;
		EffectParticle particle = {};
		particle.position = Add3(event.position, Add3(Scale3(forward, forwardOffset), Add3(Scale3(side, arc * event.scale), { 0.0f, height * event.scale, 0.0f })));
		particle.velocity = Add3(Scale3(forward, (0.40f + t * 0.45f) * velocityScale), Scale3(side, arc * 0.22f * velocityScale));
		XMFLOAT4 trailColor = preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, t) : event.color;
		trailColor.w = (std::max)(trailColor.w, 0.62f);
		particle.color = ScaleAlpha(trailColor, alphaScale * (0.52f + 0.24f * arcPhase));
		particle.lifetime = (0.16f + 0.075f * (1.0f - t)) * lifetimeScale;
		particle.startSize = (0.150f + 0.060f * arcPhase) * event.scale * sizeScale;
		particle.endSize = 0.014f * event.scale * sizeScale;
		particle.aspectRatio = (4.5f + 2.0f * arcPhase) * aspectScale;
		particle.rotationRadians = -0.70f + t * 1.40f;
		particle.angularVelocity = 0.4f - t * 0.8f;
		particle.gravity = 0.0f;
		particle.damping = 6.0f * dampingScale;
		particle.bloomBoost = 1.65f * bloomScale;
		particle.softness = preset.loaded ? (std::max)(0.85f, preset.softness) : 0.92f;
		particle.shape = EffectParticleShape::Slash;
		particle.atlasIndex = 0;
		SetWorldPlane(particle, side, { 0.0f, 1.0f, 0.0f });
		AddParticle(particle);
	}

	EffectParticle leadingEdge = {};
	leadingEdge.position = Add3(event.position, Add3(Scale3(forward, 1.06f), { 0.0f, 0.44f * event.scale, 0.0f }));
	leadingEdge.velocity = Scale3(forward, 1.20f * velocityScale);
	XMFLOAT4 leadingColor = preset.loaded ? preset.colorSecondary : XMFLOAT4{ 1.0f, 0.90f, 0.55f, 0.76f };
	leadingColor.w = (std::max)(leadingColor.w, 0.78f);
	leadingEdge.color = ScaleAlpha(leadingColor, alphaScale * 0.95f);
	leadingEdge.lifetime = 0.145f * lifetimeScale;
	leadingEdge.startSize = 0.075f * event.scale * sizeScale;
	leadingEdge.endSize = 0.010f * event.scale * sizeScale;
	leadingEdge.aspectRatio = 11.2f * aspectScale;
	leadingEdge.rotationRadians = -0.18f;
	leadingEdge.angularVelocity = 0.0f;
	leadingEdge.gravity = 0.0f;
	leadingEdge.damping = 6.0f * dampingScale;
	leadingEdge.bloomBoost = 1.95f * bloomScale;
	leadingEdge.shape = EffectParticleShape::TextureAtlas;
	leadingEdge.atlasIndex = kAtlasTrace03;
	SetWorldPlane(leadingEdge, side, { 0.0f, 1.0f, 0.0f });
	AddParticle(leadingEdge);

	for (int i = 0; i < 7; ++i) {
		const float t = static_cast<float>(i) / 6.0f;
		EffectParticle inner = {};
		const float arcPhase = std::sin(t * 3.14159f);
		inner.position = Add3(event.position, Add3(Scale3(forward, 0.36f + t * 0.62f), Add3(Scale3(side, (t - 0.5f) * 0.92f * event.scale), { 0.0f, (0.24f + arcPhase * 0.30f) * event.scale, 0.0f })));
		inner.velocity = Scale3(forward, (0.72f + t * 0.48f) * velocityScale);
		XMFLOAT4 innerColor = preset.loaded ? preset.colorSecondary : XMFLOAT4{ 0.78f, 0.92f, 1.0f, 0.74f };
		innerColor.w = (std::max)(innerColor.w, 0.78f);
		inner.color = ScaleAlpha(innerColor, alphaScale * (0.82f + 0.16f * arcPhase));
		inner.lifetime = (0.115f + t * 0.045f) * lifetimeScale;
		inner.startSize = 0.050f * event.scale * sizeScale;
		inner.endSize = 0.004f * event.scale * sizeScale;
		inner.aspectRatio = 7.2f * aspectScale;
		inner.rotationRadians = -0.52f + t * 1.04f;
		inner.angularVelocity = 0.0f;
		inner.gravity = 0.0f;
		inner.damping = 6.0f * dampingScale;
		inner.bloomBoost = 1.85f * bloomScale;
		inner.shape = EffectParticleShape::Spark;
		SetWorldPlane(inner, side, { 0.0f, 1.0f, 0.0f });
		AddParticle(inner);
	}

	for (int i = 0; i < 4; ++i) {
		EffectParticle ember = {};
		const float side = (Hash01(seed) - 0.5f) * 0.36f;
		ember.position = Add3(event.position, Add3(Scale3(forward, 0.40f + Hash01(seed) * 0.55f), { side, 0.02f + Hash01(seed) * 0.16f, 0.0f }));
		ember.velocity = Add3(Scale3(forward, (1.4f + Hash01(seed) * 2.1f) * velocityScale), { side * 1.4f, 0.20f + Hash01(seed) * 0.50f, 0.0f });
		ember.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 1.0f, 0.76f, 0.26f, 0.76f }, alphaScale * 0.78f);
		ember.lifetime = (0.10f + Hash01(seed) * 0.12f) * lifetimeScale;
		ember.startSize = (0.028f + Hash01(seed) * 0.024f) * event.scale * sizeScale;
		ember.endSize = 0.004f;
		ember.aspectRatio = (3.4f + Hash01(seed) * 2.0f) * aspectScale;
		ember.rotationRadians = Hash01(seed) * kTwoPi;
		ember.angularVelocity = (Hash01(seed) - 0.5f) * 8.0f;
		ember.gravity = -2.8f;
		ember.damping = 5.5f * dampingScale;
		ember.bloomBoost = 1.15f * bloomScale;
		ember.shape = EffectParticleShape::TextureAtlas;
		ember.atlasIndex = kAtlasSpark03;
		AddParticle(ember);
	}
	++mStats.attackTrails;
	++mStats.slashBursts;
}

void EffectsSystem::SpawnArrowTrail(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float aspectScale = preset.loaded ? preset.aspectScale : 1.0f;
	const float intensity = (std::max)(0.35f, event.intensity);
	const float scale = (std::max)(0.40f, event.scale);
	const XMFLOAT3 forward = Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 side = Normalize3Or({ forward.z, 0.0f, -forward.x }, { 1.0f, 0.0f, 0.0f });
	const XMFLOAT3 up = Normalize3Or(Cross3(side, forward), { 0.0f, 1.0f, 0.0f });
	uint32_t seed = 245093287u ^ (event.ownerEntityId * 2654435761u) ^ (event.targetEntityId * 2246822519u);

	for (int i = 0; i < 3; ++i) {
		const float t = static_cast<float>(i) / 2.0f;
		const float jitterSide = (Hash01(seed) - 0.5f) * 0.040f * scale;
		const float jitterUp = (Hash01(seed) - 0.5f) * 0.026f * scale;
		EffectParticle streak = {};
		streak.position = Add3(
			event.position,
			Add3(Scale3(forward, -(0.16f + t * 0.30f) * scale),
				Add3(Scale3(side, jitterSide), Scale3(up, jitterUp))));
		streak.velocity = Scale3(forward, (0.75f + t * 0.25f) * velocityScale);
		XMFLOAT4 color = preset.loaded
			? Lerp4(preset.colorPrimary, preset.colorSecondary, t)
			: XMFLOAT4{ 1.0f, 0.88f, 0.44f, 0.78f };
		color.w = (std::max)(color.w, 0.66f);
		streak.color = ScaleAlpha(color, alphaScale * (0.80f - t * 0.18f));
		streak.lifetime = (0.090f + t * 0.055f) * lifetimeScale;
		streak.startSize = (0.020f + t * 0.012f) * scale * sizeScale;
		streak.endSize = 0.003f * scale * sizeScale;
		streak.aspectRatio = (20.0f + t * 8.0f) * aspectScale;
		streak.rotationRadians = 0.0f;
		streak.angularVelocity = 0.0f;
		streak.gravity = 0.0f;
		streak.damping = 3.5f * dampingScale;
		streak.bloomBoost = (2.0f + intensity * 0.22f) * bloomScale;
		streak.shape = EffectParticleShape::Spark;
		SetWorldPlane(streak, forward, up);
		AddParticle(streak);
	}

	EffectParticle core = {};
	core.position = Add3(event.position, Scale3(forward, 0.06f * scale));
	core.velocity = Scale3(forward, 2.8f * velocityScale);
	core.color = ScaleAlpha(
		preset.loaded ? preset.colorSecondary : XMFLOAT4{ 1.0f, 0.98f, 0.72f, 0.92f },
		alphaScale);
	core.lifetime = 0.070f * lifetimeScale;
	core.startSize = 0.018f * scale * sizeScale;
	core.endSize = 0.002f * scale * sizeScale;
	core.aspectRatio = 32.0f * aspectScale;
	core.gravity = 0.0f;
	core.damping = 2.2f * dampingScale;
	core.bloomBoost = 2.8f * bloomScale;
	core.shape = EffectParticleShape::Spark;
	SetWorldPlane(core, forward, up);
	AddParticle(core);

	if (Hash01(seed) > 0.42f) {
		EffectParticle mote = {};
		mote.position = Add3(event.position, Add3(Scale3(forward, -0.34f * scale), Scale3(side, (Hash01(seed) - 0.5f) * 0.10f * scale)));
		mote.velocity = Add3(Scale3(forward, 0.35f * velocityScale), Scale3(up, (Hash01(seed) - 0.5f) * 0.24f));
		mote.color = ScaleAlpha(XMFLOAT4{ 0.96f, 0.78f, 0.34f, 0.34f }, alphaScale);
		mote.lifetime = 0.14f * lifetimeScale;
		mote.startSize = 0.014f * scale * sizeScale;
		mote.endSize = 0.002f;
		mote.aspectRatio = 3.4f * aspectScale;
		mote.gravity = -0.15f;
		mote.damping = 3.8f * dampingScale;
		mote.bloomBoost = 1.25f * bloomScale;
		mote.shape = EffectParticleShape::TextureAtlas;
		mote.atlasIndex = kAtlasSpark03;
		AddParticle(mote);
	}

	++mStats.attackTrails;
}

void EffectsSystem::SpawnArrowImpact(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float intensity = (std::max)(0.35f, event.intensity);
	const float scale = (std::max)(0.45f, event.scale);
	const XMFLOAT3 forward = Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 normal = Normalize3Or(event.normal, Scale3(forward, -1.0f));
	const XMFLOAT3 tangent = Normalize3Or({ normal.z, 0.0f, -normal.x }, { 1.0f, 0.0f, 0.0f });
	const XMFLOAT3 bitangent = Normalize3Or(Cross3(normal, tangent), { 0.0f, 1.0f, 0.0f });
	uint32_t seed = 91383791u ^ (event.ownerEntityId * 334214467u) ^ (event.targetEntityId * 668265263u);

	EffectParticle flash = {};
	flash.position = Add3(event.position, Scale3(normal, 0.035f * scale));
	flash.velocity = Scale3(normal, 0.18f * velocityScale);
	flash.color = ScaleAlpha(
		preset.loaded ? preset.colorPrimary : XMFLOAT4{ 1.0f, 0.82f, 0.28f, 0.74f },
		alphaScale);
	flash.lifetime = 0.105f * lifetimeScale;
	flash.startSize = 0.014f * scale * intensity * sizeScale;
	flash.endSize = 0.0f;
	flash.aspectRatio = 9.5f;
	flash.gravity = 0.0f;
	flash.damping = 5.0f * dampingScale;
	flash.bloomBoost = 2.4f * bloomScale;
	flash.shape = EffectParticleShape::Spark;
	flash.textureSlot = kTextureSpark;
	flash.atlasIndex = 0;
	AddParticle(flash);

	for (int i = 0; i < 8; ++i) {
		const float phase = (static_cast<float>(i) / 8.0f) * kTwoPi + Hash01(seed) * 0.55f;
		const XMFLOAT3 spread = Add3(
			Scale3(tangent, std::cos(phase) * (0.55f + Hash01(seed) * 0.45f)),
			Scale3(bitangent, std::sin(phase) * (0.38f + Hash01(seed) * 0.36f)));
		const XMFLOAT3 sparkDir = Normalize3Or(Add3(Scale3(normal, 0.62f + Hash01(seed) * 0.30f), spread), normal);
		EffectParticle spark = {};
		spark.position = Add3(event.position, Scale3(normal, 0.045f * scale));
		spark.velocity = Scale3(sparkDir, (2.2f + Hash01(seed) * 4.6f) * velocityScale * intensity);
		XMFLOAT4 sparkColor = preset.loaded
			? Lerp4(preset.colorPrimary, preset.colorSecondary, Hash01(seed))
			: XMFLOAT4{ 1.0f, 0.70f + Hash01(seed) * 0.20f, 0.20f, 0.86f };
		spark.color = ScaleAlpha(sparkColor, alphaScale * (0.70f + Hash01(seed) * 0.25f));
		spark.lifetime = (0.075f + Hash01(seed) * 0.115f) * lifetimeScale;
		spark.startSize = (0.017f + Hash01(seed) * 0.014f) * scale * sizeScale;
		spark.endSize = 0.003f * scale * sizeScale;
		spark.aspectRatio = 8.5f + Hash01(seed) * 5.5f;
		spark.rotationRadians = Hash01(seed) * kTwoPi;
		spark.angularVelocity = 0.0f;
		spark.gravity = -1.8f;
		spark.damping = 4.8f * dampingScale;
		spark.bloomBoost = 2.0f * bloomScale;
		spark.shape = EffectParticleShape::Spark;
		spark.textureSlot = kTextureSpark;
		SetWorldPlane(spark, sparkDir, bitangent);
		AddParticle(spark);
	}

	if (intensity > 0.7f) {
		EffectParticle dust = {};
		dust.position = Add3(event.position, Scale3(normal, 0.030f * scale));
		dust.velocity = Add3(Scale3(normal, 0.28f * velocityScale), { 0.0f, 0.16f * velocityScale, 0.0f });
		dust.color = ScaleAlpha(XMFLOAT4{ 0.36f, 0.29f, 0.20f, 0.20f }, alphaScale);
		dust.lifetime = 0.26f * lifetimeScale;
		dust.startSize = 0.050f * scale * sizeScale;
		dust.endSize = 0.25f * scale * sizeScale;
		dust.aspectRatio = 1.25f;
		dust.gravity = 0.0f;
		dust.damping = 3.0f * dampingScale;
		dust.bloomBoost = 0.10f;
		dust.softness = 1.30f;
		dust.shape = EffectParticleShape::Smoke;
		dust.blendMode = EffectParticleBlendMode::Alpha;
		dust.textureSlot = kTextureSmokeCircle;
		dust.noiseTextureSlot = kTextureSand;
		AddParticle(dust);
		++mStats.smokePuffs;
	}

	++mStats.shockwaves;
}

void EffectsSystem::SpawnHealBurst(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float ringScale = preset.loaded ? preset.ringScale : 1.0f;
	const int count = (std::max)(12, preset.count > 0 ? preset.count : 28);
	const float intensity = (std::max)(0.35f, event.intensity);
	uint32_t seed = 19349663u ^ (event.ownerEntityId * 83492791u);

	EffectParticle groundRing = {};
	groundRing.position = Add3(event.position, { 0.0f, 0.10f * event.scale, 0.0f });
	groundRing.color = ScaleAlpha(preset.loaded ? preset.colorRing : XMFLOAT4{ 0.42f, 1.0f, 0.54f, 0.34f }, alphaScale);
	groundRing.lifetime = 0.72f * lifetimeScale;
	groundRing.startSize = 0.55f * event.scale * sizeScale;
	groundRing.endSize = 1.90f * event.scale * sizeScale * ringScale;
	groundRing.bloomBoost = 0.95f * bloomScale;
	groundRing.softness = preset.loaded ? preset.softness : 0.82f;
	groundRing.shape = EffectParticleShape::TextureAtlas;
	groundRing.atlasIndex = kAtlasCircle01;
	SetWorldPlane(groundRing, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
	AddParticle(groundRing);
	++mStats.shockwaves;

	EffectParticle aura = {};
	aura.position = Add3(event.position, { 0.0f, 0.95f * event.scale, 0.0f });
	aura.velocity = { 0.0f, 0.20f * velocityScale, 0.0f };
	aura.color = ScaleAlpha(preset.loaded ? preset.colorPrimary : XMFLOAT4{ 0.36f, 1.0f, 0.66f, 0.24f }, alphaScale * 0.72f);
	aura.lifetime = 0.58f * lifetimeScale;
	aura.startSize = 0.45f * event.scale * sizeScale;
	aura.endSize = 1.25f * event.scale * sizeScale;
	aura.aspectRatio = 0.85f;
	aura.gravity = 0.0f;
	aura.damping = 1.0f * dampingScale;
	aura.bloomBoost = 0.65f * bloomScale;
	aura.softness = 1.25f;
	aura.shape = EffectParticleShape::Smoke;
	aura.blendMode = EffectParticleBlendMode::Alpha;
	AddParticle(aura);
	++mStats.smokePuffs;

	for (int i = 0; i < count; ++i) {
		const float t = static_cast<float>(i) / static_cast<float>((std::max)(1, count - 1));
		const float phase = t * kTwoPi * 2.2f + Hash01(seed) * 0.65f;
		const float radius = (0.22f + Hash01(seed) * 0.42f) * event.scale;
		EffectParticle mote = {};
		mote.position = Add3(event.position, { std::cos(phase) * radius, (0.18f + Hash01(seed) * 0.65f) * event.scale, std::sin(phase) * radius });
		mote.velocity = { std::cos(phase + 0.85f) * 0.22f * velocityScale, (1.35f + Hash01(seed) * 1.55f) * velocityScale, std::sin(phase + 0.85f) * 0.22f * velocityScale };
		mote.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, Hash01(seed)) : XMFLOAT4{ 0.58f, 1.0f, 0.62f + Hash01(seed) * 0.22f, 0.78f }, alphaScale);
		mote.lifetime = (0.46f + Hash01(seed) * 0.54f) * lifetimeScale;
		mote.startSize = (0.035f + Hash01(seed) * 0.040f) * event.scale * sizeScale * intensity;
		mote.endSize = mote.startSize * 0.12f;
		mote.aspectRatio = 1.2f + Hash01(seed) * 1.4f;
		mote.rotationRadians = Hash01(seed) * kTwoPi;
		mote.angularVelocity = (Hash01(seed) - 0.5f) * 4.0f;
		mote.gravity = -0.45f;
		mote.damping = 1.6f * dampingScale;
		mote.bloomBoost = (1.10f + Hash01(seed) * 0.65f) * bloomScale;
		mote.shape = Hash01(seed) > 0.45f ? EffectParticleShape::TextureAtlas : EffectParticleShape::SoftDisc;
		mote.atlasIndex = kAtlasStar05;
		AddParticle(mote);
	}

	for (int i = 0; i < 5; ++i) {
		EffectParticle ribbon = {};
		const float phase = (static_cast<float>(i) / 5.0f) * kTwoPi;
		ribbon.position = Add3(event.position, { std::cos(phase) * 0.36f * event.scale, (0.52f + i * 0.18f) * event.scale, std::sin(phase) * 0.36f * event.scale });
		ribbon.velocity = { std::cos(phase + 1.1f) * 0.18f, 0.78f * velocityScale, std::sin(phase + 1.1f) * 0.18f };
		ribbon.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 0.82f, 1.0f, 0.58f, 0.38f }, alphaScale * 0.78f);
		ribbon.lifetime = (0.32f + i * 0.035f) * lifetimeScale;
		ribbon.startSize = 0.050f * event.scale * sizeScale;
		ribbon.endSize = 0.010f;
		ribbon.aspectRatio = 5.2f;
		ribbon.rotationRadians = phase + 1.5708f;
		ribbon.gravity = 0.0f;
		ribbon.damping = 2.6f * dampingScale;
		ribbon.bloomBoost = 1.0f * bloomScale;
		ribbon.shape = EffectParticleShape::Spark;
		SetWorldPlane(ribbon, { std::cos(phase), 0.0f, std::sin(phase) }, { 0.0f, 1.0f, 0.0f });
		AddParticle(ribbon);
	}

	++mStats.healBursts;
}

void EffectsSystem::SpawnBattlefieldMedicalBurst(const EffectEvent& event, bool revive) {
	// Safety fallback for missing/invalid graph assets. Keep the same visual rules as
	// the authored battlefield graphs: many compact sparks and glyph fragments,
	// never one large ring, disc, slash or smoke billboard.
	const float sizeScale = EffectsParticleSizeScale();
	const float intensity = (std::max)(0.35f, event.intensity);
	const float fieldRadius = revive
		? (std::min)(2.6f, (std::max)(0.9f, event.coverageRadius * 0.42f))
		: (std::max)(2.0f, event.coverageRadius);
	const int moteCount = revive ? 48 : 30;
	uint32_t seed = 0x4d454449u ^ (event.ownerEntityId * 747796405u) ^
		(event.targetEntityId * 2891336453u);
	const XMFLOAT4 whiteHot = revive
		? XMFLOAT4{ 1.0f, 0.98f, 0.72f, 1.0f }
		: XMFLOAT4{ 0.86f, 1.0f, 0.92f, 1.0f };

	for (int i = 0; i < moteCount; ++i) {
		const float phase = Hash01(seed) * kTwoPi;
		const float radialT = std::sqrt(Hash01(seed));
		const float radius = fieldRadius * radialT;
		EffectParticle mote = {};
		mote.position = Add3(event.position, {
			std::cos(phase) * radius,
			(revive ? 0.12f + Hash01(seed) * 1.30f : 0.08f + Hash01(seed) * 0.52f) * event.scale,
			std::sin(phase) * radius
		});
		mote.velocity = {
			std::cos(phase + 0.72f) * (revive ? 0.34f : 0.16f),
			(revive ? 2.4f : 1.1f) + Hash01(seed) * (revive ? 3.8f : 1.9f),
			std::sin(phase + 0.72f) * (revive ? 0.34f : 0.16f)
		};
		mote.color = Lerp4(event.color, whiteHot, 0.28f + Hash01(seed) * 0.58f);
		mote.lifetime = revive ? 0.46f + Hash01(seed) * 0.72f : 0.34f + Hash01(seed) * 0.48f;
		mote.startSize = (revive ? 0.010f : 0.007f) * event.scale * sizeScale *
			(0.78f + Hash01(seed) * 0.60f) * (std::min)(intensity, 3.0f);
		mote.endSize = mote.startSize * 0.08f;
		mote.aspectRatio = revive ? 5.8f + Hash01(seed) * 4.8f : 3.4f + Hash01(seed) * 3.8f;
		mote.rotationRadians = phase;
		mote.angularVelocity = (Hash01(seed) - 0.5f) * 3.6f;
		mote.gravity = revive ? -0.72f : -0.28f;
		mote.damping = revive ? 1.05f : 1.42f;
		mote.bloomBoost = (revive ? 2.25f : 1.55f) * (0.84f + Hash01(seed) * 0.40f);
		mote.shape = (i % 4) == 0 ? EffectParticleShape::TextureAtlas : EffectParticleShape::Spark;
		mote.atlasIndex = kAtlasStar05;
		mote.priority = revive ? 2u : 1u;
		AddParticle(mote);
	}

	const int threadCount = revive ? 12 : 6;
	for (int i = 0; i < threadCount; ++i) {
		const float phase = (static_cast<float>(i) / static_cast<float>(threadCount)) * kTwoPi;
		EffectParticle thread = {};
		thread.position = Add3(event.position, {
			std::cos(phase) * (revive ? 0.72f : 0.34f) * event.scale,
			(0.18f + static_cast<float>(i % 4) * 0.18f) * event.scale,
			std::sin(phase) * (revive ? 0.72f : 0.34f) * event.scale
		});
		thread.velocity = {
			std::cos(phase + 1.2f) * 0.22f,
			revive ? 3.8f : 1.8f,
			std::sin(phase + 1.2f) * 0.22f
		};
		thread.color = Lerp4(event.color, whiteHot, 0.72f);
		thread.lifetime = revive ? 0.54f : 0.38f;
		thread.startSize = (revive ? 0.008f : 0.005f) * event.scale * sizeScale *
			(std::min)(intensity, 3.0f);
		thread.endSize = 0.0f;
		thread.aspectRatio = revive ? 12.0f : 8.0f;
		thread.rotationRadians = phase;
		thread.gravity = -0.35f;
		thread.damping = 1.6f;
		thread.bloomBoost = revive ? 2.8f : 1.9f;
		thread.shape = EffectParticleShape::Spark;
		thread.priority = revive ? 2u : 1u;
		AddParticle(thread);
	}

	++mStats.healBursts;
}

void EffectsSystem::SpawnCheckpointFog(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float dampingScale = preset.loaded ? preset.dampingScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float ringScale = preset.loaded ? preset.ringScale : 1.0f;
	const int count = (std::max)(12, preset.count > 0 ? preset.count : 34);
	const XMFLOAT3 forward = Normalize3Or(event.direction, { 0.0f, 0.0f, 1.0f });
	const XMFLOAT3 right = Normalize3Or({ forward.z, 0.0f, -forward.x }, { 1.0f, 0.0f, 0.0f });
	uint32_t seed = 73856093u ^ (event.ownerEntityId * 19349663u) ^ (event.targetEntityId * 83492791u);

	EffectParticle veil = {};
	veil.position = Add3(event.position, Add3(Scale3(forward, 0.62f * event.scale), { 0.0f, 1.10f * event.scale, 0.0f }));
	veil.velocity = Scale3(forward, 0.24f * velocityScale);
	veil.color = ScaleAlpha(preset.loaded ? preset.colorPrimary : XMFLOAT4{ 0.56f, 0.72f, 0.68f, 0.26f }, alphaScale);
	veil.lifetime = 1.10f * lifetimeScale;
	veil.startSize = 1.10f * event.scale * sizeScale;
	veil.endSize = 3.10f * event.scale * sizeScale;
	veil.aspectRatio = 1.35f;
	veil.rotationRadians = Hash01(seed) * kTwoPi;
	veil.angularVelocity = 0.12f;
	veil.gravity = 0.05f;
	veil.damping = 0.55f * dampingScale;
	veil.bloomBoost = 0.10f * bloomScale;
	veil.softness = 1.35f;
	veil.shape = EffectParticleShape::Smoke;
	veil.blendMode = EffectParticleBlendMode::Alpha;
	AddParticle(veil);
	++mStats.smokePuffs;

	for (int i = 0; i < count; ++i) {
		const float side = (Hash01(seed) - 0.5f) * 2.25f * event.scale;
		const float depth = (Hash01(seed) - 0.5f) * 1.15f * event.scale;
		EffectParticle fog = {};
		fog.position = Add3(event.position, Add3(Scale3(right, side), Add3(Scale3(forward, depth), { 0.0f, (0.12f + Hash01(seed) * 1.25f) * event.scale, 0.0f })));
		fog.velocity = Add3(Scale3(right, (Hash01(seed) - 0.5f) * 0.22f * velocityScale), Add3(Scale3(forward, 0.18f * velocityScale), { 0.0f, 0.12f + Hash01(seed) * 0.28f, 0.0f }));
		fog.color = ScaleAlpha(preset.loaded ? Lerp4(preset.colorPrimary, preset.colorSecondary, Hash01(seed)) : XMFLOAT4{ 0.44f, 0.54f, 0.50f, 0.18f }, alphaScale * (0.56f + Hash01(seed) * 0.30f));
		fog.lifetime = (0.72f + Hash01(seed) * 0.82f) * lifetimeScale;
		fog.startSize = (0.34f + Hash01(seed) * 0.48f) * event.scale * sizeScale;
		fog.endSize = fog.startSize * (2.0f + Hash01(seed) * 1.4f);
		fog.aspectRatio = 0.85f + Hash01(seed) * 0.75f;
		fog.rotationRadians = Hash01(seed) * kTwoPi;
		fog.angularVelocity = (Hash01(seed) - 0.5f) * 0.55f;
		fog.gravity = 0.02f;
		fog.damping = 0.75f * dampingScale;
		fog.bloomBoost = 0.06f * bloomScale;
		fog.softness = preset.loaded ? (std::max)(1.0f, preset.softness) : 1.25f;
		fog.shape = EffectParticleShape::Smoke;
		fog.blendMode = EffectParticleBlendMode::Alpha;
		AddParticle(fog);
	}

	EffectParticle pulse = {};
	pulse.position = Add3(event.position, { 0.0f, 0.12f * event.scale, 0.0f });
	pulse.color = ScaleAlpha(preset.loaded ? preset.colorRing : XMFLOAT4{ 0.72f, 0.88f, 0.72f, 0.28f }, alphaScale);
	pulse.lifetime = 0.86f * lifetimeScale;
	pulse.startSize = 0.72f * event.scale * sizeScale;
	pulse.endSize = 2.80f * event.scale * sizeScale * ringScale;
	pulse.bloomBoost = 0.42f * bloomScale;
	pulse.softness = 0.95f;
	pulse.shape = EffectParticleShape::TextureAtlas;
	pulse.atlasIndex = kAtlasCircle03;
	SetWorldPlane(pulse, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
	AddParticle(pulse);
	++mStats.shockwaves;

	for (int i = 0; i < 9; ++i) {
		const float phase = (static_cast<float>(i) / 9.0f) * kTwoPi;
		EffectParticle ember = {};
		ember.position = Add3(event.position, { std::cos(phase) * 0.74f * event.scale, 0.25f * event.scale, std::sin(phase) * 0.74f * event.scale });
		ember.velocity = { std::cos(phase) * 0.25f * velocityScale, 0.55f * velocityScale, std::sin(phase) * 0.25f * velocityScale };
		ember.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 0.86f, 0.98f, 0.70f, 0.46f }, alphaScale * 0.80f);
		ember.lifetime = (0.36f + Hash01(seed) * 0.26f) * lifetimeScale;
		ember.startSize = 0.040f * event.scale * sizeScale;
		ember.endSize = 0.004f;
		ember.aspectRatio = 2.6f;
		ember.rotationRadians = phase;
		ember.gravity = -0.25f;
		ember.damping = 1.8f * dampingScale;
		ember.bloomBoost = 0.95f * bloomScale;
		ember.shape = EffectParticleShape::TextureAtlas;
		ember.atlasIndex = kAtlasStar05;
		AddParticle(ember);
	}

	++mStats.checkpointFogs;
}

void EffectsSystem::SpawnSimpleMarker(const EffectEvent& event) {
	const EffectPreset& preset = PresetFor(event.type);
	const float lifetimeScale = preset.loaded ? preset.lifetimeScale : 1.0f;
	const float sizeScale = preset.loaded ? preset.sizeScale : 1.0f;
	const float velocityScale = preset.loaded ? preset.velocityScale : 1.0f;
	const float bloomScale = preset.loaded ? preset.bloomScale : 1.0f;
	const float alphaScale = preset.loaded ? preset.alphaScale : 1.0f;
	const float ringScale = preset.loaded ? preset.ringScale : 1.0f;
	EffectParticle particle = {};
	particle.position = event.position;
	particle.velocity = Scale3(event.direction, 0.10f * velocityScale);
	particle.color = ScaleAlpha(preset.loaded ? preset.colorPrimary : event.color, alphaScale);
	particle.lifetime = (std::max)(0.12f, event.lifetime) * lifetimeScale;
	particle.startSize = 0.30f * event.scale * sizeScale;
	particle.endSize = 0.72f * event.scale * sizeScale * ringScale;
	particle.gravity = 0.0f;
	particle.damping = 1.0f;
	particle.bloomBoost = 1.0f * bloomScale;
	particle.softness = preset.loaded ? preset.softness : 0.8f;
	switch (event.type) {
	case EffectEventType::LockOnMarker:
		particle.shape = EffectParticleShape::TextureAtlas;
		particle.atlasIndex = kAtlasCircle03;
		particle.color = ScaleAlpha(preset.loaded ? preset.colorRing : particle.color, alphaScale);
		particle.startSize = 0.24f * event.scale * sizeScale;
		particle.endSize = 0.48f * event.scale * sizeScale * ringScale;
		particle.bloomBoost = 1.15f * bloomScale;
		++mStats.lockOnMarkers;
		break;
	case EffectEventType::EnemyTelegraph:
		particle.shape = EffectParticleShape::TextureAtlas;
		particle.atlasIndex = kAtlasMagic01;
		particle.color = ScaleAlpha(preset.loaded ? preset.colorRing : particle.color, alphaScale);
		particle.startSize = 0.45f * event.scale * sizeScale;
		particle.endSize = 1.05f * event.scale * sizeScale * ringScale;
		particle.bloomBoost = 1.25f * bloomScale;
		SetWorldPlane(particle, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
		++mStats.enemyTelegraphs;
		break;
	case EffectEventType::EncounterPulse:
		particle.shape = EffectParticleShape::TextureAtlas;
		particle.atlasIndex = kAtlasMagic03;
		particle.color = ScaleAlpha(preset.loaded ? preset.colorRing : particle.color, alphaScale);
		particle.startSize = 0.70f * event.scale * sizeScale;
		particle.endSize = 1.80f * event.scale * sizeScale * ringScale;
		SetWorldPlane(particle, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
		++mStats.encounterPulses;
		break;
	case EffectEventType::InteractHighlight:
		particle.shape = EffectParticleShape::TextureAtlas;
		particle.atlasIndex = kAtlasStar02;
		particle.startSize = 0.22f * event.scale * sizeScale;
		particle.endSize = 0.62f * event.scale * sizeScale;
		particle.bloomBoost = 1.10f * bloomScale;
		break;
	default:
		break;
	}
	if (event.type == EffectEventType::LockOnMarker || event.type == EffectEventType::EnemyTelegraph || event.type == EffectEventType::EncounterPulse) {
		++mStats.shockwaves;
	}
	AddParticle(particle);

	uint32_t seed = 318180531u ^ (event.ownerEntityId * 747796405u) ^ static_cast<uint32_t>(event.type);
	if (event.type == EffectEventType::LockOnMarker) {
		for (int i = 0; i < 4; ++i) {
			const float phase = static_cast<float>(i) * 1.5708f;
			EffectParticle corner = particle;
			corner.position = Add3(event.position, { std::cos(phase) * 0.34f * event.scale, std::sin(phase) * 0.08f * event.scale, std::sin(phase) * 0.34f * event.scale });
			corner.velocity = { 0.0f, 0.0f, 0.0f };
			corner.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 1.0f, 0.86f, 0.30f, 0.38f }, alphaScale * 0.72f);
			corner.lifetime = particle.lifetime * 0.70f;
			corner.startSize = 0.045f * event.scale * sizeScale;
			corner.endSize = 0.014f * event.scale * sizeScale;
			corner.aspectRatio = 3.2f;
			corner.rotationRadians = phase;
			corner.bloomBoost = 1.05f * bloomScale;
			corner.shape = EffectParticleShape::TextureAtlas;
			corner.atlasIndex = kAtlasTrace01;
			AddParticle(corner);
		}
	}
	else if (event.type == EffectEventType::EnemyTelegraph) {
		for (int i = 0; i < 6; ++i) {
			const float phase = (static_cast<float>(i) / 6.0f) * kTwoPi;
			EffectParticle spoke = particle;
			spoke.position = Add3(event.position, { std::cos(phase) * 0.22f * event.scale, 0.02f, std::sin(phase) * 0.22f * event.scale });
			spoke.velocity = { std::cos(phase) * 0.10f * velocityScale, 0.0f, std::sin(phase) * 0.10f * velocityScale };
			spoke.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 1.0f, 0.42f, 0.08f, 0.36f }, alphaScale * 0.62f);
			spoke.lifetime = particle.lifetime * (0.65f + Hash01(seed) * 0.20f);
			spoke.startSize = 0.065f * event.scale * sizeScale;
			spoke.endSize = 0.012f * event.scale * sizeScale;
			spoke.aspectRatio = 4.4f;
			spoke.rotationRadians = phase;
			spoke.bloomBoost = 1.10f * bloomScale;
			spoke.shape = EffectParticleShape::TextureAtlas;
			spoke.atlasIndex = kAtlasTrace03;
			SetWorldPlane(spoke, { std::cos(phase), 0.0f, std::sin(phase) }, { -std::sin(phase), 0.0f, std::cos(phase) });
			AddParticle(spoke);
		}
	}
	else if (event.type == EffectEventType::EncounterPulse) {
		for (int i = 0; i < 8; ++i) {
			const float phase = (static_cast<float>(i) / 8.0f) * kTwoPi;
			EffectParticle mote = particle;
			mote.position = Add3(event.position, { std::cos(phase) * 0.42f * event.scale, 0.20f + Hash01(seed) * 0.35f, std::sin(phase) * 0.42f * event.scale });
			mote.velocity = { std::cos(phase) * 0.18f * velocityScale, 0.22f + Hash01(seed) * 0.20f, std::sin(phase) * 0.18f * velocityScale };
			mote.color = ScaleAlpha(preset.loaded ? preset.colorSecondary : XMFLOAT4{ 0.65f, 1.0f, 0.70f, 0.32f }, alphaScale * 0.62f);
			mote.lifetime = particle.lifetime * (0.72f + Hash01(seed) * 0.28f);
			mote.startSize = 0.055f * event.scale * sizeScale;
			mote.endSize = 0.010f * event.scale * sizeScale;
			mote.aspectRatio = 1.4f;
			mote.rotationRadians = Hash01(seed) * kTwoPi;
			mote.angularVelocity = (Hash01(seed) - 0.5f) * 2.0f;
			mote.bloomBoost = 0.95f * bloomScale;
			mote.shape = EffectParticleShape::TextureAtlas;
			mote.atlasIndex = kAtlasStar05;
			AddParticle(mote);
		}
	}
	else if (event.type == EffectEventType::InteractHighlight) {
		EffectParticle halo = particle;
		halo.position = Add3(event.position, { 0.0f, 0.12f * event.scale, 0.0f });
		halo.color = ScaleAlpha(preset.loaded ? preset.colorRing : XMFLOAT4{ 0.25f, 0.90f, 1.0f, 0.24f }, alphaScale * 0.62f);
		halo.lifetime = particle.lifetime * 0.85f;
		halo.startSize = 0.34f * event.scale * sizeScale;
		halo.endSize = 0.82f * event.scale * sizeScale * ringScale;
		halo.bloomBoost = 0.70f * bloomScale;
		halo.shape = EffectParticleShape::TextureAtlas;
		halo.atlasIndex = kAtlasCircle01;
		SetWorldPlane(halo, { 1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f });
		AddParticle(halo);
	}
}

void EffectsSystem::RebuildLiveBoundsSnapshot() {
	// This snapshot is consumed only as lightweight AI/VFX metadata. Reuse its
	// storage and a dense emitter-index lookup instead of allocating an
	// unordered_map sized to the complete particle pool every frame.
	EffectsLiveBoundsSnapshot& snapshot = mLiveBoundsSnapshot;
	snapshot.available = false;
	snapshot.sequence = ++mLiveBoundsSnapshotSequence;
	snapshot.activeParticles = mFrameSubmittedParticleCount + mSourceSurfaces.size();
	snapshot.emitterCount = 0;
	snapshot.emitters.clear();
	const size_t invalidBoundsIndex = (std::numeric_limits<size_t>::max)();
	std::fill(mEmitterBoundsLookup.begin(), mEmitterBoundsLookup.end(), invalidBoundsIndex);
	const auto accumulateBounds = [&](uint32_t index, uint32_t nameHash, const XMFLOAT3& center, size_t particleCount, float radius) {
		if (index == kEffectParticleNoEmitterIndex) {
			return;
		}

		const size_t emitterIndex = static_cast<size_t>(index);
		if (emitterIndex >= mEmitterBoundsLookup.size()) {
			mEmitterBoundsLookup.resize(emitterIndex + 1u, invalidBoundsIndex);
		}
		size_t boundsIndex = mEmitterBoundsLookup[emitterIndex];
		if (boundsIndex == invalidBoundsIndex) {
			boundsIndex = snapshot.emitters.size();
			mEmitterBoundsLookup[emitterIndex] = boundsIndex;
			EffectEmitterLiveBounds bounds = {};
			bounds.available = true;
			bounds.emitterIndex = index;
			bounds.emitterNameHash = nameHash;
			bounds.worldBounds.available = true;
			snapshot.emitters.push_back(bounds);
		}
		EffectEmitterLiveBounds& bounds = snapshot.emitters[boundsIndex];
		const XMFLOAT3 minPoint = {
			center.x - radius,
			center.y - radius,
			center.z - radius
		};
		const XMFLOAT3 maxPoint = {
			center.x + radius,
			center.y + radius,
			center.z + radius
		};

		if (bounds.activeParticles == 0) {
			bounds.worldBounds.min = minPoint;
			bounds.worldBounds.max = maxPoint;
			bounds.worldBounds.paddingWorldUnits = radius;
		}
		else {
			bounds.worldBounds.min.x = (std::min)(bounds.worldBounds.min.x, minPoint.x);
			bounds.worldBounds.min.y = (std::min)(bounds.worldBounds.min.y, minPoint.y);
			bounds.worldBounds.min.z = (std::min)(bounds.worldBounds.min.z, minPoint.z);
			bounds.worldBounds.max.x = (std::max)(bounds.worldBounds.max.x, maxPoint.x);
			bounds.worldBounds.max.y = (std::max)(bounds.worldBounds.max.y, maxPoint.y);
			bounds.worldBounds.max.z = (std::max)(bounds.worldBounds.max.z, maxPoint.z);
			bounds.worldBounds.paddingWorldUnits = (std::max)(bounds.worldBounds.paddingWorldUnits, radius);
		}
		bounds.activeParticles += particleCount;
		bounds.confidence = 0.82f;
	};
	const auto accumulateParticleBounds = [&](const EffectParticle& p,const XMFLOAT3& pos,size_t n,float extra) {
		accumulateBounds(p.sourceEmitterIndex,p.sourceEmitterNameHash,pos,n,ConservativeParticleBoundsRadius(p)+(std::max)(0.0f,extra));
	};
	for (const auto& p : mSourceSurfaces) {
		const float t=std::clamp(p.age/p.lifetime,0.f,1.f);
		const auto s=p.DrawScale(t);
		const float radius=p.mesh ? p.meshPivotRadius*(std::max)({std::fabs(s.x),std::fabs(s.y),std::fabs(s.z)}) : .5f*std::hypot(s.x,s.y);
		accumulateBounds(p.emitterIndex,p.emitterNameHash,p.position,1u,radius);
	}
	for (const EffectParticle& particle : mParticles) {
		accumulateParticleBounds(particle, particle.position, 1u, 0.0f);
	}
	for (const EffectParticleSpawnBatch& batch : mGpuSpawnBatches) {
		if (batch.sourceSpriteProgram!=UINT32_MAX) {
			// Spawn-stream telemetry only (not GPU readback); bound the actual birth
			// dimensions and curve instead of reporting the discarded smoke preset.
			const auto idx=batch.sourceSpriteProgram;
			const auto& birth=mSourceSpritePrograms[idx];
			const auto& random=mSourceSpritePrograms[idx+1];
			const auto n=static_cast<size_t>(mSourceSpritePrograms[idx+2].w);
			float wx=n?0.f:1.f, wy=wx;
			for (size_t i=0;i<n;++i) {
				const auto& key=mSourceSpritePrograms[idx+3+i];
				wx=(std::max)(wx,std::fabs(key.y)); wy=(std::max)(wy,std::fabs(key.z));
			}
			wx*=(std::max)(std::fabs(birth.x),std::fabs(birth.z))*(std::max)(std::fabs(random.x),std::fabs(random.z));
			wy*=(std::max)(std::fabs(birth.y),std::fabs(birth.w))*(std::max)(std::fabs(random.y),std::fabs(random.w));
			const auto axisExtent=[](float offset,float jitter){return std::fabs(offset)+std::fabs(jitter);};
			const float spawnRadius=axisExtent(batch.localOffset.x,batch.localJitter.x)+axisExtent(batch.localOffset.y,batch.localJitter.y)+axisExtent(batch.localOffset.z,batch.localJitter.z);
			accumulateBounds(batch.particleTemplate.sourceEmitterIndex,batch.particleTemplate.sourceEmitterNameHash,
				batch.origin,batch.count,spawnRadius+0.5f*std::fabs(batch.sourceEventScale)*std::hypot(wx,wy));
			continue;
		}
		accumulateParticleBounds(
			batch.particleTemplate,
			batch.origin,
			batch.count,
			batch.coverageScatter ? batch.coverageRadius * batch.coverageOuterRatio : 0.0f);
	}

	for (EffectEmitterLiveBounds& bounds : snapshot.emitters) {
		bounds.worldBounds.center = {
			(bounds.worldBounds.min.x + bounds.worldBounds.max.x) * 0.5f,
			(bounds.worldBounds.min.y + bounds.worldBounds.max.y) * 0.5f,
			(bounds.worldBounds.min.z + bounds.worldBounds.max.z) * 0.5f
		};
		bounds.worldBounds.extent = {
			(bounds.worldBounds.max.x - bounds.worldBounds.min.x) * 0.5f,
			(bounds.worldBounds.max.y - bounds.worldBounds.min.y) * 0.5f,
			(bounds.worldBounds.max.z - bounds.worldBounds.min.z) * 0.5f
		};
	}

	snapshot.emitterCount = snapshot.emitters.size();
	snapshot.available = snapshot.emitterCount > 0;
}

void EffectsSystem::AddParticle(const EffectParticle& particle) {
	const int requestedDuplicateCount = particle.densityCopies > 0u
		? static_cast<int>(particle.densityCopies)
		: DuplicateCountForShape(particle.shape);
	// Density copies are a visual multiplier, not authored particles. Under a
	// battlefield spike keep every authored particle but stop manufacturing up
	// to two extra CPU-simulated/uploaded copies for each one. Critical impact
	// graphs already opt into a fixed densityCopies=1 budget at spawn time.
	const size_t densityPressureStart = (std::min)(mMaxParticles, kEffectDensityCopyPressureStart);
	const size_t pendingParticleCount = mParticles.size() + mDeferredParticles.size();
	const int duplicateCount = pendingParticleCount >= densityPressureStart
		? 1
		: requestedDuplicateCount;
	if (duplicateCount < requestedDuplicateCount) {
		mStats.culledParticles += static_cast<size_t>(requestedDuplicateCount - duplicateCount);
	}
	for (int copyIndex = 0; copyIndex < duplicateCount; ++copyIndex) {
		EffectParticle copy = particle;
		uint32_t seed = 2166136261u ^
			(static_cast<uint32_t>(mStats.spawnedParticles + 1) * 16777619u) ^
			(static_cast<uint32_t>(copyIndex + 17) * 374761393u);
		const bool isDuplicate = copyIndex > 0;
		const float jitterRadius = copy.shape == EffectParticleShape::Spark
			? 0.020f
			: (copy.shape == EffectParticleShape::Smoke ? 0.040f : 0.014f);
		if (isDuplicate) {
			copy.position.x += RandomRange(seed, -jitterRadius, jitterRadius);
			copy.position.y += RandomRange(seed, -jitterRadius * 0.45f, jitterRadius * 0.70f);
			copy.position.z += RandomRange(seed, -jitterRadius, jitterRadius);
			const float velocityJitter = RandomRange(seed, 0.84f, 1.22f);
			copy.velocity = Scale3(copy.velocity, velocityJitter);
			copy.rotationRadians += RandomRange(seed, -0.45f, 0.45f);
			copy.angularVelocity += RandomRange(seed, -1.8f, 1.8f);
			copy.lifetime *= RandomRange(seed, 0.82f, 1.22f);
			copy.startSize *= RandomRange(seed, 0.82f, 1.16f);
			copy.endSize *= RandomRange(seed, 0.78f, 1.18f);
			const float colorJitter = RandomRange(seed, 0.88f, 1.14f);
			copy.color.x *= colorJitter;
			copy.color.y *= RandomRange(seed, 0.90f, 1.16f);
			copy.color.z *= RandomRange(seed, 0.88f, 1.18f);
		}
		// Global visibility is applied at render time so authored color/emissive
		// curves cannot overwrite it on the next update tick.
		copy.color.w = (std::min)(1.0f, copy.color.w * RandomRange(seed, 0.92f, 1.10f));
		copy.bloomBoost *= RandomRange(seed, 0.88f, 1.22f);
		copy.randomPhase = copy.randomPhase == 0.0f ? Hash01(seed) * kTwoPi : copy.randomPhase + Hash01(seed) * 0.35f;
		copy.pulseStrength = copy.pulseStrength > 0.0f ? copy.pulseStrength : DefaultPulseForShape(copy.shape);
		if (SubmitParticleForGpu(copy)) {
			continue;
		}
		if (mDeferredParticles.size() < kEffectDeferredParticleCapacity) {
			const uint64_t jitterFrames = 1u + static_cast<uint64_t>((copy.moduleSeed ^ seed) % 3u);
			mDeferredParticles.push_back({ copy, mUpdateSerial + jitterFrames });
			++mStats.spawnBudgetDeferrals;
			mStats.deferredParticles = mDeferredParticles.size();
		}
		else {
			++mStats.culledParticles;
		}
	}
}

bool EffectsSystem::SubmitParticleForGpu(const EffectParticle& particle) {
	const size_t frameBudget = ResolveEffectFrameSpawnBudget(mMaxParticles, particle.priority);
	if (mFrameSubmittedParticleCount >= frameBudget) {
		return false;
	}
	mParticles.push_back(particle);
	++mFrameSubmittedParticleCount;
	// Keep the render/compute pass alive for a short retirement window so the
	// last simulated frame can return expired slots to the GPU dead list.
	mGpuActivityRemaining = (std::max)(mGpuActivityRemaining, (std::max)(0.01f, particle.lifetime) * 1.20f + 0.20f);
	if (particle.blendMode == EffectParticleBlendMode::Alpha) {
		++mStats.alphaParticles;
	}
	else {
		++mStats.additiveParticles;
	}
	++mStats.spawnedParticles;
	return true;
}

bool EffectsSystem::SubmitSpawnBatchForGpu(const EffectParticleSpawnBatch& batch) {
	if (batch.count == 0u) {
		return true;
	}
	const size_t hardLimit = ResolveEffectFrameSpawnBudget(mMaxParticles, batch.particleTemplate.priority);
	if (mFrameSubmittedParticleCount >= hardLimit) {
		return false;
	}
	const size_t available = hardLimit - mFrameSubmittedParticleCount;
	if (static_cast<size_t>(batch.count) > available) {
		return false;
	}
	mGpuSpawnBatches.push_back(batch);
	mFrameSubmittedParticleCount += batch.count;
	mGpuActivityRemaining = (std::max)(
		mGpuActivityRemaining,
		(std::max)(0.01f, batch.particleTemplate.lifetime) * 1.20f + 0.20f);
	if (batch.particleTemplate.blendMode == EffectParticleBlendMode::Alpha) {
		mStats.alphaParticles += batch.count;
	}
	else {
		mStats.additiveParticles += batch.count;
	}
	mStats.spawnedParticles += batch.count;
	return true;
}

void EffectsSystem::AddSpawnBatch(const EffectParticleSpawnBatch& batch) {
	if (batch.count == 0u) {
		return;
	}
	const size_t hardLimit = ResolveEffectFrameSpawnBudget(mMaxParticles, batch.particleTemplate.priority);
	const size_t available = mFrameSubmittedParticleCount < hardLimit
		? hardLimit - mFrameSubmittedParticleCount
		: 0u;
	if (available > 0u) {
		EffectParticleSpawnBatch immediate = batch;
		immediate.count = static_cast<uint32_t>((std::min)(available, static_cast<size_t>(batch.count)));
		SubmitSpawnBatchForGpu(immediate);
		if (immediate.count == batch.count) {
			return;
		}
		EffectParticleSpawnBatch remainder = batch;
		remainder.count -= immediate.count;
		remainder.seed ^= immediate.count * 747796405u;
		if (mDeferredSpawnBatches.size() < kEffectDeferredSpawnBatchCapacity) {
			mDeferredSpawnBatches.push_back({ remainder, mUpdateSerial + 1u + (remainder.seed % 3u) });
			++mStats.spawnBudgetDeferrals;
		}
		else {
			mStats.culledParticles += remainder.count;
		}
		return;
	}
	if (mDeferredSpawnBatches.size() < kEffectDeferredSpawnBatchCapacity) {
		mDeferredSpawnBatches.push_back({ batch, mUpdateSerial + 1u + (batch.seed % 3u) });
		++mStats.spawnBudgetDeferrals;
	}
	else {
		mStats.culledParticles += batch.count;
	}
}

void EffectsSystem::DrainDeferredParticles() {
	if (mDeferredParticles.empty()) {
		return;
	}
	size_t index = 0u;
	while (index < mDeferredParticles.size()) {
		DeferredParticle& deferred = mDeferredParticles[index];
		if (deferred.readySerial > mUpdateSerial || !SubmitParticleForGpu(deferred.particle)) {
			++index;
			continue;
		}
		deferred = std::move(mDeferredParticles.back());
		mDeferredParticles.pop_back();
	}
	mStats.deferredParticles = mDeferredParticles.size() + mDeferredSpawnBatches.size();
}

void EffectsSystem::DrainDeferredSpawnBatches() {
	if (mDeferredSpawnBatches.empty()) {
		return;
	}
	size_t index = 0u;
	while (index < mDeferredSpawnBatches.size()) {
		DeferredSpawnBatch& deferred = mDeferredSpawnBatches[index];
		if (deferred.readySerial > mUpdateSerial) {
			++index;
			continue;
		}
		if (!SubmitSpawnBatchForGpu(deferred.batch)) {
			++index;
			continue;
		}
		deferred = std::move(mDeferredSpawnBatches.back());
		mDeferredSpawnBatches.pop_back();
	}
	mStats.deferredParticles = mDeferredParticles.size() + mDeferredSpawnBatches.size();
}
