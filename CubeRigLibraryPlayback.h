#pragma once
#include "CubeRigAnimationRuntime.h"
#include "CubeRigLibraryCatalog.h"
#include "CubeRigLibraryDetail.h"

namespace CubeRigLibrary {
inline bool ReadMatchingDetail(const std::string& path,float duration,DetailClip& out) {
    constexpr char suffix[]=".cuberigclip";
    if (path.size()<=sizeof(suffix)-1 || path.compare(path.size()-sizeof(suffix)+1,sizeof(suffix)-1,suffix)) return false;
    std::ifstream f(path.substr(0,path.size()-sizeof(suffix)+1)+".cubedetail",std::ios::binary);
    return f&&ReadDetail(f,duration,out);
}
struct ClipPair {
    CubeRigAnimation::CubeRigClipV2Asset body;
    DetailClip detail;
    bool Load(const CatalogEntry& row) {
        ClipPair next; std::ifstream f(row.path); next.body.path=row.path;
        if (!f||!CubeRigAnimation::ReadCubeRigClipV2(next.body,f)||next.body.name!=row.id||
            std::abs(next.body.duration-row.duration)>0.0001f||next.body.looping!=row.looping||
            !ReadMatchingDetail(row.path,row.duration,next.detail)) return false;
        *this=std::move(next); return true;
    }
};
}
