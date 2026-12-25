#pragma once

#include "IsekaiSiegeTestSelection.h"
#include "IsekaiHighridgeBastionArt.h"
#include "IsekaiHighridgeWallJoints.h"
#include "IsekaiMistbankRampart.h"
#include "GameplayTestLevel.h"

namespace IsekaiSiegeTestMaps {

inline bool OwnsWorldPoint(float x,float z,float margin=0.f) {
	return InPlayArea(Selected(),x-IsekaiCastleMap::kWorldOriginX,z-IsekaiCastleMap::kWorldOriginZ,margin);
}
class GeometryWriter {
public:
	explicit GeometryWriter(GameplayTestLevelDesc& result):result_(result) {}
	void Part(std::string id,Bounds b,DirectX::XMFLOAT4 color,
		bool solid=true,PhysicsColliderRole role=PhysicsColliderRole::Wall,
		PrimitiveMeshKind kind=PrimitiveMeshKind::Cube,float yaw=0.f,float tiling=1.f) {
		const auto p=IsekaiCastleMap::ToWorld({(b.lower.x+b.upper.x)*.5f,(b.lower.y+b.upper.y)*.5f,
			(b.lower.z+b.upper.z)*.5f});
		const DirectX::XMFLOAT3 position{p.x,p.y,p.z}, size{b.upper.x-b.lower.x,b.upper.y-b.lower.y,b.upper.z-b.lower.z};
		GameplayStaticVisualDesc visible{};
		visible.name=id;
		visible.kind=kind;
		visible.position=position;
		visible.scale=size;
		visible.color=color;
		visible.rotationEulerRadians={0,yaw,0};
		if (tiling>0.f) {
			visible.materialFlags=PrimitiveMaterialFlag_BlockSurface;
			visible.textureTiling=tiling;
		}
		result_.staticVisuals.push_back(std::move(visible));
		if (!solid) return;
		GameplayLevelPrimitiveDesc proxy{};
		proxy.name=std::move(id);
		proxy.position=position;
		proxy.scale=size;
		proxy.colliderRole=role;
		proxy.hasRenderable=false;
		result_.primitives.push_back(std::move(proxy));
	}

