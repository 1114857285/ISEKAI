/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#include "PhysicsWorld.h"

#include "JoltPhysicsBackend.h"
#include "KinematicFallbackPhysicsBackend.h"
#include "LegionCpuCollisionReceipt.h"
#include "LegionResidentMotionCapture.h"
#include "LegionResidentProjectileWorldAbi.h"

#include <array>
#include <cmath>

namespace {
	using IsekaiLegionCollisionReceipt::Active;
	using IsekaiLegionCollisionReceipt::Record;

	// Receipt vectors stay a single key=value token. Nine significant digits
	// retain round-trip precision for the native float fields.
#define LEGION_RECEIPT_VEC3 "(%.9g,%.9g,%.9g)"
#define LEGION_RECEIPT_VEC4 "(%.9g,%.9g,%.9g,%.9g)"
#define LEGION_RECEIPT_XYZ(v) (v).x, (v).y, (v).z
#define LEGION_RECEIPT_XYZW(v) LEGION_RECEIPT_XYZ(v), (v).w
#define LEGION_RECEIPT_FILTER " ignore=%llu secondaryIgnore=%llu onlyOwner=%llu roleMask=%u layerMask=%u includeTriggers=%u includeCharacters=%u"
#define LEGION_RECEIPT_FILTER_VALUES(f) \
	ReceiptKey((f).ignoreOwnerKey), ReceiptKey((f).secondaryIgnoreOwnerKey), \
	ReceiptKey((f).onlyOwnerKey), (f).roleMask, (f).layerMask, \
	static_cast<unsigned>((f).includeTriggers), static_cast<unsigned>((f).includeCharacters)

	unsigned long long ReceiptKey(uint64_t key) {
		return static_cast<unsigned long long>(key);
	}

	static constexpr std::array<PhysicsMaterialPreset, PhysicsMaterialCount> kPhysicsMaterialPresets = { {
		{ PhysicsMaterialId::Default, "Default", 0.55f, 0.08f, 0.05f, 0.05f, 75.0f, true, false },
		{ PhysicsMaterialId::Character, "Character", 0.65f, 0.00f, 0.05f, 0.05f, 70.0f, false, false },
		{ PhysicsMaterialId::StaticWorld, "StaticWorld", 0.72f, 0.02f, 0.05f, 0.05f, 0.0f, true, false },
		{ PhysicsMaterialId::MovingPlatform, "MovingPlatform", 0.95f, 0.00f, 0.05f, 0.05f, 0.0f, false, false },
		{ PhysicsMaterialId::Ice, "Ice", 0.04f, 0.02f, 0.01f, 0.01f, 55.0f, true, true },
		{ PhysicsMaterialId::Rubber, "Rubber", 0.70f, 0.65f, 0.04f, 0.04f, 95.0f, true, true },
		{ PhysicsMaterialId::HeavyCrate, "HeavyCrate", 0.85f, 0.02f, 0.12f, 0.18f, 160.0f, true, true },
		{ PhysicsMaterialId::LightProp, "LightProp", 0.48f, 0.05f, 0.08f, 0.16f, 55.0f, true, true },
		{ PhysicsMaterialId::Bouncy, "Bouncy", 0.38f, 0.42f, 0.34f, 0.26f, 40.0f, true, true },
		{ PhysicsMaterialId::NoFriction, "NoFriction", 0.16f, 0.10f, 0.55f, 0.22f, 35.0f, true, true }
	} };

	size_t MaterialIndex(PhysicsMaterialId id) {
		const size_t index = static_cast<size_t>(id);
		return index < PhysicsMaterialCount ? index : 0;
	}

	size_t CollisionLayerIndex(PhysicsCollisionLayer layer) {
		const size_t index = static_cast<size_t>(layer);
		return index < PhysicsCollisionLayerCount ? index : 0;
	}
}

const PhysicsMaterialPreset& GetPhysicsMaterialPreset(PhysicsMaterialId id) {
	return kPhysicsMaterialPresets[MaterialIndex(id)];
}

const char* PhysicsMaterialName(PhysicsMaterialId id) {
	return GetPhysicsMaterialPreset(id).name;
}

