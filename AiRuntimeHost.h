/*
Interview Review Notes / 面接レビュー注釈
JP: AI Native Runtime と Game DevTools Protocol の中核です。AI がゲーム内部データを安全に読むための境界を明示します。
EN: Core AI Native Runtime and Game DevTools Protocol code. It exposes safe read-oriented game data boundaries for AI review and tools.
Focus: AI Native Runtime host / Game DevTools Protocol.
*/

#pragma once

#include "AiBridgeObservationWriter.h"
#include "AiDomainMaturityRegistry.h"
#include "AiRequestLifecycleController.h"
#include "AiRequestLifecycleRegistry.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <vector>

struct EffectsLiveBoundsSnapshot;
struct AiVfxProjectionContext;

// Reuse the evidence store's SHA-256 implementation for actual captured files.
bool AiRuntimeComputeEvidenceFileSha256(const std::string& path, std::string& hash);

// JP: AI が実行できる操作範囲を段階で表します。面接では「なぜ mutation を
//     すぐ許可しないのか」を説明するための中心 enum です。
// EN: Access levels define how far an AI request may go. This enum is the
//     short interview answer for why mutation is not enabled by default.
enum class AiRuntimeAccessLevel {
	ReadOnly,
	CaptureOnly,
	DebugMutation,
	DraftAuthoring
};

// JP: ResultBus に流れる実行結果の安定状態です。失敗を曖昧にせず、
//     Rejected と Failed を分けて後続評価で扱えるようにしています。
// EN: Stable ResultBus states. Rejected means a request was blocked by policy;
//     Failed means the allowed work could not complete.
enum class AiRuntimeResultStatus {
	Queued,
	Ok,
	Rejected,
	Failed
};

// JP: Runtime の起動設定です。self-test や P3 feature request はすべて
//     default-off / explicit-on にして、デモ時だけ安全に有効化します。
// EN: Runtime startup configuration. Self-tests and P3 feature requests are
//     default-off and explicit-on so demos remain controlled.
struct AiRuntimeConfig {
	bool enabled = false;
	bool log = false;
	bool selfTest = false;
	float observeHz = 5.0f;
	std::wstring artifactDirectory = L"Res/AiBridge/Pipeline";
	std::string selfTestVfxPath = "Res/Effects/hit_impact.dxvfx";
	std::string selfTestSidecarRoiExtensionPath;
	bool selfTestP3FeatureRequest = false;
	std::string selfTestP3FeatureRequestId = "p3_runtime_validation_smoke_001";
	std::string selfTestP3FeatureSourceStage = "PostProcessBeforeDebugUiCappedCrop";
	uint32_t selfTestP3FeatureWidth = 320;
	uint32_t selfTestP3FeatureHeight = 180;
	bool selfTestP8RPlusRoiAttributionRequest = false;
	std::string selfTestP8RPlusRoiAttributionRequestId = "p8r_plus_roi_runtime_validation_001";
	uint32_t selfTestP8RPlusRoiX = 720;
	uint32_t selfTestP8RPlusRoiY = 310;
	uint32_t selfTestP8RPlusRoiWidth = 160;
	uint32_t selfTestP8RPlusRoiHeight = 140;
	bool selfTestP8RPlusLightingColorRequest = false;
	std::string selfTestP8RPlusLightingColorRequestId = "p8r_plus_lighting_color_runtime_validation_001";
	uint32_t selfTestP8RPlusLightingColorX = 320;
	uint32_t selfTestP8RPlusLightingColorY = 120;
	uint32_t selfTestP8RPlusLightingColorWidth = 640;
	uint32_t selfTestP8RPlusLightingColorHeight = 480;
	bool selfTestP8RPlusIdAttributionTarget = false;
	bool selfTestP8RPlusStaticModelTarget = false;
	bool selfTestP9IOcclusionDepthObjectIdRequest = false;
	std::string selfTestP9IOcclusionDepthObjectIdRequestId = "p9i_true_occlusion_probe_runtime_001";
	uint64_t lifecycleDefaultTimeoutMs = 30000;
	AiRuntimeAccessLevel maxAccess = AiRuntimeAccessLevel::CaptureOnly;
	// Optional native write-boundary capture. SDK clamps budgets; default off.
	AiDataChangeJournalConfig dataChanges = {};
};

