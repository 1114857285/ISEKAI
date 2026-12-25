#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "IsekaiRegionalSettlementContent.h"
#include <Windows.h>
#include <bcrypt.h>
#include <roapi.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Data.Json.h>
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "runtimeobject.lib")
#pragma comment(lib, "windowsapp.lib")

namespace IsekaiRegionalSettlement {
namespace {
    using namespace winrt::Windows::Data::Json;
    namespace fs = std::filesystem;
    struct Apartment {
        HRESULT result = RoInitialize(RO_INIT_MULTITHREADED);
        ~Apartment() { if (SUCCEEDED(result)) RoUninitialize(); }
    };
    void Require(bool ok, const char* reason) { if (!ok) throw std::runtime_error(reason); }
    std::string Identity(JsonObject const& item, wchar_t const* key) {
        auto value = winrt::to_string(item.GetNamedString(key));
        Require(!value.empty() && value.size() <= 100 &&
            value.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-") == std::string::npos,
            "unsupported native identifier");
        return value;
    }
    DirectX::XMFLOAT3 Vec(JsonObject const& item, wchar_t const* key) {
        auto a = item.GetNamedArray(key); Require(a.Size() == 3, "expected three axes");
        DirectX::XMFLOAT3 result{static_cast<float>(a.GetNumberAt(0)), static_cast<float>(a.GetNumberAt(1)), static_cast<float>(a.GetNumberAt(2))};
        Require(std::isfinite(result.x) && std::isfinite(result.y) && std::isfinite(result.z), "non-finite transform"); return result;
    }
    std::string Hash(std::string& bytes) {
        unsigned char result[32]{};
        Require(BCryptHash(BCRYPT_SHA256_ALG_HANDLE,nullptr,0,reinterpret_cast<PUCHAR>(bytes.data()),
            static_cast<ULONG>(bytes.size()),result,sizeof(result)) == 0, "SHA256 failure");
        constexpr char hex[] = "0123456789abcdef";
        std::string hash; hash.reserve(64);
        for (auto byte : result) { hash.push_back(hex[byte >> 4]); hash.push_back(hex[byte & 15]); }
        return hash;
    }
    fs::path GeometryPath(const char* node) {
        const auto relative = fs::path(L"Res/IsekaiSandbox/SettlementDesign/Native") / (std::string(node)+".geometry.json");
        // Trust the running product's resource tree first; never search an
        // unrelated checkout if the launching shell has a different cwd.
        wchar_t exe[32768]; DWORD n = GetModuleFileNameW(nullptr,exe,32768);
        Require(n > 0 && n < 32768, "cannot locate game binary");
        auto dir = fs::path(std::wstring(exe,n)).parent_path();
        for(int i=0;i<5 && !dir.empty();++i) {
            if(fs::is_regular_file(dir/relative)) return dir/relative;
            if(fs::exists(dir/L"Codes.vcxproj") || dir==dir.root_path()) break;
            dir=dir.parent_path();
        }
        throw std::runtime_error("native geometry missing from running game");
    }
}
bool ReadNativeContent(const Location& place, NativeContent& out, std::string& error) {
    out={}; error.clear();
    try {
        const fs::path path=GeometryPath(place.node);
        auto size=fs::file_size(path); Require(size>0 && size <= 4*1024*1024, "invalid geometry size");
        std::ifstream input(path,std::ios::binary); std::string bytes(size,'\0');
        Require(input.read(bytes.data(),static_cast<std::streamsize>(size)).good(), "incomplete geometry read");
        return DecodeNativeContent(std::move(bytes),out,error);
    } catch(const std::exception& e) {error=e.what(); return false;}
}
bool DecodeNativeContent(std::string bytes, NativeContent& out, std::string& error) {
    out={}; error.clear();
    try {
        Require(!bytes.empty() && bytes.size()<=4*1024*1024,"invalid geometry size");
        NativeContent next; next.sha256=Hash(bytes);
        Apartment apartment; Require(SUCCEEDED(apartment.result) || apartment.result==RPC_E_CHANGED_MODE,"JSON runtime unavailable");
        if(bytes.compare(0,3,"\xEF\xBB\xBF")==0) bytes.erase(0,3);
        // Use an apartment-local factory. The C++/WinRT static Parse helper
        // retains a process-wide cached activation factory across RoUninitialize;
        // callers without a long-lived apartment load the six towns in sequence.
        const winrt::hstring className{L"Windows.Data.Json.JsonObject"};
        IJsonObjectStatics factory{nullptr};
        winrt::check_hresult(RoGetActivationFactory(static_cast<HSTRING>(winrt::get_abi(className)),
            winrt::guid_of<IJsonObjectStatics>(),winrt::put_abi(factory)));
        const auto json=factory.Parse(winrt::to_hstring(bytes));
        Require(json.GetNamedBoolean(L"valid") && json.GetNamedString(L"error").empty(), "native compiler rejected content");
        const auto array=json.GetNamedArray(L"parts"); Require(array.Size() && array.Size()<=512,"invalid part count");
        std::set<std::string> ids;
        for(const auto& value:array) {
            const auto item=value.GetObject(); NativePart p;
            p.id=Identity(item,L"partId"); p.level=Identity(item,L"levelId"); p.room=Identity(item,L"roomId");
            p.source=Identity(item,L"sourceId"); p.role=Identity(item,L"semanticRole");
            Require(ids.insert(p.id).second, "duplicate native part");
            Require(p.role=="floor_slab" || p.role=="site_guard" || p.role=="room_wall" ||
                p.role=="door_lintel" || p.role=="roof_slab", "unbound native structural role");
            p.position=Vec(item,L"position"); p.size=Vec(item,L"size");
            Require(p.size.x>0 && p.size.y>0 && p.size.z>0 &&
                std::abs(p.position.x)+p.size.x*.5f<=PartitionHalfMeters &&
                std::abs(p.position.z)+p.size.z*.5f<=PartitionHalfMeters,"native part outside partition");
            p.collider=item.GetNamedBoolean(L"colliderRequested");
            if(item.HasKey(L"rotationEulerRadians")) p.rotation=Vec(item,L"rotationEulerRadians");
            Require(!item.HasKey(L"rotation") && !item.HasKey(L"rotationQuaternion") && !item.HasKey(L"rotationEulerDegrees"), "unknown rotation representation");
            Require(!p.collider || (p.rotation.x==0 && p.rotation.y==0 && p.rotation.z==0), "rotated gameplay collision not supported by this descriptor");
            next.parts.push_back(std::move(p));
        }
        for(const auto& v:json.GetNamedArray(L"terrainPortals")) {
            const auto item=v.GetObject(); NativeThreshold p;
            p.id=Identity(item,L"portalId"); p.room=Identity(item,L"roomId"); p.center=Vec(item,L"center"); p.outwardNormal=Vec(item,L"outwardNormal");
            p.width=static_cast<float>(item.GetNamedNumber(L"width"));
            Require(std::isfinite(p.width) && p.width>0 && p.width<=16,"invalid threshold");
            for(const auto& raw:item.GetNamedArray(L"floorSupportPartIds")) {
                auto id=winrt::to_string(raw.GetString());
                auto floor=std::find_if(next.parts.begin(),next.parts.end(),[&](const auto& part){
                    return part.id==id && part.room==p.room && part.collider && part.role=="floor_slab";
                });
                Require(floor!=next.parts.end(),"threshold has no native floor witness"); p.support.push_back(std::move(id));
            }
            Require(!p.support.empty(),"threshold support missing"); next.thresholds.push_back(std::move(p));
        }
        out=std::move(next); return true;
    } catch(const winrt::hresult_error& e) {error=winrt::to_string(e.message());}
    catch(const std::exception& e) {error=e.what();}
    return false;
}
}
