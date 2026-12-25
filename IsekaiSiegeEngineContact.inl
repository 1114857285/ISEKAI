// Included once by EcsWorld.cpp, beside ordinary world durability commits.
// This is game combat code, not an SDK route, capacity, or acceptance check.

namespace {
bool FiniteSiegePoint(const DirectX::XMFLOAT3& p) {
	return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z);
}

float SiegeDistanceSq(const DirectX::XMFLOAT3& a, const DirectX::XMFLOAT3& b) {
	const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

bool IsSiegeCrewAtStation(const EcsWorld& world, EcsEntity user, const EcsTransformComponent& engine,
	const EcsSiegeEngineComponent& config) {
	const auto* actor = world.GetTransform(user);
	const auto* stats = world.GetCombatStats(user);
	const auto* support = world.GetGrounding(user);
	const auto* action = world.GetCombatActionState(user);
	const auto station = config.operatorStationRadius > 0.0f
		? AddFloat3(engine.position, config.operatorStationOffset) : engine.position;
	const float reach = config.operatorStationRadius > 0.0f ? config.operatorStationRadius : config.operatorReachMeters;
	return user.id == config.operatorEntity.id && user.generation == config.operatorEntity.generation &&
		stats && stats->alive && stats->hitStunRemaining <= 0.0f &&
		stats->faction != EcsCombatFaction::Neutral && support && support->grounded &&
		(!action || action->current == EcsCombatActionId::None) && world.IsCharacterDeployed(user) && actor &&
		FiniteSiegePoint(actor->position) && FiniteSiegePoint(engine.position) &&
		SiegeDistanceSq(actor->position, station) <= reach * reach;
}
} // namespace

bool EcsWorld::RegisterSiegeEngine(EcsEntity engine, const EcsSiegeEngineComponent& c) {
	const bool arc = c.tool == IsekaiSiege::SiegeTool::ArcCatapult;
	const bool ballista = c.tool == IsekaiSiege::SiegeTool::DefenseBallista;
	const bool defenseArc = c.tool == IsekaiSiege::SiegeTool::DefenseArcCatapult;
	const bool limited = IsekaiSiege::HasLimitedSiegeAmmo(c.tool);
	const auto* pose = GetTransform(engine);
	if (!pose || mSiegeEngines.Has(engine.id) || !c.round || !GetCombatStats(c.operatorEntity) ||
		engine.id == c.operatorEntity.id || !c.impactPower || c.impactPower > 1000000u ||
		(!arc && !limited && c.tool != IsekaiSiege::SiegeTool::Ram && c.tool != IsekaiSiege::SiegeTool::ResonanceEngine) ||
		!FiniteSiegePoint(c.localContactOrigin) || !std::isfinite(c.maxContactDistanceMeters) ||
		!std::isfinite(c.operatorReachMeters) || c.maxContactDistanceMeters <= 0.0f ||
		c.operatorReachMeters <= 0.0f || c.maxContactDistanceMeters > 128.0f || c.operatorReachMeters > 8.0f ||
		((arc || limited) && (!FiniteSiegePoint(c.operatorStationOffset) || !std::isfinite(c.operatorStationRadius) ||
			c.operatorStationRadius <= 0.f || c.operatorStationRadius > 1.0f)) ||
		(!limited && !GetTransform(c.target)) || !FiniteSiegePoint(c.targetLocalContact) || !std::isfinite(c.windupSeconds) ||
		!std::isfinite(c.recoverySeconds) || c.windupSeconds <= 0.0f || c.recoverySeconds <= 0.0f) return false;
	const auto* target = GetDamageableWorld(c.target);
	if (!limited && (!target || target->siegeRound != c.round ||
		!IsekaiSiege::ResolveStructuralContact(c.tool, target->siegeBarrier, 1, 0).damage))
		return false;
	if (limited && (c.target.IsValid() || !std::isfinite(pose->rotationEulerRadians.y))) return false;
	const auto* aimGround = GetCollider(c.aimGround);
	if (defenseArc && (!aimGround || !aimGround->enabled || aimGround->isTrigger ||
		aimGround->role != PhysicsColliderRole::Ground)) return false;
	if (c.alternateTarget.IsValid()) {
		const auto* alternate = GetDamageableWorld(c.alternateTarget);
		if (!arc || c.alternateTarget.id == c.target.id || !alternate || alternate->siegeRound != c.round ||
			!GetTransform(c.alternateTarget) ||
			!IsekaiSiege::ResolveStructuralContact(c.tool, alternate->siegeBarrier, 1, 0).damage) return false;
	}
	SiegeEngineRuntime runtime = {};
	runtime.config = c;
	if (limited) {
		runtime.ammoRemaining = ballista ? IsekaiSiege::kDefenseBallistaQuiver : IsekaiSiege::kDefenseArcAmmo;
		runtime.homeYaw = runtime.aimYaw = pose->rotationEulerRadians.y;
	}
	mSiegeEngines.Assign(engine.id, runtime);
	return true;
}

