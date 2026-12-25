// Build the exact FXC programs used by Crown City. Ship plain DXBC files
// so staging and installation use the existing *.cso path.
#include "../CrownWaterPrograms.h"
#include <filesystem>
#include <cstdio>
#pragma comment(lib,"d3dcompiler.lib")

namespace fs=std::filesystem;
using Microsoft::WRL::ComPtr;
using CrownWaterPrograms::Program;

static bool Bake(const Program& p,const fs::path& directory,unsigned& built) {
    CrownShader::Digest key,after;
    if(!p.Key(key))return false;
    const auto file=directory/p.Filename();
    const DWORD attr=GetFileAttributesW(file.c_str());
    if(attr!=INVALID_FILE_ATTRIBUTES && (attr&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)))return false;
    ComPtr<ID3DBlob> previous;
    if(SUCCEEDED(D3DReadFileToBlob(file.c_str(),&previous))&&Program::Matches(previous.Get(),key))return true;
    const auto start=GetTickCount64();
    ComPtr<ID3DBlob> shader,errors,package;
    const auto hr=D3DCompileFromFile(p.file,p.macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,
        p.entry,p.profile,p.flags,0,&shader,&errors);
    if(errors)std::fprintf(stderr,"%s\n",static_cast<const char*>(errors->GetBufferPointer()));
    if(FAILED(hr)||!p.Key(after)||after!=key)return false;
    if(FAILED(D3DSetBlobPart(shader->GetBufferPointer(),shader->GetBufferSize(),D3D_BLOB_PRIVATE_DATA,
                             0,key.data(),key.size(),&package))||!Program::Matches(package.Get(),key))return false;

    const auto tmp=file.wstring()+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(start)+L".tmp";
    if(FAILED(D3DWriteBlobToFile(package.Get(),tmp.c_str(),FALSE)))return false;
    if(!MoveFileExW(tmp.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING)){
        DeleteFileW(tmp.c_str());
        return false;
    }
    ++built;
    std::printf("[CrownBake] %s %llu ms\n",p.entry,GetTickCount64()-start);
    return true;
}

int wmain(int argc,wchar_t** argv)try {
    if(argc!=2)return 2;
    const auto out=fs::absolute(argv[1]).lexically_normal();
    if(out.root_name().wstring().size()!=2||!_wcsicmp(out.root_name().c_str(),L"C:")||
       _wcsicmp(out.root_name().c_str(),fs::current_path().root_name().c_str())||
       out==out.root_path()||!fs::is_directory(out))return 2;
    for(auto parent=out;;parent=parent.parent_path()){
        if(GetFileAttributesW(parent.c_str())&FILE_ATTRIBUTE_REPARSE_POINT)return 2;
        if(parent==parent.root_path())break;
    }
    unsigned built=0,total=0;
    const auto compile=[&](const Program& p){
        ++total;
        if(Bake(p,out,built))return true;
        std::fprintf(stderr,"[CrownBake] unable to stage %s\n",p.entry);
        return false;
    };
    for(auto name:CrownWaterPrograms::kernels)
        if(!compile(CrownWaterPrograms::Solver(name)))return 1;
    for(const auto& shader:CrownWaterPrograms::ground)
        if(!compile(shader))return 1;
    std::printf("[CrownBake] compiled=%u current=%u total=%u\n",built,total-built,total);
    return 0;
} catch(const std::exception& e){
    std::fprintf(stderr,"[CrownBake] %s\n",e.what());
    return 1;
}
