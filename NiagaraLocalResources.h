#pragma once

// Optional source-owned resources live outside git. An Unreal object path is an
// identity, never an OS path. A hash-named blob with different bytes is NOT valid.
#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")

namespace NiagaraLocal {
inline bool Sha(const std::string& s) {
	return s.size()==64 && std::all_of(s.begin(),s.end(),[](char c){return (c>='0' && c<='9') || (c>='a' && c<='f');});
}
inline std::string Blob(const std::string& sha,bool mesh) {
	return std::string("Res/Effects/LocalImports/")+(mesh?"mesh/":"texture/")+sha+(mesh?".glb":".png");
}
inline bool VerifiedBlob(const std::string& path,bool mesh) {
	namespace fs=std::filesystem;
	const fs::path p=path;
	const auto sha=p.stem().string();
	if (!Sha(sha) || path!=Blob(sha,mesh)) return false;
	std::error_code ec;
	const auto resolved=fs::canonical(p,ec);
	if(ec || resolved!=fs::current_path(ec)/p || ec || !fs::is_regular_file(resolved,ec) || ec) return false;
	const auto bytes=fs::file_size(resolved,ec);
	if (ec || !bytes || bytes>128ull*1024*1024) return false;
	std::ifstream f(resolved,std::ios::binary);
	if(!f) return false;
	BCRYPT_HASH_HANDLE hash=nullptr;
	if (BCryptCreateHash(BCRYPT_SHA256_ALG_HANDLE,&hash,nullptr,0,nullptr,0,0)<0) return false;
	std::array<unsigned char,32768> buffer;
	std::array<unsigned char,32> out{};
	bool ok=true;
	while(f.read(reinterpret_cast<char*>(buffer.data()),buffer.size()) || f.gcount()>0)
		if(BCryptHashData(hash,buffer.data(),static_cast<ULONG>(f.gcount()),0)<0){ok=false;break;}
	ok=ok && f.eof() && !f.bad() && BCryptFinishHash(hash,out.data(),static_cast<ULONG>(out.size()),0)>=0;
	BCryptDestroyHash(hash);
	static constexpr char digits[]="0123456789abcdef";
	for(size_t i=0;ok && i<out.size();++i) ok=sha[2*i]==digits[out[i]>>4] && sha[2*i+1]==digits[out[i]&15];
	return ok;
}
struct Resource {
	std::string kind,sha,mode,sourceMesh,rebakedMesh;
	float cutoff=0.5f;
	std::array<float,4> factor{1,1,1,1};
};
// Records are emitted by the source installer only after input/export checks.
// Duplicate object declarations are rejected even if filenames happen to agree.
class Registry {
	std::map<std::pair<std::string,std::string>,Resource> entries;
	std::map<std::string,bool> verified;
public:
	explicit Registry(std::vector<std::string>& warnings) {
		namespace fs=std::filesystem;
		const fs::path dir="Res/Effects/LocalImports/bindings";
		std::error_code ec;
		if(!fs::exists(dir,ec)) return;
		if(fs::canonical(dir,ec)!=fs::current_path()/dir || ec) { warnings.push_back("Redirected Niagara bindings directory ignored."); return; }
		for(fs::directory_iterator it(dir,ec),end;!ec && it!=end;it.increment(ec)) {
			const auto p=it->path();
			if(p.extension()!=".tsv" || it->is_symlink(ec) || !it->is_regular_file(ec) || it->file_size(ec)>1024*1024 || ec) continue;
			std::ifstream file(p);
			std::string line;
			if(!std::getline(file,line) || line!="isekai.niagara.bindings.v1") continue;
			while(std::getline(file,line)) {
				std::istringstream in(line);
				std::string object,extra;
				Resource r;
				in>>r.kind>>object>>r.sha;
				if(!in || object.rfind("/",0)!=0 || !Sha(r.sha) || (r.kind!="mesh" && r.kind!="unlit_uv0" && r.kind!="reprojected")) continue;
				if(r.kind=="reprojected") {
					in>>r.sourceMesh>>r.rebakedMesh;
					if(!in || !Sha(r.sourceMesh) || !Sha(r.rebakedMesh)) continue;
					object+="@"+r.sourceMesh;
				}
				if(r.kind=="unlit_uv0") {
					in>>r.mode>>r.cutoff>>r.factor[0]>>r.factor[1]>>r.factor[2]>>r.factor[3];
					const auto valid=[](float x){return std::isfinite(x)&&x>=0 && x<=1;};
					if(!in || (r.mode!="MASK" && r.mode!="BLEND" && r.mode!="OPAQUE") || !valid(r.cutoff) ||
						!std::all_of(r.factor.begin(),r.factor.end(),valid)) continue;
				}
				if(in>>extra) continue;
				const auto inserted=entries.emplace(std::make_pair(r.kind,object),r);
				if(!inserted.second) { inserted.first->second.sha.clear(); warnings.push_back("Ambiguous local source binding: "+object); }
			}
		}
		if(ec) { entries.clear(); warnings.push_back("Niagara bindings directory incomplete; bindings withheld."); }
	}
	const Resource* Get(const std::string& object,bool mesh) {
		auto it=entries.find({mesh?"mesh":"unlit_uv0",object});
		if(it==entries.end() || it->second.sha.empty()) return nullptr;
		const auto path=Blob(it->second.sha,mesh);
		auto result=verified.emplace(path,false);
		if(result.second) result.first->second=VerifiedBlob(path,mesh);
		return result.first->second?&it->second:nullptr;
	}
	const Resource* Reprojected(const std::string& material,const std::string& originalMeshPath) {
		const auto sha=std::filesystem::path(originalMeshPath).stem().string();
		if (!Sha(sha) || originalMeshPath!=Blob(sha,true)) return nullptr;
		auto it=entries.find({"reprojected",material+"@"+sha});
		if(it==entries.end() || it->second.sha.empty()) return nullptr;
		return VerifiedBlob(originalMeshPath,true) && VerifiedBlob(Blob(it->second.sha,false),false) &&
			VerifiedBlob(Blob(it->second.rebakedMesh,true),true)?&it->second:nullptr;
	}
};
}
