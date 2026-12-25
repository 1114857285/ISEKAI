#include "LegionDevice.h"
#include "LegionDeviceShaders.h"
#include "LegionResidentMotion.h"
#include "EcsWorld.h"
#include "CharacterContactExecution.h"
#include "CharacterSwordShieldControl.h"
#include "PhysicsWorld.h"
#include "GroundMotionSolver.h"
#include "RuntimeEnvironment.h"
#include "Direct3D12.h"
#include "D3D12ComputeBufferUtils.h"
#include "Res/legion_device_combat_types.hlsli"
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <cstdio>
#include <memory>

// Same main-list identity check as the resident recording / capture code.
bool IsD3D12ActiveMainRecordingList(const ID3D12GraphicsCommandList*) noexcept;

namespace LegionDevice {
namespace {
using Microsoft::WRL::ComPtr;
using Body = LegionResidentMotion::MotionBody;
constexpr uint invalid = ~0u;
// Match engine character forward (+Z), including quaternion-based player controllers.
float2 Front(const EcsTransformComponent& tr) {
    if (!tr.useRotationQuaternion)
        return {std::sin(tr.rotationEulerRadians.y), std::cos(tr.rotationEulerRadians.y)};
    DirectX::XMFLOAT3 v;
    DirectX::XMStoreFloat3(&v,DirectX::XMVector3Rotate(DirectX::XMVectorSet(0,0,1,0),
        DirectX::XMLoadFloat4(&tr.rotationQuaternion)));
    return {v.x,v.z};
}

bool Seed(EcsWorld& w,EcsEntity e,uint side,bool player,LegionUnit& a,bool siege=false) {
    auto* tr=w.GetTransform(e);
    auto* st=w.GetCombatStats(e);
    auto* t=w.GetBattlefieldTactic(e);
    auto* ai=w.GetSimpleEnemyAi(e);
    auto* h=w.GetHurtbox(e);
    if (!tr || !st || (!player && (!ai || !h || (!siege && (!t || !ai->enabled || !t->enabled))))) return false;
    EcsBattlefieldTacticComponent station{};
    if (!player && siege) {
        station.role=ai->ranged ? EcsBattlefieldTacticRole::Archer :
            (st->shield.maximum>0.f ? EcsBattlefieldTacticRole::LineShield : EcsBattlefieldTacticRole::LineSword);
        station.squadId=1+side*4+static_cast<uint>(station.role);
        station.armyId=1+side;
        station.slotPosition=tr->position;
        auto facing=Front(*tr);
        station.frontDirection={facing.x,0,facing.y};
        t=&station;
    }
    a={};
    a.root=a.startRoot=tr->position;
    a.id=e.id; a.generation=e.generation; a.life=1; a.side=side;
    a.facing=a.front=Front(*tr);
    a.hp=st->alive?st->health:0.f; a.maxHp=st->maxHealth;
    a.stamina=st->stamina; a.maxStamina=st->maxStamina;
    a.staminaRegen=st->staminaRegenPerSecond; a.staminaDelay=st->staminaRegenDelayRemaining;
    a.stun=st->hitStunRemaining; a.deadTime=st->deathTimer;
    a.invulnerable=st->invulnerableRemaining; a.hitFlash=st->hitFlashRemaining;
    a.damageScale=st->outgoingDamageMultiplier; a.armor=st->equippedArmorDamageMultiplier;
    // The ordinary ECS grants the default shield on its first AI tick.
    // Admission precedes that tick. Do this once for an uninitialized plate,
    // never for a broken plate (remaining == 0 but maximum > 0).
    if (st->shield.maximum<=0 && st->alive && (player?w.PlayerShieldGuardAuthorized(e):!ai->ranged)) {
        const auto* visual=w.GetBattlefieldVoxelVisual(e);
        if (visual && visual->enabled && (visual->equipmentMask & CharacterShieldDefense::kEquipmentBit))
            st->shield=CharacterShieldDefense::Standard();
    }
    a.shieldMax=st->shield.maximum; a.shieldHp=st->shield.remaining;
    a.arrows=st->arrows.Limited()?st->arrows.Remaining():invalid;
    a.combatFlags=a.shieldMax>0?8:0;
    if (auto* act=w.GetCombatActionState(e)) {
        a.action=static_cast<uint>(act->current); a.actionTime=act->time;
        a.actionDuration=act->duration; a.serial=act->actionSerial;
        a.guard=(player?w.IsCharacterShieldRaised(e):act->shieldGuardRequested)?1.f:0.f;
        a.hitStop=act->hitStopRemaining;
    }
    a.target=a.actionTarget=a.lastAttacker=a.medicalTarget=invalid;
    a.scale=std::abs(tr->scale.y);
    a.stateFlags=player ? 1u : ai->formationCrowdBody?2u:0u;
    if (h) {
        a.hurtOffset=h->localCenter;
        a.hurtHalf={h->halfExtents.x*std::abs(tr->scale.x), h->halfExtents.y*a.scale,h->halfExtents.z*std::abs(tr->scale.z)};
    }
    const auto cap=h ? GroundMotion::WalkingCapsule(h->halfExtents.x,h->halfExtents.y,h->halfExtents.z,
            h->localCenter.x,h->localCenter.y,h->localCenter.z) : GroundMotion::UprightCapsule{};
    a.halfExtent={cap.radius,cap.height*.5f,cap.radius}; a.centerOffset=cap.y;
    a.radius=cap.radius; a.height=cap.height;
    if (!(a.stateFlags&2) && !w.TryGetCharacterBodyCapsule(e,a.radius,a.height) && !player) return false;
    a.grounded=1; a.groundY=a.root.y;
    if (player) return true;
    a.role=static_cast<uint>(t->role); a.squad=t->squadId; a.targetSquad=t->targetSquadId;
    a.army=t->armyId; a.slot=t->slotId; a.slotPosition=t->slotPosition; a.slotRadius=t->slotRadius;
    a.hold=t->holdStrength; a.depth=t->engagementDepth;
    a.front={t->frontDirection.x,t->frontDirection.z};
    a.resolve=t->personalResolve; a.morale=t->personalMorale;
    a.airVelocity=t->launchVelocity; a.airRemaining=t->launchTimeRemaining; a.airTime=t->launchAirTime;
    a.landingTime=t->launchLandingRecovery; a.reviveTime=t->reviveRecoveryRemaining;
    a.unitFlags=t->protectBackline ? 1u : 0u;
    a.meteorCooldown=t->meteorCooldownRemaining;
    a.velocity={ai->locomotionVelocity.x,ai->locomotionVelocity.z};
    a.moveSpeed=ai->moveSpeed; a.turnSpeed=ai->faceTurnSpeed;
    a.attackRange=ai->attackRange; a.preferredDistance=ai->preferredDistance;
    a.attackCooldown=ai->attackCooldown; a.cooldown=ai->cooldownRemaining;
    a.skill=ai->decisionSkill; a.repositionChance=ai->repositionChance;
    a.strafeSpeed=ai->strafeSpeed; a.backoff=ai->backoffSpeed;
    a.acceleration=ai->locomotionAcceleration; a.braking=ai->locomotionBraking;
    a.probeInterval=ai->groundProbeInterval; a.probeTimer=ai->groundProbeTimer;
    a.refreshInterval=ai->targetRefreshInterval; a.refresh=ai->targetRefreshTimer;
    a.attackScale=ai->attackDamageOverride;
    a.launchHeight=ai->projectileLaunchHeight; a.launchForward=ai->projectileLaunchForward;
    a.projectileSpeed=ai->projectileSpeed; a.projectileLifetime=ai->projectileLifetime;
    a.trailInterval=ai->projectileTrailInterval;
    a.projectileRadius=ai->projectileRadius; a.projectileDamage=ai->projectileDamage;
    a.combatFlags|=(ai->ranged?1u:0u)|(ai->allowPunchAttack?2u:0u)|(ai->allowSweepAttack?4u:0u)|
        (ai->aiProfile>0?16u:0u)|(ai->projectileKind==EcsProjectileKind::MagicBolt?64u:0u);
    a.contactScale=1;
    return a.role && a.maxHp>0;
}

constexpr auto owned=GpuResourceOwnerKind::FeatureOwned;
constexpr uint squadLimit=256, rowLimit=4096, cWords=48;
constexpr size_t cBytes=cWords*sizeof(uint);
constexpr uint srvFirst=1,uavFirst=7;

template<typename T> void Retire(ComPtr<T>& item) {
    if (item) {
        auto* p=item.Detach();
        UnregisterGpuResource(p);
        ReleaseD3D12ObjectAfterGpuIdle(p,"LegionDevice");
    }
}
struct Buffer {
    ComPtr<ID3D12Resource> gpu;
    D3D12_RESOURCE_STATES state{};
    void* mapped=nullptr;
    ~Buffer() {
        if (mapped) gpu->Unmap(0,nullptr);
        Retire(gpu);
    }
    bool Allocate(size_t bytes,D3D12_RESOURCE_STATES first,const char* name,bool rw=true) {
        state=first;
        gpu.Attach(D3D12CreateDefaultBuffer(bytes,rw?D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS:D3D12_RESOURCE_FLAG_NONE,
            first,owned,name,L"Legion.Device"));
        return gpu!=nullptr;
    }
    bool Upload(const void* data,size_t bytes,const char* name) {
        state=D3D12_RESOURCE_STATE_GENERIC_READ;
        gpu.Attach(D3D12CreateUploadBufferFromData(data,bytes,owned,name,L"Legion.Input"));
        return gpu!=nullptr;
    }
    bool Map(bool read=false) {
        D3D12_RANGE noRead{0,0};
        return gpu && SUCCEEDED(gpu->Map(0,read?nullptr:&noRead,&mapped)) && mapped;
    }
    void Change(ID3D12GraphicsCommandList* cmd,D3D12_RESOURCE_STATES next) {
        if (next==state) return;
        D3D12_RESOURCE_BARRIER b{};
        b.Type=D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition={gpu.Get(),D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES,state,next};
        cmd->ResourceBarrier(1,&b); state=next;
    }
    D3D12_GPU_VIRTUAL_ADDRESS Address() const { return gpu->GetGPUVirtualAddress(); }
};

enum class Kernel:uint {
    Init, Reset, Squads, Snapshot, Bounds, Decide, Intent, Prepare, Actions, Medical, Move, Separate,
    ContactSeed, ContactSolve,
    Grid, Release, Contacts, Melee, Flight, Impact, Recycle, Publish, QueryFocus, Count
};
struct Recipe { const wchar_t* path; const char* entry; };
constexpr Recipe kernels[]={
    {L"legion_device_step_Initialize.cso","Initialize"},
    {L"legion_device_step_ResetStep.cso","ResetStep"},
    {L"legion_device_ai_Squads.cso","Squads"},
    {L"legion_device_ai_MakeSnapshot.cso","MakeSnapshot"},
    {L"legion_device_ai_Bounds.cso","Bounds"},
    {L"legion_field.cso","main"},
    {L"legion_device_ai_Intent.cso","Intent"},
    {L"legion_device_combat_prepare.cso","main"},
    {L"legion_device_combat_actions.cso","main"},
    {L"legion_device_combat_medical.cso","main"},
    {L"legion_device_motion.cso","main"},
    {L"legion_device_motion_hard.cso","main"},
    {L"legion_device_motion_seed.cso","Seed"},
    {L"legion_device_motion_solve.cso","Solve"},
    {L"legion_device_combat_grid.cso","main"},
    {L"legion_device_combat_release.cso","main"},
    {L"legion_device_combat_contacts.cso","main"},
    {L"legion_device_combat_melee.cso","main"},
    {L"legion_device_combat_flight.cso","main"},
    {L"legion_device_combat_impact.cso","main"},
    {L"legion_device_step_Recycle.cso","Recycle"},
    {L"legion_device_step_Publish.cso","Publish"},
    {L"legion_device_step_QueryFocus.cso","QueryFocus"}
};
static_assert(std::size(kernels)==size_t(Kernel::Count));

struct Program {
    ComPtr<ID3D12RootSignature> root;
    ComPtr<ID3D12PipelineState> pso[std::size(kernels)];
    ~Program() { for(auto& item:pso)Retire(item); Retire(root); }
    uint built=0;
    bool Create(ID3D12Device* device,bool one=false) {
        if(!root) {
        D3D12_ROOT_PARAMETER args[16]{};
        args[0].ParameterType=D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
        args[0].Constants={0,0,sizeof(Constants)/4};
        for(uint i=1;i<std::size(args);++i) {
            args[i].ParameterType=i<uavFirst?D3D12_ROOT_PARAMETER_TYPE_SRV:D3D12_ROOT_PARAMETER_TYPE_UAV;
            args[i].Descriptor.ShaderRegister=i-(i<uavFirst?srvFirst:uavFirst);
        }
        args[15].ParameterType=D3D12_ROOT_PARAMETER_TYPE_SRV;
        args[15].Descriptor.ShaderRegister=6;
        D3D12_ROOT_SIGNATURE_DESC rs{};
        rs.NumParameters=static_cast<uint>(std::size(args)); rs.pParameters=args;
        ComPtr<ID3DBlob> data;
        if (FAILED(D3D12SerializeRootSignature(&rs,D3D_ROOT_SIGNATURE_VERSION_1,&data,nullptr)) ||
            FAILED(device->CreateRootSignature(0,data->GetBufferPointer(),data->GetBufferSize(),IID_PPV_ARGS(&root)))) return false;
        RegisterGpuResource(root.Get(),GpuResourceCategory::GlobalObject,owned,0,"LegionDevice.Root",L"Legion device root");
        }
        for(uint i=built;i<std::size(kernels);++i) {
            const auto& k=kernels[i];
            const auto start=std::chrono::steady_clock::now();
            std::printf("[LegionPrepare] kernel=%u entry=%s stage=load\n",i,k.entry);
            std::fflush(stdout);
            ComPtr<ID3DBlob> code;
            if(!LoadShader(k.path,code)) {
                std::printf("[LegionDevice] missing program=%ls\n",k.path);
                return false;
            }
            D3D12_COMPUTE_PIPELINE_STATE_DESC ps{};
            ps.pRootSignature=root.Get();
            ps.CS={code->GetBufferPointer(),code->GetBufferSize()};
            std::printf("[LegionPrepare] kernel=%u bytes=%zu stage=pipeline\n",i,ps.CS.BytecodeLength);
            std::fflush(stdout);
            if (FAILED(device->CreateComputePipelineState(&ps,IID_PPV_ARGS(&pso[i])))) {
                std::printf("[LegionDevice] PSO failure %ls %s\n",k.path,k.entry);
                return false;
            }
            RegisterGpuResource(pso[i].Get(),GpuResourceCategory::PipelineState,owned,0,"LegionDevice.Compute",k.path);
            std::printf("[LegionPrepare] kernel=%u ms=%.1f complete\n",i,
                std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
            built=i+1;
            if(one)break;
        }
        return true;
    }
};

constexpr uint groups(uint n) { return (n+63u)/64u; }
// Same DIRECT timestamps as IsekaiMapGpuFrameTiming. Reuse the existing
// retired event slot; there is no fence, Map or query on the live timeline.
constexpr uint stamps=9;
struct Frame {
    Buffer upload, inbox, siegeWorld, orders;
    uint siegeCapacity=0;
    uint64_t serial=0;
    uint step=0;
    bool measured=false;
};
std::unique_ptr<Program> code;
bool warmFailed=false;
struct Battle {
    EcsWorld* world=nullptr;
    PhysicsWorld* physics=nullptr;
    std::vector<EcsEntity> roster;
    EcsEntity hero{};
    std::vector<uint> member;
    std::vector<EcsEntity> focus;
    uint matches=0;
    std::vector<Body> landscape;
    std::vector<Body> query;
    uint64_t lifetime=0, visit=0;
    Constants c{};
    Buffer birth,defs,blades,colliders,hard,active,shots,events,counters,history,scratch,formations,life;
    Buffer snapshot,bounds,decisions;
    Buffer contactPlanes;
    bool parallelContacts=true;
    std::unique_ptr<Frame[]> frames;
    ComPtr<ID3D12QueryHeap> clock;
    uint64_t frequency=0;
    ~Battle(){Retire(clock);}
    ID3D12GraphicsCommandList* list=nullptr;
    uint frameCount=0, ring=0, retired=0;
    uint stepsPerSlot=1, nextSubstep=0;
    bool siege=false, rejected=false;
    std::vector<uint> lastLease, quiverMirror;
    std::vector<SiegeOrder> orders;
    uint livingAllies=0, livingEnemies=0, flyingCount=0;
    uint64_t currentSerial=0;
    uint64_t received=0,overflow=0;
    bool recycle=false, initialized=false;
    bool Same(EcsWorld& w,uint64_t v,EcsEntity player,const std::vector<EcsEntity>& allies,const std::vector<EcsEntity>& enemies) const {
        auto same=[](EcsEntity a,EcsEntity b){return a.id==b.id && a.generation==b.generation;};
        return world==&w && lifetime==w.GetWorldLifetimeEpoch() && visit==v && same(hero,player) &&
            allies.size()==c.allyCount && allies.size()+enemies.size()==roster.size() &&
            std::equal(allies.begin(),allies.end(),roster.begin(),same) &&
            std::equal(enemies.begin(),enemies.end(),roster.begin()+c.allyCount,same);
    }

