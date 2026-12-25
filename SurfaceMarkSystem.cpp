#include "SurfaceMarkSystem.h"

#include <algorithm>
#include <cmath>

namespace {
	float Clamp01(float value) {
		return (std::max)(0.0f, (std::min)(1.0f, value));
	}

	uint32_t StableSurfaceSeed(uint32_t value) {
		value ^= value >> 16u;
		value *= 0x7feb352du;
		value ^= value >> 15u;
		value *= 0x846ca68bu;
		value ^= value >> 16u;
		return value ? value : 1u;
	}

	float SeedAsUnitFloat(uint32_t seed) {
		return static_cast<float>(seed & 0x00ffffffu) / static_cast<float>(0x01000000u);
	}
}

SurfaceMarkSystem::SurfaceMarkSystem() {
	mEntityStains.reserve(1536);
	mEntityStainOwners.reserve(32768);
}

void SurfaceMarkSystem::Reset() {
	for (GroundSurfaceMark& mark : mGroundMarks) {
		mark = {};
	}
	mEntityStains.clear();
	mEntityStainOwners.clear();
	mNextGroundMarkSlot = 0;
	mActiveGroundMarkCount = 0;
	mNextSerial = 1;
}

void SurfaceMarkSystem::Update(float deltaTime) {
	const float dt = (std::max)(0.0f, (std::min)(deltaTime, 0.10f));
	for (GroundSurfaceMark& mark : mGroundMarks) {
		if (!mark.active) {
			continue;
		}
		mark.age += dt;
		if (!std::isfinite(mark.age) || mark.age >= mark.desc.lifetime) {
			mark.active = false;
			if (mActiveGroundMarkCount > 0) {
				--mActiveGroundMarkCount;
			}
		}
	}

	for (auto it = mEntityStains.begin(); it != mEntityStains.end();) {
		EntitySurfaceStainState& stain = it->second;
		stain.idleAge += dt;
		// Wet blood dries quickly, while the dark material stain remains for the battle.
		stain.wetness = (std::max)(0.0f, stain.wetness - dt * 0.055f);
		if (stain.idleAge > 120.0f) {
			stain.bodyAmount = (std::max)(0.0f, stain.bodyAmount - dt * 0.0025f);
			stain.weaponAmount = (std::max)(0.0f, stain.weaponAmount - dt * 0.0035f);
		}
		if (stain.idleAge > 300.0f && stain.bodyAmount <= 0.001f && stain.weaponAmount <= 0.001f) {
			it = mEntityStains.erase(it);
		}
		else {
			++it;
		}
	}
}

void SurfaceMarkSystem::AddGroundMark(const GroundSurfaceMarkDesc& sourceDesc) {
	GroundSurfaceMarkDesc desc = sourceDesc;
	desc.radius = (std::max)(0.12f, (std::min)(24.0f, desc.radius));
	desc.opacity = Clamp01(desc.opacity);
	desc.lifetime = (std::max)(1.0f, (std::min)(180.0f, desc.lifetime));
	desc.projectionHeight = (std::max)(0.25f, (std::min)(8.0f, desc.projectionHeight));
	desc.importance = (std::max)(0.1f, (std::min)(8.0f, desc.importance));
	desc.seed = desc.seed ? desc.seed : StableSurfaceSeed(static_cast<uint32_t>(mNextSerial));

	if (GroundSurfaceMark* merge = FindRecentMergeCandidate(desc)) {
		const float oldArea = merge->desc.radius * merge->desc.radius;
		const float newArea = desc.radius * desc.radius;
		const float combinedRadius = std::sqrt((std::min)(oldArea + newArea * 0.42f, 24.0f * 24.0f));
		merge->desc.radius = (std::max)(merge->desc.radius, combinedRadius);
		merge->desc.opacity = (std::max)(merge->desc.opacity, desc.opacity);
		merge->desc.lifetime = (std::max)(merge->desc.lifetime, desc.lifetime);
		merge->desc.importance = (std::max)(merge->desc.importance, desc.importance);
		merge->age = (std::min)(merge->age, merge->desc.lifetime * 0.08f);
		return;
	}

	GroundSurfaceMark& mark = AcquireGroundMarkSlot();
	mark.desc = desc;
	mark.age = 0.0f;
	mark.serial = mNextSerial++;
	mark.active = true;
}

void SurfaceMarkSystem::AccumulateBodyBlood(uint32_t entityId, float amount) {
	if (entityId == 0 || !std::isfinite(amount) || amount <= 0.0f) {
		return;
	}
	EntitySurfaceStainState& stain = FindOrAddEntityStain(entityId);
	stain.bodyAmount = Clamp01(stain.bodyAmount + amount * (1.0f - stain.bodyAmount * 0.45f));
	stain.wetness = 1.0f;
	stain.idleAge = 0.0f;
}