bool EcsWorld::AimSiegeCatapult(PhysicsWorld& physics, EcsEntity engine, EcsEntity user,
	const DirectX::XMFLOAT3& cameraOrigin, const DirectX::XMFLOAT3& viewDirection) {
	auto* pose = GetTransform(engine);
	auto* runtime = pose ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime || runtime->inFlight) return false;
	const auto& c = runtime->config;
	const bool defenseArc = c.tool == IsekaiSiege::SiegeTool::DefenseArcCatapult;
	if (!defenseArc && c.tool != IsekaiSiege::SiegeTool::ArcCatapult) return false;
	runtime->aimValid = false;
	if (!IsSiegeCrewAtStation(*this, user, *pose, c) || !physics.IsQueryAvailable() ||
		(defenseArc && (!runtime->ammoRemaining || !IsAlive(c.aimGround))) ||
		!FiniteSiegePoint(cameraOrigin) || !FiniteSiegePoint(viewDirection) || LengthSq3(viewDirection) < .0001f)
		return false;
	// This ray chooses a world point from the player's actual reticle. It does
	// not choose an entity, grant damage or change the shot's flight collision.
	PhysicsRaycastRequest ray{};
	ray.origin = cameraOrigin;
	ray.direction = Normalize3Or(viewDirection, { 0,0,1 });
	ray.maxDistance = 24.0f;
	ray.filter.ignoreOwnerKey = engine.id;
	ray.filter.includeTriggers = ray.filter.includeCharacters = false;
	ray.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
		PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
	const auto hit = physics.Raycast(ray);
	const auto end = defenseArc ? hit.position :
		AddFloat3(hit.hit ? hit.position : AddFloat3(ray.origin, ScaleFloat3(ray.direction, ray.maxDistance)),
			ScaleFloat3(ray.direction, .14f));
	const auto heading = SubFloat3(end, pose->position);
	const float planarSq = heading.x * heading.x + heading.z * heading.z;
	if (!FiniteSiegePoint(end) || !std::isfinite(planarSq) || planarSq < IsekaiSiege::kCatapultMinRange * IsekaiSiege::kCatapultMinRange)
		return false;
	const float yaw = std::atan2(heading.x, heading.z);
	if (defenseArc && !IsekaiSiege::DefenseArcCanAim(hit.hit && hit.ownerKey == c.aimGround.id && hit.normal.y >= .55f,
		planarSq, std::cos(yaw - runtime->homeYaw))) return false;
	pose->rotationEulerRadians.y = yaw;
	pose->useRotationQuaternion = false;
	MarkTransformDirty(engine);
	const auto origin = AddFloat3(pose->position, TransformLocalOffsetToWorld(c.localContactOrigin, pose));
	const float reachSq = SiegeDistanceSq(origin, end);
	if (!std::isfinite(reachSq) || (!defenseArc && reachSq > c.maxContactDistanceMeters * c.maxContactDistanceMeters)) return false;
	runtime->launch = { origin.x, origin.y, origin.z };
	runtime->aim = { end.x, end.y, end.z };
	runtime->aimYaw = yaw;
	runtime->aimValid = true;
	return true;
}