	void Curtain(std::string id, PlanPoint a, PlanPoint b,bool detail) {
		using Role=PhysicsColliderRole;
		ForEachCurtainPart(a,b,detail,[&](const char* suffix,Bounds box,MasonryKind kind,bool solid) {
			const auto role=kind==MasonryKind::Deck ? Role::Ground : Role::Wall;
			if (detail) { if (solid) Collision(id+suffix,box,role); }
			else if (box.lower.y<IsekaiCastleMap::kWallWalkY)
				Part(id+suffix,box,kind==MasonryKind::Deck ? Paving : Stone,solid,role,
				PrimitiveMeshKind::Cube,0.f,std::string_view(suffix)==".Stone" ? 10.f : 1.f);
		});
	}
	void Tower(std::string id,PlanPoint p,float size,float ledge,float top) {
		const float r=size*.5f;
		Part(id+".Body",{{p.x-r,-5.f,p.z-r},{p.x+r,ledge,p.z+r}},Stone,true,PhysicsColliderRole::Wall);
		Part(id+".Cornice",{{p.x-r-.24f,ledge,p.z-r-.24f},{p.x+r+.24f,ledge+.29f,p.z+r+.24f}},Paving,false);
		Part(id+".Roof",{{p.x-r-.23f,ledge+.29f,p.z-r-.23f},{p.x+r+.23f,top,p.z+r+.23f}},
			Slate,false,PhysicsColliderRole::Wall,PrimitiveMeshKind::Pyramid);
	}
	void House(std::string id,Map map,float x,float z,float w,float d,float storey,unsigned variant,bool enterable=false) {
		const float base=TriangleHeight(map,x,z),a=x-w*.5f,b=x+w*.5f,c=z-d*.5f,e=z+d*.5f;
		const float wall=base+storey, rise=1.2f+.11f*w;
		const auto plaster=variant%3==0 ? DirectX::XMFLOAT4{.61f,.54f,.41f,1} :
			variant%3==1 ? DirectX::XMFLOAT4{.55f,.51f,.42f,1} : DirectX::XMFLOAT4{.49f,.54f,.46f,1};
		const auto roof=variant%3==0 ? Terracotta : Slate;
		constexpr auto role=PhysicsColliderRole::Wall;
		constexpr auto cube=PrimitiveMeshKind::Cube;
		const float doorBottom=TriangleHeight(map,x,c);
		if (enterable) {
			constexpr float jamb=.29f,halfDoor=1.15f;
			Part(id+".West",{{a,base-1.4f,c},{a+jamb,wall,e}},plaster);
			Part(id+".East",{{b-jamb,base-1.4f,c},{b,wall,e}},plaster);
			Part(id+".North",{{a+jamb,base-1.4f,e-jamb},{b-jamb,wall,e}},plaster);
			Part(id+".FrontWest",{{a+jamb,base-1.4f,c},{x-halfDoor,wall,c+jamb}},plaster);
			Part(id+".FrontEast",{{x+halfDoor,base-1.4f,c},{b-jamb,wall,c+jamb}},plaster);
			Part(id+".Lintel",{{x-halfDoor,doorBottom+2.60f,c},{x+halfDoor,wall,c+jamb}},Stone);
			Part(id+".Table",{{x-2.7f,base-.24f,z-.58f},{x-.9f,base+.86f,z+.58f}},Beam);
		} else {
			Part(id+".Body",{{a,base-1.6f,c},{b,wall,e}},plaster,true,role,cube,0.f,2.f);
			Part(id+".Threshold",{{x-.65f,doorBottom-.2f,c-.065f},{x+.65f,doorBottom+2.20f,c+.025f}},Beam,false);
		}
		for (float side:{-1.f,1.f}) {
			const float mid=x+side*(w*.25f+.14f);
			Part(id+(side<0.f ? ".RoofWest" : ".RoofEast"),
				{{mid-w*.25f-.14f,wall,c-.38f},{mid+w*.25f+.14f,wall+rise,e+.38f}},
				roof,false,role,PrimitiveMeshKind::Wedge,side<0.f ? 3.14159265f : 0.f,2.f);
		}
		Part(id+".Eaves",{{a-.17f,wall-.22f,c-.17f},{b+.17f,wall,e+.17f}},Beam,false);
		if (!enterable) {
			Part(id+".Plinth",{{a-.09f,base-1.7f,c-.09f},{b+.09f,base+.31f,e+.09f}},Stone,false);
		}
		for(unsigned i=0;i<3;++i) {
			const float u=x+w*(static_cast<float>(i)*.28f-.28f);
			if (i!=1) Part(id+".Window."+std::to_string(i),{{u-.50f,wall-2.07f,c-.055f},{u+.50f,wall-.92f,c+.025f}},Shade,false);
			if (storey>6.f) Part(id+".UpperWindow."+std::to_string(i),{{u-.48f,wall-3.83f,e-.025f},{u+.48f,wall-2.75f,e+.055f}},Shade,false);
		}
	}

