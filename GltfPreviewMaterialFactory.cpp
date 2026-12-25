/*
Interview Review Notes / 面接レビュー注釈
JP: アセットとコンテンツの読み込み層です。デモ時も元アセットを壊さないことを安全条件にしています。
EN: Asset and content loading layer. Demo workflows keep original assets non-mutated as a safety rule.
Focus: asset and content pipeline.
*/

#include "GltfPreviewMaterialFactory.h"
#include "IsekaiSiegeAssetLoadTrace.h"
#include "Material.h"
#include "RendererCleanup.h"
#include "RuntimeEnvironment.h"
#include "Utils.h"

#include <Windows.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

static std::wstring GetParentDirectory(const std::wstring& path) {
	const size_t slash = path.find_last_of(L"/\\");
	if (slash == std::wstring::npos) {
		return L".";
	}
	return path.substr(0, slash);
}

static std::wstring Utf8ToWide(const std::string& text) {
	if (text.empty()) {
		return {};
	}
	const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
	if (length <= 0) {
		return {};
	}
	std::wstring wide(length - 1, L'\0');
	MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, &wide[0], length);
	return wide;
}

static std::string ToLowerAsciiLocal(const std::string& text) {
	std::string lower = text;
	for (char& c : lower) {
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	}
	return lower;
}

static bool ContainsAnyTokenLocal(const std::string& text, const char* const* tokens, size_t tokenCount) {
	for (size_t i = 0; i < tokenCount; ++i) {
		if (tokens[i] && text.find(tokens[i]) != std::string::npos) {
			return true;
		}
	}
	return false;
}

static float Clamp01Local(float value) {
	return (std::max)(0.0f, (std::min)(1.0f, value));
}

static bool IsAbsolutePath(const std::wstring& path) {
	if (path.size() >= 2 && path[1] == L':') {
		return true;
	}
	return path.size() >= 2 && ((path[0] == L'\\' && path[1] == L'\\') || path[0] == L'/');
}

static int HexValue(char ch) {
	if (ch >= '0' && ch <= '9') {
		return ch - '0';
	}
	if (ch >= 'a' && ch <= 'f') {
		return ch - 'a' + 10;
	}
	if (ch >= 'A' && ch <= 'F') {
		return ch - 'A' + 10;
	}
	return -1;
}

static std::string DecodeUriEscapes(const std::string& uri) {
	std::string decoded;
	decoded.reserve(uri.size());
	for (size_t i = 0; i < uri.size(); ++i) {
		if (uri[i] == '%' && i + 2 < uri.size()) {
			const int hi = HexValue(uri[i + 1]);
			const int lo = HexValue(uri[i + 2]);
			if (hi >= 0 && lo >= 0) {
				decoded.push_back(static_cast<char>((hi << 4) | lo));
				i += 2;
				continue;
			}
		}
		decoded.push_back(uri[i]);
	}
	return decoded;
}

static std::wstring ResolveExternalImagePath(const std::wstring& baseDirectory, const std::string& uri) {
	std::wstring wideUri = Utf8ToWide(DecodeUriEscapes(uri));
	if (wideUri.empty()) {
		return {};
	}
	if (IsAbsolutePath(wideUri)) {
		return wideUri;
	}
	if (baseDirectory.empty() || baseDirectory == L".") {
		return wideUri;
	}
	return baseDirectory + L"/" + wideUri;
}

static std::vector<unsigned char> ReadBinaryFile(const std::wstring& path) {
	FILE* file = nullptr;
	if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file) {
		return {};
	}
	_fseeki64(file, 0, SEEK_END);
	const __int64 size = _ftelli64(file);
	_fseeki64(file, 0, SEEK_SET);
	if (size <= 0) {
		fclose(file);
		return {};
	}
	std::vector<unsigned char> bytes(static_cast<size_t>(size));
	const size_t readBytes = fread(bytes.data(), 1, bytes.size(), file);
	fclose(file);
	if (readBytes != bytes.size()) {
		return {};
	}
	return bytes;
}

static int DecodeBase64Char(char ch) {
	if (ch >= 'A' && ch <= 'Z') {
		return ch - 'A';
	}
	if (ch >= 'a' && ch <= 'z') {
		return ch - 'a' + 26;
	}
	if (ch >= '0' && ch <= '9') {
		return ch - '0' + 52;
	}
	if (ch == '+') {
		return 62;
	}
	if (ch == '/') {
		return 63;
	}
	return -1;
}

static std::vector<unsigned char> DecodeBase64Payload(const std::string& payload) {
	std::vector<unsigned char> out;
	uint32_t accumulator = 0;
	int bits = 0;
	for (char ch : payload) {
		if (std::isspace(static_cast<unsigned char>(ch))) {
			continue;
		}
		if (ch == '=') {
			break;
		}
		const int value = DecodeBase64Char(ch);
		if (value < 0) {
			return {};
		}
		accumulator = (accumulator << 6) | static_cast<uint32_t>(value);
		bits += 6;
		if (bits >= 8) {
			bits -= 8;
			out.push_back(static_cast<unsigned char>((accumulator >> bits) & 0xffu));
		}
	}
	return out;
}

static std::vector<unsigned char> DecodeGltfDataUriBytes(const std::string& uri, const char* label, int imageIndex) {
	const size_t comma = uri.find(',');
	if (comma == std::string::npos) {
		printf("[Scene] GLTF texture '%s' image=%d has malformed data URI.\n", label, imageIndex);
		return {};
	}
	const std::string header = ToLowerAsciiLocal(uri.substr(0, comma));
	if (header.find(";base64") == std::string::npos) {
		printf("[Scene] GLTF texture '%s' image=%d uses non-base64 data URI; percent-decoded data URIs are not supported yet.\n",
			label,
			imageIndex);
		return {};
	}
	std::vector<unsigned char> bytes = DecodeBase64Payload(uri.substr(comma + 1));
	if (bytes.empty()) {
		printf("[Scene] GLTF texture '%s' image=%d data URI base64 decode failed.\n", label, imageIndex);
	}
	return bytes;
}

static ImageData* LoadGltfImageData(const std::vector<CgltfImageData>& images, int imageIndex, const std::wstring& baseDirectory, const char* label) {
	if (imageIndex < 0 || imageIndex >= static_cast<int>(images.size())) {
		return nullptr;
	}
	const CgltfImageData& image = images[imageIndex];
	if (!image.bytes.empty()) {
		return LoadImageDataFromMemory(image.bytes.data(), static_cast<int>(image.bytes.size()));
	}
	if (image.uri.empty()) {
		return nullptr;
	}
	if (image.uri.rfind("data:", 0) == 0) {
		std::vector<unsigned char> bytes = DecodeGltfDataUriBytes(image.uri, label, imageIndex);
		return bytes.empty() ? nullptr : LoadImageDataFromMemory(bytes.data(), static_cast<int>(bytes.size()));
	}

	const std::wstring imagePath = ResolveExternalImagePath(baseDirectory, image.uri);
	std::vector<unsigned char> bytes = ReadBinaryFile(imagePath);
	if (bytes.empty()) {
		printf("[Scene] Failed to read external GLTF texture '%s' image=%d path='%ls'\n",
			label,
			imageIndex,
			imagePath.c_str());
		return nullptr;
	}
	return LoadImageDataFromMemory(bytes.data(), static_cast<int>(bytes.size()));
}