// JP: AI/Agent に公開してよい能力の一覧です。Capability は「できること」の
//     看板であり、実際の実行は schema と safety gate を通ります。
// EN: Public capability descriptor. Capabilities advertise what exists, while
//     actual execution still passes through schema validation and safety gates.
struct AiRuntimeCapability {
	std::string domain;
	std::string name;
	std::string access;
	std::string description;
};

// JP: Game DevTools Protocol / AI Runtime の schema registry 用 descriptor。
//     外部 Agent はまずこれを読み、domain と request/result 形状を理解します。
// EN: Schema registry descriptor for AI Runtime and Game DevTools Protocol.
//     Agents read this before constructing domain requests or interpreting results.
struct AiRuntimeSchemaDescriptor {
	std::string name;
	std::string domain;
	std::string version;
	std::string access;
	std::string description;
	std::string schemaJson;
};

struct AiRuntimeSnapshot {
	uint64_t frameId = 0;
	uint64_t fixedTick = 0;
	double timeSeconds = 0.0;
	std::string domain;
	std::string summaryJson;
};

struct AiRuntimeTraceEvent {
	uint64_t frameId = 0;
	uint64_t fixedTick = 0;
	double timeSeconds = 0.0;
	std::string phase;
	std::string system;
	std::string entity;
	std::string event;
	std::string reason;
	std::string dataJson;
	std::string correlationId;
};

// JP: AI から Runtime へ入る command envelope。domain/tool/payload/access を
//     分離し、将来 MCP/HTTP に出しても同じ安全境界を保てる形にしています。
// EN: Command envelope from AI into the runtime. Domain/tool/payload/access are
//     separated so future transports can reuse the same safety model.
struct AiRuntimeCommandRequest {
	uint64_t id = 0;
	std::string domain;
	std::string tool;
	std::string payloadJson;
	AiRuntimeAccessLevel requestedAccess = AiRuntimeAccessLevel::ReadOnly;
	bool requiresHumanApproval = false;
};

// JP: AI へ返す result envelope。artifactPath と metricsJson を分けることで、
//     画像や feature JSON を直接貼らず hash-pinned sidecar として扱えます。
// EN: Result envelope returned to AI. Artifact paths and metrics are separated
//     so images/features can remain hash-pinned sidecar files.
struct AiRuntimeCommandResult {
	uint64_t id = 0;
	AiRuntimeResultStatus status = AiRuntimeResultStatus::Queued;
	std::string requestId;
	std::string correlationId;
	std::string domain;
	std::string tool;
	std::string message;
	std::string errorCode;
	std::string artifactPath;
	std::string payloadJson;
	std::string metricsJson;
};

// JP: P3 Render.getFeatureSummary の最小 request。低解像度・明示 request・
//     readback gate を前提に、画面証拠を AI が扱える数値へ変換します。
// EN: Minimal P3 Render.getFeatureSummary request. It converts bounded render
//     evidence into AI-readable metrics behind explicit request gates.
struct AiRuntimeP3FeatureRequest {
	uint64_t commandId = 0;
	std::string requestId;
	std::string correlationId;
	std::string taskProfile;
	std::string sourceStage = "PostProcessBeforeDebugUiCappedCrop";
	bool wantsLuminanceHistogram = false;
	bool wantsRoiBoundsPreview = false;
	uint32_t requestedWidth = 320;
	uint32_t requestedHeight = 180;
};

struct AiRuntimeP3LuminanceHistogramSummary {
	bool available = false;
	uint64_t sampleCount = 0;
	uint64_t bins[16] = {};
	double minLuminance = 0.0;
	double maxLuminance = 0.0;
	double meanLuminance = 0.0;
};

struct AiRuntimeP3RoiBoundsPreviewSummary {
	bool available = false;
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	uint64_t candidatePixels = 0;
	double threshold = 0.0;
	std::string method = "luminance_threshold";
};

