#pragma once
#include <d3dcompiler.h>
#include <string>
#include <wrl/client.h>
// Never read the ordinary installation's shaders for an isolated executable.
// Loaded only once per graphics device, never in per-frame simulation.
namespace LegionDevice {
inline bool LoadShader(const wchar_t* name,Microsoft::WRL::ComPtr<ID3DBlob>& blob){
    std::wstring path(32768,L'\0');
    const DWORD n=GetModuleFileNameW(nullptr,path.data(),static_cast<DWORD>(path.size()));
    if(!n || n>=path.size())return false;
    path.resize(n);
    const auto sep=path.find_last_of(L"\\/");
    if(sep==std::wstring::npos)return false;
    path.resize(sep+1);
    path+=name;
    return SUCCEEDED(D3DReadFileToBlob(path.c_str(),blob.ReleaseAndGetAddressOf())) && blob->GetBufferSize()>0;
}
}
