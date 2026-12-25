#pragma once

#include "IsekaiCastleGateApproach.h"
#include "IsekaiCastleLadderApproach.h"
#include "IsekaiSiegeTestMapId.h"
#include "CharacterBodyContact.h"
#include "CharacterDrivenContactBatch.h"

#include <algorithm>
#include <optional>

namespace IsekaiCastleMap {
struct WorkTrack { float axleHalfWidth,rearZ,frontZ; };
inline constexpr WorkTrack kRamTrack{.86f,-1.27f,1.14f};
inline constexpr WorkTrack kLadderTrack{.91f,-6.48f,.04f};
inline constexpr float kRamMarchMetersPerSecond=1.30f, kLadderMarchMetersPerSecond=1.48f;
inline constexpr float kMaxWorkGrade=.20f, kMaxWorkCrossDifference=.09f, kMaxWorkTrackResidual=.17f;

struct WorkTrackPose { Point feet; float pitch,grade; };
// An authored transport is a progress cursor on a level-owned line.
// Ground and crowd checks are not inputs to the cursor.
struct SiegeTowRoute {
	float x,startZ,dockZ,rampFootZ,rampFootY,rampCrestZ,dockY;
	constexpr float Length() const { return dockZ-startZ; }
	constexpr WorkTrackPose AtZ(float z) const {
		const float span=rampCrestZ-rampFootZ;
		const float u=(std::clamp)((z-rampFootZ)/span,0.f,1.f);
		const float rise=dockY-rampFootY;
		const float grade=rise*6.f*u*(1.f-u)/span;
		return {{x,u==1.f ? dockY : rampFootY+rise*u*u*(3.f-2.f*u),z},0.f,grade};
	}
	WorkTrackPose Pose(float meters) const {
		const auto distance=(std::clamp)(meters,0.f,Length());
		auto pose=AtZ(distance==Length() ? dockZ : startZ+distance);
		pose.pitch=-std::atan(pose.grade);
		return pose;
	}
	Point TowSeat(float meters,float offsetZ) const { return AtZ(Pose(meters).feet.z+offsetZ).feet; }
};
struct SiegeTowStep { float meters; WorkTrackPose pose; bool arrived; };
inline std::optional<SiegeTowStep> AdvanceSiegeTow(const SiegeTowRoute& route,float meters,float speed,
	bool activeDevice,bool hasTowCrew,float dt) {
	if (!activeDevice || !hasTowCrew || !std::isfinite(meters) || !std::isfinite(speed) ||
		!std::isfinite(dt) || dt<=0.f || speed<=0.f || meters<0.f || meters>=route.Length()) return {};
	const float next=(std::min)(route.Length(),meters+speed*dt);
	if (next<=meters) return {};
	return SiegeTowStep{next,route.Pose(next),next==route.Length()};
}

// All three battlefields currently share the signed south apron and gate.
// Separate definitions preserve ownership when any one level is re-authored.
inline constexpr SiegeTowRoute kCloudbreakRamRoute{kRamLaneX,kRamCampZ,kGateRam.origin.z,-63.f,-1.25f,-31.f,kCourtY};
inline constexpr SiegeTowRoute kHighridgeRamRoute{kRamLaneX,kRamCampZ,kGateRam.origin.z,-63.f,-1.25f,-31.f,kCourtY};
inline constexpr SiegeTowRoute kMistbankRamRoute{kRamLaneX,kRamCampZ,kGateRam.origin.z,-63.f,-1.25f,-31.f,kCourtY};
inline constexpr const SiegeTowRoute* RamRouteFor(IsekaiSiegeTestMaps::Map map) {
	using IsekaiSiegeTestMaps::Map;
	switch (map) {
	case Map::Original: return &kCloudbreakRamRoute;
	case Map::Castle: return &kHighridgeRamRoute;
	case Map::City: return &kMistbankRamRoute;
	default: return nullptr;
	}
}
inline std::optional<SiegeTowStep> AdvanceRam(const SiegeTowRoute& route,float meters,bool gatesAndRamLive,bool hasTowCrew,float dt) {
	return AdvanceSiegeTow(route,meters,kRamMarchMetersPerSecond,gatesAndRamLive,hasTowCrew,dt);
}

enum class WorkPublicationGate { Ready, TargetEnded, WorkUnavailable, DriverChanged, DriverNotReady, SourcePoseChanged };
struct WorkPublicationFacts { bool targetActive, workAvailable, sameDriver, driverReady, sameSourcePose; };
inline constexpr WorkPublicationGate CheckWorkPublication(const WorkPublicationFacts& f) {
	return !f.targetActive ? WorkPublicationGate::TargetEnded :
		!f.workAvailable ? WorkPublicationGate::WorkUnavailable :
		!f.sameDriver ? WorkPublicationGate::DriverChanged :
		!f.driverReady ? WorkPublicationGate::DriverNotReady :
		!f.sameSourcePose ? WorkPublicationGate::SourcePoseChanged : WorkPublicationGate::Ready;
}

// After docking, losing the operator can abort an unspent stroke, but does
// not rewind a spent one. The authored transport has its own crew lease.
enum class PressuredRamStep { NoAdvance, InterruptCharge, AdvanceRecovery };
inline constexpr PressuredRamStep ReadPressuredRamStrike(IsekaiSiege::EnginePhase phase) {
	if (phase==IsekaiSiege::EnginePhase::Charging) return PressuredRamStep::InterruptCharge;
	if (phase==IsekaiSiege::EnginePhase::Recovering) return PressuredRamStep::AdvanceRecovery;
	return PressuredRamStep::NoAdvance;
}
template<class P>
constexpr bool SameWorkSourcePose(const P& pose,float pitch,const P& source,float signedPitch) {
	return pose.x==source.x && pose.y==source.y && pose.z==source.z && pitch==signedPitch;
}
enum class WorkGroundFault { Clear, Missing, WrongSurface, TooSteep, HeightMismatch, Invalid };
struct WorkGroundObservation { bool hit, ground; std::uint64_t owner; float y, normalY; };
inline WorkGroundFault CheckWorkGround(float expectedY,const WorkGroundObservation& contact) {
	if (!std::isfinite(expectedY)) return WorkGroundFault::Invalid;
	if (!contact.hit) return WorkGroundFault::Missing;
	if (contact.owner!=kTerrainOwner || !contact.ground) return WorkGroundFault::WrongSurface;
	if (!std::isfinite(contact.y) || !std::isfinite(contact.normalY)) return WorkGroundFault::Invalid;
	if (contact.normalY<.82f) return WorkGroundFault::TooSteep;
	return std::fabs(contact.y-expectedY)<=.072f ? WorkGroundFault::Clear : WorkGroundFault::HeightMismatch;
}
enum class WorkTrackStepSupport { Clear, UnsupportedSource, UnsupportedDestination };
template<class SupportsPose>
WorkTrackStepSupport CheckWorkTrackStep(Point source,Point destination,SupportsPose&& supportsPose) {
	// A supported destination does not authorize driving out of an unsupported
	// pose. Do not even ask for a destination when the drive lost its footing.
	if (!supportsPose(source)) return WorkTrackStepSupport::UnsupportedSource;
	if (!supportsPose(destination)) return WorkTrackStepSupport::UnsupportedDestination;
	return WorkTrackStepSupport::Clear;
}
struct WorkDriveGeometryCheck {
	WorkTrackStepSupport support=WorkTrackStepSupport::Clear;
	std::uint64_t blocker=0;
};
template<class SupportsPose,class FirstSolid>
WorkDriveGeometryCheck InspectWorkDriveGeometry(Point source,Point destination,SupportsPose&& supportsPose,FirstSolid&& firstSolid) {
	const auto support=CheckWorkTrackStep(source,destination,supportsPose);
	return {support,support==WorkTrackStepSupport::Clear ? firstSolid() : 0};
}
// Keep the diagnostic small, but never cut a committed contact group in
// half. Reserve one complete multi-participant step even after solo traffic.
struct RamPressureWitnessBudget {
	static constexpr std::size_t RoutineRows=12;
	std::size_t rowsLeft=RoutineRows;
	bool multiWitnessTaken=false;
	constexpr bool Take(std::size_t participants,std::size_t maxParticipants) {
		if (!participants || participants>maxParticipants) return false;
		if (participants<=rowsLeft) {
			rowsLeft-=participants;
			if (participants>1) multiWitnessTaken=true;
			return true;
		}
		if (participants<=1 || multiWitnessTaken) return false;
		multiWitnessTaken=true;
		return true;
	}
};
// Local X/Z probe sites: left rear/front, right rear/front, axle middles,
// then the chassis middle. The caller uses the real terrain height for Y.
inline constexpr std::array<Point,7> WorkTrackGroundSites(Point at,WorkTrack track) {
	return {{{at.x-track.axleHalfWidth,0.f,at.z+track.rearZ},{at.x-track.axleHalfWidth,0.f,at.z+track.frontZ},
		{at.x+track.axleHalfWidth,0.f,at.z+track.rearZ},{at.x+track.axleHalfWidth,0.f,at.z+track.frontZ},
		{at.x,0.f,at.z+track.rearZ},{at.x,0.f,at.z+track.frontZ},{at.x,0.f,at.z}}};
}
inline std::optional<WorkTrackPose> MarchPose(float x,float z,WorkTrack track) {
	if (!std::isfinite(x) || !std::isfinite(z) || !InField(x-track.axleHalfWidth,z+track.rearZ) ||
		!InField(x+track.axleHalfWidth,z+track.frontZ) || !(track.frontZ>track.rearZ) || !(track.axleHalfWidth>0)) return {};
	const auto height=[&](float side,float offset) { return SampleTerrainTriangle(x+side,z+offset); };
	const float rearL=height(-track.axleHalfWidth,track.rearZ), rearR=height(track.axleHalfWidth,track.rearZ);
	const float frontL=height(-track.axleHalfWidth,track.frontZ), frontR=height(track.axleHalfWidth,track.frontZ);
	const float rear=(rearL+rearR)*.5f, front=(frontL+frontR)*.5f, grade=(front-rear)/(track.frontZ-track.rearZ);
	const float root=rear-track.rearZ*grade;
	if (std::fabs(grade)>kMaxWorkGrade || std::fabs(rearL-rearR)>kMaxWorkCrossDifference ||
		std::fabs(frontL-frontR)>kMaxWorkCrossDifference || std::fabs(height(0.f,0.f)-root)>kMaxWorkTrackResidual ||
		std::fabs(height(0.f,(track.rearZ+track.frontZ)*.5f)-(rear+front)*.5f)>kMaxWorkTrackResidual) return {};
	return WorkTrackPose{{x,root,z},-std::atan(grade),grade};
}

inline std::optional<WorkTrackPose> NextMarchPose(Point current,float finishZ,float speed,float dt,WorkTrack track) {
	if (!std::isfinite(current.z) || !std::isfinite(finishZ) || !std::isfinite(speed) ||
		!std::isfinite(dt) || !(current.z<finishZ && speed>0.f && dt>0.f)) return {};
	return MarchPose(current.x,(std::min)(finishZ,current.z+speed*(std::min)(dt,.10f)),track);
}

inline constexpr bool RamAtGate(Point at) {
	return at.x>=kRamLaneX-.002f && at.x<=kRamLaneX+.002f && at.y>=kCourtY-.025f && at.y<=kCourtY+.025f &&
		at.z>=kGateRam.origin.z-.002f && at.z<=kGateRam.origin.z+.002f;
}

// Authoring/diagnostic checks for the south apron. The route cursor does not
// depend on these probes or on ordinary character occupancy at runtime.
enum class RamRouteFault { None, AuthoredPose, Ground, Solid };
struct RamRouteCheck {
	RamRouteFault failure=RamRouteFault::None;
	float z=kRamCampZ;
	std::uint64_t owner=0;
	unsigned supported=0;
	bool Passed() const { return failure==RamRouteFault::None && z==kGateRam.origin.z && supported>1; }
};

template<class Grounded,class FirstSolid>
RamRouteCheck InspectRamRoute(Grounded&& grounded,FirstSolid&& firstSolid) {
	RamRouteCheck result{};
	// The route uses the fixed, continuous battlefield heightfield. Probe four
	// times per cell; sweep the real hull between successive sample poses.
	constexpr float spacing=kFieldSpacing*.25f;
	std::optional<WorkTrackPose> previous;
	for (float z=kRamCampZ;;z=(std::min)(kGateRam.origin.z,z+spacing)) {
		result.z=z;
		const auto pose=MarchPose(kRamLaneX,z,kRamTrack);
		if (!pose || (z==kGateRam.origin.z && !RamAtGate(pose->feet))) {
			result.failure=RamRouteFault::AuthoredPose;
			return result;
		}
		if (!grounded(*pose)) { result.failure=RamRouteFault::Ground; return result; }
		++result.supported;
		if (previous) {
			result.owner=firstSolid(*previous,*pose);
			if (result.owner) { result.failure=RamRouteFault::Solid; return result; }
		}
		if (z==kGateRam.origin.z) return result;
		previous=pose;
	}
}

inline std::optional<WorkTrackPose> NextRamRoutePose(Point current,bool driverReady,float dt) {
	if (!driverReady || !std::isfinite(current.x) || !std::isfinite(current.y) ||
		std::fabs(current.x-kRamLaneX)>.002f || current.z<kRamCampZ) return {};
	return NextMarchPose({kRamLaneX,current.y,current.z},kGateRam.origin.z,kRamMarchMetersPerSecond,dt,kRamTrack);
}

// Expanded AABB used only to veto a step; the signed body itself publishes
// its real pitch and dimensions. The stationary end-pose edge must remain.
inline Bounds MarchHull(Point feet,float pitch,Point center,Point half) {
	const float s=std::sin(pitch),c=std::cos(pitch);
	const Point mid{feet.x+center.x,feet.y+center.y*c-center.z*s,feet.z+center.y*s+center.z*c};
	const Point span{half.x,half.y*std::fabs(c)+half.z*std::fabs(s),half.y*std::fabs(s)+half.z*std::fabs(c)};
	return {{mid.x-span.x,mid.y-span.y,mid.z-span.z},{mid.x+span.x,mid.y+span.y,mid.z+span.z}};
}

inline bool RamTouchesCapsule(const Bounds& box,Point feet,float radius,float height) {
	if (feet.y>=box.upper.y || feet.y+height<=box.lower.y) return false;
	const float dx=(std::max)({0.f,box.lower.x-feet.x,feet.x-box.upper.x});
	const float dz=(std::max)({0.f,box.lower.z-feet.z,feet.z-box.upper.z});
	const float contact=radius+.015f;
	return dx*dx+dz*dz<contact*contact;
}

// The actor motor ignores the driving hull during its world sweep. Require
// a separating plane on the original side to remain valid in vehicle-relative
// space; a clear endpoint on the opposite side is not a legal push.
inline bool WorkContactDeparture(const Bounds& current,const Bounds& next,Point from,Point to,float radius,float height) {
	if (RamTouchesCapsule(next,to,radius,height)) return false;
	const float loY=(std::min)(current.lower.y,next.lower.y), hiY=(std::max)(current.upper.y,next.upper.y);
	if ((std::min)(from.y,to.y)>=hiY || (std::max)(from.y,to.y)+height<=loY) return true;
	float nx=from.x-(std::clamp)(from.x,current.lower.x,current.upper.x);
	float nz=from.z-(std::clamp)(from.z,current.lower.z,current.upper.z);
	const float length=std::hypot(nx,nz);
	if (length>1.e-5f) { nx/=length; nz/=length; }
	else {
		const std::array edges{from.x-current.lower.x,current.upper.x-from.x,from.z-current.lower.z,current.upper.z-from.z};
		const auto nearest=static_cast<std::size_t>(std::min_element(edges.begin(),edges.end())-edges.begin());
		nx=nearest==0 ? -1.f : nearest==1 ? 1.f : 0.f;
		nz=nearest==2 ? -1.f : nearest==3 ? 1.f : 0.f;
	}
	const auto separation=[&](const Bounds& box,Point p) {
		return nx*(p.x-(nx>=0.f ? box.upper.x : box.lower.x))+
			nz*(p.z-(nz>=0.f ? box.upper.z : box.lower.z));
	};
	// Existing overlap of conservative hulls may resolve outward, not get
	// deeper. An initially clear capsule must stay on that side of the hull.
	return separation(next,to)+.001f >= (std::min)(radius+.015f,separation(current,from));
}

// Candidate contact corrections, not orders or teleports. The fixed-step
// drive supplies the motion budget. Never pull a body in from behind.
inline std::optional<std::array<Point,4>> RamPressureDeltas(const Bounds& current,const Bounds& next,
	Point feet,float radius,float height) {
	const float dz=next.upper.z-current.upper.z;
	if (!std::isfinite(dz) || dz<=.0001f || radius<=0.f || height<2.f*radius ||
		feet.z<current.lower.z || !RamTouchesCapsule(next,feet,radius,height)) return {};
	const float middle=(current.lower.x+current.upper.x)*.5f;
	const float side=feet.x>=middle ? 1.f : -1.f;
	const float amount=(std::min)(radius,dz*2.85f+.012f);
	const Point slide{side*amount*.82f,0.f,amount*.57f};
	const Point forward{0.f,0.f,amount};
	const Point shoulder{side*amount,0.f,0.f};
	const Point drift{side*amount*.43f,0.f,amount*.88f};
	return std::fabs(feet.x-middle)>(current.upper.x-current.lower.x)*.32f ?
		std::array{slide,shoulder,drift,forward} : std::array{drift,forward,slide,shoulder};
}

// Evaluate both bodies over the same fixed step. Treating the leader's final
// pose as a stationary body invents an overlap in a translating queue.
inline bool RamContactStepClear(const CharacterBodyContact::Body& a,const CharacterBodyContact::Body& b) {
	using namespace CharacterBodyContact;
	constexpr float slop=.001f;
	const Body startA{a.start,a.start,a.radius,a.height,a.id};
	const Body startB{b.start,b.start,b.radius,b.height,b.id};
	const float before=Depth(startA,startB), after=Depth(a,b);
	if (before<=slop) return after<=slop && Detect(a,b).correction<=slop;
	// An existing slight crowd overlap may translate, but must not get
	// deeper or pass through the other capsule during this step.
	const float sx=a.start.x-b.start.x,sz=a.start.z-b.start.z;
	const float ex=a.end.x-b.end.x,ez=a.end.z-b.end.z;
	return after<=before+slop && sx*(ex-sx)+sz*(ez-sz)>=-1.e-6f;
}

inline std::array<Point,2> RamTransferredPressure(Point drive,Point from,Point contacted,float radius) {
	const float incoming=std::hypot(drive.x,drive.z);
	const float length=(std::min)(radius,incoming);
	const float separation=std::hypot(contacted.x-from.x,contacted.z-from.z);
	if (length<=0.f) return {};
	const Point same{drive.x*(length/incoming),0.f,drive.z*(length/incoming)};
	// Keep the same translation first. At a glancing contact, a tangential
	// exit can be blocked while the outward contact normal still has room.
	if (separation<=.001f) return {same,same};
	const Point outward{(contacted.x-from.x)*(length/separation),0.f,(contacted.z-from.z)*(length/separation)};
	return {same,outward};
}

// Build the complete contact batch against one read-only motor snapshot.
// The motor callback owns real sweeps and support; a success is provisional
// until the host publishes the entire batch and the vehicle together.
template<std::size_t MaxBodies,std::size_t MaxMoves,class ReadBody,class PlanMotorEnd>
auto PlanDrivenWorkContacts(const Bounds& current,const Bounds& next,std::size_t count,unsigned budget,
	ReadBody&& readBody,PlanMotorEnd&& planMotorEnd) {
	using ContactPoint=CharacterBodyContact::Point;
	const auto point=[](ContactPoint v) { return Point{v.x,v.y,v.z}; };
	std::array<std::size_t,MaxBodies> roots{};
	std::size_t contacts=0;
	if (count<=MaxBodies) for (std::size_t i=0;i<count;++i) {
		const auto body=readBody(i);
		if (RamTouchesCapsule(next,point(body.start),body.radius,body.height)) roots[contacts++]=i;
	}
	const auto rootMoves=[&](std::size_t root,const auto& offer) {
		const auto body=readBody(root);
		const auto deltas=RamPressureDeltas(current,next,point(body.start),body.radius,body.height);
		if (deltas) for (const auto d:*deltas) if (offer({d.x,d.y,d.z})) return true;
		return false;
	};
	const auto peerMoves=[&](std::size_t source,std::size_t peer,ContactPoint d,const auto& offer) {
		const auto body=readBody(peer);
		const auto deltas=RamTransferredPressure(point(d),point(readBody(source).start),point(body.start),body.radius);
		for (const auto offset:deltas) if (offer({offset.x,offset.y,offset.z})) return true;
		return false;
	};
	const auto endpoint=[&](std::size_t i,ContactPoint delta)->std::optional<ContactPoint> {
		const auto body=readBody(i);
		const auto end=planMotorEnd(i,delta);
		if (!end || !WorkContactDeparture(current,next,point(body.start),point(*end),body.radius,body.height)) return {};
		return end;
	};
	return CharacterDrivenContact::PlanBatch<MaxBodies,MaxMoves>(count,roots.data(),contacts,
		budget,readBody,rootMoves,peerMoves,endpoint,RamContactStepClear);
}

}
