#pragma once

#include <Windows.h>
#include <d3d12.h>
#include <dxcapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <vector>

#pragma comment(lib, "advapi32.lib")

namespace DxrPixelShader {
    inline HMODULE FindCompilerModule() {
        constexpr DWORD loadFlags = LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32;
        wchar_t exePath[32768] = {};
        const DWORD exePathLength = GetModuleFileNameW(nullptr, exePath, _countof(exePath));
        if (exePathLength != 0 && exePathLength < _countof(exePath)) {
            const auto library = std::filesystem::path(exePath).parent_path() / L"dxcompiler.dll";
            if (auto module = LoadLibraryExW(library.c_str(), nullptr, loadFlags)) return module;
        }

        // Developers can use the installed SDK. Deployed builds can place the
        // matching official DXC and DXIL libraries beside the executable.
        wchar_t kitsRoot[32768] = {};
        DWORD kitsRootBytes = sizeof(kitsRoot);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots",
            L"KitsRoot10", RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY,
            nullptr, kitsRoot, &kitsRootBytes) != ERROR_SUCCESS || !*kitsRoot) {
            return nullptr;
        }
        const std::filesystem::path bin = std::filesystem::path(kitsRoot) / L"bin";
#if defined(_M_ARM64)
        constexpr wchar_t architecture[] = L"arm64";
#elif defined(_WIN64)
        constexpr wchar_t architecture[] = L"x64";
#else
        constexpr wchar_t architecture[] = L"x86";
#endif
        std::vector<std::filesystem::path> candidates;
        std::error_code error;
        const std::filesystem::directory_iterator end;
        for (std::filesystem::directory_iterator it(bin, error); !error && it != end; it.increment(error)) {
            const auto name = it->path().filename().native();
            if (name.compare(0, 5, L"10.0.") != 0 || name.find_first_not_of(L"0123456789.") != name.npos) continue;
            candidates.push_back(it->path());
        }
        std::sort(candidates.rbegin(), candidates.rend());
        for (const auto& candidate : candidates) {
            const auto library = candidate / architecture / L"dxcompiler.dll";
            if (auto module = LoadLibraryExW(library.c_str(), nullptr, loadFlags)) return module;
        }
        return nullptr;
    }

    inline HMODULE CompilerModule() {
        // Keep the module loaded while compiled shader blobs can still exist.
        static const HMODULE module = FindCompilerModule();
        return module;
    }

    inline Microsoft::WRL::ComPtr<IDxcBlob> CompileEntry(const wchar_t* sourcePath,
        const wchar_t* profile, const wchar_t* definition = nullptr, const char* label = "DXC", const wchar_t* entry = L"main",
        const wchar_t* language = L"2018", const DxcBuffer* snapshot = nullptr, bool warnings = true) {
        using Microsoft::WRL::ComPtr;
        const HMODULE module = CompilerModule();
        if (!module) return {};
        static const auto create = reinterpret_cast<DxcCreateInstanceProc>(GetProcAddress(module, "DxcCreateInstance"));
        if (!create) return {};

        ComPtr<IDxcUtils> utils;
        ComPtr<IDxcCompiler3> compiler;
        ComPtr<IDxcBlobEncoding> source;
        ComPtr<IDxcIncludeHandler> includes;
        UINT32 codePage = DXC_CP_UTF8;
        if (FAILED(create(CLSID_DxcUtils, IID_PPV_ARGS(&utils))) ||
            FAILED(create(CLSID_DxcCompiler, IID_PPV_ARGS(&compiler))) ||
            (!snapshot && FAILED(utils->LoadFile(sourcePath, &codePage, &source))) ||
            FAILED(utils->CreateDefaultIncludeHandler(&includes))) return {};

        const auto includeDirectory = std::filesystem::path(sourcePath).parent_path().native();
        // 2018 keeps legacy vector condition semantics in shared FXC includes;
        // 2021 short-circuits scalar && || ?: (a guarded buffer read stays guarded).
        const wchar_t* arguments[] = { sourcePath, L"-E", entry, L"-T", profile,
            L"-HV", language, L"-I", includeDirectory.c_str(), L"-O3", warnings ? L"-WX" : L"-no-warnings", L"-D", definition };
        const UINT32 argumentCount = _countof(arguments) - (definition ? 0 : 2);
        const DxcBuffer input = snapshot ? *snapshot : DxcBuffer{source->GetBufferPointer(), source->GetBufferSize(), codePage};
        ComPtr<IDxcResult> result;
        if (FAILED(compiler->Compile(&input, arguments, argumentCount, includes.Get(), IID_PPV_ARGS(&result)))) return {};
        HRESULT status = E_FAIL;
        if (FAILED(result->GetStatus(&status)) || FAILED(status)) {
            ComPtr<IDxcBlobUtf8> messages;
            if (SUCCEEDED(result->GetOutput(DXC_OUT_ERRORS, IID_PPV_ARGS(&messages), nullptr)) && messages) {
                printf("[%s] Shader compile failed: %s\n", label, messages->GetStringPointer());
            }
            return {};
        }
        ComPtr<IDxcBlob> object;
        if (FAILED(result->GetOutput(DXC_OUT_OBJECT, IID_PPV_ARGS(&object), nullptr))) return {};
        return object;
    }

    inline Microsoft::WRL::ComPtr<IDxcBlob> Compile(const wchar_t* sourcePath,
        const wchar_t* profile, bool enableFixtureRayQuery = false) {
        return CompileEntry(sourcePath,profile,enableFixtureRayQuery?L"DXR_FIXTURE_VISIBILITY=1":nullptr,"DXR fixture visibility");
    }
}