void SurfaceMarkSystem::AccumulateWeaponBlood(uint32_t entityId, float amount) {
	if (entityId == 0 || !std::isfinite(amount) || amount <= 0.0f) {
		return;
	}
	EntitySurfaceStainState& stain = FindOrAddEntityStain(entityId);
	stain.weaponAmount = Clamp01(stain.weaponAmount + amount * (1.0f - stain.weaponAmount * 0.35f));
	stain.wetness = 1.0f;
	stain.idleAge = 0.0f;
}

bool SurfaceMarkSystem::BindEntityStainOwner(uint32_t entityId, uint32_t ownerEntityId) {
	if (entityId == 0 || ownerEntityId == 0) {
		return false;
	}
	auto [it, inserted] = mEntityStainOwners.try_emplace(entityId, ownerEntityId);
	if (!inserted && it->second != ownerEntityId) {
		it->second = ownerEntityId;
		return true;
	}
	return inserted;
}

const EntitySurfaceStainState* SurfaceMarkSystem::FindEntityStain(uint32_t entityId) const {
	const auto it = mEntityStains.find(entityId);
	if (it != mEntityStains.end()) {
		return &it->second;
	}
	const auto ownerIt = mEntityStainOwners.find(entityId);
	if (ownerIt == mEntityStainOwners.end() || ownerIt->second == entityId) {
		return nullptr;
	}
	const auto ownerStainIt = mEntityStains.find(ownerIt->second);
	return ownerStainIt != mEntityStains.end() ? &ownerStainIt->second : nullptr;
}

DirectX::XMFLOAT4 SurfaceMarkSystem::BuildBodyStainParams(uint32_t entityId) const {
	const EntitySurfaceStainState* stain = FindEntityStain(entityId);
	if (!stain || stain->bodyAmount <= 0.001f) {
		return {};
	}
	return { stain->bodyAmount, SeedAsUnitFloat(stain->seed), stain->wetness, 0.0f };
}

DirectX::XMFLOAT4 SurfaceMarkSystem::BuildWeaponStainParams(uint32_t entityId) const {
	const EntitySurfaceStainState* stain = FindEntityStain(entityId);
	if (!stain || stain->weaponAmount <= 0.001f) {
		return {};
	}
	return { stain->weaponAmount, SeedAsUnitFloat(stain->seed ^ 0x51ed270bu), stain->wetness, 1.0f };
}

EntitySurfaceStainState& SurfaceMarkSystem::FindOrAddEntityStain(uint32_t entityId) {
	auto [it, inserted] = mEntityStains.try_emplace(entityId);
	if (inserted) {
		it->second.seed = StableSurfaceSeed(entityId ^ 0x9e3779b9u);
	}
	return it->second;
}

GroundSurfaceMark* SurfaceMarkSystem::FindRecentMergeCandidate(const GroundSurfaceMarkDesc& desc) {
	constexpr size_t kRecentMergeWindow = 48;
	for (size_t offset = 0; offset < kRecentMergeWindow; ++offset) {
		const size_t index = (mNextGroundMarkSlot + MaxGroundMarks - 1 - offset) % MaxGroundMarks;
		GroundSurfaceMark& mark = mGroundMarks[index];
		if (!mark.active || mark.desc.kind != desc.kind) {
			continue;
		}
		const float dx = mark.desc.position.x - desc.position.x;
		const float dz = mark.desc.position.z - desc.position.z;
		const float mergeDistance = (std::min)(mark.desc.radius, desc.radius) * 0.42f;
		if (dx * dx + dz * dz <= mergeDistance * mergeDistance) {
			return &mark;
		}
	}
	return nullptr;
}

GroundSurfaceMark& SurfaceMarkSystem::AcquireGroundMarkSlot() {
	if (mActiveGroundMarkCount >= MaxGroundMarks) {
		// Saturation remains O(1): replace the oldest ring position instead of
		// scanning all 1024 slots during a large simultaneous damage burst.
		GroundSurfaceMark& replacement = mGroundMarks[mNextGroundMarkSlot];
		mNextGroundMarkSlot = (mNextGroundMarkSlot + 1) % MaxGroundMarks;
		return replacement;
	}
	for (size_t offset = 0; offset < MaxGroundMarks; ++offset) {
		const size_t index = (mNextGroundMarkSlot + offset) % MaxGroundMarks;
		if (!mGroundMarks[index].active) {
			mNextGroundMarkSlot = (index + 1) % MaxGroundMarks;
			++mActiveGroundMarkCount;
			return mGroundMarks[index];
		}
	}

	// Defensive fallback if accounting and slot state ever diverge.
	GroundSurfaceMark& replacement = mGroundMarks[mNextGroundMarkSlot];
	mNextGroundMarkSlot = (mNextGroundMarkSlot + 1) % MaxGroundMarks;
	return replacement;
}