const char* PhysicsCollisionLayerName(PhysicsCollisionLayer layer) {
	switch (layer) {
	case PhysicsCollisionLayer::WorldStatic: return "WorldStatic";
	case PhysicsCollisionLayer::WorldDynamic: return "WorldDynamic";
	case PhysicsCollisionLayer::Character: return "Character";
	case PhysicsCollisionLayer::Trigger: return "Trigger";
	case PhysicsCollisionLayer::Query: return "Query";
	case PhysicsCollisionLayer::Projectile: return "Projectile";
	case PhysicsCollisionLayer::CameraProbe: return "CameraProbe";
	case PhysicsCollisionLayer::InteractionProbe: return "InteractionProbe";
	default: return "Unknown";
	}
}

uint32_t PhysicsCollisionLayerBit(PhysicsCollisionLayer layer) {
	const uint32_t index = static_cast<uint32_t>(layer);
	return index < 31u ? (1u << index) : 0u;
}

uint32_t PhysicsCollisionLayerMaskAll() {
	uint32_t mask = 0;
	for (size_t i = 0; i < PhysicsCollisionLayerCount; ++i) {
		mask |= 1u << static_cast<uint32_t>(i);
	}
	return mask;
}

uint32_t DefaultPhysicsCollisionMask(PhysicsCollisionLayer layer) {
	const uint32_t worldStatic = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldStatic);
	const uint32_t worldDynamic = PhysicsCollisionLayerBit(PhysicsCollisionLayer::WorldDynamic);
	const uint32_t character = PhysicsCollisionLayerBit(PhysicsCollisionLayer::Character);
	const uint32_t trigger = PhysicsCollisionLayerBit(PhysicsCollisionLayer::Trigger);
	const uint32_t projectile = PhysicsCollisionLayerBit(PhysicsCollisionLayer::Projectile);
	switch (layer) {
	case PhysicsCollisionLayer::WorldStatic:
		return worldDynamic | character | projectile;
	case PhysicsCollisionLayer::WorldDynamic:
		return worldStatic | worldDynamic | character | trigger | projectile;
	case PhysicsCollisionLayer::Character:
		return worldStatic | worldDynamic | trigger;
	case PhysicsCollisionLayer::Trigger:
		return worldDynamic | character | projectile;
	case PhysicsCollisionLayer::Projectile:
		return worldStatic | worldDynamic | trigger;
	case PhysicsCollisionLayer::Query:
	case PhysicsCollisionLayer::CameraProbe:
	case PhysicsCollisionLayer::InteractionProbe:
		return PhysicsCollisionLayerMaskAll();
	default:
		return PhysicsCollisionLayerMaskAll();
	}
}

PhysicsCollisionLayer DefaultPhysicsCollisionLayer(PhysicsColliderRole role, PhysicsBodyType bodyType, bool isTrigger) {
	if (isTrigger || role == PhysicsColliderRole::Trigger) {
		return PhysicsCollisionLayer::Trigger;
	}
	if (role == PhysicsColliderRole::Character) {
		return PhysicsCollisionLayer::Character;
	}
	if (bodyType == PhysicsBodyType::Dynamic || role == PhysicsColliderRole::DynamicPlaceholder) {
		return PhysicsCollisionLayer::WorldDynamic;
	}
	return PhysicsCollisionLayer::WorldStatic;
}

bool PhysicsCollisionLayerMaskAllows(PhysicsCollisionLayer selfLayer, uint32_t selfMask, PhysicsCollisionLayer otherLayer) {
	const uint32_t sanitizedMask = selfMask == 0 ? DefaultPhysicsCollisionMask(selfLayer) : selfMask;
	return (sanitizedMask & PhysicsCollisionLayerBit(otherLayer)) != 0;
}

bool PhysicsCollisionLayersShouldCollide(PhysicsCollisionLayer a, PhysicsCollisionLayer b) {
	return PhysicsCollisionLayerMaskAllows(a, DefaultPhysicsCollisionMask(a), b) &&
		PhysicsCollisionLayerMaskAllows(b, DefaultPhysicsCollisionMask(b), a);
}

void ApplyPhysicsMaterialPreset(PhysicsBodyDesc& body) {
	const PhysicsMaterialPreset& preset = GetPhysicsMaterialPreset(body.materialId);
	body.friction = preset.friction;
	body.restitution = preset.restitution;
	body.linearDamping = preset.linearDamping;
	body.angularDamping = preset.angularDamping;
	body.allowSleeping = preset.allowSleeping;
	body.autoMassFromDensity = preset.autoMassFromDensity;
}

