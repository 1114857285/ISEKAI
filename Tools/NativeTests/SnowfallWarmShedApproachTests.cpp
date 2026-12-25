#include "../../SnowfallSnowField.h"
#include "../../IsekaiSandboxScale.h"
#include "../../IsekaiSnowfallWarmShedService.h"

#include <cstdio>
#include <memory>
#include <string>
#include <vector>

// Installed content / geometry arithmetic only: no player, scene, renderer,
// collision backend or time-stepped model is run by this executable.
using namespace SnowfallSnow;
namespace Ramp = SnowfallSnow::WarmShedA;

static_assert(Ramp::FloorY-Ramp::CrownY < 0.12f);
static_assert(Ramp::CoreHalfWidth > Ramp::DoorWidth*0.5f + 0.34f + 0.035f);
static_assert(Ramp::ShapeAt(17.4f, 11.4f).progress == 1.0f);
static_assert(Ramp::ShapeAt(17.6f, 11.6f).snowMobility == 0.0f);
static_assert(Ramp::ShapeAt(17.4f, 15.0f).snowMobility == 0.0f);
static_assert(Ramp::ShapeAt(17.4f, 17.2f).snowMobility == 1.0f);
static_assert(Ramp::CellBounds(0.52f, 0.0f, 1.0f).minimum == 0.52f);
static_assert(Ramp::CellBounds(0.52f, 0.0f, 1.0f).maximum == 0.52f);

