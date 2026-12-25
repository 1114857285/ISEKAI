// AI_NAV_SIEGE_ARENA_BATTLE_LOOP
// Scene callbacks: actual fixed-step progression, combat event fanout and human result controls.
#include "IsekaiMistbankLocation.h"
#include "IsekaiSiegeCastleAdmission.h"
#include "IsekaiCastleWithdrawal.h"
static void ObserveCloudbreakExposedArrow(CloudbreakTravel& travel,const EcsGameplayEvent& event,uint64_t step) {
	if (!CloudbreakFieldCoverWitnessEnabled() || event.type!=EcsGameplayEvent::Type::CombatDamage ||
		event.impactDelivery!=EcsImpactDelivery::Projectile || !event.creationSerial ||
		!event.hasContact || !event.hasHealthDelta || !(event.healthAfter<event.healthBefore) ||
		event.combatAction!=EcsCombatActionId::EnemyShoot ||
		!IsCloudbreakWallBow(event.actor)) return;
	using namespace IsekaiCastleMap;
	const auto* pose=gGameWorld.GetTransform(event.target);
	if (!pose) return;
	for (std::size_t i=0;i<kFieldScreens.size();++i) {
		const auto& screen=kFieldScreens[i];
		const auto x=pose->position.x-kWorldOriginX, z=pose->position.z-kWorldOriginZ;
		const auto lateral=std::fabs(x-screen.x);
		const float rear=screen.z-z;
		// Observe actual HP loss on the neighbouring bypass, not a shot
		// that merely passed near the panel or a victim still in its shadow.
		if (travel.screenExposedHits[i]>=12u || !(rear>=.30f && rear<=3.f) ||
			!(lateral>kFieldScreenWidthMeters*.5f+.34f && lateral<=kFieldScreenWidthMeters*.5f+2.20f)) continue;
		++travel.screenExposedHits[i];
		std::printf("[CloudbreakScreenExposedHit] visit=%llu step=%llu screen=%zu arrow=%llu shooter=%u:%u actor=%u:%u "
			"feet=(%.5f,%.5f,%.5f) hit=(%.5f,%.5f,%.5f) hp=%.3f->%.3f\n",
			static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(step),i,
			static_cast<unsigned long long>(event.creationSerial),event.actor.id,event.actor.generation,
			event.target.id,event.target.generation,pose->position.x,pose->position.y,pose->position.z,
			event.contactPoint.x,event.contactPoint.y,event.contactPoint.z,event.healthBefore,event.healthAfter);
		std::fflush(stdout); // bounded witness feeds the ordinary follow-up walk
	}
}

static void RecordCloudbreakBowDamage(CloudbreakTravel& travel,const EcsGameplayEvent& event,std::uint64_t nativeStep) {
	using namespace IsekaiCastleBattle;
	const auto record=[&](CloudbreakTravel::WallBowEvidence& bow) {
		++bow.hits;
		bow.eventSequence=event.sequence;
		bow.projectileSerial=event.creationSerial;
		bow.shooter=event.actor;
		bow.victim=event.target;
	};
	if (!event.actor.IsValid() || !event.target.IsValid()) return;
	if (IsCloudbreakWallBow(event.actor)) { record(travel.wallBows); return; }
	const auto& roster=gCloudbreakCastle.Actors();
	const auto& actors=roster.Actors();
	const auto& slots=roster.Slots();
	const auto same=[](EcsEntity a,EcsEntity b) { return a.id==b.id && a.generation==b.generation; };
	for (std::size_t i=0;i<kAttackerCount;++i) {
		const auto& slot=slots[i];
		if (!IsekaiCastleMap::HasAssaultBowPost(slot) || !same(actors[i],event.actor)) continue;
		if (std::none_of(actors.begin()+kAttackerCount,actors.end(),[&](EcsEntity a) { return same(a,event.target); })) return;
		const auto wing=IsekaiCastleMap::AssaultBowWing(slot);
		if (wing) gCloudbreakFrontline.WitnessCrestCoverDamage(gGameWorld,slot,event,nativeStep);
		record(travel.assaultBows[wing ? *wing+1 : 0]);
		if (const auto* pose=gGameWorld.GetTransform(event.target)) {
			const auto& p=pose->position;
			// Classification uses the defender's observed feet, never the arrow tip.
			const auto inSector=[&](std::size_t lane) { return std::isfinite(IsekaiCastleMap::LadderCoverFocus(lane).Score(p.x,p.y,p.z)); };
			if (wing) {
				if (inSector(*wing)) ++travel.assaultBowLadderHits[*wing];
			} else {
				for (std::size_t lane=0;lane<travel.assaultCentreLadderHits.size();++lane)
					if (inSector(lane)) ++travel.assaultCentreLadderHits[lane];
			}
		}
		return;
	}
}

static std::optional<IsekaiCastleMap::Point> ReadHighridgeWardFloor(EcsEntity actor) {
	const auto* pose=gGameWorld.GetTransform(actor);
	const auto* support=gGameWorld.GetGrounding(actor);
	if (!pose || !support || !support->grounded || gGameWorld.TraversalLandingPending(actor)) return {};
	using namespace IsekaiCastleMap;
	const Point feet{pose->position.x-kWorldOriginX,pose->position.y,pose->position.z-kWorldOriginZ};
	const bool breach=gCloudbreakMasonry.RouteOpen();
	const auto where=IsekaiCastleBattle::ReadFrontPresence(feet,true,false,breach,&IsekaiHighridgePerimeter::For(breach));
	return where.place==IsekaiCastleBattle::FrontPlace::Court ? std::optional{feet} : std::nullopt;
}

