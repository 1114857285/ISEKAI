#pragma once

// Explicit producer-side, bounded text persistence. Journal::Record never does
// IO. References are evidence locators, not substitutes for the original value.
// Reset expires live read authority but deliberately leaves archived bytes.
#include "AiDataChangeJournal.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <system_error>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#else
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace AiDataTextEvidenceDetail {
// SHA-256, FIPS 180-4 sections 4.1.2, 4.2.2, 5 and 6.2. No third-party code
// or external crypto dependency. Passing known vectors is not NIST validation.
class Sha256State {
public:
    void Update(const unsigned char* bytes, size_t size) {
        if (size > (std::numeric_limits<uint64_t>::max() / 8) - mBytes) {
            mValid = false; return;
        }
        mBytes += static_cast<uint64_t>(size);
        while (size) {
            const size_t chunk = (std::min)(size, mBlock.size() - mUsed);
            std::memcpy(mBlock.data() + mUsed, bytes, chunk);
            mUsed += chunk; bytes += chunk; size -= chunk;
            if (mUsed == mBlock.size()) { Transform(mBlock.data()); mUsed = 0; }
        }
    }
    std::string Finish() {
        if (!mValid) return {};
        const uint64_t bits = mBytes * 8;
        mBlock[mUsed++] = 0x80;
        if (mUsed > 56) {
            std::fill(mBlock.begin() + mUsed, mBlock.end(), static_cast<unsigned char>(0));
            Transform(mBlock.data()); mUsed = 0;
        }
        std::fill(mBlock.begin() + mUsed, mBlock.begin() + 56, static_cast<unsigned char>(0));
        for (size_t i = 0; i < 8; ++i)
            mBlock[63 - i] = static_cast<unsigned char>(bits >> (i * 8));
        Transform(mBlock.data());
        static const char hex[] = "0123456789abcdef";
        std::string digest; digest.reserve(64);
        for (uint32_t word : mHash)
            for (int shift = 28; shift >= 0; shift -= 4)
                digest += hex[(word >> shift) & 15];
        return digest;
    }
private:
    static uint32_t Rotate(uint32_t x, unsigned int n) { return (x >> n) | (x << (32 - n)); }
    void Transform(const unsigned char* block) {
        static constexpr uint32_t k[64] = {
            0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
            0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
            0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
            0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
            0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
            0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
            0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
            0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2 };
        uint32_t w[64] = {};
        for (size_t i = 0; i < 16; ++i)
            w[i] = (uint32_t(block[i*4]) << 24) | (uint32_t(block[i*4+1]) << 16)
                | (uint32_t(block[i*4+2]) << 8) | uint32_t(block[i*4+3]);
        for (size_t i = 16; i < 64; ++i) {
            const uint32_t s0 = Rotate(w[i-15],7) ^ Rotate(w[i-15],18) ^ (w[i-15] >> 3);
            const uint32_t s1 = Rotate(w[i-2],17) ^ Rotate(w[i-2],19) ^ (w[i-2] >> 10);
            w[i] = w[i-16] + s0 + w[i-7] + s1;
        }
        uint32_t a=mHash[0],b=mHash[1],c=mHash[2],d=mHash[3];
        uint32_t e=mHash[4],f=mHash[5],g=mHash[6],h=mHash[7];
        for (size_t i = 0; i < 64; ++i) {
            const uint32_t s1=Rotate(e,6)^Rotate(e,11)^Rotate(e,25);
            const uint32_t t1=h+s1+((e&f)^((~e)&g))+k[i]+w[i];
            const uint32_t s0=Rotate(a,2)^Rotate(a,13)^Rotate(a,22);
            const uint32_t t2=s0+((a&b)^(a&c)^(b&c));
            h=g; g=f; f=e; e=d+t1; d=c; c=b; b=a; a=t1+t2;
        }
        mHash[0]+=a; mHash[1]+=b; mHash[2]+=c; mHash[3]+=d;
        mHash[4]+=e; mHash[5]+=f; mHash[6]+=g; mHash[7]+=h;
    }
    std::array<uint32_t,8> mHash={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,
        0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::array<unsigned char,64> mBlock={};
    uint64_t mBytes=0;
    size_t mUsed=0;
    bool mValid=true;
};
inline std::string Sha256(const std::string& text) {
    Sha256State hash;
    hash.Update(reinterpret_cast<const unsigned char*>(text.data()),text.size());
    return hash.Finish();
}
inline std::string Hex(uint64_t value) {
    static const char hex[]="0123456789abcdef";
    std::string result(16,'0');
    for (size_t i=0;i<16;++i) result[15-i]=hex[(value>>(i*4))&15];
    return result;
}
inline std::string ReferenceJson(const AiDataTextReference& ref) {
    return ref.ToJson();
}
inline bool SameReference(const AiDataTextReference& a,const AiDataTextReference& b) {
    return a.id==b.id && a.sha256==b.sha256 && a.bytes==b.bytes
        && a.sessionId==b.sessionId && a.requestId==b.requestId;
}

#ifdef _WIN32
inline std::wstring NativePath(const std::filesystem::path& path) {
    auto preferred=path;
    const auto value=preferred.make_preferred().native();
    return value.rfind(L"\\\\?\\",0)==0 ? value : L"\\\\?\\"+value;
}
class NativeFile {
public:
    HANDLE handle=INVALID_HANDLE_VALUE;
    ~NativeFile() { if(handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
    NativeFile()=default;
    NativeFile(const NativeFile&)=delete;
    NativeFile& operator=(const NativeFile&)=delete;
};
#else
class NativeFile {
public:
    int handle=-1;
    ~NativeFile() { if(handle>=0) close(handle); }
    NativeFile()=default;
    NativeFile(const NativeFile&)=delete;
    NativeFile& operator=(const NativeFile&)=delete;
};
#endif

// Hold the whole existing directory chain during IO. On Windows withholding
// FILE_SHARE_DELETE prevents replacement; OPEN_REPARSE_POINT rejects links at
// each level. POSIX opens each component relative to the previous O_NOFOLLOW fd.
class SafeDirectory {
public:
    ~SafeDirectory() {
#ifdef _WIN32
        for (auto handle:mHandles) CloseHandle(handle);
#else
        for (auto handle:mHandles) close(handle);
#endif
    }
    SafeDirectory()=default;
    SafeDirectory(const SafeDirectory&)=delete;
    bool Open(const std::filesystem::path& input,bool create,std::string& reason) {
        if(!input.is_absolute() || input.native().size()>4096) {
            reason="archive_root_invalid"; return false;
        }
        const auto path=input.lexically_normal();
        if(path.empty() || path==path.root_path()) { reason="archive_root_invalid"; return false; }
        size_t count=0;
        for(const auto& part:path.relative_path()) {
            if(part==".." || part=="." || ++count>64) { reason="archive_root_invalid"; return false; }
        }
#ifdef _WIN32
        if(path.root_name().native().size()!=2 || path.root_name().native()[1]!=L':') {
            reason="archive_root_unsupported"; return false;
        }
        auto current=path.root_path();
        if(!OpenOne(current,false,reason)) return false;
        for(const auto& part:path.relative_path()) {
            current/=part;
            if(!OpenOne(current,create,reason)) return false;
        }
#else
        int fd=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
        if(fd<0) { reason="archive_root_open_failed"; return false; }
        mHandles.push_back(fd);
        for(const auto& part:path.relative_path()) {
            if(create && mkdirat(mHandles.back(),part.c_str(),0700)!=0 && errno!=EEXIST) {
                reason="archive_root_create_failed"; return false;
            }
            fd=openat(mHandles.back(),part.c_str(),O_RDONLY|O_DIRECTORY|O_CLOEXEC|O_NOFOLLOW);
            if(fd<0) { reason="archive_root_unsafe_or_missing"; return false; }
            mHandles.push_back(fd);
        }
#endif
        mPath=path;
        return true;
    }
    bool CreateSessionDirectory(const std::string& name,std::string& reason) const {
#ifdef _WIN32
        if(!::CreateDirectoryW(NativePath(mPath/name).c_str(),nullptr)) {
            reason=GetLastError()==ERROR_ALREADY_EXISTS ? "archive_session_collision" : "archive_session_create_failed";
            return false;
        }
#else
        if(mkdirat(mHandles.back(),name.c_str(),0700)!=0) {
            reason=errno==EEXIST ? "archive_session_collision" : "archive_session_create_failed";
            return false;
        }
#endif
        return true;
    }
    bool OpenFile(const std::string& name,bool create,NativeFile& file,std::string& reason) const {
#ifdef _WIN32
        file.handle=CreateFileW(NativePath(mPath/name).c_str(),create?GENERIC_WRITE:GENERIC_READ,
            FILE_SHARE_READ,nullptr,create?CREATE_NEW:OPEN_EXISTING,
            FILE_ATTRIBUTE_NORMAL|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(file.handle==INVALID_HANDLE_VALUE) {
            const DWORD error=GetLastError();
            reason=(error==ERROR_FILE_NOT_FOUND || error==ERROR_PATH_NOT_FOUND)
                ? "evidence_missing" : "evidence_open_failed";
            return false;
        }
        BY_HANDLE_FILE_INFORMATION info={};
        if(!GetFileInformationByHandle(file.handle,&info)
            || (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY))
            || info.nNumberOfLinks!=1) { reason="evidence_unsafe_file"; return false; }
#else
        file.handle=openat(mHandles.back(),name.c_str(),O_CLOEXEC|O_NOFOLLOW
            |(create?(O_WRONLY|O_CREAT|O_EXCL):O_RDONLY),0600);
        if(file.handle<0) { reason=errno==ENOENT?"evidence_missing":"evidence_open_failed"; return false; }
        struct stat info={};
        if(fstat(file.handle,&info)!=0 || !S_ISREG(info.st_mode) || info.st_nlink!=1) {
            reason="evidence_unsafe_file"; return false;
        }
#endif
        return true;
    }
private:
#ifdef _WIN32
    bool OpenOne(const std::filesystem::path& path,bool create,std::string& reason) {
        if(create && !::CreateDirectoryW(NativePath(path).c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS) {
            reason="archive_root_create_failed"; return false;
        }
        HANDLE handle=CreateFileW(NativePath(path).c_str(),FILE_READ_ATTRIBUTES,
            FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_EXISTING,
            FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr);
        if(handle==INVALID_HANDLE_VALUE) { reason="archive_root_open_failed"; return false; }
        BY_HANDLE_FILE_INFORMATION info={};
        if(!GetFileInformationByHandle(handle,&info) || !(info.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY)
            || (info.dwFileAttributes&FILE_ATTRIBUTE_REPARSE_POINT)) {
            CloseHandle(handle); reason="archive_root_unsafe"; return false;
        }
        mHandles.push_back(handle); return true;
    }
    std::vector<HANDLE> mHandles;
#else
    std::vector<int> mHandles;
#endif
    std::filesystem::path mPath;
};

inline bool FileSize(const NativeFile& file,uint64_t& bytes) {
#ifdef _WIN32
    LARGE_INTEGER size={};
    if(!GetFileSizeEx(file.handle,&size) || size.QuadPart<0) return false;
    bytes=static_cast<uint64_t>(size.QuadPart); return true;
#else
    struct stat info={};
    if(fstat(file.handle,&info)!=0 || info.st_size<0) return false;
    bytes=static_cast<uint64_t>(info.st_size); return true;
#endif
}
inline bool WriteText(const NativeFile& file,const std::string& body) {
    size_t written=0;
    while(written<body.size()) {
#ifdef _WIN32
        DWORD count=0;
        const DWORD chunk=static_cast<DWORD>((std::min)(body.size()-written,size_t(64*1024)));
        if(!WriteFile(file.handle,body.data()+written,chunk,&count,nullptr) || count==0) return false;
#else
        const auto count=write(file.handle,body.data()+written,body.size()-written);
        if(count<0 && errno==EINTR) continue;
        if(count<=0) return false;
#endif
        written+=static_cast<size_t>(count);
    }
#ifdef _WIN32
    return FlushFileBuffers(file.handle)!=FALSE;
#else
    return fsync(file.handle)==0;
#endif
}
inline bool ReadText(const NativeFile& file,std::string& body) {
    size_t readBytes=0;
    while(readBytes<body.size()) {
#ifdef _WIN32
        DWORD count=0;
        const DWORD chunk=static_cast<DWORD>((std::min)(body.size()-readBytes,size_t(64*1024)));
        if(!ReadFile(file.handle,&body[readBytes],chunk,&count,nullptr) || count==0) return false;
#else
        const auto count=read(file.handle,&body[readBytes],body.size()-readBytes);
        if(count<0 && errno==EINTR) continue;
        if(count<=0) return false;
#endif
        readBytes+=static_cast<size_t>(count);
    }
    return true;
}
}

struct AiDataTextEvidenceConfig {
    size_t maxTextBytes=256*1024;
    size_t maxTotalBytes=8*1024*1024;
    size_t maxEntries=256;
};
struct AiDataTextCaptureResult {
    bool available=false;
    AiDataTextReference reference;
    std::string reason;
};
struct AiDataTextReadResult {
    std::string status="unavailable";
    std::string reason;
    AiDataTextReference reference;
    std::string text;
    std::string ToJson() const {
        using AiDataChangeJson::Quote;
        return "{\"schema\":\"ai.native.text_evidence_read.v1\",\"status\":"+Quote(status)
            +",\"reason\":"+Quote(reason)+",\"reference\":"
            +AiDataTextEvidenceDetail::ReferenceJson(reference)+",\"text\":"+Quote(text)+"}";
    }
};

class AiDataTextEvidenceStore {
public:
    static constexpr size_t HardMaxTextBytes=256*1024;
    static constexpr size_t HardMaxTotalBytes=8*1024*1024;
    static constexpr size_t HardMaxEntries=256;
    AiDataTextEvidenceStore()=default;
    AiDataTextEvidenceStore(const AiDataTextEvidenceStore&)=delete;
    AiDataTextEvidenceStore& operator=(const AiDataTextEvidenceStore&)=delete;

    bool Configure(const std::filesystem::path& archiveRoot,uint64_t sessionId,
        const AiDataTextEvidenceConfig& config={}) {
        std::lock_guard<std::mutex> lock(mMutex);
        mConfigured=false; mEntries.clear(); mTotalBytes=0; mNamespace.clear();
        if(!sessionId || !config.maxTextBytes || config.maxTextBytes>HardMaxTextBytes
            || !config.maxTotalBytes || config.maxTotalBytes>HardMaxTotalBytes
            || !config.maxEntries || config.maxEntries>HardMaxEntries) {
            mUnavailableReason="evidence_config_invalid"; return false;
        }
        AiDataTextEvidenceDetail::SafeDirectory root;
        if(!root.Open(archiveRoot,true,mUnavailableReason)) return false;
        static std::atomic<uint64_t> serial{0};
        for(size_t attempt=0;attempt<16;++attempt) {
            const auto ticks=std::chrono::high_resolution_clock::now().time_since_epoch().count();
            mNamespace=AiDataTextEvidenceDetail::Hex(static_cast<uint64_t>(ticks))
                +AiDataTextEvidenceDetail::Hex(serial.fetch_add(1,std::memory_order_relaxed)+1);
            const std::string directory="session-"+std::to_string(sessionId)+"-"+mNamespace;
            if(root.CreateSessionDirectory(directory,mUnavailableReason)) {
                mDirectory=archiveRoot.lexically_normal()/directory;
                AiDataTextEvidenceDetail::SafeDirectory check;
                if(!check.Open(mDirectory,false,mUnavailableReason)) return false;
                mSessionId=sessionId; mConfig=config; mNextEntry=1;
                mConfigured=true; mUnavailableReason.clear(); return true;
            }
            if(mUnavailableReason!="archive_session_collision") return false;
        }
        return false;
    }
    void Reset() {
        std::lock_guard<std::mutex> lock(mMutex);
        mConfigured=false; mUnavailableReason="archive_session_expired";
        // Keep the bounded catalog for expired-reference diagnostics; no delete.
    }
    AiDataTextCaptureResult Capture(const std::string& body,const std::string& requestId) {
        std::lock_guard<std::mutex> lock(mMutex);
        AiDataTextCaptureResult result;
        if(!mConfigured) { result.reason=mUnavailableReason; return result; }
        if(body.size()>mConfig.maxTextBytes) { result.reason="text_size_limit"; return result; }
        if(requestId.size()>128) { result.reason="request_id_limit"; return result; }
        if(!AiDataChangeJson::ValidUtf8(requestId)) { result.reason="invalid_utf8_request_id"; return result; }
        if(!AiDataChangeJson::ValidUtf8(body)) { result.reason="invalid_utf8_body"; return result; }
        const auto sha=AiDataTextEvidenceDetail::Sha256(body);
        for(const auto& entry:mEntries) {
            if(entry.reference.requestId==requestId && entry.reference.sha256==sha && entry.reference.bytes==body.size()) {
                const auto prior=ReadUnlocked(entry.reference.id,mConfig.maxTextBytes,nullptr);
                if(prior.status!="available") { result.reason=prior.reason; return result; }
                if(prior.text!=body) { result.reason="evidence_digest_collision"; return result; }
                result.available=true; result.reference=entry.reference; result.reason="reused"; return result;
            }
        }
        if(mEntries.size()>=mConfig.maxEntries) { result.reason="text_entry_limit"; return result; }
        if(body.size()>mConfig.maxTotalBytes-mTotalBytes) { result.reason="text_total_budget"; return result; }
        AiDataTextEvidenceDetail::SafeDirectory directory;
        if(!directory.Open(mDirectory,false,result.reason)) return result;
        AiDataTextReference reference;
        reference.id="text-"+mNamespace+"-"+AiDataTextEvidenceDetail::Hex(mNextEntry++);
        reference.sha256=sha; reference.bytes=body.size(); reference.sessionId=mSessionId; reference.requestId=requestId;
        // Charge attempts that reach IO, including partial failures. They cannot
        // bypass the disk budget by repeatedly retrying a failed capture.
        mTotalBytes+=body.size();
        mEntries.push_back({reference,false});
        auto& entry=mEntries.back();
        AiDataTextEvidenceDetail::NativeFile file;
        if(!directory.OpenFile(reference.id+".txt",true,file,result.reason)) return result;
        if(!AiDataTextEvidenceDetail::WriteText(file,body)) { result.reason="evidence_write_failed"; return result; }
        uint64_t actual=0;
        if(!AiDataTextEvidenceDetail::FileSize(file,actual) || actual!=reference.bytes) {
            result.reason="evidence_write_length_mismatch"; return result;
        }
        entry.complete=true;
        result.available=true; result.reference=reference; result.reason="captured"; return result;
    }
    AiDataTextReadResult Read(const std::string& evidenceId,size_t maxBytes=HardMaxTextBytes) const {
        std::lock_guard<std::mutex> lock(mMutex);
        return ReadUnlocked(evidenceId,maxBytes,nullptr);
    }
    AiDataTextReadResult Read(const AiDataTextReference& reference,size_t maxBytes=HardMaxTextBytes) const {
        std::lock_guard<std::mutex> lock(mMutex);
        return ReadUnlocked(reference.id,maxBytes,&reference);
    }
private:
    struct Entry { AiDataTextReference reference; bool complete=false; };
    AiDataTextReadResult ReadUnlocked(const std::string& evidenceId,size_t maxBytes,
        const AiDataTextReference* expected) const {
        AiDataTextReadResult result;
        if(evidenceId.size()>80 || evidenceId.rfind("text-",0)!=0) { result.reason="evidence_id_invalid"; return result; }
        for(char byte:evidenceId) {
            if(!((byte>='a' && byte<='z') || (byte>='0' && byte<='9') || byte=='-')) {
                result.reason="evidence_id_invalid"; return result;
            }
        }
        const Entry* entry=nullptr;
        for(const auto& item:mEntries) if(item.reference.id==evidenceId) { entry=&item; break; }
        if(entry) result.reference=entry->reference;
        if(!mConfigured) { result.reason=mUnavailableReason; return result; }
        if(!entry) { result.reason="evidence_not_in_live_session"; return result; }
        if(expected && !AiDataTextEvidenceDetail::SameReference(*expected,entry->reference)) {
            result.reason="evidence_reference_mismatch"; return result;
        }
        if(!entry->complete) { result.reason="evidence_capture_incomplete"; return result; }
        if(!maxBytes || maxBytes>HardMaxTextBytes || entry->reference.bytes>maxBytes) {
            result.reason="read_size_limit"; return result;
        }
        AiDataTextEvidenceDetail::SafeDirectory directory;
        if(!directory.Open(mDirectory,false,result.reason)) return result;
        AiDataTextEvidenceDetail::NativeFile file;
        if(!directory.OpenFile(entry->reference.id+".txt",false,file,result.reason)) return result;
        uint64_t bytes=0;
        if(!AiDataTextEvidenceDetail::FileSize(file,bytes)) { result.reason="evidence_size_failed"; return result; }
        // Length and request byte budget are checked on the opened file BEFORE
        // allocating text. A subsequently grown file cannot trigger large IO.
        if(bytes<entry->reference.bytes) { result.reason="evidence_truncated"; return result; }
        if(bytes!=entry->reference.bytes) { result.reason="evidence_length_mismatch"; return result; }
        if(bytes>maxBytes) { result.reason="read_size_limit"; return result; }
        std::string body(static_cast<size_t>(bytes),'\0');
        if(!AiDataTextEvidenceDetail::ReadText(file,body)) { result.reason="evidence_read_failed"; return result; }
        uint64_t after=0;
        if(!AiDataTextEvidenceDetail::FileSize(file,after) || after!=bytes) {
            result.reason="evidence_changed_during_read"; return result;
        }
        if(AiDataTextEvidenceDetail::Sha256(body)!=entry->reference.sha256) {
            result.reason="evidence_hash_mismatch"; return result;
        }
        result.status="available"; result.reason="verified"; result.text=std::move(body); return result;
    }
    mutable std::mutex mMutex;
    AiDataTextEvidenceConfig mConfig;
    std::filesystem::path mDirectory;
    std::string mNamespace;
    std::string mUnavailableReason="evidence_store_unconfigured";
    uint64_t mSessionId=0;
    uint64_t mNextEntry=1;
    size_t mTotalBytes=0;
    bool mConfigured=false;
    std::vector<Entry> mEntries;
};
