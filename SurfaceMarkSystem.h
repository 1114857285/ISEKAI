#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <unordered_map>

#include <DirectXMath.h>

enum class GroundSurfaceMarkKind : uint32_t {
	Blood = 0,
	Scorch = 1,
	ArcaneScorch = 2,
	FireScorch = 3
};

struct GroundSurfaceMarkDesc {
	GroundSurfaceMarkKind kind = GroundSurfaceMarkKind::Blood;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 color = { 0.24f, 0.005f, 0.003f, 1.0f };
	float radius = 0.5f;
	float opacity = 0.75f;
	float lifetime = 45.0f;
	float projectionHeight = 1.2f;
	float importance = 1.0f;
	uint32_t seed = 1;
};

struct GroundSurfaceMark {
	GroundSurfaceMarkDesc desc = {};
	float age = 0.0f;
	uint64_t serial = 0;
	bool active = false;
};

struct EntitySurfaceStainState {
	float bodyAmount = 0.0f;
	float weaponAmount = 0.0f;
	float wetness = 0.0f;
	float idleAge = 0.0f;
	uint32_t seed = 1;
};

class SurfaceMarkSystem {
public:
	static constexpr size_t MaxGroundMarks = 1024;

	SurfaceMarkSystem();

	void Reset();
	void Update(float deltaTime);
	void AddGroundMark(const GroundSurfaceMarkDesc& desc);
	void AccumulateBodyBlood(uint32_t entityId, float amount);
	void AccumulateWeaponBlood(uint32_t entityId, float amount);
	bool BindEntityStainOwner(uint32_t entityId, uint32_t ownerEntityId);

	const std::array<GroundSurfaceMark, MaxGroundMarks>& GetGroundMarks() const { return mGroundMarks; }
	const EntitySurfaceStainState* FindEntityStain(uint32_t entityId) const;
	DirectX::XMFLOAT4 BuildBodyStainParams(uint32_t entityId) const;
	DirectX::XMFLOAT4 BuildWeaponStainParams(uint32_t entityId) const;
	size_t GetActiveGroundMarkCount() const { return mActiveGroundMarkCount; }

private:
	EntitySurfaceStainState& FindOrAddEntityStain(uint32_t entityId);
	GroundSurfaceMark* FindRecentMergeCandidate(const GroundSurfaceMarkDesc& desc);
	GroundSurfaceMark& AcquireGroundMarkSlot();

	std::array<GroundSurfaceMark, MaxGroundMarks> mGroundMarks = {};
	std::unordered_map<uint32_t, EntitySurfaceStainState> mEntityStains;
	std::unordered_map<uint32_t, uint32_t> mEntityStainOwners;
	size_t mNextGroundMarkSlot = 0;
	size_t mActiveGroundMarkCount = 0;
	uint64_t mNextSerial = 1;
};