static TextureMipGenerationMode SelectGltfMipMode(const char* label) {
	if (!label) {
		return TextureMipGenerationMode::Linear;
	}
	std::string lower = ToLowerAsciiLocal(label);
	if (lower.find("normal") != std::string::npos) {
		return TextureMipGenerationMode::NormalMap;
	}
	if (lower.find("base") != std::string::npos ||
		lower.find("diffuse") != std::string::npos ||
		lower.find("emissive") != std::string::npos ||
		lower.find("specularcolor") != std::string::npos ||
		lower.find("specularglossiness") != std::string::npos) {
		return TextureMipGenerationMode::SrgbColor;
	}
	return TextureMipGenerationMode::Linear;
}

enum class GltfLinearRgbaMipBackend { Unverified, BaseOnly, Cpu, Gpu };

static ID3D12Resource* CreateGltfTextureFromImageData(
	ID3D12GraphicsCommandList* cmd,
	ImageData* imageData,
	DXGI_FORMAT& format,
	TextureMipGenerationMode mipMode,
	const GltfPreviewMaterialFactoryConfig& config,
	GltfLinearRgbaMipBackend& verifiedBackend) {
	verifiedBackend = GltfLinearRgbaMipBackend::Unverified;
	const bool exactLinearRgba = imageData && imageData->mPixelData &&
		mipMode == TextureMipGenerationMode::Linear && imageData->mDXGI_FORMAT == DXGI_FORMAT_R8G8B8A8_UNORM &&
		imageData->mBPP == 32 && imageData->mImageWidth > 0 && imageData->mImageHeight > 0 &&
		static_cast<std::int64_t>(imageData->mImageWidth) * 4 == imageData->mBPR &&
		static_cast<std::int64_t>(imageData->mBPR) * imageData->mImageHeight == imageData->mPixelDataLen;
	GltfLinearRgbaMipBackend backend = GltfLinearRgbaMipBackend::BaseOnly;
	ID3D12Resource* texture = nullptr;
	if (!config.textureMips || mipMode == TextureMipGenerationMode::None) {
		texture = CreateTexture2DFromImageData(cmd, imageData, format);
	}
	else {
		if (config.textureGpuMips) {
			texture = CreateTexture2DFromImageDataWithGpuMips(cmd, imageData, format, mipMode);
			if (texture) backend = GltfLinearRgbaMipBackend::Gpu;
		}
		if (!texture) {
			texture = CreateTexture2DFromImageDataWithMips(cmd, imageData, format, mipMode);
			backend = GltfLinearRgbaMipBackend::Cpu;
		}
	}
	if (texture && exactLinearRgba && format == DXGI_FORMAT_R8G8B8A8_UNORM) {
		const auto desc = texture->GetDesc();
		if (desc.MipLevels == 1) verifiedBackend = GltfLinearRgbaMipBackend::BaseOnly;
		else if (desc.MipLevels > 1 && backend != GltfLinearRgbaMipBackend::BaseOnly) verifiedBackend = backend;
	}
	return texture;
}

struct GltfMaterialTextureCacheEntry {
	ID3D12Resource* texture = nullptr;
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	int mipLevels = 1;
	GltfLinearRgbaMipBackend linearRgbaMipBackend = GltfLinearRgbaMipBackend::Unverified;
};

struct GltfMaterialTextureCache {
	std::unordered_map<std::string, GltfMaterialTextureCacheEntry> entries;
	std::vector<ID3D12Resource*> ownedTextures;
	int hits = 0;
	int misses = 0;
};

static std::string MakeGltfTextureCacheKey(
	const char* prefix,
	int imageIndex,
	TextureMipGenerationMode mipMode,
	const GltfPreviewMaterialFactoryConfig& config) {
	char key[128] = {};
	snprintf(key,
		sizeof(key),
		"%s:%d:mip=%d:texMips=%d:gpu=%d",
		prefix ? prefix : "texture",
		imageIndex,
		static_cast<int>(mipMode),
		config.textureMips ? 1 : 0,
		config.textureGpuMips ? 1 : 0);
	return key;
}

static int GetTextureMipLevelCount(ID3D12Resource* texture) {
	if (!texture) {
		return 1;
	}
	const D3D12_RESOURCE_DESC desc = texture->GetDesc();
	return (std::max)(1, static_cast<int>(desc.MipLevels));
}

static bool TrySetGltfTexture(
	ID3D12GraphicsCommandList* cmd,
	Material* material,
	int textureSlot,
	const std::vector<CgltfImageData>& images,
	int imageIndex,
	const std::wstring& baseDirectory,
	const char* label,
	const GltfPreviewMaterialFactoryConfig& config,
	GltfMaterialTextureCache* textureCache) {
	if (!cmd || !material || imageIndex < 0 || imageIndex >= static_cast<int>(images.size())) {
		return false;
	}
	const CgltfImageData& image = images[imageIndex];
	const TextureMipGenerationMode mipMode = SelectGltfMipMode(label);
	const bool srgbView = config.authoredStaticPbr && mipMode == TextureMipGenerationMode::SrgbColor;
	const std::string cacheKey = MakeGltfTextureCacheKey(srgbView ? "texture-srgb" : "texture", imageIndex, mipMode, config);
	if (textureCache) {
		const auto found = textureCache->entries.find(cacheKey);
		if (found != textureCache->entries.end() && found->second.texture) {
			++textureCache->hits;
			material->SetTexture(textureSlot, found->second.format, found->second.texture, found->second.mipLevels, GpuResourceOwnership::Borrowed);
			if (config.textureLog) {
				printf("[Scene] Reused GLTF texture '%s' image=%d slot=t%d cacheKey='%s'\n",
					label,
					imageIndex,
					textureSlot,
					cacheKey.c_str());
			}
			return true;
		}
		++textureCache->misses;
	}
	IsekaiSiegeAssetLoadTrace::Mark("begin_decode_image",imageIndex);
	ImageData* imageData = LoadGltfImageData(images, imageIndex, baseDirectory, label);
	if (!imageData) {
		printf("[Scene] Failed to decode GLTF texture '%s' image=%d uri='%s' bytes=%zu\n",
			label,
			imageIndex,
			image.uri.c_str(),
			image.bytes.size());
		return false;
	}
	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	if (srgbView) imageData->mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
	IsekaiSiegeAssetLoadTrace::Mark("begin_upload_image",imageIndex);
	GltfLinearRgbaMipBackend backend;
	ID3D12Resource* texture = CreateGltfTextureFromImageData(cmd, imageData, format, mipMode, config, backend);
	IsekaiSiegeAssetLoadTrace::Mark("image_upload_return",imageIndex);
	free(imageData->mPixelData);
	delete imageData;
	if (!texture) {
		printf("[Scene] Failed to upload GLTF texture '%s' image=%d bytes=%zu\n",
			label,
			imageIndex,
			image.bytes.size());
		return false;
	}
	if (textureCache) {
		const int mipLevels = GetTextureMipLevelCount(texture);
		textureCache->entries[cacheKey] = { texture, format, mipLevels, backend };
		textureCache->ownedTextures.push_back(texture);
		material->SetTexture(textureSlot, format, texture, mipLevels, GpuResourceOwnership::Borrowed);
	}
	else {
		material->SetTexture(textureSlot, format, texture, GetTextureMipLevelCount(texture), GpuResourceOwnership::Owned);
	}
	if (config.textureLog) {
		printf("[Scene] Bound GLTF texture '%s' image=%d slot=t%d format=%d mips=%d gpuMips=%d mode=%d embedded=%d bytes=%zu uri='%s'\n",
			label,
			imageIndex,
			textureSlot,
			static_cast<int>(format),
			config.textureMips ? 1 : 0,
			config.textureGpuMips ? 1 : 0,
			static_cast<int>(mipMode),
			image.bytes.empty() ? 0 : 1,
			image.bytes.size(),
			image.uri.c_str());
	}
	return true;
}

