// Scene-bound adapter for the existing scoped siege projectile router.
static bool IsCloudbreakWallBow(EcsEntity actor) {
	using namespace IsekaiCastleBattle;
	if (!actor.IsValid()) return false;
	const auto& roster=gCloudbreakCastle.Actors();
	const auto& slots=roster.Slots();
	const auto& bodies=roster.Actors();
	for (std::size_t i=kAttackerCount;i<bodies.size();++i) {
		if (bodies[i].id==actor.id && bodies[i].generation==actor.generation)
			return slots[i].role==Role::Archer && slots[i].formation==Formation::WallWalk;
	}
	return false;
}

static bool CloudbreakFieldCoverWitnessEnabled() {
	static const bool enabled=GetEnvironmentFlag(L"DX12_ISEKAI_CLOUDBREAK_FIELD_COVER_WITNESS",false);
	return enabled;
}

// The generic projectile solver calls this only after the first solid won
// against character contacts. Observe the exact mounted part; never claim
// ordinary arrows, absorb them here, or change their native continuation.
static EcsScopedWorldProjectileContact ObserveCloudbreakWorldProjectile(void* context,EcsWorld& world,PhysicsWorld& physics,
	EcsEntity projectile,const DirectX::XMFLOAT3& previous,float travelMeters,const PhysicsRaycastHit& hit) {
	if (&world==&gGameWorld && IsCloudbreakCastleActive() && hit.hit && travelMeters>0.f) {
		if (const auto* shot=world.GetProjectile(projectile)) gCastleRift.Contact(*shot,hit);
	}
	if (CloudbreakFieldCoverWitnessEnabled() && &world==&gGameWorld && IsCloudbreakCastleActive() &&
		hit.hit && hit.role==PhysicsColliderRole::Wall && hit.ownerKey && travelMeters>0.f) {
		using namespace IsekaiCastleMap;
		auto& travel=gCloudbreakTravel;
		const auto* arrow=world.GetProjectile(projectile);
		if (arrow && arrow->kind==EcsProjectileKind::Arrow && arrow->creationSerial &&
			IsCloudbreakWallBow(arrow->owner)) {
			for (std::size_t i=0;i<kFieldScreens.size();++i) {
				const auto& screen=kFieldScreens[i];
				if (travel.screenArrowContacts[i]>=12u ||
					std::fabs(hit.position.z-(screen.z+kWorldOriginZ))>kFieldScreenFaceDepthMeters*.5f+.01f ||
					std::fabs(hit.position.x-(screen.x+kWorldOriginX))>kFieldScreenWidthMeters*.5f+.01f) continue;
				for (const auto part:gCloudbreakCastle.Structure().OwnedCollisionRoots()) {
					if (part.id!=hit.ownerKey || !world.IsAlive(part)) continue;
					const auto* name=world.GetName(part);
					const auto panel=std::string(screen.id)+".Panel.";
					if (!name || name->name.size()!=panel.size()+1u ||
						name->name.compare(0,panel.size(),panel)!=0 ||
						name->name.back()<'0' || name->name.back()>'2') break;
					++travel.screenArrowContacts[i];
					std::printf("[CloudbreakScreenArrow] visit=%llu step=%llu screen=%zu panel=%u:%u part=%s arrow=%llu shooter=%u:%u "
						"previous=(%.5f,%.5f,%.5f) hit=(%.5f,%.5f,%.5f) travel=%.6f contact=%.6f\n",
						static_cast<unsigned long long>(travel.identity),static_cast<unsigned long long>(travel.physicsStep),
						i,part.id,part.generation,name->name.c_str(),static_cast<unsigned long long>(arrow->creationSerial),
						arrow->owner.id,arrow->owner.generation,previous.x,previous.y,previous.z,
						hit.position.x,hit.position.y,hit.position.z,travelMeters,hit.distance);
					std::fflush(stdout); // a live diagnostic may pair this exact release
					break;
				}
			}
		}
	}
	return IsekaiCastleBattle::BattleWorks::RouteWorldProjectile(context,world,physics,projectile,previous,travelMeters,hit);
}