static IsekaiMistbankLocation::Venue ReadMistbankPlayerLocation(EcsEntity actor,const EcsTransformComponent* pose) {
	using namespace IsekaiMistbankLocation;
	if (!pose || !gGameWorld.IsAlive(actor) || gScenePhysics.scene!=IsekaiCastleMap::kLayer ||
		!gPhysicsWorld.IsQueryAvailable()) return Venue::Unknown;
	const auto* ground=gGameWorld.GetGrounding(actor);
	if (!ground || !ground->grounded || gGameWorld.TraversalLandingPending(actor)) return Venue::Unknown;
	const auto at=pose->position;
	if (!std::isfinite(at.x) || !std::isfinite(at.y) || !std::isfinite(at.z)) return Venue::Unknown;
	PhysicsRaycastRequest ray{};
	ray.origin={at.x,at.y+kProbeLift,at.z};
	ray.direction={0,-1,0}; ray.maxDistance=kProbeLength;
	ray.filter.ignoreOwnerKey=actor.id;
	ray.filter.includeCharacters=ray.filter.includeTriggers=false;
	const auto hit=gPhysicsWorld.Raycast(ray);
	if (!hit.hit || !hit.ownerKey || hit.role!=PhysicsColliderRole::Ground) return Venue::Unknown;
	Observation observation{{at.x-IsekaiCastleMap::kWorldOriginX,at.y,at.z-IsekaiCastleMap::kWorldOriginZ},
		hit.position.y,hit.normal.y,true,false};
	if (hit.ownerKey==IsekaiCastleMap::kTerrainOwner) observation.support=Support::Terrain;
	else {
		const auto current=[&](EcsEntity entity) {
			if (hit.ownerKey!=entity.id || !gGameWorld.IsAlive(entity)) return false;
			const auto* collider=gGameWorld.GetCollider(entity);
			return collider && collider->enabled && !collider->isTrigger && collider->role==PhysicsColliderRole::Ground;
		};
		if (current(gCloudbreakMasonry.DeckCap())) observation.support=Support::BreachDeck;
		else if (gCloudbreakMasonry.RouteOpen() && current(gCloudbreakMasonry.Wall())) observation.support=Support::BreachRubble;
		else {
			const auto root=gCloudbreakCastle.Structure().GroundRoot(gGameWorld,hit.ownerKey);
			if (const auto* name=root.IsValid() ? gGameWorld.GetName(root) : nullptr) {
				observation.support=Support::OwnedStructure;
				observation.part=name->name;
			}
		}
	}
	return Resolve(observation);
}

static void PublishHighridgeWardContact(CloudbreakTravel& travel,const EcsGameplayEvent& event) {
	using namespace IsekaiCastleBattle;
	if (travel.siegeMap!=IsekaiSiegeTestMaps::Map::Castle || !event.hasContact ||
		!(event.impactDelivery==EcsImpactDelivery::Melee ||
			(event.impactDelivery==EcsImpactDelivery::Projectile && event.creationSerial))) return;
	const auto feet=ReadHighridgeWardFloor(event.target);
	if (!feet) return;
	const auto street=IsekaiSiegeHighridgeWard::StreetAt(*feet);
	if (!street) return;
	const auto& actors=gCloudbreakCastle.Actors().Actors();
	const auto find=[&](EcsEntity actor) {
		return actor.IsValid() ? std::find_if(actors.begin(),actors.end(),[&](EcsEntity current) {
			return current.id==actor.id && current.generation==actor.generation;
		}) : actors.end();
	};
	const auto source=find(event.actor),target=find(event.target),mid=actors.begin()+kAttackerCount;
	const bool opponents=source!=actors.end() && target!=actors.end() && ((source<mid)!=(target<mid));
	travel.wardContactReport.Observe({event.domainVisit,event.sequence,street,true,true,opponents,event.healthBefore,event.healthAfter});
}

static void PublishCloudbreakEquipmentHits(CloudbreakTravel& travel, uint64_t nativeStep) {
	using namespace IsekaiCastleBattle;
	const bool recordAiTrace=gAiRuntimeHost.IsEnabled();
	const auto assets=gCloudbreakWorks.RecapAssets();
	std::array<WorksEntityKey,kWorksAssets> keys{};
	for (size_t i=0;i<keys.size();++i) keys[i]={assets[i].id,assets[i].generation};
	for (const auto& event : gGameWorld.GetGameplayEventsAfter(travel.equipmentFeedback.Cursor(),4096)) {
		if (event.type!=EcsGameplayEvent::Type::WorldTargetDamaged) {
			if (event.type==EcsGameplayEvent::Type::CombatDamage && event.hasHealthDelta &&
				event.healthAfter<event.healthBefore && event.domain==EcsGameplayEventDomain::CloudbreakPractice &&
				event.domainVisit==travel.identity) {
				PublishHighridgeWardContact(travel,event);
				if (event.impactDelivery==EcsImpactDelivery::Projectile && event.creationSerial) {
					if (event.combatAction==EcsCombatActionId::EnemyShoot || event.playerArrowRelease)
						gCloudbreakFrontline.ReportLadderArrowHit(gGameWorld,event);
					if (recordAiTrace) {
						ObserveCloudbreakExposedArrow(travel,event,nativeStep);
						RecordCloudbreakBowDamage(travel,event,nativeStep);
						gCloudbreakFrontline.WitnessWallSupplyArrowDamage(event,nativeStep);
					}
				} else if (recordAiTrace && event.impactDelivery==EcsImpactDelivery::Melee) {
					gCloudbreakFrontline.WitnessWallArcherSwordDamage(event,nativeStep);
					gCloudbreakFrontline.WitnessCounterpushMeleeDamage(gGameWorld,event,nativeStep);
				}
			}
			travel.equipmentFeedback.AdvanceCursor(event.sequence);
			continue;
		}
		const auto* durability=gGameWorld.GetDamageableWorld(event.target);
		const auto hit=travel.equipmentFeedback.Observe({event.sequence,durability ? durability->siegeRound : 0,
			{event.target.id,event.target.generation},true,event.hasContact,event.hasHealthDelta,
			event.healthBefore,event.healthAfter,event.value},keys);
		if (!hit) continue;
		const auto* targetLabel=kWorksKeys[static_cast<size_t>(hit->asset)];
		if (hit->firstLoss) {
			std::printf("[CloudbreakVisit] equipment_lost=%llu step=%llu asset=%s event=%llu\n",
				static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(nativeStep),
				targetLabel,static_cast<unsigned long long>(event.sequence));
			std::fflush(stdout);
		}
		if (!recordAiTrace) continue;
		std::ostringstream data;
		data << "{\"visitId\":" << travel.identity << ",\"physicsStep\":" << nativeStep
			<< ",\"sequence\":" << event.sequence << ",\"target\":\"" << targetLabel
			<< "\",\"targetId\":" << event.target.id << ",\"targetGeneration\":" << event.target.generation
			<< ",\"actorId\":" << event.actor.id << ",\"actorGeneration\":" << event.actor.generation
			<< ",\"creationSerial\":" << event.creationSerial << ",\"actionSerial\":" << event.actionSerial
			<< ",\"durabilityBefore\":" << event.healthBefore << ",\"durabilityAfter\":" << event.healthAfter
			<< ",\"firstLoss\":" << AiBridgeBool(hit->firstLoss)
			<< ",\"nativeContact\":\"" << AiBridgeEscapeJson(event.label) << "\"}";
		AiRuntimeTraceEvent trace{};
		trace.frameId=gAiBridgeFrameCounter;
		trace.fixedTick=nativeStep;
		trace.timeSeconds=gAiBridgeRuntimeSeconds;
		trace.phase="Gameplay";
		trace.system="Cloudbreak";
		trace.entity=std::to_string(event.target.id);
		trace.event="cloudbreak_equipment_damaged";
		trace.reason="native_world_damage_committed";
		trace.correlationId="cloudbreak:"+std::to_string(travel.identity)+":"+std::to_string(event.sequence);
		trace.dataJson=data.str();
		gAiRuntimeHost.PublishTraceEvent(trace);
	}
}

