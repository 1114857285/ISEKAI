// Data-only CPU slice linked to the consumer's actual Host, Bridge, Registry,
// ProjectAdapter and EcsWorld. No scene, physics step, GPU or game loop runs.
// Restore/recreate checks below exercise ECS setters, not Editor Undo/Redo.
#if !defined(UNICODE) || !defined(_UNICODE) || !defined(NDEBUG)
#error Native data binding acceptance requires the consumer Release Unicode configuration.
#endif
#include "../../AiRuntimeHost.h"
#include "../../AiBridgeSystem.h"
#include "../../EcsWorld.h"
#include "../../IsekaiAiNativeProjectAdapter.h"
#include "AiNativeStableProfile.h"
#include "AiAgentDataChangeAdapter.h"
#include "AiNativeEditorProperty.h"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <stdexcept>

namespace {
int checks = 0;
const std::filesystem::path root = ".codex-work/material210-native-cpu";
std::string installedSdkVersion;
void Check(bool value, const char* description) {
    ++checks;
    if (!value) throw std::runtime_error(description);
}
void Save(const char* name, const std::string& value) {
    std::ofstream out(root / name, std::ios::binary);
    Check(bool(out), "evidence file writable"); out << value;
    Check(bool(out), "evidence bytes persisted");
}
AiDataChangeQuery Query(const char* domain, const char* field = nullptr) {
    AiDataChangeQuery query; query.domain = domain; query.limit = 128;
    if (field) query.field = field;
    return query;
}
AiDataChangeEvent Last(const AiDataChangeQueryResult& result) {
    Check(!result.events.empty(), "actual native change exists");
    return result.events.back();
}
AiDataChangeContext Operation(const char* operation) {
    AiDataChangeContext context;
    context.operation = operation; context.operationId = std::string("cpu:") + operation;
    context.source = "native_cpu_test_driver"; context.stage = "test_authority";
    context.requestId = "ecs-producer"; context.correlationId = "ecs-change";
    return context;
}
AiNativeAdapterCall ReadCall(const std::string& json) {
    AiNativeAdapterCall call; call.requestId = "cpu-query-audit";
    call.capabilityId = "data.provenance.readonly"; call.capabilityVersion = "2.0.0";
    call.method = "getChanges"; call.requestedAccess = AiNativeAdapterAccessClass::ReadOnly;
    call.payloadJson = json; return call;
}
AiNativeAdapterCall TextCall(const std::string& json) {
    auto call = ReadCall(json); call.method = "getTextEvidence"; return call;
}
void CompleteHistory(const AiDataChangeQueryResult& result) {
    Check(result.enabled && !result.historyGap && !result.truncated, "default-budget history remains complete for this bounded CPU slice");
    Check(result.lostEvents == 0 && result.oversizeEvents == 0 && result.invalidUtf8Events == 0,
        "normal large result and query feedback do not create capture loss");
    Check(result.maxEvents == 256 && result.maxBytes == 256 * 1024 && result.maxValueBytes == 1024,
        "verification uses unchanged default capture budgets");
}
bool Advertised(const AiNativeProjectAdapterDescriptor& descriptor) {
    for (const auto& capability : descriptor.capabilities)
        if (capability.capabilityId == "data.provenance.readonly") return true;
    return false;
}
std::string ProducerGeneration(const AiDataChangeEvent& event) {
    const auto begin = event.context.objectId.find(":generation:");
    const auto end = event.context.objectId.find(":command:", begin);
    Check(begin != std::string::npos && end != std::string::npos, "Bridge producer identity contains explicit generation");
    return event.context.objectId.substr(begin, end - begin);
}
void RejectQuery(IsekaiAiNativeProjectAdapter& adapter, const char* payload) {
    const auto result = adapter.Invoke(ReadCall(payload));
    Check(result.status == AiNativeAdapterCallStatus::Rejected, "invalid strict query rejected");
    Check(!result.projectRuntimeMutated && !result.productionContentMutated, "invalid query cannot mutate");
}
void Summary(bool passed, const char* failure = nullptr) {
    std::string json = "{\"schema\":\"ai.native.consumer_data_binding_cpu_tests.v1\",\"checks\":" +
        std::to_string(checks) + ",\"failedTests\":" + (passed ? "0" : "1") +
        ",\"actualHostLinked\":true,\"actualBridgeLinked\":true,\"actualRegistryLinked\":true,"
        "\"actualEcsWorldLinked\":true,\"actualProjectAdapterLinked\":true,\"coreSubsystemMocksUsed\":false,"
        "\"propertyGatewayCountingCallbackUsed\":true,\"propertyNativeWriterVerified\":false,"
        "\"releaseUnicodeConfiguration\":true,\"sdkPackageVersion\":" + AiDataChangeJson::Quote(installedSdkVersion) + "," +
        "\"gameLoopExecuted\":false,\"gpuUsed\":false,\"physicsSimulated\":false,"
        "\"editorUndoVerified\":false,\"liveRuntimeVerified\":false";
    if (failure) json += ",\"failure\":" + AiDataChangeJson::Quote(failure);
    json += "}";
    std::ofstream(root / "summary.json", std::ios::binary) << json;
    std::cout << json << '\n';
}
}

