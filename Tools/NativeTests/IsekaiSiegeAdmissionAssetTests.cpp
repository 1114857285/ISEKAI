#include "../../IsekaiSiegeAdmissionAssets.h"

// Use the same glTF reader as the game, without creating a renderer or world.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable:4996) // vendored cgltf uses the cross-platform standard C library
#endif
#define CGLTF_IMPLEMENTATION
#include "../../Res/cgltf.h"
#ifdef _MSC_VER
#pragma warning(pop)
#endif

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <memory>
#include <set>
#include <string>
#include <string_view>

static unsigned assertions=0;
#define CHECK(expr) do { ++assertions; if (!(expr)) { std::cerr<<__LINE__<<": "<<#expr<<'\n'; std::exit(1); } } while(false)

static bool RecordDependency(const char* model,const char* uri,bool image,std::set<std::string>& files) {
	if (!uri) return false;
	const std::string_view original(uri);
	if (original.substr(0,5)=="data:") {
		const auto comma=original.find(',');
		return comma!=std::string_view::npos && comma+1<original.size() &&
			original.substr(0,comma).find(";base64")!=std::string_view::npos;
	}
	std::string decoded(uri);
	decoded.resize(cgltf_decode_uri(decoded.data()));
	if (decoded.find('\0')!=std::string::npos) return false;
	const auto relative=std::filesystem::u8path(decoded);
	const auto path=(std::filesystem::u8path(model).parent_path()/relative).lexically_normal();
	if (relative.empty() || relative.has_root_path() || path.begin()==path.end() || *path.begin()!="Res") return false;
	std::ifstream file(path,std::ios::binary);
	std::array<unsigned char,8> head{};
	if (!file.read(reinterpret_cast<char*>(head.data()),head.size())) return false;
	if (image) {
		const std::array<unsigned char,8> png{137,80,78,71,13,10,26,10};
		if (head!=png && !(head[0]==255 && head[1]==216 && head[2]==255)) return false;
	}
	files.emplace(path.generic_u8string());
	return true;
}

static bool Inspect(const char* path,std::set<std::string>& files,bool reportFailure=true) {
	cgltf_options options{};
	cgltf_data* parsed=nullptr;
	const auto result=cgltf_parse_file(&options,path,&parsed);
	if (result!=cgltf_result_success) {
		if (reportFailure) std::cerr<<"GLB was not opened as a model: "<<path<<" (parse result "<<result<<")\n";
		return false;
	}
	const std::unique_ptr<cgltf_data,decltype(&cgltf_free)> asset(parsed,&cgltf_free);
	for (cgltf_size i=0;i<asset->buffers_count;++i) if (const auto* uri=asset->buffers[i].uri;
		uri && !RecordDependency(path,uri,false,files)) { std::cerr<<"Missing buffer: "<<path<<'\n'; return false; }
	if (asset->file_type!=cgltf_file_type_glb || asset->meshes_count==0 || asset->scenes_count==0 || !asset->bin_size ||
		cgltf_load_buffers(&options,asset.get(),path)!=cgltf_result_success || cgltf_validate(asset.get())!=cgltf_result_success) {
		std::cerr<<"Invalid or incomplete GLB: "<<path<<'\n';
		return false;
	}
	for (cgltf_size i=0;i<asset->buffers_count;++i) if (!asset->buffers[i].data) {
		std::cerr<<"Missing buffer payload: "<<path<<'\n'; return false;
	}
	for (cgltf_size i=0;i<asset->images_count;++i) {
		const auto& image=asset->images[i];
		if (!(image.buffer_view || RecordDependency(path,image.uri,true,files))) {
			std::cerr<<"Missing image: "<<path<<" / "<<(image.uri ? image.uri : "(unset)")<<'\n'; return false;
		}
	}
	return true;
}

