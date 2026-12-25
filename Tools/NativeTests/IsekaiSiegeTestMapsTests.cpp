#include "../../IsekaiSiegeTestMaps.h"

#include <cstdlib>
#include <iostream>
#include <queue>
#include <vector>

int checks;
#define CHECK(...) do { ++checks; if (!(__VA_ARGS__)) { std::cerr << "line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

using namespace IsekaiSiegeTestMaps;
using namespace IsekaiCastleMap;

template<size_t N>
void CheckCurtain(Map map,const PlanPoint (&wall)[N]) {
	CHECK(wall[0].x==kCurtainSolids[0].lower.x && wall[N-1].x==kCurtainSolids[1].upper.x);
	CHECK(wall[0].z==kFrontZ && wall[N-1].z==kFrontZ);
	for (size_t i=1;i<N;++i) {
		CHECK((wall[i].x==wall[i-1].x)!=(wall[i].z==wall[i-1].z));
		CHECK(InPlayArea(map,wall[i].x,wall[i].z,13.f));
	}
}
static void CheckHighridgeFacilities() {
	using namespace IsekaiSiegeCastleDetail;
	constexpr float pitch=.25f, paddedRadius=.48f;
	for (const auto& site:kSites) {
		std::vector<Bounds> obstacles;
		ForEachWall(site,[&](Edge, unsigned, Bounds b){
			CHECK(b.upper.x>b.lower.x && b.upper.y>b.lower.y && b.upper.z>b.lower.z);
			if (b.lower.y<site.floor+kFloorCap+1.85f) obstacles.push_back(b);
		});
		ForEachFurnishing(site.layout,[&](const Furnishing& item){
			const auto b=FurnishingBounds(site,item);
			CHECK(b.lower.x>=site.left && b.upper.x<=site.right && b.lower.z>=site.south && b.upper.z<=site.north);
			if (item.item!=Item::Dais) obstacles.push_back(b);
		});
		const float x0=site.left-1.5f,z0=site.south-1.5f;
		const int nx=1+static_cast<int>((site.right+1.5f-x0)/pitch), nz=1+static_cast<int>((site.north+1.5f-z0)/pitch);
		const auto cell=[&](Point p) {
			return static_cast<int>(std::round((p.x-x0)/pitch))+nx*static_cast<int>(std::round((p.z-z0)/pitch));
		};
		const auto blocked=[&](float x,float z){
			for (auto b:obstacles) if (x>b.lower.x-paddedRadius && x<b.upper.x+paddedRadius &&
				z>b.lower.z-paddedRadius && z<b.upper.z+paddedRadius) return true;
			return false;
		};
		std::vector<bool> visited(nx*nz,false);
		std::queue<int> visit;
		const int source=cell(DoorPoint(site,site.doors[0],1.04f));
		visit.push(source); visited[source]=true;
		while (!visit.empty()) {
			const int p=visit.front(),x=p%nx,z=p/nx; visit.pop();
			for (const auto& d: {std::array<int,2>{1,0},{-1,0},{0,1},{0,-1}}) {
				const int a=x+d[0],b=z+d[1];
				// Exclude going around the building to fake an internal connection.
				const float xx=x0+a*pitch,zz=z0+b*pitch;
				if (a<0 || a>=nx || b<0 || b>=nz || xx<site.left+.02f || xx>site.right-.02f ||
					zz<site.south+.02f || zz>site.north-.02f || visited[b*nx+a] || blocked(xx,zz)) continue;
				visit.push(b*nx+a); visited[b*nx+a]=true;
			}
		}
		for (std::size_t i=0;i<site.doorCount;++i) {
			const auto d=site.doors[i];
			CHECK(d.width>=2.35f && kClearDoorHeight==2.68f);
			CHECK(visited[cell(DoorPoint(site,d,1.04f))]);
			for (float t=-1.15f;t<=1.15f;t+=.23f) {
				const auto p=DoorPoint(site,d,t);
				CHECK(!blocked(p.x,p.z));
				const float delta=std::fabs(TriangleHeight(Map::Castle,p.x,p.z)-(site.floor+kFloorCap));
				if (delta>=.11f) std::cerr<<site.name<<" door "<<i<<" offset "<<t<<" threshold delta "<<delta<<" m\n";
				CHECK(delta<.11f);
			}
		}
	}
	for (const auto stair:kStairs) {
		const auto grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
		float previous=grade;
		ForEachTread(stair,grade,[&](unsigned index,Bounds b) {
			CHECK(b.upper.y>previous && b.upper.y-previous<.34f);
			CHECK(b.upper.x-b.lower.x>.33f && b.upper.z-b.lower.z>3.f);
			if (index+1==kStairTreads) {
				CHECK(b.upper.y==kWallWalkY);
				CHECK((stair.side<0 ? -b.lower.x : b.upper.x)==kStairDeckJoint);
			}
			previous=b.upper.y;
		});
	}
}