namespace {
// Capture only the consumer source's authored axis-aligned placements. This
// deliberately has no production scene, physics, GPU or runtime binding.
enum class PrimitiveMeshKind { Cube };
enum class PhysicsColliderRole { Wall, Ground };
enum class EcsInteractableKind { Pickup };
struct Box {
	std::string id;
	DirectX::XMFLOAT3 center, size;
	PhysicsColliderRole role;
};
struct GameplayTestLevelDesc {
	std::vector<Box> boxes;
	struct ServiceSource {
		std::string name;
		DirectX::XMFLOAT3 position;
		bool oneShot;
		bool renderable;
	};
	std::vector<ServiceSource> services;
};
void AddIsekaiBox(GameplayTestLevelDesc& out, const char* name, DirectX::XMFLOAT3 center,
	DirectX::XMFLOAT3 size, const DirectX::XMFLOAT4&, PhysicsColliderRole role) {
	out.boxes.push_back({name,center,size,role});
}
void AddIsekaiGroundCollision(GameplayTestLevelDesc& out, const char* name,
	DirectX::XMFLOAT3 center, DirectX::XMFLOAT3 size) {
	out.boxes.push_back({name,center,size,PhysicsColliderRole::Ground});
}
void AddIsekaiStaticVisual(GameplayTestLevelDesc&, const char*, PrimitiveMeshKind,
	const DirectX::XMFLOAT3&, const DirectX::XMFLOAT3&, const DirectX::XMFLOAT4&) {}
void AddIsekaiGabledRoofAsset(GameplayTestLevelDesc&, const char*, const DirectX::XMFLOAT3&,
	float,float,float,float,const DirectX::XMFLOAT4&,const DirectX::XMFLOAT4&) {}
void AddIsekaiPointLight(GameplayTestLevelDesc&, const char*, const DirectX::XMFLOAT3&,
	const DirectX::XMFLOAT3&,float,float) {}
void AddIsekaiStaticInteractable(GameplayTestLevelDesc& out, const char* name, const char*,
	EcsInteractableKind, const DirectX::XMFLOAT3& position, float, float, float, bool oneShot, bool renderable) {
	out.services.push_back({name, position, oneShot, renderable});
}

#include "../../IsekaiSnowfallWarmShedA.inl"

bool CheckNativeContentSource() {
	using IsekaiSandboxScale::SnowfallMeters;
	GameplayTestLevelDesc authored{};
	AddSnowfallWarmShedA(authored);
	unsigned floors = 0, issues = 0, walkProbes = 0;
	bool hasMain = false, hasSupply = false;
	for (const auto& box : authored.boxes) {
		if (box.role != PhysicsColliderRole::Ground) continue;
		const bool main = box.id == "Isekai.Snowfall.WarmShedA.Floor.Main";
		const bool supply = box.id == "Isekai.Snowfall.WarmShedA.Floor.Supply";
		hasMain |= main;
		hasSupply |= supply;
		if ((!main && !supply) || std::fabs(box.center.y+.5f*box.size.y-Ramp::FloorY) > .00001f ||
			std::fabs(box.center.y-.5f*box.size.y-IsekaiSandboxScale::SnowfallSafetyBedTopY) > .00001f) ++issues;
		++floors;
	}
	const auto check = [&](float x, float z, bool needFloor) {
		const auto center = SnowfallMeters(x,Ramp::FloorY,z);
		bool hasFloor = false;
		for (const auto& box : authored.boxes) {
			const float dx = std::fabs(center.x-box.center.x)-.5f*box.size.x;
			const float dz = std::fabs(center.z-box.center.z)-.5f*box.size.z;
			if (box.role == PhysicsColliderRole::Ground) {
				hasFloor |= dx < .0001f && dz < .0001f;
				continue;
			}
			// Conservative explicit envelope: cuboid estimate for 1.80m design
			// actor plus 0.34m radius and 0.035m skin, not a live Capsule Sweep.
			if (dx < .375f && dz < .375f && box.center.y-.5f*box.size.y < Ramp::FloorY+1.8f+.035f &&
				box.center.y+.5f*box.size.y > Ramp::FloorY+.00001f) ++issues;
		}
		if (needFloor != hasFloor) ++issues;
		++walkProbes;
	};
	for (int k = -8; k <= 8; ++k) {
		const float off = k*.10f;
		for (int j = -2; j <= 2; ++j) {
			check(Ramp::DoorX+off,Ramp::DoorZ+j*.10f,j <= 0);
			check(Ramp::InternalDoorX+j*.10f,Ramp::InternalDoorZ+off,true);
		}
	}
	// Axis-aligned stretches from actual authored approach via the interior
	// join to the edge of the real supply table. Test anchors, not player input.
	for (int j = 0; j <= 45; ++j) check(Ramp::DoorX,Ramp::DoorZ-j*.10f,true);
	for (int i = 0; i <= 65; ++i) check(Ramp::DoorX+i*.10f,Ramp::InternalDoorZ,true);
	for (int j = 0; j <= 18; ++j) check(1.974f,Ramp::InternalDoorZ-j*.10f,true);
	bool coal = false, hearth = false;
	for (const auto& service : authored.services) {
		using namespace IsekaiSnowfallWarmShedService;
		coal |= service.name == CoalEntity;
		hearth |= service.name == HearthEntity;
		const float x = service.position.x - IsekaiSandboxScale::SnowfallOriginX + Ramp::GridOrigin;
		const float z = service.position.z - IsekaiSandboxScale::SnowfallOriginZ + Ramp::GridOrigin;
		if (service.oneShot || service.renderable || !Ramp::ContainsFloorAt(x,z)) ++issues;
	}
	if (authored.services.size() != 2 || !coal || !hearth) ++issues;
	std::printf("consumer_authored_aabbs=%zu exact_ground_slabs=%u static_clearance_samples=%u violations=%u\n",
		authored.boxes.size(),floors,walkProbes,issues);
	return floors == 2 && hasMain && hasSupply && issues == 0;
}
} // namespace