float ComputePhysicsBodyVolume(const PhysicsBodyDesc& body) {
	constexpr float pi = 3.14159265358979323846f;
	switch (body.shape) {
	case PhysicsShapeType::Sphere: {
		const float r = (std::max)(0.0f, body.radius);
		return (4.0f / 3.0f) * pi * r * r * r;
	}
	case PhysicsShapeType::Capsule: {
		const float r = (std::max)(0.0f, body.radius);
		const float cylinderHeight = (std::max)(0.0f, body.height - 2.0f * r);
		const float cylinderVolume = pi * r * r * cylinderHeight;
		const float sphereVolume = (4.0f / 3.0f) * pi * r * r * r;
		return cylinderVolume + sphereVolume;
	}
	case PhysicsShapeType::Box:
	case PhysicsShapeType::HeightField:
	default:
		return (std::max)(0.0f, body.halfExtents.x * 2.0f) *
			(std::max)(0.0f, body.halfExtents.y * 2.0f) *
			(std::max)(0.0f, body.halfExtents.z * 2.0f);
	}
}

void ApplyPhysicsMaterialDensityMass(PhysicsBodyDesc& body) {
	if (!body.autoMassFromDensity || body.bodyType != PhysicsBodyType::Dynamic || body.isTrigger) {
		return;
	}
	const PhysicsMaterialPreset& preset = GetPhysicsMaterialPreset(body.materialId);
	if (preset.density <= 0.0f) {
		return;
	}
	const float volume = ComputePhysicsBodyVolume(body);
	if (!std::isfinite(volume) || volume <= 0.0f) {
		return;
	}
	body.mass = (std::max)(0.05f, (std::min)(volume * preset.density, 500.0f));
}

void PhysicsWorld::EnsureBackend() {
	if (!mBackend) {
		InitializeKinematicFallback();
	}
}

void PhysicsWorld::InitializeKinematicFallback() {
	mBackend = std::make_unique<KinematicFallbackPhysicsBackend>();
	mBackend->Initialize();
}

void PhysicsWorld::InitializeJoltStub() {
	mBackend = std::make_unique<JoltPhysicsBackendStub>();
	mBackend->Initialize();
}

bool PhysicsWorld::InitializeJolt() {
	if (std::unique_ptr<IPhysicsBackend> realBackend = CreateRealJoltPhysicsBackend()) {
		mBackend = std::move(realBackend);
		mBackend->Initialize();
		return true;
	}
	mBackend = std::make_unique<JoltPhysicsBackendStub>(GetRealJoltPhysicsBackendStatus());
	mBackend->Initialize();
	return false;
}

void PhysicsWorld::Shutdown() {
	if (mBackend) {
		mBackend->Shutdown();
		mBackend.reset();
	}
}

void PhysicsWorld::BeginFrame(float deltaTime) {
	EnsureBackend();
	mLastSubsteps = 0;
	mDroppedAccumulatedTime = 0.0f;
	mBackend->BeginFrame(deltaTime);
	if (Active()) {
		Record("world_begin", "dt=%.9g", deltaTime);
	}
}

void PhysicsWorld::SetAuthoringDeltaTime(float deltaTime) {
	EnsureBackend();
	mBackend->SetAuthoringDeltaTime(deltaTime);
}

void PhysicsWorld::StepFixed(float fixedDeltaTime) {
	EnsureBackend();
	mBackend->StepFixed(fixedDeltaTime);
	++mLastSubsteps;
	if (Active()) {
		const auto stats = mBackend->GetStats();
		Record("world_step", "dt=%.9g substep=%u backend=%u",
			fixedDeltaTime, static_cast<unsigned>(mLastSubsteps), static_cast<unsigned>(stats.backendKind));
	}
}

void PhysicsWorld::SetFixedStepFrameStats(float fixedHz, float droppedAccumulatedTime) {
	mFixedHz = fixedHz;
	mDroppedAccumulatedTime = droppedAccumulatedTime;
}

void PhysicsWorld::ClearBodies() {
	EnsureBackend();
	mBackend->ClearBodies();
}

void PhysicsWorld::FinalizeBodies() {
	EnsureBackend();
	mBackend->FinalizeBodies();
	auto& capture = LegionResidentMotion::GetCapture();
	if (auto* snapshot = capture.PrepareWorld(this)) {
		capture.AcceptWorld(ExportLegionMotionSnapshot(*snapshot));
	}
}

