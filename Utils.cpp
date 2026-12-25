/*
Interview Review Notes / 面接レビュー注釈
JP: このファイルはプロジェクト固有のエンジン実装です。面接レビュー時に責務と安全境界が読み取れるよう、要点を日英で残しています。
EN: This file is project-owned engine code. The bilingual notes make responsibilities and safety boundaries visible during interview review.
Focus: project engine module.
*/

#include "utils.h"
#include "Direct3D12.h"
#include "UniformVec4BulkWrite.h"

#include <algorithm>

namespace {
bool IsUniformBufferOwnerManaged(GpuResourceOwnerKind owner) {
	return owner == GpuResourceOwnerKind::SceneOwned ||
		owner == GpuResourceOwnerKind::FeatureOwned ||
		owner == GpuResourceOwnerKind::Temporary;
}

UINT64 AlignConstantBufferByteSize(UINT64 byteSize) {
	constexpr UINT64 alignment = 256;
	if (byteSize == 0) {
		byteSize = alignment;
	}
	return (byteSize + alignment - 1) & ~(alignment - 1);
}

UINT64 ClampUniformBufferByteSize(UINT64 byteSize, UINT64 maxByteSize) {
	const UINT64 aligned = AlignConstantBufferByteSize(byteSize);
	if (aligned > maxByteSize) {
		return maxByteSize;
	}
	return aligned;
}

std::string MakeUniformBufferReleaseTag(const char* reason, const char* fallback) {
	std::string tag = (reason && reason[0] != '\0') ? reason : fallback;
	return tag;
}
}

