#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

// CPU-owned granular snow heightfield. Heights are metres relative to the
// paved rim, not dark footprint decals. Physics and the DS share one snapshot.
namespace SnowfallSnow {
inline constexpr float ExtentMeters = 44.0f;
inline constexpr uint32_t Samples = 221;
inline constexpr float SpacingMeters = ExtentMeters / (Samples - 1);
inline constexpr float MinimumHeightMeters = -0.185f;
inline constexpr float MaximumHeightMeters = 0.45f;
inline constexpr float StampIntervalSeconds = 0.105f;
inline constexpr float PublishIntervalSeconds = 0.075f;
using Heights = std::array<float, Samples * Samples>;

inline constexpr float Smooth(float t) {
	t = std::clamp(t, 0.0f, 1.0f);
	return t*t*(3.0f - 2.0f*t);
}

inline bool Contains(float x, float z) {
	return x > 0.0f && z > 0.0f && x < ExtentMeters && z < ExtentMeters;
}

inline float Sample(const Heights& h, float x, float z) {
	const float u = std::clamp(x / SpacingMeters, 0.0f, float(Samples - 1));
	const float v = std::clamp(z / SpacingMeters, 0.0f, float(Samples - 1));
	const uint32_t i = (std::min)(static_cast<uint32_t>(u), Samples - 2);
	const uint32_t j = (std::min)(static_cast<uint32_t>(v), Samples - 2);
	const float xFrac = u - i, zFrac = v - j;
	const float a = h[j*Samples+i], b = h[j*Samples+i+1];
	const float c = h[(j+1)*Samples+i], d = h[(j+1)*Samples+i+1];
	return a + (zFrac >= xFrac ? (d-c)*xFrac + (c-a)*zFrac : (b-a)*xFrac + (d-b)*zFrac);
}

inline const Heights& RestingHeights() {
	static const Heights height = [] {
		Heights result{};
		for (uint32_t z = 1; z + 1 < Samples; ++z) for (uint32_t x = 1; x + 1 < Samples; ++x) {
			const float px = x * SpacingMeters, pz = z * SpacingMeters;
			const float edge = std::min({px, pz, ExtentMeters-px, ExtentMeters-pz});
			const float duneA = std::exp(-((px-18.5f)*(px-18.5f)*0.24f + (pz-25.2f)*(pz-25.2f)*0.11f));
			const float duneB = std::exp(-((px-28.2f)*(px-28.2f)*0.24f + (pz-30.3f)*(pz-30.3f)*0.19f));
			const float drift = std::sin(px*0.32f + pz*0.24f)*0.021f + std::sin(pz*0.49f-px*0.27f)*0.013f;
			result[z * Samples + x] = Smooth(edge / 1.22f) * (0.179f + drift + 0.153f*duneA + 0.122f*duneB);
		}
		return result;
	}();
	return height;
}

// Snowfall A, expressed in the same town-local metres as its floor and door.
// Only activate when the formal room floor at FloorY is actually present.
enum class SurfaceLayout { Original, WarmShedA };
namespace WarmShedA {
inline constexpr float GridOrigin = ExtentMeters * 0.5f;
inline constexpr float DoorX = -4.526f;
inline constexpr float DoorZ = -10.5f;
inline constexpr float ToeZ = -7.3f;
inline constexpr float DoorWidth = 2.4f;
inline constexpr float InternalDoorX = -1.0f;
inline constexpr float InternalDoorZ = -15.0f;
inline constexpr float ClearDoorHeight = 2.56f;
inline constexpr float CoreHalfWidth = 1.60f;
inline constexpr float FloorY = 0.56f;
inline constexpr float CrownY = 0.52f;
inline constexpr float LooseTransition = 1.80f;

struct RoomXZ { float x0, z0, x1, z1; };
inline constexpr RoomXZ WarmingRoom{-8.0f, -18.5f, InternalDoorX, DoorZ};
inline constexpr RoomXZ SupplyRoom{InternalDoorX, -19.5f, 4.0f, -11.5f};

inline constexpr bool ContainsFloorAt(float gridX, float gridZ) {
	const auto contains = [x = gridX-GridOrigin, z = gridZ-GridOrigin](const RoomXZ& room) {
		return x >= room.x0 && x <= room.x1 && z >= room.z0 && z <= room.z1;
	};
	return contains(WarmingRoom) || contains(SupplyRoom);
}

struct Shape {
	float apronWeight;
	float progress;
	float snowMobility;
};

inline constexpr Shape ShapeAt(float x, float z) {
	const float offset = x-GridOrigin-DoorX;
	const float side = (std::max)(0.0f, (offset < 0.0f ? -offset : offset)-CoreHalfWidth);
	const float townZ = z-GridOrigin;
	const float fore = townZ-ToeZ;
	// Carry the crown across both triangle rows touching the door. Inside
	// the shed, fade the underlying surface out below the actual floor.
	const float behind = DoorZ-0.50f-townZ;
	const float apronWeight = (1.0f-Smooth(side/1.25f)) * (1.0f-Smooth(behind/0.80f));
	const float progress = std::clamp(-fore/(ToeZ-DoorZ-0.35f), 0.0f, 1.0f);
	// Restrict footfall deposition and erosion at the join itself; the cap
	// releases gradually before the untouched, freely displaceable snow.
	const float edgeProtection = (1.0f-Smooth(side/LooseTransition)) *
		(1.0f-Smooth((fore-0.45f)/LooseTransition)) * (1.0f-Smooth(behind/0.95f));
	return {apronWeight, progress, 1.0f-edgeProtection};
}

struct Bounds { float minimum, maximum; };

inline constexpr Bounds CellBounds(float base, float mobility, float rim) {
	const float oldMinimum = MinimumHeightMeters*rim;
	if (mobility == 1.0f) return {oldMinimum, MaximumHeightMeters};
	return {base+(oldMinimum-base)*mobility,
		base+((std::max)(MaximumHeightMeters,base)-base)*mobility};
}

inline const Heights& RestingSurface() {
	static const Heights height = [] {
		Heights result = RestingHeights();
		for (uint32_t z = 0; z < Samples; ++z) for (uint32_t x = 0; x < Samples; ++x) {
			const auto shape = ShapeAt(x*SpacingMeters, z*SpacingMeters);
			float& y = result[z*Samples+x];
			y += (CrownY-y)*shape.progress*shape.apronWeight;
		}
		return result;
	}();
	return height;
}
} // namespace WarmShedA

enum class Contact { None, Step, Landing };

struct Transfer {
	Contact contact = Contact::None;
	float centerX = 0, centerZ = 0, forwardX = 0, forwardZ = 1;
	float removedCubicMeters = 0, depositedCubicMeters = 0;
	float force = 0;
};

struct Field {
	Heights heights = RestingHeights();
	uint32_t revision = 0;