bool EcsWorld::AimSiegeBallista(PhysicsWorld& physics, EcsEntity engine, EcsEntity user,
	const DirectX::XMFLOAT3& sightOrigin, const DirectX::XMFLOAT3& sightDirection, EcsEntity observedThreat) {
	const auto* pose = GetTransform(engine);
	auto* runtime = pose ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime || runtime->config.tool != IsekaiSiege::SiegeTool::DefenseBallista) return false;
	runtime->aimValid = false;
	const auto& c = runtime->config;
	if (!runtime->ammoRemaining || !IsSiegeCrewAtStation(*this, user, *pose, c) || !physics.IsQueryAvailable() ||
		!FiniteSiegePoint(sightOrigin) || !FiniteSiegePoint(sightDirection) || LengthSq3(sightDirection) < .0001f) return false;
	const auto origin = AddFloat3(pose->position, TransformLocalOffsetToWorld(c.localContactOrigin, pose));
	DirectX::XMFLOAT3 spot{};
	if (observedThreat.IsValid()) {
		const auto* threatStats = GetCombatStats(observedThreat);
		const auto* threat = GetTransform(observedThreat);
		const auto* hurtbox = GetHurtbox(observedThreat);
		if (!threatStats || !threatStats->alive || !threat || !hurtbox || !hurtbox->enabled ||
			!IsCharacterDeployed(observedThreat) || threatStats->faction == EcsCombatFaction::Neutral ||
			threatStats->faction == GetCombatStats(user)->faction) return false;
		spot = AddFloat3(threat->position, { 0, 1.06f, 0 });
		if (!CombatWorldObstruction::Query(&physics, engine.id, observedThreat.id, origin, spot).AllowsDamage()) return false;
	} else {
		PhysicsRaycastRequest ray{};
		ray.origin = sightOrigin;
		ray.direction = Normalize3Or(sightDirection, { 0,0,-1 });
		ray.maxDistance = std::sqrt(SiegeDistanceSq(sightOrigin, origin)) + c.maxContactDistanceMeters + .2f;
		ray.filter.ignoreOwnerKey = engine.id;
		ray.filter.secondaryIgnoreOwnerKey = user.id;
		ray.filter.includeTriggers = false;
		ray.filter.includeCharacters = true;
		ray.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
			PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic) |
			PhysicsCollisionLayerBit(PhysicsCollisionLayer::Character);
		const auto hit = physics.Raycast(ray);
		spot = hit.hit ? hit.position : AddFloat3(ray.origin, ScaleFloat3(ray.direction, ray.maxDistance));
	}
	const auto offset = SubFloat3(spot, origin);
	const float distanceSq = LengthSq3(offset);
	const auto dir = Normalize3Or(offset, {});
	const float front = std::sin(runtime->homeYaw) * dir.x + std::cos(runtime->homeYaw) * dir.z;
	if (!IsekaiSiege::BallistaCanAim(observedThreat.IsValid() ? distanceSq :
		(std::min)(distanceSq, c.maxContactDistanceMeters * c.maxContactDistanceMeters), front, dir.y)) return false;
	runtime->launch = { origin.x, origin.y, origin.z };
	runtime->aim = { dir.x, dir.y, dir.z };
	runtime->aimYaw = std::atan2(dir.x, dir.z);
	runtime->aimPitch = -std::asin((std::clamp)(dir.y, -1.f, 1.f));
	runtime->aimValid = true;
	return true;
}

void EcsWorld::CancelSiegeEngineUse(EcsEntity engine) {
	auto* runtime = IsAlive(engine) ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime) return;
	runtime->inFlight = false;
	runtime->aimValid = false;
	runtime->cycle = {};
	if (runtime->serial) runtime->stroke.Consume(runtime->serial);
}