// Static author-grid check, not a physics or visibility test in the game.
static void CheckHighridgeVista() {
	const auto castle=Map::Castle;
	const float out=HalfSpan(ProfileFor(castle).vista);
	const int rim=static_cast<int>(out/kFieldSpacing);
	float minMargin=1.f,maxGrade=0.f;
	unsigned oldExposed=0,rays=0;
	for (int q=-rim;q<=rim;++q) for (int p=-rim;p<=rim;++p) {
		const float x=p*kFieldSpacing,z=q*kFieldSpacing;
		const auto w=VistaWeights(castle,x,z);
		const float a=VistaHeight(castle,x,z);
		CHECK(std::isfinite(a) && std::fabs(w.grass+w.compactedTrack+w.exposedStone+w.courtSetts-1.f)<.00001f);
		CHECK(w.grass>=0 && w.exposedStone>=0 && w.compactedTrack>=0 && w.courtSetts>=0);
		if (std::max(Abs(x),Abs(z))<=kHighridgeVistaBlendStart) {
			const auto old=Weights(castle,x,z);
			CHECK(a==Height(castle,x,z) && w.grass==old.grass && w.exposedStone==old.exposedStone &&
				w.compactedTrack==old.compactedTrack && w.courtSetts==old.courtSetts);
		} else {
			if (p<rim) maxGrade=std::max(maxGrade,Abs(a-VistaHeight(castle,x+kFieldSpacing,z))/kFieldSpacing);
			if (q<rim) maxGrade=std::max(maxGrade,Abs(a-VistaHeight(castle,x,z+kFieldSpacing))/kFieldSpacing);
		}
	}
	const auto oldHeight=[castle](float x,float z){return Height(castle,x,z);};
	const auto newHeight=[castle](float x,float z){return VistaHeight(castle,x,z);};
	const Point viewpoints[]={{-55.6f,10.4f,50.2f},{55.6f,10.4f,54.6f},{0.f,10.4f,72.f},{-.5f,5.f,-58.f}};
	for (const auto eye:viewpoints) for (unsigned bearing=0;bearing<360;bearing+=3) {
		const float r=bearing*.01745329252f,x=std::cos(r),z=std::sin(r);
		const float tx=Abs(x)>.0001f ? ((x>0.f ? out : -out)-eye.x)/x : 5000.f;
		const float tz=Abs(z)>.0001f ? ((z>0.f ? out : -out)-eye.z)/z : 5000.f;
		const float edge=std::min(tx,tz);
		const auto slope=[&](float t,auto sample) {
			return (InterpolateTerrainTriangle(eye.x+t*x,eye.z+t*z,sample)-eye.y)/t;
		};
		float bestOld=-100.f,bestNew=-100.f;
		for (float t=5.f;t<edge-16.f;t+=.65f) {
			if (std::max(Abs(eye.x+t*x),Abs(eye.z+t*z))<=kHighridgeVistaBlendStart) continue;
			bestOld=std::max(bestOld,slope(t,oldHeight));
			bestNew=std::max(bestNew,slope(t,newHeight));
		}
		const float margin=std::atan(bestNew)-std::atan(slope(edge,newHeight));
		minMargin=std::min(minMargin,margin);
		if (bestOld<=slope(edge,oldHeight)) ++oldExposed;
		++rays;
	}
	std::cout<<"Highridge static silhouette: "<<rays<<" bearings, old edge exposed "<<oldExposed
		<<", min crest margin "<<minMargin*57.29577951f<<" deg, peak grid grade "<<maxGrade<<'\n';
	CHECK(maxGrade<1.70f);
	CHECK(oldExposed>0 && minMargin>.00698f);
}
// Host geometry recipe, not a physics run. Keeps the asset compiler from
// copying metre dimensions or door conventions out of the gameplay source.
static void ExportWardShellRecipe() {
	using namespace IsekaiSiegeCastleDetail;
	std::cout << "[";
	for (std::size_t i=0;i<kSites.size();++i) {
		const auto& s=kSites[i];
		std::cout << (i ? "," : "") << "{\"id\":\"" << s.name << "\",\"footprint\":["
			<< s.left << ',' << s.right << ',' << s.south << ',' << s.north << "],\"floor\":" << s.floor
			<< ",\"top\":" << (s.floor+s.eaves) << ",\"finish\":" << (s.floor+kFloorCap)
			<< ",\"clearHeight\":" << kClearDoorHeight << ",\"thickness\":" << kMasonry << ",\"walls\":[";
		bool comma=false;
		ForEachWall(s,[&](Edge edge,unsigned split,Bounds b) {
			std::cout << (comma ? "," : "") << '[' << static_cast<unsigned>(edge) << ',' << split << ','
				<< b.lower.x << ',' << b.lower.y << ',' << b.lower.z << ','
				<< b.upper.x << ',' << b.upper.y << ',' << b.upper.z << ']';
			comma=true;
		});
		std::cout << "],\"doors\":[";
		for (std::size_t j=0;j<s.doorCount;++j) {
			const auto d=s.doors[j];
			std::cout << (j ? "," : "") << '[' << static_cast<unsigned>(d.edge) << ',' << d.axis << ','
				<< d.width << ',' << DoorBoundary(s,d.edge) << ',' << Inward(d.edge) << ']';
		}
		std::cout << "],\"furnishings\":[";
		comma=false;
		ForEachFurnishing(s.layout,[&](const Furnishing& item) {
			const auto b=FurnishingBounds(s,item);
			std::cout << (comma ? "," : "") << "[\"" << item.name << "\"," << static_cast<unsigned>(item.item) << ','
				<< b.lower.x << ',' << b.lower.y << ',' << b.lower.z << ',' << b.upper.x << ',' << b.upper.y << ',' << b.upper.z << ']';
			comma=true;
		});
		std::cout << "]}";
	}
	std::cout << "]\n";
}