bool PhysicsWorld::ExportLegionMotionSnapshot(std::vector<LegionResidentMotion::MotionBody>& bodies) const {
	const auto* backend = dynamic_cast<const KinematicFallbackPhysicsBackend*>(mBackend.get());
	if (backend && backend->ExportLegionResidentMotionBodies(bodies)) return true;
	bodies.clear();
	return false;
}

bool PhysicsWorld::ExportLegionSiegeSnapshot(std::vector<LegionResidentMotion::MotionBody>& packed,
	uint32_t* firstChanged,uint32_t* changedRows) const {
	const auto* backend = dynamic_cast<const KinematicFallbackPhysicsBackend*>(mBackend.get());
	if (backend && backend->ExportLegionSiegeSnapshot(packed,firstChanged,changedRows)) return true;
	packed.clear();
	if (firstChanged) *firstChanged=0;
	if (changedRows) *changedRows=0;
	return false;
}

void PhysicsWorld::ClearStaticColliders() {
	ClearBodies();
}

bool PhysicsWorld::ExportLegionProjectileSnapshot(std::vector<LegionResidentProjectileWorldAbi::Body>& bodies,
	LegionResidentProjectileWorldAbi::Terrain& terrain, LegionResidentProjectileWorldAbi::Catalog& catalog) const {
	const auto* backend = dynamic_cast<const KinematicFallbackPhysicsBackend*>(mBackend.get());
	if (backend && backend->ExportLegionResidentProjectileWorld(bodies, terrain, catalog)) return true;
	bodies.clear();
	terrain = {};
	catalog = {};
	return false;
}

uint32_t PhysicsWorld::LegionProjectileSnapshotRevision() const {
	const auto* backend = dynamic_cast<const KinematicFallbackPhysicsBackend*>(mBackend.get());
	return backend ? backend->LegionProjectileSnapshotRevision() : 0u;
}

void PhysicsWorld::AddBody(const PhysicsBodyDesc& desc) {
	EnsureBackend();
	mBackend->AddBody(desc);
}

void PhysicsWorld::SetTerrain(const PhysicsTerrainDesc& desc) {
	EnsureBackend();
	mBackend->SetTerrain(desc);
}

void PhysicsWorld::ClearTerrain() {
	if (mBackend) {
		mBackend->ClearTerrain();
	}
}

size_t PhysicsWorld::ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const {
	const auto count = (mBackend && outStates && maxStates != 0)
		? mBackend->ReadBodyStates(outStates, maxStates) : size_t{0};
	if (Active()) {
		Record("world_body_states", "backendPresent=%u buffer=%u capacity=%zu count=%zu",
			static_cast<unsigned>(!!mBackend), static_cast<unsigned>(outStates != nullptr), maxStates, count);
		for (size_t i = 0; i < count && i < maxStates; ++i) {
			const auto& state = outStates[i];
			Record("world_body_state", "index=%zu owner=%llu bodyType=%u role=%u active=%u position=" LEGION_RECEIPT_VEC3
				" rotation=" LEGION_RECEIPT_VEC4 " linearVelocity=" LEGION_RECEIPT_VEC3 " angularVelocity=" LEGION_RECEIPT_VEC3,
				i, ReceiptKey(state.ownerKey), static_cast<unsigned>(state.bodyType), static_cast<unsigned>(state.role),
				static_cast<unsigned>(state.active), LEGION_RECEIPT_XYZ(state.position), LEGION_RECEIPT_XYZW(state.rotation),
				LEGION_RECEIPT_XYZ(state.linearVelocity), LEGION_RECEIPT_XYZ(state.angularVelocity));
		}
	}
	return count;
}

size_t PhysicsWorld::DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) {
	const auto count = (mBackend && outEvents && maxEvents != 0)
		? mBackend->DrainEvents(outEvents, maxEvents) : size_t{0};
	if (Active()) {
		Record("world_events", "backendPresent=%u buffer=%u capacity=%zu count=%zu",
			static_cast<unsigned>(!!mBackend), static_cast<unsigned>(outEvents != nullptr), maxEvents, count);
		for (size_t i = 0; i < count && i < maxEvents; ++i) {
			const auto& event = outEvents[i];
			Record("world_event", "index=%zu type=%u a=%llu b=%llu roleA=%u roleB=%u sensor=%u point=" LEGION_RECEIPT_VEC3
				" normal=" LEGION_RECEIPT_VEC3,
				i, static_cast<unsigned>(event.type), ReceiptKey(event.ownerA), ReceiptKey(event.ownerB),
				static_cast<unsigned>(event.roleA), static_cast<unsigned>(event.roleB), static_cast<unsigned>(event.sensor),
				LEGION_RECEIPT_XYZ(event.point), LEGION_RECEIPT_XYZ(event.normal));
		}
	}
	return count;
}

