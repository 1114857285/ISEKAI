/*
Interview Review Notes / 面接レビュー注釈
JP: Gameplay、ECS、物理のデータ層です。AI は視覚結果だけでなく、状態・接地・行動チェーンも確認します。
EN: Gameplay, ECS, and physics data layer. AI validation uses state, grounding, and action chains in addition to visuals.
Focus: gameplay / ECS / physics subsystem.
*/

#pragma once

#include <DirectXMath.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

class DebugDrawSystem;
struct DebugDrawSettings;
namespace LegionResidentProjectileWorldAbi { struct Body; struct Terrain; struct Catalog; }
namespace LegionResidentMotion { struct MotionBody; }

struct PhysicsCharacterHandle {
	uint32_t id = 0;
	uint32_t generation = 0;

	bool IsValid() const { return id != 0; }
};

enum class PhysicsShapeType {
	Box,
	Sphere,
	Capsule,
	HeightField
};

enum class PhysicsBodyType {
	Static,
	Kinematic,
	Dynamic
};

enum class PhysicsColliderRole {
	Ground,
	Wall,
	Trigger,
	Character,
	Kinematic,
	DynamicPlaceholder
};

enum class PhysicsMaterialId {
	Default,
	Character,
	StaticWorld,
	MovingPlatform,
	Ice,
	Rubber,
	HeavyCrate,
	LightProp,
	Bouncy,
	NoFriction,
	Count
};

enum class PhysicsCollisionLayer {
	WorldStatic,
	WorldDynamic,
	Character,
	Trigger,
	Query,
	Projectile,
	CameraProbe,
	InteractionProbe,
	Count
};

enum class PhysicsBackendKind {
	None,
	KinematicFallback,
	JoltStub,
	Jolt
};

static constexpr size_t PhysicsMaterialCount = static_cast<size_t>(PhysicsMaterialId::Count);
static constexpr size_t PhysicsCollisionLayerCount = static_cast<size_t>(PhysicsCollisionLayer::Count);

struct PhysicsBodyDesc;

struct PhysicsMaterialPreset {
	PhysicsMaterialId id = PhysicsMaterialId::Default;
	const char* name = "Default";
	float friction = 0.55f;
	float restitution = 0.08f;
	float linearDamping = 0.05f;
	float angularDamping = 0.05f;
	float density = 1.0f;
	bool allowSleeping = true;
	bool autoMassFromDensity = false;
};

const PhysicsMaterialPreset& GetPhysicsMaterialPreset(PhysicsMaterialId id);
const char* PhysicsMaterialName(PhysicsMaterialId id);
const char* PhysicsCollisionLayerName(PhysicsCollisionLayer layer);
uint32_t PhysicsCollisionLayerBit(PhysicsCollisionLayer layer);
uint32_t PhysicsCollisionLayerMaskAll();
uint32_t DefaultPhysicsCollisionMask(PhysicsCollisionLayer layer);
PhysicsCollisionLayer DefaultPhysicsCollisionLayer(PhysicsColliderRole role, PhysicsBodyType bodyType, bool isTrigger);
bool PhysicsCollisionLayersShouldCollide(PhysicsCollisionLayer a, PhysicsCollisionLayer b);
bool PhysicsCollisionLayerMaskAllows(PhysicsCollisionLayer selfLayer, uint32_t selfMask, PhysicsCollisionLayer otherLayer);
void ApplyPhysicsMaterialPreset(PhysicsBodyDesc& body);
float ComputePhysicsBodyVolume(const PhysicsBodyDesc& body);
void ApplyPhysicsMaterialDensityMass(PhysicsBodyDesc& body);

struct PhysicsStaticBoxDesc {
	uint64_t ownerKey = 0;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
};

struct PhysicsBodyDesc {
	uint64_t ownerKey = 0;
	PhysicsShapeType shape = PhysicsShapeType::Box;
	PhysicsBodyType bodyType = PhysicsBodyType::Static;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	PhysicsMaterialId materialId = PhysicsMaterialId::Default;
	PhysicsCollisionLayer collisionLayer = PhysicsCollisionLayer::WorldStatic;
	uint32_t collisionMask = 0;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
	DirectX::XMFLOAT3 linearVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f };
	float radius = 0.5f;
	float height = 1.0f;
	float mass = 1.0f;
	bool autoMassFromDensity = false;
	float gravityFactor = 1.0f;
	float friction = 0.55f;
	float restitution = 0.08f;
	float linearDamping = 0.05f;
	float angularDamping = 0.05f;
	bool allowSleeping = true;
	bool isTrigger = false;
	const char* debugName = nullptr;
};

