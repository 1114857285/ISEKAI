// AI_NAV_CROWN_FXC. Test runs share compiled DXBC/DXIL, never a PSO or a GPU resource.
// No cache directory in an installation. A miss always invokes the original FXC path.
#pragma once
#include <d3dcompiler.h>
#include <bcrypt.h>
#include <wrl/client.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#pragma comment(lib, "bcrypt.lib")

namespace CrownShader {
using Microsoft::WRL::ComPtr;
using Digest = std::array<unsigned char,32>;

inline bool Hash(void* bytes,size_t size,Digest& result) {
    return size<=MAXDWORD && BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,
        static_cast<PUCHAR>(bytes),static_cast<ULONG>(size),result.data(),static_cast<ULONG>(result.size()))==0;
}

// Tools/Start-CrownCity.ps1 uses Get-IsekaiProjectTemp. Verify the actual location
// in the child too. Never use a system temp directory or follow a redirected parent.
inline std::wstring Directory() {
    wchar_t flag[2],temp[MAX_PATH],path[MAX_PATH];
    if (GetEnvironmentVariableW(L"DX12_TEST_BUILD",flag,2)!=1 || flag[0]!=L'1') return {};
    const DWORD n=GetFullPathNameW(L".codex-work\\temp\\test",MAX_PATH,path,nullptr);
    if (n<4 || n>=MAX_PATH-80 || path[1]!=L':' || path[0]==L'C' || path[0]==L'c') return {};
    // PIX hands its captures over in the system's temp folder, so the game
    // must keep that one there. Tools/Capture-CrownPix.ps1 says so.
    if (!GetEnvironmentVariableW(L"DX12_CROWN_CACHE_HERE",nullptr,0) &&
        (GetEnvironmentVariableW(L"TEMP",temp,MAX_PATH)!=n || _wcsicmp(temp,path))) return {};
    for (DWORD k=3;k<=n;++k) {
        if (path[k]!=L'\\' && k!=n) continue;
        const DWORD a=GetFileAttributesW(std::wstring(path,k).c_str());
        if ((a & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))!=FILE_ATTRIBUTE_DIRECTORY) return {};
    }
    const auto out=std::wstring(path)+L"\\crown-fxc";
    if (!CreateDirectoryW(out.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) return {};
    const DWORD attrs=GetFileAttributesW(out.c_str());
    if ((attrs & (FILE_ATTRIBUTE_DIRECTORY|FILE_ATTRIBUTE_REPARSE_POINT))!=FILE_ATTRIBUTE_DIRECTORY) return {};
    return out+L"\\";
}

inline bool AppendCompiler(std::string& data,HMODULE compiler) {
    wchar_t dll[MAX_PATH];
    WIN32_FILE_ATTRIBUTE_DATA info{};
    const DWORD n=compiler ? GetModuleFileNameW(compiler,dll,MAX_PATH) : 0;
    if (!n || n>=MAX_PATH || !GetFileAttributesExW(dll,GetFileExInfoStandard,&info)) return false;
    data.append(reinterpret_cast<const char*>(dll),sizeof(wchar_t)*(n+1));
    data.append(reinterpret_cast<const char*>(&info.ftLastWriteTime),sizeof(FILETIME));
    return true;
}

// FXC expands the main filename to an absolute path on #line directives.
// Only canonicalize that field, never tokens, included names, or __FILE__
// values in the shader. Relocating a build must not change the package key.
inline void AppendPackageSource(std::string& data,std::string_view source,const char* name) {
    constexpr std::string_view prefix="#line 1 \"";
    const auto end=source.find('"',prefix.size());
    if(source.substr(0,prefix.size())==prefix && end!=source.npos) {
        const auto mainFile=source.substr(prefix.size()-1,end-prefix.size()+2);
        size_t start=0;
        for(size_t line=0;line!=source.npos;line=source.find("\n#line ",line+1)) {
            const auto number=line+(line?7u:6u);
            const auto sep=source.find_first_not_of("0123456789",number);
            if(sep==source.npos||sep==number||source[sep]!=' '||source.substr(sep+1,mainFile.size())!=mainFile)continue;
            data.append(source.substr(start,sep+2-start));
            data.append(name);
            start=sep+mainFile.size();
        }
        source.remove_prefix(start);
    }
    data.append(source);
}

