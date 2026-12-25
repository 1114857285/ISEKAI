// Included in LegionDevice::Battle. The only CPU actor in this bridge is the
// actual player. No soldier poses, health arrays or contacts leave the device.
static constexpr std::size_t HeroOffset =
    (sizeof(LegionUnit) + 512u*sizeof(Body) + 255u) & ~std::size_t(255u);
LegionHeroPose pendingHeroPose{};
std::vector<EcsGameplayEvent> heroFeedback;
float heroHealthBefore=0.f;

// Called after the ordinary detector has validated the held surface and
// sampled its real active interval, before an expiring hitbox is removed.
// No live hitbox pointer, animation handle or mesh survives this callback.
void CaptureHeroStrike(const EcsHitboxComponent& hit, const EcsCombatWeaponPose* samples,
    std::size_t count, float stop) {
    if (!stepReady || hit.owner.id!=hero.id || hit.owner.generation!=hero.generation ||
        !hit.active || !hit.actionSerial || count>14 || count==1 || (count && !samples)) return;
    const auto* a=world->GetCombatActionState(hero);
    const auto* tr=world->GetTransform(hero);
    if (!a || !tr || a->actionSerial!=hit.actionSerial || a->current!=hit.combatAction) return;
    LegionHeroPose next{};
    next.serial=hit.actionSerial; next.attack=static_cast<uint>(hit.combatAction);
    next.direction=a->committedMoveDirection;
    next.worldStop=std::isfinite(stop)?stop:1.e30f;
    next.sampleCount=static_cast<uint>(count);
    using Action=EcsCombatActionId;
    const auto action=hit.combatAction;
    if (action==Action::SpearJab || action==Action::SpearAdvance || action==Action::HalberdPoint)
        next.flags|=1u;
    if (a->activeCombatArt!=EcsPlayerCombatArtId::None &&
        (action==Action::EnemySweep || action==Action::EnemyGroundSlam || action==Action::EnemyWhirlwind))
        next.flags|=2u;
    auto& d=next.strike;
    d.duration=a->duration; d.startup=a->startup; d.active=a->active;
    // This already includes loadout, combat art and shield-sword impact
    // adjustments. Applying player multipliers a second time changes gameplay.
    d.damage=hit.damage; d.knockback=hit.knockback; d.stun=hit.hitStun;
    d.hitStop=hit.hitStopSeconds; d.protection=hit.targetInvulnerableSeconds;
    d.center=hit.localCenter;
    d.extent={std::abs(hit.halfExtents.x*tr->scale.x),std::abs(hit.halfExtents.y*tr->scale.y),
        std::abs(hit.halfExtents.z*tr->scale.z)};
    for (std::size_t k=0;k<count;++k) {
        const auto& src=samples[k];
        if (!src.bladeCount || src.bladeCount>2 || src.bladeCount!=samples[0].bladeCount ||
            src.signature!=samples[0].signature) return;
        auto& dst=next.edge[k];
        dst.count=static_cast<uint>(src.bladeCount);
        dst.base0=src.blades[0].base; dst.tip0=src.blades[0].tip; dst.radius0=src.blades[0].radius;
        dst.base1=src.blades[1].base; dst.tip1=src.blades[1].tip; dst.radius1=src.blades[1].radius;
        for (std::size_t j=0;j<src.bladeCount;++j) {
            const auto& edge=src.blades[j];
            for (const auto& endpoint : {edge.base,edge.tip}) {
                const float dx=endpoint.x-tr->position.x, dz=endpoint.z-tr->position.z;
                next.reach=(std::max)(next.reach,std::sqrt(dx*dx+dz*dz)+edge.radius);
            }
        }
    }
    pendingHeroPose=next;
}

void RecordHero(Frame& frame, LegionUnit& input, float /*delta*/) {
    if (!initialized) heroHealthBefore=input.hp;
    if (pendingHeroPose.serial!=input.serial || pendingHeroPose.attack!=input.action)
        pendingHeroPose={};
    BuildLegionHeroGuard(*world,hero,input,pendingHeroPose);
    std::memcpy(static_cast<uint8_t*>(frame.upload.mapped)+HeroOffset,&pendingHeroPose,sizeof(pendingHeroPose));
    pendingHeroPose={};
}

// BeginFrame retires a previous GPU step before the ECS clears the previous
// gameplay frame. Publish after that clear, once, in UpdateCombatFeedback.
void PublishHeroFeedback() {
    for (const auto& event:heroFeedback) world->QueueGameplayEvent(event);
    heroFeedback.clear();
}