static void CheckSouthCurtainPayload() {
	using namespace IsekaiCastleMap;
	cgltf_options options{};
	cgltf_data* parsed=nullptr;
	CHECK(cgltf_parse_file(&options,kHighridgeSouthCurtainArt,&parsed)==cgltf_result_success);
	const std::unique_ptr<cgltf_data,decltype(&cgltf_free)> asset(parsed,&cgltf_free);
	std::set<std::string_view> meshNodes;
	for (cgltf_size i=0;i<asset->nodes_count;++i)
		if (const auto& n=asset->nodes[i];n.mesh && n.name) meshNodes.emplace(n.name);
	for (std::size_t i=0;i<kCurtainSolids.size();++i) {
		const auto span="curtain_"+std::to_string(i);
		CHECK((meshNodes.count(span+"_body")!=0)==IsSharedSouthCurtainSpan(i));
		CHECK((meshNodes.count(span+"_deck")!=0)==IsSharedSouthCurtainSpan(i));
	}
	for (std::string_view wing:{"west","east"}) {
		for (unsigned step=0;step<kCourtStairSteps;++step) {
			const auto tread=std::string("court_stair_")+std::string(wing)+"_tread_"+(step<10 ? "0" : "")+std::to_string(step);
			CHECK(meshNodes.count(tread)==1);
		}
	}
	CHECK(meshNodes.size()==12+2*kCourtStairSteps);
}

static bool Requires(const IsekaiSiegeAdmissionAssets::Plan& plan,std::string_view path) {
	for (std::size_t i=0;i<plan.count;++i) if (path==plan.models[i].path) return true;
	return false;
}