// All file, profile and entry names here are ASCII constants in the FXC callers.
// Preprocess with the very same macros, initial path and include handler as FXC.
// Includes can be outside Res, in particular CPU/HLSL shared physics headers.
inline bool Inputs(const wchar_t* file,const D3D_SHADER_MACRO* macros,const char* entry,
                   const char* profile,UINT flags,Digest& key,bool packaged=false) {
    ComPtr<ID3DBlob> source,expanded;
    if (FAILED(D3DReadFileToBlob(file,&source))) return false;
    char name[MAX_PATH];
    if (!WideCharToMultiByte(CP_UTF8,0,file,-1,name,MAX_PATH,nullptr,nullptr) ||
        FAILED(D3DPreprocess(source->GetBufferPointer(),source->GetBufferSize(),name,macros,
                            D3D_COMPILE_STANDARD_FILE_INCLUDE,&expanded,nullptr))) return false;
    // A shipped DXBC is portable. The local development cache additionally
    // tracks the exact compiler installed on this machine.
    std::string data(packaged ? "CrownPackage1" : "CrownFXC1");
    if (!packaged && !AppendCompiler(data,GetModuleHandleW(D3DCOMPILER_DLL_W))) return false;
    auto add=[&](const char* s) { data.append(s,std::strlen(s)+1); };
    data.append(reinterpret_cast<const char*>(&flags),sizeof(flags));
    add(name); add(entry); add(profile);
    for (auto p=macros;p && p->Name;++p) { add(p->Name); add(p->Definition ? p->Definition : ""); }
    data.push_back('\0');
    const std::string_view hlsl(static_cast<const char*>(expanded->GetBufferPointer()),expanded->GetBufferSize());
    if (packaged) AppendPackageSource(data,hlsl,name);
    else data.append(hlsl);
    return Hash(data.data(),data.size(),key);
}

struct Header {
    Digest inputs,payload;
    DWORD bytes,warnings;
};
constexpr DWORD maxBytes=4u<<20;

inline bool Read(const std::wstring& path,const Digest& key,ID3DBlob** code,ID3DBlob** messages) {
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&a) ||
        (a.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY)) ||
        a.nFileSizeHigh || a.nFileSizeLow<=sizeof(Header) || a.nFileSizeLow>maxBytes) return false;
    ComPtr<ID3DBlob> record,result,diagnostics;
    if (FAILED(D3DReadFileToBlob(path.c_str(),&record)) || record->GetBufferSize()!=a.nFileSizeLow) return false;
    Header h;
    auto p=static_cast<unsigned char*>(record->GetBufferPointer());
    std::memcpy(&h,p,sizeof(h)); p+=sizeof(h);
    Digest sum;
    if (h.inputs!=key || h.bytes<32 || sizeof(h)+h.bytes+h.warnings!=record->GetBufferSize() ||
        std::memcmp(p,"DXBC",4) || !Hash(p,h.bytes+h.warnings,sum) || sum!=h.payload ||
        FAILED(D3DCreateBlob(h.bytes,&result))) return false;
    std::memcpy(result->GetBufferPointer(),p,h.bytes);
    if (h.warnings) {
        if (p[h.bytes+h.warnings-1]!=0 || FAILED(D3DCreateBlob(h.warnings,&diagnostics))) return false;
        std::memcpy(diagnostics->GetBufferPointer(),p+h.bytes,h.warnings);
    }
    *code=result.Detach();
    *messages=diagnostics.Detach();
    return true;
}

