#pragma once

#include "GameplayTestLevel.h"
#include "IsekaiCastleMapLayout.h"
#include "IsekaiCastleBattlements.h"
#include "IsekaiCastleCamp.h"
#include "IsekaiCastleCurtainArt.h"
#include "IsekaiCastleFieldCover.h"
#include "IsekaiCastleFixedStation.h"
#include "IsekaiCastleInterior.h"
#include "IsekaiCastleRoomArchitecture.h"
#include "IsekaiCastleStairs.h"
#include "IsekaiCastleWallSupply.h"
#include "IsekaiMistbankDefenseBattery.h"
#include "IsekaiMistbankServiceArt.h"
#include "IsekaiWorldUnits.h"

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "IsekaiSiegeTestMapScene.h"
#include "IsekaiSiegeCastleAdmission.h"

namespace IsekaiCastleMap {

struct GeometryObservation {
	unsigned probes = 0, passed = 0;
	unsigned battlementArcheryGaps = 0, battlementBatteryGaps = 0;
	const char* firstFailure = nullptr;
	std::uint64_t firstOwner = 0;
	bool Ready() const { return probes != 0 && passed == probes && !firstFailure; }
};

struct MistbankFrontageArtReadiness {
	bool southCurtain=false;
	bool fieldScreens=false;
};

// Native game composition for the selected connected workshop layout. This
// internal authoring draft is deliberately not an SDK World attestation. Keep
// the recipe out of Scene selection until real terrain/roster/lane gates bind.
class Geometry {
public:
	bool Mount(EcsWorld& world,std::vector<EcsEntity>* rejectedRoots=nullptr,
		IsekaiMistbankServiceArt::WardArtReadiness wardArtReady={},MistbankFrontageArtReadiness frontageArtReady={}) {
		if (!roots_.empty()) return false;
		const auto map=IsekaiSiegeTestMaps::Selected();
		auto recipe = Describe(map,frontageArtReady);
		if (!SpawnGameplaySceneContents(world,recipe,roots_,rejectedRoots)) return false;
		visuals_ = std::move(recipe.staticVisuals);
		// Only the ordinary host with a live replacement may remove primitives;
		// geometry-only consumers keep the full fallback render set.
		if (map==IsekaiSiegeTestMaps::Map::City)
			visuals_.erase(std::remove_if(visuals_.begin(),visuals_.end(),[&](const auto& v) {
				return IsekaiMistbankServiceArt::ReplacePrimitive(wardArtReady,v.name);
			}),visuals_.end());
		return true;
	}
	const std::vector<GameplayStaticVisualDesc>& StaticVisuals() const { return visuals_; }
	const std::vector<EcsEntity>& OwnedCollisionRoots() const { return roots_; }
	// Only the suffix belongs to the current fracture publication. Preserve
	// authored root order and let ordinary ground checks see surviving decks.
	void PublishWallFragments(const std::vector<EcsEntity>& fragments) {
		roots_.resize(roots_.size()-fragmentCount_);
		roots_.insert(roots_.end(),fragments.begin(),fragments.end());
		fragmentCount_=fragments.size();
	}
	bool Mounted() const { return !roots_.empty(); }
	EcsEntity GroundRoot(const EcsWorld& world,std::uint64_t owner) const {
		if (!owner) return {};
		for (const auto root : roots_) {
			if (root.id != owner || !world.IsAlive(root)) continue;
			const auto* collider = world.GetCollider(root);
			return collider && collider->enabled && !collider->isTrigger && collider->role == PhysicsColliderRole::Ground
				? root : EcsEntity{};
		}
		return {};
	}
	bool OwnsGround(const EcsWorld& world,std::uint64_t owner) const {
		return GroundRoot(world,owner).IsValid();
	}
	void Release(EcsWorld& world) {
		RetireGameplaySceneContents(world, roots_);
		fragmentCount_=0;
		visuals_.clear();
	}