struct AiRuntimeP3FeatureExtractionSummary {
	bool accepted = true;
	std::string status = "FeatureSummaryJsonWritten";
	std::string errorCode;
	std::string message;
	uint32_t captureWidth = 0;
	uint32_t captureHeight = 0;
	uint32_t cropX = 0;
	uint32_t cropY = 0;
	uint32_t rowPitchBytes = 0;
	uint64_t readbackBytes = 0;
	uint64_t submittedFenceValue = 0;
	uint64_t completedFenceValue = 0;
	bool gpuWorkSubmitted = true;
	bool copyTextureRegionExecuted = true;
	bool readbackPerformed = true;
	bool cpuMapPerformed = true;
	bool fenceCompletedBeforeMap = true;
	bool artifactValidated = false;
	AiRuntimeP3LuminanceHistogramSummary luminanceHistogram;
	AiRuntimeP3RoiBoundsPreviewSummary roiBoundsPreview;
};

struct AiRuntimeP8RPlusRoiAttributionRequest {
	uint64_t commandId = 0;
	std::string requestId;
	std::string correlationId;
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	std::string coordinateSpace = "full_client_physical_pixels";
};

struct AiRuntimeP8RPlusIdHistogramBin {
	uint32_t id = 0;
	uint64_t count = 0;
	double coverage = 0.0;
};

struct AiRuntimeP8RPlusIdHistogramSummary {
	bool available = false;
	uint64_t sampleCount = 0;
	uint64_t unknownIdCount = 0;
	uint32_t dominantId = 0;
	uint64_t dominantCount = 0;
	double dominantCoverage = 0.0;
	std::vector<AiRuntimeP8RPlusIdHistogramBin> topBins;
};

struct AiRuntimeP8RPlusRoiAttributionSummary {
	bool accepted = true;
	std::string status = "RoiDiagnosisJsonWritten";
	std::string errorCode;
	std::string message;
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t rowPitchBytes = 0;
	uint64_t readbackBytesPerBuffer = 0;
	uint64_t submittedFenceValue = 0;
	uint64_t completedFenceValue = 0;
	bool gpuWorkSubmitted = true;
	bool copyTextureRegionExecuted = true;
	bool readbackPerformed = true;
	bool cpuMapPerformed = true;
	bool fenceCompletedBeforeMap = true;
	bool artifactValidated = false;
	AiRuntimeP8RPlusIdHistogramSummary objectIdHistogram;
	AiRuntimeP8RPlusIdHistogramSummary materialIdHistogram;
};

struct AiRuntimeP8RPlusScalarStatsSummary {
	bool available = false;
	uint64_t sampleCount = 0;
	uint64_t validSampleCount = 0;
	double validPixelRatio = 0.0;
	double minValue = 0.0;
	double maxValue = 0.0;
	double meanValue = 0.0;
	double variance = 0.0;
	uint64_t histogramBins[16] = {};
	std::string sourceKind;
	std::string missingReason;
};

struct AiRuntimeP8RPlusObjectMaskOnlyStatsSummary {
	bool available = false;
	uint32_t dominantObjectId = 0;
	uint32_t dominantMaterialId = 0;
	uint64_t sampleCount = 0;
	uint64_t maskedSampleCount = 0;
	uint64_t excludedPixelCount = 0;
	double maskCoverage = 0.0;
	std::string sourceKind = "same_request_object_material_id_mask";
	std::string missingReason;
	AiRuntimeP8RPlusScalarStatsSummary maskedFinalHdrLuminanceStats;
	AiRuntimeP8RPlusScalarStatsSummary maskedPostprocessLuminanceStats;
	AiRuntimeP8RPlusScalarStatsSummary maskedDepthStats;
	AiRuntimeP8RPlusScalarStatsSummary maskedNormalStats;
	bool maskedPrepostDeltaAvailable = false;
	double maskedPreToPostMeanDelta = 0.0;
	std::string interpretation;
};