	void CastleInterior(const IsekaiSiegeCastleDetail::Site& site) {
		using namespace IsekaiSiegeCastleDetail;
		const auto id=std::string("SiegeTest.")+site.name;
		const auto x=(site.left+site.right)*.5f,z=(site.south+site.north)*.5f;
		const auto floor=site.floor+kFloorCap,wall=site.floor+site.eaves;
		// The authored PBR shell is loaded before entry; collision is still the
		// original native recipe. No double submission of flat-colour surfaces.
		Collision(id+".Floor",{{site.left+kFloorInset,site.floor-.27f,site.south+kFloorInset},
			{site.right-kFloorInset,floor,site.north-kFloorInset}},PhysicsColliderRole::Ground);
		ForEachWall(site,[&](Edge edge,unsigned split,Bounds b){
			const auto tag="."+std::to_string(static_cast<unsigned>(edge))+"."+std::to_string(split);
			Collision(id+".Wall"+tag,b);
		});
		Collision(id+".Ceiling",{{site.left,wall-.22f,site.south},{site.right,wall,site.north}});
		ForEachFurnishing(site.layout,[&](const Furnishing& item){
			const bool wallPart=item.item==Item::Hearth || item.item==Item::Partition;
			Collision(id+"."+item.name+(wallPart ? ".0" : ""),FurnishingBounds(site,item),
				item.item==Item::Dais ? PhysicsColliderRole::Ground : PhysicsColliderRole::Wall);
		});
		const auto lightPoint=IsekaiCastleMap::ToWorld({x,floor+3.22f,z});
		GameplayLevelPointLightDesc light{};
		light.name=id+".WallLamp";
		light.position={lightPoint.x,lightPoint.y,lightPoint.z};
		light.color={.99f,.76f,.50f}; light.intensity=3.7f; light.radius=6.3f;
		result_.pointLights.push_back(std::move(light));
		Part(id+".Lamp",{{x-.15f,floor+3.24f,z-.15f},{x+.15f,floor+3.48f,z+.15f}},
			{.72f,.48f,.20f,1},false,PhysicsColliderRole::Wall,PrimitiveMeshKind::Cylinder);
		Part(id+".LampStem",{{x-.035f,floor+3.48f,z-.035f},{x+.035f,wall-.23f,z+.035f}},Beam,false);
	}