static void SeedHighridgeWardTrial(CloudbreakTravel& travel,std::uint64_t step) {
	using namespace IsekaiHighridgeWardTrial;
	using namespace IsekaiCastleBattle;
	if (!IsekaiArenaAutomationInputOnly() || GetEnvironmentFlag(L"DX12_ISEKAI_SESSION_SAVE",true) ||
		travel.side!=Side::Defenders ||
		IsekaiSiegeTestMaps::Selected()!=IsekaiSiegeTestMaps::Map::Castle) return;
	const auto test=Parse(GetEnvironmentPath(L"DX12_ISEKAI_HIGHRIDGE_WARD_TRIAL"));
	if (test==Case::Off) return;
	const auto& roster=gCloudbreakCastle.Actors();
	const auto& slots=roster.Slots();
	EcsEntity opponent{};
	for (std::size_t i=0;i<kAttackerCount;++i) if (!slots[i].player && slots[i].role==Role::Assault) {
		const auto actor=roster.Actors()[i];
		const auto* ai=gGameWorld.GetSimpleEnemyAi(actor);
		if (ai && ai->enabled && !ai->ranged) { opponent=actor; break; }
	}
	if (!opponent.IsValid()) {
		std::printf("[HighridgeWardTrial] case=%s visit=%llu result=failed reason=no_opponent\n",
			Name(test),static_cast<unsigned long long>(travel.identity));
		std::fflush(stdout);
		return;
	}
	auto& proof=travel.wardTrial;
	proof.test=test; proof.attacker=opponent; proof.seedStep=step;
	const auto recent=gGameWorld.GetRecentGameplayEvents(1);
	proof.cursor=recent.empty() ? 0 : recent.back().sequence;
	auto a=IsekaiCastleMap::ToWorld(ActorStart(test));
	const auto b=IsekaiCastleMap::ToWorld(DefenderStart());
	PhysicsRaycastRequest seat{};
	seat.origin={a.x,a.y+.28f,a.z};
	seat.direction={0,-1,0};
	seat.maxDistance=.54f;
	seat.filter.includeCharacters=seat.filter.includeTriggers=false;
	const auto support=gPhysicsWorld.Raycast(seat);
	const bool correctOwner=test==Case::SameRoom ?
		gCloudbreakCastle.Structure().OwnsGround(gGameWorld,support.ownerKey) :
		support.ownerKey==IsekaiCastleMap::kTerrainOwner;
	auto* ground=gGameWorld.GetGrounding(opponent);
	if (!ground || !support.hit || !correctOwner || support.normal.y<.80f ||
		support.role!=PhysicsColliderRole::Ground || std::fabs(support.position.y-a.y)>.03f) {
		proof.terminal=true;
		std::printf("[HighridgeWardTrial] case=%s visit=%llu result=failed reason=start_support_missing owner=%llu role=%u normal_y=%.4f expected_y=%.4f actual_y=%.4f\n",
			Name(test),static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(support.ownerKey),
			static_cast<unsigned>(support.role),support.normal.y,a.y,support.position.y);
		std::fflush(stdout);
		return;
	}
	a.y=support.position.y;
	WarpIsekaiGameplayPlayer(opponent,{a.x,a.y,a.z},1.57f,0.f,true);
	// Same real floor publication as the normal roster release. NPC
	// support-only steering cannot settle an unassigned airborne NPC.
	ground->groundY=a.y;
	ground->grounded=ground->wasGrounded=true;
	WarpIsekaiGameplayPlayer(travel.player,{b.x,b.y+.028f,b.z},3.14159f,0.f,true);
	AlignIsekaiEncounterCameraToYaw(travel.player,3.14159f);
	gGameWorld.UpdateWorldTransforms();
	SyncPhysicsBodiesForCurrentEcsState();
	gCloudbreakFrontline.ArmHighridgeWardTrial(opponent,travel.player);
	std::printf("[HighridgeWardTrial] case=%s visit=%llu seed_step=%llu attacker=%u:%u defender=%u:%u\n",
		Name(test),static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(step),
		opponent.id,opponent.generation,travel.player.id,travel.player.generation);
	std::fflush(stdout);
}