struct PhysicsTerrainDesc {
	uint64_t ownerKey = 0;
	const char* debugName = nullptr;
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	uint32_t sampleCount = 0;
	float spacing = 1.0f;
	std::vector<float> heights;
	PhysicsMaterialId materialId = PhysicsMaterialId::StaticWorld;
	PhysicsCollisionLayer collisionLayer = PhysicsCollisionLayer::WorldStatic;
	uint32_t collisionMask = 0;
	// Opt in only for a local walkable height field whose surrounding support
	// is supplied by real colliders. The fallback motor will not use groundY.
	bool supportsFallbackCharacters = false;
	// Optional unique content identity for a project-owned dynamic heightfield.
	// Zero retains value-based comparison. Do not reuse a revision after edits.
	uint64_t sampleRevision = 0;
	// Local authored terrain may carry narrow, rotated decks. Resolve their
	// actual box face instead of its bounding box when choosing support.
	bool orientedStaticGround = false;
};

// Interpolate on the two actual planes sharing the 00--11 diagonal. Used by
// the fallback motor, its rays and authored things attached to that surface.
inline float WalkableHeightfieldTriangle(float h00, float h10, float h01, float h11, float tx, float tz) {
	return h00 + (tz >= tx ? (h11-h01)*tx + (h01-h00)*tz : (h10-h00)*tx + (h11-h10)*tz);
}

inline bool SamePhysicsTerrainSnapshot(const PhysicsTerrainDesc& a, const PhysicsTerrainDesc& b) {
	return a.sampleRevision != 0 && a.sampleRevision == b.sampleRevision &&
		a.ownerKey == b.ownerKey && a.sampleCount == b.sampleCount && a.spacing == b.spacing &&
		a.origin.x == b.origin.x && a.origin.y == b.origin.y && a.origin.z == b.origin.z &&
		a.materialId == b.materialId && a.collisionLayer == b.collisionLayer &&
		a.collisionMask == b.collisionMask && a.supportsFallbackCharacters == b.supportsFallbackCharacters &&
		a.orientedStaticGround == b.orientedStaticGround;
}

struct PhysicsBodyState {
	uint64_t ownerKey = 0;
	PhysicsBodyType bodyType = PhysicsBodyType::Static;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 linearVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 angularVelocity = { 0.0f, 0.0f, 0.0f };
	bool active = false;
};

struct PhysicsImpulseRequest {
	uint64_t ownerKey = 0;
	DirectX::XMFLOAT3 impulse = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 angularImpulse = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 worldPoint = { 0.0f, 0.0f, 0.0f };
	bool useWorldPoint = false;
	bool wake = true;
	const char* debugName = nullptr;
};

struct PhysicsImpulseResult {
	bool foundBody = false;
	bool dynamicBody = false;
	bool applied = false;
	uint64_t ownerKey = 0;
	const char* status = "None";
};

struct PhysicsForceRequest {
	uint64_t ownerKey = 0;
	DirectX::XMFLOAT3 force = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 torque = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 worldPoint = { 0.0f, 0.0f, 0.0f };
	bool useWorldPoint = false;
	bool wake = true;
	const char* debugName = nullptr;
};

struct PhysicsForceResult {
	bool foundBody = false;
	bool dynamicBody = false;
	bool applied = false;
	uint64_t ownerKey = 0;
	const char* status = "None";
};

struct PhysicsQueryFilter {
	uint64_t ignoreOwnerKey = 0;
	uint32_t roleMask = 0xffffffffu;
	uint32_t layerMask = 0xffffffffu;
	bool includeTriggers = true;
	bool includeCharacters = false;
	// Nonzero selects one exact collider owner for attribution, never world clearance.
	uint64_t onlyOwnerKey = 0;
	// Query-local second exclusion (e.g. the exact damage target's own proxy).
	// Never advance a ray origin to skip it: an overlapping world wall must remain visible.
	uint64_t secondaryIgnoreOwnerKey = 0;
};

struct PhysicsRaycastRequest {
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 direction = { 0.0f, -1.0f, 0.0f };
	float maxDistance = 1000.0f;
	PhysicsQueryFilter filter = {};
};

struct PhysicsRaycastHit {
	bool hit = false;
	uint64_t ownerKey = 0;
	PhysicsShapeType shape = PhysicsShapeType::Box;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	float distance = 0.0f;
	const char* debugName = nullptr;
};

