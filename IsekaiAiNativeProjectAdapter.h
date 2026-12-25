#pragma once

#include "AiNativeProjectAdapterContract.h"
#include "AiRuntimeHost.h"
#include "AiDataTextEvidence.h"

#include <functional>
#include <string>

using IsekaiAiNativeCapabilityHandler =
	std::function<AiNativeAdapterCallResult(const AiNativeAdapterCall&)>;
using IsekaiAiNativePollHandler =
	std::function<AiNativeAdapterCallResult(const std::string&)>;
using IsekaiAiNativeCancelHandler =
	std::function<bool(const std::string&, std::string&)>;

// Isekai owns only this thin binding. The call envelope, capability identifiers,
// version negotiation and spatial kernel are supplied by the shared AI Native SDK.
class IsekaiAiNativeProjectAdapter final : public IAiNativeProjectAdapter {
public:
	AiNativeProjectAdapterDescriptor Describe() const override;
	AiNativeAdapterCallResult Invoke(const AiNativeAdapterCall& call) override;
	AiNativeAdapterCallResult Poll(const std::string& requestId) override;
	bool Cancel(const std::string& requestId, std::string& outError) override;

	void UpdateWorldSnapshot(const AiRuntimeSnapshot& snapshot);
	void ResetRuntimeState();
	void BindSessionDraftHandler(IsekaiAiNativeCapabilityHandler handler);
	void BindEditorPropertyHandler(IsekaiAiNativeCapabilityHandler handler, bool meshTintBound = false);
	void BindPhysicsProbeHandler(IsekaiAiNativeCapabilityHandler handler);
	void BindFrameCaptureHandler(IsekaiAiNativeCapabilityHandler handler);
	void BindPlayerControlHandler(IsekaiAiNativeCapabilityHandler handler);
	void BindAssetInteractionHandler(IsekaiAiNativeCapabilityHandler handler);
	void BindDataQueryHandler(
		std::function<AiDataChangeQueryResult(const AiDataChangeQuery&)> handler);
	void BindDataTextEvidenceHandler(
		std::function<AiDataTextReadResult(const std::string&, size_t)> handler);
	void BindAsyncLifecycleHandlers(
		IsekaiAiNativePollHandler pollHandler,
		IsekaiAiNativeCancelHandler cancelHandler);

private:
	AiRuntimeSnapshot mLatestWorldSnapshot = {};
	bool mHasWorldSnapshot = false;
	IsekaiAiNativeCapabilityHandler mSessionDraftHandler;
	IsekaiAiNativeCapabilityHandler mEditorPropertyHandler;
	bool mEditorMeshTintBound = false;
	IsekaiAiNativeCapabilityHandler mPhysicsProbeHandler;
	IsekaiAiNativeCapabilityHandler mFrameCaptureHandler;
	IsekaiAiNativeCapabilityHandler mPlayerControlHandler;
	IsekaiAiNativeCapabilityHandler mAssetInteractionHandler;
	IsekaiAiNativePollHandler mPollHandler;
	IsekaiAiNativeCancelHandler mCancelHandler;
	std::function<AiDataChangeQueryResult(const AiDataChangeQuery&)> mDataQueryHandler;
	std::function<AiDataTextReadResult(const std::string&, size_t)> mDataTextEvidenceHandler;
};

std::string IsekaiAiNativeSerializeDescriptorJson(
	const AiNativeProjectAdapterDescriptor& descriptor);
std::string IsekaiAiNativeSerializeCallResultJson(
	const AiNativeAdapterCallResult& result);