struct AiRuntimeP9IOcclusionTargetDepthComparisonSummary {
	bool available = false;
	uint32_t inferredTargetObjectId = 0;
	uint64_t targetSampleCount = 0;
	uint64_t sceneSampleCount = 0;
	double targetMeanDepth = 0.0;
	double sceneMeanDepth = 0.0;
	double targetCoverage = 0.0;
	double meanDepthDelta = 0.0;
	std::string support = "partial";
	std::string missingReason;
};

struct AiRuntimeP9IOcclusionDepthObjectIdSummary {
	bool accepted = true;
	std::string status = "OcclusionProbeJsonWritten";
	std::string errorCode;
	std::string message;
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
	uint32_t objectIdRowPitchBytes = 0;
	uint32_t materialIdRowPitchBytes = 0;
	uint32_t depthRowPitchBytes = 0;
	uint64_t objectIdReadbackBytes = 0;
	uint64_t materialIdReadbackBytes = 0;
	uint64_t depthReadbackBytes = 0;
	uint64_t submittedFenceValue = 0;
	uint64_t completedFenceValue = 0;
	bool gpuWorkSubmitted = true;
	bool copyTextureRegionExecuted = true;
	bool readbackPerformed = true;
	bool cpuMapPerformed = true;
	bool fenceCompletedBeforeMap = true;
	bool artifactValidated = false;
	bool trueOcclusionSupported = false;
	AiRuntimeP8RPlusScalarStatsSummary depthStats;
	AiRuntimeP8RPlusIdHistogramSummary objectIdHistogram;
	AiRuntimeP8RPlusIdHistogramSummary materialIdHistogram;
	AiRuntimeP9IOcclusionTargetDepthComparisonSummary targetVsSceneDepthComparison;
};

struct AiRuntimeP8RPlusStaticMaterialSlotMetadata {
	bool available = false;
	std::string assetLookupStatus = "not_requested";
	uint32_t assetId = 0;
	uint32_t materialSlot = 0;
	std::string assetPathOrDebugLabel;
	std::string materialSlotNameOrIndex;
	std::string baseColorTexturePath;
	std::string normalTexturePath;
	std::string roughnessTexturePath;
	std::string metallicTexturePath;
	std::string aoTexturePath;
	std::string emissiveTexturePath;
	std::string lightingModel;
	std::string shaderVariant;
	std::string missingMetadata;
};

struct AiRuntimeP8RPlusBloomTonemapContributionProbeSummary {
	bool available = false;
	std::string sourceKind = "runtime_postprocess_settings_and_bloom_pyramid_snapshot";
	std::string missingReason;
	bool settingsSnapshotAvailable = false;
	std::string postLookProfile;
	bool postBloomEnabled = false;
	bool postBloomPyramid = false;
	int postBloomQuality = 0;
	float postBloomThreshold = 0.0f;
	float postBloomSoftKnee = 0.0f;
	float postBloomStrength = 0.0f;
	float postBloomRadius = 0.0f;
	float postToneExposure = 0.0f;
	bool postToneAces = false;
	float postColorContrast = 0.0f;
	float postColorSaturation = 0.0f;
	float postColorVibrance = 0.0f;
	float postColorBlackPoint = 0.0f;
	float postOutputGamma = 0.0f;
	bool bloomPyramidSnapshotAvailable = false;
	bool bloomPyramidActive = false;
	uint32_t bloomLevelCount = 0;
	std::string bloomFormat;
	bool postprocessOrTonemapBrighteningSupported = false;
	bool bloomSpecificContributionSupported = false;
	bool toneMappingCurveSampleSupported = false;
	double fullRoiPreToPostMeanDelta = 0.0;
	double objectMaskPreToPostMeanDelta = 0.0;
	std::string supportLevel = "settings_snapshot_only";
	std::string developerMeaning;
};