static void ObserveHighridgeWardTrial(CloudbreakTravel& travel,std::uint64_t step) {
	using namespace IsekaiHighridgeWardTrial;
	auto& proof=travel.wardTrial;
	if (proof.terminal || proof.test==Case::Off) return;
	const auto finish=[&](bool passed,const char* reason,const EcsGameplayEvent* damage=nullptr) {
		proof.terminal=true;
		std::printf("[HighridgeWardTrial] case=%s visit=%llu result=%s reason=%s step=%llu door=%d walked=%.3f damage_event=%llu hp_before=%.2f hp_after=%.2f\n",
			Name(proof.test),static_cast<unsigned long long>(travel.identity),passed ? "passed" : "failed",reason,
			static_cast<unsigned long long>(step),proof.door ? static_cast<int>(*proof.door) : -1,proof.distance,
			static_cast<unsigned long long>(damage ? damage->sequence : 0),
			damage ? damage->healthBefore : 0.f,damage ? damage->healthAfter : 0.f);
		std::fflush(stdout);
	};
	if (step-proof.seedStep>780) { finish(false,"fixed_step_budget"); return; }
	const auto* attacker=gGameWorld.GetTransform(proof.attacker);
	const auto* defender=gGameWorld.GetTransform(travel.player);
	const auto* af=gGameWorld.GetGrounding(proof.attacker);
	const auto* df=gGameWorld.GetGrounding(travel.player);
	if (!attacker || !defender || !af || !df) { finish(false,"lost_actor"); return; }
	const auto local=[](const DirectX::XMFLOAT3& p) {
		return Point{p.x-IsekaiCastleMap::kWorldOriginX,p.y,p.z-IsekaiCastleMap::kWorldOriginZ};
	};
	const auto a=local(attacker->position),b=local(defender->position);
	if (!proof.initialized) {
		if (step-proof.seedStep==30 && (!af->grounded || !df->grounded)) {
			std::printf("[HighridgeWardTrial] case=%s visit=%llu waiting_support attacker=%u defender=%u attacker_y=%.3f defender_y=%.3f\n",
				Name(proof.test),static_cast<unsigned long long>(travel.identity),af->grounded ? 1u : 0u,df->grounded ? 1u : 0u,a.y,b.y);
		}
		if (!af->grounded || !df->grounded) return;
		const auto los=CombatWorldObstruction::Query(&gPhysicsWorld,proof.attacker.id,travel.player.id,
			{attacker->position.x,attacker->position.y+1.05f,attacker->position.z},
			{defender->position.x,defender->position.y+1.05f,defender->position.z});
		const bool same=proof.test==Case::SameRoom;
		const bool initialRoom=IsekaiSiegeHighridgeWard::RoomAt(a)==Forge;
		if (IsekaiSiegeHighridgeWard::RoomAt(b)!=Forge || initialRoom!=same ||
			los.status!=(same ? CombatWorldObstruction::Status::Clear : CombatWorldObstruction::Status::Blocked)) {
			finish(false,"wrong_native_start"); return;
		}
		proof.initialized=true;
		std::printf("[HighridgeWardTrial] case=%s visit=%llu initial_los=%s blocker=%llu\n",Name(proof.test),
			static_cast<unsigned long long>(travel.identity),same ? "clear" : "blocked",
			static_cast<unsigned long long>(los.blocker.ownerKey));
	}
	if (proof.previous) {
		const auto old=*proof.previous;
		const float hop=std::hypot(old.x-a.x,old.z-a.z);
		if (hop>.45f) { finish(false,"discontinuous_actor_motion"); return; }
		proof.distance+=hop;
		if (!proof.door && af->grounded) proof.door=CrossedForgeDoor(old,a);
	}
	proof.previous=a;
	for (const auto& event:gGameWorld.GetGameplayEventsAfter(proof.cursor,4096)) {
		proof.cursor=event.sequence;
		if (event.type!=EcsGameplayEvent::Type::CombatDamage || !event.hasHealthDelta ||
			!(event.healthAfter<event.healthBefore) || event.domain!=EcsGameplayEventDomain::CloudbreakPractice ||
			event.domainVisit!=travel.identity || event.target.id!=travel.player.id ||
			event.target.generation!=travel.player.generation) continue;
		if (event.actor.id!=proof.attacker.id || event.actor.generation!=proof.attacker.generation ||
			event.impactDelivery!=EcsImpactDelivery::Melee) { finish(false,"different_damage_source"); return; }
		const bool passed=IsekaiSiegeHighridgeWard::RoomAt(a)==Forge &&
			(proof.test==Case::SameRoom ? !proof.door && proof.distance>.50f : proof.door && proof.distance>5.f);
		finish(passed,passed ? "native_melee_damage" : "hit_before_required_path",&event);
		return;
	}
}