int main() {
	const auto& original = RestingHeights();
	const auto& authored = Ramp::RestingSurface();
	auto lower = std::make_unique<Heights>();
	auto upper = std::make_unique<Heights>();
	unsigned changed = 0;
	unsigned outOfFootprint = 0;
	for (uint32_t z = 0; z < Samples; ++z) for (uint32_t x = 0; x < Samples; ++x) {
		const float px = x*SpacingMeters, pz = z*SpacingMeters;
		const auto shape = Ramp::ShapeAt(px,pz);
		const auto i = z*Samples+x;
		if (original[i] != authored[i]) {
			++changed;
			if (!(shape.progress > 0.0f && shape.apronWeight > 0.0f)) ++outOfFootprint;
		}
		const float rim = Smooth(std::min({px,pz,ExtentMeters-px,ExtentMeters-pz})/0.59f);
		const auto [lo, hi] = Ramp::CellBounds(authored[i],shape.snowMobility,rim);
		(*lower)[i] = lo;
		(*upper)[i] = hi;
	}

	float worstFixedToe = 0.0f, toeFreeSpread = 0.0f, sillRise = 0.0f, doorwayLow = 1.0f, doorwayHigh = -1.0f;
	float maxRiseOverShoe = 0.0f;
	const float center = Ramp::GridOrigin+Ramp::DoorX;
	const float toe = Ramp::GridOrigin+Ramp::ToeZ;
	const float jambPlane = Ramp::GridOrigin+Ramp::DoorZ;
	for (int k = -24; k <= 24; ++k) {
		const float x = center + k*0.05f;
		const float bareToe = Sample(original,x,toe);
		worstFixedToe = (std::max)(worstFixedToe, (std::max)(bareToe-MinimumHeightMeters,MaximumHeightMeters-bareToe));
		toeFreeSpread = (std::max)(toeFreeSpread,Sample(*upper,x,toe)-Sample(*lower,x,toe));
		for (int j = -5; j <= 5; ++j) {
			const float z = jambPlane+j*0.04f;
			doorwayLow = (std::min)(doorwayLow,Sample(*lower,x,z));
			doorwayHigh = (std::max)(doorwayHigh,Sample(*upper,x,z));
		}
		for (int i = 0; i <= 64; ++i) {
			const float z = jambPlane+i*0.05f;
			// Both ends of each 0.40 m segment may take adverse bounds.
			const float ahead = (std::max)(jambPlane,z-0.4f);
			maxRiseOverShoe = (std::max)(maxRiseOverShoe,Sample(*upper,x,ahead)-Sample(*lower,x,z));
		}
	}
	sillRise = Ramp::FloorY-doorwayLow;
	const float arrivalDelta = Sample(authored,22,31.85f)-Sample(original,22,31.85f);
	const float returnDelta = Sample(authored,22,41.0f)-Sample(original,22,41.0f);
	const auto freeBounds = Ramp::CellBounds(Sample(authored,center,toe+2.4f),
		Ramp::ShapeAt(center,toe+2.4f).snowMobility,1.0f);
	std::printf("source_samples=%zu changed=%u unexpected=%u\n", authored.size(),changed,outOfFootprint);
	std::printf("old_fixed_toe_extreme_m=%.6f toe_height_spread_m=%.6f\n",worstFixedToe,toeFreeSpread);
	std::printf("doorway_min_m=%.6f doorway_max_m=%.6f sill_delta_m=%.6f\n",doorwayLow,doorwayHigh,sillRise);
	std::printf("max_uphill_0.4m_on_apron_m=%.6f arrival_delta_m=%.6f return_delta_m=%.6f\n",
		maxRiseOverShoe,arrivalDelta,returnDelta);
	std::printf("undisturbed_range_beyond_protected_toe_m=[%.6f,%.6f]\n",freeBounds.minimum,freeBounds.maximum);
	const bool pass = changed > 0 && outOfFootprint == 0 && worstFixedToe > 0.35f && toeFreeSpread < 0.001f &&
		doorwayLow > 0.519f && doorwayHigh < 0.521f && sillRise <= 0.12f && maxRiseOverShoe <= 0.12f &&
		arrivalDelta == 0.0f && returnDelta == 0.0f && freeBounds.minimum == MinimumHeightMeters &&
		freeBounds.maximum == MaximumHeightMeters;
	const bool contentPass = CheckNativeContentSource();
	return pass && contentPass ? 0 : 1;
}