int main(int argc, char** argv) {
    try {
        if (argc != 2 || !argv[1] || !*argv[1]) throw std::runtime_error("installed SDK identity argument required");
        installedSdkVersion = argv[1];
        std::filesystem::create_directories(root);
        AiRuntimeHost host;
        AiRuntimeConfig config; config.enabled = true;
        config.artifactDirectory = (root / "host-artifacts").wstring();
        Check(host.Initialize(config), "actual Host starts without data opt-in");
        Check(!host.GetNativeDataJournal()->IsEnabled(), "journal default off");
        EcsWorld world; world.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId());
        auto entity = world.CreateEntity("CPU.Disabled"); world.AddTransform(entity, {});
        Check(world.SetLocalTransform(entity, {}), "default-off does not block business setter");
        Check(host.GetDataChanges().reason == "recording_disabled" && host.GetDataChanges().events.empty(), "disabled history is explicit");
        world.BindDataChangeJournal(nullptr); host.Shutdown();

        config.dataChanges.enabled = true;
        Check(host.Initialize(config), "actual Host initializes owned SDK Journal");
        world.Clear(); world.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId());
        Check(host.GetDataChanges().coverage.size() == 6, "one Journal six exact producer domains including authored materials");
        world.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId());
        Check(host.GetDataChanges().coverage.size() == 6, "coverage idempotent on rebind");

        { EcsWorld::DataChangeScope scope(world, Operation("create")); entity = world.CreateEntity("CPU.Bound"); }
        auto created = Last(host.GetDataChanges(Query("ECS.Entity", "alive")));
        const std::string firstIdentity = created.context.objectId;
        Check(!created.before.boolean && created.after.boolean && world.IsAlive(entity), "alive captures actual commit");
        Check(created.context.sessionId == host.GetSessionId(), "entity linked to trusted Host session");
        Check(created.context.operation == "create", "actual scoped operation captured");
        EcsTransformComponent pose;
        pose.previousPhysicsPosition = {11, 12, 13}; pose.hasPreviousPhysicsTransform = true;
        world.AddTransform(entity, pose);
        auto position = Last(host.GetDataChanges(Query("ECS.Transform", "position.x")));
        Check(position.before.kind == AiDataValue::Kind::Unknown && position.before.text == "component_absent", "new component does not invent prior value");
        Check(position.context.objectId == firstIdentity && !position.causeLinkRecorded, "entity attribution same, causality unknown");
        pose.position = {7, 2, 3}; pose.scale = {2, 3, 4};
        { EcsWorld::DataChangeScope outer(world, Operation("outer"));
            { EcsWorld::DataChangeScope inner(world, Operation("move")); Check(world.SetLocalTransform(entity, pose), "actual pose setter commits"); }
            Check(world.GetDataChangeContext().operation == "outer", "nested scope restores parent");
        }
        const auto* actualPose = static_cast<const EcsWorld&>(world).GetTransform(entity);
        Check(actualPose && actualPose->position.x == 7 && actualPose->scale.z == 4, "actual component updated");
        Check(actualPose->previousPhysicsPosition.x == 11 && actualPose->hasPreviousPhysicsTransform, "setter preserves interpolation cache");
        position = Last(host.GetDataChanges(Query("ECS.Transform", "position.x")));
        Check(position.before.number == 0 && position.after.number == 7 && position.context.operation == "move", "native before/after and source captured");
        const auto samePose = host.GetDataChanges().latestSequence;
        Check(world.SetLocalTransform(entity, *actualPose), "same-reference pose setter accepted");
        Check(host.GetDataChanges().latestSequence == samePose, "same-reference no-op not fake mutation");
        auto invalidPose = *actualPose; invalidPose.position.x = (std::numeric_limits<float>::quiet_NaN)();
        Check(!world.SetLocalTransform(entity, invalidPose), "nonfinite pose rejected before commit");
        Check(world.GetTransform(entity)->position.x == 7 && host.GetDataChanges().latestSequence == samePose, "invalid pose preserves component/history");

        EcsPointLightComponent light;
        light.fixtureVolume.enabled = true; light.fixtureVolume.blockerCount = 1;
        light.fixtureVolume.blockers[0].minimum.x = 77;
        world.AddPointLight(entity, light);
        const auto originalIntensity = light.intensity;
        light.intensity = 17; light.radius = 4; light.color = {.2f, .3f, .4f}; light.castShadows = true;
        light.fixtureVolume.enabled = false; light.fixtureVolume.blockers[0].minimum.x = -1;
        Check(world.SetPointLightParameters(entity, light, Operation("lamp")), "real light setter commits");
        const auto* actualLight = static_cast<const EcsWorld&>(world).GetPointLight(entity);
        Check(actualLight && actualLight->intensity == 17 && actualLight->radius == 4 && actualLight->castShadows, "actual light parameters updated");
        Check(actualLight->fixtureVolume.enabled && actualLight->fixtureVolume.blockers[0].minimum.x == 77, "setter preserves fixture cache");
        auto lamp = Last(host.GetDataChanges(Query("ECS.PointLight", "intensity")));
        Check(lamp.before.number == originalIntensity && lamp.after.number == 17 && lamp.context.operation == "lamp", "actual lamp delta captured");
        const auto sameLamp = host.GetDataChanges().latestSequence;
        Check(world.SetPointLightParameters(entity, *actualLight), "same-reference light setter accepted");
        Check(host.GetDataChanges().latestSequence == sameLamp, "same-reference lamp no fake event");
        auto invalidLight = *actualLight; invalidLight.radius = (std::numeric_limits<float>::quiet_NaN)();
        Check(!world.SetPointLightParameters(entity, invalidLight), "invalid light rejected");
        Check(world.GetPointLight(entity)->radius == 4 && host.GetDataChanges().latestSequence == sameLamp, "invalid lamp preserves authoritative value and history");
        Check(host.GetDataChanges(Query("ECS.PointLight", "fixtureVolume")).status == "uncovered", "fixture cache coverage not invented");

        // Actual native material writes, not a Scene callback or GPU fixture.
        const auto materialEntity = world.CreateEntity("CPU.Material");
        EcsPrimitiveRenderableComponent primitive;
        primitive.color = {.25f, .5f, .75f, .6f}; primitive.alpha = .4f;
        primitive.roughness = .7f; primitive.metallic = .1f;
        primitive.aoTexturePath = L"keep-ao"; primitive.materialFlags = 29;
        world.AddPrimitiveRenderable(materialEntity, primitive);
        const auto addedMaterial = Last(host.GetDataChanges(Query("ECS.PrimitiveMaterial", "roughness")));
        Check(addedMaterial.before.kind == AiDataValue::Kind::Unknown &&
            addedMaterial.before.text == "component_absent", "material Add records absence not invented prior value");
        EcsMaterialParameters material;
        Check(world.GetMaterialParameters(materialEntity, material) && material.color.y == .5f,
            "material getter returns actual five scalar snapshot");
        material.color = {.125f, .25f, .875f}; material.roughness = .3f; material.metallic = .2f;
        Check(world.SetMaterialParameters(materialEntity, material, Operation("material")), "actual material setter commits");
        const auto* rendered = static_cast<const EcsWorld&>(world).GetPrimitiveRenderable(materialEntity);
        Check(rendered && rendered->color.z == .875f && rendered->color.w == .6f &&
            rendered->alpha == .4f && rendered->aoTexturePath == L"keep-ao" && rendered->materialFlags == 29,
            "material setter preserves alpha textures and unrelated render fields");
        const auto materialEvent = Last(host.GetDataChanges(Query("ECS.PrimitiveMaterial", "roughness")));
        Check(materialEvent.before.number == .7f && materialEvent.after.number == .3f &&
            materialEvent.context.operation == "material", "material delta is native before after with same Journal context");
        const auto sameMaterialSequence = host.GetDataChanges().latestSequence;
        Check(world.SetMaterialParameters(materialEntity, material) &&
            host.GetDataChanges().latestSequence == sameMaterialSequence, "material no-op adds no fake write");
        auto invalidMaterial = material; invalidMaterial.roughness = (std::numeric_limits<float>::quiet_NaN)();
        Check(!world.SetMaterialParameters(materialEntity, invalidMaterial) &&
            host.GetDataChanges().latestSequence == sameMaterialSequence && rendered->roughness == .3f,
            "nonfinite material rejected before data and Journal mutation");
        // Legacy finite values remain a native policy; public 1.1 rejects these.
        auto legacyMaterial = material; legacyMaterial.roughness = 2;
        Check(world.SetMaterialParameters(materialEntity, legacyMaterial), "native material setter preserves finite legacy values");
        EcsStaticMeshRenderableComponent mesh;
        world.AddStaticMeshRenderable(materialEntity, mesh);
        const auto ambiguousSequence = host.GetDataChanges().latestSequence;
        const auto sentinelMaterial = material;
        Check(!world.GetMaterialParameters(materialEntity, material) &&
            material.color.x == sentinelMaterial.color.x && material.roughness == sentinelMaterial.roughness &&
            !world.SetMaterialParameters(materialEntity, sentinelMaterial) &&
            host.GetDataChanges().latestSequence == ambiguousSequence, "ambiguous primitive plus mesh fails without mutation");
        const auto staticEntity = world.CreateEntity("CPU.StaticMaterial"); world.AddStaticMeshRenderable(staticEntity, mesh);
        Check(world.SetMaterialParameters(staticEntity, sentinelMaterial, Operation("static-material")),
            "native static mesh material setter uses same authoritative path");
        const auto staticEvent = Last(host.GetDataChanges(Query("ECS.StaticMeshMaterial", "roughness")));
        Check(staticEvent.after.number == sentinelMaterial.roughness && staticEvent.context.operation == "static-material",
            "native static mesh field has precise domain not public editable claim");

        AiRuntimeCommandRequest request; request.id = 1;
        request.payloadJson = "{\"requestId\":\"host-producer\",\"correlationId\":\"shared-cpu\"}";
        request.domain = "World"; request.tool = "getLatestSnapshot";
        request.requestedAccess = AiRuntimeAccessLevel::ReadOnly;
        Check(host.EnqueueCommand(request), "real Host lifecycle ingress");
        AiRuntimeCommandResult result; result.id = request.id; result.requestId = "host-producer";
        result.correlationId = "shared-cpu"; result.domain = request.domain; result.tool = request.tool;
        result.status = AiRuntimeResultStatus::Ok; result.message = "data-only lifecycle result";
        host.PublishResultAndArchive(result);
        auto requestQuery = Query("RequestLifecycle", "state"); requestQuery.requestId = "host-producer";
        const auto hostLifecycle = host.GetDataChanges(requestQuery);
        Check(hostLifecycle.events.size() >= 2, "actual Host ingress/result both captured");
        const auto hostRecord = Last(hostLifecycle);
        Check(hostRecord.context.objectId.find("runtime_host:command:1") != std::string::npos, "Host lifecycle identity names producer scope");

        AiBridgeSystem bridge; AiBridgeConfig bridgeConfig; bridgeConfig.enabled = true;
        bridgeConfig.directory = (root / "bridge-artifacts").wstring();
        Check(bridge.Initialize(bridgeConfig), "actual Bridge initialized");
        bridge.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId(), host.GetNativeTextEvidenceStore());
        { std::ofstream out(root / "bridge-artifacts/commands.jsonl", std::ios::binary | std::ios::app);
          out << "{\"cmd\":\"ping\",\"requestId\":\"bridge-producer\",\"correlationId\":\"shared-cpu\"}\n"; }
        auto commands = bridge.PollCommands();
        Check(commands.size() == 1 && commands[0].type == AiBridgeCommandType::Ping, "real Bridge file ingress decoded");
        bridge.WriteCommandResult(commands[0], true, "data-only Ping result");
        requestQuery.requestId = "bridge-producer";
        const auto bridgeLifecycle = host.GetDataChanges(requestQuery);
        Check(bridgeLifecycle.events.size() >= 2, "Bridge captures ingress/result in the same owned Journal");
        const auto bridgeRecord = Last(bridgeLifecycle);
        Check(bridgeRecord.context.objectId.find("bridge:session:") == 0 && bridgeRecord.context.objectId.find(":command:1") != std::string::npos, "Bridge identity names producer scope");
        Check(hostRecord.context.objectId != bridgeRecord.context.objectId, "same numeric command id cannot alias Host and Bridge histories");
        Check(host.GetDataChanges().coverage.size() == 6, "Bridge binding cannot replace ECS coverage");
        const std::string largeBody = "{\"payload\":\"" + std::string(16725 - 14, 'x') + "\"}";
        Check(largeBody.size() == 16725, "actual regression payload equals former 16725-byte WorldQuery failure");
        bridge.WriteCommandResult(commands[0], true, largeBody);
        auto largeQuery = Query("RequestLifecycle", "stateReason"); largeQuery.requestId = "bridge-producer";
        const auto largeFirst = Last(host.GetDataChanges(largeQuery));
        Check(largeFirst.before.kind == AiDataValue::Kind::String && largeFirst.before.text == "data-only Ping result" &&
            largeFirst.after.kind == AiDataValue::Kind::TextEvidence, "actual Bridge preserves small prior and exact large-value reference");
        const auto firstText = host.GetDataTextEvidence(largeFirst.after.reference.id);
        Check(firstText.status == "available" && firstText.reason == "verified" && firstText.text == largeBody,
            "actual Host verifies and returns whole Bridge result without truncation");
        Check(firstText.reference.bytes == largeBody.size() && firstText.reference.requestId == "bridge-producer" &&
            firstText.reference.sessionId == host.GetSessionId(), "text reference binds real bytes and native ingress session");
        std::string changedLargeBody = largeBody; changedLargeBody[15] = 'y';
        bridge.WriteCommandResult(commands[0], true, changedLargeBody);
        const auto largeSecond = Last(host.GetDataChanges(largeQuery));
        Check(largeSecond.before.kind == AiDataValue::Kind::TextEvidence &&
            largeSecond.before.reference == largeFirst.after.reference && largeSecond.after.kind == AiDataValue::Kind::TextEvidence &&
            !(largeSecond.before.reference == largeSecond.after.reference), "consecutive real large stateReason updates preserve independent original and replacement");
        Check(host.GetDataTextEvidence(largeSecond.before.reference.id).text == largeBody &&
            host.GetDataTextEvidence(largeSecond.after.reference.id).text == changedLargeBody, "both complete prior and current large result remain readable");
        const auto largeReference = largeSecond.after.reference;
        CompleteHistory(host.GetDataChanges(Query("RequestLifecycle")));
        Save("large-bridge-change.json", host.GetDataChanges(largeQuery).ToJson());
        Save("large-bridge-text.json", host.GetDataTextEvidence(largeReference.id).ToJson());
        bridge.BindDataChangeJournal(nullptr, 0); bridge.Shutdown();
        Check(bridge.Initialize(bridgeConfig), "same Bridge can reinitialize inside owned Host lifecycle");
        bridge.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId(), host.GetNativeTextEvidenceStore());
        { std::ofstream out(root / "bridge-artifacts/commands.jsonl", std::ios::binary | std::ios::app);
          out << "{\"cmd\":\"ping\",\"requestId\":\"bridge-reinitialized\"}\n"; }
        commands = bridge.PollCommands();
        Check(commands.size() == 1, "new Bridge ingress reads only fresh line");
        requestQuery.requestId = "bridge-reinitialized";
        const auto freshBridge = Last(host.GetDataChanges(requestQuery));
        Check(freshBridge.context.objectId != bridgeRecord.context.objectId && !freshBridge.previousWriteKnown,
            "Bridge reused numeric ID has new generation and no prior lifecycle link");
        bridge.WriteCommandResult(commands[0], true, "data-only reinitialized Ping result");

        // Both real Bridge instances remain initialized simultaneously. Check
        // generation itself, not a lucky difference in millisecond timestamps.
        AiBridgeSystem peerBridge; AiBridgeConfig peerConfig = bridgeConfig;
        peerConfig.directory = (root / "bridge-peer-artifacts").wstring();
        Check(peerBridge.Initialize(peerConfig), "second actual Bridge initializes alongside first");
        peerBridge.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId(), host.GetNativeTextEvidenceStore());
        { std::ofstream out(root / "bridge-peer-artifacts/commands.jsonl", std::ios::binary | std::ios::app);
          out << "{\"cmd\":\"ping\",\"requestId\":\"bridge-peer\"}\n"; }
        const auto peerCommands = peerBridge.PollCommands();
        Check(peerCommands.size() == 1 && peerCommands[0].lifecycleId == 1, "second Bridge also uses actual local command id one");
        requestQuery.requestId = "bridge-peer";
        const auto peerIngress = Last(host.GetDataChanges(requestQuery));
        const auto peerGeneration = ProducerGeneration(peerIngress);
        Check(peerGeneration != ProducerGeneration(freshBridge) && peerGeneration != ProducerGeneration(bridgeRecord),
            "Bridge producer generation never aliases another instance or its retained lifecycle regardless of clock");
        Check(peerIngress.context.objectId != freshBridge.context.objectId && !peerIngress.previousWriteKnown,
            "peer command cannot inherit first Bridge history");
        Check(peerIngress.context.sessionId == freshBridge.context.sessionId && peerIngress.context.sessionId == host.GetSessionId(),
            "both Bridge producers use the same actual Host Journal session");
        peerBridge.WriteCommandResult(peerCommands[0], true, "data-only peer Ping result");
        const auto peerCompleted = Last(host.GetDataChanges(requestQuery));
        Check(peerCompleted.context.objectId == peerIngress.context.objectId && peerCompleted.previousWriteKnown &&
            peerCompleted.previousWriteSequence == peerIngress.sequence, "peer result links only to its own real ingress");
        peerBridge.BindDataChangeJournal(nullptr, 0); peerBridge.Shutdown();
        Save("native-history.json", host.GetDataChanges().ToJson());

        IsekaiAiNativeProjectAdapter adapter;
        // Gateway-only callback counter, not the Scene property writer. The
        // live fixture separately proves real Editor history and same entity.
        AiNativeAdapterCall propertyCall;
        propertyCall.requestId = "cpu-property-gateway";
        propertyCall.capabilityId = AiNativeEditorProperty::CapabilityId;
        propertyCall.capabilityVersion = AiNativeEditorProperty::CapabilityVersion;
        propertyCall.method = AiNativeEditorProperty::Method;
        propertyCall.sessionId = "cpu-owned-session";
        propertyCall.requestedAccess = AiNativeAdapterAccessClass::SessionDraft;
        propertyCall.payloadJson = R"({"schema":"ai.native.editor_point_light_edit.v1","allowMutation":true,"expectedDocumentRevision":7,"partId":"lamp","bindingIdentity":"1:2:3:4","colorLinear":[1,0.8,0.6],"radiusMeters":1.4,"intensityRelative":10,"enabled":true,"castShadows":false})";
        Check(adapter.Invoke(propertyCall).errorCode == "adapter_capability_unavailable", "property capability absent before independent binding");
        unsigned propertyCalls = 0;
        adapter.BindEditorPropertyHandler([&propertyCalls](const AiNativeAdapterCall& call) {
            ++propertyCalls; AiNativeAdapterCallResult result;
            result.requestId = call.requestId; result.status = AiNativeAdapterCallStatus::Completed;
            return result;
        });
        auto propertyDescriptor = adapter.Describe();
        bool propertyBound = false;
        for (const auto& item : propertyDescriptor.methodBindings)
            if (item.capabilityId == AiNativeEditorProperty::CapabilityId && item.method == AiNativeEditorProperty::Method)
                propertyBound = item.bound && item.ready;
        Check(propertyBound, "only dedicated callback advertises property method");
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Completed && propertyCalls == 1,
            "valid public property payload reaches callback without pretending map profile complete");
        const auto validProperty = propertyCall;
        propertyCall.requestedAccess = AiNativeAdapterAccessClass::ReadOnly;
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Rejected, "ReadOnly cannot write property");
        propertyCall = validProperty; propertyCall.requestedAccess = AiNativeAdapterAccessClass::ProductionMutation;
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Rejected, "Production cannot use session property writer");
        propertyCall = validProperty; propertyCall.sessionId.clear();
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Rejected, "property explicit session required");
        propertyCall = validProperty; propertyCall.method = "setTransform";
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Rejected, "unsupported property method cannot reach callback");
        propertyCall = validProperty; propertyCall.payloadJson = "{}";
        Check(adapter.Invoke(propertyCall).status == AiNativeAdapterCallStatus::Rejected && propertyCalls == 1, "invalid property input rejected before callback");
        auto materialCall = validProperty;
        materialCall.capabilityVersion = AiNativeEditorProperty::MaterialCapabilityVersion;
        materialCall.method = AiNativeEditorProperty::MaterialMethod;
        materialCall.payloadJson = R"({"schema":"ai.native.editor_material_edit.v1","allowMutation":true,"expectedDocumentRevision":7,"partId":"wall","bindingIdentity":"1:2:3:4","baseColorLinear":[0.125,0.25,0.875],"roughness":0.3,"metallic":0.2})";
        Check(adapter.Invoke(materialCall).status == AiNativeAdapterCallStatus::Completed && propertyCalls == 2,
            "public 1.1 material payload reaches dedicated callback");
        materialCall.payloadJson = "{}";
        Check(adapter.Invoke(materialCall).status == AiNativeAdapterCallStatus::Rejected && propertyCalls == 2,
            "malformed material payload rejected before native callback");
        adapter.BindEditorPropertyHandler({});
        Check(adapter.Invoke(validProperty).errorCode == "adapter_capability_unavailable", "property unbind removes write capability");
        Check(!Advertised(adapter.Describe()), "optional data capability absent until native query bound");
        Check(adapter.Invoke(ReadCall("{}")).status == AiNativeAdapterCallStatus::Rejected, "unbound data call fails closed");
        adapter.BindDataQueryHandler([&host](const AiDataChangeQuery& query) { return host.GetDataChanges(query); });
        Check(!Advertised(adapter.Describe()), "query callback alone cannot advertise incomplete v2 component");
        Check(adapter.Invoke(ReadCall("{}")).status == AiNativeAdapterCallStatus::Rejected, "query-only binding cannot bypass missing text readback");
        adapter.BindDataTextEvidenceHandler([&host](const std::string& id, size_t maxBytes) { return host.GetDataTextEvidence(id, maxBytes); });
        Check(Advertised(adapter.Describe()), "both actual callbacks advertise complete optional v2 read capability");
        Check(!AiNativeEvaluateOfficialStableProfile(adapter.Describe()).conformant, "data binding cannot falsely complete map Stable Profile");
        const std::string selectedJson = "{\"domain\":\"ECS.Transform\",\"field\":\"position.x\",\"requestId\":\"ecs-producer\"}";
        AiDataChangeQuery selected; std::string parseError;
        Check(AiParseDataChangeQueryJson(selectedJson, selected, parseError), "SDK strict parser accepts exact query");
        const auto readBefore = host.GetDataChanges();
        const auto reply = adapter.Invoke(ReadCall(selectedJson));
        Check(reply.status == AiNativeAdapterCallStatus::Completed && reply.requestId == "cpu-query-audit", "real Adapter returns read independently of unrelated map handlers");
        Check(reply.outputJson == host.GetDataChanges(selected).ToJson(), "Adapter output byte-equal to native Journal result");
        const auto portableReply = AiInvokeAgentDataChanges(host,
            "{\"queryJson\":" + AiDataChangeJson::Quote(selectedJson) + "}");
        Check(portableReply.status == AiAgentToolStatus::Completed && portableReply.resultAvailable &&
            portableReply.outputSummaryJson == reply.outputJson, "installed SDK Agent reader consumes the same actual Host result");
        Check(!reply.projectRuntimeMutated && !reply.productionContentMutated, "read has no mutation claim");
        Check(host.GetDataChanges().latestSequence == readBefore.latestSequence && host.GetDataChanges().retainedBytes == readBefore.retainedBytes, "read does not mutate history");
        Save("adapter-result.json", reply.outputJson);
        Save("descriptor.json", IsekaiAiNativeSerializeDescriptorJson(adapter.Describe()));
        RejectQuery(adapter, "{\"limit\":129}");
        RejectQuery(adapter, "{\"field\":\"position.x\",\"field\":\"radius\"}");
        RejectQuery(adapter, "{\"query\":{}}");
        RejectQuery(adapter, "{\"afterSequence\":-1}");
        RejectQuery(adapter, "{} trailing");
        auto invalidCall = ReadCall("{}"); invalidCall.requestedAccess = AiNativeAdapterAccessClass::ProductionMutation;
        Check(adapter.Invoke(invalidCall).status == AiNativeAdapterCallStatus::Rejected, "data capability cannot acquire write access");
        invalidCall = ReadCall("{}"); invalidCall.capabilityVersion = "1.0.0";
        Check(adapter.Invoke(invalidCall).status == AiNativeAdapterCallStatus::Rejected, "legacy capability major cannot silently consume v2 output");
        invalidCall = ReadCall("{}"); invalidCall.method = "writeChanges";
        Check(adapter.Invoke(invalidCall).status == AiNativeAdapterCallStatus::Rejected, "undeclared data method rejected");
        Check(adapter.Invoke(ReadCall("{\"domain\":\"Render\",\"field\":\"pixel\"}")).outputJson.find("\"status\":\"uncovered\"") != std::string::npos, "uncovered pixels remain explicit");

        const std::string textPayload = "{\"evidenceId\":" + AiDataChangeJson::Quote(largeReference.id) + "}";
        const auto exactText = adapter.Invoke(TextCall(textPayload));
        Check(exactText.status == AiNativeAdapterCallStatus::Completed &&
            exactText.outputJson == host.GetDataTextEvidence(largeReference.id).ToJson(), "public getTextEvidence returns byte-equal actual verified body with default maxBytes");
        Check(exactText.outputJson.find("\"schema\":\"ai.native.text_evidence_read.v1\"") != std::string::npos &&
            exactText.outputJson.find(AiDataChangeJson::Quote(changedLargeBody)) != std::string::npos,
            "public text schema and complete original contents match published contract");
        Check(!exactText.projectRuntimeMutated && !exactText.productionContentMutated, "text read is independent read-only evidence");
        Save("text-adapter-result.json", exactText.outputJson);
        const auto missingText = adapter.Invoke(TextCall("{\"evidenceId\":\"text-not-in-live-session\"}"));
        Check(missingText.status == AiNativeAdapterCallStatus::Completed &&
            missingText.outputJson.find("\"status\":\"unavailable\"") != std::string::npos &&
            missingText.outputJson.find("evidence_not_in_live_session") != std::string::npos,
            "missing text is unavailable rather than invented empty success");
        for (const auto* payload : {"{}", "{\"evidenceId\":\"../escape\"}",
            "{\"evidenceId\":\"text-invalid\",\"maxBytes\":0}",
            "{\"evidenceId\":\"text-invalid\",\"maxBytes\":262145}",
            "{\"evidenceId\":\"text-invalid\",\"maxBytes\":-1}",
            "{\"evidenceId\":\"text-invalid\",\"maxBytes\":1.5}",
            "{\"evidenceId\":\"text-invalid\",\"other\":1}",
            "{\"evidenceId\":\"text-invalid\",\"evidenceId\":\"text-other\"}"}) {
            const auto rejected = adapter.Invoke(TextCall(payload));
            Check(rejected.status == AiNativeAdapterCallStatus::Rejected && !rejected.projectRuntimeMutated,
                "invalid exact text request fails closed before native read");
        }
        auto oldTextCall = TextCall(textPayload); oldTextCall.capabilityVersion = "1.0.0";
        Check(adapter.Invoke(oldTextCall).status == AiNativeAdapterCallStatus::Rejected, "legacy text capability version fails closed");
        const auto tinyRead = adapter.Invoke(TextCall("{\"evidenceId\":" + AiDataChangeJson::Quote(largeReference.id) + ",\"maxBytes\":10}"));
        Check(tinyRead.status == AiNativeAdapterCallStatus::Completed && tinyRead.outputJson.find("read_size_limit") != std::string::npos,
            "small explicit read budget returns unavailable, never truncates body");

        AiRuntimeCommandRequest feedbackRequest; feedbackRequest.id = 2;
        feedbackRequest.domain = "Data"; feedbackRequest.tool = "getChanges";
        feedbackRequest.requestedAccess = AiRuntimeAccessLevel::ReadOnly;
        feedbackRequest.payloadJson = "{\"requestId\":\"query-feedback-1\",\"correlationId\":\"query-feedback\"}";
        Check(host.EnqueueCommand(feedbackRequest), "actual first query lifecycle ingress enters owner Journal");
        const auto firstQueryReply = adapter.Invoke(ReadCall("{\"limit\":128}"));
        Check(firstQueryReply.status == AiNativeAdapterCallStatus::Completed && firstQueryReply.outputJson.size() > 1024,
            "real public query emits original multi-kilobyte body");
        AiRuntimeCommandResult feedbackResult; feedbackResult.id = feedbackRequest.id;
        feedbackResult.requestId = "query-feedback-1"; feedbackResult.correlationId = "query-feedback";
        feedbackResult.domain = "Data"; feedbackResult.tool = "getChanges";
        feedbackResult.status = AiRuntimeResultStatus::Ok; feedbackResult.message = firstQueryReply.outputJson;
        host.PublishResultAndArchive(feedbackResult);
        auto feedbackQuery = Query("RequestLifecycle", "stateReason"); feedbackQuery.requestId = "query-feedback-1";
        const auto feedbackEvent = Last(host.GetDataChanges(feedbackQuery));
        Check(feedbackEvent.after.kind == AiDataValue::Kind::TextEvidence &&
            host.GetDataTextEvidence(feedbackEvent.after.reference.id).text == firstQueryReply.outputJson,
            "query terminal lifecycle retains complete result through actual PublishResultAndArchive");
        const auto secondQueryReply = adapter.Invoke(ReadCall("{\"limit\":128}"));
        Check(secondQueryReply.status == AiNativeAdapterCallStatus::Completed &&
            secondQueryReply.outputJson.find(feedbackEvent.after.reference.id) != std::string::npos,
            "fresh second query observes first result reference without embedding full prior body");
        feedbackRequest.id = 3; feedbackRequest.payloadJson = "{\"requestId\":\"query-feedback-2\",\"correlationId\":\"query-feedback\"}";
        Check(host.EnqueueCommand(feedbackRequest), "actual repeated query ingress enters same owner Journal");
        feedbackResult.id = 3; feedbackResult.requestId = "query-feedback-2"; feedbackResult.message = secondQueryReply.outputJson;
        host.PublishResultAndArchive(feedbackResult);
        CompleteHistory(host.GetDataChanges(Query("RequestLifecycle")));
        Save("query-feedback-history.json", host.GetDataChanges(Query("RequestLifecycle")).ToJson());
        Save("query-feedback-first.json", firstQueryReply.outputJson);
        Save("query-feedback-second.json", secondQueryReply.outputJson);

        // Actual low-level restore/recreate path; this is NOT Editor Undo/Redo.
        pose = *world.GetTransform(entity); pose.position.x = 0;
        Check(world.SetLocalTransform(entity, pose, Operation("restore_pose")), "low-level restore uses authoritative setter");
        position = Last(host.GetDataChanges(Query("ECS.Transform", "position.x")));
        Check(position.before.number == 7 && position.after.number == 0 && position.context.operation == "restore_pose", "restore retains actual reverse delta");
        world.DestroyEntity(entity);
        Check(!world.IsAlive(entity), "real destroy committed");
        auto removed = Last(host.GetDataChanges(Query("ECS.Entity", "alive")));
        Check(removed.context.objectId == firstIdentity && !removed.after.boolean, "removed generation retained in history");
        const auto recreated = world.CreateEntity("CPU.Recreated"); world.AddTransform(recreated, {});
        Check(recreated.id == entity.id && recreated.generation != entity.generation, "real slot reused with new generation");
        Check(!world.SetLocalTransform(entity, {}) && !world.SetPointLightParameters(entity, {}), "stale identity cannot mutate reused entity");
        auto replacement = Last(host.GetDataChanges(Query("ECS.Entity", "alive")));
        Check(replacement.context.objectId != firstIdentity, "recreated entity cannot join removed object history");
        world.Clear(); const auto cleared = world.CreateEntity("CPU.AfterClear");
        const auto afterClear = Last(host.GetDataChanges(Query("ECS.Entity", "alive")));
        Check(afterClear.context.objectId != firstIdentity && afterClear.context.objectId != replacement.context.objectId, "Clear world epoch prevents numeric identity collision");
        Check(world.IsAlive(cleared), "Clear replacement is actual live entity");

        const auto epoch = host.GetDataChanges().epoch;
        adapter.BindDataQueryHandler({});
        Check(!Advertised(adapter.Describe()), "text callback alone cannot advertise incomplete v2 component");
        Check(adapter.Invoke(TextCall(textPayload)).status == AiNativeAdapterCallStatus::Rejected, "text-only binding cannot bypass missing native query");
        adapter.BindDataTextEvidenceHandler({}); world.BindDataChangeJournal(nullptr); bridge.BindDataChangeJournal(nullptr, 0);
        Check(!Advertised(adapter.Describe()), "unbind removes optional capability");
        const auto unboundSequence = host.GetDataChanges().latestSequence;
        world.CreateEntity("CPU.Unbound");
        bridge.Shutdown();
        Check(host.GetDataChanges().latestSequence == unboundSequence, "unbound writers cannot add stale events");
        host.Shutdown();
        Check(host.GetDataTextEvidence(largeReference.id).status == "unavailable", "shutdown expires live original-text read authority");
        Check(host.GetDataChanges().reason == "recording_disabled" && host.GetDataChanges().events.empty(), "shutdown clears stale data access");
        Check(host.Initialize(config), "same actual Host reinitializes");
        world.BindDataChangeJournal(host.GetNativeDataJournal(), host.GetSessionId());
        Check(host.GetDataChanges().epoch != epoch && host.GetDataChanges().events.empty(), "new Host epoch invalidates old journal history");
        auto staleQuery = Query("ECS.Entity"); staleQuery.epoch = epoch;
        Check(host.GetDataChanges(staleQuery).reason == "epoch_mismatch", "old epoch query cannot cross reinitialization");
        world.BindDataChangeJournal(nullptr); host.Shutdown();
        Summary(true); return 0;
    } catch (const std::exception& error) {
        Summary(false, error.what()); return 1;
    }
}
