#include "../../IsekaiCastleRoomArchitecture.h"
#include "../../IsekaiCastleVista.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

namespace {
using namespace IsekaiCastleMap;
namespace Arch=IsekaiCastleRoomArchitecture;
namespace Vista=IsekaiCastleVista;
unsigned checks=0;

#define CHECK(x) do { ++checks; if (!(x)) { std::printf("Cloudbreak environment failure line %d: %s\n",__LINE__,#x); return false; } } while(false)

void PrintPoint(Point p) { std::printf("[%.6f,%.6f,%.6f]",p.x,p.y,p.z); }

void EmitShells(std::optional<std::size_t> only={}) {
	std::printf("[");
	bool first=true;
	for (std::size_t i=0;i<kRooms.size();++i) {
		if (only && i!=*only) continue;
		const auto shell=Arch::Describe(i,only.has_value());
		const auto& art=Arch::AssetFor(i,only.has_value());
		std::printf("%s{\"id\":\"%s\",\"path\":\"%s\",\"label\":\"%s\",\"anchor\":",
			first ? "" : ",",kRooms[i].id,art.path,art.label);
		first=false;
		PrintPoint(shell.anchor);
		const auto door=kRooms[i].door;
		std::printf(",\"door\":");
		PrintPoint({door.x-shell.anchor.x,door.y-shell.anchor.y,door.z-shell.anchor.z});
		std::printf(",\"doorSize\":[%.6f,%.6f]",kRooms[i].width,Arch::kDoorHeight);
		if (const auto* exit=only ? IsekaiCastleInterior::HighridgeNorthExit(i) : nullptr) {
			const auto north=exit->door;
			std::printf(",\"northDoor\":");
			PrintPoint({north.x-shell.anchor.x,north.y-shell.anchor.y,north.z-shell.anchor.z});
			std::printf(",\"northDoorSize\":[%.6f,%.6f]",exit->width,Arch::kDoorHeight);
		}
		if (only && i==IsekaiCastleInterior::kDuty) {
			const auto south=IsekaiCastleInterior::kHighridgeDutySouthDoor;
			std::printf(",\"southDoor\":");
			PrintPoint({south.x-shell.anchor.x,south.y-shell.anchor.y,south.z-shell.anchor.z});
			std::printf(",\"southDoorSize\":[%.6f,%.6f]",IsekaiCastleInterior::kHighridgeDutySouthWidth,Arch::kDoorHeight);
		}
		std::printf(",\"parts\":[");
		for (std::size_t j=0;j<shell.count;++j) {
			const auto& part=shell.parts[j];
			std::printf("%s{\"id\":\"%s\",\"kind\":%u,\"solid\":%s,\"lower\":",j ? "," : "",
				part.id,static_cast<unsigned>(part.kind),part.solid ? "true" : "false");
			PrintPoint(part.bounds.lower);
			std::printf(",\"upper\":");
			PrintPoint(part.bounds.upper);
			std::printf("}");
		}
		std::printf("]}");
	}
	std::puts("]");
}

bool RoomsStayReadableAndClear() {
	CHECK(Arch::Complete());
	CHECK(IsekaiCastleInterior::Validate());
	for (std::size_t i=0;i<kRooms.size();++i) {
		const auto shell=Arch::Describe(i);
		const auto& room=kRooms[i];
		float previousRoofY=room.inside.upper.y-room.inside.lower.y+.13f;
		unsigned roof=0, door=0, floor=0, chimney=0;
		for (std::size_t p=0;p<shell.count;++p) {
			const auto& part=shell.parts[p];
			const auto b=Arch::At(shell.anchor,part.bounds);
			CHECK(b.lower.x>-30.40f && b.upper.x<30.40f);
			CHECK(b.lower.z>3.80f && b.upper.z<39.5f);
			CHECK(!IsekaiCastleInterior::Intersects(b,kGateOpening));
			for (const auto& curtain:kCurtainSolids) CHECK(!IsekaiCastleInterior::Intersects(b,curtain));
			for (const auto& item:IsekaiCastleInterior::kProps)
				if (item.room==i && part.solid)
					CHECK(!IsekaiCastleInterior::Intersects(b,IsekaiCastleInterior::Footprint(item)));
			if (std::strcmp(part.id,"RoofCourse")==0) {
				CHECK(part.solid && part.bounds.lower.y==previousRoofY);
				previousRoofY=part.bounds.upper.y;
				++roof;
			} else if (std::strcmp(part.id,"DoorLintel")==0) {
				++door;
				CHECK(std::fabs(b.lower.y-(kCourtY+2.62f))<.0001f);
			} else if (part.kind==Arch::Kind::Floor) {
				++floor;
				CHECK(!part.solid && b.upper.y==IsekaiCastleInterior::kFloor);
			} else if (std::strcmp(part.id,"HearthStack")==0) {
				++chimney;
				const auto& hearth=IsekaiCastleInterior::kProps[0].base;
				CHECK(hearth.x>b.lower.x && hearth.x<b.upper.x && hearth.z>b.lower.z && hearth.z<b.upper.z);
			}
		}
		CHECK(roof==Arch::kArt[i].courses && door==1 && floor==1 && chimney==(i==0 ? 1u : 0u));
		const auto entrance=IsekaiCastleInterior::RoomPassage(room,0).outside;
		CHECK(RoomApproachSetts(entrance.x,entrance.z)>.7f);
		CHECK(SurfaceWeights(entrance.x,entrance.z).courtSetts>.7f);
	}
	CHECK(RoomApproachSetts(0.f,-7.2f)==0.f && RoomApproachSetts(19.f,-6.4f)==0.f);
	return true;
}

bool VistaPreservesCombat() {
	CHECK(Vista::kResolution==257 && Vista::kCoreOffset==64);
	CHECK(!Vista::WarnNearCombatEdge(kWorldOriginX+64.f,kWorldOriginZ,false));
	CHECK(Vista::WarnNearCombatEdge(kWorldOriginX+65.f,kWorldOriginZ,false));
	CHECK(Vista::WarnNearCombatEdge(kWorldOriginX+64.f,kWorldOriginZ,true));
	CHECK(!Vista::WarnNearCombatEdge(kWorldOriginX+61.f,kWorldOriginZ,true));
	CHECK(!Vista::WarnNearCombatEdge(kWorldOriginX+73.f,kWorldOriginZ,true));
	CHECK(Vista::WarnNearCombatEdge(kWorldOriginX,kWorldOriginZ-69.f,false));
	for (unsigned row=0;row<Vista::kResolution;++row) for (unsigned col=0;col<Vista::kResolution;++col) {
		const float x=col*kFieldSpacing-Vista::kHalfSpan,z=row*kFieldSpacing-Vista::kHalfSpan;
		const auto height=Vista::Height(x,z);
		const auto weight=Vista::Weights(x,z);
		CHECK(std::isfinite(height) && weight.grass>=0 && weight.compactedTrack>=0 &&
			weight.exposedStone>=0 && weight.courtSetts>=0);
		CHECK(std::fabs(weight.grass+weight.compactedTrack+weight.exposedStone+weight.courtSetts-1.f)<1e-5f);
		if (InField(x,z)) {
			const auto w=SurfaceWeights(x,z);
			CHECK(height==AuthoredHeight(x,z) && weight.grass==w.grass && weight.compactedTrack==w.compactedTrack &&
				weight.exposedStone==w.exposedStone && weight.courtSetts==w.courtSetts);
		} else {
			CHECK(!OwnsWorldPoint(x+kWorldOriginX,z+kWorldOriginZ)); // render-only belt
		}
	}
	// Author slope lines, not camera evidence: test whether the corridor
	// crops a square horizon from the ordinary south, wall and court places.
	const Point eyes[]={{-2,4,-42},{-19,11.f,-1},{19,11.f,0},{0,4.5f,16},{0,4.5f,35}};
	for (const auto& eye:eyes) for (int axis=0;axis<4;++axis) for (int edge=-12;edge<=12;++edge) {
		const float side=edge*12.f;
		const float tx=axis==0 ? -144.f : axis==1 ? 144.f : side;
		const float tz=axis==2 ? -144.f : axis==3 ? 144.f : side;
		const float edgeRise=Vista::Height(tx,tz)-eye.y;
		float cover=-std::numeric_limits<float>::infinity();
		for(unsigned i=1;i<96;++i) {
			const float t=i/96.f;
			const float x=Blend(eye.x,tx,t),z=Blend(eye.z,tz,t);
			if (Vista::RingDistance(x,z)<80.f) continue;
			cover=(std::max)(cover,(Vista::Height(x,z)-eye.y)/t);
		}
		CHECK(cover > edgeRise+1.f);
	}
	return true;
}
}

int main(int argc,char** argv) {
	if (argc==2 && std::strcmp(argv[1],"--room-recipe")==0) { EmitShells(); return 0; }
	if (argc==2 && std::strcmp(argv[1],"--highridge-duty-recipe")==0) { EmitShells(IsekaiCastleInterior::kDuty); return 0; }
	if (argc==2 && std::strcmp(argv[1],"--highridge-store-recipe")==0) { EmitShells(IsekaiCastleInterior::kStore); return 0; }
	if (argc==2 && std::strcmp(argv[1],"--highridge-keep-recipe")==0) { EmitShells(IsekaiCastleInterior::kKeep); return 0; }
	if (!RoomsStayReadableAndClear() || !VistaPreservesCombat()) return 1;
	std::printf("Cloudbreak environment: %u author shell/walk-lane and vista checks; no scene or backend.\n",checks);
}