    bool Create(EcsWorld& w,PhysicsWorld& p,uint64_t v,const std::vector<EcsEntity>& allies,
        const std::vector<EcsEntity>& enemies,EcsEntity player,bool continuous,bool castle) {
        siege=castle;
        // A DIRECT slot may contain all 16 permitted physics ticks. Earlier
        // uploads/receipts must survive the next tick in that same list.
        stepsPerSlot=siege?16u:1u;
        if (allies.empty() || enemies.empty() || allies.size()+enemies.size()+1>rowLimit || !player.IsValid()) return false;
        world=&w; physics=&p; lifetime=w.GetWorldLifetimeEpoch(); visit=v; hero=player; recycle=continuous;
        roster=allies; roster.insert(roster.end(),enemies.begin(),enemies.end());
        c.allyCount=uint(allies.size()); c.unitCount=uint(roster.size()); c.actorCount=c.unitCount+1;
        c.shotCapacity=4096; c.eventCapacity=4096;
        c.visit=uint(visit); c.fieldFlags=continuous?1u:0u;
        if(siege) c.fieldFlags|=2u;
        const bool validWorld=siege?p.ExportLegionSiegeSnapshot(landscape):p.ExportLegionMotionSnapshot(landscape);
        if (!validWorld || landscape.empty() ||
            landscape.size()>(siege?LegionResidentMotion::MaxSiegeWorldRows:512u)) {
            std::printf("[LegionDevice] unavailable world geometry count=%zu\n",landscape.size());
            return false;
        }
        c.worldCount=uint(landscape.size());
        const float up=(std::max)(.05f,GetEnvironmentFloat(L"DX12_ENEMY_GROUND_PROBE_UP",3.f));
        const float down=(std::max)(.05f,GetEnvironmentFloat(L"DX12_ENEMY_GROUND_PROBE_DOWN",6.f));
        const float offset=GetEnvironmentFloat(L"DX12_ENEMY_GROUND_OFFSET",0);
        const float ny=std::clamp(GetEnvironmentFloat(L"DX12_ENEMY_GROUND_MIN_NORMAL_Y",.45f),0.f,1.f);
        const float su=(std::max)(.05f,GetEnvironmentFloat(L"DX12_ENEMY_GROUND_SNAP_UP",2.5f));
        const float sd=(std::max)(.05f,GetEnvironmentFloat(L"DX12_ENEMY_GROUND_SNAP_DOWN",4.f));

        std::vector<LegionUnit> seeds(c.actorCount);
        std::vector<uint> indices;
        std::vector<std::pair<uint,uint>> squads;
        for (uint i=0;i<c.actorCount;++i) {
            const bool user=i==c.unitCount;
            const EcsEntity e=user?player:roster[i];
            auto& a=seeds[i];
            if (e.id>1048576 || !Seed(w,e,user||i<c.allyCount?0:1,user,a,siege)) {
                std::printf("[LegionDevice] unsupported actor ordinal=%u id=%u\n",i,e.id);
                return false;
            }
            if (!(a.stateFlags&2)) indices.push_back(i);
            if (user) break;
            if (member.size()<=e.id) member.resize(e.id+1);
            if (member[e.id]) return false;
            member[e.id]=i+1;
            const auto key=std::make_pair(a.side,a.squad);
            auto it=std::find(squads.begin(),squads.end(),key);
            const uint dense=static_cast<uint>(it-squads.begin());
            if (it==squads.end()) squads.push_back(key);
            a.unitFlags|=(dense<<8);
            a.probeUp=up; a.probeDown=down; a.offsetY=offset; a.minNormalY=ny;
            a.snapUp=su; a.snapDown=sd;
        }
        c.squadCount=uint(squads.size());
        c.hardCount=uint(indices.size());
        parallelContacts=GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_PARALLEL_CONTACTS",true);
        if (!c.squadCount || c.squadCount>squadLimit ||
            (!parallelContacts && c.hardCount>LegionResidentMotion::MaxHardBodyActors)) {
            std::printf("[LegionDevice] roster rejected hard=%u squads=%u\n",c.hardCount,c.squadCount);
            return false;
        }
        auto actions=BuildLegionDeviceCombatDefinitions();
        if(actions.empty())return false;
        std::printf("[LegionPrepare] stage=contactAtlas rows=%u\n",c.actorCount);
        std::fflush(stdout);
        auto poses=BuildLegionDeviceBlades(w,roster,seeds);
        if(poses.empty()) {
            std::printf("[LegionDevice] missing authored contact samples\n");
            return false;
        }
        const auto rw=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        const size_t n=c.actorCount;
        if (parallelContacts && c.hardCount>1 &&
            !contactPlanes.Allocate(size_t(c.hardCount)*6*16,rw,"Legion.ContactPlanes")) return false;
        if (!birth.Upload(seeds.data(),sizeof(LegionUnit)*n,"Legion.Spawn") ||
            !defs.Upload(actions.data(),sizeof(LegionCombatDef)*actions.size(),"Legion.Actions") ||
            !blades.Upload(poses.data(),sizeof(LegionBladeSample)*poses.size(),"Legion.Blades") ||
            !hard.Upload(indices.data(),sizeof(uint)*indices.size(),"Legion.ContactRows") ||
            !colliders.Allocate((siege?LegionResidentMotion::MaxSiegeWorldRows:512u)*sizeof(Body),
                D3D12_RESOURCE_STATE_COPY_DEST,"Legion.World",false) ||
            !active.Allocate(n*sizeof(LegionUnit),D3D12_RESOURCE_STATE_COPY_DEST,"Legion.Units") ||
            !shots.Allocate(c.shotCapacity*sizeof(LegionShot),rw,"Legion.Flight") ||
            !events.Allocate(c.eventCapacity*sizeof(LegionEvent),rw,"Legion.Events") ||
            !counters.Allocate(cBytes,rw,"Legion.Counts") ||
            !history.Allocate(n*n*4,rw,"Legion.ContactHistory") ||
            !scratch.Allocate((49*n+8*c.shotCapacity)*4,rw,"Legion.CombatMemory") ||
            !life.Allocate(64,rw,"Legion.Reinforcement") ||
            !formations.Allocate(c.squadCount*96,rw,"Legion.Formations") ||
            !snapshot.Allocate(n*96,rw,"Legion.Observation") ||
            !bounds.Allocate(((n+31)/32)*16,rw,"Legion.Blocks") ||
            !decisions.Allocate(n*48,rw,"Legion.Decisions")) return false;
        frameCount=GetD3D12CommandSlotCount();
        if (frameCount==0 || frameCount>32) return false;
        frameCount*=stepsPerSlot;
        if(siege) {
            lastLease.assign(c.unitCount,0);
            quiverMirror.resize(c.actorCount);
            for(uint i=0;i<c.actorCount;++i)quiverMirror[i]=seeds[i].arrows;
            orders.resize(c.actorCount);
        }
        frames=std::make_unique<Frame[]>(frameCount);
        if (GetEnvironmentFlag(L"DX12_ISEKAI_LEGION_CPU_STAGES",false)) {
            auto* q=GetDirect3DCommandQueue();
            D3D12_QUERY_HEAP_DESC desc{D3D12_QUERY_HEAP_TYPE_TIMESTAMP,frameCount*stamps,q->GetDesc().NodeMask};
            if (SUCCEEDED(q->GetTimestampFrequency(&frequency)) && frequency &&
                SUCCEEDED(GetDirect3DDevice()->CreateQueryHeap(&desc,IID_PPV_ARGS(clock.GetAddressOf()))))
                RegisterGpuResource(clock.Get(),GpuResourceCategory::GlobalObject,owned,0,"LegionDevice.Timing",L"Legion DIRECT samples");
        }
        // Upload storage belongs to the physical slot. The CPU sees only compact
        // presentation events from a recording proven retired by the main fence.
        std::vector<uint8_t> init(HeroOffset+sizeof(LegionHeroPose));
        for (uint i=0;i<frameCount;++i) {
            auto& f=frames[i];
            f.inbox.gpu.Attach(D3D12CreateReadbackBuffer(cBytes+c.eventCapacity*sizeof(LegionEvent)+sizeof(UINT64)*stamps,
                owned,"Legion.Events.Retired",L"Legion committed events"));
            if(siege && (!f.orders.Upload(orders.data(),orders.size()*sizeof(SiegeOrder),"Legion.SiegeOrders") ||
                !f.orders.Map())) return false;
            if (!f.upload.Upload(init.data(),init.size(),"Legion.CommandSlot") ||
                !f.upload.Map() || !f.inbox.Map(true)) return false;
        }
        std::printf("[LegionDevice] admitted visit=%llu actors=%u allies=%u hard=%u squads=%u world=%u recycle=%u\n",
            visit,c.unitCount,c.allyCount,c.hardCount,c.squadCount,c.worldCount,unsigned(continuous));
        return true;
    }