static bool TrySetGltfTextureBinding(
	ID3D12GraphicsCommandList* cmd,
	Material* material,
	int textureSlot,
	const std::vector<CgltfImageData>& images,
	const CgltfTextureBinding& binding,
	const std::wstring& baseDirectory,
	const char* label,
	const GltfPreviewMaterialFactoryConfig& config,
	GltfMaterialTextureCache* textureCache) {
	return TrySetGltfTexture(cmd, material, textureSlot, images, binding.imageIndex, baseDirectory, label, config, textureCache);
}

static bool SetSolidTexture(ID3D12GraphicsCommandList* cmd, Material* material, int textureSlot, unsigned char r, unsigned char g, unsigned char b, unsigned char a, const char* label, GltfMaterialTextureCache& cache) {
	const std::string key = "solid:" + std::to_string((uint32_t(r) << 24) | (uint32_t(g) << 16) | (uint32_t(b) << 8) | uint32_t(a));
	if (const auto it = cache.entries.find(key); it != cache.entries.end()) {
		material->SetTexture(textureSlot, it->second.format, it->second.texture, GpuResourceOwnership::Borrowed);
		return true;
	}
	unsigned char pixel[4] = { r, g, b, a };
	ImageData imageData = {};
	imageData.mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
	imageData.mImageWidth = 1;
	imageData.mImageHeight = 1;
	imageData.mBPP = 32;
	imageData.mBPR = 4;
	imageData.mPixelData = pixel;
	imageData.mPixelDataLen = 4;

	DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
	ID3D12Resource* texture = CreateTexture2DFromImageData(cmd, &imageData, format);
	if (!texture) {
		printf("[Scene] Failed to create solid texture '%s' slot=t%d\n", label, textureSlot);
		return false;
	}
	cache.entries.emplace(key, GltfMaterialTextureCacheEntry{texture, format, 1});
	cache.ownedTextures.push_back(texture);
	material->SetTexture(textureSlot, format, texture, GpuResourceOwnership::Borrowed);
	return true;
}

static void BindPreviewIblTextures(Material* material, const GltfPreviewIblResources& iblResources) {
	if (!material) {
		return;
	}
	if (iblResources.diffuseIrradianceCubeMap) {
		material->SetTextureCube(0, DXGI_FORMAT_R32G32B32A32_FLOAT, iblResources.diffuseIrradianceCubeMap, 1, GpuResourceOwnership::Borrowed);
	}
	if (iblResources.prefilteredColorCubeMap) {
		material->SetTextureCube(1, DXGI_FORMAT_R32G32B32A32_FLOAT, iblResources.prefilteredColorCubeMap, 5, GpuResourceOwnership::Borrowed);
	}
	if (iblResources.brdfLut) {
		material->SetTexture(2, DXGI_FORMAT_R32G32_FLOAT, iblResources.brdfLut, GpuResourceOwnership::Borrowed);
	}
}