	GeometryObservation InspectPublishedGeometry(const EcsWorld& world, PhysicsWorld& physics,
		EcsEntity attackerWork,EcsEntity defenderWork,EcsEntity defenderArc={}) const {
		GeometryObservation out{};
		if (!Mounted() || !physics.IsQueryAvailable()) { out.firstFailure = "no_published_castle_geometry"; return out; }
		const auto probe = [&](const char* label, Point local, bool terrain,const char* expectedPart=nullptr) {
			++out.probes;
			const auto at = ToWorld(local);
			PhysicsRaycastRequest ray{};
			ray.origin = {at.x,at.y+.25f,at.z};
			ray.direction = {0,-1,0};
			ray.maxDistance = .52f;
			ray.filter.includeTriggers = false;
			ray.filter.includeCharacters = false;
			// Intentionally do not filter to the expected owner; a divided floor
			// or decoration in front of the intended support must fail.
			const auto hit = physics.Raycast(ray);
			const bool support = hit.hit && hit.role == PhysicsColliderRole::Ground && hit.normal.y >= .80f &&
				std::fabs(hit.position.y-at.y) <= .024f &&
				(terrain ? hit.ownerKey == kTerrainOwner : OwnsGround(world,hit.ownerKey)) &&
				(!expectedPart || (hit.debugName && std::string_view(hit.debugName)==expectedPart));
			if (support) ++out.passed;
			else if (!out.firstFailure) { out.firstFailure = label; out.firstOwner = hit.ownerKey; }
		};
		probe("south_march", {kGateX,SampleTerrainTriangle(kGateX,-49.f),-49.f}, true);
		const auto map=IsekaiSiegeTestMaps::Selected();
		if (map==IsekaiSiegeTestMaps::Map::Castle) {
			for (const auto& leg:kHighridgeCampWalks) for (float t:{0.f,.5f,1.f}) {
				const float x=Blend(leg.from.x,leg.to.x,t), z=Blend(leg.from.z,leg.to.z,t);
				probe("highridge_camp_walk_support",{x,IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,x,z),z},true);
			}
		}
		if (map==IsekaiSiegeTestMaps::Map::City) for (int sign:{-1,1}) {
			for (float x:{60.f,67.5f,87.f,103.5f,123.f}) {
				constexpr float z=IsekaiMistbankSouthFront::kWalkAxisZ;
				probe("mistbank_wall_foot_walk",{sign*x,IsekaiSiegeTestMaps::TriangleHeight(map,sign*x,z),z},true);
			}
		}
		if (map==IsekaiSiegeTestMaps::Map::City) {
			using namespace IsekaiMistbankRampart;
			for (const auto& site:kAccess) {
				const float entry=kStairFootZ+.70f;
				probe("mistbank_rampart_stair_foot",{site.stairX,IsekaiSiegeTestMaps::TriangleHeight(map,site.stairX,entry),entry},true);
				ForEachTread(site,[&](unsigned i,Bounds b) {
					const auto name=std::string(site.id)+".Stair.Tread."+std::to_string(i);
					probe("mistbank_rampart_tread",{site.stairX,b.upper.y,(b.upper.z+b.lower.z)*.5f},false,name.c_str());
				});
				probe("mistbank_rampart_stair_mouth",DeckMouth(site),false);
				probe("mistbank_arrow_deck",Pickup(site),false,site.supplyDeck);
			}
			for (std::size_t i=1;i+1<std::size(CityWalls);++i)
				probe("mistbank_rampart_corner",{CityWalls[i].x,kWallWalkY,CityWalls[i].z},false);
		}
		probe("east_slope", {45.f,map==IsekaiSiegeTestMaps::Map::City ?
			IsekaiSiegeTestMaps::TriangleHeight(map,45.f,-10.f) : SampleTerrainTriangle(45.f,-10.f),-10.f}, true);
		probe("gate_threshold", {kGateX,kCourtY,kFrontZ+.65f}, true);
		probe("courtyard", {0,kCourtY,19}, true);
		probe("gatehouse_deck", {kGateX,kWallWalkY,kFrontZ}, false);
		if (!IsekaiSiegeTestMaps::UsesCampCinder(map))
			InspectFixedStation(world,physics,kFixedCinderSite,attackerWork,
				{"cinder_station_body","cinder_station_base","cinder_operator_support","cinder_operator_clearance"},out);
		InspectFixedStation(world,physics,kFixedBoltSite,defenderWork,
			{"bolt_station_body","bolt_station_base","bolt_operator_support","bolt_operator_clearance"},out);
		for (const auto& item : kClimbingRoutes) {
			probe(item.id, item.foot, true);
			probe(item.id, item.clearExit, false);
		}
		for (const auto& site:kWallSupplySites) {
			probe(site.bin.id,site.mouth,false);
			for (unsigned n=1;n<=4;++n)
				probe(site.bin.id,{site.take.x,site.take.y,Blend(site.mouth.z,site.take.z,n*.25f)},false);
			for (bool outwards:{false,true}) {
				const auto from=ToWorld(outwards ? site.take : site.mouth);
				const auto to=ToWorld(outwards ? site.mouth : site.take);
				auto filter=PhysicsQueryFilter{};
				filter.includeTriggers=filter.includeCharacters=false;
				constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
				constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
				const auto hit=physics.SweepCapsule({from.x,from.y+height*.5f+.065f,from.z},radius,height,
					{to.x-from.x,to.y-from.y,to.z-from.z},filter,.035f);
				++out.probes;
				if (!hit.hit && !hit.startPenetrating) ++out.passed;
				else if (!out.firstFailure) { out.firstFailure=site.bin.id; out.firstOwner=hit.ownerKey; }
			}
			const auto center=ToWorld(site.bin.base);
			PhysicsRaycastRequest ray{};
			ray.origin={center.x,center.y+.20f,site.take.z+kWorldOriginZ};
			ray.direction={0,0,1};
			ray.maxDistance=1.02f;
			ray.filter.includeTriggers=ray.filter.includeCharacters=false;
			const auto hit=physics.Raycast(ray);
			bool matched=false;
			if (hit.hit && hit.role==PhysicsColliderRole::Wall) for (const auto root:roots_) {
				if (root.id!=hit.ownerKey || !world.IsAlive(root)) continue;
				const auto* name=world.GetName(root);
				matched=name && name->name==site.bin.id;
				break;
			}
			++out.probes;
			if (matched) ++out.passed;
			else if (!out.firstFailure) { out.firstFailure=site.bin.id; out.firstOwner=hit.ownerKey; }
		}
		const bool highridge=map==IsekaiSiegeTestMaps::Map::Castle;
		if (const auto* seat=IsekaiMistbankDefenseBattery::Site(map)) {
			const auto dock=highridge ? kDefenseArcDock : IsekaiMistbankRampart::kBatteryDock;
			const auto service=highridge ? kDefenseArcService : IsekaiMistbankRampart::kBatteryService;
			InspectFixedStation(world,physics,*seat,defenderArc,
				{"defense_arc_body","defense_arc_base","defense_arc_seat_ground","defense_arc_seat_clearance"},out);
			probe("defense_arc_old_deck",dock,false);
			probe("defense_arc_new_deck",service,false,seat->deckName);
			const auto passage=[&](Point a,Point b,const char* failure) {
				const auto from=ToWorld(a),to=ToWorld(b);
				constexpr float h=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
				constexpr float r=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
				PhysicsQueryFilter filter{};
				filter.includeCharacters=filter.includeTriggers=false;
				const auto hit=physics.SweepCapsule({from.x,from.y+h*.5f+.065f,from.z},r,h,
					{to.x-from.x,0,to.z-from.z},filter,.035f);
				++out.probes;
				if (!hit.hit && !hit.startPenetrating) ++out.passed;
				else if (!out.firstFailure) { out.firstFailure=failure; out.firstOwner=hit.ownerKey; }
			};
			passage(dock,service,"defense_arc_deck_joint");
			passage(service,dock,"defense_arc_deck_joint");
			if (!highridge) {
				passage(service,seat->operatorFeet,"mistbank_battery_seat_aisle");
				passage(seat->operatorFeet,service,"mistbank_battery_seat_aisle");
			}
		}
		const auto checkPassage=[&](const char* name,IsekaiCastleInterior::Passage path,const char* interiorFloor=nullptr) {
			probe(name,path.outside,true);
			probe(name,path.inside,interiorFloor==nullptr,interiorFloor);
			for (const bool entering : {true,false}) {
				auto from=ToWorld(entering ? path.outside : path.inside);
				auto to=ToWorld(entering ? path.inside : path.outside);
				// Doors with a separate floor use a real short step. Check
				// the aperture at the top of that step instead of sweeping
				// diagonally into the vertical face of its own floor.
				if (interiorFloor) {
					if (std::fabs(to.y-from.y)>.13f) {
						++out.probes;
						if (!out.firstFailure) out.firstFailure=name;
						continue;
					}
					from.y=to.y=(std::max)(from.y,to.y);
				}
				constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
				constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
				PhysicsQueryFilter filter{};
				filter.includeTriggers=filter.includeCharacters=false;
				const auto hit=physics.SweepCapsule({from.x,from.y+height*.5f+.065f,from.z},radius,height,
					{to.x-from.x,to.y-from.y,to.z-from.z},filter,.035f);
				++out.probes;
				if (!hit.hit && !hit.startPenetrating) ++out.passed;
				else if (!out.firstFailure) { out.firstFailure=name; out.firstOwner=hit.ownerKey; }
			}
		};
		if (map==IsekaiSiegeTestMaps::Map::City) {
			using namespace IsekaiMistbankWard;
			const auto groundHeight=[&](float x,float z) { return IsekaiSiegeTestMaps::TriangleHeight(map,x,z); };
			// Road material is not ground support. Check the main street's
			// source geometry where the entry and northbound legs join.
			using IsekaiSiegeTestMaps::CityRoads;
			const auto streetSupport=[&](float x,float z) { probe("mistbank_city_spine_support",{x,groundHeight(x,z),z},true); };
			streetSupport(CityRoads[0].a.x,CityRoads[0].a.z);
			for (std::size_t i=0;i<IsekaiSiegeTestMaps::kCitySpineSegments;++i) {
				const auto& leg=CityRoads[i];
				streetSupport(Blend(leg.a.x,leg.b.x,.5f),Blend(leg.a.z,leg.b.z,.5f));
				streetSupport(leg.b.x,leg.b.z);
			}
			for (const auto& building:kBuildings) {
				const auto& room=building.shell;
				const auto floor=std::string(room.name)+".Floor";
				ForEachDoorApproach(room,groundHeight,[&](const DoorApproach& path) {
					checkPassage(room.name,{path.outside,path.inside},floor.c_str());
				});
			}
		}
		for (const auto& room : kRooms) {
			probe(room.id, room.door, true);
			probe(room.id, { (room.inside.lower.x+room.inside.upper.x)*.5f,kCourtY,
				(room.inside.lower.z+room.inside.upper.z)*.5f }, true);
			for(const float offset:{-.38f,0.f,.38f})
				checkPassage(room.id,IsekaiCastleInterior::RoomPassage(room,offset));
		}
		if (highridge) {
			const auto support=[](Point p) {
				p.y=IsekaiSiegeTestMaps::TriangleHeight(IsekaiSiegeTestMaps::Map::Castle,p.x,p.z);
				return p;
			};
			const auto verifyPortal=[&](const char* label,Point door,auto passage) {
				probe(label,support(door),true);
				for (const float offset:{-.55f,0.f,.55f}) {
					const auto path=passage(offset);
					checkPassage(label,{support(path.outside),support(path.inside)});
				}
			};
			for (const auto& exit:IsekaiCastleInterior::kHighridgeNorthExits) {
				verifyPortal(exit.label,exit.door,[&](float offset) { return IsekaiCastleInterior::HighridgeNorthPassage(exit,offset); });
			}
			verifyPortal(IsekaiCastleInterior::kHighridgeDutySouthLabel,IsekaiCastleInterior::kHighridgeDutySouthDoor,
				IsekaiCastleInterior::HighridgeDutySouthPassage);
		}
		for (std::size_t i=0;i<kRooms.size();++i) {
			const auto& art=IsekaiCastleRoomArchitecture::AssetFor(i,highridge);
			const auto shell=IsekaiCastleRoomArchitecture::Describe(i,highridge);
			// Test the actual center ridge, not a decoration or an oversized
			// old roof proxy, before admitting an ordinary game battle.
			std::size_t ridge=0;
			for (std::size_t p=0;p<shell.count;++p) {
				const auto kind=shell.parts[p].kind;
				if (kind==art.tile &&
					std::string_view(shell.parts[p].id)=="RoofCourse") ridge=p;
			}
			const auto a=IsekaiCastleRoomArchitecture::At(shell.anchor,shell.parts[ridge].bounds);
			const auto center=ToWorld({(a.lower.x+a.upper.x)*.5f,a.upper.y,(a.lower.z+a.upper.z)*.5f});
			PhysicsRaycastRequest ray{};
			ray.origin={center.x,center.y+.19f,center.z};
			ray.direction={0,-1,0}; ray.maxDistance=.37f;
			ray.filter.includeTriggers=ray.filter.includeCharacters=false;
			const auto hit=physics.Raycast(ray);
			const auto exp=RoomPartName(i,ridge,shell.parts[ridge].id);
			bool matched=false;
			if (hit.hit && hit.role==PhysicsColliderRole::Wall && hit.normal.y>=.80f &&
				std::fabs(hit.position.y-center.y)<=.025f) {
				for (const auto root:roots_) {
					if (root.id!=hit.ownerKey || !world.IsAlive(root)) continue;
					const auto* name=world.GetName(root);
					matched=name && name->name==exp;
					break;
				}
			}
			++out.probes;
			if (matched) ++out.passed;
			else if (!out.firstFailure) { out.firstFailure=art.label; out.firstOwner=hit.ownerKey; }
		}
		for(float x:{-kCourtStairAxis,kCourtStairAxis}) {
			probe("court_stair_lower", {x,kCourtY+.30f,22.0f}, false);
			probe("court_stair_upper", {x,kWallWalkY,5.60f}, false);
		}
		// Fail on a hidden legacy proxy in the gap, a missing sill/merlon,
		// or an unrelated collider posing as a solid part of the battlement.
		const auto watchBattlement=[&](const char* label,float x,float y,const std::string& name,bool battery=false) {
			const auto at=ToWorld({x,y,kFrontOuterZ-kBattlementSightLead});
			PhysicsRaycastRequest ray{};
			ray.origin={at.x,at.y,at.z}; ray.direction={0,0,1};
			ray.maxDistance=kFrontParapetDepth+2.f*kBattlementSightLead;
			ray.filter.includeTriggers=ray.filter.includeCharacters=false;
			const auto hit=physics.Raycast(ray);
			bool matched=name.empty() && !hit.hit && !battery;
			if (battery) {
				// Keep the ray unfiltered. The already validated round-owned
				// gun may stop it beyond the inner face, never inside the stone.
				const auto* owner=world.IsAlive(defenderWork) ? world.GetName(defenderWork) : nullptr;
				matched=hit.hit && hit.role==PhysicsColliderRole::Wall && hit.ownerKey==defenderWork.id &&
					owner && owner->name=="Cloudbreak.Bolt" &&
					std::fabs(hit.position.z-(kWorldOriginZ+kBattlementBoltFrontZ))<=.005f;
			} else if (!name.empty() && hit.hit && hit.role==PhysicsColliderRole::Wall &&
				std::fabs(hit.position.z-(kWorldOriginZ+kFrontOuterZ))<=.025f) {
				for (const auto root:roots_) {
					if (root.id!=hit.ownerKey || !world.IsAlive(root)) continue;
					const auto* actual=world.GetName(root);
					matched=actual && actual->name==name;
					break;
				}
			}
			++out.probes;
			if (matched) {
				++out.passed;
				if (battery) ++out.battlementBatteryGaps;
				else if (name.empty()) ++out.battlementArcheryGaps;
			}
			else if (!out.firstFailure) { out.firstFailure=label; out.firstOwner=hit.ownerKey; }
		};
		float previousPierRight=0.f;
		ForEachFrontBattlement([&](BattlementPart part,std::size_t span,unsigned index,const Bounds& bounds) {
			if (part!=BattlementPart::Pier) return;
			const auto base=BattlementName(span);
			watchBattlement("battlement_merlon_cover",(bounds.lower.x+bounds.upper.x)*.5f,
				(bounds.lower.y+bounds.upper.y)*.5f,base+".Merlon."+std::to_string(index));
			if (index!=0u) {
				// Take the clear slot from the two actual solid edges. This also
				// tests the last slot in each span beside the gate or a ladder.
				if (bounds.lower.x<=previousPierRight) {
					++out.probes;
					if (!out.firstFailure) out.firstFailure="battlement_missing_authored_gap";
				} else {
					const float gap=(previousPierRight+bounds.lower.x)*.5f;
					watchBattlement("battlement_closes_sill",gap,kWallWalkY+kBattlementSillHeight*.5f,base);
					const bool battery=BattlementGapHasBoltStand(gap);
					watchBattlement(battery ? "battlement_battery_stand" : "battlement_firing_gap",gap,BattlementGapSightY(),{},battery);
				}
			}
			previousPierRight=bounds.upper.x;
		});
		for (std::size_t i=0;i<FieldScreenCount(map);++i) {
			const auto& screen=FieldScreenSite(i,map);
			probe("field_screen_rear_support",FieldScreenShelter(screen),true);
			for (const auto& shot:FieldScreenShotWitness(screen)) {
				const auto from=ToWorld(shot.from),to=ToWorld(shot.to);
				const float dx=to.x-from.x,dy=to.y-from.y,dz=to.z-from.z;
				PhysicsRaycastRequest ray{};
				ray.origin={from.x,from.y,from.z}; ray.maxDistance=std::sqrt(dx*dx+dy*dy+dz*dz);
				ray.direction={dx/ray.maxDistance,dy/ray.maxDistance,dz/ray.maxDistance};
				ray.filter.includeCharacters=ray.filter.includeTriggers=false;
				const auto hit=physics.Raycast(ray);
				bool matched=!shot.panel && !hit.hit;
				if (shot.panel && hit.hit && hit.role==PhysicsColliderRole::Wall &&
					std::fabs(hit.position.z-(screen.z+kWorldOriginZ+kFieldScreenFaceDepthMeters*.5f))<=.025f) {
					const std::string panel=std::string(screen.id)+".Panel.1";
					for (const auto root:roots_) {
						if (root.id!=hit.ownerKey || !world.IsAlive(root)) continue;
						const auto* name=world.GetName(root);
						matched=name && name->name==panel;
						break;
					}
				}
				++out.probes;
				if (matched) ++out.passed;
				else if (!out.firstFailure) { out.firstFailure=shot.panel ? "field_screen_face" : "field_screen_open_line"; out.firstOwner=hit.ownerKey; }
			}
			for (const int side:{-1,1}) {
				const auto ends=FieldScreenBypass(screen,side);
				for (unsigned direction=0;direction<2;++direction) {
					const auto from=ToWorld(ends[direction]),to=ToWorld(ends[1u-direction]);
					constexpr float h=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
					constexpr float r=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
					PhysicsQueryFilter filter{}; filter.includeCharacters=filter.includeTriggers=false;
					const auto hit=physics.SweepCapsule({from.x,from.y+h*.5f+.065f,from.z},r,h,
						{to.x-from.x,to.y-from.y,to.z-from.z},filter,.035f);
					++out.probes;
					if (!hit.hit && !hit.startPenetrating) ++out.passed;
					else if (!out.firstFailure) { out.firstFailure="field_screen_side_passage"; out.firstOwner=hit.ownerKey; }
				}
			}
		}
		if (IsekaiSiegeTestMaps::Selected()==IsekaiSiegeTestMaps::Map::Castle && !out.firstFailure) {
			const auto ward=IsekaiSiegeCastleAdmission::Inspect(physics,[&](std::uint64_t owner) {
				return OwnsGround(world,owner);
			});
			out.probes+=ward.probes;
			out.passed+=ward.passed;
			out.firstFailure=ward.firstFailure;
			out.firstOwner=ward.firstOwner;
			if (ward.probes==ward.passed) std::printf("[SiegeTestMap] highridge_ward_probes=%u\n",ward.passed);
		}
		return out;
	}