    std::vector<EcsCombatPresentationEvent> feedback;
    std::vector<uint> lives;
    bool stepReady=false;
    struct PlayerRelease {
        float3 origin{};
        EcsProjectileComponent payload{};
        bool pending=false;
    } release;
    uint lastAlive[2]{}, total[16]{}, respawns=0;
    uint releases[7]{}, peakEvents=0,invalidStates=0,overShots=0,overContacts=0;
#include "LegionDeviceHero.inl"
    static void RouteProjectile(EcsCombatPresentationEvent& msg,const LegionEvent& e) {
        // These are the existing EcsWorld projectile channels, not new VFX.
        // In particular a meteor must never be relabelled as a point bolt.
        const auto kind=EcsProjectileKind(e.flags & 255u);
        const bool impact=e.kind==10;
        const bool body=msg.target.IsValid();
        msg.kind=impact ? EcsCombatPresentationEventKind::ProjectileImpact :
                          EcsCombatPresentationEventKind::ProjectileTrail;
        msg.lifetime=impact ? (body?.42f:.28f) : (e.kind==4?.24f:.20f);
        msg.effectRadius=impact ? e.amount : 0.f;
        msg.value=impact ? 0.f : e.amount;
        msg.applied=impact;
        const float len=std::sqrt(e.direction.x*e.direction.x+e.direction.y*e.direction.y+e.direction.z*e.direction.z);
        if(len>1.e-5f) {
            msg.direction={e.direction.x/len,e.direction.y/len,e.direction.z/len};
            if(!impact || body)msg.normal={-msg.direction.x,-msg.direction.y,-msg.direction.z};
        }
        switch(kind) {
        case EcsProjectileKind::MagicBolt:
            msg.label=impact?"MagicBoltImpact":"MagicBoltTrail";
            if (impact && e.action==uint(EcsCombatActionId::StaffBolt))
                msg.conductorBoltContact=body?EcsConductorBoltContact::Body:EcsConductorBoltContact::Ground;
            break;
        case EcsProjectileKind::MagicAreaOrb: msg.label=impact?"MagicAreaImpact":"MagicAreaTrail"; break;
        case EcsProjectileKind::EliteMagicOrb: msg.label=impact?"EliteMagicImpact":"EliteMagicTrail"; break;
        case EcsProjectileKind::EliteMeteor: msg.label=impact?"EliteMeteorImpact":"EliteMeteorTrail"; break;
        case EcsProjectileKind::EliteBurstArrow: msg.label=impact?"EliteArrowImpact":"EliteArrowTrail"; break;
        case EcsProjectileKind::SiegeCinder: msg.label=impact?"SiegeCinderImpact":"SiegeCinderTrail"; break;
        default: msg.label=impact?(body?"ArrowImpact":"ArrowTerrainImpact"):"ArrowTrail"; break;
        }
    }
#include "LegionDeviceSiege.inl"