static void ExportWardMasonryRecipe() {
	std::cout << '[';
	bool groupComma=false,partComma=false;
	const auto group=[&](const std::string& name) {
		if (groupComma) std::cout << "]},";
		std::cout << "{\"name\":\"" << name << "\",\"boxes\":[";
		groupComma=true; partComma=false;
	};
	const auto box=[&](MasonryKind kind,Bounds b) {
		std::cout << (partComma ? "," : "") << '[' << static_cast<unsigned>(kind) << ','
			<< b.lower.x << ',' << b.lower.y << ',' << b.lower.z << ',' << b.upper.x << ',' << b.upper.y << ',' << b.upper.z << ']';
		partComma=true;
	};
	for (std::size_t i=1;i<std::size(CastleWalls);++i) {
		group("HighridgeCurtain"+std::to_string(i));
		ForEachCurtainPart(CastleWalls[i-1],CastleWalls[i],true,[&](const char*,Bounds b,MasonryKind kind,bool){ box(kind,b); });
		if (i+1<std::size(CastleWalls)) {
			box(MasonryKind::Wall,CurtainCorner(CastleWalls[i],false));
			box(MasonryKind::Deck,CurtainCorner(CastleWalls[i],true));
		}
	}
	for (const auto stair:IsekaiSiegeCastleDetail::kStairs) {
		group(stair.side<0 ? "HighridgeStairWest" : "HighridgeStairEast");
		const auto grade=TriangleHeight(Map::Castle,stair.side*stair.xInward,stair.z);
		IsekaiSiegeCastleDetail::ForEachStairPart(stair,grade,[&](unsigned,int edge,Bounds b) {
			box(edge==0 ? MasonryKind::Deck : MasonryKind::Wall,b);
		});
	}
	std::cout << "]}]\n";
}

