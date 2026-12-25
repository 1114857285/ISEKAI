#ifndef FIXTURE_DXR_VISIBILITY_HLSLI
#define FIXTURE_DXR_VISIBILITY_HLSLI

#if defined(DXR_FIXTURE_VISIBILITY)
RaytracingAccelerationStructure FixtureDxrScene : register(t31);

bool TryTraceFixtureDxrVisibility(float3 position, float3 geometricNormal, float3 light, out float visibility) {
    RayDesc ray;
    // Start from the actual surface, independent of perturbations in the normal map.
    ray.Origin = position + geometricNormal * 0.006f;
    const float3 toLight = light - ray.Origin;
    const float distance = length(toLight);
    ray.TMin = 0.001f;
    // The final 8 mm use the same world-space light-end bias as the mesh map.
    // The target is an emitting point in free space. Only the endpoint bias
    // is excluded, so the authored fixture housing can still block light.
    ray.TMax = distance - 0.008f;
    if (!isfinite(ray.TMax) || ray.TMax <= ray.TMin) {
        visibility = 1.0f;
        return false;
    }

    ray.Direction = toLight / distance;
    RayQuery<RAY_FLAG_ACCEPT_FIRST_HIT_AND_END_SEARCH | RAY_FLAG_SKIP_PROCEDURAL_PRIMITIVES> query;
    query.TraceRayInline(FixtureDxrScene, RAY_FLAG_NONE, 0xffu, ray);
    while (query.Proceed()) {}
    visibility = query.CommittedStatus() == COMMITTED_TRIANGLE_HIT ? 0.0f : 1.0f;
    return true;
}

bool TryTraceFixtureDxrVisibility(float3 position, float3 geometricNormal, float3 light,
    float3 emissionAxis, float emitterRadius, out float visibility) {
    // Retain the exact point path, including its handling of short segments.
    if (emitterRadius == 0.0f) return TryTraceFixtureDxrVisibility(position, geometricNormal, light, visibility);
    visibility = 1.0f;
    const float axisLengthSquared = dot(emissionAxis, emissionAxis);
    if (!isfinite(emitterRadius) || emitterRadius < 0.0f || !isfinite(axisLengthSquared) || axisLengthSquared <= 1.0e-8f) {
        return false;
    }

    const float3 diskNormal = emissionAxis * rsqrt(axisLengthSquared);
    const float3 reference = abs(diskNormal.y) < 0.95f ? float3(0.0f, 1.0f, 0.0f) : float3(1.0f, 0.0f, 0.0f);
    const float3 tangent = normalize(cross(reference, diskNormal));
    const float3 bitangent = cross(diskNormal, tangent);
    // One central cell and four annular sectors of equal area. The ring
    // lies at sqrt(0.6) of the disk radius and uses a fixed 22.5-degree offset.
    // The pattern is anchored to the fixture instead of the camera or frame.
    static const float2 apertureSamples[5] = {
        float2(0.0f, 0.0f), float2(0.71563f, 0.29643f), float2(-0.29643f, 0.71563f),
        float2(-0.71563f, -0.29643f), float2(0.29643f, -0.71563f)
    };
    float visibleSamples = 0.0f;
    [loop] for (uint sampleIndex = 0; sampleIndex < 5; ++sampleIndex) {
        const float2 offset = apertureSamples[sampleIndex] * emitterRadius;
        const float3 aperturePoint = light + tangent * offset.x + bitangent * offset.y;
        float sampleVisibility;
        if (!TryTraceFixtureDxrVisibility(position, geometricNormal, aperturePoint, sampleVisibility)) return false;
        visibleSamples += sampleVisibility;
    }
    visibility = visibleSamples * 0.2f;
    return true;
}
#endif

#endif