struct PhysicsOverlapRequest {
	PhysicsShapeType shape = PhysicsShapeType::Box;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
	float radius = 0.5f;
	float height = 1.0f;
	PhysicsQueryFilter filter = {};
};

struct PhysicsOverlapHit {
	uint64_t ownerKey = 0;
	PhysicsShapeType shape = PhysicsShapeType::Box;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	DirectX::XMFLOAT3 center = { 0.0f, 0.0f, 0.0f };
	const char* debugName = nullptr;
};

struct PhysicsSweepRequest {
	PhysicsShapeType shape = PhysicsShapeType::Capsule;
	DirectX::XMFLOAT3 origin = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 target = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 direction = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT4 rotation = { 0.0f, 0.0f, 0.0f, 1.0f };
	float maxDistance = 0.0f;
	DirectX::XMFLOAT3 halfExtents = { 0.5f, 0.5f, 0.5f };
	float radius = 0.5f;
	float height = 1.0f;
	float skinWidth = 0.03f;
	PhysicsQueryFilter filter = {};
};

struct PhysicsSweepHit {
	bool hit = false;
	bool startPenetrating = false;
	uint64_t ownerKey = 0;
	PhysicsShapeType shape = PhysicsShapeType::Box;
	PhysicsColliderRole role = PhysicsColliderRole::Wall;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	float distance = 0.0f;
	float fraction = 0.0f;
	float penetrationDepth = 0.0f;
	const char* debugName = nullptr;
};

struct PhysicsSweepDebugState {
	bool valid = false;
	DirectX::XMFLOAT3 start = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 end = { 0.0f, 0.0f, 0.0f };
	PhysicsSweepHit hit = {};
	float radius = 0.0f;
	float height = 0.0f;
};

struct PhysicsContactEvent {
	enum class Type {
		ContactBegin,
		ContactEnd,
		TriggerEnter,
		TriggerStay,
		TriggerExit
	};

	Type type = Type::ContactBegin;
	uint64_t ownerA = 0;
	uint64_t ownerB = 0;
	PhysicsColliderRole roleA = PhysicsColliderRole::Wall;
	PhysicsColliderRole roleB = PhysicsColliderRole::Wall;
	DirectX::XMFLOAT3 point = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 normal = { 0.0f, 1.0f, 0.0f };
	bool sensor = false;
	std::string label;
};

// Optional, simulation-owned controller identity. Keep authoring/query ownerKey
// independent: its existing value also identifies colliders in gameplay queries.
struct PhysicsCharacterLifetime {
	const void* domain = nullptr;
	uint64_t epoch = 0;
	uint64_t identity = 0;
	uint64_t revision = 0;

	bool operator==(const PhysicsCharacterLifetime& other) const {
		return domain == other.domain && epoch == other.epoch &&
			identity == other.identity && revision == other.revision;
	}
};
using PhysicsCharacterKeepPredicate = bool (*)(const PhysicsCharacterLifetime&);

struct PhysicsCharacterDesc {
	uint64_t ownerKey = 0;
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	float radius = 0.35f;
	float height = 1.8f;
	float groundY = 0.0f;
	float stepHeight = 0.38f;
	float groundSnapDistance = 0.32f;
	float skinWidth = 0.035f;
	float minMoveDistance = 0.001f;
	int maxSlideIterations = 3;
	float maxSlopeAngleDeg = 50.0f;
	float mass = 70.0f;
	float maxStrength = 600.0f;
	float predictiveContactDistance = 0.08f;
	const char* debugName = nullptr;
	PhysicsCharacterLifetime lifetime = {};
};

struct PhysicsCharacterMoveRequest {
	PhysicsCharacterHandle handle = {};
	PhysicsCharacterDesc desc = {};
	DirectX::XMFLOAT3 currentVelocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 desiredHorizontalVelocity = { 0.0f, 0.0f, 0.0f };
	float desiredVerticalVelocity = 0.0f;
	float deltaTime = 0.0f;
	float gravity = -18.0f;
	float jumpSpeed = 5.2f;
	float maxFallSpeed = 24.0f;
	bool jumpPressed = false;
	bool overrideVerticalVelocity = false;
};

struct PhysicsCharacterMoveResult {
	PhysicsCharacterHandle handle = {};
	DirectX::XMFLOAT3 position = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 velocity = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 groundNormal = { 0.0f, 1.0f, 0.0f };
	bool grounded = false;
	uint32_t collisionCount = 0;
};