static bool TrySetGltfMetallicRoughnessTexture(
	ID3D12GraphicsCommandList* cmd,
	Material* material,
	const std::vector<CgltfImageData>& images,
	int imageIndex,
	const std::wstring& baseDirectory,
	const GltfPreviewMaterialFactoryConfig& config,
	GltfMaterialTextureCache* textureCache) {
	if (!cmd || !material || imageIndex < 0 || imageIndex >= static_cast<int>(images.size())) {
		return false;
	}
	const CgltfImageData& image = images[imageIndex];
	const std::string metallicKey = MakeGltfTextureCacheKey("metallic", imageIndex, TextureMipGenerationMode::Linear, config);
	const std::string roughnessKey = MakeGltfTextureCacheKey("roughness", imageIndex, TextureMipGenerationMode::Linear, config);
	if (textureCache) {
		const auto metallicIt = textureCache->entries.find(metallicKey);
		const auto roughnessIt = textureCache->entries.find(roughnessKey);
		if (metallicIt != textureCache->entries.end() &&
			roughnessIt != textureCache->entries.end() &&
			metallicIt->second.texture &&
			roughnessIt->second.texture) {
			textureCache->hits += 2;
			material->SetTexture(6, metallicIt->second.format, metallicIt->second.texture, metallicIt->second.mipLevels, GpuResourceOwnership::Borrowed);
			material->SetTexture(8, roughnessIt->second.format, roughnessIt->second.texture, roughnessIt->second.mipLevels, GpuResourceOwnership::Borrowed);
			if (config.textureLog) {
				printf("[Scene] Reused GLTF metallic-roughness image=%d as metallic=t6 roughness=t8\n", imageIndex);
			}
			return true;
		}
		textureCache->misses += 2;
	}
	ImageData* source = LoadGltfImageData(images, imageIndex, baseDirectory, "metallicRoughness");
	if (!source || !source->mPixelData || source->mImageWidth <= 0 || source->mImageHeight <= 0) {
		printf("[Scene] Failed to decode GLTF metallic-roughness image=%d uri='%s' bytes=%zu\n",
			imageIndex,
			image.uri.c_str(),
			image.bytes.size());
		if (source) {
			free(source->mPixelData);
			delete source;
		}
		return false;
	}

	const int width = source->mImageWidth;
	const int height = source->mImageHeight;
	const int pixelCount = width * height;
	std::vector<unsigned char> metallicPixels(pixelCount * 4);
	std::vector<unsigned char> roughnessPixels(pixelCount * 4);
	const unsigned char* src = static_cast<const unsigned char*>(source->mPixelData);
	for (int i = 0; i < pixelCount; ++i) {
		const unsigned char roughness = src[i * 4 + 1]; // glTF metallic-roughness: G = roughness.
		const unsigned char metallic = src[i * 4 + 2];  // glTF metallic-roughness: B = metallic.
		unsigned char* m = metallicPixels.data() + i * 4;
		unsigned char* r = roughnessPixels.data() + i * 4;
		m[0] = metallic; m[1] = metallic; m[2] = metallic; m[3] = 255;
		r[0] = roughness; r[1] = roughness; r[2] = roughness; r[3] = 255;
	}

	ImageData metallicData = *source;
	metallicData.mPixelData = metallicPixels.data();
	metallicData.mPixelDataLen = static_cast<int>(metallicPixels.size());
	metallicData.mBPR = width * 4;
	ImageData roughnessData = *source;
	roughnessData.mPixelData = roughnessPixels.data();
	roughnessData.mPixelDataLen = static_cast<int>(roughnessPixels.size());
	roughnessData.mBPR = width * 4;

	DXGI_FORMAT metallicFormat = DXGI_FORMAT_UNKNOWN;
	DXGI_FORMAT roughnessFormat = DXGI_FORMAT_UNKNOWN;
	GltfLinearRgbaMipBackend metallicBackend, roughnessBackend;
	ID3D12Resource* metallicTexture = CreateGltfTextureFromImageData(cmd, &metallicData, metallicFormat, TextureMipGenerationMode::Linear, config, metallicBackend);
	ID3D12Resource* roughnessTexture = CreateGltfTextureFromImageData(cmd, &roughnessData, roughnessFormat, TextureMipGenerationMode::Linear, config, roughnessBackend);
	free(source->mPixelData);
	delete source;

	if (!metallicTexture || !roughnessTexture) {
		printf("[Scene] Failed to split GLB metallic-roughness image=%d\n", imageIndex);
		if (metallicTexture) {
			ReleaseD3D12ObjectAfterGpuIdle(metallicTexture, "GltfMaterialTextureCache.MetallicSplitFailed");
		}
		if (roughnessTexture) {
			ReleaseD3D12ObjectAfterGpuIdle(roughnessTexture, "GltfMaterialTextureCache.RoughnessSplitFailed");
		}
		return false;
	}
	if (textureCache) {
		const int metallicMipLevels = GetTextureMipLevelCount(metallicTexture);
		const int roughnessMipLevels = GetTextureMipLevelCount(roughnessTexture);
		textureCache->entries[metallicKey] = { metallicTexture, metallicFormat, metallicMipLevels, metallicBackend };
		textureCache->entries[roughnessKey] = { roughnessTexture, roughnessFormat, roughnessMipLevels, roughnessBackend };
		textureCache->ownedTextures.push_back(metallicTexture);
		textureCache->ownedTextures.push_back(roughnessTexture);
		material->SetTexture(6, metallicFormat, metallicTexture, metallicMipLevels, GpuResourceOwnership::Borrowed);
		material->SetTexture(8, roughnessFormat, roughnessTexture, roughnessMipLevels, GpuResourceOwnership::Borrowed);
	}
	else {
		material->SetTexture(6, metallicFormat, metallicTexture, GetTextureMipLevelCount(metallicTexture), GpuResourceOwnership::Owned);
		material->SetTexture(8, roughnessFormat, roughnessTexture, GetTextureMipLevelCount(roughnessTexture), GpuResourceOwnership::Owned);
	}
	if (config.textureLog) {
		printf("[Scene] Bound GLTF metallic-roughness image=%d as metallic=t6(B) roughness=t8(G) mips=%d gpuMips=%d embedded=%d bytes=%zu uri='%s'\n",
			imageIndex,
			config.textureMips ? 1 : 0,
			config.textureGpuMips ? 1 : 0,
			image.bytes.empty() ? 0 : 1,
			image.bytes.size(),
			image.uri.c_str());
	}
	return true;
}

static bool HasExactPackedOrmBinding(
	const Material& material, const CgltfMaterialData& gltfMaterial,
	const std::vector<CgltfImageData>& images, const GltfPreviewMaterialFactoryConfig& config,
	const GltfMaterialTextureCache* textureCache) {
	const auto& ao = gltfMaterial.occlusionTexture;
	const auto& mr = gltfMaterial.metallicRoughnessTexture;
	if (!textureCache || ao.imageIndex < 0 || ao.imageIndex >= static_cast<int>(images.size()) ||
		ao.imageIndex != mr.imageIndex || images[ao.imageIndex].bytes.empty() ||
		ao.texCoord != 0 || mr.texCoord != 0 || ao.hasTransform || mr.hasTransform) return false;

	// Both t4 and t6/t8 use the same fixed s1 linear-repeat sampler. All three
	// SetTexture calls use unmodified Texture2D mapping and the full mip window.
	// The exact same embedded RGBA bytes are the source of AO and of split G/B.
	static constexpr const char* prefixes[] = { "texture", "metallic", "roughness" };
	static constexpr int slots[] = { 4, 6, 8 };
	D3D12_RESOURCE_DESC reference = {};
	GltfLinearRgbaMipBackend referenceBackend = GltfLinearRgbaMipBackend::Unverified;
	for (int i = 0; i < 3; ++i) {
		const auto key = MakeGltfTextureCacheKey(prefixes[i], ao.imageIndex, TextureMipGenerationMode::Linear, config);
		const auto it = textureCache->entries.find(key);
		if (it == textureCache->entries.end()) return false;
		const auto& bound = it->second;
		if (!bound.texture || bound.texture != material.GetTexture(slots[i]) ||
			bound.format != DXGI_FORMAT_R8G8B8A8_UNORM || bound.linearRgbaMipBackend == GltfLinearRgbaMipBackend::Unverified) return false;
		const auto desc = bound.texture->GetDesc();
		if (desc.Format != bound.format || desc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
			desc.DepthOrArraySize != 1 || desc.SampleDesc.Count != 1 || desc.MipLevels != bound.mipLevels) return false;
		if (i == 0) {
			reference = desc;
			referenceBackend = bound.linearRgbaMipBackend;
		}
		else if (reference.Width != desc.Width || reference.Height != desc.Height || reference.MipLevels != desc.MipLevels ||
			referenceBackend != bound.linearRgbaMipBackend) return false;
	}
	// CPU and GPU Linear mips filter channels independently, but each path may
	// quantize ties differently. A mixed upload fallback is not equivalent.
	return true;
}

static bool SetPreviewMaterialDefaults(ID3D12GraphicsCommandList* cmd, Material* material, GltfMaterialTextureCache& cache) {
	if (!SetSolidTexture(cmd, material, 3, 255, 255, 255, 255, "default albedo", cache) ||
		!SetSolidTexture(cmd, material, 4, 255, 255, 255, 255, "default ao", cache) ||
		!SetSolidTexture(cmd, material, 5, 0, 0, 0, 255, "default emissive", cache) ||
		!SetSolidTexture(cmd, material, 6, 255, 255, 255, 255, "default metallic", cache) ||
		!SetSolidTexture(cmd, material, 7, 128, 128, 255, 255, "default normal", cache) ||
		!SetSolidTexture(cmd, material, 8, 255, 255, 255, 255, "default roughness", cache) ||
		!SetSolidTexture(cmd, material, 9, 255, 255, 255, 255, "default specularGlossiness", cache)) return false;
	material->SetVec4(29, 0.0f, 1.0f, 1.0f, 0.04f);
	material->SetVec4(30, 1.0f, 1.0f, 1.0f, 1.0f);
	for (int slot = 31; slot <= 36; ++slot) {
		material->SetVec4(slot, 0.0f, 0.0f, 1.0f, 1.0f);
	}
	for (int slot = 44; slot <= 49; ++slot) {
		material->SetVec4(slot, 1.0f, 0.0f, 0.0f, 0.0f);
	}
	material->SetVec4(37, 1.0f, 0.0f, 0.0f, 0.0f);
	material->SetVec4(38, 0.92f, 0.72f, 0.90f, 0.68f);
	material->SetVec4(39, 0.0f, 1.5f, 0.0f, 0.65f);
	material->SetVec4(40, 18.0f, 8.0f, 18.0f, 1.0f);
	material->SetVec4(41, 0.0f, 0.0f, 0.0f, 0.0f);
	material->SetVec4(42, 0.0f, 0.0f, 1.0f, 1.0f);
	material->SetVec4(43, 0.5f, 0.0f, 0.0f, 1.0f);
	return true;
}