	void MistbankInterior(const IsekaiMistbankWard::Building& building) {
		using namespace IsekaiSiegeCastleDetail;
		using IsekaiMistbankWard::Use;
		using IsekaiMistbankWard::FurnishingKind;
		using Role=PhysicsColliderRole;
		const auto& s=building.shell;
		const std::string id=s.name;
		const float floor=s.floor+kFloorCap,wall=s.floor+s.eaves;
		const float x=(s.left+s.right)*.5f,z=(s.south+s.north)*.5f,w=s.right-s.left;
		const auto use=building.use;
		const auto siding=use==Use::Toll || use==Use::Watch ? Stone : use==Use::Market ? DirectX::XMFLOAT4{.65f,.58f,.44f,1} :
			use==Use::Textile ? DirectX::XMFLOAT4{.54f,.50f,.42f,1} :
			use==Use::Granary ? DirectX::XMFLOAT4{.53f,.43f,.33f,1} : DirectX::XMFLOAT4{.60f,.57f,.52f,1};
		Part(id+".Floor",IsekaiMistbankWard::FloorBox(s),use==Use::Textile ? Beam : Paving,true,Role::Ground);
		ForEachWall(s,[&](Edge edge,unsigned split,Bounds b) {
			const auto label=id+".Wall."+std::to_string(static_cast<unsigned>(edge))+"."+std::to_string(split);
			Part(label,b,siding,true,Role::Wall,PrimitiveMeshKind::Cube,0.f,3.6f);
			if (split==2) return;
			b.upper.y=floor+.54f;
			// External stone toe is a separate thin facing, not a coplanar duplicate.
			if (edge==Edge::South) { b.upper.z=b.lower.z; b.lower.z-=.06f; }
			if (edge==Edge::North) { b.lower.z=b.upper.z; b.upper.z+=.06f; }
			if (edge==Edge::West) { b.upper.x=b.lower.x; b.lower.x-=.06f; }
			if (edge==Edge::East) { b.lower.x=b.upper.x; b.upper.x+=.06f; }
			Part(label+".Skirt",b,Stone,false,Role::Wall,PrimitiveMeshKind::Cube,0.f,1.6f);
		});
		for (std::size_t i=0;i<s.doorCount;++i) {
			const auto door=s.doors[i];
			const auto center=DoorPoint(s,door,-.12f);
			const float a=door.axis-door.width*.5f,b=door.axis+door.width*.5f,head=floor+kClearDoorHeight;
			const auto label=id+".Door."+std::to_string(i);
			const auto trim=[&](float lo,float hi,float y0,float y1) {
				return AlongX(door.edge) ? Bounds{{lo,y0,center.z-.15f},{hi,y1,center.z+.15f}} :
					Bounds{{center.x-.15f,y0,lo},{center.x+.15f,y1,hi}};
			};
			Part(label+".Left",trim(a-.21f,a,floor-.12f,head+.23f),Beam,false);
			Part(label+".Right",trim(b,b+.21f,floor-.12f,head+.23f),Beam,false);
			Part(label+".Head",trim(a,b,head,head+.23f),Beam,false);
		}
		const float eave=use==Use::Market || use==Use::Granary ? .66f : .34f;
		const float rise=use==Use::Granary ? 3.75f : use==Use::Civic ? 3.20f :
			use==Use::Market ? 2.85f : use==Use::Textile ? 2.02f : 1.74f;
		const float half=(w+2.f*eave)*.25f;
		for (float side:{-1.f,1.f}) {
			const float at=x+side*half;
			Part(id+(side<0.f ? ".RoofWest" : ".RoofEast"),
				{{at-half,wall,s.south-eave},{at+half,wall+rise,s.north+eave}},
				use==Use::Market || use==Use::Textile ? Terracotta : Slate,false,Role::Wall,
				PrimitiveMeshKind::Wedge,side<0.f ? 3.14159265f : 0.f,2.4f);
		}
		Part(id+".Eaves",{{s.left-eave,wall-.22f,s.south-eave},{s.right+eave,wall,s.north+eave}},Beam,false);
		if (use==Use::Granary) {
			for (int side:{-1,1}) for (float longitudinal:{s.south+5.f,s.north-5.f}) {
				const auto face=side<0 ? s.left : s.right;
				Part(id+".Buttress."+std::to_string(side)+(longitudinal<z ? ".South" : ".North"),
					{{(std::min)(face,face+side*.82f),s.floor-.22f,longitudinal-.51f},
					{(std::max)(face,face+side*.82f),floor+3.2f,longitudinal+.51f}},
					Stone,true,Role::Wall,PrimitiveMeshKind::Cube,0.f,1.7f);
			}
		}
		Collision(id+".Ceiling",{{s.left,wall-.20f,s.south},{s.right,wall,s.north}});
		// Cut rails and legs from the same authored volumes as the gameplay
		// furniture proxy, rather than placing a solid visual box for each one.
		IsekaiMistbankWard::ForEachFurnishing(use,[&](const auto& item) {
			const auto b=IsekaiMistbankWard::FurnishingBox(s,item);
			const auto label=id+"."+item.name;
			if (use==Use::Granary && item.kind==FurnishingKind::Stock) {
				Collision(label,b);
				const float deck=b.upper.y-.11f;
				Part(label+".WoodBin",{{b.lower.x,b.lower.y,b.lower.z},{b.upper.x,deck,b.upper.z}},Beam,false);
				Part(label+".GrainCover",{{b.lower.x+.10f,deck,b.lower.z+.10f},{b.upper.x-.10f,b.upper.y,b.upper.z-.10f}},
					{.64f,.51f,.28f,1},false);
				unsigned binder=0;
				for (float y:{b.lower.y+.14f,deck-.12f}) for (float xedge:{b.lower.x,b.upper.x-.08f})
					Part(label+".Binder."+std::to_string(binder++),
						{{xedge,y,b.lower.z},{xedge+.08f,y+.08f,b.upper.z}},Shade,false);
				return;
			}
			if (item.kind==FurnishingKind::Dais || item.kind==FurnishingKind::Stock || item.kind==FurnishingKind::Partition) {
				Part(label,b,item.kind==FurnishingKind::Dais ? Paving :
					item.kind==FurnishingKind::Partition ? Stone : Beam,true,
					item.kind==FurnishingKind::Dais ? Role::Ground : Role::Wall);
				return;
			}
			Collision(label,b);
			constexpr float t=.13f;
			auto top=b; top.lower.y=top.upper.y-t;
			Part(label+".WorkTop",top,item.kind==FurnishingKind::Loom ? Shade : Beam,false);
			unsigned leg=0;
			for (float lx:{b.lower.x,b.upper.x-t}) for (float lz:{b.lower.z,b.upper.z-t})
				Part(label+".Leg."+std::to_string(leg++),{{lx,b.lower.y,lz},{lx+t,top.lower.y,lz+t}},Beam,false);
			if (item.kind==FurnishingKind::Loom) {
				const float zh=(b.lower.z+b.upper.z)*.5f;
				Part(label+".Warp",{{b.lower.x,floor+.88f,zh-.055f},{b.upper.x,top.lower.y,zh+.055f}},
					{.53f,.42f,.25f,1},false);
			}
		});
		const auto p=IsekaiCastleMap::ToWorld({x,floor+3.17f,z});
		GameplayLevelPointLightDesc light{};
		light.name=id+".Lantern"; light.position={p.x,p.y,p.z};
		light.color={.99f,.79f,.58f}; light.intensity=3.1f; light.radius=7.2f;
		result_.pointLights.push_back(std::move(light));
	}