	// Switch only at a world/layer handoff, before publishing this field.
	void SetLayout(SurfaceLayout layout) {
		if (layout == mLayout) return;
		mLayout = layout;
		Reset();
	}

	const Heights& BaseHeights() const {
		return mLayout == SurfaceLayout::WarmShedA ? WarmShedA::RestingSurface() : RestingHeights();
	}

	bool IsCompactedApproach(float x, float z) const {
		return mLayout == SurfaceLayout::WarmShedA && WarmShedA::ShapeAt(x,z).snowMobility == 0.0f;
	}
	bool HasWarmShedFloorAt(float x, float z) const {
		return mLayout == SurfaceLayout::WarmShedA && WarmShedA::ContainsFloorAt(x,z);
	}

	void Reset() {
		heights = mTarget = BaseHeights();
		revision = 0;
		mX0 = mZ0 = int(Samples);
		mX1 = mZ1 = -1;
		mLastX = mLastZ = mPublishTime = mAirTime = 0.0f;
		mTimeSinceStamp = mSide = 1.0f;
		mHasStamp = mLandingPending = mAirHadVerticalMotion = false;
	}

	Transfer Observe(float x, float z, float yaw, float speed, float verticalSpeed, bool grounded, float dt) {
		Transfer result;
		if (!(dt > 0.0f)) return result;
		mTimeSinceStamp = (std::min)(1.0f, mTimeSinceStamp + dt);
		if (!Contains(x, z) || !std::isfinite(yaw)) {
			mHasStamp = false;
			mAirTime = 0.0f;
			mAirHadVerticalMotion = false;
			mLandingPending = false;
		} else if (!grounded) {
			mAirTime = (std::min)(1.0f, mAirTime + dt);
			mAirHadVerticalMotion = mAirHadVerticalMotion || std::fabs(verticalSpeed) >= 1.8f;
		} else {
			mLandingPending = mLandingPending || (mAirTime >= 0.12f && mAirHadVerticalMotion);
			mAirTime = 0.0f;
			mAirHadVerticalMotion = false;
			const float dx = x - mLastX, dz = z - mLastZ;
			const float distance2 = dx*dx + dz*dz;
			if (mTimeSinceStamp >= StampIntervalSeconds &&
				(mLandingPending || !mHasStamp || distance2 >= 0.34f*0.34f)) {
				const bool landing = mLandingPending;
				const float inverseDistance = mHasStamp && distance2 > 0.04f && distance2 < 9.0f
					? 1.0f/std::sqrt(distance2) : 0.0f;
				const float fx = inverseDistance > 0.0f ? dx * inverseDistance : std::sin(yaw);
				const float fz = inverseDistance > 0.0f ? dz * inverseDistance : std::cos(yaw);
				const float force = landing ? 1.0f : Smooth(speed / 7.0f);
				const float offset = landing ? 0.0f : mSide * 0.10f;
				result = Push(x + fz*offset, z - fx*offset, fx, fz, force, landing);
				mSide = -mSide;
				mLandingPending = false;
				mLastX = x;
				mLastZ = z;
				mHasStamp = true;
				mTimeSinceStamp = 0.0f;
			}
		}
		Publish(dt);
		return result;
	}

private:
	struct CellMove {
		uint32_t index;
		float cut, share, capacity, lower, upper;
		bool restricted;
	};
	Heights mTarget = RestingHeights();
	SurfaceLayout mLayout = SurfaceLayout::Original;
	int mX0 = int(Samples), mX1 = -1, mZ0 = int(Samples), mZ1 = -1;
	float mLastX = 0, mLastZ = 0, mPublishTime = 0;
	float mTimeSinceStamp = 1, mAirTime = 0, mSide = 1;
	bool mHasStamp = false, mLandingPending = false, mAirHadVerticalMotion = false;