	static GameplayTestLevelDesc Describe(IsekaiSiegeTestMaps::Map siegeMap=IsekaiSiegeTestMaps::Selected(),
		MistbankFrontageArtReadiness frontageArtReady={}) {
		GameplayTestLevelDesc result{};
		result.name = "CloudbreakCastle.AuthoredGeometry";
		const bool mistbank=siegeMap==IsekaiSiegeTestMaps::Map::City;
		constexpr DirectX::XMFLOAT4 courseStone{ .58f,.45f,.36f,1 };
		constexpr DirectX::XMFLOAT4 paving{ .46f,.43f,.39f,1 }, roomStone{ .53f,.45f,.36f,1 };
		const auto box = [&](std::string id, Bounds b, DirectX::XMFLOAT4 color, PhysicsColliderRole role,
			bool physical = true, bool draw = true, float tiling = 24.f) {
			const auto mid = ToWorld({ (b.lower.x+b.upper.x)*.5f,(b.lower.y+b.upper.y)*.5f,(b.lower.z+b.upper.z)*.5f });
			const DirectX::XMFLOAT3 size{ b.upper.x-b.lower.x,b.upper.y-b.lower.y,b.upper.z-b.lower.z };
			if (draw) {
				GameplayStaticVisualDesc v{};
				v.name = id;
				v.position = { mid.x,mid.y,mid.z };
				v.scale = size;
				v.color = color;
				if (tiling>0.f) {
					v.materialFlags = PrimitiveMaterialFlag_BlockSurface;
					v.textureTiling = tiling;
				}
				result.staticVisuals.push_back(std::move(v));
			}
			if (physical) {
				GameplayLevelPrimitiveDesc p{};
				p.name = std::move(id);
				p.position = { mid.x,mid.y,mid.z };
				p.scale = size;
				p.colliderRole = role;
				p.hasRenderable = false;
				result.primitives.push_back(std::move(p));
			}
		};
		const bool highridge=siegeMap==IsekaiSiegeTestMaps::Map::Castle;
		if (highridge) {
			box("Highridge.DefenseArc.Bastion",kHighridgeDefenseArcMasonry,courseStone,PhysicsColliderRole::Wall);
			box(kHighridgeDefenseArcDeck,kHighridgeDefenseArcDeckBounds,paving,PhysicsColliderRole::Ground);
			const auto deck=kHighridgeDefenseArcDeckBounds;
			box("Highridge.DefenseArc.BackSill",{{deck.lower.x,kWallWalkY,deck.upper.z-.17f},
				{deck.upper.x,kWallWalkY+.77f,deck.upper.z}},courseStone,PhysicsColliderRole::Wall);
			for (const float x:{deck.lower.x,deck.upper.x-.17f})
				box(x==deck.lower.x ? "Highridge.DefenseArc.WestSill" : "Highridge.DefenseArc.EastSill",
					{{x,kWallWalkY,deck.lower.z},{x+.17f,kWallWalkY+.77f,deck.upper.z}},courseStone,PhysicsColliderRole::Wall);
		}
		if (siegeMap==IsekaiSiegeTestMaps::Map::City) {
			const auto deck=IsekaiMistbankRampart::kBatteryDeck;
			const Bounds stone{{deck.lower.x,-1.65f,deck.lower.z},{deck.upper.x,deck.lower.y,deck.upper.z}};
			box("Mistbank.DefenseBattery.Base",stone,courseStone,PhysicsColliderRole::Wall);
			box(IsekaiMistbankRampart::kBatteryDeckName,deck,paving,PhysicsColliderRole::Ground);
			constexpr float lip=.28f,top=kWallWalkY+.93f;
			box("Mistbank.DefenseBattery.BackSill",{{deck.lower.x,kWallWalkY,deck.upper.z-lip},
				{deck.upper.x,top,deck.upper.z}},courseStone,PhysicsColliderRole::Wall);
			for (const float x:{deck.lower.x,deck.upper.x-lip})
				box(x==deck.lower.x ? "Mistbank.DefenseBattery.WestSill" : "Mistbank.DefenseBattery.EastSill",
					{{x,kWallWalkY,deck.lower.z},{x+lip,top,deck.upper.z}},courseStone,PhysicsColliderRole::Wall);
		}
		for (unsigned i=0; i<kCurtainSolids.size(); ++i) {
			const bool alternate=siegeMap!=IsekaiSiegeTestMaps::Map::Original;
			// The old side and back curtain are not inside the new town or
			// keep. Preserve only the common live gate/breach/ladder frontage.
			if (alternate && !IsSharedSouthCurtainSpan(i)) continue;
			const auto section=CurtainSectionAt(i);
			const auto id = "Cloudbreak.Curtain."+std::to_string(i);
			// The upper 0.16m is an actual Ground body, never a visual-only
			// marker on a wall hit. This is what the native motor must find.
			// Geometry-only Mistbank consumers still have a readable frontage.
			const bool primitiveArt=mistbank && !frontageArtReady.southCurtain;
			box(id+".Masonry",section.masonry,courseStone,PhysicsColliderRole::Wall,true,primitiveArt);
			box(id+".Deck",section.deck,paving,PhysicsColliderRole::Ground,true,primitiveArt);
		}
		// Keep each climb opening separate from the retaining parapet. The
		// ladder assembly itself is a round-owned route, not implicit support.
		ForEachFrontBattlement([&](BattlementPart part,std::size_t span,unsigned index,const Bounds& bounds) {
			auto id=BattlementName(span);
			if (part==BattlementPart::Pier) id+=".Merlon."+std::to_string(index);
			// Authored art is attached to the same origin by Scene. These
			// roots retain the entire original shot and traversal contract.
			box(std::move(id),bounds,courseStone,PhysicsColliderRole::Wall,true,false);
		});
		for (std::size_t i=0;i<FieldScreenCount(siegeMap);++i) {
			const auto& screen=FieldScreenSite(i,siegeMap);
			const bool cityFootFallback=mistbank && i>=kFieldScreens.size() && !frontageArtReady.fieldScreens;
			// The same screen mesh fits both stopping lines; hide only its
			// fallback body/brace, never the authored panels and feet as colliders.
			ForEachFieldScreenSolid(screen,[&](bool panel,unsigned index,const Bounds& bounds) {
				box(std::string(screen.id)+(panel ? ".Panel." : ".Foot.")+std::to_string(index),bounds,
					panel ? DirectX::XMFLOAT4{.39f,.29f,.19f,1.f} : DirectX::XMFLOAT4{.25f,.19f,.14f,1.f},
					PhysicsColliderRole::Wall,true,cityFootFallback,panel ? 2.f : 1.f);
			});
			if (cityFootFallback) {
				const auto base=FieldScreenBase(screen);
				for (unsigned band=0;band<2;++band) {
					const float y=band ? 1.27f : .48f;
					const auto brace=FieldScreenAt(base,{{-1.27f,y,-.13f},{1.27f,y+.12f,-.065f}});
					box(std::string(screen.id)+".Crossbrace."+std::to_string(band),brace,{.25f,.19f,.14f,1.f},
						PhysicsColliderRole::Wall,false,true,1.8f);
				}
			}
		}
		for (const auto& part:kCampSolids)
			box(std::string("Cloudbreak.Camp.")+part.name,CampSolidBounds(part),{},PhysicsColliderRole::Wall,true,false);
		if (highridge) for (const auto& part:kHighridgeCampSupplySolids)
			box(std::string("Highridge.Camp.")+part.name,CampSolidBounds(part),{},PhysicsColliderRole::Wall,true,false);
		// The shared south GLB includes both stone flights, independently of
		// which extended map owns the real playable treads.
		for (unsigned i=0; i<kClimbingRoutes.size(); ++i) {
			for (unsigned step=0; step<kCourtStairSteps; ++step) {
				box(std::string(CourtTreadPrefix(i+1))+std::to_string(step),
					CourtStairTreadBounds(i+1,step),paving,PhysicsColliderRole::Ground,
					true,!highridge && !(mistbank && frontageArtReady.southCurtain));
			}
		}
		for (std::size_t i=0;i<kRooms.size();++i) {
			const auto shell=IsekaiCastleRoomArchitecture::Describe(i,highridge);
			for (std::size_t j=0;j<shell.count;++j) {
				const auto& p=shell.parts[j];
				if (!p.solid) continue; // actual support remains the native terrain
				box(RoomPartName(i,j,p.id),IsekaiCastleRoomArchitecture::At(shell.anchor,p.bounds),
					roomStone,PhysicsColliderRole::Wall,true,false);
			}
		}
		for (const auto& prop:IsekaiCastleInterior::Props(highridge))
			if (prop.solid) box(prop.id,IsekaiCastleInterior::Footprint(prop),roomStone,PhysicsColliderRole::Wall,true,false);
		for (const auto& site:kWallSupplySites)
			box(site.bin.id,IsekaiCastleInterior::Footprint(site.bin),roomStone,PhysicsColliderRole::Wall,true,false);
		for (const auto& prop:IsekaiCastleInterior::Props(highridge)) {
			if (prop.model!=IsekaiCastleInterior::Art::Lamp) continue;
			const auto p=ToWorld({prop.base.x,prop.base.y+.30f,prop.base.z});
			GameplayLevelPointLightDesc light{};
			light.name=std::string(prop.id)+".Practical";
			light.position={p.x,p.y,p.z};
			light.color={.95f,.68f,.41f};
			light.radius=3.35f;
			light.intensity=4.0f;
			result.pointLights.push_back(std::move(light));
		}
		IsekaiSiegeTestMaps::AppendGeometry(result,siegeMap);
		return result;
	}
private:
	struct FixedStationLabels { const char* body; const char* base; const char* operatorGround; const char* operatorSpace; };