bool EcsWorld::ReassignDeployedRamOperator(EcsEntity engine, uint64_t round,
	EcsEntity previous, EcsEntity replacement) {
	auto* runtime = IsAlive(engine) ? mSiegeEngines.Get(engine.id) : nullptr;
	const auto* machine = GetDamageableWorld(engine);
	if (!runtime || !round || !machine || !machine->enabled || machine->destroyed ||
		!std::isfinite(machine->durability) || machine->durability <= 0.f || machine->siegeRound != round ||
		runtime->config.round != round || runtime->config.tool != IsekaiSiege::SiegeTool::Ram ||
		runtime->inFlight || runtime->cycle.Phase() == IsekaiSiege::EnginePhase::Charging ||
		runtime->config.operatorEntity.id != previous.id || runtime->config.operatorEntity.generation != previous.generation ||
		!replacement.IsValid() || replacement.id == previous.id || replacement.id == engine.id) return false;
	const auto* old = GetCombatStats(previous);
	if (old && old->alive && std::isfinite(old->health) && old->health > 0.f &&
		IsCharacterDeployed(previous)) return false;
	const auto* next = GetCombatStats(replacement);
	if (!next || !next->alive || !std::isfinite(next->health) || next->health <= 0.f ||
		next->faction == EcsCombatFaction::Neutral || next->faction != machine->faction ||
		!IsCharacterDeployed(replacement) || !CanDamageWorldTarget(runtime->config.target,next->faction,round)) return false;
	// Do not transfer a charged blow, reset recovery, or rewind the stroke serial.
	runtime->config.operatorEntity = replacement;
	return true;
}

bool EcsWorld::BeginSiegeEngineUse(EcsEntity engine, EcsEntity user) {
	const auto* pose = GetTransform(engine);
	auto* runtime = pose ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime || runtime->inFlight || !IsSiegeCrewAtStation(*this, user, *pose, runtime->config)) return false;
	const auto* userStats = GetCombatStats(user);
	const auto& c = runtime->config;
	const bool catapult = c.tool == IsekaiSiege::SiegeTool::ArcCatapult;
	const bool limited = IsekaiSiege::HasLimitedSiegeAmmo(c.tool);
	const bool targetLive = CanDamageWorldTarget(c.target, userStats->faction, c.round) ||
		(catapult && CanDamageWorldTarget(c.alternateTarget, userStats->faction, c.round)) ||
		(limited && runtime->ammoRemaining != 0);
	if (!targetLive || ((catapult || limited) && !runtime->aimValid) ||
		runtime->serial == (std::numeric_limits<uint32_t>::max)() ||
		!runtime->cycle.Begin(runtime->config.windupSeconds, runtime->config.recoverySeconds)) return false;
	++runtime->serial;
	runtime->healthAtStart = userStats->health;
	runtime->lastImpact = EcsSiegeImpactStatus::Unavailable;
	runtime->interruptedByHit = false;
	return true;
}

std::optional<EcsSiegeEngineView> EcsWorld::ObserveSiegeEngine(EcsEntity engine) const {
	const auto* runtime = IsAlive(engine) ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime) return std::nullopt;
	const auto& c = runtime->config;
	const auto* durability = GetDamageableWorld(c.target);
	const auto* pose = GetTransform(engine);
	const auto* crew = GetCombatStats(runtime->config.operatorEntity);
	return EcsSiegeEngineView{ runtime->cycle.Phase(), runtime->cycle.Charge(),
		(durability && durability->siegeRound == c.round && durability->enabled && !durability->destroyed) ||
			(c.tool == IsekaiSiege::SiegeTool::ArcCatapult && crew &&
				CanDamageWorldTarget(c.alternateTarget, crew->faction, c.round)) ||
			(IsekaiSiege::HasLimitedSiegeAmmo(c.tool) && runtime->ammoRemaining != 0),
		runtime->config.tool, runtime->lastImpact,
		pose && IsSiegeCrewAtStation(*this, runtime->config.operatorEntity, *pose, runtime->config),
		runtime->interruptedByHit, runtime->inFlight, runtime->aimValid, runtime->launch, runtime->aim,
		runtime->flightPosition, runtime->ammoRemaining, runtime->aimYaw, runtime->aimPitch };
}

