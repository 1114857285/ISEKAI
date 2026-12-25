#ifndef AI_NATIVE_DIFFUSE_BOUNCE_HLSLI
#define AI_NATIVE_DIFFUSE_BOUNCE_HLSLI

// Architectural diffuse first bounce, baked by the shared native kernel.
// No direct-light/shadow-map visibility is substituted for probe visibility.
// Callers provide the same room/box/sample getters for material and frame CBs.
float3 EvaluateFixtureBounce(float3 positionWS, float3 normalWS) {
    if (PointLightParams.z < 0.5f || PointLightParams.y <= 0.0f)
        return float3(0, 0, 0);
    float normalLengthSq = dot(normalWS, normalWS);
    if (normalLengthSq < 1e-8f) return float3(0, 0, 0);
    float3 normal = normalWS * rsqrt(normalLengthSq);
    float3 directionalWeight = normal * normal;
    uint3 direction = uint3(normal.x >= 0 ? 0 : 1,
                           normal.y >= 0 ? 2 : 3,
                           normal.z >= 0 ? 4 : 5);
    float3 total = float3(0, 0, 0);
    uint lightCount = (uint)clamp(PointLightParams.x + 0.5f, 0.0f, 16.0f);
    [loop]
    for (uint light = 0; light < lightCount; ++light) {
        float4 roomMin = GetFixtureRoomMin(light);
        float4 roomMax = GetFixtureRoomMax(light);
        // 1 = direct fixture only; 2 = valid, unmerged bounce packet.
        if (roomMin.w < 1.5f || !FixtureReceiverContains(light, positionWS)) continue;
        float3 span = roomMax.xyz - roomMin.xyz;
        if (any(span <= 1e-5f)) continue;
        float3 t = saturate((positionWS - roomMin.xyz - span * 0.17f) / (span * 0.66f));
        float3 receiver = positionWS + normal * 0.006f;
        uint blockerCount = (uint)clamp(roomMax.w + 0.5f, 0.0f, 24.0f);
        // A segment between two points in this convex room cannot intersect an
        // exterior box whose room intersection has no positive volume. Build
        // one exact mask per room/pixel, not eight identical tests per probe.
        // The normal-biased receiver may be outside: then retain every box.
        bool receiverInside = all(receiver >= roomMin.xyz) && all(receiver <= roomMax.xyz);
        uint blockerMask = 0;
        [loop]
        for (uint box = 0; box < blockerCount; ++box) {
            uint index = light * 24 + box;
            float3 boxMin = GetFixtureBlockerMin(index).xyz;
            float3 boxMax = GetFixtureBlockerMax(index).xyz;
            bool knownBox = all(isfinite(boxMin)) && all(isfinite(boxMax)) && all(boxMax > boxMin);
            bool interiorOverlap = all(min(boxMax, roomMax.xyz) > max(boxMin, roomMin.xyz));
            if (!receiverInside || !knownBox || interiorOverlap) blockerMask |= 1u << box;
        }
        float3 irradiance = float3(0, 0, 0);
        float visibleWeight = 0;
        [loop]
        for (uint probe = 0; probe < 8; ++probe) {
            float3 corner = float3(probe & 1, (probe >> 1) & 1, (probe >> 2) & 1);
            float3 axisWeight = lerp(1.0f - t, t, corner);
            float weight = axisWeight.x * axisWeight.y * axisWeight.z;
            if (weight <= 1e-6f) continue;
            uint base = light * 48 + probe * 6;
            float4 x = GetFixtureBounce(base + direction.x);
            float4 y = GetFixtureBounce(base + direction.y);
            float4 z = GetFixtureBounce(base + direction.z);
            if (x.w < 0.5f || y.w < 0.5f || z.w < 0.5f) continue;
            float3 probePosition = roomMin.xyz + span * (0.17f + 0.66f * corner);
            bool blocked = false;
            [loop]
            for (uint box = 0; box < blockerCount; ++box) {
                if ((blockerMask & (1u << box)) == 0) continue;
                uint index = light * 24 + box;
                if (FixtureSegmentBlocked(probePosition, receiver,
                    GetFixtureBlockerMin(index).xyz, GetFixtureBlockerMax(index).xyz)) {
                    blocked = true;
                    break;
                }
            }
            if (blocked) continue;
            irradiance += weight * (x.rgb * directionalWeight.x +
                y.rgb * directionalWeight.y + z.rgb * directionalWeight.z);
            visibleWeight += weight;
        }
        if (visibleWeight > 1e-6f) total += irradiance / visibleWeight;
    }
    // Irradiance includes the actual source-light radiance; apply only the
    // runtime global intensity once. Receiver BRDF and material AO are caller-owned.
    return max(total, float3(0, 0, 0)) * max(PointLightParams.y, 0.0f);
}
#endif