static void SetTextureTransform(Material* material, int vec4Slot, int rotationSlot, const CgltfTextureBinding& binding) {
	if (!material) {
		return;
	}
	const float rotation = binding.hasTransform ? binding.rotation : 0.0f;
	material->SetVec4(vec4Slot,
		binding.hasTransform ? binding.offsetU : 0.0f,
		binding.hasTransform ? binding.offsetV : 0.0f,
		binding.hasTransform ? binding.scaleU : 1.0f,
		binding.hasTransform ? binding.scaleV : 1.0f);
	material->SetVec4(rotationSlot,
		static_cast<float>(std::cos(rotation)),
		static_cast<float>(std::sin(rotation)),
		0.0f,
		0.0f);
}

enum class GltfCharacterMaterialClass {
	Default,
	Hair,
	Skin,
	Eye
};

static GltfCharacterMaterialClass ClassifyGltfCharacterMaterial(const CgltfMaterialData* material) {
	if (!material) {
		return GltfCharacterMaterialClass::Default;
	}
	std::string key = ToLowerAsciiLocal(material->name);
	static const char* kHairTokens[] = {
		"hair", "bang", "ponytail", "braid", "eyebrow", "brow", "eyelash", "lash", "lashes", "beard", "fur"
	};
	static const char* kSkinTokens[] = {
		"skin", "face", "body", "head", "neck", "hand", "arm", "leg", "torso", "ear", "lip", "mouth"
	};
	static const char* kEyeTokens[] = {
		"eye", "eyes", "eyeball", "iris", "pupil", "sclera", "cornea", "tearline", "lacrimal"
	};
	if (ContainsAnyTokenLocal(key, kHairTokens, _countof(kHairTokens))) {
		return GltfCharacterMaterialClass::Hair;
	}
	if (ContainsAnyTokenLocal(key, kEyeTokens, _countof(kEyeTokens))) {
		return GltfCharacterMaterialClass::Eye;
	}
	if (ContainsAnyTokenLocal(key, kSkinTokens, _countof(kSkinTokens))) {
		return GltfCharacterMaterialClass::Skin;
	}
	return GltfCharacterMaterialClass::Default;
}

static const char* GltfCharacterMaterialClassName(GltfCharacterMaterialClass materialClass) {
	switch (materialClass) {
	case GltfCharacterMaterialClass::Hair: return "Hair";
	case GltfCharacterMaterialClass::Skin: return "Skin";
	case GltfCharacterMaterialClass::Eye: return "Eye";
	default: return "Default";
	}
}