PhysicsImpulseResult PhysicsWorld::ApplyImpulse(const PhysicsImpulseRequest& request) {
	EnsureBackend();
	const auto result = mBackend->ApplyImpulse(request);
	if (Active()) {
		Record("world_impulse", "owner=%llu impulse=" LEGION_RECEIPT_VEC3 " angularImpulse=" LEGION_RECEIPT_VEC3
			" worldPoint=" LEGION_RECEIPT_VEC3 " useWorldPoint=%u wake=%u resultOwner=%llu found=%u dynamic=%u applied=%u status=%s",
			ReceiptKey(request.ownerKey), LEGION_RECEIPT_XYZ(request.impulse), LEGION_RECEIPT_XYZ(request.angularImpulse),
			LEGION_RECEIPT_XYZ(request.worldPoint), static_cast<unsigned>(request.useWorldPoint), static_cast<unsigned>(request.wake),
			ReceiptKey(result.ownerKey), static_cast<unsigned>(result.foundBody), static_cast<unsigned>(result.dynamicBody),
			static_cast<unsigned>(result.applied), result.status ? result.status : "null");
	}
	return result;
}

PhysicsForceResult PhysicsWorld::ApplyForce(const PhysicsForceRequest& request) {
	EnsureBackend();
	const auto result = mBackend->ApplyForce(request);
	if (Active()) {
		Record("world_force", "owner=%llu force=" LEGION_RECEIPT_VEC3 " torque=" LEGION_RECEIPT_VEC3
			" worldPoint=" LEGION_RECEIPT_VEC3 " useWorldPoint=%u wake=%u resultOwner=%llu found=%u dynamic=%u applied=%u status=%s",
			ReceiptKey(request.ownerKey), LEGION_RECEIPT_XYZ(request.force), LEGION_RECEIPT_XYZ(request.torque),
			LEGION_RECEIPT_XYZ(request.worldPoint), static_cast<unsigned>(request.useWorldPoint), static_cast<unsigned>(request.wake),
			ReceiptKey(result.ownerKey), static_cast<unsigned>(result.foundBody), static_cast<unsigned>(result.dynamicBody),
			static_cast<unsigned>(result.applied), result.status ? result.status : "null");
	}
	return result;
}

void PhysicsWorld::AddStaticBox(const PhysicsStaticBoxDesc& desc) {
	PhysicsBodyDesc body = {};
	body.ownerKey = desc.ownerKey;
	body.shape = PhysicsShapeType::Box;
	body.bodyType = PhysicsBodyType::Static;
	body.role = PhysicsColliderRole::Wall;
	body.materialId = PhysicsMaterialId::StaticWorld;
	body.collisionLayer = PhysicsCollisionLayer::WorldStatic;
	body.collisionMask = DefaultPhysicsCollisionMask(body.collisionLayer);
	body.center = desc.center;
	body.halfExtents = desc.halfExtents;
	ApplyPhysicsMaterialPreset(body);
	AddBody(body);
}

