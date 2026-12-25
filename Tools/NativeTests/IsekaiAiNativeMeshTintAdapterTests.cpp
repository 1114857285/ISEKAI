// Actual adapter routing + publisher contracts, no Host, Scene, GPU or API.
#include "IsekaiAiNativeProjectAdapter.h"
#include "AiNativeEditorProperty.h"
#include <algorithm>
#include <iostream>

#ifndef AI_NATIVE_EDITOR_MESH_TINT_VERSION
#error This source validation requires the new publisher mesh-tint contract.
#endif

namespace {
unsigned checks=0, failures=0, dispatched=0;
void Check(bool ok,const char* name) {
    ++checks;if(!ok) {++failures;std::cerr<<"FAIL: "<<name<<'\n';}
}
std::string AdvertisedVersion(const IsekaiAiNativeProjectAdapter& adapter) {
    const auto descriptor=adapter.Describe();
    for(const auto& cap:descriptor.capabilities)
        if(cap.capabilityId==AiNativeEditorProperty::CapabilityId) return cap.version;
    return {};
}
bool Bound(const IsekaiAiNativeProjectAdapter& adapter,const char* method) {
    const auto descriptor=adapter.Describe();
    for(const auto& row:descriptor.methodBindings)
        if(row.capabilityId==AiNativeEditorProperty::CapabilityId && row.method==method)
            return row.bound && row.ready;
    return false;
}
AiNativeAdapterCall MakeCall(const char* method,const char* version,const std::string& payload) {
    AiNativeAdapterCall call;call.requestId="tint-cpu-request";call.correlationId="tint-cpu-correlation";
    call.capabilityId=AiNativeEditorProperty::CapabilityId;call.capabilityVersion=version;
    call.method=method;call.sessionId="tint-cpu-owned-session";
    call.requestedAccess=AiNativeAdapterAccessClass::SessionDraft;call.payloadJson=payload;return call;
}
AiNativeAdapterCallResult Handler(const AiNativeAdapterCall& call) {
    ++dispatched;AiNativeAdapterCallResult result;result.requestId=call.requestId;
    result.status=AiNativeAdapterCallStatus::Completed;result.outputJson="{}";return result;
}
void Refused(IsekaiAiNativeProjectAdapter& adapter,const AiNativeAdapterCall& call,const char* label) {
    const auto count=dispatched;const auto result=adapter.Invoke(call);
    Check(result.status==AiNativeAdapterCallStatus::Rejected && !result.errorCode.empty() &&
        dispatched==count && !result.projectRuntimeMutated && !result.productionContentMutated,label);
}
void Reached(IsekaiAiNativeProjectAdapter& adapter,const AiNativeAdapterCall& call,const char* label) {
    const auto count=dispatched;const auto result=adapter.Invoke(call);
    Check(result.status==AiNativeAdapterCallStatus::Completed && dispatched==count+1 &&
        result.requestId==call.requestId,label);
}
}
int main() {
    using namespace AiNativeEditorProperty;
    const std::string tint=R"({"schema":"ai.native.editor_mesh_tint_edit.v1","allowMutation":true,"expectedDocumentRevision":3,"partId":"finish.wall","bindingIdentity":"1:2:3:4","expectedFinishSurface":"wall","enabled":true,"tintLinear":[0.2,0.4,0.6]})";
    const std::string light=R"({"schema":"ai.native.editor_point_light_edit.v1","allowMutation":true,"expectedDocumentRevision":3,"partId":"lamp","bindingIdentity":"1:2:3:4","colorLinear":[1,0.8,0.6],"radiusMeters":3,"intensityRelative":2,"enabled":true,"castShadows":true})";
    const std::string material=R"({"schema":"ai.native.editor_material_edit.v1","allowMutation":true,"expectedDocumentRevision":3,"partId":"floor","bindingIdentity":"1:2:3:4","baseColorLinear":[0.2,0.4,0.6],"roughness":0.8,"metallic":0})";
    auto call=MakeCall(MeshTintMethod,MeshTintCapabilityVersion,tint);
    IsekaiAiNativeProjectAdapter adapter;
    Check(AdvertisedVersion(adapter).empty()&&!Bound(adapter,MeshTintMethod),"no callback advertises no property capability");
    Refused(adapter,call,"missing callback cannot dispatch tint");
    adapter.BindEditorPropertyHandler(Handler);
    Check(AdvertisedVersion(adapter)=="1.1.0"&&!Bound(adapter,MeshTintMethod),"old handler stays 1.1 without tint method");
    Refused(adapter,call,"old binding refuses 1.2 tint without dispatch");
    Reached(adapter,MakeCall(Method,CapabilityVersion,light),"old binding accepts 1.0 point light");
    Reached(adapter,MakeCall(MaterialMethod,MaterialCapabilityVersion,material),"old binding accepts 1.1 material");
    adapter.BindEditorPropertyHandler(Handler,true);
    Check(AdvertisedVersion(adapter)=="1.2.0"&&Bound(adapter,MeshTintMethod),"explicit tint binding advertises real 1.2 method");
    Reached(adapter,call,"valid 1.2 tint reaches actual adapter callback");
    auto bad=call;bad.capabilityVersion="1.1.0";Refused(adapter,bad,"tint rejects old version");
    bad=call;bad.capabilityVersion="1.3.0";Refused(adapter,bad,"tint rejects unadvertised future version");
    bad=call;bad.payloadJson="{}";Refused(adapter,bad,"tint rejects missing fields");
    bad=call;bad.payloadJson=tint;bad.payloadJson.replace(bad.payloadJson.find("[0.2,0.4,0.6]"),13,"[2,0,0]");Refused(adapter,bad,"tint rejects invalid linear RGB");
    bad=call;bad.sessionId.clear();Refused(adapter,bad,"tint requires explicit session");
    bad=call;bad.requestedAccess=AiNativeAdapterAccessClass::ReadOnly;Refused(adapter,bad,"tint rejects readonly mutation");
    bad=call;bad.requestedAccess=AiNativeAdapterAccessClass::ProductionMutation;Refused(adapter,bad,"tint rejects production mutation");
    Reached(adapter,MakeCall(Method,CapabilityVersion,light),"1.2 host keeps old 1.0 light route");
    Reached(adapter,MakeCall(MaterialMethod,MaterialCapabilityVersion,material),"1.2 host keeps old 1.1 material route");
    adapter.ResetRuntimeState();
    Check(AdvertisedVersion(adapter).empty()&&!Bound(adapter,MeshTintMethod),"reset removes tint advertisement");
    Refused(adapter,call,"reset tint route cannot dispatch");
    adapter.BindEditorPropertyHandler(Handler);
    Check(AdvertisedVersion(adapter)=="1.1.0"&&!Bound(adapter,MeshTintMethod),"default rebind does not preserve tint flag");
    Refused(adapter,call,"default rebind refuses tint");
    adapter.BindEditorPropertyHandler({},true);
    Check(AdvertisedVersion(adapter).empty()&&!Bound(adapter,MeshTintMethod),"true flag cannot substitute for missing callback");
    std::cout<<"{\"checks\":"<<checks<<",\"failures\":"<<failures
        <<",\"actualConsumerAdapterLinked\":true,\"publisherSourceContractsLinked\":true"
        <<",\"nativeWriterTested\":false,\"runtimeStarted\":false,\"apiCalled\":false}\n";
    return failures?1:0;
}