Mat4UniformBufferData::Mat4UniformBufferData(int inMat4Count) {
	mMat4Count = inMat4Count;
	mbNeedSyncData = true;
	memset(mData, 0, sizeof(mData));
	mResource = nullptr;
	mResourceHandle = {};
	mGpuOwnerKind = GpuResourceOwnerKind::FeatureOwned;
	mByteSize = ClampUniformBufferByteSize(static_cast<UINT64>((std::max)(1, inMat4Count)) * sizeof(float) * 16, sizeof(mData));
	mDirtyByteSize = 0;
	mDebugTag = "Mat4UniformBuffer";
	mDebugName = L"Mat4 Uniform Buffer";
}
void Mat4UniformBufferData::SetGpuOwnerKind(GpuResourceOwnerKind owner, const char* tag, const wchar_t* debugName) {
	mGpuOwnerKind = owner;
	if (tag && tag[0] != '\0') {
		mDebugTag = tag;
	}
	if (debugName && debugName[0] != L'\0') {
		mDebugName = debugName;
	}
	if (mResource) {
		mResourceHandle = RegisterGpuResource(mResource,
			GpuResourceCategory::ConstantBuffer,
			mGpuOwnerKind,
			mByteSize,
			mDebugTag.c_str(),
			mDebugName.c_str());
	}
}
GpuResourceOwnerKind Mat4UniformBufferData::GetGpuOwnerKind() const {
	return mGpuOwnerKind;
}
GpuResourceHandle Mat4UniformBufferData::GetResourceHandle() const {
	return mResourceHandle;
}
void Mat4UniformBufferData::SetMat4(int inIndex, const void* inMat4) {
	if (inIndex < 0 || inIndex >= mMat4Count || !inMat4) {
		return;
	}
	int offset = inIndex * 16;
	float* dst = mData + offset;
	constexpr size_t byteCount = sizeof(float) * 16;
	if (memcmp(dst, inMat4, byteCount) == 0) {
		return;
	}
	memcpy(dst, inMat4, byteCount);
	mbNeedSyncData = true;
	const UINT64 writtenByteSize = static_cast<UINT64>(inIndex + 1) * byteCount;
	mDirtyByteSize = (std::max)(mDirtyByteSize, ClampUniformBufferByteSize(writtenByteSize, mByteSize));
}
void Mat4UniformBufferData::UpdateGPUData() {
	if (!mbNeedSyncData) {
		return;
	}
	if (mResource == nullptr) {
		mResource = GenConstantBuffer(static_cast<int>(mByteSize),
			mGpuOwnerKind,
			mDebugTag.c_str(),
			mDebugName.c_str());
		if (mResource == nullptr) {
			return;
		}
		mResourceHandle = FindGpuResourceHandle(mResource);
	}
	mbNeedSyncData = false;
	const UINT64 uploadByteSize = mDirtyByteSize > 0 ? (std::min)(mDirtyByteSize, mByteSize) : mByteSize;
	mDirtyByteSize = 0;
	UpdateConstantBuffer(mResource, mData, static_cast<int>(uploadByteSize));
}
void Mat4UniformBufferData::ReleaseOwnedGpuResources(const char* reason) {
	if (mResource) {
		if (IsUniformBufferOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeUniformBufferReleaseTag(reason, "Mat4UniformBuffer");
			ReleaseD3D12ObjectAfterGpuIdle(mResource, tag.c_str());
		}
		mResource = nullptr;
		mResourceHandle = {};
	}
}
Vec4UniformBufferData::Vec4UniformBufferData(int inVec4Count) {
	mVec4Count = (std::max)(1, (std::min)(inVec4Count, kCapacityVec4));
	mbNeedSyncData = true;
	memset(mData, 0, sizeof(mData));
	mResource = nullptr;
	mResourceHandle = {};
	mGpuOwnerKind = GpuResourceOwnerKind::FeatureOwned;
	mByteSize = ClampUniformBufferByteSize(static_cast<UINT64>(mVec4Count) * sizeof(float) * 4, sizeof(mData));
	mDirtyByteSize = 0;
	mDebugTag = "Vec4UniformBuffer";
	mDebugName = L"Vec4 Uniform Buffer";
}
void Vec4UniformBufferData::SetGpuOwnerKind(GpuResourceOwnerKind owner, const char* tag, const wchar_t* debugName) {
	mGpuOwnerKind = owner;
	if (tag && tag[0] != '\0') {
		mDebugTag = tag;
	}
	if (debugName && debugName[0] != L'\0') {
		mDebugName = debugName;
	}
	if (mResource) {
		mResourceHandle = RegisterGpuResource(mResource,
			GpuResourceCategory::ConstantBuffer,
			mGpuOwnerKind,
			mByteSize,
			mDebugTag.c_str(),
			mDebugName.c_str());
	}
}
GpuResourceOwnerKind Vec4UniformBufferData::GetGpuOwnerKind() const {
	return mGpuOwnerKind;
}
GpuResourceHandle Vec4UniformBufferData::GetResourceHandle() const {
	return mResourceHandle;
}
void Vec4UniformBufferData::SetVec4(int inIndex, float* inVec4) {
	if (inIndex < 0 || inIndex >= mVec4Count || !inVec4) {
		return;
	}
	int offset = inIndex * 4;
	float* dst = mData + offset;
	constexpr size_t byteCount = sizeof(float) * 4;
	if (memcmp(dst, inVec4, byteCount) == 0) {
		return;
	}
	memcpy(dst, inVec4, byteCount);
	mbNeedSyncData = true;
	const UINT64 writtenByteSize = static_cast<UINT64>(inIndex + 1) * byteCount;
	mDirtyByteSize = (std::max)(mDirtyByteSize, ClampUniformBufferByteSize(writtenByteSize, mByteSize));
}
void Vec4UniformBufferData::SetVec4Range(int first,const void* values,std::size_t count) {
	const auto bytes=UniformVec4BulkWrite::CopyChangedPrefix(mData,static_cast<std::size_t>(mVec4Count),first,values,count);
	if (!bytes) return;
	mbNeedSyncData=true;
	mDirtyByteSize=(std::max)(mDirtyByteSize,ClampUniformBufferByteSize(static_cast<UINT64>(bytes),mByteSize));
}
void Vec4UniformBufferData::UpdateGPUData() {
	if (!mbNeedSyncData) {
		return;
	}
	if (mResource == nullptr) {
		mResource = GenConstantBuffer(static_cast<int>(mByteSize),
			mGpuOwnerKind,
			mDebugTag.c_str(),
			mDebugName.c_str());
		if (mResource == nullptr) {
			return;
		}
		mResourceHandle = FindGpuResourceHandle(mResource);
	}
	mbNeedSyncData = false;
	const UINT64 uploadByteSize = mDirtyByteSize > 0 ? (std::min)(mDirtyByteSize, mByteSize) : mByteSize;
	mDirtyByteSize = 0;
	UpdateConstantBuffer(mResource, mData, static_cast<int>(uploadByteSize));
}
void Vec4UniformBufferData::ReleaseOwnedGpuResources(const char* reason) {
	if (mResource) {
		if (IsUniformBufferOwnerManaged(mGpuOwnerKind)) {
			const std::string tag = MakeUniformBufferReleaseTag(reason, "Vec4UniformBuffer");
			ReleaseD3D12ObjectAfterGpuIdle(mResource, tag.c_str());
		}
		mResource = nullptr;
		mResourceHandle = {};
	}
}

