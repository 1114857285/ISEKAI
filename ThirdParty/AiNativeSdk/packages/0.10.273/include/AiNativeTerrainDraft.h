#pragma once

// A shared source-data loader only: no renderer, physics submission or disk writes.
// The pinned entry point consumes the exact bytes read under FILE_SHARE_READ.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#include "TerrainAsset.h"
#include <algorithm>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <stdexcept>
#include <type_traits>
#include <utility>

#define AI_NATIVE_TERRAIN_DRAFT_VERSION 1

namespace AiNativeTerrainDraft {
inline constexpr size_t MaxSourceBytes = 8 * 1024 * 1024;
inline constexpr size_t MaxSamples = 129 * 129;
inline void Need(bool value, const char* error) { if (!value) throw std::runtime_error(error); }
inline std::vector<std::string> Split(const std::string& text, char delimiter) {
    std::vector<std::string> result; size_t start = 0;
    for (;;) { const auto p = text.find(delimiter, start); result.push_back(text.substr(start, p - start));
        if (p == std::string::npos) break; start = p + 1; }
    return result;
}
inline float Number(const std::string& text, float lo, float hi) {
    Need(!text.empty() && text.find_first_of(" \t\r\n") == std::string::npos, "terrain_number_invalid");
    errno = 0; char* end = nullptr; const float v = std::strtof(text.c_str(), &end);
    Need(end == text.c_str() + text.size() && errno != ERANGE && std::isfinite(v) && v >= lo && v <= hi, "terrain_number_out_of_bounds");
    return v;
}
inline unsigned Integer(const std::string& text, unsigned lo, unsigned hi) {
    Need(!text.empty() && text.find_first_not_of("0123456789") == std::string::npos, "terrain_integer_invalid");
    const float v = Number(text, float(lo), float(hi));
    Need(v == std::floor(v), "terrain_integer_invalid"); return unsigned(v);
}
inline std::string Sha256(const void* bytes, size_t size) {
    BCRYPT_ALG_HANDLE alg = nullptr; BCRYPT_HASH_HANDLE hash = nullptr;
    Need(size <= ULONG_MAX && BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0, "terrain_hash_failed");
    ULONG objectSize = 0, returned = 0; unsigned char digest[32] = {};
    const auto status = BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objectSize), sizeof(objectSize), &returned, 0);
    if (status < 0) { BCryptCloseAlgorithmProvider(alg, 0); throw std::runtime_error("terrain_hash_failed"); }
    std::vector<unsigned char> object(objectSize);
    bool ok = BCryptCreateHash(alg, &hash, object.data(), objectSize, nullptr, 0, 0) >= 0;
    if (ok) ok = BCryptHashData(hash, reinterpret_cast<PUCHAR>(const_cast<void*>(bytes)), ULONG(size), 0) >= 0 && BCryptFinishHash(hash, digest, sizeof(digest), 0) >= 0;
    if (hash) BCryptDestroyHash(hash); BCryptCloseAlgorithmProvider(alg, 0); Need(ok, "terrain_hash_failed");
    std::ostringstream out; out << std::hex << std::setfill('0'); for (unsigned char c : digest) out << std::setw(2) << unsigned(c); return out.str();
}
inline std::string Sha256(const std::string& bytes) { return Sha256(bytes.data(), bytes.size()); }
inline std::vector<std::string> Lines(std::string data) {
    if (data.rfind("\xef\xbb\xbf", 0) == 0) data.erase(0, 3);
    auto lines = Split(data, '\n'); if (!lines.empty() && lines.back().empty()) lines.pop_back();
    for (auto& line : lines) { if (!line.empty() && line.back() == '\r') line.pop_back(); Need(line.find('\r') == std::string::npos, "terrain_line_invalid"); }
    return lines;
}
namespace Detail {
template<class Asset, class = void> struct HasAlignedCook : std::false_type {};
template<class Asset> struct HasAlignedCook<Asset, std::void_t<decltype(std::declval<const Asset&>().cookSettings.renderMatchesCollision)>> : std::true_type {};
template<class Asset, class = void> struct HasDeepGorgeProfile : std::false_type {};
template<class Asset> struct HasDeepGorgeProfile<Asset, std::void_t<decltype(std::declval<const Asset&>().source.deepGorgeHeightProfile)>> : std::true_type {};
}

// Existing hosts may still use the legacy terrain asset layout. They can load
// legacy bytes, but an opt-in source requires affirmative native readback.
template<class Asset> inline bool NativeAlignedCook(const Asset& asset) {
    if constexpr (Detail::HasAlignedCook<Asset>::value) return asset.cookSettings.renderMatchesCollision;
    else return false;
}
template<class Asset> inline bool NativeDeepGorgeProfile(const Asset& asset) {
    if constexpr (Detail::HasDeepGorgeProfile<Asset>::value) return asset.source.deepGorgeHeightProfile;
    else return false;
}