static void ApplyCharacterMaterialFixup(Material* material, const CgltfMaterialData* gltfMaterial, const GltfPreviewMaterialFactoryConfig& config) {
	if (!material || !config.characterMaterialFixups) {
		return;
	}
	const GltfCharacterMaterialClass materialClass = ClassifyGltfCharacterMaterial(gltfMaterial);
	if (materialClass == GltfCharacterMaterialClass::Hair) {
		material->SetVec4(29,
			1.0f,
			(std::max)(0.0f, config.hairIblSpecularScale),
			(std::max)(0.0f, config.hairDirectSpecularScale),
			(std::max)(0.04f, config.hairMinRoughness));
		material->SetVec4(30, 1.00f, 0.92f, 0.82f, (std::max)(0.0f, config.hairDiffuseIblScale));
		material->SetVec4(37,
			(std::max)(0.0f, config.hairNormalScale),
			(std::max)(0.0f, config.hairScatterStrength),
			(std::max)(0.0f, config.hairRimTransmission),
			(std::max)(0.0f, config.hairAnisotropy));
		material->SetVec4(41,
			(std::max)(0.0f, config.hairSecondarySpecular),
			config.hairSpecularShift,
			(std::max)(0.0f, config.hairFiberVisibility),
			Clamp01Local(config.hairLightingNormalBlend));
		material->SetVec4(42,
			(std::max)(0.0f, config.hairShadowNormalOffset),
			(std::max)(0.0f, config.hairShadowReceiverBias),
			Clamp01Local(config.hairShadowStrength),
			(std::max)(0.25f, config.hairShadowPcfRadius));
		material->SetVec4(43,
			Clamp01Local(config.hairAlphaCutoff),
			(std::max)(0.0f, config.hairAlphaSoftness),
			Clamp01Local(config.hairAlphaDitherStrength),
			(std::max)(0.01f, config.hairAlphaBoost));
	}
	else if (materialClass == GltfCharacterMaterialClass::Skin) {
		material->SetVec4(29,
			2.0f,
			(std::max)(0.0f, config.skinIblSpecularScale),
			(std::max)(0.0f, config.skinDirectSpecularScale),
			(std::max)(0.04f, config.skinMinRoughness));
		material->SetVec4(30, 1.00f, 0.72f, 0.58f, (std::max)(0.0f, config.skinDiffuseIblScale));
		material->SetVec4(37,
			(std::max)(0.0f, config.skinNormalScale),
			(std::max)(0.0f, config.skinSubsurfaceStrength),
			(std::max)(0.0f, config.skinBackScatter),
			(std::max)(0.0f, config.skinWrapLighting));
		material->SetVec4(41,
			(std::max)(0.0f, config.skinCavityStrength),
			(std::max)(0.0f, config.skinSheenStrength),
			(std::max)(0.0f, config.skinBloodTint),
			Clamp01Local(config.skinLightingNormalBlend));
		material->SetVec4(42,
			(std::max)(0.0f, config.skinShadowNormalOffset),
			(std::max)(0.0f, config.skinShadowReceiverBias),
			Clamp01Local(config.skinShadowStrength),
			(std::max)(0.25f, config.skinShadowPcfRadius));
	}
	else if (materialClass == GltfCharacterMaterialClass::Eye) {
		material->SetVec4(29,
			3.0f,
			(std::max)(0.0f, config.eyeIblSpecularScale),
			(std::max)(0.0f, config.eyeDirectSpecularScale),
			(std::max)(0.04f, config.eyeMinRoughness));
		material->SetVec4(30, 0.92f, 0.96f, 1.0f, (std::max)(0.0f, config.eyeDiffuseIblScale));
		material->SetVec4(37,
			(std::max)(0.0f, config.eyeNormalScale),
			(std::max)(0.0f, config.eyeWetness),
			(std::max)(0.0f, config.eyeIrisDepth),
			(std::max)(0.0f, config.eyeLimbalStrength));
		material->SetVec4(41,
			(std::max)(0.0f, config.eyeScleraWhiten),
			(std::max)(0.0f, config.eyeCorneaSpecular),
			(std::max)(0.0f, config.eyePupilGuard),
			Clamp01Local(config.eyeLightingNormalBlend));
		material->SetVec4(42,
			(std::max)(0.0f, config.eyeShadowNormalOffset),
			(std::max)(0.0f, config.eyeShadowReceiverBias),
			Clamp01Local(config.eyeShadowStrength),
			(std::max)(0.25f, config.eyeShadowPcfRadius));
	}
	if (materialClass != GltfCharacterMaterialClass::Default && config.textureLog) {
		const bool isHair = materialClass == GltfCharacterMaterialClass::Hair;
		const bool isSkin = materialClass == GltfCharacterMaterialClass::Skin;
		const float lightingNormalBlend = isHair ? config.hairLightingNormalBlend : (isSkin ? config.skinLightingNormalBlend : config.eyeLightingNormalBlend);
		const float shadowNormalOffset = isHair ? config.hairShadowNormalOffset : (isSkin ? config.skinShadowNormalOffset : config.eyeShadowNormalOffset);
		const float shadowReceiverBias = isHair ? config.hairShadowReceiverBias : (isSkin ? config.skinShadowReceiverBias : config.eyeShadowReceiverBias);
		const float shadowStrength = isHair ? config.hairShadowStrength : (isSkin ? config.skinShadowStrength : config.eyeShadowStrength);
		const float shadowPcfRadius = isHair ? config.hairShadowPcfRadius : (isSkin ? config.skinShadowPcfRadius : config.eyeShadowPcfRadius);
		printf("[Scene] GLTF character material fixup: material='%s' class=%s iblSpec=%.2f directSpec=%.2f minRough=%.2f diffuseIbl=%.2f normalScale=%.2f scatter=%.2f rim/back=%.2f aniso/wrap=%.2f lightingNormalBlend=%.2f shadow(offset=%.4f receiverBias=%.5f strength=%.2f pcf=%.2f) hairAlpha(mode=%d cut=%.2f soft=%.2f dither=%.2f boost=%.2f forceBlend=%d) extra=(%.2f,%.2f,%.2f)\n",
			gltfMaterial ? gltfMaterial->name.c_str() : "<fallback>",
			GltfCharacterMaterialClassName(materialClass),
			isHair ? config.hairIblSpecularScale : (isSkin ? config.skinIblSpecularScale : config.eyeIblSpecularScale),
			isHair ? config.hairDirectSpecularScale : (isSkin ? config.skinDirectSpecularScale : config.eyeDirectSpecularScale),
			isHair ? config.hairMinRoughness : (isSkin ? config.skinMinRoughness : config.eyeMinRoughness),
			isHair ? config.hairDiffuseIblScale : (isSkin ? config.skinDiffuseIblScale : config.eyeDiffuseIblScale),
			isHair ? config.hairNormalScale : (isSkin ? config.skinNormalScale : config.eyeNormalScale),
			isHair ? config.hairScatterStrength : (isSkin ? config.skinSubsurfaceStrength : config.eyeWetness),
			isHair ? config.hairRimTransmission : (isSkin ? config.skinBackScatter : config.eyeIrisDepth),
			isHair ? config.hairAnisotropy : (isSkin ? config.skinWrapLighting : config.eyeLimbalStrength),
			lightingNormalBlend,
			shadowNormalOffset,
			shadowReceiverBias,
			shadowStrength,
			shadowPcfRadius,
			config.hairAlphaMode,
			config.hairAlphaCutoff,
			config.hairAlphaSoftness,
			config.hairAlphaDitherStrength,
			config.hairAlphaBoost,
			config.hairForceAlphaBlend ? 1 : 0,
			isHair ? config.hairSecondarySpecular : (isSkin ? config.skinCavityStrength : config.eyeScleraWhiten),
			isHair ? config.hairSpecularShift : (isSkin ? config.skinSheenStrength : config.eyeCorneaSpecular),
			isHair ? config.hairFiberVisibility : (isSkin ? config.skinBloodTint : config.eyePupilGuard));
	}
}

static const CgltfTextureBinding& SelectSpecularAuxTextureBinding(const CgltfMaterialData& material) {
	if (material.workflow == CgltfMaterialWorkflow::SpecularGlossiness) {
		return material.specularGlossinessTexture;
	}
	if (material.specularTexture.imageIndex >= 0) {
		return material.specularTexture;
	}
	if (material.specularColorTexture.imageIndex >= 0) {
		return material.specularColorTexture;
	}
	return material.specularGlossinessTexture;
}

static float SelectSpecularAuxTextureMode(const CgltfMaterialData& material) {
	if (material.workflow == CgltfMaterialWorkflow::SpecularGlossiness) {
		return 0.0f;
	}
	if (material.specularTexture.imageIndex >= 0) {
		return 1.0f; // KHR_materials_specular scalar strength.
	}
	if (material.specularColorTexture.imageIndex >= 0) {
		return 2.0f; // KHR_materials_specular color texture.
	}
	return 0.0f;
}