int main(int argc,char** argv) {
	if (argc==2 && std::string_view(argv[1])=="--ward-shell-recipe") { ExportWardShellRecipe(); return 0; }
	if (argc==2 && std::string_view(argv[1])=="--ward-masonry-recipe") { ExportWardMasonryRecipe(); return 0; }
	CHECK(Parse(L"castle")==Map::Castle && Parse(L"city")==Map::City && Parse(L"")==Map::Original);
	CHECK(Parse(L"not-an-installed-map")==Map::Original);
	CHECK(kPlayerMeters==1.80f && kGateWidth>=5.f && kGateHeight>=4.5f && std::fabs(kWallWalkY-kCourtY-6.f)<.00001f);
	CHECK(HalfSpan(ProfileFor(Map::Original).core)==72.f);
	CHECK(HalfSpan(ProfileFor(Map::Castle).core)==108.f);
	CHECK(HalfSpan(ProfileFor(Map::City).core)==216.f);
	CHECK(!InPlayArea(Map::Original,9,92) && InPlayArea(Map::Castle,9,92));
	CHECK(!InPlayArea(Map::Castle,21,287) && InPlayArea(Map::City,21,287));
	CHECK(!InPlayArea(Map::City,21,-73) && InPlayArea(Map::City,21,-71));
	CheckCurtain(Map::Castle,CastleWalls);
	CheckCurtain(Map::City,CityWalls);
	for (const auto map:{Map::Castle,Map::City}) {
		// Preserve all original grid heights in the region containing the
		// gate, wall walks, troop spawns, ram route, and both ladder routes.
		for (int row=-63;row<=32;++row) for (int col=-46;col<=46;++col) {
			const float x=col*kFieldSpacing,z=row*kFieldSpacing;
			if (map==Map::Castle && std::fabs(x)>30.f && z>15.f) continue;
			CHECK(Height(map,x,z)==AuthoredHeight(x,z));
		}
		const auto profile=ProfileFor(map);
		CHECK(std::fmod(profile.centerZ,kFieldSpacing)==0.f && (profile.vista-profile.core)%2==0);
		for (int z=-64;z<=static_cast<int>(profile.centerZ+HalfSpan(profile.core));z+=3) {
			for (int x=-static_cast<int>(HalfSpan(profile.core));x<=static_cast<int>(HalfSpan(profile.core));x+=3) {
				const float h=TriangleHeight(map,static_cast<float>(x),static_cast<float>(z));
				const auto w=Weights(map,static_cast<float>(x),static_cast<float>(z));
				CHECK(std::isfinite(h) && std::fabs(w.grass+w.compactedTrack+w.exposedStone+w.courtSetts-1.f)<.00001f);
			}
		}
	}
	unsigned houses=0,band=0;
	for (const auto& parcel:CityParcels) {
		for (unsigned i=0;i<parcel.count;++i) {
			const auto h=ParcelHouse(parcel,band,i);
			CHECK(h.width>=7.f && h.depth>=10.f && h.eaves>=4.5f);
			for (const auto& road:CityRoads) {
				const float r=road.width*.5f;
				const float left=std::min(road.a.x,road.b.x)-r,right=std::max(road.a.x,road.b.x)+r;
				const float front=std::min(road.a.z,road.b.z)-r,back=std::max(road.a.z,road.b.z)+r;
				CHECK(left >= h.x+h.width*.5f || right <= h.x-h.width*.5f ||
					front >= h.z+h.depth*.5f || back <= h.z-h.depth*.5f);
			}
			++houses;
		}
		++band;
	}
	CHECK(houses>=70u);
	CheckHighridgeFacilities();
	CheckHighridgeVista();
	std::cout << checks << " static checks; castle wall circuit " << WallCircuit(CastleWalls)
		<< " m; city wall circuit " << WallCircuit(CityWalls) << " m; city streetfront houses " << houses << '\n';
}