std::optional<EcsSiegeImpactResult> EcsWorld::AdvanceSiegeEngineUse(PhysicsWorld& physics, EcsEntity engine, float dt) {
	const auto* pose = GetTransform(engine);
	auto* runtime = pose ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime) return std::nullopt;
	const auto& c = runtime->config;
	if (runtime->inFlight) {
		if (!std::isfinite(dt) || dt <= 0 || !physics.IsQueryAvailable()) return std::nullopt;
		const float finish = (std::min)(1.0f,
			runtime->flightProgress + (std::min)(dt, .10f) / IsekaiSiege::kArcCatapultSeconds);
		while (runtime->flightProgress < finish) {
			const auto from = runtime->flightPosition;
			runtime->flightProgress = (std::min)(finish, runtime->flightProgress + .025f);
			const auto next = IsekaiSiege::SampleCatapultArc(runtime->launch, runtime->aim, runtime->flightProgress);
			runtime->flightPosition = { next.x, next.y, next.z };
			const auto delta = SubFloat3(runtime->flightPosition, from);
			PhysicsRaycastRequest ray{};
			ray.origin = from;
			ray.maxDistance = std::sqrt(SiegeDistanceSq(runtime->flightPosition, from));
			if (ray.maxDistance <= .00001f) continue;
			ray.direction = ScaleFloat3(delta, 1.0f / ray.maxDistance);
			ray.filter.ignoreOwnerKey = engine.id;
			ray.filter.includeTriggers = ray.filter.includeCharacters = false;
			ray.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
				PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
			const auto hit = physics.Raycast(ray);
			if (!hit.hit) continue;
			runtime->inFlight = false;
			auto result = CommitConfirmedSiegeContact(physics, engine, *runtime, runtime->shotFaction,
				runtime->serial, from, hit);
			result.strokeSerial = runtime->serial;
			runtime->lastImpact = result.status;
			return result;
		}
		if (runtime->flightProgress >= 1.0f) {
			runtime->inFlight = false;
			runtime->lastImpact = EcsSiegeImpactStatus::Obstructed;
			return EcsSiegeImpactResult{ runtime->lastImpact, 0, 0, 0, c.target, c.round, runtime->serial };
		}
		return std::nullopt;
	}
	if (runtime->cycle.Phase() == IsekaiSiege::EnginePhase::Ready) return std::nullopt;
	const auto* crew = GetCombatStats(c.operatorEntity);
	const auto* targetPose = GetTransform(c.target);
	const bool tookHit = crew && (crew->health < runtime->healthAtStart || crew->hitStunRemaining > 0.0f);
	const bool arc = c.tool == IsekaiSiege::SiegeTool::ArcCatapult;
	const bool ballista = c.tool == IsekaiSiege::SiegeTool::DefenseBallista;
	const bool defenseArc = c.tool == IsekaiSiege::SiegeTool::DefenseArcCatapult;
	const bool ready = crew && !tookHit &&
		IsSiegeCrewAtStation(*this, c.operatorEntity, *pose, c) && physics.IsQueryAvailable() &&
		((ballista || defenseArc) ? runtime->aimValid && runtime->ammoRemaining != 0 && (!defenseArc || IsAlive(c.aimGround))
			: arc ? runtime->aimValid &&
			(CanDamageWorldTarget(c.target, crew->faction, c.round) || CanDamageWorldTarget(c.alternateTarget, crew->faction, c.round))
			: targetPose && CanDamageWorldTarget(c.target, crew->faction, c.round));
	const auto cue = runtime->cycle.Advance(dt, ready);
	if (cue == IsekaiSiege::EngineCue::Interrupted) {
		// Retire the cancelled serial too: it must not be replayable as a late contact.
		runtime->stroke.Consume(runtime->serial);
		runtime->lastImpact = EcsSiegeImpactStatus::Interrupted;
		runtime->interruptedByHit = tookHit;
		return EcsSiegeImpactResult{ EcsSiegeImpactStatus::Interrupted, 0, 0, 0, c.target, c.round, runtime->serial };
	}
	if (cue != IsekaiSiege::EngineCue::Release) return std::nullopt;
	if (ballista || defenseArc) {
		if (!IsekaiSiege::CommitSiegeShot(runtime->stroke, runtime->serial, runtime->ammoRemaining)) return std::nullopt;
		const DirectX::XMFLOAT3 origin{ runtime->launch.x, runtime->launch.y, runtime->launch.z };
		const DirectX::XMFLOAT3 direction{ runtime->aim.x, runtime->aim.y, runtime->aim.z };
		// Use the ordinary projectile owner, contact ordering, shields and
		// cleanup. Nothing here authorizes damage to an authored structure.
		const auto bolt = CreateEntity(defenseArc ? "SiegePractice.DefenseCinder" : "SiegePractice.DefenseBolt");
		EcsTransformComponent transform{};
		transform.position = origin;
		AddTransform(bolt, transform);
		EcsProjectileComponent payload{};
		payload.owner = c.operatorEntity;
		payload.faction = crew->faction;
		payload.kind = EcsProjectileKind::Arrow;
		payload.velocity = ScaleFloat3(direction, 17.0f);
		payload.gravity = 0.0f;
		payload.radius = .10f;
		payload.visualScale = 1.58f;
		payload.damage = static_cast<float>(c.impactPower);
		payload.charactersOnly = true;
		payload.remainingSeconds = c.maxContactDistanceMeters / 17.0f;
		if (defenseArc) {
			const auto velocity = IsekaiSiege::DefenseArcLaunchVelocity(runtime->launch, runtime->aim);
			payload.actionSerial = runtime->serial;
			payload.kind = EcsProjectileKind::SiegeCinder;
			payload.velocity = { velocity.x, velocity.y, velocity.z };
			payload.gravity = IsekaiSiege::DefenseArcGravity();
			payload.visualScale = 1.25f;
			payload.terrainBurst = true;
			payload.splashRadius = IsekaiSiege::kDefenseArcSplash;
			payload.splashDamageScale = 1.f;
			payload.splashMaxTargets = 3;
			payload.remainingSeconds = IsekaiSiege::kDefenseArcSeconds + .30f;
		}
		AddProjectile(bolt, payload);
		std::printf(defenseArc ? "[SiegePractice] cinder_catapult_release=%u operator=%u remaining_ammo=%u\n"
			: "[SiegePractice] ballista_release=%u operator=%u remaining_bolts=%u\n",
			runtime->serial, c.operatorEntity.id, runtime->ammoRemaining);
		return std::nullopt;
	}
	if (arc) {
		if (!runtime->stroke.Consume(runtime->serial)) return std::nullopt;
		runtime->flightPosition = { runtime->launch.x, runtime->launch.y, runtime->launch.z };
		runtime->shotFaction = crew->faction;
		runtime->flightProgress = 0.0f;
		runtime->inFlight = true;
		return std::nullopt;
	}
	const auto end = AddFloat3(targetPose->position, TransformLocalOffsetToWorld(c.targetLocalContact, targetPose));
	auto result = CommitSiegeEngineImpact(physics, engine, c.operatorEntity, c.target, runtime->serial, end);
	result.strokeSerial = runtime->serial;
	runtime->lastImpact = result.status;
	return result;
}

