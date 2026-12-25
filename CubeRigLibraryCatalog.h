#pragma once
#include <cmath>
#include <fstream>
#include <sstream>
#include <string>
#include <unordered_set>
#include <unordered_map>
#include <vector>

namespace CubeRigLibrary {
inline constexpr char CatalogPath[] = "Res/Gameplay/CubeRig/Library/animation_manifest.cuberigmanifest";
inline constexpr char ClipPrefix[] = "Res/Gameplay/CubeRig/Library/Clips/";
struct CatalogEntry { std::string id,path,set; float duration; bool looping; };
inline bool Token(const std::string& v) {
    return !v.empty() && v.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789_")==std::string::npos;
}
inline bool ReadCatalog(std::istream& file,std::vector<CatalogEntry>& dst) {
    std::string line;
    auto next=[&]{ if(!std::getline(file,line)) return false; if (!line.empty()&&line.back()=='\r') line.pop_back(); return true; };
    if (!next()||line!="CUBERIG_MANIFEST 1") return false;
    std::vector<CatalogEntry> rows; std::unordered_set<std::string> ids;
    while(next() && line!="endmanifest") {
        std::istringstream row(line); CatalogEntry e; std::string t,p,s,l,d,r,extra; float distance; int loop;
        if (!(row>>t>>e.id>>p>>e.path>>s>>e.set>>l>>loop>>d>>e.duration>>r>>distance)||
            t!="clip"||p!="path"||s!="set"||l!="looping"||d!="duration"||r!="rootMotionDistance"||
            row>>extra||!Token(e.set)||!Token(e.id)||!std::isfinite(e.duration)||e.duration<=0||
            !std::isfinite(distance)||distance<0||(loop!=0&&loop!=1)||!ids.insert(e.id).second) return false;
        const std::string prefix="lib_"+e.set+"_";
        if (e.id.compare(0,prefix.size(),prefix)||e.id.size()==prefix.size()||
            e.path!=std::string(ClipPrefix)+e.set+"/"+e.id.substr(prefix.size())+".cuberigclip") return false;
        e.looping=loop!=0; rows.push_back(std::move(e));
    }
    if (line!="endmanifest"||rows.empty()||next()) return false;
    dst=std::move(rows); return true;
}
inline const std::vector<CatalogEntry>& Catalog() {
    static const auto rows=[] { std::ifstream f(CatalogPath); std::vector<CatalogEntry> out; ReadCatalog(f,out); return out; }();
    return rows;
}
// The debug panel selects only a checked-in catalog entry; no filesystem path
// injection, gameplay trigger, root motion, equipment change or save writes.
struct Inspector { int selection=-1; bool playing=false; float seconds=0; std::string error; };
inline Inspector& Preview() { static Inspector value; return value; }
inline std::string DetailTarget(const std::string& body) {
    if(body.compare(0,sizeof(ClipPrefix)-1,ClipPrefix)==0) return body;
    // Legacy bow bodies retain their own clock and launch sockets. Their
    // anatomy was baked alongside them from the original matching GLB.
    constexpr char archer[] = "Res/Gameplay/CubeRig/Clips/archer/";
    if(body=="Res/Gameplay/CubeRig/Clips/ambient/victory.cuberigclip") return body;
    constexpr char suffix[] = ".cuberigclip";
    if (body.compare(0,sizeof(archer)-1,archer)==0 && body.size()>sizeof(archer)+sizeof(suffix)-2 &&
        body.compare(body.size()-sizeof(suffix)+1,sizeof(suffix)-1,suffix)==0 &&
        Token(body.substr(sizeof(archer)-1,body.size()-sizeof(archer)-sizeof(suffix)+2))) return body;
    static const auto links=[] {
        std::unordered_map<std::string,std::string> result;
        std::unordered_set<std::string> valid;
        for(const auto& row:Catalog()) valid.insert(row.path);
        std::ifstream in("Res/Gameplay/CubeRig/Library/legacy_detail_aliases.cuberigaliases");
        std::string tag,oldPath,newPath; int v=0;
        if (!(in>>tag>>v)||tag!="CUBERIG_ALIASES"||v!=1) return result;
        while(in>>tag && tag=="alias") {
            if (!(in>>oldPath>>newPath)||!valid.count(newPath)||!result.emplace(oldPath,newPath).second) {
                result.clear(); return result;
            }
        }
        if (tag!="endaliases"||in>>oldPath) result.clear();
        return result;
    }();
    auto it=links.find(body);
    return it==links.end()?std::string{}:it->second;
}
}