	void Collision(std::string id,const Bounds& b,PhysicsColliderRole role=PhysicsColliderRole::Wall) {
		const auto p=IsekaiCastleMap::ToWorld({(b.lower.x+b.upper.x)*.5f,(b.lower.y+b.upper.y)*.5f,
			(b.lower.z+b.upper.z)*.5f});
		GameplayLevelPrimitiveDesc proxy{};
		proxy.name=std::move(id);
		proxy.position={p.x,p.y,p.z};
		proxy.scale={b.upper.x-b.lower.x,b.upper.y-b.lower.y,b.upper.z-b.lower.z};
		proxy.colliderRole=role;
		proxy.hasRenderable=false;
		result_.primitives.push_back(std::move(proxy));
	}

	static inline constexpr DirectX::XMFLOAT4 Stone{.50f,.48f,.44f,1};
	static inline constexpr DirectX::XMFLOAT4 Paving{.57f,.53f,.47f,1};
	static inline constexpr DirectX::XMFLOAT4 Beam{.28f,.20f,.14f,1};
	static inline constexpr DirectX::XMFLOAT4 Slate{.28f,.35f,.36f,1};
	static inline constexpr DirectX::XMFLOAT4 Terracotta{.48f,.28f,.22f,1};
	static inline constexpr DirectX::XMFLOAT4 Shade{.20f,.21f,.19f,1};
private:
	GameplayTestLevelDesc& result_;
};

inline void AppendHighridgeDetails(GeometryWriter& geo) {
	using namespace IsekaiSiegeCastleDetail;
	using Role=PhysicsColliderRole;
	for (const auto& site:kSites) geo.CastleInterior(site);
	for (const auto stair:kStairs) {
		const auto id=std::string("SiegeTest.WallStair.")+(stair.side<0 ? "West" : "East");
		const float grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
		ForEachStairPart(stair,grade,[&](unsigned index,int edge,Bounds b){
			if (edge==0) geo.Collision(id+".Tread."+std::to_string(index),b,Role::Ground);
			else geo.Collision(id+".Stringer."+std::to_string(index)+(edge<0 ? ".S" : ".N"),b);
		});
	}
	// The ward GLB owns the well and trough appearance. Keep the same solid rims
	// and uprights so combat routing and the open courtyard lanes do not change.
	geo.Collision("SiegeTest.Courtyard.WellMasonry",kWellNorth);
	geo.Collision("SiegeTest.Courtyard.WellTrough",kWellSouth);
	geo.Collision("SiegeTest.Courtyard.WellWestUpright",WellUpright(false));
	geo.Collision("SiegeTest.Courtyard.WellEastUpright",WellUpright(true));

	// Wide foreground shoulders or boxed decoration across the gate are not
	// interchangeable. The live gate/breach/ladder corridor stays original.
	// These two seated piers reinforce the ends of the existing front wall.
	for (const int side:{-1,1}) {
		const auto id=std::string("SiegeTest.FrontPier.")+(side<0 ? "West" : "East");
		geo.Collision(id+".Stone",SouthWallPier(side,TriangleHeight(Map::Castle,side*36.8f,-3.18f)));
	}
}

template<size_t N>
void AppendCurtain(GeometryWriter& geo,const PlanPoint (&plan)[N],bool city) {
	for (size_t i=1;i<N;++i) {
		geo.Curtain("SiegeTest.Curtain."+std::to_string(i),plan[i-1],plan[i],!city);
		if (city) {
			unsigned rail=0;
			IsekaiMistbankRampart::ForEachRail(i,[&](Bounds box,bool merlon) {
				geo.Part("Mistbank.Rampart.Rail."+std::to_string(i)+"."+std::to_string(++rail),box,
					merlon ? GeometryWriter::Paving : GeometryWriter::Stone,true,
					PhysicsColliderRole::Wall,PrimitiveMeshKind::Cube,0.f,2.1f);
			});
		}
	}
	for (size_t i=1;i+1<N;++i) {
		// Keep the long curtain accessible along its length: the corner
		// bastions sit outside the perimeter and overlap just its parapet.
		const auto b=plan[i];
		const auto towerId="SiegeTest.Bastion."+std::to_string(i);
		if (!city) {
			geo.Collision(towerId+".Body",IsekaiHighridgeBastion::At(i).body);
		} else {
			const auto a=plan[i-1],c=plan[i+1];
			const float dx=(b.z!=a.z ? b.z>a.z ? -1.f : 1.f : c.z>b.z ? -1.f : 1.f);
			const float dz=(b.x!=a.x ? b.x>a.x ? 1.f : -1.f : c.x>b.x ? 1.f : -1.f);
			constexpr float size=6.8f,d=size*.5f+1.15f;
			geo.Tower(towerId,{b.x+dx*d,b.z+dz*d},size,10.7f,13.3f);
		}
		// Cap the squared corner joint, including the outer diagonal where
		// the two wall runs have no overlapping collision.
		const auto id="SiegeTest.Corner."+std::to_string(i);
		if (!city) {
			geo.Collision(id+".Stone",CurtainCorner(b,false));
			geo.Collision(id+".Walk",CurtainCorner(b,true),PhysicsColliderRole::Ground);
			const auto guard=IsekaiHighridgeWallJoints::At(i);
			geo.Collision(id+".GuardA",guard.guards[0]);
			geo.Collision(id+".GuardB",guard.guards[1]);
		} else {
			geo.Part(id+".Stone",CurtainCorner(b,false),GeometryWriter::Stone);
			geo.Part(id+".Walk",CurtainCorner(b,true),GeometryWriter::Paving,true,PhysicsColliderRole::Ground);
		}
	}
}
inline void AppendMistbankRampartAccess(GeometryWriter& geo) {
	using namespace IsekaiMistbankRampart;
	using Role=PhysicsColliderRole;
	for (const auto& site:kAccess) {
		const std::string id=site.id;
		ForEachTread(site,[&](unsigned i,Bounds box) {
			geo.Part(id+".Stair.Tread."+std::to_string(i),box,GeometryWriter::Paving,true,Role::Ground);
		});
		ForEachCheek(site,[&](int side,unsigned i,Bounds box) {
			geo.Part(id+(side<0 ? ".Stair.WallW." : ".Stair.WallE.")+std::to_string(i),box,GeometryWriter::Stone);
		});
		const auto deck=SupplyDeck(site);
		const auto railY=deck.upper.y;
		geo.Part(site.supplyDeck,deck,GeometryWriter::Paving,true,Role::Ground);
		for (int side:{-1,1}) {
			const auto edge=site.bayX+side*kBayHalfWidth;
			const auto other=edge-side*.27f;
			const auto lo=std::min(edge,other),hi=std::max(edge,other);
			geo.Part(id+(side<0 ? ".BayWallW" : ".BayWallE"),{{lo,railY,deck.lower.z},{hi,railY+.96f,deck.upper.z}},GeometryWriter::Stone);
			// Support the off-line bay below, with anchored stone instead of a floating platform.
			geo.Part(id+(side<0 ? ".BayPierW" : ".BayPierE"),{{lo,-.85f,deck.lower.z},{hi,deck.lower.y,deck.upper.z}},
				GeometryWriter::Stone,true,Role::Wall,PrimitiveMeshKind::Cube,0.f,4.f);
		}
		geo.Part(id+".BayEnd",{{deck.lower.x,railY,deck.upper.z-.27f},{deck.upper.x,railY+.96f,deck.upper.z}},
			GeometryWriter::Stone);
		const auto crate=CrateBounds(site);
		geo.Part(id+".ArrowCrate",crate,GeometryWriter::Beam);
		constexpr DirectX::XMFLOAT4 metal{.23f,.25f,.25f,1.f};
		for (int side:{-1,1}) {
			const float x=site.bayX+side*.44f;
			const auto strap=Bounds{{x-.052f,crate.lower.y+.19f,crate.lower.z-.012f},
				{x+.052f,crate.upper.y+.012f,crate.upper.z}};
			geo.Part(id+(side<0 ? ".StrapW" : ".StrapE"),strap,metal,false,Role::Wall,PrimitiveMeshKind::Cube,0.f,0.f);
		}
	}
}
inline void AppendGeometry(GameplayTestLevelDesc& result,Map map) {
	if (map==Map::Original) return;
	GeometryWriter geo(result);
	if (map==Map::Castle) {
		AppendCurtain(geo,CastleWalls,false);
		AppendHighridgeDetails(geo);
	} else {
		AppendCurtain(geo,CityWalls,true);
		AppendMistbankRampartAccess(geo);
		using namespace IsekaiMistbankSouthFront;
		for (std::size_t i=0;i<kGateFeet.size();++i)
			geo.Part("Mistbank.GateFoot."+std::to_string(i),kGateFeet[i],GeometryWriter::Stone);
		ForEachCurtainFoot([](float x,float z){return TriangleHeight(Map::City,x,z);},
			[&](int side,std::size_t i,bool riser,Bounds b) {
				geo.Part(std::string("Mistbank.SouthCurtainFoot.")+(side<0 ? "W." : "E.")+
					std::to_string(i)+(riser ? ".Pier" : ".Seat"),b,
					riser ? GeometryWriter::Stone : GeometryWriter::Paving,true,
					PhysicsColliderRole::Wall,PrimitiveMeshKind::Cube,0.f,3.2f);
			});
		unsigned band=0;
		for (const auto& parcel:CityParcels) {
			for (unsigned i=0;i<parcel.count;++i) {
				const auto house=ParcelHouse(parcel,band,i);
				geo.House(std::string("SiegeTest.")+parcel.district+"."+std::to_string(i),map,
					house.x,house.z,house.width,house.depth,house.eaves,house.variation);
			}
			++band;
		}
		for (const auto& building:IsekaiMistbankWard::kBuildings) geo.MistbankInterior(building);
	}
}
}
