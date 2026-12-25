#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "DlssRuntime.h"
#include "CrownShader.h"

#if __has_include("ThirdParty/Streamline/include/sl.h")
#include "ThirdParty/Streamline/include/sl.h"
#include "ThirdParty/Streamline/include/sl_dlss.h"
#include "ThirdParty/Streamline/include/sl_dlss_d.h"
#include "ThirdParty/Streamline/include/sl_dlss_g.h"
#include "ThirdParty/Streamline/include/sl_reflex.h"
#include "ThirdParty/Streamline/include/sl_pcl.h"
#include "ThirdParty/Streamline/include/sl_security.h"

#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

namespace DlssRuntime {
namespace {

HMODULE module = nullptr;
bool initialized = false;
bool presentationHooks = false;
bool loadReconstruction = false, hasSuperResolution = false;
Status status;
sl::ViewportHandle viewport(0);
PFun_slGetFeatureFunction* featureFunction = nullptr;
PFun_slGetNewFrameToken* newFrameToken = nullptr;
PFun_slSetConstants* setConstants = nullptr;
PFun_slEvaluateFeature* evaluateFeature = nullptr;
PFun_slDLSSGetOptimalSettings* optimalSuperResolution = nullptr;
PFun_slDLSSDGetOptimalSettings* optimalReconstruction = nullptr;
PFun_slDLSSSetOptions* setSuperResolutionOptions = nullptr;
PFun_slDLSSDSetOptions* setReconstructionOptions = nullptr;
// AI_NAV_DLSS_FRAME_GENERATION
PFun_slDLSSGSetOptions* setFrameGenerationOptions = nullptr;
PFun_slDLSSGGetState* frameGenerationState = nullptr;
PFun_slReflexSetOptions* setReflexOptions = nullptr;
PFun_slReflexSleep* reflexSleep = nullptr;
PFun_slPCLSetMarker* setMarker = nullptr;
PFun_slSetTagForFrame* setTagForFrame = nullptr;
uint32_t slFrameIndex = 0;
sl::FrameToken* slFrame = nullptr;
uint32_t constantsFrame = ~0u;   // frame index whose common constants are already set
bool frameGenerationRequested = false;

struct ResolutionQuery {
	Quality quality = Quality::Off;
	bool rayReconstruction = false;
	unsigned outputWidth = 0, outputHeight = 0, inputWidth = 0, inputHeight = 0;
};
std::array<ResolutionQuery, 2> resolutionQueries;
std::array<ResolutionQuery, 2> rejectedQueries;
std::atomic_bool outdatedReconstructionDriver = false;
std::atomic_bool outdatedSuperResolutionDriver = false;

struct RenderHistory {
	bool valid = false;
	bool rayReconstruction = false;
	Quality quality = Quality::Off;
	uint32_t inputWidth = 0, inputHeight = 0, outputWidth = 0, outputHeight = 0, frameIndex = 0;
};
RenderHistory lastRendered;

template <typename Proc>
Proc* Load(const char* name) {
	return reinterpret_cast<Proc*>(GetFunction(name));
}

template <typename Proc>
Proc* LoadFeature(sl::Feature feature, const char* name) {
	return reinterpret_cast<Proc*>(GetFeatureFunction(feature, name));
}

const char* ResultName(sl::Result result) {
	switch (result) {
	case sl::Result::eOk: return "ok";
	case sl::Result::eErrorDriverOutOfDate: return "driver_out_of_date";
	case sl::Result::eErrorOSOutOfDate: return "os_out_of_date";
	case sl::Result::eErrorOSDisabledHWS: return "hardware_gpu_scheduling_disabled";
	case sl::Result::eErrorDeviceNotCreated: return "d3d12_device_not_created";
	case sl::Result::eErrorNoSupportedAdapterFound:
	case sl::Result::eErrorAdapterNotSupported: return "adapter_not_supported";
	case sl::Result::eErrorNoPlugins: return "plugin_directory_empty";
	case sl::Result::eErrorFeatureMissing: return "plugin_missing";
	case sl::Result::eErrorFeatureNotSupported: return "feature_not_supported";
	case sl::Result::eErrorFeatureMissingHooks: return "missing_frame_hooks";
	case sl::Result::eErrorFeatureMissingDependency: return "plugin_dependency_missing";
	case sl::Result::eErrorFeatureFailedToLoad: return "plugin_load_failed";
	case sl::Result::eErrorNGXFailed: return "ngx_failed";
	case sl::Result::eErrorMissingInputParameter: return "required_input_missing";
	case sl::Result::eErrorMissingResourceState: return "resource_state_missing";
	case sl::Result::eErrorInvalidParameter: return "invalid_parameter";
	case sl::Result::eErrorMissingConstants: return "frame_constants_missing";
	case sl::Result::eErrorDuplicatedConstants: return "frame_constants_duplicated";
	case sl::Result::eWarnOutOfVRAM: return "insufficient_vram";
	default: return "streamline_error";
	}
}

bool ReportFailure(const char* stage, const char* reason, int result) {
	if (status.reason != reason) {
		std::printf("[DLSS.Streamline] %s status=%s result=%d\n", stage, reason, result);
		std::fflush(stdout);
	}
	status.reason = reason;
	return false;
}

bool ReportFailure(const char* stage, sl::Result result) {
	return ReportFailure(stage, ResultName(result), static_cast<int>(result));
}

std::filesystem::path PluginDirectory() {
	wchar_t path[32768] = {};
	const auto configured = GetEnvironmentVariableW(L"DX12_STREAMLINE_DIR", path, _countof(path));
	if (configured) {
		if (configured >= _countof(path)) return {};
		const std::filesystem::path directory(path);
		return directory.is_absolute() ? directory : std::filesystem::path{};
	}
	const auto length = GetModuleFileNameW(nullptr, path, _countof(path));
	if (length == 0 || length >= _countof(path)) return {};
	return std::filesystem::path(path).parent_path() / L"Streamline" / L"2.9.0";
}

void LogStreamline(sl::LogType type, const char* message) {
	if (!message) return;
	if (std::strstr(message, "0xbad0000c")) {
		if (std::strstr(message, "[sl.dlss_d]")) outdatedReconstructionDriver = true;
		if (std::strstr(message, "[sl.dlss]")) outdatedSuperResolutionDriver = true;
	}
	if (type == sl::LogType::eWarn || type == sl::LogType::eError) {
		std::printf("[DLSS.Streamline] %s", message);
		std::fflush(stdout);
	}
}

sl::DLSSMode Mode(Quality quality) {
	switch (quality) {
	case Quality::Quality: return sl::DLSSMode::eMaxQuality;
	case Quality::Balanced: return sl::DLSSMode::eBalanced;
	case Quality::Performance: return sl::DLSSMode::eMaxPerformance;
	case Quality::UltraPerformance: return sl::DLSSMode::eUltraPerformance;
	case Quality::Native: return sl::DLSSMode::eDLAA;
	default: return sl::DLSSMode::eOff;
	}
}

template <typename Options>
Options OptionsFor(Quality quality, unsigned outputWidth, unsigned outputHeight) {
	Options options;
	options.mode = Mode(quality);
	options.outputWidth = outputWidth;
	options.outputHeight = outputHeight;
	options.colorBuffersHDR = sl::Boolean::eTrue;
	return options;
}

bool QueryFeature(sl::Feature feature, const sl::AdapterInfo& adapter, const char*& reason,
	char (&featureVersion)[32], const char* label) {
	const auto query = Load<PFun_slIsFeatureSupported>("slIsFeatureSupported");
	const auto version = Load<PFun_slGetFeatureVersion>("slGetFeatureVersion");
	if (!query) {
		reason = "support_api_missing";
		return false;
	}
	const auto result = query(feature, adapter);
	reason = ResultName(result);
	sl::FeatureVersion featureInfo;
	if (version && version(feature, featureInfo) == sl::Result::eOk) {
		std::snprintf(status.streamLineVersion, sizeof(status.streamLineVersion), "%s",
			featureInfo.versionSL.toStr().c_str());
		std::snprintf(featureVersion, sizeof(featureVersion), "%s", featureInfo.versionNGX.toStr().c_str());
	}
	std::printf("[DLSS.Streamline] feature=%s supported=%d status=%s result=%d sdk=%s ngx=%s\n",
		label, result == sl::Result::eOk, reason, static_cast<int>(result), status.streamLineVersion, featureVersion);
	std::fflush(stdout);
	return result == sl::Result::eOk;
}

sl::float4x4 Matrix(const DirectX::XMFLOAT4X4& value) {
	sl::float4x4 result;
	for (unsigned row = 0; row < 4; ++row)
		result.setRow(row, { value.m[row][0], value.m[row][1], value.m[row][2], value.m[row][3] });
	return result;
}

sl::float4x4 Matrix(DirectX::FXMMATRIX value) {
	DirectX::XMFLOAT4X4 stored;
	DirectX::XMStoreFloat4x4(&stored, value);
	return Matrix(stored);
}

// Common per-frame constants shared by SR evaluation and DLSS-G.
// Row-major, jitter given separately, motion in render-size pixels.
bool BuildConstants(const Frame& frame, bool reset, sl::Constants& constants) {
	using namespace DirectX;
	const auto view = XMLoadFloat4x4(&frame.view);
	const auto projection = XMLoadFloat4x4(&frame.projection);
	const auto invView = XMMatrixInverse(nullptr, view);
	const auto viewToPrevView = invView * XMLoadFloat4x4(&frame.previousView);
	const auto invProjection = XMMatrixInverse(nullptr, projection);
	const auto clipToPrevClip = invProjection * viewToPrevView * XMLoadFloat4x4(&frame.previousProjection);
	const auto& vp = frame.projection;
	const float nearZ = frame.depthInverted ? vp._43 / (1.f - vp._33) : -vp._43 / vp._33;
	const float farZ = frame.depthInverted ? -vp._43 / vp._33 : vp._43 / (1.f - vp._33);
	if (!(nearZ > 0.f && farZ > nearZ && std::isfinite(farZ) && vp._11 > 0.f && vp._22 > 0.f) ||
		!frame.inputWidth || !frame.inputHeight)
		return false;
	constants.cameraViewToClip = Matrix(frame.projection);
	constants.clipToCameraView = Matrix(invProjection);
	constants.clipToPrevClip = Matrix(clipToPrevClip);
	constants.prevClipToClip = Matrix(XMMatrixInverse(nullptr, clipToPrevClip));
	constants.jitterOffset = { frame.jitter.x, frame.jitter.y };
	constants.mvecScale = { 1.f / frame.inputWidth, 1.f / frame.inputHeight };
	constants.cameraPinholeOffset = { 0.f, 0.f };
	XMFLOAT4X4 camera;
	XMStoreFloat4x4(&camera, invView);
	constants.cameraPos = { camera._41, camera._42, camera._43 };
	constants.cameraUp = { camera._21, camera._22, camera._23 };
	constants.cameraRight = { camera._11, camera._12, camera._13 };
	constants.cameraFwd = { camera._31, camera._32, camera._33 };
	constants.cameraNear = nearZ;
	constants.cameraFar = farZ;
	constants.cameraFOV = 2.f * std::atan(1.f / vp._22);
	constants.cameraAspectRatio = vp._22 / vp._11;
	constants.depthInverted = !frame.rayReconstruction && frame.depthInverted ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	constants.cameraMotionIncluded = frame.cameraMotionIncluded ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	constants.motionVectors3D = sl::Boolean::eFalse;
	constants.motionVectorsJittered = sl::Boolean::eFalse;
	constants.reset = reset ? sl::Boolean::eTrue : sl::Boolean::eFalse;
	if (reset) {
		constants.clipToPrevClip = Matrix(XMMatrixIdentity());
		constants.prevClipToClip = Matrix(XMMatrixIdentity());
	}
	return true;
}

bool ValidateTexture(const Texture& texture, unsigned width, unsigned height) {
	if (!texture.resource) return false;
	const auto desc = texture.resource->GetDesc();
	return desc.Dimension == D3D12_RESOURCE_DIMENSION_TEXTURE2D && desc.Width >= width && desc.Height >= height &&
		desc.SampleDesc.Count == 1;
}

}

bool Initialize(bool enablePresentationHooks, bool rasterOnly) {
	if (initialized) return true;
	const auto directory = PluginDirectory();
	if (directory.empty()) return ReportFailure("initialize", "invalid_plugin_directory", 0);
	const auto library = directory / L"sl.interposer.dll";
	std::error_code error;
	if (!std::filesystem::is_regular_file(library, error))
		return ReportFailure("initialize", "official_streamline_runtime_missing", 0);
	if (!sl::security::verifyEmbeddedSignature(library.c_str()))
		return ReportFailure("initialize", "streamline_signature_failed", 0);
	CrownShader::Boot(" signature");
	module = LoadLibraryExW(library.c_str(), nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
	if (!module) return ReportFailure("initialize", "streamline_load_failed", static_cast<int>(GetLastError()));
	const auto init = Load<PFun_slInit>("slInit");
	featureFunction = Load<PFun_slGetFeatureFunction>("slGetFeatureFunction");
	newFrameToken = Load<PFun_slGetNewFrameToken>("slGetNewFrameToken");
	setConstants = Load<PFun_slSetConstants>("slSetConstants");
	evaluateFeature = Load<PFun_slEvaluateFeature>("slEvaluateFeature");
	if (!init || !featureFunction || !newFrameToken || !setConstants || !evaluateFeature) {
		Shutdown();
		return ReportFailure("initialize", "streamline_exports_missing", 0);
	}
	const wchar_t* paths[] = { directory.c_str() };
	// SR always; ray reconstruction unless raster-only; frame generation with
	// its required Reflex and PCL only when the swap chain will be hooked.
	sl::Feature features[5] = { sl::kFeatureDLSS };
	uint32_t featureCount = 1;
	if (!rasterOnly) features[featureCount++] = sl::kFeatureDLSS_RR;
	if (enablePresentationHooks) {
		features[featureCount++] = sl::kFeatureDLSS_G;
		features[featureCount++] = sl::kFeatureReflex;
		features[featureCount++] = sl::kFeaturePCL;
	}
	sl::Preferences settings;
	settings.pathsToPlugins = paths;
	settings.numPathsToPlugins = _countof(paths);
	settings.featuresToLoad = features;
	settings.numFeaturesToLoad = featureCount;
	settings.flags = sl::PreferenceFlags::eDisableCLStateTracking |
		sl::PreferenceFlags::eUseManualHooking | sl::PreferenceFlags::eUseFrameBasedResourceTagging;
	settings.renderAPI = sl::RenderAPI::eD3D12;
	settings.engine = sl::EngineType::eCustom;
	settings.engineVersion = "1.0";
	settings.projectId = "a04977ab-2db8-4e93-9fb0-05d13c5b3f16";
	settings.logMessageCallback = LogStreamline;
	const auto result = init(settings, sl::kSDKVersion);
	if (result != sl::Result::eOk) {
		Shutdown();
		return ReportFailure("initialize", result);
	}
	initialized = true;
	presentationHooks = enablePresentationHooks;
	loadReconstruction = !rasterOnly;
	status.reason = "device_not_attached";
	std::printf("[DLSS.Streamline] initialized host_headers=%u.%u.%u runtime_path=%ls\n",
		SL_VERSION_MAJOR, SL_VERSION_MINOR, SL_VERSION_PATCH, directory.c_str());
	std::fflush(stdout);
	return true;
}

bool AttachDevice(ID3D12Device* device) {
	return device && AttachDevice(device, device->GetAdapterLuid());
}

bool AttachDevice(ID3D12Device* device, const LUID& luid) {
	if (!initialized || !device) return false;
	const auto attach = Load<PFun_slSetD3DDevice>("slSetD3DDevice");
	if (!attach) return ReportFailure("device", "device_api_missing", 0);
	const auto result = attach(device);
	if (result != sl::Result::eOk) return ReportFailure("device", result);

	LUID localLuid = luid;
	sl::AdapterInfo adapter;
	adapter.deviceLUID = reinterpret_cast<uint8_t*>(&localLuid);
	adapter.deviceLUIDSizeInBytes = sizeof(localLuid);
	status.superResolutionSupported = QueryFeature(sl::kFeatureDLSS, adapter, status.superResolutionReason,
		status.superResolutionVersion, "sr");
	if (loadReconstruction) {
		status.rayReconstructionSupported = QueryFeature(sl::kFeatureDLSS_RR, adapter, status.rayReconstructionReason,
			status.rayReconstructionVersion, "rr");
	} else status.rayReconstructionReason = "not_requested";
	if (presentationHooks) {
		status.frameGenerationSupported = QueryFeature(sl::kFeatureDLSS_G, adapter, status.frameGenerationReason,
			status.frameGenerationVersion, "fg");
		// Reflex and PCL are required with DLSS-G; call SetOptions once even when off.
		setReflexOptions = LoadFeature<PFun_slReflexSetOptions>(sl::kFeatureReflex, "slReflexSetOptions");
		reflexSleep = LoadFeature<PFun_slReflexSleep>(sl::kFeatureReflex, "slReflexSleep");
		setMarker = LoadFeature<PFun_slPCLSetMarker>(sl::kFeaturePCL, "slPCLSetMarker");
		setTagForFrame = Load<PFun_slSetTagForFrame>("slSetTagForFrame");
		if (setReflexOptions) {
			sl::ReflexOptions reflex{};
			reflex.mode = sl::ReflexMode::eOff;
			setReflexOptions(reflex);
		}
		if (status.frameGenerationSupported) {
			setFrameGenerationOptions = LoadFeature<PFun_slDLSSGSetOptions>(sl::kFeatureDLSS_G, "slDLSSGSetOptions");
			frameGenerationState = LoadFeature<PFun_slDLSSGGetState>(sl::kFeatureDLSS_G, "slDLSSGGetState");
			if (!setFrameGenerationOptions || !frameGenerationState || !setReflexOptions || !reflexSleep ||
				!setMarker || !setTagForFrame) {
				status.frameGenerationSupported = false;
				status.frameGenerationReason = "plugin_exports_missing";
			}
		}
	} else {
		status.frameGenerationReason = "presentation_hooks_not_installed";
	}
	if (status.superResolutionSupported) {
		optimalSuperResolution = LoadFeature<PFun_slDLSSGetOptimalSettings>(sl::kFeatureDLSS, "slDLSSGetOptimalSettings");
		setSuperResolutionOptions = LoadFeature<PFun_slDLSSSetOptions>(sl::kFeatureDLSS, "slDLSSSetOptions");
		if (!optimalSuperResolution || !setSuperResolutionOptions) {
			status.superResolutionSupported = false;
			status.superResolutionReason = "plugin_exports_missing";
		}
	}
	if (status.rayReconstructionSupported) {
		optimalReconstruction = LoadFeature<PFun_slDLSSDGetOptimalSettings>(sl::kFeatureDLSS_RR, "slDLSSDGetOptimalSettings");
		setReconstructionOptions = LoadFeature<PFun_slDLSSDSetOptions>(sl::kFeatureDLSS_RR, "slDLSSDSetOptions");
		if (!optimalReconstruction || !setReconstructionOptions) {
			status.rayReconstructionSupported = false;
			status.rayReconstructionReason = "plugin_exports_missing";
		}
	}
	status.serviceReady = true;
	status.reason = "ready";
	return true;
}

void ReleaseSuperResolution() {
	if (!initialized || !hasSuperResolution) return;
	const auto release = Load<PFun_slFreeResources>("slFreeResources");
	if (!release) return;
	const auto result = release(sl::kFeatureDLSS, viewport);
	std::printf("[DLSS.Streamline] release=sr status=%s result=%d\n", ResultName(result), int(result));
	std::fflush(stdout);
	if (result == sl::Result::eOk) hasSuperResolution = false;
	SetInactive();
}

void Shutdown() {
	if (initialized) {
		const auto shutdown = Load<PFun_slShutdown>("slShutdown");
		if (shutdown) shutdown();
	}
	if (module) FreeLibrary(module);
	module = nullptr;
	initialized = false;
	presentationHooks = false;
	loadReconstruction = hasSuperResolution = false;
	status = {};
	resolutionQueries = {};
	rejectedQueries = {};
	outdatedReconstructionDriver = false;
	outdatedSuperResolutionDriver = false;
	lastRendered = {};
	featureFunction = nullptr;
	newFrameToken = nullptr;
	setConstants = nullptr;
	evaluateFeature = nullptr;
	optimalSuperResolution = nullptr;
	optimalReconstruction = nullptr;
	setSuperResolutionOptions = nullptr;
	setReconstructionOptions = nullptr;
	setFrameGenerationOptions = nullptr;
	frameGenerationState = nullptr;
	setReflexOptions = nullptr;
	reflexSleep = nullptr;
	setMarker = nullptr;
	setTagForFrame = nullptr;
	slFrame = nullptr;
	slFrameIndex = 0;
	constantsFrame = ~0u;
	frameGenerationRequested = false;
}

const Status& Snapshot() { return status; }

bool GetRenderSize(Quality quality, bool rayReconstruction, unsigned outputWidth, unsigned outputHeight,
	unsigned& inputWidth, unsigned& inputHeight) {
	inputWidth = outputWidth;
	inputHeight = outputHeight;
	if (quality == Quality::Off || outputWidth == 0 || outputHeight == 0) return false;
	const bool supported = rayReconstruction ? status.rayReconstructionSupported : status.superResolutionSupported;
	if (!supported) return false;
	const bool outdated = rayReconstruction ? outdatedReconstructionDriver.load() : outdatedSuperResolutionDriver.load();
	if (outdated) return ReportFailure("optimal_render_size", "driver_too_old_for_loaded_ngx",
		static_cast<int>(sl::Result::eErrorNGXFailed));

	const auto lane = rayReconstruction ? 1 : 0;
	const auto& rejected = rejectedQueries[lane];
	if (rejected.quality == quality && rejected.outputWidth == outputWidth && rejected.outputHeight == outputHeight)
		return false;
	auto& cached = resolutionQueries[lane];
	if (cached.quality == quality && cached.outputWidth == outputWidth && cached.outputHeight == outputHeight) {
		inputWidth = cached.inputWidth;
		inputHeight = cached.inputHeight;
		return true;
	}

	sl::Result result;
	unsigned width = 0, height = 0;
	if (rayReconstruction) {
		const auto options = OptionsFor<sl::DLSSDOptions>(quality, outputWidth, outputHeight);
		sl::DLSSDOptimalSettings settings;
		result = optimalReconstruction(options, settings);
		width = settings.optimalRenderWidth;
		height = settings.optimalRenderHeight;
	} else {
		auto options = OptionsFor<sl::DLSSOptions>(quality, outputWidth, outputHeight);
		options.useAutoExposure = sl::Boolean::eTrue;
		sl::DLSSOptimalSettings settings;
		result = optimalSuperResolution(options, settings);
		width = settings.optimalRenderWidth;
		height = settings.optimalRenderHeight;
	}
	if (result != sl::Result::eOk) return ReportFailure("optimal_render_size", result);
	if (!width || !height || width > outputWidth || height > outputHeight)
		return ReportFailure("optimal_render_size", "unsupported_render_size", 0);
	cached = { quality, rayReconstruction, outputWidth, outputHeight, width, height };
	inputWidth = width;
	inputHeight = height;
	std::printf("[DLSS.Streamline] optimal feature=%s mode=%u input=%ux%u output=%ux%u\n",
		rayReconstruction ? "rr" : "sr", static_cast<unsigned>(quality), width, height, outputWidth, outputHeight);
	std::fflush(stdout);
	return true;
}

bool Evaluate(ID3D12GraphicsCommandList* commandList, const Frame& frame) {
	const bool supported = frame.rayReconstruction ? status.rayReconstructionSupported : status.superResolutionSupported;
	const auto previous = lastRendered;
	SetInactive();
	if (!supported || !commandList || frame.quality == Quality::Off) return false;

	const auto& depth = frame.rayReconstruction ? frame.linearDepth : frame.hardwareDepth;
	if (!frame.inputWidth || !frame.inputHeight || !frame.outputWidth || !frame.outputHeight ||
		!ValidateTexture(frame.input, frame.inputWidth, frame.inputHeight) ||
		!ValidateTexture(frame.output, frame.outputWidth, frame.outputHeight) ||
		!(frame.output.resource->GetDesc().Flags & D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS) ||
		!ValidateTexture(depth, frame.inputWidth, frame.inputHeight) ||
		!ValidateTexture(frame.motion, frame.inputWidth, frame.inputHeight))
		return ReportFailure("evaluate", "required_frame_textures_missing", 0);

	if (frame.rayReconstruction && (!ValidateTexture(frame.diffuseAlbedo, frame.inputWidth, frame.inputHeight) ||
		!ValidateTexture(frame.specularAlbedo, frame.inputWidth, frame.inputHeight) ||
		!ValidateTexture(frame.normalRoughness, frame.inputWidth, frame.inputHeight) ||
		!ValidateTexture(frame.specularMotion, frame.inputWidth, frame.inputHeight)))
		return ReportFailure("evaluate", "rr_material_guides_missing", 0);

	// With presentation hooks the frame token belongs to the presented frame
	// (BeginFrame); its index drives Reflex, DLSS-G and the constants below.
	const uint32_t tokenIndex = presentationHooks && slFrame ? slFrameIndex : frame.frameIndex;
	auto* token = presentationHooks && slFrame ? slFrame : GetFrameToken(frame.frameIndex);
	if (!token) return ReportFailure("evaluate", "frame_token_missing", 0);
	const bool reset = frame.reset || !previous.valid || previous.frameIndex + 1 != frame.frameIndex ||
		previous.rayReconstruction != frame.rayReconstruction || previous.quality != frame.quality ||
		previous.inputWidth != frame.inputWidth || previous.inputHeight != frame.inputHeight ||
		previous.outputWidth != frame.outputWidth || previous.outputHeight != frame.outputHeight;
	sl::Constants constants;
	if (!BuildConstants(frame, reset, constants)) return ReportFailure("evaluate", "invalid_camera_projection", 0);
	auto result = constantsFrame == tokenIndex ? sl::Result::eOk : setConstants(constants, *token, viewport);
	if (result != sl::Result::eOk) return ReportFailure("constants", result);
	constantsFrame = tokenIndex;

	const auto feature = frame.rayReconstruction ? sl::kFeatureDLSS_RR : sl::kFeatureDLSS;
	if (frame.rayReconstruction) {
		auto options = OptionsFor<sl::DLSSDOptions>(frame.quality, frame.outputWidth, frame.outputHeight);
		options.normalRoughnessMode = sl::DLSSDNormalRoughnessMode::ePacked;
		options.worldToCameraView = Matrix(frame.view);
		options.cameraViewToWorld = Matrix(DirectX::XMMatrixInverse(nullptr, DirectX::XMLoadFloat4x4(&frame.view)));
		result = setReconstructionOptions(viewport, options);
	} else {
		auto options = OptionsFor<sl::DLSSOptions>(frame.quality, frame.outputWidth, frame.outputHeight);
		options.useAutoExposure = sl::Boolean::eTrue;
		result = setSuperResolutionOptions(viewport, options);
	}
	if (result != sl::Result::eOk) return ReportFailure("options", result);

	const sl::Extent inputExtent{ 0, 0, frame.inputWidth, frame.inputHeight };
	const sl::Extent outputExtent{ 0, 0, frame.outputWidth, frame.outputHeight };
	std::array<sl::Resource, 8> resources;
	std::array<sl::ResourceTag, 8> tags;
	std::array<const sl::BaseStructure*, 9> inputs = { &viewport };
	unsigned count = 0;
	const auto add = [&](const Texture& texture, sl::BufferType type, const sl::Extent& extent) {
		resources[count] = { sl::ResourceType::eTex2d, texture.resource, static_cast<uint32_t>(texture.state) };
		tags[count] = { &resources[count], type, sl::ResourceLifecycle::eValidUntilEvaluate, &extent };
		inputs[count + 1] = &tags[count];
		++count;
	};
	add(frame.input, sl::kBufferTypeScalingInputColor, inputExtent);
	add(frame.output, sl::kBufferTypeScalingOutputColor, outputExtent);
	add(depth, frame.rayReconstruction ? sl::kBufferTypeLinearDepth : sl::kBufferTypeDepth, inputExtent);
	add(frame.motion, sl::kBufferTypeMotionVectors, inputExtent);
	if (frame.rayReconstruction) {
		add(frame.diffuseAlbedo, sl::kBufferTypeAlbedo, inputExtent);
		add(frame.specularAlbedo, sl::kBufferTypeSpecularAlbedo, inputExtent);
		add(frame.normalRoughness, sl::kBufferTypeNormalRoughness, inputExtent);
		add(frame.specularMotion, sl::kBufferTypeSpecularMotionVectors, inputExtent);
	}
	result = evaluateFeature(feature, *token, inputs.data(), count + 1, commandList);
	if (result != sl::Result::eOk) {
		if (result == sl::Result::eErrorNGXFailed || result == sl::Result::eWarnOutOfVRAM) {
			rejectedQueries[frame.rayReconstruction ? 1 : 0] = {
				frame.quality, frame.rayReconstruction, frame.outputWidth, frame.outputHeight,
				frame.inputWidth, frame.inputHeight
			};
		}
		const bool outdated = frame.rayReconstruction ? outdatedReconstructionDriver.load() : outdatedSuperResolutionDriver.load();
		if (outdated && result == sl::Result::eErrorNGXFailed) {
			return ReportFailure("evaluate", "driver_too_old_for_loaded_ngx", static_cast<int>(result));
		}
		return ReportFailure("evaluate", result);
	}

	lastRendered = { true, frame.rayReconstruction, frame.quality, frame.inputWidth, frame.inputHeight,
		frame.outputWidth, frame.outputHeight, frame.frameIndex };
	status.rayReconstructionActive = frame.rayReconstruction;
	status.superResolutionActive = !frame.rayReconstruction;
	hasSuperResolution |= !frame.rayReconstruction;
	status.reason = "active";
	++status.successfulEvaluations;
	if (reset) {
		std::printf("[DLSS.Streamline] evaluate=ok feature=%s frame=%u reset=1 input=%ux%u output=%ux%u successful=%llu\n",
			frame.rayReconstruction ? "rr" : "sr", frame.frameIndex, frame.inputWidth, frame.inputHeight,
			frame.outputWidth, frame.outputHeight, static_cast<unsigned long long>(status.successfulEvaluations));
		std::fflush(stdout);
	}
	return true;
}

void SetInactive() {
	status.rayReconstructionActive = false;
	status.superResolutionActive = false;
	lastRendered.valid = false;
}

// ---------------------------------------------------------------- AI_NAV_DLSS_FRAME_GENERATION
bool PresentationHooks() { return initialized && presentationHooks; }

void BeginFrame() {
	if (!PresentationHooks()) return;
	++slFrameIndex;
	slFrame = GetFrameToken(slFrameIndex);
	if (!slFrame) return;
	// Reflex sleep at frame start, before input and simulation; required
	// every frame even with Reflex off.
	if (reflexSleep) reflexSleep(*slFrame);
	if (setMarker) setMarker(sl::PCLMarker::eSimulationStart, *slFrame);
}

void SetMarker(Marker marker) {
	if (!PresentationHooks() || !slFrame || !setMarker) return;
	sl::PCLMarker m = sl::PCLMarker::eSimulationEnd;
	switch (marker) {
	case Marker::SimulationEnd: m = sl::PCLMarker::eSimulationEnd; break;
	case Marker::RenderSubmitStart: m = sl::PCLMarker::eRenderSubmitStart; break;
	case Marker::RenderSubmitEnd: m = sl::PCLMarker::eRenderSubmitEnd; break;
	case Marker::PresentStart: m = sl::PCLMarker::ePresentStart; break;
	case Marker::PresentEnd: m = sl::PCLMarker::ePresentEnd; break;
	}
	setMarker(m, *slFrame);
}

uint32_t CurrentFrameIndex() { return slFrameIndex; }

bool SetFrameConstants(const Frame& frame) {
	if (!PresentationHooks() || !slFrame || !setConstants) return false;
	if (constantsFrame == slFrameIndex) return true;   // SR already set them this frame
	sl::Constants constants;
	if (!BuildConstants(frame, frame.reset, constants)) return ReportFailure("fg_constants", "invalid_camera_projection", 0);
	const auto result = setConstants(constants, *slFrame, viewport);
	if (result != sl::Result::eOk) return ReportFailure("fg_constants", result);
	constantsFrame = slFrameIndex;
	return true;
}

bool EnableFrameGeneration(bool on) {
	if (!PresentationHooks() || !status.frameGenerationSupported || !setFrameGenerationOptions) return false;
	if (on == frameGenerationRequested) return true;
	sl::DLSSGOptions options{};
	options.mode = on ? sl::DLSSGMode::eOn : sl::DLSSGMode::eOff;
	options.numFramesToGenerate = 1;
	// Pause menus switch FG off and on again; keep its resources to avoid a hitch.
	options.flags = sl::DLSSGFlags::eRetainResourcesWhenOff;
	auto result = setFrameGenerationOptions(viewport, options);
	if (result != sl::Result::eOk) return ReportFailure("fg_options", result);
	// Reflex low latency is required while DLSS-G runs.
	sl::ReflexOptions reflex{};
	reflex.mode = on ? sl::ReflexMode::eLowLatency : sl::ReflexMode::eOff;
	result = setReflexOptions(reflex);
	if (result != sl::Result::eOk) return ReportFailure("reflex_options", result);
	frameGenerationRequested = on;
	std::printf("[DLSS.Streamline] frame_generation=%s reflex=%s frame=%u\n", on ? "on" : "off",
		on ? "low_latency" : "off", slFrameIndex);
	std::fflush(stdout);
	return true;
}

bool TagFrameGeneration(ID3D12GraphicsCommandList* commandList, const Texture& depth, const Texture& motion,
	unsigned renderWidth, unsigned renderHeight, const Texture& hudless, unsigned width, unsigned height) {
	if (!PresentationHooks() || !frameGenerationRequested || !slFrame || !setTagForFrame || !commandList ||
		!ValidateTexture(depth, renderWidth, renderHeight) || !ValidateTexture(motion, renderWidth, renderHeight) ||
		!ValidateTexture(hudless, width, height))
		return false;
	const sl::Extent render{ 0, 0, renderWidth, renderHeight };
	const sl::Extent full{ 0, 0, width, height };
	sl::Resource resources[3] = {
		{ sl::ResourceType::eTex2d, depth.resource, static_cast<uint32_t>(depth.state) },
		{ sl::ResourceType::eTex2d, motion.resource, static_cast<uint32_t>(motion.state) },
		{ sl::ResourceType::eTex2d, hudless.resource, static_cast<uint32_t>(hudless.state) },
	};
	const sl::ResourceTag tags[3] = {
		{ &resources[0], sl::kBufferTypeDepth, sl::ResourceLifecycle::eValidUntilPresent, &render },
		{ &resources[1], sl::kBufferTypeMotionVectors, sl::ResourceLifecycle::eValidUntilPresent, &render },
		{ &resources[2], sl::kBufferTypeHUDLessColor, sl::ResourceLifecycle::eValidUntilPresent, &full },
	};
	const auto result = setTagForFrame(*slFrame, viewport, tags, 3, commandList);
	if (result != sl::Result::eOk) return ReportFailure("fg_tags", result);
	return true;
}

FrameGenerationState FrameGeneration() {
	FrameGenerationState out;
	out.supported = status.frameGenerationSupported;
	out.requested = frameGenerationRequested;
	out.reason = status.frameGenerationReason;
	if (!out.supported || !frameGenerationState) return out;
	sl::DLSSGState state{};
	if (frameGenerationState(viewport, state, nullptr) != sl::Result::eOk) { out.reason = "state_query_failed"; return out; }
	out.framesPerRender = state.numFramesActuallyPresented ? state.numFramesActuallyPresented : 1;
	out.running = frameGenerationRequested && state.status == sl::DLSSGStatus::eOk && out.framesPerRender > 1;
	out.reason = state.status == sl::DLSSGStatus::eOk ? (out.running ? "running" : (out.requested ? "starting" : "off")) :
		(uint32_t(state.status) & uint32_t(sl::DLSSGStatus::eFailResolutionTooLow)) ? "resolution_too_low" :
		(uint32_t(state.status) & uint32_t(sl::DLSSGStatus::eFailReflexNotDetectedAtRuntime)) ? "reflex_not_detected" :
		(uint32_t(state.status) & uint32_t(sl::DLSSGStatus::eFailHDRFormatNotSupported)) ? "hdr_format_not_supported" :
		(uint32_t(state.status) & uint32_t(sl::DLSSGStatus::eFailCommonConstantsInvalid)) ? "common_constants_invalid" :
		(uint32_t(state.status) & uint32_t(sl::DLSSGStatus::eFailGetCurrentBackBufferIndexNotCalled)) ? "backbuffer_index_not_queried" :
		"dlssg_error";
	return out;
}

FARPROC GetFunction(const char* name) { return module ? GetProcAddress(module, name) : nullptr; }

void* GetFeatureFunction(uint32_t feature, const char* name) {
	void* address = nullptr;
	if (initialized && featureFunction && featureFunction(feature, name, address) == sl::Result::eOk) return address;
	return nullptr;
}

sl::FrameToken* GetFrameToken(uint32_t frameIndex) {
	sl::FrameToken* token = nullptr;
	if (initialized && newFrameToken && newFrameToken(token, &frameIndex) == sl::Result::eOk) return token;
	return nullptr;
}

bool UpgradeInterface(IUnknown** object) {
	const auto upgrade = initialized ? Load<PFun_slUpgradeInterface>("slUpgradeInterface") : nullptr;
	return object && *object && upgrade && upgrade(reinterpret_cast<void**>(object)) == sl::Result::eOk;
}

}
#else
namespace DlssRuntime {
bool Initialize(bool, bool) { return false; }
void ReleaseSuperResolution() {}
bool AttachDevice(ID3D12Device*) { return false; }
bool AttachDevice(ID3D12Device*, const LUID&) { return false; }
void Shutdown() {}
const Status& Snapshot() {
	static const Status unavailable = [] {
		Status status;
		status.reason = "streamline_sdk_headers_not_installed";
		return status;
	}();
	return unavailable;
}
bool GetRenderSize(Quality, bool, unsigned outputWidth, unsigned outputHeight, unsigned& width, unsigned& height) {
	width = outputWidth;
	height = outputHeight;
	return false;
}
bool Evaluate(ID3D12GraphicsCommandList*, const Frame&) { return false; }
void SetInactive() {}
FARPROC GetFunction(const char*) { return nullptr; }
void* GetFeatureFunction(uint32_t, const char*) { return nullptr; }
sl::FrameToken* GetFrameToken(uint32_t) { return nullptr; }
bool UpgradeInterface(IUnknown**) { return false; }
bool PresentationHooks() { return false; }
void BeginFrame() {}
void SetMarker(Marker) {}
uint32_t CurrentFrameIndex() { return 0; }
bool SetFrameConstants(const Frame&) { return false; }
bool EnableFrameGeneration(bool) { return false; }
bool TagFrameGeneration(ID3D12GraphicsCommandList*, const Texture&, const Texture&, unsigned, unsigned,
	const Texture&, unsigned, unsigned) { return false; }
FrameGenerationState FrameGeneration() { return {}; }
}
#endif