struct PhysicsWorldStats {
	size_t characters = 0;
	size_t bodies = 0;
	size_t staticBoxes = 0;
	size_t groundBodies = 0;
	size_t wallBodies = 0;
	size_t triggerBodies = 0;
	size_t kinematicBodies = 0;
	size_t dynamicPlaceholderBodies = 0;
	size_t dynamicActiveBodies = 0;
	size_t dynamicSleepingBodies = 0;
	size_t characterCapsules = 0;
	size_t terrainBodies = 0;
	bool terrainSubmitted = false;
	uint32_t terrainSampleCount = 0;
	float terrainSpacing = 0.0f;
	uint64_t simulationSteps = 0;
	float fixedHz = 0.0f;
	uint32_t lastSubsteps = 0;
	float droppedAccumulatedTime = 0.0f;
	uint64_t characterMoves = 0;
	uint64_t characterContacts = 0;
	size_t characterVirtualCount = 0;
	bool characterVirtualActive = false;
	const char* characterGroundState = "None";
	uint64_t groundOwnerKey = 0;
	DirectX::XMFLOAT3 groundVelocity = { 0.0f, 0.0f, 0.0f };
	bool maxHitsExceeded = false;
	uint64_t raycastQueries = 0;
	uint64_t overlapQueries = 0;
	uint64_t sweepQueries = 0;
	uint64_t sweepHits = 0;
	uint64_t penetrationResolves = 0;
	uint64_t backendContactEvents = 0;
	uint64_t backendTriggerEvents = 0;
	uint64_t impulseRequests = 0;
	uint64_t impulseApplied = 0;
	uint64_t impulseMisses = 0;
	uint64_t lastImpulseOwnerKey = 0;
	DirectX::XMFLOAT3 lastImpulse = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 lastAngularImpulse = { 0.0f, 0.0f, 0.0f };
	const char* lastImpulseStatus = "None";
	uint64_t forceRequests = 0;
	uint64_t forceApplied = 0;
	uint64_t forceMisses = 0;
	uint64_t lastForceOwnerKey = 0;
	DirectX::XMFLOAT3 lastForce = { 0.0f, 0.0f, 0.0f };
	DirectX::XMFLOAT3 lastTorque = { 0.0f, 0.0f, 0.0f };
	const char* lastForceStatus = "None";
	std::array<size_t, PhysicsMaterialCount> materialBodyCounts = {};
	std::array<size_t, PhysicsCollisionLayerCount> collisionLayerBodyCounts = {};
	uint64_t sceneQueryHits = 0;
	uint32_t lastFrameContacts = 0;
	uint32_t lastFrameBackendEvents = 0;
	uint32_t lastFrameQueryHits = 0;
	bool lastSweepStartPenetrating = false;
	float lastSweepDistance = 0.0f;
	float lastSweepSkinWidth = 0.0f;
	DirectX::XMFLOAT3 lastSweepNormal = { 0.0f, 1.0f, 0.0f };
	DirectX::XMFLOAT3 lastSweepPosition = { 0.0f, 0.0f, 0.0f };
	uint64_t lastSweepOwnerKey = 0;
	const char* lastSweepRole = "None";
	const char* lastSweepDebugName = "None";
	float lastCharacterY = 0.0f;
	float lastCharacterVelocityY = 0.0f;
	float lastCharacterGroundY = 0.0f;
	float lastCharacterStepHeight = 0.0f;
	bool lastCharacterGrounded = false;
	bool lastCharacterSteppedUp = false;
	const char* lastCollisionRole = "None";
	const char* backendName = "None";
	const char* backendStatus = "None";
	PhysicsBackendKind backendKind = PhysicsBackendKind::None;
	bool realBackend = false;
	bool fallbackActive = false;
};

