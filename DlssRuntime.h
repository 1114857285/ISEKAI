#pragma once

#include <d3d12.h>
#include <DirectXMath.h>
#include <cstdint>

namespace sl { struct FrameToken; }

namespace DlssRuntime {

enum class Quality { Off, Quality, Balanced, Performance, UltraPerformance, Native };

struct Texture {
	ID3D12Resource* resource = nullptr;
	D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
};

struct Frame {
	Quality quality = Quality::Balanced;
	bool rayReconstruction = true;
	bool reset = false;
	bool cameraMotionIncluded = true;
	bool depthInverted = false;
	uint32_t frameIndex = 0;
	uint32_t inputWidth = 0, inputHeight = 0, outputWidth = 0, outputHeight = 0;
	DirectX::XMFLOAT4X4 view = {}, projection = {}, previousView = {}, previousProjection = {};
	DirectX::XMFLOAT2 jitter = {};
	Texture input, output, linearDepth, hardwareDepth, motion;
	Texture diffuseAlbedo, specularAlbedo, normalRoughness, specularMotion;
};

struct Status {
	bool serviceReady = false;
	bool superResolutionSupported = false;
	bool rayReconstructionSupported = false;
	bool frameGenerationSupported = false;
	bool superResolutionActive = false;
	bool rayReconstructionActive = false;
	const char* reason = "not_initialized";
	const char* superResolutionReason = "not_queried";
	const char* rayReconstructionReason = "not_queried";
	const char* frameGenerationReason = "not_queried";
	char streamLineVersion[32] = {};
	char superResolutionVersion[32] = {};
	char rayReconstructionVersion[32] = {};
	char frameGenerationVersion[32] = {};
	uint64_t successfulEvaluations = 0;
};

// Call before any DXGI/D3D12 use. Keep the optional backend unloaded when its
// signed DLL is absent, and shut it down after draining the graphics queue.
bool Initialize(bool enablePresentationHooks = false, bool rasterOnly = false);
bool AttachDevice(ID3D12Device* device);
bool AttachDevice(ID3D12Device* device, const LUID& adapter);
void Shutdown();
const Status& Snapshot();

bool GetRenderSize(Quality quality, bool rayReconstruction, unsigned outputWidth, unsigned outputHeight,
	unsigned& inputWidth, unsigned& inputHeight);
bool Evaluate(ID3D12GraphicsCommandList* commandList, const Frame& frame);
void SetInactive();
// Only after the evaluation command list has retired. More than just
// clearing the activity flag: dispose of the viewport's NGX resources.
void ReleaseSuperResolution();

FARPROC GetFunction(const char* name);
void* GetFeatureFunction(uint32_t feature, const char* name);
sl::FrameToken* GetFrameToken(uint32_t frameIndex);
bool UpgradeInterface(IUnknown** object);

// AI_NAV_DLSS_FRAME_GENERATION. DLSS Frame Generation + Reflex (Streamline
// 2.9.0 sl.dlss_g / sl.reflex / sl.pcl). Only when Initialize() was called
// with presentation hooks and the swap chain came from an upgraded factory.
// One Streamline frame per presented frame: BeginFrame() takes the token,
// runs Reflex sleep and marks simulation start; all later markers, the
// common constants, SR evaluation and FG tags use that same frame index.
enum class Marker { SimulationEnd, RenderSubmitStart, RenderSubmitEnd, PresentStart, PresentEnd };
bool PresentationHooks();
void BeginFrame();
void SetMarker(Marker marker);
uint32_t CurrentFrameIndex();
// Common constants for the current frame when SR did not set them (FG only).
// Uses view/projection/previous*, jitter, input size, depthInverted, reset.
bool SetFrameConstants(const Frame& frame);
// Turns DLSS-G on or off (takes effect at the next Present) and Reflex low
// latency with it. Returns false when FG is not supported.
bool EnableFrameGeneration(bool on);
// Tags the FG inputs for the current frame. Depth and motion are at render
// size; HUD-less colour matches the back buffer. Valid until Present.
bool TagFrameGeneration(ID3D12GraphicsCommandList* commandList, const Texture& depth, const Texture& motion,
	unsigned renderWidth, unsigned renderHeight, const Texture& hudless, unsigned width, unsigned height);
struct FrameGenerationState {
	bool supported = false;
	bool requested = false;
	bool running = false;          // DLSS-G reports eOk and presents more than one frame
	uint32_t framesPerRender = 1;  // presented frames per rendered frame
	const char* reason = "not_queried";
};
FrameGenerationState FrameGeneration();

}
