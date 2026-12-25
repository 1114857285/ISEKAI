// In the live pose path only, after recorded pose/stain indices have been consumed.
// Do not touch the ECS, shadow/light clocks, active player or cinematic doubles.
if (!stageCast && (isekai::trial::siege() ? IsCloudbreakCastleActive() : gIsekaiRoamingEncounterRuntime.active)) {
    static std::vector<isekai::trial::ArmorySlot> slots;
    slots.clear();
    auto enlist=[&](const auto& actors,size_t split) {
        size_t index=0;
        for (auto actor:actors) {
            const bool second=index++>=split;
            if (!actor.id || actor.id==gGameplayPlayerEntity.id) continue;
            const auto* tactic=gGameWorld.GetBattlefieldTactic(actor);
            if (const auto* pose=gGameWorld.GetTransform(actor))
                slots.push_back({actor.id,tactic?unsigned(tactic->role):0u,second,pose->position});
        }
    };
    const bool city=isekai::trial::siege();
    if(city)enlist(gCloudbreakCastle.Actors().Actors(),IsekaiCastleBattle::kAttackerCount);
    else {
        const auto& match=gIsekaiRoamingEncounterRuntime;
        enlist(match.activeAllies,match.activeAllies.size());
        enlist(match.activeEnemies,0);
    }
    DirectX::XMFLOAT3 eye;
    DirectX::XMStoreFloat3(&eye,gMainCamera.mPosition);
    const auto* followed=gGameWorld.GetTransform(gGameplayPlayerEntity);
    isekai::trial::dress(gBattlefieldVoxelRigInstances,slots,eye,
        city?DirectX::XMFLOAT3{IsekaiCastleMap::kWorldOriginX,0,IsekaiCastleMap::kWorldOriginZ} :
             DirectX::XMFLOAT3{IsekaiSandboxScale::EncounterTestOriginX,0,IsekaiSandboxScale::EncounterTestOriginZ},
        followed?followed->position:eye);
}
