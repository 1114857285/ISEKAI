/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "ObjMeshLoader.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <cwctype>
#include <cstring>
#include <io.h>
#include <limits>
#include <sstream>
#include <string>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

using namespace DirectX;

namespace {
	struct ObjFaceIndex {
		int position = -1;
		int texcoord = -1;
		int normal = -1;
	};

	struct ObjMtlMaterial {
		std::string name;
		DirectX::XMFLOAT4 baseColor = { 1.0f, 1.0f, 1.0f, 1.0f };
		std::wstring diffuseTexturePath;
		std::wstring normalTexturePath;
		std::wstring roughnessTexturePath;
		std::wstring metallicTexturePath;
		std::wstring aoTexturePath;
		std::wstring emissiveTexturePath;
		bool hasMaterialColor = false;
		bool clampTextureUv = false;
		bool hasDiffuseTexture = false;
		bool hasNormalTexture = false;
		bool hasRoughnessTexture = false;
		bool hasMetallicTexture = false;
		bool hasAoTexture = false;
		bool hasEmissiveTexture = false;
	};

	float Dot3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return a.x * b.x + a.y * b.y + a.z * b.z;
	}

	XMFLOAT3 Sub3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return { a.x - b.x, a.y - b.y, a.z - b.z };
	}

	XMFLOAT3 Cross3(const XMFLOAT3& a, const XMFLOAT3& b) {
		return {
			a.y * b.z - a.z * b.y,
			a.z * b.x - a.x * b.z,
			a.x * b.y - a.y * b.x
		};
	}

	XMFLOAT3 Normalize3(const XMFLOAT3& value, const XMFLOAT3& fallback) {
		const float lenSq = Dot3(value, value);
		if (!std::isfinite(lenSq) || lenSq <= 0.00000001f) {
			return fallback;
		}
		const float invLen = 1.0f / std::sqrt(lenSq);
		return { value.x * invLen, value.y * invLen, value.z * invLen };
	}

	int ResolveObjIndex(int index, size_t count) {
		if (index > 0) {
			const int resolved = index - 1;
			return resolved >= 0 && static_cast<size_t>(resolved) < count ? resolved : -1;
		}
		if (index < 0) {
			const int resolved = static_cast<int>(count) + index;
			return resolved >= 0 && static_cast<size_t>(resolved) < count ? resolved : -1;
		}
		return -1;
	}

	ObjFaceIndex ParseFaceIndex(const std::string& token, size_t positionCount, size_t texcoordCount, size_t normalCount) {
		ObjFaceIndex result = {};
		int parts[3] = { 0, 0, 0 };
		int partIndex = 0;
		size_t start = 0;
		while (start <= token.size() && partIndex < 3) {
			const size_t slash = token.find('/', start);
			const size_t end = slash == std::string::npos ? token.size() : slash;
			if (end > start) {
				parts[partIndex] = std::atoi(token.substr(start, end - start).c_str());
			}
			++partIndex;
			if (slash == std::string::npos) {
				break;
			}
			start = slash + 1;
		}
		result.position = ResolveObjIndex(parts[0], positionCount);
		result.texcoord = ResolveObjIndex(parts[1], texcoordCount);
		result.normal = ResolveObjIndex(parts[2], normalCount);
		return result;
	}

	std::wstring ParentDirectoryOf(const std::wstring& path) {
		const size_t slash = path.find_last_of(L"\\/");
		if (slash == std::wstring::npos) {
			return L"";
		}
		return path.substr(0, slash + 1);
	}

	std::wstring NarrowToWidePath(const std::string& value) {
		if (value.empty()) {
			return L"";
		}
		const int utf8Length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, nullptr, 0);
		if (utf8Length > 0) {
			std::wstring result(static_cast<size_t>(utf8Length), L'\0');
			MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.c_str(), -1, &result[0], utf8Length);
			result.resize(static_cast<size_t>(utf8Length - 1));
			return result;
		}
		const int ansiLength = MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, nullptr, 0);
		if (ansiLength > 0) {
			std::wstring result(static_cast<size_t>(ansiLength), L'\0');
			MultiByteToWideChar(CP_ACP, 0, value.c_str(), -1, &result[0], ansiLength);
			result.resize(static_cast<size_t>(ansiLength - 1));
			return result;
		}
		std::wstring fallback;
		fallback.reserve(value.size());
		for (char ch : value) {
			fallback.push_back(static_cast<unsigned char>(ch));
		}
		return fallback;
	}

	std::wstring NormalizeMtlRelativePath(const std::wstring& baseDirectory, const std::string& value) {
		if (value.empty()) {
			return L"";
		}
		std::wstring path = NarrowToWidePath(value);
		for (wchar_t& ch : path) {
			if (ch == L'/') {
				ch = L'\\';
			}
		}
		if (path.size() >= 2 && path[1] == L':') {
			return path;
		}
		if (!path.empty() && (path[0] == L'\\' || path[0] == L'/')) {
			return path;
		}
		return baseDirectory + path;
	}

	bool FileExists(const std::wstring& path) {
		return !path.empty() && _waccess(path.c_str(), 0) == 0;
	}

	std::wstring FileNameOf(const std::wstring& path) {
		const size_t slash = path.find_last_of(L"\\/");
		return slash == std::wstring::npos ? path : path.substr(slash + 1);
	}

	bool EndsWithInsensitive(const std::wstring& value, const std::wstring& suffix) {
		if (suffix.empty()) {
			return true;
		}
		if (value.size() < suffix.size()) {
			return false;
		}
		const size_t offset = value.size() - suffix.size();
		for (size_t i = 0; i < suffix.size(); ++i) {
			if (std::towlower(value[offset + i]) != std::towlower(suffix[i])) {
				return false;
			}
		}
		return true;
	}

	std::string WideToUtf8Path(const std::wstring& value) {
		if (value.empty()) {
			return {};
		}
		const int length = WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, nullptr, 0, nullptr, nullptr);
		if (length <= 0) {
			std::string fallback;
			fallback.reserve(value.size());
			for (wchar_t ch : value) {
				fallback.push_back(ch < 128 ? static_cast<char>(ch) : '?');
			}
			return fallback;
		}
		std::string result(static_cast<size_t>(length), '\0');
		WideCharToMultiByte(CP_UTF8, 0, value.c_str(), -1, &result[0], length, nullptr, nullptr);
		result.resize(static_cast<size_t>(length - 1));
		return result;
	}

	bool WideContainsInsensitive(const std::wstring& value, const wchar_t* token) {
		if (!token || token[0] == L'\0') {
			return true;
		}
		const size_t tokenLength = std::wcslen(token);
		if (value.size() < tokenLength) {
			return false;
		}
		for (size_t i = 0; i + tokenLength <= value.size(); ++i) {
			bool matched = true;
			for (size_t j = 0; j < tokenLength; ++j) {
				if (std::towlower(value[i + j]) != std::towlower(token[j])) {
					matched = false;
					break;
				}
			}
			if (matched) {
				return true;
			}
		}
		return false;
	}

	bool GetObjImportDebugFlag() {
		wchar_t* value = nullptr;
		size_t valueLength = 0;
		if (_wdupenv_s(&value, &valueLength, L"DX12_OBJ_IMPORT_DEBUG") != 0 || !value) {
			return false;
		}
		const std::wstring text(value);
		std::free(value);
		if (text.empty()) {
			return false;
		}
		return text != L"0" && text != L"false" && text != L"FALSE" && text != L"off" && text != L"OFF";
	}

	bool GetObjImportFlipVFlag() {
		wchar_t* value = nullptr;
		size_t valueLength = 0;
		if (_wdupenv_s(&value, &valueLength, L"DX12_OBJ_FLIP_V") != 0 || !value) {
			return true;
		}
		const std::wstring text(value);
		std::free(value);
		if (text.empty()) {
			return true;
		}
		return text != L"0" && text != L"false" && text != L"FALSE" && text != L"off" && text != L"OFF";
	}

	bool ShouldPrintObjImportDiagnostics(const wchar_t* path) {
		if (!path || path[0] == L'\0') {
			return false;
		}
		const std::wstring value(path);
		return GetObjImportDebugFlag() || WideContainsInsensitive(value, L"ancient") || WideContainsInsensitive(value, L"acient");
	}

	std::wstring TryReplaceTextureStemSuffix(const std::wstring& sourcePath, const std::wstring& oldSuffix, const std::wstring& newSuffix) {
		if (sourcePath.empty()) {
			return L"";
		}
		const std::wstring directory = ParentDirectoryOf(sourcePath);
		const std::wstring filename = FileNameOf(sourcePath);
		const size_t dot = filename.find_last_of(L'.');
		const std::wstring stem = dot == std::wstring::npos ? filename : filename.substr(0, dot);
		const std::wstring extension = dot == std::wstring::npos ? L"" : filename.substr(dot);
		if (!EndsWithInsensitive(stem, oldSuffix)) {
			return L"";
		}
		const std::wstring candidate = directory + stem.substr(0, stem.size() - oldSuffix.size()) + newSuffix + extension;
		return FileExists(candidate) ? candidate : L"";
	}

	std::wstring TryPbrSiblingFromBaseColor(const std::wstring& baseColorPath, const std::wstring& targetSuffix) {
		static const std::wstring kBaseSuffixes[] = {
			L"_BaseColor",
			L"_Albedo",
			L"_Diffuse",
			L"_Color"
		};
		for (const std::wstring& suffix : kBaseSuffixes) {
			const std::wstring candidate = TryReplaceTextureStemSuffix(baseColorPath, suffix, targetSuffix);
			if (!candidate.empty()) {
				return candidate;
			}
		}
		return L"";
	}

	void CompletePbrTextureSiblings(ObjMtlMaterial& material) {
		if (material.hasNormalTexture) {
			// Our renderer uses DirectX tangent-space normals. If the package ships a paired
			// DirectX normal map, prefer it over the generic/OpenGL-style MTL bump target.
			std::wstring directXNormal = TryReplaceTextureStemSuffix(material.normalTexturePath, L"_NM", L"_NormalDX");
			if (directXNormal.empty()) {
				directXNormal = TryReplaceTextureStemSuffix(material.normalTexturePath, L"_Normal", L"_NormalDX");
			}
			if (!directXNormal.empty()) {
				material.normalTexturePath = directXNormal;
			}
		}
		if (!material.hasDiffuseTexture) {
			return;
		}
		if (!material.hasNormalTexture) {
			std::wstring normal = TryPbrSiblingFromBaseColor(material.diffuseTexturePath, L"_NormalDX");
			if (normal.empty()) {
				normal = TryPbrSiblingFromBaseColor(material.diffuseTexturePath, L"_Normal");
			}
			if (!normal.empty()) {
				material.normalTexturePath = normal;
				material.hasNormalTexture = true;
			}
		}
		if (!material.hasRoughnessTexture) {
			const std::wstring roughness = TryPbrSiblingFromBaseColor(material.diffuseTexturePath, L"_Roughness");
			if (!roughness.empty()) {
				material.roughnessTexturePath = roughness;
				material.hasRoughnessTexture = true;
			}
		}
		if (!material.hasMetallicTexture) {
			const std::wstring metallic = TryPbrSiblingFromBaseColor(material.diffuseTexturePath, L"_Metallic");
			if (!metallic.empty()) {
				material.metallicTexturePath = metallic;
				material.hasMetallicTexture = true;
			}
		}
		if (!material.hasAoTexture) {
			const std::wstring ao = TryPbrSiblingFromBaseColor(material.diffuseTexturePath, L"_AO");
			if (!ao.empty()) {
				material.aoTexturePath = ao;
				material.hasAoTexture = true;
			}
		}
	}

	void CollectFileMatchesRecursive(
		const std::wstring& directory,
		const std::wstring& filename,
		int depth,
		std::vector<std::wstring>& matches,
		size_t maxMatches) {
		if (directory.empty() || filename.empty() || depth < 0 || matches.size() >= maxMatches) {
			return;
		}
		std::wstring pattern = directory;
		if (!pattern.empty() && pattern.back() != L'\\' && pattern.back() != L'/') {
			pattern += L"\\";
		}
		pattern += L"*";
		_wfinddata_t findData = {};
		const intptr_t handle = _wfindfirst(pattern.c_str(), &findData);
		if (handle == -1) {
			return;
		}
		do {
			if (wcscmp(findData.name, L".") == 0 || wcscmp(findData.name, L"..") == 0) {
				continue;
			}
			std::wstring path = directory;
			if (!path.empty() && path.back() != L'\\' && path.back() != L'/') {
				path += L"\\";
			}
			path += findData.name;
			if ((findData.attrib & _A_SUBDIR) != 0) {
				CollectFileMatchesRecursive(path, filename, depth - 1, matches, maxMatches);
				continue;
			}
			if (_wcsicmp(findData.name, filename.c_str()) == 0) {
				matches.push_back(path);
				if (matches.size() >= maxMatches) {
					break;
				}
			}
		} while (_wfindnext(handle, &findData) == 0);
		_findclose(handle);
	}

	std::wstring FindUniqueFileRecursive(const std::wstring& directory, const std::wstring& filename, int depth) {
		std::vector<std::wstring> matches;
		CollectFileMatchesRecursive(directory, filename, depth, matches, 2);
		return matches.size() == 1 ? matches.front() : L"";
	}

	std::wstring ResolveMtlPath(const std::wstring& objDirectory, const std::string& mtlName) {
		std::wstring mtlPath = NormalizeMtlRelativePath(objDirectory, mtlName);
		if (FileExists(mtlPath)) {
			return mtlPath;
		}
		const std::wstring fallback = FindUniqueFileRecursive(objDirectory, FileNameOf(mtlPath), 4);
		return fallback.empty() ? mtlPath : fallback;
	}

	std::wstring ResolveMtlTexturePath(const std::wstring& mtlDirectory, const std::string& textureName) {
		std::wstring texturePath = NormalizeMtlRelativePath(mtlDirectory, textureName);
		if (FileExists(texturePath)) {
			return texturePath;
		}
		const std::wstring fallback = FindUniqueFileRecursive(mtlDirectory, FileNameOf(texturePath), 4);
		return fallback.empty() ? texturePath : fallback;
	}

	std::string TrimString(const std::string& value) {
		size_t begin = 0;
		while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) {
			++begin;
		}
		size_t end = value.size();
		while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) {
			--end;
		}
		return value.substr(begin, end - begin);
	}

	std::string TrimNameOrPathRest(const std::string& value) {
		const size_t comment = value.find('#');
		return TrimString(comment == std::string::npos ? value : value.substr(0, comment));
	}

	float Clamp01(float value) {
		if (!std::isfinite(value)) {
			return 1.0f;
		}
		return (std::max)(0.0f, (std::min)(value, 1.0f));
	}

	bool IsNumericMtlValue(const std::string& token) {
		if (token.empty()) {
			return false;
		}
		char* end = nullptr;
		std::strtod(token.c_str(), &end);
		return end && *end == '\0';
	}

	std::string StripOptionalQuotes(const std::string& value) {
		std::string trimmed = TrimString(value);
		if (trimmed.size() >= 2) {
			const char first = trimmed.front();
			const char last = trimmed.back();
			if ((first == '"' && last == '"') || (first == '\'' && last == '\'')) {
				trimmed = trimmed.substr(1, trimmed.size() - 2);
			}
		}
		return trimmed;
	}

	std::vector<std::string> TokenizeMtlArguments(const std::string& value) {
		std::vector<std::string> tokens;
		std::string current;
		bool inQuote = false;
		char quoteChar = '\0';
		for (char ch : value) {
			if (inQuote) {
				if (ch == quoteChar) {
					inQuote = false;
				}
				else {
					current.push_back(ch);
				}
				continue;
			}
			if (ch == '"' || ch == '\'') {
				inQuote = true;
				quoteChar = ch;
				continue;
			}
			if (std::isspace(static_cast<unsigned char>(ch))) {
				if (!current.empty()) {
					tokens.push_back(current);
					current.clear();
				}
				continue;
			}
			current.push_back(ch);
		}
		if (!current.empty()) {
			tokens.push_back(current);
		}
		return tokens;
	}

	size_t MtlMapOptionValueCount(const std::string& option) {
		if (_stricmp(option.c_str(), "-blendu") == 0 ||
			_stricmp(option.c_str(), "-blendv") == 0 ||
			_stricmp(option.c_str(), "-boost") == 0 ||
			_stricmp(option.c_str(), "-bm") == 0 ||
			_stricmp(option.c_str(), "-cc") == 0 ||
			_stricmp(option.c_str(), "-clamp") == 0 ||
			_stricmp(option.c_str(), "-imfchan") == 0 ||
			_stricmp(option.c_str(), "-texres") == 0 ||
			_stricmp(option.c_str(), "-type") == 0) {
			return 1;
		}
		return 0;
	}

	size_t MtlMapOptionMaxNumericValueCount(const std::string& option) {
		if (_stricmp(option.c_str(), "-s") == 0 ||
			_stricmp(option.c_str(), "-o") == 0 ||
			_stricmp(option.c_str(), "-t") == 0) {
			return 3;
		}
		if (_stricmp(option.c_str(), "-mm") == 0) {
			return 2;
		}
		return 0;
	}

	bool MtlMapClampEnabled(const std::string& rest) {
		const std::vector<std::string> tokens = TokenizeMtlArguments(rest);
		for (size_t i = 0; i + 1 < tokens.size(); ++i) {
			if (_stricmp(tokens[i].c_str(), "-clamp") == 0) {
				return _stricmp(tokens[i + 1].c_str(), "on") == 0 ||
					_stricmp(tokens[i + 1].c_str(), "true") == 0 ||
					_stricmp(tokens[i + 1].c_str(), "1") == 0;
			}
		}
		return false;
	}

	bool IsMtlBaseColorMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Kd") == 0 ||
			_stricmp(token.c_str(), "map_BaseColor") == 0 ||
			_stricmp(token.c_str(), "map_Albedo") == 0 ||
			_stricmp(token.c_str(), "map_Diffuse") == 0;
	}

	bool IsMtlAmbientFallbackMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Ka") == 0;
	}

	bool IsMtlNormalMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Bump") == 0 ||
			_stricmp(token.c_str(), "bump") == 0 ||
			_stricmp(token.c_str(), "map_normal") == 0 ||
			_stricmp(token.c_str(), "norm") == 0 ||
			_stricmp(token.c_str(), "map_Normal") == 0 ||
			_stricmp(token.c_str(), "map_NormalDX") == 0;
	}

	bool IsMtlRoughnessMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Ns") == 0 ||
			_stricmp(token.c_str(), "map_Pr") == 0 ||
			_stricmp(token.c_str(), "map_Roughness") == 0;
	}

	bool IsMtlMetallicMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Pm") == 0 ||
			_stricmp(token.c_str(), "map_Metallic") == 0;
	}

	bool IsMtlAoMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_AO") == 0 ||
			_stricmp(token.c_str(), "map_Occlusion") == 0;
	}

	bool IsMtlEmissiveMapToken(const std::string& token) {
		return _stricmp(token.c_str(), "map_Ke") == 0 ||
			_stricmp(token.c_str(), "map_Emissive") == 0 ||
			_stricmp(token.c_str(), "map_Emission") == 0;
	}

	bool IsMtlSupportedMapToken(const std::string& token) {
		return IsMtlBaseColorMapToken(token) ||
			IsMtlAmbientFallbackMapToken(token) ||
			IsMtlNormalMapToken(token) ||
			IsMtlRoughnessMapToken(token) ||
			IsMtlMetallicMapToken(token) ||
			IsMtlAoMapToken(token) ||
			IsMtlEmissiveMapToken(token);
	}

	std::string ExtractMtlMapPath(const std::string& rest) {
		std::string trimmed = TrimString(rest);
		const size_t comment = trimmed.find('#');
		if (comment != std::string::npos) {
			trimmed = TrimString(trimmed.substr(0, comment));
		}
		if (trimmed.empty()) {
			return {};
		}
		const std::vector<std::string> tokens = TokenizeMtlArguments(trimmed);
		size_t pathStart = 0;
		while (pathStart < tokens.size() && !tokens[pathStart].empty() && tokens[pathStart][0] == '-') {
			const size_t numericValueCount = MtlMapOptionMaxNumericValueCount(tokens[pathStart]);
			if (numericValueCount > 0) {
				++pathStart;
				size_t skipped = 0;
				while (pathStart < tokens.size() &&
					skipped < numericValueCount &&
					IsNumericMtlValue(tokens[pathStart])) {
					++pathStart;
					++skipped;
				}
				continue;
			}
			const size_t valueCount = MtlMapOptionValueCount(tokens[pathStart]);
			++pathStart;
			for (size_t i = 0; i < valueCount && pathStart < tokens.size(); ++i) {
				++pathStart;
			}
		}
		if (pathStart >= tokens.size()) {
			return {};
		}
		std::string result = tokens[pathStart];
		for (size_t i = pathStart + 1; i < tokens.size(); ++i) {
			result += " ";
			result += tokens[i];
		}
		return StripOptionalQuotes(result);
	}

	std::vector<std::string> ExtractMtlLibraryNames(const std::wstring& objDirectory, const std::string& rest) {
		std::string trimmed = TrimString(rest);
		const size_t comment = trimmed.find('#');
		if (comment != std::string::npos) {
			trimmed = TrimString(trimmed.substr(0, comment));
		}
		if (trimmed.empty()) {
			return {};
		}
		const std::string wholeLineName = StripOptionalQuotes(trimmed);
		if (FileExists(ResolveMtlPath(objDirectory, wholeLineName))) {
			return { wholeLineName };
		}
		std::vector<std::string> result;
		for (const std::string& token : TokenizeMtlArguments(trimmed)) {
			const std::string name = StripOptionalQuotes(token);
			if (!name.empty()) {
				result.push_back(name);
			}
		}
		return result;
	}

	void ApplyMtlMaterialToStats(const ObjMtlMaterial& material, ObjMeshLoadStats& stats) {
		if (material.name.empty()) {
			return;
		}
		stats.materialName = material.name;
		stats.baseColor = material.baseColor;
		stats.diffuseTexturePath = material.diffuseTexturePath;
		stats.normalTexturePath = material.normalTexturePath;
		stats.roughnessTexturePath = material.roughnessTexturePath;
		stats.metallicTexturePath = material.metallicTexturePath;
		stats.aoTexturePath = material.aoTexturePath;
		stats.emissiveTexturePath = material.emissiveTexturePath;
		stats.hasMaterialColor = material.hasMaterialColor;
		stats.hasDiffuseTexture = material.hasDiffuseTexture;
		stats.hasNormalTexture = material.hasNormalTexture;
		stats.hasRoughnessTexture = material.hasRoughnessTexture;
		stats.hasMetallicTexture = material.hasMetallicTexture;
		stats.hasAoTexture = material.hasAoTexture;
		stats.hasEmissiveTexture = material.hasEmissiveTexture;
	}

	bool AppendMtlMaterials(const std::wstring& objPath, const std::string& mtlName, std::vector<ObjMtlMaterial>& materials) {
		if (mtlName.empty()) {
			return false;
		}
		const std::wstring objDirectory = ParentDirectoryOf(objPath);
		const std::wstring mtlPath = ResolveMtlPath(objDirectory, mtlName);
		const std::wstring mtlDirectory = ParentDirectoryOf(mtlPath);
		FILE* file = nullptr;
		if (_wfopen_s(&file, mtlPath.c_str(), L"rb") != 0 || !file) {
			return false;
		}
		ObjMtlMaterial current = {};
		auto flushCurrent = [&]() {
			if (!current.name.empty()) {
				CompletePbrTextureSiblings(current);
				materials.push_back(current);
			}
			current = {};
		};
		char line[4096] = {};
		while (std::fgets(line, sizeof(line), file)) {
			std::istringstream stream(line);
			std::string token;
			stream >> token;
			if (_stricmp(token.c_str(), "newmtl") == 0) {
				flushCurrent();
				std::string materialName;
				std::getline(stream, materialName);
				current.name = TrimNameOrPathRest(materialName);
			}
			else if (_stricmp(token.c_str(), "Kd") == 0 && !current.name.empty()) {
				float r = 1.0f;
				float g = 1.0f;
				float b = 1.0f;
				if (stream >> r >> g >> b) {
					current.baseColor = { r, g, b, current.baseColor.w };
					current.hasMaterialColor = true;
				}
			}
			else if (_stricmp(token.c_str(), "Ka") == 0 && !current.name.empty() && !current.hasMaterialColor) {
				float r = 1.0f;
				float g = 1.0f;
				float b = 1.0f;
				if (stream >> r >> g >> b) {
					current.baseColor = { r, g, b, current.baseColor.w };
					current.hasMaterialColor = true;
				}
			}
			else if ((_stricmp(token.c_str(), "d") == 0 || _stricmp(token.c_str(), "Tr") == 0) && !current.name.empty()) {
				float value = 1.0f;
				if (stream >> value) {
					current.baseColor.w = _stricmp(token.c_str(), "Tr") == 0 ? Clamp01(1.0f - value) : Clamp01(value);
				}
			}
			else if (!current.name.empty() &&
				IsMtlSupportedMapToken(token)) {
				std::string rest;
				std::getline(stream, rest);
				const std::string candidate = ExtractMtlMapPath(rest);
				if (!candidate.empty()) {
					current.clampTextureUv = current.clampTextureUv || MtlMapClampEnabled(rest);
					const std::wstring path = ResolveMtlTexturePath(mtlDirectory, candidate);
					const bool pathExists = FileExists(path);
					if (IsMtlBaseColorMapToken(token) ||
						(IsMtlAmbientFallbackMapToken(token) && !current.hasDiffuseTexture)) {
						if (pathExists) {
							current.diffuseTexturePath = path;
							current.hasDiffuseTexture = true;
						}
					}
					else if (IsMtlNormalMapToken(token)) {
						if (pathExists) {
							current.normalTexturePath = path;
							current.hasNormalTexture = true;
						}
					}
					else if (IsMtlRoughnessMapToken(token)) {
						if (pathExists) {
							current.roughnessTexturePath = path;
							current.hasRoughnessTexture = true;
						}
					}
					else if (IsMtlMetallicMapToken(token)) {
						if (pathExists) {
							current.metallicTexturePath = path;
							current.hasMetallicTexture = true;
						}
					}
					else if (IsMtlAoMapToken(token)) {
						if (pathExists) {
							current.aoTexturePath = path;
							current.hasAoTexture = true;
						}
					}
					else {
						if (pathExists) {
							current.emissiveTexturePath = path;
							current.hasEmissiveTexture = true;
						}
					}
				}
			}
		}
		flushCurrent();
		std::fclose(file);
		return true;
	}

	const ObjMtlMaterial* FindMtlMaterial(const std::vector<ObjMtlMaterial>& materials, const std::string& preferredMaterialName, bool allowFallback) {
		if (materials.empty()) {
			return nullptr;
		}
		if (!preferredMaterialName.empty()) {
			for (const ObjMtlMaterial& material : materials) {
				if (_stricmp(material.name.c_str(), preferredMaterialName.c_str()) == 0) {
					return &material;
				}
			}
		}
		if (!allowFallback) {
			return nullptr;
		}
		for (const ObjMtlMaterial& material : materials) {
			if (material.hasDiffuseTexture) {
				return &material;
			}
		}
		return &materials.front();
	}

	void ApplyFirstMatchingMtlMaterialToStats(const std::vector<ObjMtlMaterial>& materials, const std::string& preferredMaterialName, ObjMeshLoadStats& stats) {
		if (const ObjMtlMaterial* material = FindMtlMaterial(materials, preferredMaterialName, true)) {
			ApplyMtlMaterialToStats(*material, stats);
		}
	}

	PrimitiveMeshMaterialSlot MakeMeshMaterialSlot(uint32_t startIndex, uint32_t indexCount, const std::string& materialName, const ObjMtlMaterial* material) {
		PrimitiveMeshMaterialSlot slot = {};
		slot.startIndex = startIndex;
		slot.indexCount = indexCount;
		slot.materialName = materialName;
		if (material) {
			slot.baseColor = material->baseColor;
			slot.baseColorTexturePath = material->diffuseTexturePath;
			slot.normalTexturePath = material->normalTexturePath;
			slot.roughnessTexturePath = material->roughnessTexturePath;
			slot.metallicTexturePath = material->metallicTexturePath;
			slot.aoTexturePath = material->aoTexturePath;
			slot.emissiveTexturePath = material->emissiveTexturePath;
			if (slot.materialName.empty()) {
				slot.materialName = material->name;
			}
			slot.clampTextureUv = material->clampTextureUv;
		}
		return slot;
	}

	bool MaterialSlotHasTexture(const PrimitiveMeshMaterialSlot& slot) {
		return !slot.baseColorTexturePath.empty() ||
			!slot.normalTexturePath.empty() ||
			!slot.roughnessTexturePath.empty() ||
			!slot.metallicTexturePath.empty() ||
			!slot.aoTexturePath.empty() ||
			!slot.emissiveTexturePath.empty();
	}

	bool ComputeIndexRangeUvBounds(
		const PrimitiveMeshData& mesh,
		uint32_t startIndex,
		uint32_t indexCount,
		DirectX::XMFLOAT4& outUvRect) {
		outUvRect = { 0.0f, 0.0f, 1.0f, 1.0f };
		if (indexCount == 0 || startIndex >= mesh.indices.size()) {
			return false;
		}
		const uint32_t endIndex = (std::min)(static_cast<uint32_t>(mesh.indices.size()), startIndex + indexCount);
		float minU = (std::numeric_limits<float>::max)();
		float minV = (std::numeric_limits<float>::max)();
		float maxU = -(std::numeric_limits<float>::max)();
		float maxV = -(std::numeric_limits<float>::max)();
		bool any = false;
		for (uint32_t i = startIndex; i < endIndex; ++i) {
			const uint32_t vertexIndex = mesh.indices[i];
			if (vertexIndex >= mesh.vertices.size()) {
				continue;
			}
			const DirectX::XMFLOAT2& uv = mesh.vertices[vertexIndex].texcoord;
			if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
				continue;
			}
			minU = (std::min)(minU, uv.x);
			minV = (std::min)(minV, uv.y);
			maxU = (std::max)(maxU, uv.x);
			maxV = (std::max)(maxV, uv.y);
			any = true;
		}
		if (!any) {
			return false;
		}
		outUvRect = { minU, minV, maxU, maxV };
		return true;
	}

	struct ObjUvRangeDiagnostics {
		DirectX::XMFLOAT4 rect = { 0.0f, 0.0f, 1.0f, 1.0f };
		uint32_t sampledIndexRefs = 0;
		uint32_t outOfUnitIndexRefs = 0;
		bool valid = false;
	};

	ObjUvRangeDiagnostics ComputeIndexRangeUvDiagnostics(
		const PrimitiveMeshData& mesh,
		uint32_t startIndex,
		uint32_t indexCount) {
		ObjUvRangeDiagnostics diag = {};
		if (indexCount == 0 || startIndex >= mesh.indices.size()) {
			return diag;
		}
		const uint32_t endIndex = (std::min)(static_cast<uint32_t>(mesh.indices.size()), startIndex + indexCount);
		float minU = (std::numeric_limits<float>::max)();
		float minV = (std::numeric_limits<float>::max)();
		float maxU = -(std::numeric_limits<float>::max)();
		float maxV = -(std::numeric_limits<float>::max)();
		for (uint32_t i = startIndex; i < endIndex; ++i) {
			const uint32_t vertexIndex = mesh.indices[i];
			if (vertexIndex >= mesh.vertices.size()) {
				continue;
			}
			const DirectX::XMFLOAT2& uv = mesh.vertices[vertexIndex].texcoord;
			if (!std::isfinite(uv.x) || !std::isfinite(uv.y)) {
				continue;
			}
			minU = (std::min)(minU, uv.x);
			minV = (std::min)(minV, uv.y);
			maxU = (std::max)(maxU, uv.x);
			maxV = (std::max)(maxV, uv.y);
			++diag.sampledIndexRefs;
			if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f) {
				++diag.outOfUnitIndexRefs;
			}
		}
		if (diag.sampledIndexRefs == 0) {
			return diag;
		}
		diag.valid = true;
		diag.rect = { minU, minV, maxU, maxV };
		return diag;
	}

	bool UvRectUsesOutOfUnitRange(const DirectX::XMFLOAT4& rect) {
		constexpr float kUvEpsilon = 0.001f;
		return rect.x < -kUvEpsilon || rect.y < -kUvEpsilon ||
			rect.z > 1.0f + kUvEpsilon || rect.w > 1.0f + kUvEpsilon;
	}

	bool UvRectLooksLikeAtlasSubrect(const DirectX::XMFLOAT4& rect) {
		constexpr float kUvEpsilon = 0.001f;
		const float width = rect.z - rect.x;
		const float height = rect.w - rect.y;
		if (width <= 0.0f || height <= 0.0f) {
			return false;
		}
		const bool startsInsideAtlas = rect.x > kUvEpsilon || rect.y > kUvEpsilon;
		const bool endsInsideAtlas = rect.z < 1.0f - kUvEpsilon || rect.w < 1.0f - kUvEpsilon;
		return startsInsideAtlas || endsInsideAtlas;
	}

	DirectX::XMFLOAT4 MakeSafeTextureUvClampRect(const DirectX::XMFLOAT4& rect) {
		float minU = (std::min)(rect.x, rect.z);
		float minV = (std::min)(rect.y, rect.w);
		float maxU = (std::max)(rect.x, rect.z);
		float maxV = (std::max)(rect.y, rect.w);
		minU = (std::max)(0.0f, (std::min)(minU, 1.0f));
		minV = (std::max)(0.0f, (std::min)(minV, 1.0f));
		maxU = (std::max)(0.0f, (std::min)(maxU, 1.0f));
		maxV = (std::max)(0.0f, (std::min)(maxV, 1.0f));
		if (maxU < minU) {
			std::swap(minU, maxU);
		}
		if (maxV < minV) {
			std::swap(minV, maxV);
		}
		const float spanU = maxU - minU;
		const float spanV = maxV - minV;
		const float insetU = (std::min)(spanU * 0.0025f, 0.0025f);
		const float insetV = (std::min)(spanV * 0.0025f, 0.0025f);
		if (spanU > 0.001f) {
			minU += insetU;
			maxU -= insetU;
		}
		if (spanV > 0.001f) {
			minV += insetV;
			maxV -= insetV;
		}
		if (maxU < minU) {
			const float center = (minU + maxU) * 0.5f;
			minU = maxU = center;
		}
		if (maxV < minV) {
			const float center = (minV + maxV) * 0.5f;
			minV = maxV = center;
		}
		return { minU, minV, maxU, maxV };
	}

	uint32_t ClampMeshUvsToRect(
		PrimitiveMeshData& mesh,
		uint32_t startIndex,
		uint32_t indexCount,
		const DirectX::XMFLOAT4& rect) {
		if (indexCount == 0 || startIndex >= mesh.indices.size()) {
			return 0;
		}
		const uint32_t endIndex = (std::min)(static_cast<uint32_t>(mesh.indices.size()), startIndex + indexCount);
		uint32_t changed = 0;
		for (uint32_t i = startIndex; i < endIndex; ++i) {
			const uint32_t vertexIndex = mesh.indices[i];
			if (vertexIndex >= mesh.vertices.size()) {
				continue;
			}
			DirectX::XMFLOAT2& uv = mesh.vertices[vertexIndex].texcoord;
			const float oldU = uv.x;
			const float oldV = uv.y;
			uv.x = (std::max)(rect.x, (std::min)(uv.x, rect.z));
			uv.y = (std::max)(rect.y, (std::min)(uv.y, rect.w));
			if (std::fabs(oldU - uv.x) > 0.000001f || std::fabs(oldV - uv.y) > 0.000001f) {
				++changed;
			}
		}
		return changed;
	}

	bool ComputeIndexRangeBounds(
		const PrimitiveMeshData& mesh,
		uint32_t startIndex,
		uint32_t indexCount,
		DirectX::XMFLOAT3& outCenter,
		DirectX::XMFLOAT3& outHalfExtents) {
		if (indexCount == 0 || startIndex >= mesh.indices.size()) {
			return false;
		}
		const uint32_t endIndex = (std::min)(static_cast<uint32_t>(mesh.indices.size()), startIndex + indexCount);
		DirectX::XMFLOAT3 minBounds = {
			(std::numeric_limits<float>::max)(),
			(std::numeric_limits<float>::max)(),
			(std::numeric_limits<float>::max)()
		};
		DirectX::XMFLOAT3 maxBounds = {
			-(std::numeric_limits<float>::max)(),
			-(std::numeric_limits<float>::max)(),
			-(std::numeric_limits<float>::max)()
		};
		bool any = false;
		for (uint32_t i = startIndex; i < endIndex; ++i) {
			const uint32_t vertexIndex = mesh.indices[i];
			if (vertexIndex >= mesh.vertices.size()) {
				continue;
			}
			const DirectX::XMFLOAT3& p = mesh.vertices[vertexIndex].position;
			minBounds.x = (std::min)(minBounds.x, p.x);
			minBounds.y = (std::min)(minBounds.y, p.y);
			minBounds.z = (std::min)(minBounds.z, p.z);
			maxBounds.x = (std::max)(maxBounds.x, p.x);
			maxBounds.y = (std::max)(maxBounds.y, p.y);
			maxBounds.z = (std::max)(maxBounds.z, p.z);
			any = true;
		}
		if (!any) {
			return false;
		}
		outCenter = {
			(minBounds.x + maxBounds.x) * 0.5f,
			(minBounds.y + maxBounds.y) * 0.5f,
			(minBounds.z + maxBounds.z) * 0.5f
		};
		outHalfExtents = {
			(std::max)(0.025f, (maxBounds.x - minBounds.x) * 0.5f),
			(std::max)(0.025f, (maxBounds.y - minBounds.y) * 0.5f),
			(std::max)(0.025f, (maxBounds.z - minBounds.z) * 0.5f)
		};
		return true;
	}

	PrimitiveMeshCollisionPart MakeMeshCollisionPart(
		const PrimitiveMeshData& mesh,
		uint32_t startIndex,
		uint32_t indexCount,
		const std::string& rawName) {
		PrimitiveMeshCollisionPart part = {};
		part.startIndex = startIndex;
		part.indexCount = indexCount;
		part.name = rawName.empty() ? "OBJPart" : rawName;
		ComputeIndexRangeBounds(mesh, startIndex, indexCount, part.localCenter, part.localHalfExtents);
		return part;
	}

	void PrintObjImportDiagnostics(
		const wchar_t* path,
		const PrimitiveMeshData& mesh,
		const ObjMeshLoadStats& stats,
		const std::vector<ObjMtlMaterial>& materialLibrary,
		bool flipTextureV) {
		if (!ShouldPrintObjImportDiagnostics(path)) {
			return;
		}
		printf("[ObjImport][Ancient] begin path='%s'\n", WideToUtf8Path(path ? std::wstring(path) : std::wstring()).c_str());
		printf("[ObjImport][Ancient] source positions=%zu uvs=%zu normals=%zu faces=%zu tris=%zu vertices=%zu indices=%zu materialSlots=%zu collisionParts=%zu mtls=%zu flipV=%d\n",
			stats.sourcePositions,
			stats.sourceTexcoords,
			stats.sourceNormals,
			stats.faceCount,
			stats.triangleCount,
			mesh.vertices.size(),
			mesh.indices.size(),
			mesh.materialSlots.size(),
			mesh.collisionParts.size(),
			materialLibrary.size(),
			flipTextureV ? 1 : 0);
		for (size_t i = 0; i < materialLibrary.size(); ++i) {
			const ObjMtlMaterial& material = materialLibrary[i];
			printf("[ObjImport][Ancient][MTL %zu] name='%s' clampFromMtl=%d color=(%.3f,%.3f,%.3f,%.3f) diffuse='%s' normal='%s' rough='%s' metal='%s' ao='%s' emissive='%s'\n",
				i,
				material.name.c_str(),
				material.clampTextureUv ? 1 : 0,
				material.baseColor.x,
				material.baseColor.y,
				material.baseColor.z,
				material.baseColor.w,
				WideToUtf8Path(material.diffuseTexturePath).c_str(),
				WideToUtf8Path(material.normalTexturePath).c_str(),
				WideToUtf8Path(material.roughnessTexturePath).c_str(),
				WideToUtf8Path(material.metallicTexturePath).c_str(),
				WideToUtf8Path(material.aoTexturePath).c_str(),
				WideToUtf8Path(material.emissiveTexturePath).c_str());
		}
		for (size_t i = 0; i < mesh.materialSlots.size(); ++i) {
			const PrimitiveMeshMaterialSlot& slot = mesh.materialSlots[i];
			const ObjUvRangeDiagnostics uv = ComputeIndexRangeUvDiagnostics(mesh, slot.startIndex, slot.indexCount);
			const bool hasTexture = MaterialSlotHasTexture(slot);
			const bool outOfUnit = uv.valid && UvRectUsesOutOfUnitRange(uv.rect);
			const bool atlasSubrect = uv.valid && UvRectLooksLikeAtlasSubrect(uv.rect);
			const bool startGreaterThanZero = uv.valid && (uv.rect.x > 0.001f || uv.rect.y > 0.001f);
			const bool startGreaterThanOne = uv.valid && (uv.rect.x > 1.001f || uv.rect.y > 1.001f);
			const bool clampRectOutsideUnit = slot.textureUvClampRect.x < -0.001f ||
				slot.textureUvClampRect.y < -0.001f ||
				slot.textureUvClampRect.z > 1.001f ||
				slot.textureUvClampRect.w > 1.001f;
			printf("[ObjImport][Ancient][Slot %zu] mat='%s' start=%u count=%u tris=%u hasTex=%d clamp=%d uvValid=%d uvRect=(%.4f,%.4f)-(%.4f,%.4f) span=(%.4f,%.4f) outRefs=%u/%u outOfUnit=%d atlasSubrect=%d start>0=%d start>1=%d clampRect=(%.4f,%.4f)-(%.4f,%.4f) clampRectOutsideUnit=%d\n",
				i,
				slot.materialName.c_str(),
				slot.startIndex,
				slot.indexCount,
				slot.indexCount / 3,
				hasTexture ? 1 : 0,
				slot.clampTextureUv ? 1 : 0,
				uv.valid ? 1 : 0,
				uv.rect.x,
				uv.rect.y,
				uv.rect.z,
				uv.rect.w,
				uv.rect.z - uv.rect.x,
				uv.rect.w - uv.rect.y,
				uv.outOfUnitIndexRefs,
				uv.sampledIndexRefs,
				outOfUnit ? 1 : 0,
				atlasSubrect ? 1 : 0,
				startGreaterThanZero ? 1 : 0,
				startGreaterThanOne ? 1 : 0,
				slot.textureUvClampRect.x,
				slot.textureUvClampRect.y,
				slot.textureUvClampRect.z,
				slot.textureUvClampRect.w,
				clampRectOutsideUnit ? 1 : 0);
			printf("[ObjImport][Ancient][Slot %zu] textures base='%s' normal='%s' rough='%s' metal='%s' ao='%s' emissive='%s'\n",
				i,
				WideToUtf8Path(slot.baseColorTexturePath).c_str(),
				WideToUtf8Path(slot.normalTexturePath).c_str(),
				WideToUtf8Path(slot.roughnessTexturePath).c_str(),
				WideToUtf8Path(slot.metallicTexturePath).c_str(),
				WideToUtf8Path(slot.aoTexturePath).c_str(),
				WideToUtf8Path(slot.emissiveTexturePath).c_str());
			if (slot.clampTextureUv && clampRectOutsideUnit) {
				printf("[ObjImport][Ancient][Slot %zu][WARN] clamp rect is outside 0..1. With a wrap sampler this can still wrap into neighboring atlas tiles; this is a likely cause of 'other tile' bleeding.\n", i);
			}
		}
		for (size_t i = 0; i < mesh.collisionParts.size(); ++i) {
			const PrimitiveMeshCollisionPart& part = mesh.collisionParts[i];
			printf("[ObjImport][Ancient][Collision %zu] name='%s' start=%u count=%u center=(%.3f,%.3f,%.3f) half=(%.3f,%.3f,%.3f)\n",
				i,
				part.name.c_str(),
				part.startIndex,
				part.indexCount,
				part.localCenter.x,
				part.localCenter.y,
				part.localCenter.z,
				part.localHalfExtents.x,
				part.localHalfExtents.y,
				part.localHalfExtents.z);
		}
		printf("[ObjImport][Ancient] end\n");
		std::fflush(stdout);
	}

	PrimitiveMeshVertex MakeVertex(
		const ObjFaceIndex& index,
		const std::vector<XMFLOAT3>& positions,
		const std::vector<XMFLOAT2>& texcoords,
		const std::vector<XMFLOAT3>& normals) {
		PrimitiveMeshVertex vertex = {};
		if (index.position >= 0) {
			vertex.position = positions[static_cast<size_t>(index.position)];
		}
		if (index.texcoord >= 0) {
			vertex.texcoord = texcoords[static_cast<size_t>(index.texcoord)];
		}
		if (index.normal >= 0) {
			vertex.normal = Normalize3(normals[static_cast<size_t>(index.normal)], { 0.0f, 1.0f, 0.0f });
		}
		else {
			vertex.normal = { 0.0f, 1.0f, 0.0f };
		}
		vertex.tangent = { 1.0f, 0.0f, 0.0f, 1.0f };
		return vertex;
	}

	XMFLOAT4 ComputeTriangleTangent(
		const PrimitiveMeshVertex& a,
		const PrimitiveMeshVertex& b,
		const PrimitiveMeshVertex& c,
		const XMFLOAT3& normal) {
		const XMFLOAT3 edge1 = Sub3(b.position, a.position);
		const XMFLOAT3 edge2 = Sub3(c.position, a.position);
		const float du1 = b.texcoord.x - a.texcoord.x;
		const float dv1 = b.texcoord.y - a.texcoord.y;
		const float du2 = c.texcoord.x - a.texcoord.x;
		const float dv2 = c.texcoord.y - a.texcoord.y;
		const float denom = du1 * dv2 - du2 * dv1;
		XMFLOAT3 tangent = {};
		if (std::fabs(denom) > 0.0000001f) {
			const float inv = 1.0f / denom;
			tangent = {
				(edge1.x * dv2 - edge2.x * dv1) * inv,
				(edge1.y * dv2 - edge2.y * dv1) * inv,
				(edge1.z * dv2 - edge2.z * dv1) * inv
			};
		}
		else {
			const XMFLOAT3 axis = std::fabs(normal.y) < 0.9f ? XMFLOAT3{ 0.0f, 1.0f, 0.0f } : XMFLOAT3{ 1.0f, 0.0f, 0.0f };
			tangent = Cross3(axis, normal);
		}
		tangent = Normalize3(tangent, { 1.0f, 0.0f, 0.0f });
		return { tangent.x, tangent.y, tangent.z, 1.0f };
	}

	void AddTriangle(
		const ObjFaceIndex& ia,
		const ObjFaceIndex& ib,
		const ObjFaceIndex& ic,
		const std::vector<XMFLOAT3>& positions,
		const std::vector<XMFLOAT2>& texcoords,
		const std::vector<XMFLOAT3>& normals,
		PrimitiveMeshData& outMesh,
		ObjMeshLoadStats& stats) {
		if (ia.position < 0 || ib.position < 0 || ic.position < 0) {
			return;
		}
		PrimitiveMeshVertex a = MakeVertex(ia, positions, texcoords, normals);
		PrimitiveMeshVertex b = MakeVertex(ib, positions, texcoords, normals);
		PrimitiveMeshVertex c = MakeVertex(ic, positions, texcoords, normals);
		const XMFLOAT3 faceNormal = Normalize3(Cross3(Sub3(b.position, a.position), Sub3(c.position, a.position)), { 0.0f, 1.0f, 0.0f });
		if (ia.normal < 0) a.normal = faceNormal;
		if (ib.normal < 0) b.normal = faceNormal;
		if (ic.normal < 0) c.normal = faceNormal;
		const XMFLOAT3 normalSum = {
			a.normal.x + b.normal.x + c.normal.x,
			a.normal.y + b.normal.y + c.normal.y,
			a.normal.z + b.normal.z + c.normal.z
		};
		const XMFLOAT3 tangentNormal = Normalize3(normalSum, faceNormal);
		const XMFLOAT4 tangent = ComputeTriangleTangent(a, b, c, tangentNormal);
		a.tangent = tangent;
		b.tangent = tangent;
		c.tangent = tangent;
		const uint32_t baseIndex = static_cast<uint32_t>(outMesh.vertices.size());
		outMesh.vertices.push_back(a);
		outMesh.vertices.push_back(b);
		outMesh.vertices.push_back(c);
		outMesh.indices.push_back(baseIndex + 0);
		outMesh.indices.push_back(baseIndex + 1);
		outMesh.indices.push_back(baseIndex + 2);
		++stats.triangleCount;
	}
}

