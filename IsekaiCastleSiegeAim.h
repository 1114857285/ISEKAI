#pragma once

#include "IsekaiCastleSiegeFlight.h"
#include "CombatScopedProjectileOrder.h"

#include <DirectXCollision.h>
#include <algorithm>
#include <cmath>
#include <optional>

namespace IsekaiCastleMap {

enum class ManualAimCue { Unavailable, OutsideArc, OpenFlight, FirstSolid, ReticleSolid };

struct SiegeHeading { float yaw = 0, pitch = 0; };
enum class SiegeTraverse { Forward, WallBattery };
inline constexpr float kSiegeMaxElevationSlope=.72f;

inline bool FiniteAimPoint(Point v) {
	return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

struct SiegeReticleRay {
	Point direction;
	float distance;
	std::optional<Point> emptyAim;
};

struct SiegeAimContact { Point point{}; float distance=0.f; std::uint64_t owner=0; };

// The camera and the muzzle each start a separate ray. World geometry keeps
// first-contact authority on ties; the caller chooses which body boxes screen it.
template<class VisitBodies>
std::optional<SiegeAimContact> FirstSiegeBoltContact(Point origin,Point unit,float distance,
	std::optional<SiegeAimContact> solid,VisitBodies&& visitBodies) {
	auto first=solid;
	visitBodies([&](std::uint64_t owner,Point center,Point half) {
		if (!owner || !FiniteAimPoint(center) || !FiniteAimPoint(half) ||
			half.x<=0.f || half.y<=0.f || half.z<=0.f) return;
		const DirectX::BoundingBox box{{center.x,center.y,center.z},{half.x,half.y,half.z}};
		float meters=0.f;
		if (!box.Intersects(DirectX::XMVectorSet(origin.x,origin.y,origin.z,0),
			DirectX::XMVectorSet(unit.x,unit.y,unit.z,0),meters) ||
			!CombatScopedProjectileOrder::ExtraIsFirst(meters,distance,solid.has_value(),solid ? solid->distance : 0.f) ||
			(first && meters>=first->distance)) return;
		first=SiegeAimContact{{origin.x+unit.x*meters,origin.y+unit.y*meters,origin.z+unit.z*meters},meters,owner};
	});
	return first;
}

// Selection starts at the camera, while fire is limited from the muzzle.
// A 3D camera ray of length "planar reach" cannot see all legal aim points.
inline std::optional<SiegeReticleRay> BuildSiegeReticleRay(Point eye,Point view,Point muzzle,float reach) {
	if (!FiniteAimPoint(eye) || !FiniteAimPoint(view) || !FiniteAimPoint(muzzle) ||
		!std::isfinite(reach) || reach<5.f) return {};
	const double length=std::hypot(double(view.x),double(view.y),double(view.z));
	if (length<.0001) return {};
	const Point unit{static_cast<float>(view.x/length),static_cast<float>(view.y/length),static_cast<float>(view.z/length)};
	const double x=double(eye.x)-muzzle.x,y=double(eye.y)-muzzle.y,z=double(eye.z)-muzzle.z;
	// Both the maximum horizontal range and maximum legal elevation fit
	// into this sphere. The camera-to-muzzle offset makes the cast conservative.
	const double limit=std::hypot(x,y,z)+reach*std::hypot(1.0,double(kSiegeMaxElevationSlope));
	const auto distance=static_cast<float>(limit);
	if (!std::isfinite(distance)) return {};
	SiegeReticleRay ray{unit,distance,{}};
	const double flat=std::hypot(double(unit.x),double(unit.z));
	if (flat<=1.e-6) return ray;
	const double forwardX=unit.x/flat,forwardZ=unit.z/flat;
	// No solid under the reticle: preserve the authored 86% default throw
	// distance, now measured on the same horizontal plane as the muzzle.
	const double radius=.86*reach;
	const double side=x*forwardZ-z*forwardX;
	const double remaining=radius*radius-side*side;
	if (remaining<0.0) return ray;
	const double t=(std::sqrt(remaining)-x*forwardX-z*forwardZ)/flat;
	if (t<=0.0 || t>limit) return ray;
	const Point empty{static_cast<float>(eye.x+unit.x*t),static_cast<float>(eye.y+unit.y*t),
		static_cast<float>(eye.z+unit.z*t)};
	if (FiniteAimPoint(empty)) ray.emptyAim=empty;
	return ray;
}

enum class SiegeAimSpot { Center, Upper, UpperWest, UpperEast, West, East };
inline constexpr std::array<SiegeAimSpot,6> kSiegeAimSpots{
	SiegeAimSpot::Center,SiegeAimSpot::Upper,SiegeAimSpot::UpperWest,
	SiegeAimSpot::UpperEast,SiegeAimSpot::West,SiegeAimSpot::East};

// Current Cloudbreak targets are axis-aligned gameplay proxy boxes. Stay
// strictly inside the box: a candidate must be hittable, not a silhouette guess.
inline std::optional<Point> SiegeAimSpotInBox(Point center,Point half,SiegeAimSpot spot) {
	if (!FiniteAimPoint(center) || !FiniteAimPoint(half) || half.x<=0.f || half.y<=0.f || half.z<=0.f) return {};
	float x=0.f, y=0.f;
	switch (spot) {
	case SiegeAimSpot::Center: break;
	case SiegeAimSpot::Upper: y=.68f; break;
	case SiegeAimSpot::UpperWest: x=-.67f; y=.68f; break;
	case SiegeAimSpot::UpperEast: x=.67f; y=.68f; break;
	case SiegeAimSpot::West: x=-.67f; break;
	case SiegeAimSpot::East: x=.67f; break;
	default: return {};
	}
	const Point at{center.x+x*half.x,center.y+y*half.y,center.z};
	return FiniteAimPoint(at) ? std::optional<Point>{at} : std::nullopt;
}

template<class Check>
std::optional<SiegeAimSpot> FirstExposedSiegeSpot(Point center,Point half,Check&& check) {
	for (const auto spot:kSiegeAimSpots) {
		const auto at=SiegeAimSpotInBox(center,half,spot);
		if (!at) return {};
		if (check(*at,spot)) return spot;
	}
	return {};
}

// Fixed-station envelope only, shared with NPC selection. Neither a valid
// heading nor a reticle match gives permission to damage an object.
inline bool SolveSiegeHeading(Point launch, Point aim, float reach, float homeYaw, SiegeHeading& out,
	SiegeTraverse traverse=SiegeTraverse::Forward) {
	if (!FiniteAimPoint(launch) || !FiniteAimPoint(aim) || !std::isfinite(reach) || !std::isfinite(homeYaw)) return false;
	const Point d{aim.x-launch.x,aim.y-launch.y,aim.z-launch.z};
	const float planar=std::hypot(d.x,d.z);
	// Only the wall battery swivels along the outer face. Its firing arc never
	// includes the courtyard half of the horizon; real cover still wins.
	const float minForward=traverse==SiegeTraverse::WallBattery ? .045f : .56f;
	if (!std::isfinite(planar) || planar<5.f || planar>reach || std::fabs(d.y)>planar*kSiegeMaxElevationSlope ||
		(d.x*std::sin(homeYaw)+d.z*std::cos(homeYaw))/planar<minForward) return false;
	out={std::atan2(d.x,d.z),-std::atan2(d.y,planar)};
	return true;
}

// Same-target adjustment during NPC wind-up only. The time step bounds the
// actual head motion; the caller still needs the current target and first hit.
inline bool TrackSiegeHeading(SiegeHeading& visible,SiegeHeading desired,float dt) {
	if (!std::isfinite(dt) || dt<=0.f || !std::isfinite(visible.yaw) || !std::isfinite(visible.pitch) ||
		!std::isfinite(desired.yaw) || !std::isfinite(desired.pitch)) return false;
	constexpr float turn=6.28318530717958647692f;
	const auto advance=[&](float& current,float goal,float rate) {
		const float delta=std::remainder(goal-current,turn);
		const float step=rate*(std::min)(dt,.10f);
		if (std::fabs(delta)<=step+1.e-6f) { current=goal; return true; }
		current=std::remainder(current+std::copysign(step,delta),turn);
		return false;
	};
	const bool yawReady=advance(visible.yaw,desired.yaw,.86f);
	const bool pitchReady=advance(visible.pitch,desired.pitch,.72f);
	return yawReady && pitchReady;
}

struct AimSolid { bool hit = false; std::uint64_t owner = 0; };

template<class FirstSolid>
ManualAimCue ClassifyManualFlight(const SiegeFlight& flight, std::uint64_t reticleOwner, FirstSolid&& firstSolid) {
	if (!flight.previewSegments || !std::isfinite(flight.seconds) || flight.seconds<=0.f ||
		!std::isfinite(flight.gravity) || !FiniteAimPoint(flight.origin) || !FiniteAimPoint(flight.velocity))
		return ManualAimCue::Unavailable;
	auto from=flight.origin;
	for (unsigned i=1; i<=flight.previewSegments; ++i) {
		const auto to=flight.At(flight.seconds*static_cast<float>(i)/static_cast<float>(flight.previewSegments));
		if (!FiniteAimPoint(to)) return ManualAimCue::Unavailable;
		const AimSolid solid=firstSolid(from,to);
		if (solid.hit) return reticleOwner && solid.owner==reticleOwner ? ManualAimCue::ReticleSolid : ManualAimCue::FirstSolid;
		from=to;
	}
	return ManualAimCue::OpenFlight;
}

// Advance at most every six fixed updates while on the same post. A changed
// look direction hides the old guess until the next sample; inputs do not use it.
inline constexpr std::uint64_t kManualAimSampleSteps = 6;
inline bool AimDisplayStillAligned(Point oldEye, Point oldView, Point eye, Point view) {
	if (!FiniteAimPoint(oldEye) || !FiniteAimPoint(oldView) || !FiniteAimPoint(eye) || !FiniteAimPoint(view)) return false;
	const auto delta=[](Point a,Point b) { const float x=a.x-b.x,y=a.y-b.y,z=a.z-b.z; return x*x+y*y+z*z; };
	return delta(oldEye,eye)<=.25f*.25f && delta(oldView,view)<=.035f*.035f;
}
}