struct AiRuntimeP8RPlusBloomChainLevelSampleSummary {
	bool available = false;
	uint32_t levelIndex = 0;
	uint32_t levelWidth = 0;
	uint32_t levelHeight = 0;
	uint32_t roiX = 0;
	uint32_t roiY = 0;
	uint32_t roiWidth = 0;
	uint32_t roiHeight = 0;
	uint32_t rowPitchBytes = 0;
	uint64_t readbackBytes = 0;
	std::string sourceKind = "live_runtime_bloom_pyramid_level_roi_readback";
	std::string missingReason;
	AiRuntimeP8RPlusScalarStatsSummary luminanceStats;
};

struct AiRuntimeP8RPlusBloomChainContributionSampleSummary {
	bool available = false;
	std::string sourceKind = "same_request_bloom_pyramid_roi_energy_sample";
	std::string missingReason;
	bool bloomPyramidActive = false;
	uint32_t bloomLevelCount = 0;
	uint32_t sampledLevelCount = 0;
	bool bloomChainEnergyPresent = false;
	double maxLevelMeanLuminance = 0.0;
	double totalSampledMeanLuminance = 0.0;
	bool exactFinalPixelContributionSupported = false;
	bool gatedNoBloomAblationSupported = false;
	std::string supportLevel = "not_sampled";
	std::string developerMeaning;
	std::vector<AiRuntimeP8RPlusBloomChainLevelSampleSummary> levels;
};

struct AiRuntimeP8RPlusLightingColorChannelSummary {
	bool accepted = true;
	std::string status = "LightingColorChannelStatsJsonWritten";
	std::string errorCode;
	std::string message;
	uint32_t x = 0;
	uint32_t y = 0;
	uint32_t width = 0;
	uint32_t height = 0;
		uint32_t finalColorRowPitchBytes = 0;
		uint32_t postProcessColorRowPitchBytes = 0;
		uint32_t depthRowPitchBytes = 0;
		uint32_t normalRowPitchBytes = 0;
		uint64_t finalColorReadbackBytes = 0;
		uint64_t postProcessColorReadbackBytes = 0;
		uint64_t depthReadbackBytes = 0;
		uint64_t normalReadbackBytes = 0;
	uint64_t submittedFenceValue = 0;
	uint64_t completedFenceValue = 0;
	bool gpuWorkSubmitted = true;
	bool copyTextureRegionExecuted = true;
	bool readbackPerformed = true;
	bool cpuMapPerformed = true;
	bool fenceCompletedBeforeMap = true;
	bool artifactValidated = false;
	bool lightingColorRootCauseSupported = false;
	bool prepostDeltaAvailable = false;
	bool depthStatsAvailable = false;
	bool normalStatsAvailable = false;
		bool materialContextAvailable = false;
		AiRuntimeP8RPlusScalarStatsSummary finalColorLuminanceStats;
		AiRuntimeP8RPlusScalarStatsSummary postProcessBackbufferLuminanceStats;
		AiRuntimeP8RPlusScalarStatsSummary depthStats;
	AiRuntimeP8RPlusScalarStatsSummary normalStats;
	AiRuntimeP8RPlusIdHistogramSummary objectIdHistogram;
	AiRuntimeP8RPlusIdHistogramSummary materialIdHistogram;
	AiRuntimeP8RPlusStaticMaterialSlotMetadata staticMaterialSlotMetadata;
	AiRuntimeP8RPlusObjectMaskOnlyStatsSummary objectMaskOnlyStats;
	AiRuntimeP8RPlusBloomTonemapContributionProbeSummary bloomTonemapContributionProbe;
	AiRuntimeP8RPlusBloomChainContributionSampleSummary bloomChainContributionSample;
};

// JP: AiRuntimeHost は「ゲームを AI に丸投げする入口」ではありません。
//     読み取り中心の schema/capability/result bus を管理し、危険な操作を
//     gate の外へ出さないための中核です。
// EN: AiRuntimeHost is not an unrestricted control port. It manages read-first
//     schemas, capabilities, snapshots, traces, and result artifacts while keeping
//     mutation outside explicit gates.
class AiRuntimeHost {
public:
	bool Initialize(const AiRuntimeConfig& config);
	void Shutdown();

	bool IsEnabled() const { return mConfig.enabled; }
	const AiRuntimeConfig& GetConfig() const { return mConfig; }
	uint64_t GetSessionId() const { return mSessionId; }

