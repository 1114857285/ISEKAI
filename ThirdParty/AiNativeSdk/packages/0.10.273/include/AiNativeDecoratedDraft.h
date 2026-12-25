#pragma once
#include "AiConstructionPlanKernel.h"
#include "AiNativeFixtureLighting.h"

// A typed, read-back snapshot for isolated manual exploration. Not a design
// generator, production level format, or a topology/playability certificate.
namespace AiNativeDecoratedDraft {
inline constexpr const char* Schema = "ai.native.decorated_draft.v1";
struct Part {
    AiConstructionResolvedPart geometry;
    DirectX::XMFLOAT3 baseColorLinear = {};
    float roughness = .75f, metallic = 0;
    int lightingModel = 2, shaderVariant = 1;
};
struct Light {
    bool castShadows = false;
    std::string id;
    AiNativeFixtureLighting::Volume fixtureVolume;
    DirectX::XMFLOAT3 position = {}, colorLinear = {};
    float radiusMeters = 0, intensityRelative = 0;
};
struct Result {
    bool valid = false;
    std::string errorCode;
    std::vector<Part> parts;
    std::vector<Light> lights;
};
Result Parse(const std::string& json);
}