template<class Blob> // ID3DBlob from FXC or IDxcBlob from DXC
inline void Write(const std::wstring& path,const Digest& key,Blob* code,ID3DBlob* messages) {
    const size_t n=code->GetBufferSize(),m=messages ? messages->GetBufferSize() : 0;
    if (sizeof(Header)+n+m>maxBytes) return;
    std::string data(static_cast<const char*>(code->GetBufferPointer()),n);
    if (m) data.append(static_cast<const char*>(messages->GetBufferPointer()),m);
    Header h{key,{},static_cast<DWORD>(n),static_cast<DWORD>(m)};
    if (!Hash(data.data(),data.size(),h.payload)) return;
    const auto tmp=path+L"."+std::to_wstring(GetCurrentProcessId())+L"."+std::to_wstring(GetCurrentThreadId());
    const auto f=CreateFileW(tmp.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (f==INVALID_HANDLE_VALUE) return;
    DWORD written{};
    const bool ok=WriteFile(f,&h,sizeof(h),&written,nullptr) && written==sizeof(h) &&
        WriteFile(f,data.data(),h.bytes+h.warnings,&written,nullptr) && written==data.size();
    CloseHandle(f);
    if (!ok || !MoveFileExW(tmp.c_str(),path.c_str(),MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp.c_str());
}

// Milliseconds since the process began, on every line that shows what the
// start of a session is made of.
inline double Uptime() {
    static const long long born=[]{
        FILETIME a{},b{},c{},d{};
        GetProcessTimes(GetCurrentProcess(),&a,&b,&c,&d);
        return static_cast<long long>(a.dwHighDateTime)<<32|a.dwLowDateTime;
    }();
    FILETIME t;GetSystemTimePreciseAsFileTime(&t);
    return ((static_cast<long long>(t.dwHighDateTime)<<32|t.dwLowDateTime)-born)*1.e-4;
}
inline void Boot(const char* stage) {
    static double last=0;
    static const bool on=GetEnvironmentVariableW(L"DX12_TEST_BUILD",nullptr,0)>0;
    if (!on) return;
    const double now=Uptime();
    std::printf("[Boot] %-12s %6.0f ms, at %6.0f\n",stage,now-last,now);
    last=now;
}

// AI_NAV_CROWN_FXC_VERSIONS. The digest is part of the name, so a shader that
// is changed and changed back is there already. Four of each are kept.
inline std::wstring Family(const wchar_t* file,const char* entry,const char* profile) {
    std::wstring stem(file);
    stem=stem.substr(stem.find_last_of(L"/\\")+1);
    stem=stem.substr(0,stem.find(L'.'));
    const auto id=std::string(entry)+"."+profile;
    return stem+L"."+std::wstring(id.begin(),id.end())+L".";
}
inline std::wstring Version(const Digest& key) {
    wchar_t name[24];
    swprintf_s(name,L"%02x%02x%02x%02x%02x%02x%02x%02x.bin",key[0],key[1],key[2],key[3],key[4],key[5],key[6],key[7]);
    return name;
}
inline void Prune(const std::wstring& dir,const std::wstring& family,size_t keep) {
    WIN32_FIND_DATAW f;
    const auto h=FindFirstFileW((dir+family+L"????????????????.bin").c_str(),&f);
    if (h==INVALID_HANDLE_VALUE) return;
    std::vector<std::pair<unsigned long long,std::wstring>> all;
    do all.emplace_back(static_cast<unsigned long long>(f.ftLastWriteTime.dwHighDateTime)<<32|f.ftLastWriteTime.dwLowDateTime,f.cFileName);
    while (FindNextFileW(h,&f));
    FindClose(h);
    std::sort(all.rbegin(),all.rend());
    for (size_t i=keep;i<all.size();++i) DeleteFileW((dir+all[i].second).c_str());
}

// One program, by everything that FXC is given except the text of the files.
struct Request {
    std::wstring file;
    std::vector<std::pair<std::string,std::string>> macros;
    std::string entry,profile;
    UINT flags=0;

    std::string Line() const {
        std::string s;
        for (const wchar_t c:file) s+=static_cast<char>(c); // ASCII, as everywhere here
        s+='|'+entry+'|'+profile+'|'+std::to_string(flags);
        for (auto& m:macros) s+='|'+m.first+'='+m.second;
        return s;
    }
    static bool Parse(const std::string& line,Request& r) {
        std::vector<std::string> part;
        for (size_t a=0;a<=line.size();) {
            const auto b=std::min(line.find('|',a),line.size());
            part.push_back(line.substr(a,b-a));a=b+1;
        }
        if (part.size()<4 || part[0].compare(0,4,"Res/") || part[0].find("..")!=std::string::npos) return false;
        r.file.assign(part[0].begin(),part[0].end());
        r.entry=part[1];r.profile=part[2];r.flags=std::strtoul(part[3].c_str(),nullptr,10);
        for (size_t i=4;i<part.size();++i) {
            const auto eq=part[i].find('=');
            if (eq==std::string::npos) return false;
            r.macros.emplace_back(part[i].substr(0,eq),part[i].substr(eq+1));
        }
        return true;
    }
};

struct Built {
    HRESULT hr=E_FAIL;
    ComPtr<ID3DBlob> code,messages;
    bool cached=false;
    double ms=0;
};

inline Built Build(const std::wstring& dir,const Request& r) {
    Built out;
    const double start=Uptime();
    std::vector<D3D_SHADER_MACRO> macros;
    for (auto& m:r.macros) macros.push_back({m.first.c_str(),m.second.c_str()});
    macros.push_back({nullptr,nullptr});
    const D3D_SHADER_MACRO* defines=r.macros.empty()?nullptr:macros.data();
    Digest key,after;
    const bool keyed=!dir.empty() && Inputs(r.file.c_str(),defines,r.entry.c_str(),r.profile.c_str(),r.flags,key);
    const auto family=Family(r.file.c_str(),r.entry.c_str(),r.profile.c_str());
    if (keyed) {
        const auto old=r.entry+"."+r.profile; // one file per entry, up to 2026-12-23
        if (Read(dir+family+Version(key),key,&out.code,&out.messages) ||
            Read(dir+std::wstring(old.begin(),old.end())+L".bin",key,&out.code,&out.messages)) {
            out.hr=S_OK;out.cached=true;out.ms=Uptime()-start;
            return out;
        }
    }
    out.hr=D3DCompileFromFile(r.file.c_str(),defines,D3D_COMPILE_STANDARD_FILE_INCLUDE,r.entry.c_str(),r.profile.c_str(),
                              r.flags,0,&out.code,&out.messages);
    // A file may have changed during a long optimization pass. Never publish
    // a new result under a stale input signature.
    if (SUCCEEDED(out.hr) && keyed &&
        Inputs(r.file.c_str(),defines,r.entry.c_str(),r.profile.c_str(),r.flags,after) && key==after) {
        Write(dir+family+Version(key),key,out.code.Get(),out.messages.Get());
        Prune(dir,family,4);
    }
    out.ms=Uptime()-start;
    return out;
}

// AI_NAV_CROWN_FXC_AHEAD. What the last session asked for is read, or built,
// on all cores from the first moment on. When its turn comes it is there. Only
// a hint: whatever is not in the list goes the ordinary way, and a result is
// only used under the digest of the present sources.
class Ahead {
    struct Job {Request request;Built built;int state=0;}; // 0 waits, 1 runs, 2 done
    std::wstring dir_;
    std::mutex lock_;
    std::condition_variable done_;
    std::map<std::string,std::shared_ptr<Job>> jobs_;
    std::deque<std::shared_ptr<Job>> queue_;
    std::vector<std::string> asked_;
    std::string before_;
    bool started_=false,stop_=false;

    std::wstring ListPath() const {return dir_+L"programs.txt";}
    void Work() {
        for (;;) {
            std::shared_ptr<Job> job;
            {
                std::lock_guard<std::mutex> hold(lock_);
                if (stop_ || queue_.empty()) return;
                job=queue_.front();queue_.pop_front();
                if (job->state) continue;
                job->state=1;
            }
            auto built=Build(dir_,job->request);
            {
                std::lock_guard<std::mutex> hold(lock_);
                job->built=std::move(built);job->state=2;
            }
            done_.notify_all();
        }
    }
public:
    // Never destroyed: a worker may still be busy when the process ends.
    static Ahead& Get() {static Ahead& ahead=*new Ahead;return ahead;}
    void Start() {
        dir_=Directory();
        if (dir_.empty() || started_) return;
        started_=true;
        FILE* f=nullptr;
        if (_wfopen_s(&f,ListPath().c_str(),L"rb") || !f) return;
        char part[4096];
        while (const auto n=std::fread(part,1,sizeof(part),f)) before_.append(part,n);
        std::fclose(f);
        for (size_t a=0;a<before_.size();) {
            const auto b=std::min(before_.find('\n',a),before_.size());
            auto job=std::make_shared<Job>();
            const auto line=before_.substr(a,b-a);a=b+1;
            if (line.empty() || !Request::Parse(line,job->request) || !jobs_.emplace(line,job).second) continue;
            queue_.push_back(job);
        }
        // One core stays free for the start itself, and FXC takes up to half a
        // gigabyte for the large programs.
        const auto cores=std::max(2u,std::thread::hardware_concurrency());
        const auto count=std::min<size_t>({cores-1u,10u,queue_.size()});
        for (size_t i=0;i<count;++i) std::thread([this]{Work();}).detach();
    }
    bool Take(const Request& r,Built& out) {
        if (dir_.empty()) return false;
        const auto line=r.Line();
        std::unique_lock<std::mutex> hold(lock_);
        if (std::find(asked_.begin(),asked_.end(),line)==asked_.end()) asked_.push_back(line);
        const auto found=jobs_.find(line);
        if (found==jobs_.end()) return false;
        auto job=found->second;
        if (!job->state) {job->state=2;jobs_.erase(found);return false;} // not begun: the caller does it at once
        done_.wait(hold,[&]{return job->state==2;});
        out=job->built;
        return true;
    }
    // Everything has been asked for. Write the list for the next session.
    void Finish() {
        std::lock_guard<std::mutex> hold(lock_);
        stop_=true;
        jobs_.clear();queue_.clear();
        if (dir_.empty() || asked_.empty()) return;
        std::string text;
        for (auto& line:asked_) text+=line+'\n';
        if (text==before_) return;
        FILE* f=nullptr;
        if (_wfopen_s(&f,ListPath().c_str(),L"wb") || !f) return;
        std::fwrite(text.data(),1,text.size(),f);
        std::fclose(f);
        before_=text;
    }
};

inline HRESULT Compile(const wchar_t* file,const D3D_SHADER_MACRO* macros,const char* entry,const char* profile,
                       UINT flags,ID3DBlob** code,ID3DBlob** messages) {
    const auto dir=Directory();
    if (dir.empty())
        return D3DCompileFromFile(file,macros,D3D_COMPILE_STANDARD_FILE_INCLUDE,entry,profile,flags,0,code,messages);
    Request r;
    r.file=file;r.entry=entry;r.profile=profile;r.flags=flags;
    for (auto p=macros;p && p->Name;++p) r.macros.emplace_back(p->Name,p->Definition ? p->Definition : "");
    const double start=Uptime();
    Built built;
    const bool ahead=Ahead::Get().Take(r,built);
    if (!ahead) built=Build(dir,r);
    *code=built.code.Detach();
    if (messages) *messages=built.messages.Detach();
    std::printf("[CrownFXC] %s %s %.0f ms, waited %.0f%s\n",entry,built.cached?"cached":"compiled",built.ms,Uptime()-start,ahead?" (ahead)":"");
    return built.hr;
}
} // namespace CrownShader