class IPhysicsBackend {
public:
	virtual ~IPhysicsBackend() = default;
	virtual void Initialize() = 0;
	virtual void Shutdown() = 0;
	virtual void BeginFrame(float deltaTime) = 0;
	virtual void SetAuthoringDeltaTime(float deltaTime) = 0;
	virtual void StepFixed(float fixedDeltaTime) = 0;
	virtual void ClearBodies() = 0;
	virtual void FinalizeBodies() = 0;
	virtual void AddBody(const PhysicsBodyDesc& desc) = 0;
	virtual void SetTerrain(const PhysicsTerrainDesc& desc) = 0;
	virtual void ClearTerrain() = 0;
	virtual size_t ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const = 0;
	virtual size_t DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents) = 0;
	virtual PhysicsImpulseResult ApplyImpulse(const PhysicsImpulseRequest& request) = 0;
	virtual PhysicsForceResult ApplyForce(const PhysicsForceRequest& request) = 0;
	virtual PhysicsCharacterMoveResult MoveCharacter(const PhysicsCharacterMoveRequest& request) = 0;
	virtual void PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep) = 0;
	virtual PhysicsRaycastHit Raycast(const PhysicsRaycastRequest& request) const = 0;
	virtual size_t Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const = 0;
	virtual PhysicsSweepHit Sweep(const PhysicsSweepRequest& request) const = 0;
	virtual DirectX::XMFLOAT3 ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked) const = 0;
	virtual void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const = 0;
	virtual PhysicsWorldStats GetStats() const = 0;
};

class PhysicsWorld {
public:
	void InitializeKinematicFallback();
	void InitializeJoltStub();
	bool InitializeJolt();
	void Shutdown();
	void BeginFrame(float deltaTime);
	void SetAuthoringDeltaTime(float deltaTime);
	void StepFixed(float fixedDeltaTime);
	void SetFixedStepFrameStats(float fixedHz, float droppedAccumulatedTime);
	void ClearBodies();
	void FinalizeBodies();
	void ClearStaticColliders();
	void AddBody(const PhysicsBodyDesc& desc);
	void SetTerrain(const PhysicsTerrainDesc& desc);
	void ClearTerrain();
	void AddStaticBox(const PhysicsStaticBoxDesc& desc);
	size_t ReadBodyStates(PhysicsBodyState* outStates, size_t maxStates) const;
	size_t DrainEvents(PhysicsContactEvent* outEvents, size_t maxEvents);
	PhysicsImpulseResult ApplyImpulse(const PhysicsImpulseRequest& request);
	PhysicsForceResult ApplyForce(const PhysicsForceRequest& request);
	PhysicsCharacterMoveResult MoveCharacter(const PhysicsCharacterMoveRequest& request);
	void PruneCharacterControllers(const void* domain, PhysicsCharacterKeepPredicate keep);
	PhysicsRaycastHit Raycast(const PhysicsRaycastRequest& request) const;
	// Internal ordinary-legion consumer snapshot. Only the active backend may
	// certify the complete native projectile query domain at the call boundary.
	bool ExportLegionMotionSnapshot(std::vector<LegionResidentMotion::MotionBody>& bodies) const;
	// With both range outputs, pass the previous snapshot of this same session
	// in place. The returned span is relative to that publication. Failure
	// always invalidates the snapshot; the caller must not submit stale rows.
	bool ExportLegionSiegeSnapshot(std::vector<LegionResidentMotion::MotionBody>& packed,
		uint32_t* firstChanged=nullptr,uint32_t* changedRows=nullptr) const;
	bool ExportLegionProjectileSnapshot(std::vector<LegionResidentProjectileWorldAbi::Body>&,
		LegionResidentProjectileWorldAbi::Terrain&, LegionResidentProjectileWorldAbi::Catalog&) const;
	uint32_t LegionProjectileSnapshotRevision() const;
	bool IsQueryAvailable() const { return mBackend != nullptr; }
	size_t Overlap(const PhysicsOverlapRequest& request, PhysicsOverlapHit* outHits, size_t maxHits) const;
	PhysicsSweepHit Sweep(const PhysicsSweepRequest& request) const;
	PhysicsSweepHit SweepCapsule(const DirectX::XMFLOAT3& origin, float radius, float height, const DirectX::XMFLOAT3& delta, const PhysicsQueryFilter& filter, float skinWidth = 0.03f) const;
	DirectX::XMFLOAT3 ResolveCameraPosition(const DirectX::XMFLOAT3& focus, const DirectX::XMFLOAT3& desiredPosition, float radius, bool* outBlocked = nullptr) const;
	void BuildDebugDraw(DebugDrawSystem& debugDraw, const DebugDrawSettings& settings) const;
	PhysicsWorldStats GetStats() const;

private:
	void EnsureBackend();

	std::unique_ptr<IPhysicsBackend> mBackend;
	float mFixedHz = 0.0f;
	uint32_t mLastSubsteps = 0;
	float mDroppedAccumulatedTime = 0.0f;
};