	bool TickCaptureTimer(float deltaTime);
	bool ExportSessionArchive() const;
	bool ExportSchemaRegistryArchive() const;
	// File-only work takes ownership after the same snapshot is published live.
	// Acceptance by the writer is not a completed archive receipt.
	bool QueueWorldSnapshotArchive(AiRuntimeSnapshot&& snapshot);
	std::size_t PollWorldSnapshotArchive();
	bool ExportTraceArchive(const AiRuntimeTraceEvent& eventData) const;
	bool ExportResultArchive(const AiRuntimeCommandResult& result) const;
	bool ExportLifecycleArchive(const AiRequestLifecycleRecord& record) const;
	bool ExportDomainMaturityRegistryArchive() const;

	void RegisterCapability(const AiRuntimeCapability& capability);
	const std::vector<AiRuntimeCapability>& GetCapabilities() const { return mCapabilities; }

	void RegisterSchema(const AiRuntimeSchemaDescriptor& schema);
	const std::vector<AiRuntimeSchemaDescriptor>& GetSchemas() const { return mSchemas; }

	void RegisterDomainMaturity(const AiDomainMaturityRecord& record);
	const std::vector<AiDomainMaturityRecord>& GetDomainMaturityRecords() const;

	void PublishSnapshot(const AiRuntimeSnapshot& snapshot);
	std::vector<AiRuntimeSnapshot> ConsumeSnapshots();

	void PushTraceEvent(const AiRuntimeTraceEvent& eventData);
	void PublishTraceEvent(const AiRuntimeTraceEvent& eventData);
	std::vector<AiRuntimeTraceEvent> GetRecentTraceEvents(size_t maxCount) const;
	std::vector<AiRequestLifecycleRecord> GetRecentLifecycleRecords(size_t maxCount) const;
	AiDataChangeQueryResult GetDataChanges(const AiDataChangeQuery& query = {}) const;
	// Trusted in-process producer binding, never an Agent mutation tool.
	AiDataChangeJournal* GetNativeDataJournal();
	AiDataTextEvidenceStore* GetNativeTextEvidenceStore();
	AiDataTextReadResult GetDataTextEvidence(const std::string& id, size_t maxBytes = 256 * 1024) const;
	size_t MarkStaleLifecycleRecords(uint64_t nowUnixMs = 0);

	bool EnqueueCommand(const AiRuntimeCommandRequest& request, std::string* rejectionReason = nullptr);
	std::vector<AiRuntimeCommandRequest> ConsumeCommandQueue();
	bool TryConsumeP3RuntimeFeatureRequest(AiRuntimeP3FeatureRequest* outRequest);
	bool TryConsumeP8RPlusRoiAttributionRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest);
	bool TryConsumeP8RPlusLightingColorRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest);
	bool TryConsumeP9IOcclusionDepthObjectIdRequest(AiRuntimeP8RPlusRoiAttributionRequest* outRequest);
	bool PublishP3FeatureExtractionResult(
		const AiRuntimeP3FeatureRequest& request,
		const AiRuntimeP3FeatureExtractionSummary& summary,
		std::string* errorMessage = nullptr);
	void PublishP3FeatureExtractionFailure(
		const AiRuntimeP3FeatureRequest& request,
		const std::string& errorCode,
		const std::string& message);
	bool PublishP8RPlusRoiAttributionResult(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusRoiAttributionSummary& summary,
		std::string* errorMessage = nullptr);
	void PublishP8RPlusRoiAttributionFailure(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const std::string& errorCode,
		const std::string& message);
	bool PublishP8RPlusLightingColorChannelStatsResult(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP8RPlusLightingColorChannelSummary& summary,
		std::string* errorMessage = nullptr);
	void PublishP8RPlusLightingColorChannelStatsFailure(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const std::string& errorCode,
		const std::string& message);
	bool PublishP9IOcclusionDepthObjectIdResult(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const AiRuntimeP9IOcclusionDepthObjectIdSummary& summary,
		std::string* errorMessage = nullptr);
	void PublishP9IOcclusionDepthObjectIdFailure(
		const AiRuntimeP8RPlusRoiAttributionRequest& request,
		const std::string& errorCode,
		const std::string& message);
	bool ExportP9IScreenBoxProjectionTimingArtifact(
		const std::string& requestId,
		const std::string& timingJson,
		std::string* artifactPathOut = nullptr,
		std::string* errorMessage = nullptr) const;
	size_t ProcessReadOnlyCommands(
		size_t maxTraceEvents = 32,
		const EffectsLiveBoundsSnapshot* vfxLiveBoundsSnapshot = nullptr,
		const AiVfxProjectionContext* vfxProjectionContext = nullptr);
	size_t ProcessReadOnlyDiagnosticCommands(
		size_t maxTraceEvents = 32,
		const EffectsLiveBoundsSnapshot* vfxLiveBoundsSnapshot = nullptr,
		const AiVfxProjectionContext* vfxProjectionContext = nullptr);

	void PublishResult(const AiRuntimeCommandResult& result);
	void PublishResultAndArchive(const AiRuntimeCommandResult& result);
	std::vector<AiRuntimeCommandResult> ConsumeResults();

