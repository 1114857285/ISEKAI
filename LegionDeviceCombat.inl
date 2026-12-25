// Include after the private action loader in EcsWorld and the private rig
// accessors in Scene. Neither callback mutates a live action to get a pose.
#include "Res/legion_device_combat_types.hlsli"

#ifndef LEGION_COMBAT_POSE_CAPTURE
std::vector<LegionDevice::LegionCombatDef> LegionDevice::BuildLegionDeviceCombatDefinitions() {
    static_assert(static_cast<uint>(EcsCombatActionId::EnemyShoot) == 11u &&
        static_cast<uint>(EcsCombatActionId::PlayerShoot) == 14u &&
        static_cast<uint>(EcsCombatActionId::EnemyRetreatSlash) == 18u &&
        static_cast<uint>(EcsCombatActionId::FocusSpark) == 41u &&
        static_cast<uint>(EcsBattlefieldTacticRole::EliteSupport) == 10u &&
        static_cast<uint>(EcsProjectileKind::EliteBurstArrow) == 5u,
        "Keep the GPU combat enum contracts synchronized with EcsWorld.h");
    std::vector<LegionCombatDef> definitions(static_cast<uint>(EcsCombatActionId::FocusSpark) + 1u);
    for (uint i = 1; i < definitions.size(); ++i) {
        const auto def = GetCombatActionDefinition(static_cast<EcsCombatActionId>(i));
        definitions[i] = {def.duration, def.startup, def.active, def.recovery,
            def.damage, def.knockback, def.hitStun, def.targetInvulnerableSeconds,
            def.hitboxCenter, def.hitStopSeconds, def.hitboxHalfExtents, def.committedMoveDistance,
            def.committedMoveEnd, def.iframeStart, def.iframeEnd, def.staminaCost};
    }
    return definitions;
}
#else
void LegionDevice::BuildLegionHeroGuard(EcsWorld& world, EcsEntity hero,
    LegionUnit& input, LegionHeroPose& pose) {
    using namespace DirectX;
    const auto* visual=world.GetBattlefieldVoxelVisual(hero);
    const auto* grounding=world.GetGrounding(hero);
    input.grounded=grounding && grounding->grounded?1.f:0.f;
    input.combatFlags&=~(8u|128u);
    if (!visual || !visual->enabled || !(visual->equipmentMask & CharacterShieldDefense::kEquipmentBit) ||
        !world.IsCharacterShieldRaised(hero)) { input.guard=0.f; return; }
    XMFLOAT4X4 socket{};
    float scale=0.f;
    auto shape=CharacterShieldDefense::PlateShape::Standard;
    if (!SampleBattlefieldShieldPlate(hero,socket,scale,shape) || !std::isfinite(scale) || scale<=0.f) {
        input.guard=0.f;
        return;
    }
    const auto origin=XMLoadFloat4x4(&socket);
    XMVECTOR determinant{};
    const auto columns=XMMatrixTranspose(XMMatrixInverse(&determinant,origin));
    if (!std::isfinite(XMVectorGetX(determinant)) || std::abs(XMVectorGetX(determinant))<1.e-8f) {
        input.guard=0.f;
        return;
    }
    // Unlike the precomputed crowd pulse poses, the controller can switch to
    // an entirely different rig. Retain this step's exact inverse socket.
    auto& guard=pose.guard;
    XMStoreFloat3(&guard.base0,origin.r[3]);
    XMStoreFloat3(&guard.tip0,columns.r[0]);
    XMStoreFloat3(&guard.base1,columns.r[1]);
    XMStoreFloat3(&guard.tip1,columns.r[2]);
    guard.radius0=scale; guard.count=1;
    const auto anchor=CharacterShieldDefense::ShieldFeedbackAnchor(shape);
    XMStoreFloat3(&pose.visibleGuard,
        XMVector3TransformCoord(XMVectorSet(anchor.x,anchor.y,anchor.z,1.f),origin));
    input.guard=1.f;
    input.combatFlags|=8u;
    if (shape==CharacterShieldDefense::PlateShape::Timber) input.combatFlags|=128u;
}

