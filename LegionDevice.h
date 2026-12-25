#pragma once

#include "Res/legion_device_abi.hlsli"
#include <vector>

struct ID3D12GraphicsCommandList;
class EcsWorld;
class PhysicsWorld;
struct EcsEntity;
struct EcsCombatPresentationEvent;
struct EcsProjectileComponent;

namespace LegionDevice {
// Dedicated to original large field and arena rosters. No entity is detached
// from the world: participating slots alone leave CPU simulation.
struct View {
    uint64_t address{};
    uint count{}, step{};
    uint64_t shots{};
    uint shotCapacity{};
};
bool BeginFrame(ID3D12GraphicsCommandList*, EcsWorld&, PhysicsWorld&, uint64_t visit,
    const std::vector<EcsEntity>& allies, const std::vector<EcsEntity>& enemies, EcsEntity player,
    bool recycle, bool siege = false);
bool Siege(const EcsWorld*);
bool WarmCastlePrograms();
bool Active(const EcsWorld*);
uint FlyingCount(const EcsWorld*);
// Excludes the human player. Only valid for the two rosters in this visit.
bool LivingCounts(const EcsWorld*, uint64_t visit, size_t allies, size_t enemies,
    size_t& livingAllies, size_t& livingEnemies);
bool Owns(const EcsWorld*, uint id);
// Retired focus handles, at most four; never used as simulation participants.
const std::vector<EcsEntity>& Focus(const EcsWorld*, const EcsEntity& hero, uint& matches);
const std::vector<EcsEntity>& Roster();
void Tick(EcsWorld&, float dt);
bool Release(EcsWorld&, const float3& origin, const EcsProjectileComponent&);
void Feedback(EcsWorld&,std::vector<EcsCombatPresentationEvent>&);
View Current();
void End();
// Initial admission is atomic. Don't retry a missing atlas or command slot every frame.
void RejectVisit(uint64_t visit);
void Shutdown();
}