static void AdvanceCloudbreakFixedBattle(float dt) {
	using namespace IsekaiCastleBattle;
	if (!IsCloudbreakCastleActive() || dt <= 0.f) return;
	auto& travel=gCloudbreakTravel;
	const bool staged=gCloudbreakCastle.Phase()==VisitPhase::Staged;
	// Fallback telemetry counts frames, not substeps. This battle clock
	// advances only after the actual fixed pass, regardless of backend.
	const auto nativeStep=++travel.physicsStep;
	if (staged) {
		const auto* playerFeet=gGameWorld.GetTransform(travel.player);
		const auto* ground=gGameWorld.GetGrounding(travel.player);
		const bool queries=gPhysicsWorld.IsQueryAvailable();
		const bool footing=queries && playerFeet && ground && HasArrivalFooting(ground->grounded,playerFeet->position.y,ground->groundY);
		const bool sample=travel.deploymentSchedule.Advance(dt,footing);
		if (!travel.deploymentSchedule.Settled()) {
			if (travel.admissionAttemptStep) gCloudbreakWorks.ClearStagedWorksObservation();
			travel.admissionAttemptStep=0;
			travel.latestDeployment.reset();
			travel.admissionStage=queries ? AdmissionStage::Waiting : AdmissionStage::NativeQueries;
		}
		if (!sample) return;
		travel.admissionAttemptStep=nativeStep;
		travel.latestDeployment.reset();
		travel.admissionStage=gCloudbreakWorks.InspectStagedWorks(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),nativeStep);
		if (travel.admissionStage!=AdmissionStage::Ready) {
			const auto stage=travel.admissionStage;
			if (stage==AdmissionStage::ClosedGate) {
				travel.admissionFailures.Record(nativeStep,stage,gCloudbreakWorks.GateProbeFailure(),gCloudbreakWorks.GateProbeOwner());
			} else if (stage==AdmissionStage::WestLadder || stage==AdmissionStage::EastLadder) {
				const auto& dock=gCloudbreakWorks.DockPreflight(stage==AdmissionStage::WestLadder ? 0 : 1);
				travel.admissionFailures.Record(nativeStep,stage,dock.firstFailure,dock.blockerOwner);
			} else travel.admissionFailures.Record(nativeStep,stage,"staged_works_rejected");
			return;
		}
		const auto& intact=gCloudbreakMasonry.InspectIntact(gGameWorld,gPhysicsWorld,travel.player,nativeStep);
		if (!intact.Ready()) {
			travel.admissionStage=AdmissionStage::IntactWall;
			travel.admissionFailures.Record(nativeStep,travel.admissionStage,intact.firstFailure,intact.firstOwner);
			return;
		}
		travel.admissionStage=gCloudbreakCastle.TryEngage(gGameWorld,gPhysicsWorld,nativeStep,
				gCloudbreakWorks.DockPreflight(0),gCloudbreakWorks.DockPreflight(1),
				gCloudbreakWorks.AttackerWork(),gCloudbreakWorks.DefenderWork(),travel.latestDeployment,gCloudbreakWorks.DefenderArc());
		if (travel.admissionStage!=AdmissionStage::Ready) {
			const auto stage=travel.admissionStage;
			const auto& inspect=travel.latestDeployment;
			if (stage==AdmissionStage::Geometry && inspect) {
				travel.admissionFailures.Record(nativeStep,stage,inspect->geometry.firstFailure,inspect->geometry.firstOwner);
			} else if (stage==AdmissionStage::Formation && inspect && IsCurrentAdmissionProbe(nativeStep,inspect->roster.step)) {
				const auto& roster=inspect->roster;
				travel.admissionFailures.Record(nativeStep,stage,"roster_rejected",roster.contactOwner,roster.failedSlot,
					static_cast<unsigned>(roster.failure));
			} else travel.admissionFailures.Record(nativeStep,stage,"engage_rejected");
		} else {
			travel.admissionFailures={};
			gCloudbreakFrontline.Attach(gGameWorld,gCloudbreakCastle.Actors(),gCloudbreakWorks.Ladder(0),gCloudbreakWorks.Ladder(1));
			gCastleRift.Bind(gGameWorld,gCloudbreakCastle,gCloudbreakMasonry,travel.player,travel.identity);
			SeedHighridgeWardTrial(travel,nativeStep);
			// Battle-local shield state and defender quiver follow the active
			// visit. Campaign equipment slots and the original vitals stay intact.
			if (auto* playerStats=gGameWorld.GetCombatStats(travel.player)) {
				const auto* visual=gGameWorld.GetBattlefieldVoxelVisual(travel.player);
				const bool shieldEquipped=visual && visual->enabled &&
					(visual->equipmentMask & CharacterShieldDefense::kEquipmentBit)!=0u;
				playerStats->siegeGuardVisit=shieldEquipped ? travel.identity : 0;
				playerStats->shield=CharacterShieldDefense::FreshArenaShield(playerStats->shield,shieldEquipped);
				if (travel.side==Side::Defenders)
					playerStats->arrows=CombatArrowQuiver(IsekaiCastleMap::kWallArrowCapacity);
			}
			gCloudbreakWorks.SetFighting(gGameWorld,true);
			const auto& round=gCloudbreakCastle.CurrentRound();
			LogCloudbreakEntryTime(travel,"fighting");
			std::printf("[CloudbreakVisit] fighting=%llu step=%llu attack=%u defense=%u admission_checks=%u\n",
				static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(nativeStep),
				static_cast<unsigned>(round.Attackers().remaining),static_cast<unsigned>(round.Defenders().remaining),
				travel.deploymentSchedule.Checks());
			if (const auto& deployment=travel.latestDeployment) {
				const auto& geometry=deployment->geometry;
				std::printf("[CloudbreakBattlement] visit=%llu step=%llu passed=%u/%u archery_gaps=%u battery_gaps=%u\n",
					static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(nativeStep),
					geometry.passed,geometry.probes,geometry.battlementArcheryGaps,geometry.battlementBatteryGaps);
			}
			std::fflush(stdout);
			gGameUiSystem.ShowWorldFeedback(std::string(IsekaiSiegeTestMaps::Name(travel.siegeMap,CloudbreakText))+
				CloudbreakText("开战：长按互动撤退。", ": hold Interact to withdraw.",
				"、開戦。インタラクト長押しで撤退。"), GameUiColor{.81f,.88f,.68f,1.f}, 3.f, true);
		}
		return;
	}
	if (gCloudbreakCastle.Phase()!=VisitPhase::Fighting) return;
	ObserveHighridgeWardTrial(travel,nativeStep);
	const auto gateOpening=gCloudbreakWorks.CommitGateOpening(gGameWorld,gPhysicsWorld,[] {
		// Publish only. The open candidate is never used by a controller
		// step until the current-world sweeps succeed or the slab is restored.
		SyncPhysicsBodiesForCurrentEcsState();
	});
	if (gateOpening==GateOpeningResult::Opened) {
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("正门已打开，可以通行。", "Main gate open. Passage clear.",
			"正門が開き、通行できます。"),GameUiColor{.87f,.72f,.43f,1.f},3.f,true);
		std::printf("[CloudbreakVisit] gate_route_open step=%llu\n",static_cast<unsigned long long>(nativeStep));
	} else if (gateOpening==GateOpeningResult::Blocked) {
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("正门仍受阻，不能通行。", "Main gate blocked. No passage.",
			"正門に障害があり、通行できません。"),GameUiColor{.96f,.54f,.28f,1.f},3.f,true);
		std::fprintf(stderr,"[CloudbreakVisit] gate_remains_sealed step=%llu first=%s body=%llu\n",
			static_cast<unsigned long long>(nativeStep),gCloudbreakWorks.GateProbeFailure(),
			static_cast<unsigned long long>(gCloudbreakWorks.GateProbeOwner()));
	}
	gCloudbreakWorks.InspectDocks(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),nativeStep);
	// Finish world consequences from this actual combat step before freezing
	// the same step's casualties and world targets into the recap.
	using namespace IsekaiCastleBreach;
	const auto rift=gCastleRift.Update(gGameWorld,gPhysicsWorld,nativeStep,dt,
		gCloudbreakWorks.GateVerifiedOpen(),gCloudbreakMasonry.RouteOpen(),[]{SyncPhysicsBodiesForCurrentEcsState();});
	if(rift.changed && gCloudbreakWorks.ReleaseUnsupportedAttachments(gGameWorld,gPhysicsWorld))
		SyncPhysicsBodiesForCurrentEcsState();
	if (rift.passageChanged && !gCastleRift.probe.Passages().empty())
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("城墙已贯通，步兵可以通过。","Breach open to infantry.","城壁に歩兵が通れる突破口が開いた。"),
			GameUiColor{.95f,.78f,.41f,1.f},2.4f,true);
	else if (rift.changed && gCastleRift.probe.Passages().empty())
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("墙体破损，尚不能通行。","Wall damaged. No clear passage yet.","城壁が崩れたが、まだ通れない。"),
			GameUiColor{.91f,.74f,.52f,1.f},1.8f,true);
	const auto breach=gCastleRift.walls.BayEdited()?MasonryOpening::NoChange:gCloudbreakMasonry.AdvanceOpening(gGameWorld,gPhysicsWorld,gCloudbreakWorks,
		travel.player,nativeStep,travel.equipmentFeedback.Cursor(),[] {
		// Candidate and rollback are published before another motor step.
		SyncPhysicsBodiesForCurrentEcsState();
	});
	if (breach==MasonryOpening::Opened) {
		gGameUiSystem.ShowWorldFeedback(CloudbreakText(
			"西墙已破，碎石路可通行。","West wall breached. Rubble lane is open.","西壁が崩れ、突破口を通行できます。"),
			GameUiColor{.87f,.72f,.43f,1.f},3.f,true);
		std::printf("[CloudbreakVisit] masonry_route_open step=%llu\n",static_cast<unsigned long long>(nativeStep));
	} else if (breach==MasonryOpening::Blocked) {
		gGameUiSystem.ShowWorldFeedback(gCloudbreakMasonry.RetryWork().Pending() ? CloudbreakText(
			"西墙破口被器械堵住；离开通道后重新检查。","Engine blocks the breach. Passage will be checked when it clears the lane.",
			"攻城兵器が突破口を塞いでいます。通路を離れた後、再確認します。") : CloudbreakText(
			"西墙仍不可通行。","West wall remains impassable.","西壁はまだ通れません。"),
			GameUiColor{.96f,.54f,.28f,1.f},3.f,true);
		const auto& receipt=gCloudbreakMasonry.LastReceipt();
		std::fprintf(stderr,"[CloudbreakVisit] masonry_remains_sealed step=%llu reason=%s body=%llu\n",
			static_cast<unsigned long long>(nativeStep),receipt.firstFailure ? receipt.firstFailure : "unknown",
			static_cast<unsigned long long>(receipt.firstOwner));
	}
	travel.equipmentFeedback.Tick(dt);
	travel.wardContactReport.Advance(dt);
	// Publish destroyed works before the round can freeze. No next fixed step
	// is guaranteed after the last enemy and a ladder/engine die together.
	if (gCloudbreakWorks.RetireDestroyedWorks(gGameWorld)) SyncPhysicsBodiesForCurrentEcsState();
	const bool forceRecap=gCloudbreakCastle.Actors().Preset()==RosterPreset::DefenderTrial &&
		GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_FORCE_RECAP",false);
	gCloudbreakCastle.UpdateAfterCombat(gGameWorld,nativeStep,forceRecap);
	if (gAiRuntimeHost.IsEnabled()) gCloudbreakFrontline.ObserveCounterpushAfterMotor(gGameWorld,travel.identity,nativeStep);
	if (gCloudbreakCastle.Phase()!=VisitPhase::Fighting) {
		PublishCloudbreakEquipmentHits(travel,nativeStep);
		FinishCloudbreakBattle(travel);
		return;
	}
	gCloudbreakWorks.ObserveRamBoundaryCases(gGameWorld,gPhysicsWorld,travel.identity,nativeStep);
	gCloudbreakWorks.Tick(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Actors(),gCloudbreakCastle.Structure(),
		gCloudbreakMasonry.RouteOpen(),gCloudbreakMasonry.DeckCap(),dt);
	PublishCloudbreakEquipmentHits(travel,nativeStep); // includes native ram damage during Tick
	gCloudbreakFrontline.Tick(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Actors(),gCloudbreakWorks,
		gCloudbreakCastle.Structure(),gCloudbreakMasonry.RouteOpen(),dt,gCastleRift.probe.Passages(),rift.changed);
}