static Material* CreatePreviewGltfMaterial(
	ID3D12GraphicsCommandList* cmd,
	const CgltfMaterialData* gltfMaterial,
	const std::vector<CgltfImageData>& images,
	const std::wstring& modelDirectory,
	bool doubleSidedFallback,
	const GltfPreviewIblResources& iblResources,
	const GltfPreviewMaterialFactoryConfig& config,
	GltfMaterialTextureCache* textureCache) {
	Material* material = new Material(L"Res/skinned_pbr_vs.hlsl", L"Res/gltf_pbr_ps.hlsl");
	const bool doubleSided = gltfMaterial ? gltfMaterial->doubleSided : doubleSidedFallback;
	material->SetCullMode(doubleSided ? D3D12_CULL_MODE_NONE : D3D12_CULL_MODE_BACK);
	material->SetFrontCounterClockwise(false);
	if (!material->GetDescriptorHeap() || !SetPreviewMaterialDefaults(cmd, material, *textureCache)) {
		fprintf(stderr, "[glTF] material resources unavailable: %s\n", gltfMaterial ? gltfMaterial->name.c_str() : "fallback");
		DeleteMaterialCpu(material);
		return nullptr;
	}
	BindPreviewIblTextures(material, iblResources);
	material->SetVec4(54, 0.0f, 0.0f, 0.04f, 1.0f);
	material->SetVec4(55, 1.0f, 1.0f, 1.0f, 0.0f);
	if (!gltfMaterial) {
		return material;
	}
	if (config.authoredStaticPbr) {
		const float ior = (std::max)(gltfMaterial->ior, 1.0f);
		const float rho = (ior - 1.0f) / (ior + 1.0f);
		const bool metallicRoughness = gltfMaterial->workflow == CgltfMaterialWorkflow::MetallicRoughness;
		material->SetVec4(54, metallicRoughness ? 1.0f : 0.0f, 1.0f, rho * rho, gltfMaterial->specularScalar);
		material->SetVec4(55, gltfMaterial->specularColorFactor.x, gltfMaterial->specularColorFactor.y,
			gltfMaterial->specularColorFactor.z, 0.0f);
	}

	const GltfCharacterMaterialClass materialClass = config.characterMaterialFixups ?
		ClassifyGltfCharacterMaterial(gltfMaterial) : static_cast<GltfCharacterMaterialClass>(0);
	const bool isHairMaterial = materialClass == GltfCharacterMaterialClass::Hair;
	const bool hairForceBlend = isHairMaterial && (config.hairAlphaMode >= 2 || config.hairForceAlphaBlend);
	const bool hairStableMask = isHairMaterial && config.hairAlphaMode == 1;
	const bool alphaBlend = gltfMaterial->alphaMode == CgltfAlphaMode::Blend || hairForceBlend;
	material->SetAlphaBlend(alphaBlend);
	material->SetDepthWrite(!alphaBlend);
	material->SetVec4(1,
		gltfMaterial->baseColorFactor.x,
		gltfMaterial->baseColorFactor.y,
		gltfMaterial->baseColorFactor.z,
		gltfMaterial->baseColorFactor.w);
	material->SetVec4(2,
		gltfMaterial->metallicFactor,
		gltfMaterial->roughnessFactor,
		gltfMaterial->occlusionStrength,
		gltfMaterial->alphaCutoff);
	static bool sLoggedGltfEmissivePreview = false;
	if (!sLoggedGltfEmissivePreview) {
		printf("[Scene] GLTF emissive preview: scale=%.3f tint=(%.3f, %.3f, %.3f). Override with DX12_GLTF_EMISSIVE_SCALE and DX12_GLTF_EMISSIVE_TINT_R/G/B.\n",
			config.emissiveScale,
			config.emissiveTintR,
			config.emissiveTintG,
			config.emissiveTintB);
		sLoggedGltfEmissivePreview = true;
	}
	const DirectX::XMFLOAT4 emissiveFactor{
		gltfMaterial->emissiveFactor.x * config.emissiveTintR,
		gltfMaterial->emissiveFactor.y * config.emissiveTintG,
		gltfMaterial->emissiveFactor.z * config.emissiveTintB,
		gltfMaterial->emissiveStrength * config.emissiveScale};
	material->SetVec4(3, emissiveFactor.x, emissiveFactor.y, emissiveFactor.z, emissiveFactor.w);
	material->SetVec4(4,
		gltfMaterial->specularFactor.x,
		gltfMaterial->specularFactor.y,
		gltfMaterial->specularFactor.z,
		gltfMaterial->glossinessFactor);
	const CgltfTextureBinding& specularAuxTexture = SelectSpecularAuxTextureBinding(*gltfMaterial);
	const float specularAuxMode = SelectSpecularAuxTextureMode(*gltfMaterial);
	material->SetVec4(5,
		gltfMaterial->workflow == CgltfMaterialWorkflow::SpecularGlossiness ? 1.0f : 0.0f,
		alphaBlend ? 2.0f : (hairStableMask || gltfMaterial->alphaMode == CgltfAlphaMode::Mask ? 1.0f : 0.0f),
		gltfMaterial->normalScale,
		specularAuxMode);
	material->SetVec4(6,
		static_cast<float>(gltfMaterial->baseColorTexture.texCoord),
		static_cast<float>(gltfMaterial->metallicRoughnessTexture.texCoord),
		static_cast<float>(gltfMaterial->normalTexture.texCoord),
		static_cast<float>(gltfMaterial->occlusionTexture.texCoord));
	material->SetVec4(7,
		static_cast<float>(gltfMaterial->emissiveTexture.texCoord),
		static_cast<float>(specularAuxTexture.texCoord),
		0.0f,
		0.0f);
	SetTextureTransform(material, 31, 44, gltfMaterial->baseColorTexture);
	SetTextureTransform(material, 32, 45, gltfMaterial->metallicRoughnessTexture);
	SetTextureTransform(material, 33, 46, gltfMaterial->normalTexture);
	SetTextureTransform(material, 34, 47, gltfMaterial->occlusionTexture);
	SetTextureTransform(material, 35, 48, gltfMaterial->emissiveTexture);
	SetTextureTransform(material, 36, 49, specularAuxTexture);
	TrySetGltfTextureBinding(cmd, material, 3, images, gltfMaterial->baseColorTexture, modelDirectory, "baseColor", config, textureCache);
	const bool boundAo = TrySetGltfTextureBinding(cmd, material, 4, images, gltfMaterial->occlusionTexture, modelDirectory, "occlusion", config, textureCache);
	TrySetGltfTextureBinding(cmd, material, 5, images, gltfMaterial->emissiveTexture, modelDirectory, "emissive", config, textureCache);
	TrySetGltfTextureBinding(cmd, material, 7, images, gltfMaterial->normalTexture, modelDirectory, "normal", config, textureCache);
	bool boundMetallicRoughness = false;
	if (gltfMaterial->workflow == CgltfMaterialWorkflow::SpecularGlossiness) {
		TrySetGltfTextureBinding(cmd, material, 9, images, gltfMaterial->specularGlossinessTexture, modelDirectory, "specularGlossiness", config, textureCache);
	}
	else {
		boundMetallicRoughness = TrySetGltfMetallicRoughnessTexture(cmd, material, images,
			gltfMaterial->metallicRoughnessTexture.imageIndex, modelDirectory, config, textureCache);
		if (gltfMaterial->specularTexture.imageIndex >= 0) {
			TrySetGltfTextureBinding(cmd, material, 9, images, gltfMaterial->specularTexture, modelDirectory, "specular", config, textureCache);
		}
		else if (gltfMaterial->specularColorTexture.imageIndex >= 0) {
			TrySetGltfTextureBinding(cmd, material, 9, images, gltfMaterial->specularColorTexture, modelDirectory, "specularColor", config, textureCache);
		}
	}
	ApplyCharacterMaterialFixup(material, gltfMaterial, config);
	material->mbIvgOpaqueEarlyDepth = config.authoredStaticPbr && materialClass == GltfCharacterMaterialClass::Default &&
		gltfMaterial->alphaMode == CgltfAlphaMode::Opaque && !hairStableMask && !material->mbEnableAlphaBlend &&
		material->mbEnableDepthTest && material->mbEnableWriteDepth;
	const bool noEmissive = gltfMaterial->emissiveTexture.imageIndex < 0 &&
		emissiveFactor.x == 0.0f && emissiveFactor.y == 0.0f && emissiveFactor.z == 0.0f && std::isfinite(emissiveFactor.w);
	material->mbIvgOpaquePackedOrm = material->mbIvgOpaqueEarlyDepth && noEmissive && boundAo && boundMetallicRoughness &&
		gltfMaterial->workflow == CgltfMaterialWorkflow::MetallicRoughness && specularAuxMode == 0.0f &&
		!gltfMaterial->hasSpecularExtension && !gltfMaterial->hasIorExtension &&
		HasExactPackedOrmBinding(*material, *gltfMaterial, images, config, textureCache);
	return material;
}