struct StrictFile {
    unsigned resolution = 0;
    float spacing = 0;
    bool weights = false, foliage = false, deepGorge = false, alignedCook = false;
};
inline StrictFile ValidateSourceText(const std::string& bytes) {
    std::map<std::string, std::string> values;
    for (const auto& line : Lines(bytes)) {
        Need(line.size() < 65535, "terrain_source_line_budget_exceeded");
        if (line.empty() || line[0] == '#') continue;
        const auto p = line.find('='); Need(p != std::string::npos && p && p + 1 < line.size(), "terrain_source_line_invalid");
        Need(values.emplace(line.substr(0, p), line.substr(p + 1)).second, "terrain_source_duplicate_key");
    }
    Need(values.count("sourceResolution") && values.count("sourceSpacing"), "terrain_source_dimensions_missing");
    StrictFile shape; shape.resolution = Integer(values.at("sourceResolution"), 3, 129); shape.spacing = Number(values.at("sourceSpacing"), .1f, 4.f);
    Need((shape.resolution & 1) != 0, "terrain_source_resolution_invalid");
    if (const auto aligned = values.find("cookRenderMatchesCollision"); aligned != values.end()) {
        Need(aligned->second == "0" || aligned->second == "1", "terrain_aligned_cook_profile_invalid");
        shape.alignedCook = aligned->second == "1";
        if (shape.alignedCook) {
            const auto render = values.find("cookRenderDownsample"), collision = values.find("cookCollisionDownsample");
            Need(render != values.end() && collision != values.end() && render->second == "1" &&
                collision->second == "1", "terrain_aligned_cook_profile_invalid");
        }
    }
    if (values.count("sourceHeightProfile")) {
        Need(values.at("sourceHeightProfile") == "deep_gorge_v1" && shape.resolution == 129 && shape.spacing == .75f &&
            shape.alignedCook,
            "terrain_deep_gorge_profile_invalid");
        shape.deepGorge = true;
    }
    std::set<unsigned> heights, weights, foliage;
    const std::set<std::string> textures = {"layerTexture", "layerNormalTexture", "layerRoughnessTexture", "layerMetallicTexture", "layerAoTexture", "layerHeightTexture"};
    const std::map<std::string, std::pair<float,float>> scalars = {
        {"layerTiling", {.01f,256.f}}, {"layerTextureStrength",{0.f,1.f}}, {"layerNormalStrength",{0.f,2.f}},
        {"layerRoughnessTextureStrength",{0.f,1.f}}, {"layerMetallicTextureStrength",{0.f,1.f}}, {"layerAoStrength",{0.f,1.f}}, {"layerHeightStrength",{0.f,.15f}}};
    for (const auto& item : values) {
        const auto& key = item.first; const auto& value = item.second;
        if (key == "sourceResolution" || key == "sourceSpacing" || key == "sourceHeightProfile" ||
            key == "cookRenderMatchesCollision") continue;
        if (key == "name") { Need(value.size() <= 256 && value.find_first_of("\t\r\n") == std::string::npos, "terrain_source_name_invalid"); continue; }
        if (key == "cookRenderDownsample" || key == "cookCollisionDownsample") {
            unsigned v = Integer(value, 1, 8); Need((v == 1 || v == 2 || v == 4 || v == 8) && (shape.resolution - 1) % v == 0, "terrain_cook_invalid"); continue;
        }
        if (key == "manualLayerWeights" || key == "manualFoliageDensity") { Integer(value, 0, 1); continue; }
        bool row = false;
        for (const auto& prefix : {std::string("heightRow"), std::string("weightRow"), std::string("foliageRow")}) if (key.rfind(prefix, 0) == 0) {
            const unsigned index = Integer(key.substr(prefix.size()), 0, shape.resolution - 1);
            Need(key == prefix + std::to_string(index), "terrain_source_row_id_invalid");
            auto numbers = Split(value, ','); const unsigned stride = prefix == "weightRow" ? 4 : 1;
            Need(numbers.size() == size_t(shape.resolution) * stride, "terrain_source_row_size_invalid");
            for (const auto& n : numbers) Number(n, prefix == "heightRow" ? (shape.deepGorge ? -128.f : -32.f) : 0.f, prefix == "heightRow" ? 32.f : 1.f);
            if (stride == 4) for (size_t i = 0; i < numbers.size(); i += 4) { float sum = 0; for (size_t j = 0; j < 4; ++j) sum += Number(numbers[i+j], 0, 1); Need(std::abs(sum - 1.f) <= .00005f, "terrain_source_weight_sum_invalid"); }
            (prefix == "heightRow" ? heights : prefix == "weightRow" ? weights : foliage).insert(index); row = true; break;
        }
        if (row) continue;
        Need(!key.empty() && key.back() >= '0' && key.back() <= '3', "terrain_source_key_unsupported");
        const auto prefix = key.substr(0, key.size()-1);
        if (prefix == "layer") { const auto fields = Split(value, ','); Need(fields.size() == 6 && fields[0].size() <= 128, "terrain_layer_invalid"); for (size_t i=1;i<fields.size();++i) Number(fields[i],0,1); continue; }
        if (textures.count(prefix)) { Need(value.size() <= 512 && value.find_first_of("\t\r\n\\") == std::string::npos && value.find("..") == std::string::npos && (value.rfind("builtin:",0)==0 || value.rfind("Res/Terrain/",0)==0), "terrain_texture_reference_invalid"); continue; }
        const auto scalar = scalars.find(prefix); Need(scalar != scalars.end(), "terrain_source_key_unsupported"); Number(value, scalar->second.first, scalar->second.second);
    }
    Need(heights.size() == shape.resolution, "terrain_source_complete_heights_required");
    Need(weights.empty() || weights.size() == shape.resolution, "terrain_source_complete_weights_required");
    Need(foliage.empty() || foliage.size() == shape.resolution, "terrain_source_complete_foliage_required");
    Need(!values.count("manualLayerWeights") || values.at("manualLayerWeights")!="1" || !weights.empty(),"terrain_source_manual_weights_missing");
    Need(!values.count("manualFoliageDensity") || values.at("manualFoliageDensity")!="1" || !foliage.empty(),"terrain_source_manual_foliage_missing");
    shape.weights = !weights.empty(); shape.foliage = !foliage.empty(); return shape;
}
inline void ValidateAsset(const TerrainAsset& asset) {
    const bool aligned = NativeAlignedCook(asset), deepGorge = NativeDeepGorgeProfile(asset);
    Need(!aligned ||
        (asset.cookSettings.renderDownsample == 1 && asset.cookSettings.collisionDownsample == 1), "terrain_aligned_cook_profile_invalid");
    const auto& s = asset.source; Need(s.width == s.height && s.width >= 3 && s.width <= 129 && (s.width & 1) && std::isfinite(s.spacing) && s.spacing >= .1f && s.spacing <= 4, "terrain_asset_dimensions_invalid");
    Need(s.heights.size() == size_t(s.width)*s.height && s.heights.size() <= MaxSamples && s.layerWeights.size() == s.heights.size() && s.foliageDensity.size() == s.heights.size(), "terrain_asset_sample_count_invalid");
    Need(!deepGorge || (s.width == 129 && s.spacing == .75f && aligned), "terrain_deep_gorge_profile_invalid");
    for (float v : s.heights) Need(std::isfinite(v) && v >= (deepGorge ? -128.f : -32.f) && v <= 32, "terrain_asset_height_invalid");
    for (float v : s.foliageDensity) Need(std::isfinite(v) && v >= 0 && v <= 1, "terrain_asset_foliage_invalid");
    for (const auto& v : s.layerWeights) { for (float f : {v.x,v.y,v.z,v.w}) Need(std::isfinite(f) && f >= 0 && f <= 1, "terrain_asset_weight_invalid"); Need(std::abs(v.x+v.y+v.z+v.w-1) <= .00005f, "terrain_asset_weight_invalid"); }
}