    void Consume(const LegionEvent& e) {
        if(siege&&e.kind==16u) {StationReceipt(e);return;}
        const uint n=c.unitCount;
        const auto resolve=[&](uint i){return i<n?roster[i]:i==n?hero:EcsEntity{};};
        const auto target=resolve(e.target);
        const auto source=resolve(e.source);
        if (!e.kind || e.kind>=16u || !std::isfinite(e.amount) ||
            !std::isfinite(e.position.x+e.position.y+e.position.z)) return;
        ++total[e.kind];
        if (e.kind==4 && e.flags<7) ++releases[e.flags];
        if(siege && e.kind==4 && !e.flags && e.source<n && lives[e.source]==e.sourceLife) {
            if(auto* shooter=world->GetCombatStats(source)) {
                shooter->arrows.CommitRelease(false);
                // Both counters move with an acknowledged shot. Only changes not
                // attributable to our own receipts can be depot replenishment.
                auto& mirror=quiverMirror[e.source];
                if(mirror!=invalid && mirror>0)--mirror;
            }
        }
        if (e.kind==6 && e.source==e.target) ++respawns;
        if (target.IsValid() && e.target<n) {
            auto* stats=world->GetCombatStats(target);
            if (!stats || e.targetLife<lives[e.target]) return;
            if (e.kind==6 && e.targetLife>lives[e.target]) {
                lives[e.target]=e.targetLife;
                stats->health=(std::min)(stats->maxHealth,e.amount);
                stats->alive=true; stats->deathTimer=0;
            }
            if (lives[e.target]!=e.targetLife) return;
            if (e.kind==3) {
                stats->alive=false; stats->health=0;
                if (auto* tr=world->GetTransform(target)) {
                    tr->position=e.position;
                    world->MarkTransformDirty(target);
                }
            }
            if (e.kind==1 && stats->alive) stats->health=(std::max)(0.f,stats->health-e.amount);
            if (e.kind==5 && stats->alive) stats->health=(std::min)(stats->maxHealth,stats->health+e.amount);
            if (e.kind==2) stats->shield.remaining=(std::max)(0.f,stats->shield.remaining-e.amount);
        }
        if (ConsumeHero(e,source,target)) return;
        EcsCombatPresentationEvent msg{};
        using Kind=EcsCombatPresentationEventKind;
        msg.actor=source; msg.target=target; msg.position=e.position; msg.direction=e.direction;
        msg.applied=true; msg.value=e.amount; msg.showDebugMarker=false;
        msg.playerInvolved=e.target==n || e.source==n;
        switch(e.kind) {
        case 1: msg.kind=Kind::Hit; break;
        case 2: msg.kind=Kind::ShieldContact; break;
        case 3: msg.kind=Kind::Death; break;
        case 4:
            if(e.source==n)return; // The real player already emitted the release.
            [[fallthrough]];
        case 10: case 12: RouteProjectile(msg,e); break;
        case 5: case 6:
            // Reinforcement uses the existing life journal but is not a spell.
            if (e.kind==6 && e.source==e.target) return;
            msg.kind=Kind::EnemyTelegraph;
            msg.effectRadius=1.65f; msg.lifetime=.72f;
            std::memcpy(&msg.value,&e.aux,sizeof(float));
            msg.value=e.kind==6 ? 18.f : msg.value*100.f;
            msg.label=e.kind==6?"BattlefieldReviveTarget":"BattlefieldHealTarget";
            break;
        case 8:
            if (e.action!=0 || e.flags!=2) return;
            msg.kind=Kind::EnemyTelegraph;
            msg.position.y+=.28f; msg.direction={0,1,0};
            msg.value=24.f; msg.effectRadius=10.5f; msg.lifetime=1.24f;
            msg.label="BattlefieldReviveChannel";
            break;
        case 13:
            msg.kind=Kind::EnemyTelegraph;
            msg.effectRadius=e.amount; msg.lifetime=e.flags==2?1.10f:.86f;
            std::memcpy(&msg.value,&e.aux,sizeof(float));
            msg.label=e.flags==2?"BattlefieldRevive":"BattlefieldHeal";
            break;
        case 14:
            msg.kind=Kind::EnemyTelegraph;
            msg.effectRadius=e.amount; msg.lifetime=.34f;
            std::memcpy(&msg.value,&e.aux,sizeof(float));
            switch(EcsCombatActionId(e.action)) {
            case EcsCombatActionId::EnemyDashSlash: msg.label="EliteDashSlash"; break;
            case EcsCombatActionId::EnemyGroundSlam: msg.label="EliteGroundSlam"; msg.lifetime=.72f; break;
            case EcsCombatActionId::EnemyWhirlwind: msg.label="EliteWhirlwind"; msg.lifetime=.58f; break;
            case EcsCombatActionId::EnemyRetreatSlash: msg.label="EliteRetreatSlash"; break;
            default: return;
            }
            break;
        case 15:
            if (e.flags==3) {
                msg.kind=Kind::HeavyHit; msg.label="EliteLaunchImpact"; msg.lifetime=.42f;
            } else {
                msg.kind=Kind::EnemyTelegraph;
                msg.label=e.flags==1?"EliteSwordCharge":"EliteSwordLunge";
                msg.lifetime=e.flags==1?.22f:.16f;
            }
            break;
        default: return;
        }
        feedback.push_back(std::move(msg));
    }
    void Collect() {
        // Consume completed frames in issue order. No waits and no mapping of
        // authoritative soldier storage, even for an empty batch.
        for (;;) {
            Frame* f=nullptr; int slot=-1;
            for(uint i=0;i<frameCount;++i) {
                auto& q=frames[i];
                if (q.serial && (!f || q.serial<f->serial)) {f=&q;slot=int(i);}
            }
            if(!f || !GetD3D12CompletedMainSubmissionFenceForSlot(slot/int(stepsPerSlot),f->serial)) break;
            auto* data=static_cast<const uint*>(f->inbox.mapped);
            f->serial=0;
            const auto n=(std::min)(data[0],c.eventCapacity);
            const auto* ev=reinterpret_cast<const LegionEvent*>(data+cWords);
            if (data[7]!=f->step || f->step<=retired) {
                std::printf("[LegionDevice] stale receipt expected=%u actual=%u\n",f->step,data[7]);
                continue;
            }
            retired=f->step;
            livingAllies=data[4]; livingEnemies=data[5];
            flyingCount=data[13];
            if(flyingCount>c.shotCapacity) ++invalidStates;
            if(f->measured) {
                const auto* ticks=reinterpret_cast<const UINT64*>(ev+c.eventCapacity);
                auto ms=[&](uint i){return double(ticks[i+1]-ticks[i])*1000./frequency;};
                if(std::is_sorted(ticks,ticks+stamps))
                    std::printf("[LegionDeviceTime] step=%u total=%.4f squads=%.4f ai=%.4f actions=%.4f move=%.4f push=%.4f contact=%.4f flight=%.4f publish=%.4f actors=%u/%u shots=%u hits=%u overShots=%u overContacts=%u\n",
                        retired,double(ticks[stamps-1]-ticks[0])*1000./frequency,ms(0),ms(1),ms(2),ms(3),ms(4),ms(5),ms(6),ms(7),
                        data[4],data[5],data[13],data[14],data[11],data[12]);
            }
            if (auto* player=world->GetCombatStats(hero)) {
                float hp,shield;
                std::memcpy(&hp,data+2,4); std::memcpy(&shield,data+3,4);
                if (std::isfinite(hp)&&std::isfinite(shield)){
                    player->health=hp; player->alive=hp>0; player->shield.remaining=shield;
                }
            }
            lastAlive[0]=data[4]; lastAlive[1]=data[5];
            received+=n; overflow+=data[1];
            peakEvents=(std::max)(peakEvents,n);
            invalidStates+=data[6]; overShots+=data[11]; overContacts+=data[12];
            for(uint i=0;i<n;++i) Consume(ev[i]);
            focus.clear();
            matches=data[18];
            for(uint j=20;j<44;j+=6) {
                const uint row=data[j]-1;
                if(row>=roster.size() || row<c.allyCount || lives[row]!=data[j+1]) continue;
                const auto entity=roster[row];
                if(std::any_of(focus.begin(),focus.end(),[&](EcsEntity e){return e.id==entity.id;})) continue;
                auto* tr=world->GetTransform(entity);
                auto* st=world->GetCombatStats(entity);
                float3 pos; float hp;
                std::memcpy(&pos,data+j+2,sizeof(pos));
                std::memcpy(&hp,data+j+5,sizeof(hp));
                if(!tr || !st || !st->alive || !std::isfinite(pos.x+pos.y+pos.z+hp) || hp<=0) continue;
                tr->position=pos;
                st->health=hp;
                focus.push_back(entity);
            }
            if (retired==1 || retired%180==0 || data[1] || data[6] || data[11] || data[12]) {
                std::printf("[LegionDevice] step=%u alive=%u/%u events=%llu hits=%u nonlethal=%u blocks=%u deaths=%u shots=%u heals=%u revivals=%u respawns=%u invalid=%u overflow=%llu overShots=%u overContacts=%u peak=%u arrows=%u bolts=%u orbs=%u eliteOrbs=%u meteors=%u eliteArrows=%u trails=%u impacts=%u pulses=%u skills=%u\n",
                    retired,data[4],data[5],received,total[1]+total[3],total[1],total[2],total[3],total[4],total[5],
                    total[6]-respawns,respawns,invalidStates,overflow,overShots,overContacts,peakEvents,
                    releases[0],releases[1],releases[2],releases[3],releases[4],releases[5],total[12],total[10],total[13],total[14]);
            }
        }
    }