private:
	bool IsAccessAllowed(AiRuntimeAccessLevel requested) const;
	AiRequestLifecycleRecord* FindLifecycleRecord(uint64_t commandId);
	void TrimLifecycleRecords();
	void RecordLifecycleIngress(const AiRuntimeCommandRequest& request);
	void RecordLifecycleRejectedIngress(const AiRuntimeCommandRequest& request, const std::string& errorCode, const std::string& reason);
	void RecordLifecycleResult(const AiRuntimeCommandResult& result);
	void ApplyLifecycleTimeoutPolicy(AiRequestLifecycleRecord& record) const;
	void RegisterCoreDomainMaturity();
	void StopWorldSnapshotArchive();
	struct SnapshotArchiveRecord {
		AiRuntimeSnapshot snapshot;
		std::size_t size() const { return sizeof(snapshot)+snapshot.domain.size()+snapshot.summaryJson.size(); }
	};
	struct SnapshotArchiveCompletion {
		uint64_t frameId, fixedTick;
		double timeSeconds;
		bool written;
	};
	void PublishWorldSnapshotArchiveCompletion(const SnapshotArchiveCompletion& completion);
	using SnapshotArchiveWriter = AiObservationArchiveWriter<SnapshotArchiveRecord>;
	std::mutex mSnapshotArchiveCompletionMutex;
	// Poll before each enqueue. Since there is one producer, at most one more
	// completion than the outstanding budget can arrive between polls.
	std::array<SnapshotArchiveCompletion,SnapshotArchiveWriter::MaxRecords+1> mSnapshotArchiveCompleted{};
	std::size_t mSnapshotArchiveCompletedCount=0;
	// Last among these members: destruction joins the worker before its mailbox.
	SnapshotArchiveWriter mSnapshotArchiveWriter;

	AiRuntimeConfig mConfig = {};
	uint64_t mSessionId = 0;
	uint64_t mNextCommandId = 1;
	float mCaptureAccumulator = 0.0f;
	std::vector<AiRuntimeCapability> mCapabilities;
	std::vector<AiRuntimeSchemaDescriptor> mSchemas;
	std::deque<AiRuntimeSnapshot> mSnapshots;
	std::deque<AiRuntimeTraceEvent> mTraceEvents;
	std::deque<AiRuntimeCommandRequest> mCommands;
	std::deque<AiRuntimeCommandResult> mResults;
	AiDataChangeJournal mDataJournal;
	AiDataTextEvidenceStore mTextEvidenceStore;
	AiRequestLifecycleRegistry mLifecycleRegistry;
	AiRequestLifecycleController mLifecycleController;
	AiDomainMaturityRegistry mDomainMaturityRegistry;
	size_t mMaxSnapshots = 64;
	size_t mMaxTraceEvents = 512;
	size_t mMaxResults = 64;
	size_t mMaxLifecycleRecords = 128;
};