int main(int argc,char** argv) {
	using namespace IsekaiSiegeAdmissionAssets;
	using IsekaiSiegeTestMaps::Map;
	const bool pathsOnly=argc==2 && std::string_view(argv[1])=="--paths";
	if (argc!=1 && !pathsOnly) return 2;
	using namespace IsekaiMistbankServiceArt;
	CHECK(For(Map::City).count==For(Map::Castle).count && For(Map::Original).count<For(Map::City).count);
	// Removing another map's woodland from a package cannot block this map;
	// removing its own authored frontage or service-hall mesh still can.
	CHECK(Requires(For(Map::Original),IsekaiCastleVista::kWoodlandArt));
	CHECK(!Requires(For(Map::Castle),IsekaiCastleVista::kWoodlandArt));
	CHECK(!Requires(For(Map::City),IsekaiCastleVista::kWoodlandArt));
	CHECK(Requires(For(Map::Castle),IsekaiCastleVista::kHighridgeWoodlandArt));
	CHECK(!Requires(For(Map::City),IsekaiCastleVista::kHighridgeWoodlandArt));
	CHECK(Requires(For(Map::City),IsekaiMistbankServiceArt::kAsset));
	CHECK(Requires(For(Map::City),IsekaiMistbankStreetArt::kAsset));
	CHECK(!Requires(For(Map::Castle),IsekaiMistbankStreetArt::kAsset));
	CHECK(Requires(For(Map::City),IsekaiCastleMap::kHighridgeSouthCurtainArt));
	CHECK(!Requires(For(Map::City),IsekaiCastleMap::kCurtainMasonryArt));
	CHECK(!WardLabel(Map::Original) && WardLabel(Map::City) && WardLabel(Map::Castle));
	CHECK(!WardLabel(Map::Original,kServiceSlot) && !WardLabel(Map::Castle,kServiceSlot) &&
		WardLabel(Map::City,kServiceSlot) && !WardLabel(Map::City,kSlotCount));
	CHECK(IsekaiMistbankNorthArt::ReplacesPrimitive("Mistbank.NorthWatch.Wall.0.0"));
	CHECK(IsekaiMistbankNorthArt::ReplacesPrimitive("Mistbank.NorthGranary.Floor"));
	CHECK(!IsekaiMistbankNorthArt::ReplacesPrimitive("Mistbank.NorthGranaryNeighbour.Floor"));
	CHECK(!IsekaiMistbankNorthArt::ReplacesPrimitive("Mistbank.Rampart.East.Stair.Tread.5"));
	CHECK(ReplacePrimitive({false,true},"Mistbank.TextileWorkshop.EastLoom"));
	CHECK(ReplacePrimitive({false,true},"Mistbank.MarketHall.Floor"));
	CHECK(!ReplacePrimitive({false,true},"Mistbank.NorthWatch.Floor"));
	CHECK(!ReplacePrimitive({true,false},"Mistbank.CivicHall.HearingDais"));
	CHECK(ReplacePrimitive({true,false},"Mistbank.NorthWatch.Floor"));
	CHECK(!ReplacePrimitive({true,true},"Mistbank.CivicHallNeighbour.Floor"));
	CHECK(!ReplacePrimitive({false,false},"Mistbank.TollHouse.Floor"));
	CHECK(ReplacePrimitive({false,false,true},"SiegeTest.south-west.5.Body"));
	CHECK(ReplacePrimitive({false,false,true},"SiegeTest.north-terrace-east.0.RoofEast"));
	CHECK(!ReplacePrimitive({true,true,false},"SiegeTest.canal-stores.0.Body"));
	CHECK(!ReplacePrimitive({true,true,true},"SiegeTest.canal-stores.1.Body"));
	CHECK(!ReplacePrimitive({true,true,true},"SiegeTest.Curtain.1.Walk"));
	CHECK(!ReplacePrimitive({true,true,true},"SiegeTest.grain-south.0.Collider"));
	CHECK(!ReplacePrimitive({false,false,true},"Mistbank.MarketHall.Floor"));
	std::set<std::string_view> allPaths;
	for (const auto map:{Map::Original,Map::Castle,Map::City}) {
		const bool highridge=map==Map::Castle;
		const auto& plan=For(map);
		std::array<bool,IsekaiCastleWorkAssets::Paths.size()> works{};
		std::set<std::pair<Kind,std::size_t>> routes;
		for (std::size_t i=0;i<plan.count;++i) {
			const auto& model=plan.models[i];
			CHECK(model.path && routes.emplace(model.kind,model.slot).second);
			allPaths.emplace(model.path);
			if (model.kind==Kind::Work) {
				CHECK(model.slot<works.size() && !works[model.slot]);
				const auto expected=map==Map::Original || (model.slot!=2 && model.slot!=4) ?
					IsekaiCastleWorkAssets::Paths[model.slot] :
					IsekaiHighridgeSiegeWheels::kAssets[model.slot==2 ? 0 : 2];
				CHECK(std::string_view(model.path)==expected);
				works[model.slot]=true;
			}
			if (model.kind==Kind::Woodland) CHECK(std::string_view(model.path)==
				(highridge ? IsekaiCastleVista::kHighridgeWoodlandArt : IsekaiCastleVista::kWoodlandArt));
			if (model.kind==Kind::Curtain) CHECK(std::string_view(model.path)==
				(map==Map::Original ? IsekaiCastleMap::kCurtainMasonryArt : IsekaiCastleMap::kHighridgeSouthCurtainArt));
			if (model.kind==Kind::WardShells) {
				CHECK(WardLabel(map,model.slot));
				CHECK(std::string_view(model.path)==(highridge ? IsekaiSiegeCastleDetail::kWardShellAsset :
					model.slot==kServiceSlot ? IsekaiMistbankServiceArt::kAsset :
					model.slot==kStreetSlot ? IsekaiMistbankStreetArt::kAsset : IsekaiMistbankNorthArt::kAsset));
			}
		}
		CHECK(plan.models.front().kind==Kind::Gatehouse);
		CHECK((routes.count({Kind::Woodland,0})!=0)==(map!=Map::City));
		CHECK((routes.count({Kind::WardShells,0})!=0)==(map!=Map::Original));
		CHECK((routes.count({Kind::WardShells,kServiceSlot})!=0)==(map==Map::City));
		CHECK((routes.count({Kind::WardShells,kStreetSlot})!=0)==(map==Map::City));
		CHECK((routes.count({Kind::OpenBreach,0})!=0)==highridge);
		for (std::size_t i=0;i<works.size();++i)
			CHECK(works[i]==(map!=Map::Original || i<IsekaiCastleWorkAssets::BaseCount));
	}
	std::set<std::string> files;
	for (const auto path:allPaths) { files.emplace(path); CHECK(Inspect(path.data(),files)); }
	CheckSouthCurtainPayload();
	if (pathsOnly) {
		for (const auto& path:files) std::cout<<path<<'\n';
		return 0;
	}
	CHECK(!Inspect(".",files,false)); // A directory cannot satisfy a model dependency.
	std::cout<<"Arena admission: "<<allPaths.size()<<" real GLBs, "<<files.size()-allPaths.size()<<" external dependencies, "
		<<assertions<<" source checks. No game or physics world opened.\n";
}