	Transfer Push(float cx, float cz, float fx, float fz, float force, bool landing) {
		const float reach = 1.30f;
		const int limit = int(Samples) - 2;
		const int x0 = std::clamp(int(std::floor((cx-reach)/SpacingMeters)), 1, limit);
		const int x1 = std::clamp(int(std::ceil((cx+reach)/SpacingMeters)), 1, limit);
		const int z0 = std::clamp(int(std::floor((cz-reach)/SpacingMeters)), 1, limit);
		const int z1 = std::clamp(int(std::ceil((cz+reach)/SpacingMeters)), 1, limit);
		constexpr size_t kBrushSide = 16; // ceil(2*1.30/0.20) + 2
		std::array<CellMove, kBrushSide*kBrushSide> cells;
		size_t count = 0;
		float requestedCut = 0, shareTotal = 0;
		bool hasRestrictedCells = false;
		const bool profileHasApron = mLayout == SurfaceLayout::WarmShedA;
		const Heights& base = BaseHeights();
		const float width = landing ? 0.59f : 0.38f + 0.07f*force;
		const float length = landing ? 0.59f : 0.47f + 0.14f*force;
		const float heightCut = landing ? 0.31f : 0.18f + 0.076f*force;
		for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
			const float px = x*SpacingMeters, pz = z*SpacingMeters;
			const float sx = px-cx, sz = pz-cz;
			const float sideways = fz*sx-fx*sz, forward = fx*sx+fz*sz;
			const float side = std::fabs(sideways);
			const float edge = Smooth(std::min({px, pz, ExtentMeters-px, ExtentMeters-pz}) / 0.59f);
			const uint32_t i = uint32_t(z)*Samples + uint32_t(x);
			const float mobility = profileHasApron ? WarmShedA::ShapeAt(px,pz).snowMobility : 1.0f;
			const bool restricted = mobility < 1.0f;
			hasRestrictedCells |= restricted;
			const auto [lower, upper] = WarmShedA::CellBounds(base[i],mobility,edge);
			const float q = 1.0f - (side/width)*(side/width) - (forward/length)*(forward/length);
			const float cut = (std::min)(heightCut * Smooth(q/0.74f)*edge,
				(std::max)(0.0f, mTarget[i] - lower));
			float weight = 0;
			if (landing) {
				const float ring = (std::sqrt(sx*sx+sz*sz) - 0.78f) / 0.28f;
				weight = Smooth(1.0f - ring*ring);
			} else {
				// Moving boots plough a forward crescent and two lateral shoulders.
				const float wing = (side - 0.59f) / 0.31f;
				const float shoulderAxis = (forward - 0.18f) / 0.77f;
				const float front = (forward - 0.74f) / 0.29f;
				weight = (std::max)(Smooth(1.0f-wing*wing-shoulderAxis*shoulderAxis),
					0.85f*Smooth(1.0f-front*front-(side/0.55f)*(side/0.55f)));
			}
			const float share = cut > 0.0001f || mobility == 0.0f ? 0.0f : weight*edge;
			const float capacity = (std::max)(0.0f, (upper-mTarget[i])*edge);
			cells[count++] = {i, cut, share, capacity, lower, upper, restricted};
			requestedCut += cut;
			shareTotal += share;
		}
		if (requestedCut <= 0.001f || shareTotal <= 0.001f) return {};
		// Each receiving cell accepts its weighted portion up to capacity. If
		// there is nowhere for it to go, leave the excess in the source cells.
		const float depositionScale = requestedCut / shareTotal;
		float deposited = 0;
		for (size_t n = 0; n < count; ++n) {
			const auto& cell = cells[n];
			deposited += (std::min)(cell.capacity, cell.share*depositionScale);
		}
		if (deposited <= 0.001f) return {};
		const float allowedCut = (std::min)(1.0f, deposited / requestedCut);
		for (size_t n = 0; n < count; ++n) {
			const auto& cell = cells[n];
			mTarget[cell.index] += (std::min)(cell.capacity, cell.share*depositionScale) - cell.cut*allowedCut;
		}
		// Loose grains slump down an over-steep side instead of creating a hard
		// 12 cm wall between neighbouring samples. The exchange preserves volume.
		const auto slump = [&](const CellMove& aCell, const CellMove& bCell) {
			float& a = mTarget[aCell.index];
			float& b = mTarget[bCell.index];
			const float difference = a-b;
			const float maximumRiser = SpacingMeters * 0.68f;
			float amount = (std::max)(0.0f, std::fabs(difference)-maximumRiser)*0.5f;
			if (hasRestrictedCells && (aCell.restricted || bCell.restricted)) {
				const float room = difference >= 0.0f ? (std::min)(a-aCell.lower, bCell.upper-b) :
					(std::min)(b-bCell.lower, aCell.upper-a);
				amount = (std::min)(amount, (std::max)(0.0f, room));
			}
			const float movement = std::copysign(amount, difference);
			a -= movement;
			b += movement;
		};
		const int rowWidth = x1-x0+1;
		for (int pass = 0; pass < 3; ++pass) {
			for (int z = z0; z <= z1; ++z) for (int x = x0; x <= x1; ++x) {
				const int i = (z-z0)*rowWidth+x-x0;
				if (x < x1) slump(cells[i],cells[i+1]);
				if (z < z1) slump(cells[i],cells[i+rowWidth]);
			}
		}
		mX0 = (std::min)(mX0,x0); mX1 = (std::max)(mX1,x1);
		mZ0 = (std::min)(mZ0,z0); mZ1 = (std::max)(mZ1,z1);
		const float volume = deposited*SpacingMeters*SpacingMeters;
		return {landing ? Contact::Landing : Contact::Step, cx, cz, fx, fz, volume, volume, force};
	}

	void Publish(float dt) {
		if (mX0 > mX1) return;
		mPublishTime += dt;
		if (mPublishTime < PublishIntervalSeconds) return;
		const float fraction = 1.0f - std::exp(-16.0f*mPublishTime);
		mPublishTime = 0;
		float remaining = 0;
		for (int z = mZ0; z <= mZ1; ++z) for (int x = mX0; x <= mX1; ++x) {
			const size_t i = z * Samples + x;
			heights[i] += (mTarget[i]-heights[i])*fraction;
			remaining = (std::max)(remaining,std::fabs(mTarget[i]-heights[i]));
		}
		if (remaining < 0.0015f) {
			for (int z = mZ0; z <= mZ1; ++z) for (int x = mX0; x <= mX1; ++x) {
				const size_t i = z * Samples + x;
				heights[i] = mTarget[i];
			}
			mX0 = mZ0 = int(Samples);
			mX1 = mZ1 = -1;
		}
		++revision;
	}
};
}