PhysicsCharacterMoveResult PhysicsWorld::MoveCharacter(const PhysicsCharacterMoveRequest& request) {
	EnsureBackend();
	const auto result = mBackend->MoveCharacter(request);
	if (Active()) {
		const auto& desc = request.desc;
		Record("world_move", "owner=%llu id=%u gen=%u domainPresent=%u epoch=%llu identity=%llu rev=%llu"
			" start=" LEGION_RECEIPT_VEC3 " radius=%.9g height=%.9g groundY=%.9g stepHeight=%.9g groundSnap=%.9g skin=%.9g minMove=%.9g"
			" maxSlides=%d maxSlope=%.9g mass=%.9g strength=%.9g predictiveDistance=%.9g currentVelocity=" LEGION_RECEIPT_VEC3
			" desiredHorizontalVelocity=" LEGION_RECEIPT_VEC3 " desiredVerticalVelocity=%.9g dt=%.9g gravity=%.9g jumpSpeed=%.9g"
			" maxFallSpeed=%.9g jump=%u overrideVertical=%u resultId=%u resultGen=%u position=" LEGION_RECEIPT_VEC3
			" velocity=" LEGION_RECEIPT_VEC3 " groundNormal=" LEGION_RECEIPT_VEC3 " grounded=%u collisions=%u",
			ReceiptKey(desc.ownerKey), request.handle.id, request.handle.generation, static_cast<unsigned>(desc.lifetime.domain != nullptr),
			ReceiptKey(desc.lifetime.epoch), ReceiptKey(desc.lifetime.identity), ReceiptKey(desc.lifetime.revision),
			LEGION_RECEIPT_XYZ(desc.position), desc.radius, desc.height, desc.groundY, desc.stepHeight, desc.groundSnapDistance,
			desc.skinWidth, desc.minMoveDistance, desc.maxSlideIterations, desc.maxSlopeAngleDeg, desc.mass, desc.maxStrength,
			desc.predictiveContactDistance, LEGION_RECEIPT_XYZ(request.currentVelocity), LEGION_RECEIPT_XYZ(request.desiredHorizontalVelocity),
			request.desiredVerticalVelocity, request.deltaTime, request.gravity, request.jumpSpeed, request.maxFallSpeed,
			static_cast<unsigned>(request.jumpPressed), static_cast<unsigned>(request.overrideVerticalVelocity),
			result.handle.id, result.handle.generation, LEGION_RECEIPT_XYZ(result.position), LEGION_RECEIPT_XYZ(result.velocity),
			LEGION_RECEIPT_XYZ(result.groundNormal), static_cast<unsigned>(result.grounded), result.collisionCount);
	}
	return result;
}

void PhysicsWorld::PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) {
	if (mBackend && domain && keep) mBackend->PruneCharacterControllers(domain, keep);
}

PhysicsRaycastHit PhysicsWorld::Raycast(const PhysicsRaycastRequest& request) const {
	const auto result = mBackend ? mBackend->Raycast(request) : PhysicsRaycastHit{};
	if (Active()) {
		Record("world_ray", "backendPresent=%u origin=" LEGION_RECEIPT_VEC3 " direction=" LEGION_RECEIPT_VEC3 " maxDistance=%.9g"
			LEGION_RECEIPT_FILTER " hit=%u owner=%llu shape=%u role=%u position=" LEGION_RECEIPT_VEC3 " normal=" LEGION_RECEIPT_VEC3 " distance=%.9g",
			static_cast<unsigned>(!!mBackend), LEGION_RECEIPT_XYZ(request.origin), LEGION_RECEIPT_XYZ(request.direction),
			request.maxDistance, LEGION_RECEIPT_FILTER_VALUES(request.filter), static_cast<unsigned>(result.hit),
			ReceiptKey(result.ownerKey), static_cast<unsigned>(result.shape), static_cast<unsigned>(result.role),
			LEGION_RECEIPT_XYZ(result.position), LEGION_RECEIPT_XYZ(result.normal), result.distance);
	}
	return result;
}

size_t PhysicsWorld::Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const {
	const auto count = (mBackend && outHits && maxHits != 0)
		? mBackend->Overlap(request, outHits, maxHits) : size_t{0};
	if (Active()) {
		Record("world_overlap", "backendPresent=%u buffer=%u capacity=%zu shape=%u center=" LEGION_RECEIPT_VEC3
			" rotation=" LEGION_RECEIPT_VEC4 " halfExtents=" LEGION_RECEIPT_VEC3 " radius=%.9g height=%.9g" LEGION_RECEIPT_FILTER " count=%zu",
			static_cast<unsigned>(!!mBackend), static_cast<unsigned>(outHits != nullptr), maxHits, static_cast<unsigned>(request.shape),
			LEGION_RECEIPT_XYZ(request.center), LEGION_RECEIPT_XYZW(request.rotation), LEGION_RECEIPT_XYZ(request.halfExtents),
			request.radius, request.height, LEGION_RECEIPT_FILTER_VALUES(request.filter), count);
		for (size_t i = 0; i < count && i < maxHits; ++i) {
			const auto& hit = outHits[i];
			Record("world_overlap_hit", "index=%zu owner=%llu shape=%u role=%u center=" LEGION_RECEIPT_VEC3,
				i, ReceiptKey(hit.ownerKey), static_cast<unsigned>(hit.shape), static_cast<unsigned>(hit.role), LEGION_RECEIPT_XYZ(hit.center));
		}
	}
	return count;
}