static void UpdateCloudbreakTravel(const EcsInputSnapshot& input, const EcsInputSnapshot& humanInput,
	CloudbreakPhysicalInput physical, const GameUiPendingAction& menuAction, float dt) {
	using namespace IsekaiCastleBattle;
	if (!gCloudbreakTravel.departed) return;
	auto& travel=gCloudbreakTravel;
	const auto phase=gCloudbreakCastle.Phase();
	if (!IsCloudbreakCastleActive()) { ReturnFromCloudbreakCastle(); return; }
	if (phase==VisitPhase::Staged) {
		if (!travel.deploymentSchedule.Expired()) return;
		const auto& inspect=travel.latestDeployment;
		const auto stage=travel.admissionStage;
		std::fprintf(stderr,"[CloudbreakVisit] native_preflight stage=%s step=%llu geometry=%s roster=%s admission_checks=%u attempt_step=%llu\n",
			AdmissionStageKey(stage),static_cast<unsigned long long>(travel.physicsStep),
			inspect ? "measured" : "not_run",inspect && inspect->roster.step ? "measured" : "not_run",
			travel.deploymentSchedule.Checks(),static_cast<unsigned long long>(travel.admissionAttemptStep));
		if (inspect) {
			std::fprintf(stderr,"[CloudbreakVisit] geometry_preflight passed=%u/%u first=%s body=%llu\n",
				inspect->geometry.passed,inspect->geometry.probes,inspect->geometry.firstFailure ? inspect->geometry.firstFailure : "none",
				static_cast<unsigned long long>(inspect->geometry.firstOwner));
			if (inspect->roster.step) std::fprintf(stderr,
				"[CloudbreakVisit] roster_preflight failure=%u supported=%zu clear=%zu slot=%zu body=%llu\n",
				static_cast<unsigned>(inspect->roster.failure),inspect->roster.supported,inspect->roster.clear,
				inspect->roster.failedSlot,static_cast<unsigned long long>(inspect->roster.contactOwner));
		}
		if (stage==AdmissionStage::ClosedGate) {
			const auto* gateFailure=gCloudbreakWorks.GateProbeFailure();
			std::fprintf(stderr,"[CloudbreakVisit] gate_preflight first=%s body=%llu\n",gateFailure ? gateFailure : "not_observed",
				static_cast<unsigned long long>(gCloudbreakWorks.GateProbeOwner()));
		}
		const auto& masonry=gCloudbreakMasonry.LastReceipt();
		if (stage==AdmissionStage::IntactWall) std::fprintf(stderr,"[CloudbreakVisit] west_wall_preflight first=%s body=%llu step=%llu\n",
			masonry.firstFailure ? masonry.firstFailure : "not_observed",static_cast<unsigned long long>(masonry.firstOwner),
			static_cast<unsigned long long>(masonry.nativeStep));
		if (stage==AdmissionStage::WestLadder || stage==AdmissionStage::EastLadder) {
			const std::size_t i=stage==AdmissionStage::WestLadder ? 0 : 1;
			const auto& dock=gCloudbreakWorks.DockPreflight(i);
			std::fprintf(stderr,"[CloudbreakVisit] ladder=%zu first=%s body=%llu\n",i,dock.firstFailure ? dock.firstFailure : "not_observed",
				static_cast<unsigned long long>(dock.blockerOwner));
		}
		const auto logHistorical=[&](const char* order,const AdmissionFailureSample& failure) {
			std::fprintf(stderr,"[CloudbreakVisit] native_preflight_history visit=%llu order=%s step=%llu stage=%s first=%s body=%llu slot=%d roster_failure=%u\n",
				static_cast<unsigned long long>(travel.identity),order,static_cast<unsigned long long>(failure.step),
				AdmissionStageKey(failure.stage),failure.reason.c_str(),static_cast<unsigned long long>(failure.contactOwner),
				failure.failedSlot<kRosterSize ? static_cast<int>(failure.failedSlot) : -1,failure.rosterFailure);
		};
		const auto& firstFailure=travel.admissionFailures.First();
		const auto& latestFailure=travel.admissionFailures.Latest();
		if (firstFailure.step) logHistorical("first",firstFailure);
		if (latestFailure.step>firstFailure.step) logHistorical("latest",latestFailure);
		RememberCloudbreakAdmissionReturn(travel,AdmissionReturnKind::Blocked);
		const auto visit=travel.identity;
		const auto map=travel.siegeMap;
		const auto returned=ReturnFromCloudbreakCastle();
		ReportCloudbreakEntryFailure("native_preflight",visit,map,CloudbreakPreflightDetail(stage),
			true,CloudbreakReturnRecoveryMessage(returned,true));
		return;
	}
	if (phase==VisitPhase::Fighting) {
		// Consume after fixed combat. If the final death occurred this frame,
		// its authoritative victory/draw wins over an outstanding menu request.
		if (menuAction.kind==GameUiActionKind::CloudbreakWithdraw && CloudbreakOwnsHumanInput(humanInput) &&
			IsWithdrawalForVisit(gCloudbreakCastle.CurrentRound().State(),
				gCloudbreakCastle.CurrentRound().RoundId(),menuAction.cloudbreakWithdrawalRound,
				{travel.player.id,travel.player.generation},{menuAction.actor.id,menuAction.actor.generation}) &&
			gCloudbreakCastle.Withdraw(gGameWorld)) {
			travel.withdrawArmed=false;
			travel.withdrawHold=0.f;
			std::printf("[CloudbreakVisit] withdrawal_input=system_menu round=%llu step=%llu\n",
				static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(travel.physicsStep));
			FinishCloudbreakBattle(travel);
			return;
		}
		const auto* pose=gGameWorld.GetTransform(travel.player);
		const auto* vitals=gGameWorld.GetCombatStats(travel.player);
		if (IsCloudbreakFallenPlayer()) {
			// Spectating does not reuse the living interaction or a corpse's
			// boundary position. Explicit withdrawal leaves native casualties as-is.
			travel.withdrawArmed=false;
			const bool confirmDown=humanInput.interactHeld || physical.confirmDown;
			const bool withdraw=travel.fallenExit.Advance(CloudbreakOwnsHumanInput(humanInput),confirmDown,
				humanInput.interactPressed,dt,kIsekaiPlayerWithdrawalHoldSeconds);
			travel.withdrawHold=travel.fallenExit.Seconds();
			if (withdraw && gCloudbreakCastle.Withdraw(gGameWorld)) FinishCloudbreakBattle(travel);
			return;
		}
		travel.fallenExit={};
		const bool anyUseHeld=input.interactHeld || humanInput.interactHeld;
		if (!anyUseHeld) travel.withdrawArmed=true;
		const auto use=ReadCloudbreakLocalUse(travel.player,pose);
		const bool suppressed=input.debugCameraActive || !CloudbreakOwnsHumanInput(humanInput);
		if (travel.withdrawArmed && input.interactPressed && vitals && vitals->alive && !suppressed) {
			if (use.focus==UseFocus::CollectArrows) {
				const auto taken=gCloudbreakFrontline.TakePlayerWallArrows(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),travel.player,
					travel.side==Side::Defenders,gCloudbreakMasonry.RouteOpen());
				if (taken) {
					gGameUiSystem.ShowWorldFeedback(CloudbreakText("箭袋已补充：+","Quiver refilled: +","矢を補給：+")+
						std::to_string(taken),GameUiColor{.81f,.88f,.68f,1.f},1.6f,false);
					std::printf("[CloudbreakPlayerSupply] round=%llu wing=%zu amount=%u remaining=%u stock=%u city_bay=%d\n",
						static_cast<unsigned long long>(travel.identity),use.arrows->wing,taken,vitals->arrows.Remaining(),
						gCloudbreakFrontline.WallArrowStock(use.arrows->wing,use.arrows->cityBay),use.arrows->cityBay ? 1 : 0);
				} else if (use.arrows->wing==IsekaiHighridgeArmourySupply::kRack) {
					gGameUiSystem.ShowWorldFeedback(CloudbreakText("暂不能补给，请查看箭箱提示。",
						"Refill unavailable; check the arrow crate prompt.","補給できません。矢箱の表示を確認してください。"),
						GameUiColor{.87f,.72f,.43f,1.6f},1.6f,false);
				}
			}
			else if (use.focus==UseFocus::Mount) {
				if (!gCloudbreakFrontline.TryPlayerClimb(gGameWorld,gPhysicsWorld,travel.player))
					gGameUiSystem.ShowWorldFeedback(CloudbreakText("梯口状态已变，请查看提示。", "Landing changed. Check the prompt.",
						"乗り口の状況が変わりました。表示を確認してください。"), GameUiColor{.87f,.72f,.43f,1.f}, 1.6f, false);
			}
			else if (use.focus==UseFocus::OrderLadder && use.ladder) {
				const bool accepted=gCloudbreakWorks.OrderPlayerLadder(gGameWorld,travel.player,use.ladder->device,use.ladder->lane);
				const auto* message=accepted ? CloudbreakText("云梯已下令，等工兵就位。",
					"Ladder order given. Wait for crew.","攻城梯子に指示済み。工兵の配置待ち。") :
					CloudbreakText("云梯状态已变，请查看提示。","Ladder state changed. Check the prompt.",
						"攻城梯子の状態が変わりました。表示を確認してください。");
				gGameUiSystem.ShowWorldFeedback(message,accepted ? GameUiColor{.81f,.88f,.68f,1.f} :
					GameUiColor{.87f,.72f,.43f,1.f},1.6f,false);
			}
			else if (use.focus==UseFocus::Operate && use.station) {
				DirectX::XMFLOAT3 eye{}, direction{};
				DirectX::XMStoreFloat3(&eye,gMainCamera.mPosition);
				DirectX::XMStoreFloat3(&direction,gMainCamera.mViewDirection);
				const auto outcome=gCloudbreakWorks.OperatePlayer(gGameWorld,gPhysicsWorld,gCloudbreakCastle.Structure(),
					use.station->entity,travel.player,eye,direction);
				if (outcome==BattleWorks::PlayerOperate::AimOutsideArc) {
					gGameUiSystem.ShowWorldFeedback(CloudbreakText("超出器械射界，未发射。","Out of arc. No shot fired.",
						"射界外のため発射しませんでした。"),GameUiColor{.87f,.72f,.43f,1.f},1.7f,false);
				} else if (outcome==BattleWorks::PlayerOperate::WrongFooting) {
					gGameUiSystem.ShowWorldFeedback(CloudbreakText("请站到器械操作位的地面上。","Stand on the operating surface.",
						"兵器の操作位置の足場に立ってください。"),GameUiColor{.87f,.72f,.43f,1.f},1.7f,false);
				}
			}
		}
		travel.withdrawArmed=UpdateWithdrawArmed(travel.withdrawArmed,anyUseHeld,use.focus,suppressed);
		const bool canWithdraw=CanWithdrawAt(use.focus,suppressed,pose && vitals && vitals->alive,travel.withdrawArmed);
		travel.withdrawHold = canWithdraw && input.interactHeld ? travel.withdrawHold+dt : 0.f;
		// The vista continues beyond the playable terrain. Give players a
		// warning before the unchanged signed boundary triggers withdrawal.
		const bool edgeWarning=pose && vitals && vitals->alive &&
			IsekaiSiegeTestMaps::OwnsWorldPoint(pose->position.x,pose->position.z) &&
			!IsekaiSiegeTestMaps::OwnsWorldPoint(pose->position.x,pose->position.z,travel.combatEdgeWarning ? 10.f : 7.f);
		if (edgeWarning && !travel.combatEdgeWarning) {
			gGameUiSystem.ShowWorldFeedback(CloudbreakText(
				"已接近战场边界，越过即撤退。","Battlefield edge nearby. Crossing it withdraws.",
				"戦場の境界付近です。越えると撤退します。"), GameUiColor{.88f,.71f,.38f,1.f}, 2.7f,true);
		}
		travel.combatEdgeWarning=edgeWarning;
		if (!pose || !IsekaiSiegeTestMaps::OwnsWorldPoint(pose->position.x,pose->position.z) ||
			BelowBattlefieldFloor(pose->position.y) || travel.withdrawHold >= kIsekaiPlayerWithdrawalHoldSeconds) {
			if (gCloudbreakCastle.Withdraw(gGameWorld)) FinishCloudbreakBattle(travel);
		} else if (gCastleRift.Bound()) {
			DirectX::XMFLOAT3 eye{}, view{};
			DirectX::XMStoreFloat3(&eye,gMainCamera.mPosition);
			DirectX::XMStoreFloat3(&view,gMainCamera.mViewDirection);
			const bool focused=(!suppressed || physical.riftReplayed) && !input.debugCameraActive &&
				!gGameUiSystem.IsPanelOpen() && !gGameWorld.HasTraversalMotorLease(travel.player) && dt>0.f;
			gCastleRift.Input(gGameWorld,gPhysicsWorld,focused,physical.riftHeld,eye,view);
		}
		return;
	}
	if (phase!=VisitPhase::Settlement) return;
	// Recap input and return keep running regardless of gesture progress.
	travel.victoryGesture.Advance(dt);
	if (!travel.settlementPresented) {
		travel.settlementPresented = true;
		gGameUiSystem.ClosePanelsForBattleResult();
		if (!travel.settlement.ForVisit(travel.identity)) {
			std::fprintf(stderr,"[CloudbreakVisit] missing_settlement=%llu\n",static_cast<unsigned long long>(travel.identity));
			ShowCloudbreakReturnProgress(ReturnFromCloudbreakCastle(),CloudbreakText("无法核对战报。",
				"Battle result could not be verified. ","戦闘結果を確認できませんでした。"));
		}
		return;
	}
	const bool ownsInput = CloudbreakOwnsHumanInput(humanInput);
	const bool canRematch = CloudbreakCanRematch();
	const int key = humanInput.keyboardPressedVirtualKey;
	const int keyStep = key == VK_UP || key == 'W' ? -1 : key == VK_DOWN || key == 'S' ? 1 : 0;
	RecapPointerInput pointer{physical.pointerDown,humanInput.mousePrimaryPressed,{},canRematch};
	if (ownsInput && humanInput.mousePositionValid) {
		const int option=GameUiSystem::CloudbreakRecapOptionAt(GetD3D12ViewportWidth(),GetD3D12ViewportHeight(),
			humanInput.mousePosition.x,humanInput.mousePosition.y,canRematch);
		if (option>=0) pointer.choice=static_cast<RecapChoice>(option);
	}
	const auto step = travel.settlementControls.Update(ownsInput, keyStep, physical.selectionY,
		humanInput.interactHeld || physical.confirmDown, humanInput.interactPressed || physical.confirmDown,pointer);
	travel.settlementChoice = step.selected.value_or(MoveRecapChoice(travel.settlementChoice, step.navigation, canRematch));
	if (!step.confirm) return;
	const auto choice = travel.settlementChoice;
	const ConfirmedRematch rematch{travel.epoch,travel.identity,{travel.player.id,travel.player.generation},
		travel.entranceNodeId,NextRecapSide(travel.side,choice),travel.siegeMap};
	const auto returned=ReturnFromCloudbreakCastle();
	if (choice==RecapChoice::Return) {
		ShowCloudbreakReturnProgress(returned);
		return;
	}
	if (returned==VisitReturnStatus::Returned) {
		QueueConfirmedCloudbreakRematch(rematch);
	} else if (returned==VisitReturnStatus::AwaitingDestination && gCloudbreakReentry.RememberRematch(rematch)) {
		gGameUiSystem.ShowWorldFeedback(CloudbreakText("重赛将在回程后开始。Esc／菜单键取消。",
			"Rematch starts after returning. Esc / Menu cancels.","帰還後に再戦します。Esc／メニューで取り消し。"),
			GameUiColor{.81f,.88f,.68f,1.f},3.f,true);
	} else {
		ShowCloudbreakReturnProgress(returned,CloudbreakText("未开启重赛。","Rematch did not start. ",
			"再戦は開始されませんでした。"),true);
	}
}
