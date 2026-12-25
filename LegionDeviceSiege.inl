// Included in LegionDevice::Battle. A castle appointment is not a pose.
// Normal motor results never travel CPU->GPU. The native traversal motor
// alone gets a temporary place override (plus one release frame).
// An edge appointment is short-lived: a cut can retire its actual deck
// owner between the director's last decision and this physics step. Only
// verify that specific native exception here; ordinary rows probe on GPU.
bool SiegeMotorLease(EcsEntity actor,const EcsSimpleEnemyAiComponent& ai) const {
    if(world->HasTraversalMotorLease(actor))return true;
    const auto deck=ai.localStationDeckEdgeSupport;
    if(!ai.localStationActive || !deck.ownerKey ||
       ai.localStationArrival!=IsekaiLocalStationArrival::Mode::FinalAlignment)return false;
    const auto* pose=world->GetTransform(actor);
    const auto* support=world->GetGrounding(actor);
    if(!pose || !support || !support->grounded || !physics->IsQueryAvailable())return false;
    const auto feet=pose->position;
    PhysicsRaycastRequest down{};
    down.origin={feet.x,feet.y+.06f,feet.z};
    down.direction={0,-1,0};
    down.maxDistance=.12f;
    down.filter.includeTriggers=down.filter.includeCharacters=false;
    down.filter.ignoreOwnerKey=actor.id;
    down.filter.roleMask=1u<<static_cast<uint>(PhysicsColliderRole::Ground);
    auto hit=physics->Raycast(down);
    if(!hit.hit && deck.insetZ>feet.z && deck.insetZ-feet.z<=support->radius-.02f) {
        down.origin.z=deck.insetZ;
        hit=physics->Raycast(down);
    }
    return hit.hit && IsekaiLocalStationArrival::MatchesDeckEdgeFloor(deck,hit.ownerKey,
        hit.position.y-feet.y,hit.normal.y);
}

bool PostSiegeOrders(Frame& f) {
    for(uint i=0;i<c.actorCount;++i) {
        const auto actor=i<c.unitCount?roster[i]:hero;
        const auto* st=world->GetCombatStats(actor);
        if(!st)return false;
        auto& o=orders[i];
        o={};
        o.healthCeiling=st->alive?st->health:0.f;
        o.enemyRow=invalid;
        const auto now=st->arrows.Limited()?st->arrows.Remaining():invalid;
        auto& previous=quiverMirror[i];
        o.availableArrows=(now!=invalid && previous!=invalid && now>previous)?now-previous:0u;
        previous=now;
        if(i==c.unitCount)break;
        const auto* ai=world->GetSimpleEnemyAi(actor);
        if(!ai)return false;
        if(ai->localStationActive) {
            o.destination=ai->localStation;
            o.flags|=1;
        }
        if(!ai->enabled||ai->actionRecoveryOnly)o.flags|=2;
        const bool lease=st->alive && SiegeMotorLease(actor,*ai);
        if(lease || (st->alive && lastLease[i] && lastLease[i]==c.step)) {
            auto* pose=world->GetTransform(actor);
            if(!pose)return false;
            o.motorRoot=pose->position; o.motorFront=Front(*pose);
            o.flags|=4;
            if(lease)lastLease[i]=c.step+1;
        }
        const auto enemy=ai->cachedTarget;
        if(enemy.IsValid() && enemy.id==hero.id && enemy.generation==hero.generation)o.enemyRow=c.unitCount;
        else if(enemy.id<member.size()&&member[enemy.id]&&
            roster[member[enemy.id]-1].generation==enemy.generation)o.enemyRow=member[enemy.id]-1;
        if(ai->ranged)o.flags|=8;
        if(ai->localStationArrival==IsekaiLocalStationArrival::Mode::FinalAlignment)o.flags|=16;
    }
    std::memcpy(f.orders.mapped,orders.data(),orders.size()*sizeof(SiegeOrder));
    return true;
}

// Bounded diagnostics on the existing asynchronous station journal. Do
// not add a copy, fence, or per-step readback just to witness a landing.
struct SiegeFallSample {
    uint row=invalid, firstStep=0;
    float fromY=0.f;
};
std::array<SiegeFallSample,8> siegeFalls{};
size_t siegeFallsSeen=0;

void StationReceipt(const LegionEvent& e) {
    if(e.source>=c.unitCount || e.serial!=retired || e.sourceLife!=lives[e.source] ||
       !std::isfinite(e.position.x+e.position.y+e.position.z+e.direction.x+e.direction.y+e.direction.z+e.amount)) {
        ++invalidStates;return;
    }
    const auto actor=roster[e.source];
    auto* st=world->GetCombatStats(actor);
    auto* pose=world->GetTransform(actor);
    auto* ai=world->GetSimpleEnemyAi(actor);
    auto* support=world->GetGrounding(actor);
    if(!pose||!ai||!st||!st->alive||!support||retired<=lastLease[e.source]||SiegeMotorLease(actor,*ai))return;
    const bool grounded=(e.flags&1u)!=0;
    if(grounded!=support->grounded) {
        support->jumpBufferTimer=0.f;
        support->groundedGraceTimer=grounded?support->groundedGraceSeconds:0.f;
        if(grounded) {
            support->verticalVelocity=0.f;
            support->jumpCount=0;
            for(auto& sample:siegeFalls)if(sample.row==e.source) {
                std::printf("[LegionSiegeFall] visit=%llu actor=%u:%u landed=%u first=%u drop=%.3f position=(%.3f,%.3f,%.3f) support=%.3f\n",
                    static_cast<unsigned long long>(visit),actor.id,actor.generation,retired,sample.firstStep,
                    sample.fromY-e.position.y,e.position.x,e.position.y,e.position.z,e.amount);
                sample.row=invalid;
                break;
            }
        } else if(siegeFallsSeen<siegeFalls.size()) {
            siegeFalls[siegeFallsSeen++]={e.source,retired,pose->position.y};
            std::printf("[LegionSiegeFall] visit=%llu actor=%u:%u airborne=%u lastY=%.3f position=(%.3f,%.3f,%.3f)\n",
                static_cast<unsigned long long>(visit),actor.id,actor.generation,retired,
                pose->position.y,e.position.x,e.position.y,e.position.z);
        }
    }
    pose->position=e.position;
    pose->useRotationQuaternion=false;
    pose->rotationEulerRadians.y=e.direction.z;
    ai->locomotionVelocity={e.direction.x,0,e.direction.y};
    ai->desiredLocomotionVelocity=ai->locomotionVelocity;
    support->wasGrounded=support->grounded;
    support->grounded=grounded;
    support->groundY=e.amount;
    world->MarkTransformDirty(actor);
}