namespace Detail {
inline std::string NormalizeSha256(const std::string& value) {
    Need(value.size() == 64, "terrain_expected_sha256_invalid");
    std::string result = value;
    for (char& c : result) {
        if (c >= 'A' && c <= 'F') c = char(c - 'A' + 'a');
        Need((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'), "terrain_expected_sha256_invalid");
    }
    return result;
}
inline void ValidateText(const std::string& bytes) {
    Need(bytes.find('\0') == std::string::npos, "terrain_text_nul_rejected");
    Need(!bytes.empty() && bytes.size() <= MaxSourceBytes &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), int(bytes.size()), nullptr, 0) > 0,
        "terrain_text_utf8_invalid");
}
class LockedSourceFile {
    HANDLE handle_ = INVALID_HANDLE_VALUE;
public:
    LockedSourceFile(const LockedSourceFile&) = delete;
    LockedSourceFile& operator=(const LockedSourceFile&) = delete;
    explicit LockedSourceFile(const std::filesystem::path& absolutePath) {
        Need(absolutePath.is_absolute(), "terrain_source_absolute_path_required");
        // No devices, streams or redirected ancestors. The data is nevertheless
        // parsed from this handle, never by reopening the path after validation.
        const auto path = absolutePath.lexically_normal();
        const auto root = path.root_name().wstring();
        Need(root.size() == 2 && root[1] == L':' &&
            ((root[0] >= L'A' && root[0] <= L'Z') || (root[0] >= L'a' && root[0] <= L'z')),
            "terrain_source_local_path_required");
        const auto relative = path.relative_path().wstring();
        Need(!relative.empty() && relative.find_first_of(L":\r\n\t") == std::wstring::npos &&
            relative.find(L'\0') == std::wstring::npos, "terrain_source_path_invalid");
        for (const auto& component : path.relative_path()) {
            const auto value = component.wstring();
            Need(!value.empty() && value.back() != L'.' && value.back() != L' ', "terrain_source_path_invalid");
        }
        for (auto parent = path.parent_path(); !parent.empty(); parent = parent.parent_path()) {
            const DWORD attributes = GetFileAttributesW(parent.c_str());
            Need(attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
                !(attributes & FILE_ATTRIBUTE_REPARSE_POINT), "terrain_source_parent_reparse_rejected");
            if (parent == parent.root_path()) break;
        }
        handle_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
            FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        Need(handle_ != INVALID_HANDLE_VALUE, "terrain_source_lock_failed");
    }
    ~LockedSourceFile() { if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    std::string Read() const {
        BY_HANDLE_FILE_INFORMATION info{};
        Need(GetFileType(handle_) == FILE_TYPE_DISK && GetFileInformationByHandle(handle_, &info) &&
            !(info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)),
            "terrain_input_not_regular_file");
        LARGE_INTEGER size{};
        Need(GetFileSizeEx(handle_, &size) && size.QuadPart >= 0 &&
            static_cast<unsigned long long>(size.QuadPart) <= MaxSourceBytes, "terrain_input_budget_exceeded");
        std::string bytes(static_cast<size_t>(size.QuadPart), '\0');
        size_t offset = 0;
        while (offset < bytes.size()) {
            DWORD received = 0;
            Need(ReadFile(handle_, bytes.data() + offset, DWORD(bytes.size() - offset), &received, nullptr) &&
                received != 0, "terrain_input_read_failed");
            offset += received;
        }
        char extra{}; DWORD received = 0;
        Need(ReadFile(handle_, &extra, 1, &received, nullptr) && received == 0, "terrain_input_budget_exceeded");
        ValidateText(bytes);
        return bytes;
    }
};
inline void LoadLocked(const std::filesystem::path& absolutePath, const std::string* expectedSha256,
    TerrainAsset& out, std::string* outText) {
    LockedSourceFile lock(absolutePath);
    std::string bytes = lock.Read();
    if (expectedSha256) Need(Sha256(bytes) == *expectedSha256, "terrain_source_sha256_mismatch");
    const auto shape = ValidateSourceText(bytes);
    TerrainAsset candidate;
    Need(LoadTerrainAssetTextBytes(bytes, candidate) && candidate.loadedFromFile && !candidate.procedural &&
        candidate.source.width == shape.resolution && candidate.source.height == shape.resolution &&
        candidate.source.spacing == shape.spacing, "terrain_source_native_fallback_rejected");
    Need(NativeAlignedCook(candidate) == shape.alignedCook && NativeDeepGorgeProfile(candidate) == shape.deepGorge,
        "terrain_source_native_cook_profile_mismatch");
    ValidateAsset(candidate);
    // The only assignments to caller state happen after every validation succeeds.
    if (outText) *outText = std::move(bytes);
    out = std::move(candidate);
}
} // namespace Detail

inline bool LoadPinnedDraft(const std::filesystem::path& absolutePath, const std::string& expectedSha256,
    TerrainAsset& out, std::string& error) {
    try {
        const auto expected = Detail::NormalizeSha256(expectedSha256);
        Detail::LoadLocked(absolutePath, &expected, out, nullptr);
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}

// Offline CLI source import has no caller-provided expected digest yet. It still
// locks and validates the exact source, and reports the returned bytes' SHA.
// Runtime entry points must use LoadPinnedDraft, never this unpinned import.
inline bool LoadOfflineDraft(const std::filesystem::path& absolutePath, TerrainAsset& out,
    std::string& sourceText, std::string& error) {
    try {
        Detail::LoadLocked(absolutePath, nullptr, out, &sourceText);
        error.clear();
        return true;
    } catch (const std::exception& exception) {
        error = exception.what();
        return false;
    }
}
} // namespace AiNativeTerrainDraft
