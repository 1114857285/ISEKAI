#pragma once

#include "GameUiSystem.h"
#include "IsekaiSandboxRuntime.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>
#include <utility>

// Thin gameplay owner for an admitted Greenfall mill. Static art and ground
// are bound by the world owner. The visit owns the moving geometry and real
// E-input actors, each rooted where it actually participates in simulation.
namespace IsekaiGreenfallMillScene {
inline constexpr char RootName[] = "Isekai.Greenfall.Mill.LiveR1";
inline constexpr char GrainBinName[] = "Isekai.Greenfall.Mill.LiveR1.GrainBin";
inline constexpr char WaterLeverName[] = "Isekai.Greenfall.Mill.LiveR1.WaterLever";
inline constexpr char DispatchName[] = "Isekai.Greenfall.Mill.LiveR1.Dispatch";
inline constexpr char LatchName[] = "Isekai.Greenfall.Mill.LiveR1.Latch";
inline constexpr char DoorName[] = "Isekai.Greenfall.Mill.LiveR1.SlidingGate";

struct Assets {
    RenderAssetHandle door, externalWheel, drive, runner, sack;
    bool Complete() const noexcept {
        return door.IsValid() && externalWheel.IsValid() && drive.IsValid() && runner.IsValid() && sack.IsValid();
    }
};

struct Visit {
    EcsEntity root,latch,grain,water,dispatch,door,wheel,shaft,runner,sack;
    std::uint64_t lastInteractionSequence=0;
    float wheelAngle=0.f;
    float runnerAngle=0.f;
    float fractionalMilliseconds=0.f;
    std::array<EcsEntity,10> Entities() const noexcept {
        return {root,latch,grain,water,dispatch,door,wheel,shaft,runner,sack};
    }
};

[[nodiscard]] inline constexpr bool Same(EcsEntity a,EcsEntity b) noexcept {
    return a.id==b.id && a.generation==b.generation;
}

[[nodiscard]] inline bool IsMillPrompt(std::string_view name) noexcept {
    return name==GrainBinName || name==WaterLeverName || name==DispatchName || name==LatchName;
}

[[nodiscard]] inline std::string_view Language(GameUiLanguage lang, std::string_view zh,
    std::string_view en, std::string_view ja) noexcept {
    if (lang==GameUiLanguage::SimplifiedChinese) return zh;
    return lang==GameUiLanguage::Japanese ? ja : en;
}

[[nodiscard]] inline std::string_view Prompt(std::string_view name, GameUiLanguage lang) noexcept {
    if (name==LatchName) return Language(lang,"打开磨坊门","Open mill door","水車小屋の戸を開ける");
    if (name==GrainBinName) return Language(lang,"备两份谷物","Load two measures of grain","穀物二升を用意する");
    if (name==WaterLeverName) return Language(lang,"开启引水闸","Open the mill sluice","水門を開ける");
    if (name==DispatchName) return Language(lang,"交付磨好的面粉","Send out the milled flour","挽いた粉を引き渡す");
    return {};
}

[[nodiscard]] inline std::string_view Feedback(IsekaiGreenfallMillWorkOrder::ResultCode code,
    GameUiLanguage lang) noexcept {
    using Code=IsekaiGreenfallMillWorkOrder::ResultCode;
    switch (code) {
    case Code::Loaded: return Language(lang,"两份谷物备好了。去掀引水闸。","Two measures of grain are ready. Open the mill sluice.","穀物二升の準備ができた。水門を開けよう。");
    case Code::Running: return Language(lang,"水轮带动磨盘。等出粉口落下一袋面粉。","The wheel drives the millstone. Wait for one sack of flour.","水車が石臼を回し始めた。粉が一袋たまるまで待とう。");
    case Code::Delivered: return Language(lang,"一袋面粉已交给磨坊装运。工钱：3 金币。","One sack of flour is ready to ship. Earned 3 gold.","粉一袋を出荷に回した。手間賃は金貨3枚。");
    case Code::NoGrain: return Language(lang,"磨坊这批谷物已经用完。","This mill order has no grain left.","今回の注文に使う穀物はもうない。");
    case Code::HopperAlreadyOccupied:
        return Language(lang,"先把现有这一批做完。","Finish the current batch first.","先に今の分を終わらせよう。");
    case Code::NeedsGrain: return Language(lang,"料斗是空的。粮箱里有待磨谷物。","The hopper is empty. Grain is in the bin.","ホッパーが空だ。穀物は箱にある。");
    case Code::AlreadyMilling: return Language(lang,"磨盘还在转。","The flour is still being milled.","まだ石臼で挽いている。");
    case Code::NeedsMilling: return Language(lang,"谷物仍在料斗里，先开引水闸。","The grain is in the hopper. Open the sluice first.","穀物はホッパーにある。先に水門を開けよう。");
    case Code::DeliverExistingSack: return Language(lang,"先把出粉口这一袋交掉。","Send out the sack already at the chute.","先に排出口の一袋を引き渡そう。");
    case Code::NoSack: return Language(lang,"现在没有完成的面粉。","There is no finished flour yet.","まだ粉はできていない。");
    case Code::LedgerFull: return Language(lang,"现在无法结算；这一袋先保留。","The wage cannot be credited. The sack stays here.","手間賃を受け取れない。粉はここに残る。");
    default: return Language(lang,"磨坊现在无法使用。","The mill is unavailable.","今は水車小屋を使えない。");
    }
}

namespace Detail {
inline EcsPrefabNodeDesc Node(std::uint32_t id,const char* name,DirectX::XMFLOAT3 p) {
    EcsPrefabNodeDesc node{}; node.sourceId=id;node.name=name;
    node.hasTransform=true;node.transform.position=p;
    node.hasLayer=true;
    node.hasTags=true;node.tags.mask=EcsBuiltInTags::Demo;
    return node;
}
inline EcsPrefabNodeDesc Gltf(std::uint32_t id,const char* name,DirectX::XMFLOAT3 p,
    RenderAssetHandle handle,bool visible=true) {
    auto node=Node(id,name,p);node.hasGltfRenderable=true;
    node.hasVisibility=true;node.visibility.visible=visible;
    node.gltfRenderable.asset=handle;node.gltfRenderable.visible=visible;
    node.tags.mask|=EcsBuiltInTags::Renderable;
    return node;
}
inline EcsPrefabNodeDesc Trigger(std::uint32_t id,const char* name,const char* label,DirectX::XMFLOAT3 p) {
    auto node=Node(id,name,p);node.hasInteractable=true;
    node.interactable.kind=EcsInteractableKind::Pickup;
    node.interactable.oneShot=false;
    node.interactable.range=1.30f;
    node.interactable.cooldownSeconds=.25f;
    node.interactable.debugLabel=label;
    node.interactable.promptVerb=label;
    return node;
}
inline void ExposeSack(EcsWorld& world,const Visit& visit,bool visible) {
    if (auto* v=world.GetVisibility(visit.sack)) v->visible=visible;
    if (auto* r=world.GetGltfRenderable(visit.sack)) r->visible=visible;
}
inline void Rotate(EcsWorld& world,EcsEntity entity,float phase,bool xAxis) {
    if (auto* t=world.GetTransform(entity)) {
        if(xAxis)t->rotationEulerRadians.x=phase;
        else t->rotationEulerRadians.y=phase;
        world.MarkTransformDirty(entity);
    }
}
} // namespace Detail

[[nodiscard]] inline bool Spawn(EcsWorld& world, const Assets& assets, Visit& out) {
    if (!assets.Complete() || out.root.IsValid()) return false;
    EcsPrefabDesc prefab{};
    prefab.name=RootName;prefab.root=Detail::Node(1,RootName,{433.f,.52f,-26.f});
    auto door=Detail::Gltf(2,DoorName,{433.f,.52f,-21.68f},assets.door);
    door.hasCollider=true;
    door.collider.shape=EcsColliderShape::Box;
    door.collider.center={0.f,1.179f,0.f};
    door.collider.halfExtents={1.148f,1.167f,.084f};
    door.collider.role=PhysicsColliderRole::Kinematic;
    door.hasRigidBody=true;
    door.rigidBody.type=EcsPhysicsBodyType::Kinematic;
    door.rigidBody.useGravity=false;
    door.hasDoor=true;door.door.speed=1.35f;
    door.door.openOffset={2.54f,0.f,0.f};
    prefab.root.children.push_back(std::move(door));
    prefab.root.children.push_back(Detail::Trigger(3,LatchName,"Open mill door",{433.f,.52f,-20.57f}));
    prefab.root.children.push_back(Detail::Trigger(4,GrainBinName,"Load grain hopper",{431.33f,.52f,-24.19f}));
    prefab.root.children.push_back(Detail::Trigger(5,WaterLeverName,"Open mill sluice",{437.f,.52f,-25.55f}));
    prefab.root.children.push_back(Detail::Trigger(6,DispatchName,"Dispatch milled flour",{437.f,.52f,-26.95f}));
    prefab.root.children.push_back(Detail::Gltf(7,"Isekai.Greenfall.Mill.LiveR1.WaterWheel",{443.1f,1.26f,-26.f},assets.externalWheel));
    prefab.root.children.push_back(Detail::Gltf(8,"Isekai.Greenfall.Mill.LiveR1.DriveAxle",{443.1f,1.26f,-26.f},assets.drive));
    prefab.root.children.push_back(Detail::Gltf(9,"Isekai.Greenfall.Mill.LiveR1.RunnerStone",{439.37f,1.67f,-26.f},assets.runner));
    prefab.root.children.push_back(Detail::Gltf(10,"Isekai.Greenfall.Mill.LiveR1.FinishedSack",{437.82f,.83f,-27.10f},assets.sack,
        GetIsekaiGreenfallMillWorkOrder().stage==IsekaiGreenfallMillWorkOrder::Stage::SackReady));
    std::array<EcsEntity,11> remapped{};
    // EcsWorld spatially filters by hierarchy root, and both interaction and
    // character physics read the unparented transform as a world position.
    // Do not hang all world-positioned service bodies below a zero-origin ECS
    // root: that makes the visible mill ineligible for simulation. Ownership
    // is by the campaign visit, independent of a render transform hierarchy.
    auto members=std::move(prefab.root.children);
    prefab.root.children.clear();
    remapped[1]=world.SpawnPrefab(prefab).root;
    for(auto& member:members) {
        const auto id=member.sourceId;
        if(!remapped[1].IsValid() || id<2 || id>=remapped.size() || remapped[id].IsValid()) break;
        EcsPrefabDesc single{};
        single.name=member.name;
        single.root=std::move(member);
        remapped[id]=world.SpawnPrefab(single).root;
        if(!remapped[id].IsValid()) break;
    }
    if (std::any_of(remapped.begin()+1,remapped.end(),[&](EcsEntity e){ return !world.IsAlive(e); })) {
        for(const auto entity:remapped) if(world.IsAlive(entity)) world.DestroyEntityHierarchy(entity);
        return false;
    }
    out.root=remapped[1];out.door=remapped[2];out.latch=remapped[3];out.grain=remapped[4];out.water=remapped[5];
    out.dispatch=remapped[6];out.wheel=remapped[7];out.shaft=remapped[8];out.runner=remapped[9];out.sack=remapped[10];
    return true;
}

inline void Retire(EcsWorld& world,Visit& visit) {
    for (const auto entity:visit.Entities()) if (world.IsAlive(entity)) world.DestroyEntityHierarchy(entity);
    visit={};
}

[[nodiscard]] inline bool OnInteraction(EcsWorld& world,Visit& visit,GameUiSystem& ui,EcsEntity player,
    const EcsGameplayEvent& event,std::uint64_t frame) {
    using namespace IsekaiGreenfallMillWorkOrder;
    if (!visit.root.IsValid() || !world.IsAlive(visit.root) || !Same(event.actor,player) || !world.IsAlive(player) ||
        !event.target.IsValid() || !world.IsAlive(event.target) || event.sequence<=visit.lastInteractionSequence ||
        event.type!=EcsGameplayEvent::Type::InteractionPerformed || event.interactableKind!=EcsInteractableKind::Pickup) return false;

    const bool latch=Same(event.target,visit.latch);
    Action action=Action::LoadHopper;
    if (Same(event.target,visit.water)) action=Action::StartSluice;
    else if (Same(event.target,visit.dispatch)) action=Action::DeliverSack;
    else if (!latch && !Same(event.target,visit.grain)) return false;

    visit.lastInteractionSequence=event.sequence;
    const auto* p=world.GetTransform(player);
    const auto* target=world.GetTransform(event.target);
    const auto* stats=world.GetCombatStats(player);
    auto* door=world.GetDoor(visit.door);
    if (!p || !target || !stats || !stats->alive || !door) return true;
    const auto feet=p->position,focus=target->position;
    const float dx=feet.x-focus.x,dz=feet.z-focus.z;
    if (!(dx*dx+dz*dz<=1.4f*1.4f) || !(std::fabs(feet.y-focus.y)<.83f)) return true;
    if (latch) {
        if (feet.z < -21.18f || door->open) return true;
        // Open once per visit; the shared ECS door motor moves the actual
        // visible leaf and its collider. Never slide a closing leaf across
        // someone returning to the street.
        door->open=true;
        if (auto* interaction=world.GetInteractable(visit.latch)) interaction->enabled=false;
        ui.ShowWorldFeedback(std::string(Language(ui.Language(),"磨坊开门了。","The mill door opens.","水車小屋の戸が開いた。")),
            {.87f,.91f,.66f,.98f},2.6f,true);
        std::printf("[GreenfallMill] door_open frame=%llu sequence=%llu\n",static_cast<unsigned long long>(frame),
            static_cast<unsigned long long>(event.sequence));
        return true;
    }
    if (!door->open || door->progress<.98f || feet.x<426.4f || feet.x>437.8f || feet.z > -22.0f || feet.z< -35.5f) return true;
    const auto before=GetIsekaiGreenfallMillWorkOrder();
    const auto result=ApplyIsekaiGreenfallMillWorkOrder(action);
    const auto after=GetIsekaiGreenfallMillWorkOrder();
    Detail::ExposeSack(world,visit,after.stage==Stage::SackReady);
    const GameUiColor color=result.changed ? GameUiColor{.87f,.91f,.66f,.98f} : GameUiColor{.98f,.78f,.51f,.98f};
    ui.ShowWorldFeedback(std::string(Feedback(result.code,ui.Language())),color,4.0f,true);
    std::printf("[GreenfallMill] order frame=%llu sequence=%llu action=%u code=%u stage=%u->%u grain=%d->%d shipped=%d->%d goldDelta=%d\n",
        static_cast<unsigned long long>(frame),static_cast<unsigned long long>(event.sequence),static_cast<unsigned>(action),
        static_cast<unsigned>(result.code),static_cast<unsigned>(before.stage),static_cast<unsigned>(after.stage),
        before.rawGrainRemaining,after.rawGrainRemaining,before.deliveredFlourSacks,after.deliveredFlourSacks,result.wage);
    return true;
}

inline void Tick(EcsWorld& world, Visit& visit, GameUiSystem& ui, float dt,std::uint64_t frame) {
    using namespace IsekaiGreenfallMillWorkOrder;
    if (!visit.root.IsValid() || !world.IsAlive(visit.root) || !std::isfinite(dt) || dt<=0.f) return;
    const float seconds=(std::min)(dt,.1f);
    auto state=GetIsekaiGreenfallMillWorkOrder();
    if (state.stage!=Stage::Milling || !Valid(state)) return;
    constexpr float tau=6.2831853f;
    visit.wheelAngle=std::fmod(visit.wheelAngle-seconds*1.52f,tau);
    visit.runnerAngle=std::fmod(visit.runnerAngle+seconds*4.20f,tau);
    Detail::Rotate(world,visit.wheel,visit.wheelAngle,true);
    Detail::Rotate(world,visit.shaft,visit.wheelAngle,true);
    Detail::Rotate(world,visit.runner,visit.runnerAngle,false);
    const float withRemainder=seconds*1000.f+visit.fractionalMilliseconds;
    const auto ms=static_cast<std::int32_t>(withRemainder);
    visit.fractionalMilliseconds=withRemainder-static_cast<float>(ms);
    if (TickIsekaiGreenfallMillWorkOrder(ms)) {
        Detail::ExposeSack(world,visit,true);
        ui.ShowWorldFeedback(std::string(Language(ui.Language(),"磨好一袋面粉，出粉口可以交货了。",
            "One sack is ready at the flour chute.","粉が一袋できた。排出口から引き渡せる。")),
            {.87f,.91f,.66f,.98f},3.6f,true);
        std::printf("[GreenfallMill] sack_ready frame=%llu actualOwnOrder=1\n",static_cast<unsigned long long>(frame));
    }
}
} // namespace IsekaiGreenfallMillScene