EcsSiegeImpactResult EcsWorld::CommitSiegeEngineImpact(PhysicsWorld& physics, EcsEntity engine,
	EcsEntity operatorEntity, EcsEntity target, uint32_t strokeSerial, const DirectX::XMFLOAT3& endPoint) {
	using Status = EcsSiegeImpactStatus;
	const auto* toolPose = GetTransform(engine);
	auto* runtime = toolPose ? mSiegeEngines.Get(engine.id) : nullptr;
	if (!runtime) return { Status::InvalidEngine };
	if (!physics.IsQueryAvailable()) return { Status::Unavailable };
	const auto& c = runtime->config;
	if (c.tool == IsekaiSiege::SiegeTool::ArcCatapult || IsekaiSiege::HasLimitedSiegeAmmo(c.tool))
		return { Status::InvalidContact };
	const auto* crew = GetCombatStats(operatorEntity);
	const auto* crewPose = GetTransform(operatorEntity);
	if (operatorEntity.id != c.operatorEntity.id || operatorEntity.generation != c.operatorEntity.generation ||
		!crewPose || !crew || !crew->alive || crew->faction == EcsCombatFaction::Neutral ||
		!IsCharacterDeployed(operatorEntity) || !FiniteSiegePoint(crewPose->position) ||
		!FiniteSiegePoint(toolPose->position) ||
		SiegeDistanceSq(crewPose->position, toolPose->position) > c.operatorReachMeters * c.operatorReachMeters)
		return { Status::InvalidOperator };
	// One physical contact decision per action stroke, including a miss. A
	// delayed replay or second target cannot borrow that stroke after a breach.
	if (!runtime->stroke.Consume(strokeSerial)) return { Status::DuplicateStroke };
	if (target.id != c.target.id || target.generation != c.target.generation) return { Status::InvalidTarget };

	PhysicsRaycastRequest ray = {};
	ray.origin = AddFloat3(toolPose->position, TransformLocalOffsetToWorld(c.localContactOrigin, toolPose));
	const float d2 = SiegeDistanceSq(ray.origin, endPoint);
	if (!FiniteSiegePoint(ray.origin) || !FiniteSiegePoint(endPoint) || !std::isfinite(d2) || d2 <= 1.0e-8f ||
		d2 > c.maxContactDistanceMeters * c.maxContactDistanceMeters) return { Status::InvalidContact };
	ray.maxDistance = std::sqrt(d2);
	ray.direction = { (endPoint.x - ray.origin.x) / ray.maxDistance, (endPoint.y - ray.origin.y) / ray.maxDistance,
		(endPoint.z - ray.origin.z) / ray.maxDistance };
	ray.filter.ignoreOwnerKey = engine.id;
	ray.filter.includeTriggers = false;
	ray.filter.includeCharacters = false;
	ray.filter.layerMask = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic) |
		PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
	const auto contact = physics.Raycast(ray);
	if (!contact.hit) return { Status::Obstructed };
	return CommitConfirmedSiegeContact(physics, engine, *runtime, crew->faction, strokeSerial, ray.origin, contact);
}