	void InspectFixedStation(const EcsWorld& world,PhysicsWorld& physics,const FixedStationSite& site,
		EcsEntity device,FixedStationLabels label,GeometryObservation& out) const {
		const auto remember=[&](bool passed,const char* reason,std::uint64_t first) {
			++out.probes;
			if (passed) ++out.passed;
			else if (!out.firstFailure) { out.firstFailure=reason; out.firstOwner=first; }
			return passed;
		};
		std::uint64_t supportOwner=kTerrainOwner;
		if (site.deckName) {
			supportOwner=0;
			for (const auto root:roots_) {
				const auto* name=world.GetName(root);
				if (!name || name->name!=site.deckName || !OwnsGround(world,root.id)) continue;
				supportOwner=root.id;
				break;
			}
		}
		PhysicsQueryFilter filter{};
		filter.includeTriggers=filter.includeCharacters=false;
		const auto surface=[&](Point local,std::uint64_t owner,PhysicsColliderRole role,
			const char* reason,std::uint64_t ignore=0) {
			const auto at=ToWorld(local);
			PhysicsRaycastRequest ray{};
			ray.origin={at.x,at.y+.25f,at.z};
			ray.direction={0,-1,0}; ray.maxDistance=.52f;
			ray.filter=filter;
			ray.filter.ignoreOwnerKey=ignore;
			const auto hit=physics.Raycast(ray);
			return remember(FixedStationFirstSurface(owner,hit.ownerKey,hit.hit,hit.role==role,
				at.y,hit.position.y,hit.normal.y),reason,hit.ownerKey);
		};
		const auto base=FixedStationFooting(site);
		const auto bounds=site.body.Footprint();
		if (!surface({base[0].x,bounds.upper.y,base[0].z},device.id,PhysicsColliderRole::Wall,label.body)) return;
		// Ignore only the fixture itself: a legacy slab, exposed hole or
		// unrelated Ground occupying the same space must be the first hit.
		for (const auto feet:base)
			if (!surface(feet,supportOwner,PhysicsColliderRole::Ground,label.base,device.id)) return;
		for (const float x:{-.24f,0.f,.24f})
			if (!surface({site.operatorFeet.x+x,site.operatorFeet.y,site.operatorFeet.z},
				supportOwner,PhysicsColliderRole::Ground,label.operatorGround)) return;
		constexpr float height=IsekaiWorldUnits::GameplayHumanoidCapsuleHeightMeters;
		constexpr float radius=IsekaiWorldUnits::GameplayHumanoidCapsuleRadiusMeters;
		const auto seat=ToWorld(site.operatorFeet);
		const auto space=physics.SweepCapsule({seat.x-.24f,seat.y+height*.5f+.065f,seat.z},radius,height,
			{.48f,0,0},filter,.035f);
		remember(!space.hit && !space.startPenetrating,label.operatorSpace,space.ownerKey);
	}
	static std::string BattlementName(std::size_t span) {
		return span+1==kFrontParapetSpans.size() ?
			std::string("Cloudbreak.Parapet.Gatehouse") : "Cloudbreak.Parapet."+std::to_string(span);
	}
	static std::string RoomPartName(std::size_t room,std::size_t index,const char* part) {
		return "Cloudbreak."+std::string(kRooms[room].id)+"."+part+"."+std::to_string(index);
	}
	std::vector<EcsEntity> roots_;
	std::size_t fragmentCount_=0;
	std::vector<GameplayStaticVisualDesc> visuals_;
};
}