static void LogPreviewMaterialSummary(const std::vector<CgltfMaterialData>& materials) {
	int metallicRoughnessCount = 0;
	int specularGlossinessCount = 0;
	int opaqueCount = 0;
	int maskCount = 0;
	int blendCount = 0;
	int baseColorTextures = 0;
	int metallicRoughnessTextures = 0;
	int normalTextures = 0;
	int occlusionTextures = 0;
	int emissiveTextures = 0;
	int specularGlossinessTextures = 0;
	int specularExtensionCount = 0;
	int specularTextures = 0;
	int iorExtensionCount = 0;
	int maxTextureTexCoord = 0;
	int transformedTextureCount = 0;
	float maxEmissiveStrength = 0.0f;
	std::string unsupported;
	auto noteTextureBinding = [&](const CgltfTextureBinding& binding) {
		if (binding.imageIndex < 0) {
			return;
		}
		maxTextureTexCoord = (std::max)(maxTextureTexCoord, binding.texCoord);
		transformedTextureCount += binding.hasTransform ? 1 : 0;
	};
	for (const CgltfMaterialData& material : materials) {
		if (material.workflow == CgltfMaterialWorkflow::SpecularGlossiness) {
			++specularGlossinessCount;
		}
		else {
			++metallicRoughnessCount;
		}
		switch (material.alphaMode) {
		case CgltfAlphaMode::Mask: ++maskCount; break;
		case CgltfAlphaMode::Blend: ++blendCount; break;
		case CgltfAlphaMode::Opaque:
		default:
			++opaqueCount;
			break;
		}
		baseColorTextures += material.baseColorTexture.imageIndex >= 0 ? 1 : 0;
		metallicRoughnessTextures += material.metallicRoughnessTexture.imageIndex >= 0 ? 1 : 0;
		normalTextures += material.normalTexture.imageIndex >= 0 ? 1 : 0;
		occlusionTextures += material.occlusionTexture.imageIndex >= 0 ? 1 : 0;
		emissiveTextures += material.emissiveTexture.imageIndex >= 0 ? 1 : 0;
		specularGlossinessTextures += material.specularGlossinessTexture.imageIndex >= 0 ? 1 : 0;
		specularExtensionCount += material.hasSpecularExtension ? 1 : 0;
		specularTextures += (material.specularTexture.imageIndex >= 0 || material.specularColorTexture.imageIndex >= 0) ? 1 : 0;
		iorExtensionCount += material.hasIorExtension ? 1 : 0;
		noteTextureBinding(material.baseColorTexture);
		noteTextureBinding(material.metallicRoughnessTexture);
		noteTextureBinding(material.normalTexture);
		noteTextureBinding(material.occlusionTexture);
		noteTextureBinding(material.emissiveTexture);
		noteTextureBinding(material.specularGlossinessTexture);
		noteTextureBinding(material.specularTexture);
		noteTextureBinding(material.specularColorTexture);
		if (material.emissiveTexture.imageIndex >= 0) {
			maxEmissiveStrength = (std::max)(maxEmissiveStrength, material.emissiveStrength);
		}
		if (!material.unsupportedExtensions.empty() && unsupported.find(material.unsupportedExtensions) == std::string::npos) {
			if (!unsupported.empty()) {
				unsupported += ";";
			}
			unsupported += material.unsupportedExtensions;
		}
	}
	printf("[Scene] GLTF material summary: materials=%zu workflow(MR=%d SpecGloss=%d) alpha(opaque=%d mask=%d blend=%d) textures(base=%d mr=%d normal=%d ao=%d emissive=%d specGloss=%d specular=%d) extensions(specular=%d ior=%d) maxEmissiveStrength=%.3f unsupported='%s'\n",
		materials.size(),
		metallicRoughnessCount,
		specularGlossinessCount,
		opaqueCount,
		maskCount,
		blendCount,
		baseColorTextures,
		metallicRoughnessTextures,
		normalTextures,
		occlusionTextures,
		emissiveTextures,
		specularGlossinessTextures,
		specularTextures,
		specularExtensionCount,
		iorExtensionCount,
		maxEmissiveStrength,
		unsupported.empty() ? "none" : unsupported.c_str());
	if (transformedTextureCount > 0 || maxTextureTexCoord > 1) {
		printf("[Scene] GLTF material UV summary: transformedTextures=%d maxTexCoord=%d. TEXCOORD_0/1 are supported; TEXCOORD_2+ will be downgraded to the closest available runtime UV set.\n",
			transformedTextureCount,
			maxTextureTexCoord);
	}
}

GltfPreviewMaterialSet CreateGltfPreviewMaterialSet(
	ID3D12GraphicsCommandList* cmd,
	const std::vector<CgltfMaterialData>& gltfMaterials,
	const std::vector<CgltfImageData>& gltfImages,
	const std::wstring& modelPath,
	bool doubleSidedFallback,
	const GltfPreviewIblResources& iblResources,
	const GltfPreviewMaterialFactoryConfig& config) {
	GltfPreviewMaterialSet result;
	const std::wstring modelDirectory = GetParentDirectory(modelPath);
	GltfMaterialTextureCache textureCache;
	const bool textureCacheLog = config.textureLog || GetEnvironmentFlag(L"DX12_GLTF_TEXTURE_CACHE_LOG", false);
	IsekaiSiegeAssetLoadTrace::Mark("begin_fallback_material");
	result.fallbackMaterial = CreatePreviewGltfMaterial(
		cmd,
		nullptr,
		gltfImages,
		modelDirectory,
		doubleSidedFallback,
		iblResources,
		config,
		&textureCache);

	result.materials.assign(gltfMaterials.size(), nullptr);
	for (size_t materialIndex = 0; materialIndex < gltfMaterials.size(); ++materialIndex) {
		if (!result.fallbackMaterial) break;
		IsekaiSiegeAssetLoadTrace::Mark("begin_material",static_cast<int>(materialIndex));
		result.materials[materialIndex] = CreatePreviewGltfMaterial(
			cmd,
			&gltfMaterials[materialIndex],
			gltfImages,
			modelDirectory,
			doubleSidedFallback,
			iblResources,
			config,
			&textureCache);
		if (!result.materials[materialIndex]) break;
	}
	result.sharedTextures = std::move(textureCache.ownedTextures);
	if (textureCacheLog) {
		printf("[Scene] GLTF texture cache: uniqueUploads=%zu cacheEntries=%zu hits=%d misses=%d materials=%zu\n",
			result.sharedTextures.size(),
			textureCache.entries.size(),
			textureCache.hits,
			textureCache.misses,
			gltfMaterials.size());
	}
	LogPreviewMaterialSummary(gltfMaterials);
	return result;
}