DXGI_FORMAT GetDXGIFormatFromWICFormat(WICPixelFormatGUID& wicFormatGUID) {
	if (wicFormatGUID == GUID_WICPixelFormat128bppRGBAFloat) return DXGI_FORMAT_R32G32B32A32_FLOAT;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGBAHalf) return DXGI_FORMAT_R16G16B16A16_FLOAT;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGBA) return DXGI_FORMAT_R16G16B16A16_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppRGBA) return DXGI_FORMAT_R8G8B8A8_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppBGRA) return DXGI_FORMAT_B8G8R8A8_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppBGR) return DXGI_FORMAT_B8G8R8X8_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppRGBA1010102XR) return DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM;

	else if (wicFormatGUID == GUID_WICPixelFormat32bppRGBA1010102) return DXGI_FORMAT_R10G10B10A2_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppBGRA5551) return DXGI_FORMAT_B5G5R5A1_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppBGR565) return DXGI_FORMAT_B5G6R5_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppGrayFloat) return DXGI_FORMAT_R32_FLOAT;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppGrayHalf) return DXGI_FORMAT_R16_FLOAT;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppGray) return DXGI_FORMAT_R16_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat8bppGray) return DXGI_FORMAT_R8_UNORM;
	else if (wicFormatGUID == GUID_WICPixelFormat8bppAlpha) return DXGI_FORMAT_A8_UNORM;

	else return DXGI_FORMAT_UNKNOWN;
}
WICPixelFormatGUID GetConvertToWICFormat(WICPixelFormatGUID& wicFormatGUID) {
	if (wicFormatGUID == GUID_WICPixelFormatBlackWhite) return GUID_WICPixelFormat8bppGray;
	else if (wicFormatGUID == GUID_WICPixelFormat1bppIndexed) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat2bppIndexed) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat4bppIndexed) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat8bppIndexed) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat2bppGray) return GUID_WICPixelFormat8bppGray;
	else if (wicFormatGUID == GUID_WICPixelFormat4bppGray) return GUID_WICPixelFormat8bppGray;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppGrayFixedPoint) return GUID_WICPixelFormat16bppGrayHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppGrayFixedPoint) return GUID_WICPixelFormat32bppGrayFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat16bppBGR555) return GUID_WICPixelFormat16bppBGRA5551;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppBGR101010) return GUID_WICPixelFormat32bppRGBA1010102;
	else if (wicFormatGUID == GUID_WICPixelFormat24bppBGR) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat24bppRGB) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppPBGRA) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppPRGBA) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat48bppRGB) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat48bppBGR) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppBGRA) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppPRGBA) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppPBGRA) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat48bppRGBFixedPoint) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat48bppBGRFixedPoint) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGBAFixedPoint) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppBGRAFixedPoint) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGBFixedPoint) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGBHalf) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat48bppRGBHalf) return GUID_WICPixelFormat64bppRGBAHalf;
	else if (wicFormatGUID == GUID_WICPixelFormat128bppPRGBAFloat) return GUID_WICPixelFormat128bppRGBAFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat128bppRGBFloat) return GUID_WICPixelFormat128bppRGBAFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat128bppRGBAFixedPoint) return GUID_WICPixelFormat128bppRGBAFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat128bppRGBFixedPoint) return GUID_WICPixelFormat128bppRGBAFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppRGBE) return GUID_WICPixelFormat128bppRGBAFloat;
	else if (wicFormatGUID == GUID_WICPixelFormat32bppCMYK) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppCMYK) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat40bppCMYKAlpha) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat80bppCMYKAlpha) return GUID_WICPixelFormat64bppRGBA;