PhysicsSweepHit PhysicsWorld::Sweep(const PhysicsSweepRequest& request) const {
	const auto result = mBackend ? mBackend->Sweep(request) : PhysicsSweepHit{};
	using namespace IsekaiLegionCollisionReceipt;
	const bool observeBlocked = result.hit && !result.startPenetrating && result.ownerKey &&
		(result.role == PhysicsColliderRole::Wall || result.role == PhysicsColliderRole::Kinematic) &&
		result.fraction >= 0.0f && result.fraction < 1.0f && request.maxDistance > 0.0f &&
		WantsPositive(PositiveCase::Sweep);
	if (Active() || observeBlocked) {
		const auto write = [&](auto sink, auto key) {
			sink(key, "backendPresent=%u shape=%u origin=" LEGION_RECEIPT_VEC3 " target=" LEGION_RECEIPT_VEC3
			" direction=" LEGION_RECEIPT_VEC3 " rotation=" LEGION_RECEIPT_VEC4 " maxDistance=%.9g halfExtents=" LEGION_RECEIPT_VEC3
			" radius=%.9g height=%.9g skin=%.9g" LEGION_RECEIPT_FILTER
			" hit=%u startPenetrating=%u owner=%llu hitShape=%u role=%u position=" LEGION_RECEIPT_VEC3 " normal=" LEGION_RECEIPT_VEC3
			" distance=%.9g fraction=%.9g penetrationDepth=%.9g",
			static_cast<unsigned>(!!mBackend), static_cast<unsigned>(request.shape), LEGION_RECEIPT_XYZ(request.origin),
			LEGION_RECEIPT_XYZ(request.target), LEGION_RECEIPT_XYZ(request.direction), LEGION_RECEIPT_XYZW(request.rotation),
			request.maxDistance, LEGION_RECEIPT_XYZ(request.halfExtents), request.radius, request.height, request.skinWidth,
			LEGION_RECEIPT_FILTER_VALUES(request.filter), static_cast<unsigned>(result.hit), static_cast<unsigned>(result.startPenetrating),
			ReceiptKey(result.ownerKey), static_cast<unsigned>(result.shape), static_cast<unsigned>(result.role),
			LEGION_RECEIPT_XYZ(result.position), LEGION_RECEIPT_XYZ(result.normal), result.distance, result.fraction, result.penetrationDepth);
		};
		if (observeBlocked) write(RecordPositive, PositiveCase::Sweep);
		else write(Record, "world_sweep");
	}
	return result;
}

#undef LEGION_RECEIPT_FILTER_VALUES
#undef LEGION_RECEIPT_FILTER
#undef LEGION_RECEIPT_XYZW
#undef LEGION_RECEIPT_XYZ
#undef LEGION_RECEIPT_VEC4
#undef LEGION_RECEIPT_VEC3

PhysicsSweepHit PhysicsWorld::SweepCapsule(const DirectX::XMFLOAT3& origin, float radius, float height, const DirectX::XMFLOAT3& delta, const PhysicsQueryFilter& filter, float skinWidth) const {
	PhysicsSweepRequest request = {};
	request.shape = PhysicsShapeType::Capsule;
	request.origin = origin;
	request.target = {
		origin.x + delta.x,
		origin.y + delta.y,
		origin.z + delta.z
	};
	request.direction = delta;
	request.maxDistance = std::sqrt(delta.x * delta.x + delta.y * delta.y + delta.z * delta.z);
	request.radius = radius;
	request.height = height;
	request.skinWidth = skinWidth;
	request.filter = filter;
	return Sweep(request);
}

DirectX::XMFLOAT3 PhysicsWorld::ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const {
	if (!mBackend) {
		if (outBlocked) {
			*outBlocked = false;
		}
		return desiredPosition;
	}
	return mBackend->ResolveCameraPosition(focus, desiredPosition, radius, outBlocked);
}

void PhysicsWorld::BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const {
	if (mBackend) {
		mBackend->BuildDebugDraw(debugDraw, settings);
	}
}

PhysicsWorldStats PhysicsWorld::GetStats() const {
	PhysicsWorldStats stats = mBackend ? mBackend->GetStats() : PhysicsWorldStats{};
	stats.fixedHz = mFixedHz;
	stats.lastSubsteps = mLastSubsteps;
	stats.droppedAccumulatedTime = mDroppedAccumulatedTime;
	return stats;
}