    void Record(float delta) {
        if (rejected || !list || !stepReady || delta<=0) return;
        const uint slot=uint(GetD3D12RecordingCommandSlot())*stepsPerSlot+nextSubstep;
        if(nextSubstep>=stepsPerSlot || slot>=frameCount || frames[slot].serial) {++invalidStates;return;}
        auto& f=frames[slot];
        auto* cmd=list;
        const auto rw=D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        const auto read=D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        LegionUnit user{};
        if(!Seed(*world,hero,0,true,user)) return;
        RecordHero(f,user,delta);
        if(const auto* lock=world->GetCombatLockOn(hero); lock && lock->enabled) {
            user.slotRadius=lock->searchRadius;
            user.hold=(std::max)(lock->frontAngleWeight,0.f);
            const uint id=lock->target.id;
            if(lock->locked && id<member.size() && member[id] &&
               roster[member[id]-1].generation==lock->target.generation)
                user.target=member[id]-1;
        }
        if(release.pending) {
            const auto& shot=release.payload;
            user.combatFlags|=1u<<24;
            user.slotPosition=release.origin; user.airVelocity=shot.velocity;
            // Hero velocity is explicit. This lane carries visual scale;
            // negative selects the authored adventurer arrow.
            user.projectileSpeed=shot.adventurerArrow ? -shot.visualScale : shot.visualScale;
            user.trailInterval=shot.trailEmitInterval;
            user.projectileDamage=shot.damage; user.projectileRadius=shot.radius;
            user.projectileLifetime=shot.remainingSeconds;
            user.launchHeight=shot.gravity; user.launchForward=static_cast<float>(shot.kind);
            user.attackCooldown=shot.knockback; user.cooldown=shot.hitStun;
            user.attackRange=shot.targetInvulnerableSeconds;
            user.attackScale=shot.hitStopSeconds;
            release.pending=false;
        }
        std::memcpy(f.upload.mapped,&user,sizeof(user));
        if (siege) {
            if(!PostSiegeOrders(f)) { rejected=true;stepReady=false;return; }
            uint first=0,rows=0;
            if(!physics->ExportLegionSiegeSnapshot(landscape,&first,&rows) ||
                landscape.size()<=512 || landscape.size()>LegionResidentMotion::MaxSiegeWorldRows ||
                first>landscape.size() || rows>landscape.size()-first) {
                std::printf("[LegionSiege] rejected geometry step=%u\n",c.step);
                rejected=true;stepReady=false;return;
            }
            c.worldCount=uint(landscape.size());
            if(!initialized) { first=0;rows=c.worldCount; }
            if(rows) {
                // Allocate on first use of this physical substep. Never copy
                // the height field for an unchanged or moving-works-only tick.
                auto& upload=f.siegeWorld;
                if(!f.siegeCapacity) {
                    f.siegeCapacity=LegionResidentMotion::MaxSiegeWorldRows;
                    std::vector<Body> arena(f.siegeCapacity);
                    if(!upload.Upload(arena.data(),arena.size()*sizeof(Body),"Legion.SiegeWorldDelta") ||
                        !upload.Map()) { rejected=true;stepReady=false;return; }
                }
                const auto bytes=size_t(rows)*sizeof(Body);
                std::memcpy(upload.mapped,landscape.data()+first,bytes);
                colliders.Change(cmd,D3D12_RESOURCE_STATE_COPY_DEST);
                cmd->CopyBufferRegion(colliders.gpu.Get(),size_t(first)*sizeof(Body),upload.gpu.Get(),0,bytes);
                colliders.Change(cmd,read);
            }
        } else if (!initialized || (physics->ExportLegionMotionSnapshot(query) && !query.empty() && query.size()<=512 &&
            (query.size()!=landscape.size() || std::memcmp(query.data(),landscape.data(),query.size()*sizeof(Body))))) {
            if(initialized)landscape.swap(query);
            c.worldCount=uint(landscape.size());
            auto bytes=c.worldCount*sizeof(Body);
            std::memcpy(static_cast<uint8_t*>(f.upload.mapped)+sizeof(user),landscape.data(),bytes);
            colliders.Change(cmd,D3D12_RESOURCE_STATE_COPY_DEST);
            cmd->CopyBufferRegion(colliders.gpu.Get(),0,f.upload.gpu.Get(),sizeof(user),bytes);
            colliders.Change(cmd,read);
        }
        if(!initialized)cmd->CopyBufferRegion(active.gpu.Get(),0,birth.gpu.Get(),0,c.actorCount*sizeof(LegionUnit));
        active.Change(cmd,rw); shots.Change(cmd,rw);
        events.Change(cmd,rw); counters.Change(cmd,rw); decisions.Change(cmd,rw);
        bounds.Change(cmd,rw); snapshot.Change(cmd,rw);
        ++c.step; c.dt=delta; c.clockSeconds+=delta;
        f.measured=clock && (c.step==1 || c.step%12==0);
        const uint queryStart=uint(slot)*stamps;
        const auto stamp=[&](uint i){
            if(f.measured)cmd->EndQuery(clock.Get(),D3D12_QUERY_TYPE_TIMESTAMP,queryStart+i);
        };
        stamp(0);
        cmd->SetComputeRootSignature(code->root.Get());
        cmd->SetComputeRootShaderResourceView(15,siege?f.orders.Address():f.upload.Address());
        const auto srv=[&](uint i,Buffer& b){cmd->SetComputeRootShaderResourceView(srvFirst+i,b.Address());};
        const auto uav=[&](uint i,Buffer& b){cmd->SetComputeRootUnorderedAccessView(uavFirst+i,b.Address());};

        auto dispatch=[&](Kernel k,uint count) {
            cmd->SetPipelineState(code->pso[uint(k)].Get());
            c.passId=uint(k);
            cmd->SetComputeRoot32BitConstants(0,sizeof(Constants)/4,&c,0);
            if(k==Kernel::Decide) {
                // Original tactical scorer b0 is (dense count, epoch).
                const uint header[]={c.actorCount,c.step};
                cmd->SetComputeRoot32BitConstants(0,2,header,0);
            }
            cmd->Dispatch(count,1,1);
            const auto barrier=D3D12MakeUavBarrier(nullptr);
            cmd->ResourceBarrier(1,&barrier);
        };
        const uint all=groups(c.actorCount), troops=groups(c.unitCount);
        srv(0,f.upload); srv(1,colliders); srv(2,hard); srv(3,birth); srv(4,defs);
        uav(0,active); uav(1,shots); uav(2,events); uav(3,counters);
        uav(4,history); uav(5,scratch); uav(6,formations); uav(7,life);
        if(!initialized)dispatch(Kernel::Init,256);
        dispatch(Kernel::Reset,all);
        dispatch(Kernel::Squads,c.squadCount);
        stamp(1);
        uav(1,snapshot);
        dispatch(Kernel::Snapshot,all);
        snapshot.Change(cmd,read);
        srv(0,snapshot); uav(1,bounds);
        dispatch(Kernel::Bounds,(c.actorCount+31)/32);
        bounds.Change(cmd,read);
        srv(1,bounds); uav(0,decisions);
        dispatch(Kernel::Decide,c.actorCount);
        decisions.Change(cmd,read);
        srv(0,decisions); srv(1,colliders); srv(5,snapshot); uav(0,active); uav(1,shots);
        dispatch(Kernel::Intent,troops);
        cmd->SetComputeRootShaderResourceView(srvFirst+4,f.upload.Address()+HeroOffset);
        stamp(2);
        srv(2,defs); srv(3,blades);
        dispatch(Kernel::Prepare,all); dispatch(Kernel::Actions,all);
        dispatch(Kernel::Medical,all);
        stamp(3);
        srv(2,hard);
        dispatch(Kernel::Move,troops);
        stamp(4);
        if (c.hardCount>1 && parallelContacts) {
            // All groups read the previous sweep's positions. Dispatch boundaries
            // publish a whole plane, never partial contacts from another group.
            uav(1,contactPlanes);
            dispatch(Kernel::ContactSeed,(c.hardCount+63)/64);
            for (c.batchBase=0;c.batchBase<8;++c.batchBase)
                dispatch(Kernel::ContactSolve,c.hardCount);
            c.batchBase=0;
            uav(1,shots);
        } else if (c.hardCount>1) dispatch(Kernel::Separate,1);
        stamp(5);
        srv(0,hard); srv(2,defs);
        dispatch(Kernel::Grid,all);
        dispatch(Kernel::Release,all);
        dispatch(Kernel::Contacts,all);
        dispatch(Kernel::Melee,1);
        stamp(6);
        dispatch(Kernel::Flight,groups(c.shotCapacity));
        dispatch(Kernel::Impact,1);
        stamp(7);
        if (recycle) { srv(3,birth); dispatch(Kernel::Recycle,1); }
        dispatch(Kernel::Publish,all);
        if(user.slotRadius>0) {
            srv(0,f.upload);
            dispatch(Kernel::QueryFocus,1);
        }
        active.Change(cmd,read); shots.Change(cmd,read);
        counters.Change(cmd,D3D12_RESOURCE_STATE_COPY_SOURCE);
        events.Change(cmd,D3D12_RESOURCE_STATE_COPY_SOURCE);
        cmd->CopyBufferRegion(f.inbox.gpu.Get(),0,counters.gpu.Get(),0,cBytes);
        cmd->CopyBufferRegion(f.inbox.gpu.Get(),cBytes,events.gpu.Get(),0,c.eventCapacity*sizeof(LegionEvent));
        stamp(8);
        if(f.measured)cmd->ResolveQueryData(clock.Get(),D3D12_QUERY_TYPE_TIMESTAMP,queryStart,stamps,
            f.inbox.gpu.Get(),cBytes+c.eventCapacity*sizeof(LegionEvent));
        f.step=c.step; f.serial=GetD3D12CommandRecordingSerial();
        initialized=true;
        stepReady=++nextSubstep<stepsPerSlot;
    }
};
std::unique_ptr<Battle> session;
uint64_t failedVisit=0;
}

bool WarmCastlePrograms() {
    if(warmFailed)return true;
    if(!code)code=std::make_unique<Program>();
    if(!code->Create(GetDirect3DDevice(),true)) {
        warmFailed=true;code.reset();return true; // explicit CPU fallback
    }
    return code->built==std::size(kernels);
}
bool BeginFrame(ID3D12GraphicsCommandList* cmd,EcsWorld& w,PhysicsWorld& p,uint64_t visit,
        const std::vector<EcsEntity>& allies,const std::vector<EcsEntity>& enemies,EcsEntity hero,bool recycle,bool siege) {
    if (!cmd || !IsD3D12ActiveMainRecordingList(cmd) || !visit || failedVisit==visit) return false;
    if (session && !session->Same(w,visit,hero,allies,enemies)) End();
    if (!session) {
        failedVisit=visit;
        if(warmFailed && siege)return false;
        if(!code) code=std::make_unique<Program>();
        if(!code->Create(GetDirect3DDevice())) {code.reset();return false;}
        auto next=std::make_unique<Battle>();
        if (!next->Create(w,p,visit,allies,enemies,hero,recycle,siege)) return false;
        next->lives.assign(next->c.actorCount,1u);
        session=std::move(next);
        failedVisit=0;
    }
    auto& b=*session;
    b.Collect();
    if (b.rejected) return false;
    const int slot=GetD3D12RecordingCommandSlot();
    b.nextSubstep=0;
    if (slot<0 || uint(slot)*b.stepsPerSlot>=b.frameCount || b.frames[uint(slot)*b.stepsPerSlot].serial) {
        std::printf("[LegionDevice] unavailable physical slot=%d\n",slot);
        return false;
    }
    b.list=cmd; b.stepReady=true;
    return true;
}
bool Active(const EcsWorld* w) { return session && session->world==w; }
bool Siege(const EcsWorld* w) { return Active(w) && session->siege; }
uint FlyingCount(const EcsWorld* w) {
    return Active(w) && session->lifetime==w->GetWorldLifetimeEpoch() ? session->flyingCount : 0u;
}
bool LivingCounts(const EcsWorld* world,uint64_t visit,size_t allies,size_t enemies,
        size_t& livingAllies,size_t& livingEnemies) {
    if(!Active(world) || session->visit!=visit || session->lifetime!=world->GetWorldLifetimeEpoch() ||
       !session->retired || allies!=session->c.allyCount || allies+enemies!=session->c.unitCount ||
       session->livingAllies>allies || session->livingEnemies>enemies) return false;
    livingAllies=session->livingAllies;
    livingEnemies=session->livingEnemies;
    return true;
}
bool Owns(const EcsWorld* w,uint id) {
    return Active(w) && id<session->member.size() && session->member[id]!=0;
}
const std::vector<EcsEntity>& Focus(const EcsWorld* w,const EcsEntity& player,uint& matches) {
    static const std::vector<EcsEntity> none;
    matches=0;
    if (!Active(w) || player.id!=session->hero.id || player.generation!=session->hero.generation) return none;
    matches=session->matches;
    return session->focus;
}
const std::vector<EcsEntity>& Roster() { return session->roster; }
void Tick(EcsWorld& w,float dt) { if(Active(&w))session->Record(dt); }
bool Release(EcsWorld& w,const float3& origin,const EcsProjectileComponent& shot) {
    if(!Active(&w) || session->hero.id!=shot.owner.id || session->hero.generation!=shot.owner.generation ||
        !session->stepReady || session->release.pending)return false;
    // Physical wall edits need the first world/actor contact, including
    // any obstruction before the intended target, in the same fixed step.
    if(session->siege && (shot.combatAction==EcsCombatActionId::StaffBolt ||
        shot.kind==EcsProjectileKind::EliteMeteor))return false;
    session->release={origin,shot,true};
    return true;
}
void CaptureHeroStrike(EcsWorld& w,const EcsHitboxComponent& source,
                       const EcsCombatWeaponPose* samples,std::size_t count,float stop) {
    if (Active(&w)) session->CaptureHeroStrike(source,samples,count,stop);
}
void Feedback(EcsWorld& w,std::vector<EcsCombatPresentationEvent>& out) {
    if (Active(&w)) {
        session->PublishHeroFeedback();
        out.swap(session->feedback);
    }
}
View Current() {
    if (!session || !session->initialized || session->rejected)return {};
    return {session->active.Address(),session->c.unitCount,session->c.step,session->shots.Address(),session->c.shotCapacity};
}
void End() {
    if (session) {
        const auto& b=*session;
        std::printf("[LegionDevice] end visit=%llu steps=%u retired=%u events=%llu deaths=%u revivals=%u respawns=%u overflow=%llu invalid=%u overShots=%u overContacts=%u peak=%u\n",
            b.visit,b.c.step,b.retired,b.received,b.total[3],b.total[6]-b.respawns,b.respawns,b.overflow,
            b.invalidStates,b.overShots,b.overContacts,b.peakEvents);
        session.reset();
    }
}
void RejectVisit(uint64_t visit) {
    if(!session || session->visit!=visit) return;
    failedVisit=visit;
    std::printf("[LegionDevice] rejected visit=%llu; keep CPU ownership until next visit\n",visit);
}
void Shutdown() {End();code.reset();failedVisit=0;warmFailed=false;}
}