#if (_WIN32_WINNT >= _WIN32_WINNT_WIN8) || defined(_WIN7_PLATFORM_UPDATE)
	else if (wicFormatGUID == GUID_WICPixelFormat32bppRGB) return GUID_WICPixelFormat32bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppRGB) return GUID_WICPixelFormat64bppRGBA;
	else if (wicFormatGUID == GUID_WICPixelFormat64bppPRGBAHalf) return GUID_WICPixelFormat64bppRGBAHalf;
#endif

	else return GUID_WICPixelFormatDontCare;
}
int GetDXGIFormatBitsPerPixel(DXGI_FORMAT& dxgiFormat) {
	if (dxgiFormat == DXGI_FORMAT_R32G32B32A32_FLOAT) return 128;
	else if (dxgiFormat == DXGI_FORMAT_R16G16B16A16_FLOAT) return 64;
	else if (dxgiFormat == DXGI_FORMAT_R16G16B16A16_UNORM) return 64;
	else if (dxgiFormat == DXGI_FORMAT_R8G8B8A8_UNORM) return 32;
	else if (dxgiFormat == DXGI_FORMAT_B8G8R8A8_UNORM) return 32;
	else if (dxgiFormat == DXGI_FORMAT_B8G8R8X8_UNORM) return 32;
	else if (dxgiFormat == DXGI_FORMAT_R10G10B10_XR_BIAS_A2_UNORM) return 32;

	else if (dxgiFormat == DXGI_FORMAT_R10G10B10A2_UNORM) return 32;
	else if (dxgiFormat == DXGI_FORMAT_B5G5R5A1_UNORM) return 16;
	else if (dxgiFormat == DXGI_FORMAT_B5G6R5_UNORM) return 16;
	else if (dxgiFormat == DXGI_FORMAT_R32_FLOAT) return 32;
	else if (dxgiFormat == DXGI_FORMAT_R16_FLOAT) return 16;
	else if (dxgiFormat == DXGI_FORMAT_R16_UNORM) return 16;
	else if (dxgiFormat == DXGI_FORMAT_R8_UNORM) return 8;
	else if (dxgiFormat == DXGI_FORMAT_A8_UNORM) return 8;
	return 0;
}
ImageData* LoadImageDataFromFile(LPCWSTR filename) {
	HRESULT hr;
	static IWICImagingFactory* wicFactory;
	IWICBitmapDecoder* wicDecoder = NULL;
	IWICBitmapFrameDecode* wicFrame = NULL;
	IWICFormatConverter* wicConverter = NULL;

	DXGI_FORMAT dxgiFormat=DXGI_FORMAT_UNKNOWN;
	int imageWidth = 0, imageHeight = 0;
	int bpp = 0;
	int bpr = 0;
	BYTE* pixelData = nullptr;
	int pixelDataLen = 0;

	bool imageConverted = false;

	if (wicFactory == NULL) {
		CoInitialize(NULL);
		hr = CoCreateInstance(
			CLSID_WICImagingFactory,
			NULL,
			CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(&wicFactory)
		);
		if (FAILED(hr)) return nullptr;
	}
	// load a decoder for the image
	hr = wicFactory->CreateDecoderFromFilename(
		filename,                        // Image we want to load in
		NULL,                            // This is a vendor ID, we do not prefer a specific one so set to null
		GENERIC_READ,                    // We want to read from this file
		WICDecodeMetadataCacheOnLoad,    // We will cache the metadata right away, rather than when needed, which might be unknown
		&wicDecoder                      // the wic decoder to be created
	);
	if (FAILED(hr)) return nullptr;

	// get image from decoder (this will decode the "frame")
	hr = wicDecoder->GetFrame(0, &wicFrame);
	if (FAILED(hr)) return nullptr;

	// get wic pixel format of image
	WICPixelFormatGUID pixelFormat;
	hr = wicFrame->GetPixelFormat(&pixelFormat);
	if (FAILED(hr)) return nullptr;

	// get size of image
	UINT textureWidth, textureHeight;
	hr = wicFrame->GetSize(&textureWidth, &textureHeight);
	if (FAILED(hr)) return nullptr;

	// we are not handling sRGB types in this tutorial, so if you need that support, you'll have to figure
	// out how to implement the support yourself

	// convert wic pixel format to dxgi pixel format
	dxgiFormat = GetDXGIFormatFromWICFormat(pixelFormat);

	// if the format of the image is not a supported dxgi format, try to convert it
	if (dxgiFormat == DXGI_FORMAT_UNKNOWN)
	{
		// get a dxgi compatible wic format from the current image format
		WICPixelFormatGUID convertToPixelFormat = GetConvertToWICFormat(pixelFormat);

		// return if no dxgi compatible format was found
		if (convertToPixelFormat == GUID_WICPixelFormatDontCare) return 0;

		// set the dxgi format
		dxgiFormat = GetDXGIFormatFromWICFormat(convertToPixelFormat);

		// create the format converter
		hr = wicFactory->CreateFormatConverter(&wicConverter);
		if (FAILED(hr)) return nullptr;

		// make sure we can convert to the dxgi compatible format
		BOOL canConvert = FALSE;
		hr = wicConverter->CanConvert(pixelFormat, convertToPixelFormat, &canConvert);
		if (FAILED(hr) || !canConvert) return nullptr;

		// do the conversion (wicConverter will contain the converted image)
		hr = wicConverter->Initialize(wicFrame, convertToPixelFormat, WICBitmapDitherTypeErrorDiffusion, 0, 0, WICBitmapPaletteTypeCustom);
		if (FAILED(hr)) return nullptr;

		// this is so we know to get the image data from the wicConverter (otherwise we will get from wicFrame)
		imageConverted = true;
	}

	int bitsPerPixel = GetDXGIFormatBitsPerPixel(dxgiFormat); // number of bits per pixel
	imageWidth = textureWidth;
	imageHeight = textureHeight;
	bpp = bitsPerPixel;
	bpr = (textureWidth * bitsPerPixel) / 8; // number of bytes in each row of the image data
	pixelDataLen = bpr * textureHeight; // total image size in bytes

	// allocate enough memory for the raw image data, and set imageData to point to that memory
	pixelData = (BYTE*)malloc(pixelDataLen);

	// copy (decoded) raw image data into the newly allocated memory (imageData)
	if (imageConverted)
	{
		// if image format needed to be converted, the wic converter will contain the converted image
		hr = wicConverter->CopyPixels(0, bpr, pixelDataLen, pixelData);
		if (FAILED(hr)) return nullptr;
	}
	else
	{
		// no need to convert, just copy data from the wic frame
		hr = wicFrame->CopyPixels(0, bpr, pixelDataLen, pixelData);
		if (FAILED(hr)) return nullptr;
	}
	ImageData* ret = new ImageData;
	ret->mDXGI_FORMAT = dxgiFormat;
	ret->mImageWidth = imageWidth;
	ret->mImageHeight = imageHeight;
	ret->mPixelData = pixelData;
	ret->mPixelDataLen = pixelDataLen;
	ret->mBPR = bpr;
	ret->mBPP = bpp;
	// return the size of the image. remember to delete the image once your done with it (in this tutorial once its uploaded to the gpu)
	return ret;
}

ImageData* LoadImageDataFromMemory(const void* data, int dataLen) {
	if (!data || dataLen <= 0) {
		return nullptr;
	}

	int width = 0;
	int height = 0;
	int channels = 0;
	stbi_uc* decoded = stbi_load_from_memory(
		static_cast<const stbi_uc*>(data),
		dataLen,
		&width,
		&height,
		&channels,
		4);
	if (!decoded || width <= 0 || height <= 0) {
		if (decoded) {
			stbi_image_free(decoded);
		}
		return nullptr;
	}

	const int bytesPerRow = width * 4;
	const int pixelDataLen = bytesPerRow * height;

	ImageData* ret = new ImageData;
	ret->mDXGI_FORMAT = DXGI_FORMAT_R8G8B8A8_UNORM;
	ret->mImageWidth = width;
	ret->mImageHeight = height;
	ret->mBPP = 32;
	ret->mBPR = bytesPerRow;
	// stb_image uses malloc/free in this project, and all ImageData owners release
	// mPixelData with free(). Adopt the decoded buffer directly to avoid a large
	// startup memcpy for embedded glTF textures.
	ret->mPixelData = decoded;
	ret->mPixelDataLen = pixelDataLen;
	return ret;
}