std::vector<LegionDevice::LegionBladeSample> LegionDevice::BuildLegionDeviceBlades(
    EcsWorld& world, const std::vector<EcsEntity>& roster, std::vector<LegionUnit>& seeds) {
    using namespace DirectX;
    constexpr uint samples = 17u, setSize = samples * 21u;
    const auto definitions = BuildLegionDeviceCombatDefinitions();
    std::vector<LegionBladeSample> atlas;
    std::map<std::array<uint, 5>, uint> sets;
    if (seeds.size() != roster.size() + 1u) return {};
    for (size_t i = 0; i < roster.size(); ++i) {
        auto& seed = seeds[i];
        const EcsEntity entity = roster[i];
        const auto* visual = world.GetBattlefieldVoxelVisual(entity);
        if (!visual || !visual->enabled) return {};
        const auto* tactic = world.GetBattlefieldTactic(entity);
        const auto mask = visual->equipmentMask;
        seed.combatFlags &= ~(8u|128u);
        if ((mask & CharacterShieldDefense::kEquipmentBit) && seed.shieldMax>0.f) {
            seed.combatFlags |= 8u;
            if (CharacterShieldDefense::PlateShapeForEquipment(mask)==CharacterShieldDefense::PlateShape::Timber)
                seed.combatFlags |= 128u;
        }
        const auto actorSet = BattlefieldVoxelAnimationSetForActor(*visual,tactic,world.GetAmbientNpc(entity));
        const auto variant = BattlefieldActorClipVariant(entity,*visual,tactic);
        const auto scale = BattlefieldActorRigScale(*visual,tactic);
        uint scaleBits = 0;
        std::memcpy(&scaleBits,&scale,sizeof(scale));
        const std::array<uint,5> key{mask,static_cast<uint>(actorSet),variant,scaleBits,seed.role};
        if (const auto found = sets.find(key); found != sets.end()) {
            seed.bladeSet = found->second;
            continue;
        }
        seed.bladeSet = static_cast<uint>(atlas.size());
        sets.emplace(key,seed.bladeSet);
        atlas.resize(atlas.size()+setSize);
        auto* set = atlas.data()+seed.bladeSet;
        const EcsTransformComponent stationary{};
        if (mask & CharacterShieldDefense::kEquipmentBit) {
            for (uint pulse=0; pulse<=8u; ++pulse) {
                CubeRigV2BattlefieldPoseRequest request{};
                request.animationSet=CubeRigV2AnimationSet::SwordShield;
                request.braceWeight=isekai::character::RaisedShieldPoseWeight(static_cast<float>(pulse)/8.f);
                CubeRigV2BattlefieldPose pose{};
                if (!SampleCubeRigV2BattlefieldPose(request,pose) || !pose.valid) return {};
                const auto& grip=pose.nodes[static_cast<size_t>(CubeRigV2BattlefieldNode::ShieldGrip)];
                if (!grip.valid) return {};
                const auto frame=XMLoadFloat4x4(&grip.modelMatrix)*XMMatrixScaling(scale,scale,scale)*
                    BattlefieldAuthoredPoseRootMatrix(pose,stationary,scale,{});
                auto& s=set[pulse];
                XMStoreFloat3(&s.base0,frame.r[3]);
                XMStoreFloat3(&s.tip0,XMVector3Normalize(frame.r[0]));
                XMStoreFloat3(&s.base1,XMVector3Normalize(frame.r[1]));
                XMStoreFloat3(&s.tip1,XMVector3Normalize(frame.r[2]));
                s.radius0=scale;
                s.count=1u;
            }
        }
        for (uint n=1; n<=20u; ++n) {
            const auto action=static_cast<EcsCombatActionId>(n);
            const auto& def=definitions[n];
            const bool shoot=action==EcsCombatActionId::EnemyShoot && (seed.combatFlags&1u);
            const bool blade=IsBoneDrivenBladeAction(action) && (mask & (0x3D11u|kCombatHandAxe))!=0u;
            if ((!blade && !shoot) || def.duration<=0.f || def.active<=0.f) continue;
            if (!shoot) {
                const bool elite=seed.role==static_cast<uint>(EcsBattlefieldTacticRole::EliteSword);
                if (elite ? (n>4u && n!=15u && n!=18u) : (n!=7u && n!=8u)) continue;
            }
            auto* path=set+n*samples;
            CubeRigV2BattlefieldPoseRequest req{};
            req.animationSet=BattlefieldVoxelAnimationSetForAction(actorSet,mask,action);
            req.clipVariant=variant; req.action=action; req.actionDuration=def.duration;
            req.actionStartup=def.startup; req.actionActive=def.active;
            float reach=0.f;
            for (uint tick=0; tick<(shoot?1u:samples); ++tick) {
                req.actionTime=def.startup+def.active*static_cast<float>(tick)/16.f;
                req.actionProgress=req.actionTime/def.duration;
                auto& s=path[tick];
                EcsCombatWeaponPose contact{};
                {
                    CubeRigV2BattlefieldPose pose{};
                    if (!SampleCubeRigV2BattlefieldPose(req,pose) || !pose.valid) return {};
                    const auto root=BattlefieldAuthoredPoseRootMatrix(pose,stationary,scale,{});
                    if (shoot) {
                        CubeRigV2BattlefieldPose reference{};
                        if (!SampleBattlefieldAttachmentReferencePose(req,reference)) return {};
                        const bool arrow=(mask & (0x4u | 0x20u))!=0u;
                        const auto node=static_cast<size_t>(arrow?CubeRigV2BattlefieldNode::RightWrist:CubeRigV2BattlefieldNode::WeaponGrip);
                        XMMATRIX socket;
                        if (!pose.nodes[node].valid || !reference.nodes[node].valid ||
                            !TryBuildCombatRootAuthoredAttachmentWorld(pose.nodes[node].modelMatrix,
                            reference.nodes[node].modelMatrix,scale,root,socket)) return {};
                        const auto origin=arrow?CombatArrowModelGeometry().nockedRoot:CombatStaffModelGeometry(mask).emissionCenter;
                        XMStoreFloat3(&s.base0,XMVector3TransformCoord(XMLoadFloat3(&origin),socket));
                        s.count=1u;
                        continue;
                    }
                    if (!BuildBattlefieldBladeWorldPose(*visual,pose,root,scale,contact)) return {};
                }
                s.count=static_cast<uint>(contact.bladeCount);
                s.base0=contact.blades[0].base; s.tip0=contact.blades[0].tip; s.radius0=contact.blades[0].radius;
                s.base1=contact.blades[1].base; s.tip1=contact.blades[1].tip; s.radius1=contact.blades[1].radius;
                for (size_t b=0; b<contact.bladeCount; ++b) {
                    const auto& edge=contact.blades[b];
                    reach=(std::max)(reach,(std::max)(edge.base.z,edge.tip.z)+edge.radius);
                }
            }
            path[0].reach=reach;
        }
    }
    return atlas;
}
#endif