bool LoadObjMeshData(const wchar_t* path, PrimitiveMeshData& outMesh, ObjMeshLoadStats* outStats) {
	outMesh = {};
	ObjMeshLoadStats stats = {};
	if (!path || path[0] == L'\0') {
		if (outStats) {
			*outStats = stats;
		}
		return false;
	}
	FILE* file = nullptr;
	if (_wfopen_s(&file, path, L"rb") != 0 || !file) {
		if (outStats) {
			*outStats = stats;
		}
		return false;
	}

	std::vector<XMFLOAT3> positions;
	std::vector<XMFLOAT2> texcoords;
	std::vector<XMFLOAT3> normals;
	const std::wstring objDirectory = ParentDirectoryOf(path);
	std::string firstUseMaterialName;
	std::string currentMaterialName;
	std::string currentCollisionPartName;
	uint32_t currentMaterialStartIndex = 0;
	uint32_t currentCollisionPartStartIndex = 0;
	bool sawObjectOrGroupBoundary = false;
	const bool flipTextureV = GetObjImportFlipVFlag();
	std::vector<ObjMtlMaterial> materialLibrary;
	positions.reserve(1024);
	texcoords.reserve(1024);
	normals.reserve(1024);

	auto flushMaterialSlot = [&]() {
		const uint32_t currentIndexCount = static_cast<uint32_t>(outMesh.indices.size());
		if (currentIndexCount <= currentMaterialStartIndex) {
			currentMaterialStartIndex = currentIndexCount;
			return;
		}
		const ObjMtlMaterial* material = FindMtlMaterial(materialLibrary, currentMaterialName, currentMaterialName.empty());
		PrimitiveMeshMaterialSlot slot = MakeMeshMaterialSlot(
			currentMaterialStartIndex,
			currentIndexCount - currentMaterialStartIndex,
			currentMaterialName,
			material);
		DirectX::XMFLOAT4 uvRect = {};
		if (ComputeIndexRangeUvBounds(outMesh, slot.startIndex, slot.indexCount, uvRect)) {
			const bool hasTexture = MaterialSlotHasTexture(slot);
			const bool outOfUnit = UvRectUsesOutOfUnitRange(uvRect);
			const bool atlasSubrect = UvRectLooksLikeAtlasSubrect(uvRect);
			if (hasTexture && (outOfUnit || atlasSubrect)) {
				// OBJ UVs are legal outside 0..1 for tiling, but atlas-authored props
				// often put each material on a sub-rectangle of a shared texture. In
				// that case wrapping samples neighboring tiles, so clamp to the slot's
				// own UV bounds rather than the whole texture.
				slot.clampTextureUv = true;
			}
			slot.textureUvClampRect = slot.clampTextureUv
				? MakeSafeTextureUvClampRect(uvRect)
				: uvRect;
			if (slot.clampTextureUv) {
				ClampMeshUvsToRect(outMesh, slot.startIndex, slot.indexCount, slot.textureUvClampRect);
			}
			if (outOfUnit) {
				++stats.uvOutOfUnitMaterialSlots;
			}
			if (hasTexture && atlasSubrect) {
				++stats.uvSubrectMaterialSlots;
			}
		}
		if (slot.clampTextureUv) {
			++stats.clampTextureMaterialSlots;
		}
		outMesh.materialSlots.push_back(slot);
		currentMaterialStartIndex = currentIndexCount;
	};

	auto flushCollisionPart = [&]() {
		const uint32_t currentIndexCount = static_cast<uint32_t>(outMesh.indices.size());
		if (currentIndexCount <= currentCollisionPartStartIndex) {
			currentCollisionPartStartIndex = currentIndexCount;
			return;
		}
		constexpr size_t kMaxObjAutoCollisionParts = 128;
		if (outMesh.collisionParts.size() < kMaxObjAutoCollisionParts) {
			const std::string partName = !currentCollisionPartName.empty()
				? currentCollisionPartName
				: (!currentMaterialName.empty() ? currentMaterialName : "OBJPart");
			outMesh.collisionParts.push_back(MakeMeshCollisionPart(
				outMesh,
				currentCollisionPartStartIndex,
				currentIndexCount - currentCollisionPartStartIndex,
				partName));
		}
		currentCollisionPartStartIndex = currentIndexCount;
	};

	char line[16384] = {};
	while (std::fgets(line, sizeof(line), file)) {
		if (line[0] == '#' || line[0] == '\0') {
			continue;
		}
		std::istringstream stream(line);
		std::string token;
		stream >> token;
		if (token == "v") {
			XMFLOAT3 value = {};
			if (stream >> value.x >> value.y >> value.z) {
				positions.push_back(value);
			}
		}
		else if (token == "vt") {
			XMFLOAT2 value = {};
			if (stream >> value.x >> value.y) {
				if (flipTextureV) {
					value.y = 1.0f - value.y;
				}
				texcoords.push_back(value);
			}
		}
		else if (token == "vn") {
			XMFLOAT3 value = {};
			if (stream >> value.x >> value.y >> value.z) {
				normals.push_back(Normalize3(value, { 0.0f, 1.0f, 0.0f }));
			}
		}
		else if (token == "mtllib") {
			std::string mtlName;
			std::getline(stream, mtlName);
			mtlName = TrimString(mtlName);
			const std::vector<std::string> libraryNames = ExtractMtlLibraryNames(objDirectory, mtlName);
			size_t materialCountBefore = materialLibrary.size();
			for (const std::string& libraryName : libraryNames) {
				AppendMtlMaterials(path, libraryName, materialLibrary);
			}
			stats.hasMaterialLibrary = stats.hasMaterialLibrary || materialLibrary.size() > materialCountBefore;
			ApplyFirstMatchingMtlMaterialToStats(materialLibrary, firstUseMaterialName, stats);
		}
		else if (token == "o" || token == "g") {
			std::string objectName;
			std::getline(stream, objectName);
			objectName = TrimNameOrPathRest(objectName);
			flushCollisionPart();
			currentCollisionPartName = objectName.empty() ? (token == "o" ? "Object" : "Group") : objectName;
			sawObjectOrGroupBoundary = true;
		}
		else if (token == "usemtl") {
			std::string materialName;
			std::getline(stream, materialName);
			materialName = TrimNameOrPathRest(materialName);
			flushMaterialSlot();
			if (!sawObjectOrGroupBoundary) {
				flushCollisionPart();
				currentCollisionPartName = materialName;
			}
			currentMaterialName = materialName;
			if (firstUseMaterialName.empty() && !materialName.empty()) {
				firstUseMaterialName = materialName;
				if (!materialLibrary.empty()) {
					ApplyFirstMatchingMtlMaterialToStats(materialLibrary, firstUseMaterialName, stats);
				}
			}
		}
		else if (token == "f") {
			std::vector<ObjFaceIndex> face;
			std::string faceToken;
			while (stream >> faceToken) {
				face.push_back(ParseFaceIndex(faceToken, positions.size(), texcoords.size(), normals.size()));
			}
			if (face.size() >= 3) {
				++stats.faceCount;
				for (size_t i = 1; i + 1 < face.size(); ++i) {
					AddTriangle(face[0], face[i], face[i + 1], positions, texcoords, normals, outMesh, stats);
				}
			}
		}
	}
	flushMaterialSlot();
	flushCollisionPart();
	std::fclose(file);

	stats.sourcePositions = positions.size();
	stats.sourceTexcoords = texcoords.size();
	stats.sourceNormals = normals.size();
	stats.materialSlotCount = outMesh.materialSlots.size();
	stats.collisionPartCount = outMesh.collisionParts.size();
	if (stats.materialName.empty() && !materialLibrary.empty()) {
		ApplyFirstMatchingMtlMaterialToStats(materialLibrary, firstUseMaterialName, stats);
	}
	PrintObjImportDiagnostics(path, outMesh, stats, materialLibrary, flipTextureV);
	if (outStats) {
		*outStats = stats;
	}
	return !outMesh.vertices.empty() && !outMesh.indices.empty();
}