bool ConsumeHero(const LegionEvent& e,EcsEntity source,EcsEntity target) {
    const bool receiving=e.target==c.unitCount;
    if ((!receiving && e.source!=c.unitCount) ||
        (e.kind!=1u && e.kind!=2u && e.kind!=3u && e.kind!=11u)) return false;
    if (!source.IsValid() || !target.IsValid() || !world->IsAlive(hero)) return true;
    auto* targetStats=world->GetCombatStats(target);
    if (!targetStats) return true;
    auto* action=world->GetCombatActionState(hero);
    const bool projectile=(e.flags&256u)!=0u;
    const bool blocked=e.kind==2u, stopped=e.kind==11u, died=e.kind==3u;
    const auto id=static_cast<EcsCombatActionId>(e.action);
    const bool sameSwing=!receiving && !projectile && action && action->current==id && action->actionSerial==e.serial;
    const float stop=static_cast<float>((e.flags>>14)&511u)/4000.f;
    const float len=std::hypot(e.direction.x,e.direction.z);
    const float3 away=len>1.e-5f?float3{e.direction.x/len,0,e.direction.z/len}:float3{0,0,1};
    EcsGameplayEvent event{};
    event.actor=source; event.target=target; event.actionSerial=e.serial; event.combatAction=id;
    event.impactDelivery=projectile?EcsImpactDelivery::Projectile:EcsImpactDelivery::Melee;
    event.contactPoint=e.position;
    if (died) event.contactPoint.y+=.95f; // death receipt carries the corpse root
    event.contactNormal={-e.direction.x,-e.direction.y,-e.direction.z};
    event.hasContact=true; event.authoredHitStop=stop;
    event.value=e.amount; event.hasHealthDelta=true;
    event.healthAfter=event.healthBefore=targetStats->health;
    if (blocked || stopped) {
        if (blocked && receiving) targetStats->shield.contactPulse=CharacterShieldDefense::kContactPulseSeconds;
        if (sameSwing) action->hitStopRemaining=(std::max)(action->hitStopRemaining,
            stopped?isekai::character::swordShield::kShoveStoppedAttackerHold:(std::min)(.055f,stop));
        event.type=EcsGameplayEvent::Type::CombatDamageIgnored;
        event.label=stopped?isekai::character::swordShield::kShoveStoppedLabel:
            (e.flags&1024u)?"ShieldBreakImpact":"ShieldBlockImpact";
        heroFeedback.push_back(event);
        EcsCombatPresentationEvent flash{};
        flash.kind=stopped?EcsCombatPresentationEventKind::ShieldShoveResistance:
            EcsCombatPresentationEventKind::ShieldContact;
        flash.actor=source; flash.target=target; flash.position=e.position;
        flash.normal=event.contactNormal; flash.direction=stopped?flash.normal:e.direction;
        flash.value=e.amount; flash.label=event.label; flash.showDebugMarker=false;
        flash.playerInvolved=true;
        flash.lifetime=stopped?.16f:CharacterShieldDefense::kContactNoticeSeconds;
        feedback.push_back(std::move(flash));
        return true;
    }
    if (receiving) {
        // Collect has already assigned the authoritative GPU health/shield
        // header. Apply the *reaction* to a copy, not a second damage event to
        // that health. The ordinary character motor spends the push exactly
        // once and handles walls/terrain; never translate the transform here.
        const float stun=static_cast<float>(e.aux>>16u)/4096.f;
        const float push=static_cast<float>(e.aux&65535u)/65535.f;
        const float protection=static_cast<float>(e.flags>>23u)/1000.f;
        auto side=static_cast<isekai::character::ImpactSide>((e.flags>>11u)&7u);
        EcsCombatStatsComponent local=*targetStats;
        local.health=died?e.amount:(std::max)(heroHealthBefore,e.amount+.0001f);
        event.healthBefore=local.health;
        CharacterContactExecution::CommitCharacterImpact(local,action,e.amount,stun,protection,away,push,side);
        event.healthAfter=heroHealthBefore=local.health;
        targetStats->lastDamage=local.lastDamage;
        targetStats->hitStunRemaining=local.hitStunRemaining;
        targetStats->invulnerableRemaining=local.invulnerableRemaining;
        targetStats->hitFlashRemaining=local.hitFlashRemaining;
        if (action) {
            action->shieldGuardRequested=false;
            action->bowDraw={}; action->bowReleaseBuffered=false;
        }
        if (auto* box=world->GetHitbox(hero)) box->active=false;
        if (died) {
            targetStats->deathTimer=0.f;
            if (auto* box=world->GetHurtbox(hero)) box->enabled=false;
        }
    } else {
        event.healthBefore=targetStats->health+e.amount;
        if (sameSwing && id==EcsCombatActionId::SwordThrust && e.amount>0.f)
            action->cancelWindowStart=(std::min)(action->cancelWindowStart,isekai::character::swordShield::kThrustHitReturn);
    }
    if (died) {
        if (auto* lock=world->GetCombatLockOn(hero); lock && (receiving ||
            (lock->target.id==target.id && lock->target.generation==target.generation))) {
            lock->target={}; lock->locked=false;
        }
    }
    // The original event path drives HUD numbers, action-serial scoped hit
    // stop, camera response and kill attribution. Do not also queue a generic
    // presentation event for the same body impact.
    event.type=EcsGameplayEvent::Type::CombatHit;
    event.label=projectile?"ProjectileHit":"CombatHit";
    if (GetEnvironmentVariableW(L"DX12_ISEKAI_LEGION_CONTACT_TRACE",nullptr,0)>1)
        std::printf("[LegionHero] step=%u serial=%u source=%u target=%u life=%u hp=%.3f->%.3f damage=%.3f\n",
            retired,e.serial,source.id,target.id,e.targetLife,event.healthBefore,event.healthAfter,e.amount);
    heroFeedback.push_back(event);
    event.type=EcsGameplayEvent::Type::CombatDamage;
    event.label=projectile?"ProjectileDamage":"CombatDamage";
    heroFeedback.push_back(event);
    if (died) {
        event.type=EcsGameplayEvent::Type::CombatDeath;
        event.label="CombatDeath";
        heroFeedback.push_back(event);
    }
    return true;
}