EcsSiegeImpactResult EcsWorld::CommitConfirmedSiegeContact(PhysicsWorld& physics, EcsEntity engine,
	SiegeEngineRuntime& runtime, EcsCombatFaction faction, uint32_t serial,
	const DirectX::XMFLOAT3& from, const PhysicsRaycastHit& contact) {
	using Status = EcsSiegeImpactStatus;
	const auto& c = runtime.config;
	const auto target = c.tool == IsekaiSiege::SiegeTool::ArcCatapult &&
		c.alternateTarget.IsValid() && contact.ownerKey == c.alternateTarget.id ? c.alternateTarget : c.target;
	// ECS world colliders are published with owner=entityId. The actor and
	// target generations have been checked above by the ECS accessors.
	if (!FiniteSiegePoint(contact.position) || !FiniteSiegePoint(contact.normal) ||
		!std::isfinite(contact.distance) || contact.distance < 0.0f) return { Status::InvalidContact };
	if (contact.ownerKey != target.id)
		return { Status::Obstructed, contact.ownerKey, 0, 0, target, c.round, 0, contact.position, true };
	const auto* collider = GetCollider(target);
	if (target.id == engine.id || target.id == c.operatorEntity.id || !collider || !collider->enabled ||
		collider->isTrigger || !CanDamageWorldTarget(target, faction, c.round)) return { Status::InvalidTarget };
	if (mSiegePublishedPhysics != &physics || std::none_of(mSiegePublishedColliders.begin(),
		mSiegePublishedColliders.end(), [&](const SiegeColliderStamp& stamp) {
			return stamp.round == c.round && stamp.entity.id == target.id && stamp.entity.generation == target.generation;
		})) return { Status::InvalidTarget };
	auto& structure = *GetDamageableWorld(target);
	const auto decision = IsekaiSiege::ResolveStructuralContact(c.tool, structure.siegeBarrier,
		c.impactPower, structure.siegeWardCharge);
	if (!decision.damage) return { Status::WrongTool };
	// The hit proxy must not mask an independent wall sharing its surface.
	const auto obstruction = CombatWorldObstruction::Query(&physics, engine.id, target.id, from, contact.position);
	if (!obstruction.AllowsDamage()) return { Status::Obstructed, obstruction.blocker.ownerKey };

	const float before = structure.durability;
	structure.siegeWardCharge -= decision.wardSpent;
	CommitConfirmedWorldTargetDamage(c.operatorEntity, target, structure, faction, EcsCombatActionId::None,
		serial, static_cast<float>(decision.damage), contact.position, contact.normal,
		c.tool == IsekaiSiege::SiegeTool::Ram ? "SiegeRamImpact" :
		c.tool == IsekaiSiege::SiegeTool::ArcCatapult ? "SiegeCatapultImpact" : "SiegeResonanceImpact", 0);
	return { structure.destroyed ? Status::Destroyed : Status::Damaged, 0,
		before - structure.durability, decision.wardSpent, target, c.round, 0, contact.position, true };
}
