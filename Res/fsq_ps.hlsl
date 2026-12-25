/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
Texture2D t0:register(t0);
Texture2D t1:register(t1);
Texture2D t2:register(t2);
Texture2D t3:register(t3);
Texture2D t4:register(t4);
Texture2D t5:register(t5);
Texture2D t6:register(t6);
Texture2D AOTexture:register(t14);

SamplerState samplerStateLC:register(s0);//linear clamp
cbuffer MaterialCB:register(b3){
    float4 CameraPosition;
    float4 MaterialBaseColorFactor; // x=Reinhard/ACES/Studio, y=black point, z=bloom pyramid, w=level count
    float4 MaterialFactors; // x=bloom threshold, y=bloom strength, z=bloom radius, w=exposure
    float4 MaterialEmissiveFactor; // x=contrast, y=saturation, z=vibrance, w=output gamma
    float4 Reserved[1020];
};
struct PSInput{
    float4 position:SV_POSITION;
    float4 texcoord:TEXCOORD0;
};
float3 GammaEncode(float3 color, float outputGamma){
    float invGamma = 1.0f / max(outputGamma, 0.0001f);
    return pow(saturate(color), float3(invGamma, invGamma, invGamma));
}
float VisualizeViewDepth(float depthValue, float depthRange) {
    // Depth in this project can stay very close together in side-on gameplay shots.
    // A log remap makes the debug view readable instead of collapsing to black.
    float d = max(depthValue, 0.0f);
    float rangeValue = max(depthRange, 0.0001f);
    return d >= 1e5f ? 1.0f : saturate(log2(1.0f + d) / max(log2(1.0f + rangeValue), 1e-5f));
}
float3 TonemapReinhard(float3 hdrColor) {
    return hdrColor / (hdrColor + float3(1.0f, 1.0f, 1.0f));
}
float3 TonemapAcesApprox(float3 hdrColor) {
    // Narkowicz ACES approximation. It keeps highlights punchier than simple Reinhard
    // and avoids the washed-out midtones we were seeing in gameplay scenes.
    const float a = 2.51f;
    const float b = 0.03f;
    const float c = 2.43f;
    const float d = 0.59f;
    const float e = 0.14f;
    return saturate((hdrColor * (a * hdrColor + b)) / (hdrColor * (c * hdrColor + d) + e));
}
bool StudioOutput() {
    return MaterialBaseColorFactor.x > 1.5f;
}

// Analytical Khronos PBR Neutral display transform, linear Rec.709 in/out.
// https://github.com/KhronosGroup/ToneMapping/tree/main/PBR_Neutral
float3 TonemapPbrNeutral(float3 color) {
    const float compressionStart = 0.76f;
    const float minChannel = min(color.r, min(color.g, color.b));
    const float shadowOffset = minChannel < 0.08f
        ? minChannel * (1.0f - 6.25f * minChannel)
        : 0.04f;
    color -= shadowOffset;
    const float peak = max(color.r, max(color.g, color.b));
    const float width = 1.0f - compressionStart;
    const float compressedPeak = 1.0f - width * width / (max(peak - compressionStart, 0.0f) + width);
    const float saturation = rcp(1.0f + 0.15f * max(peak - compressedPeak, 0.0f));
    const float3 compressed = lerp(compressedPeak.xxx, color * (compressedPeak / max(peak, compressionStart)), saturation);
    return peak > compressionStart ? compressed : color;
}

float3 ToDisplayLinear(float3 hdrColor) {
    float3 displayLinear;
    if (StudioOutput()) {
        const float3 balanced = float3(dot(Reserved[12].xyz, hdrColor),
            dot(Reserved[13].xyz, hdrColor), dot(Reserved[14].xyz, hdrColor));
        displayLinear = TonemapPbrNeutral(clamp(balanced, 0.0f, 65504.0f));
    }
    else {
        displayLinear = MaterialBaseColorFactor.x > 0.5f ? TonemapAcesApprox(hdrColor) : TonemapReinhard(hdrColor);
    }
    return displayLinear;
}



float3 EncodeDisplay(float3 displayLinear) {
    float3 encodedColor;
    if (StudioOutput()) {
        const float3 color = saturate(displayLinear);
        encodedColor = lerp(12.92f * color, 1.055f * pow(color, 1.0f / 2.4f) - 0.055f,
            step(0.0031308f, color));
    }
    else {
        encodedColor = GammaEncode(displayLinear, MaterialEmissiveFactor.w);
    }
    return encodedColor;
}

float3 ApplyColorGrade(float3 color) {
    float contrast = max(MaterialEmissiveFactor.x, 0.0f);
    float saturation = max(MaterialEmissiveFactor.y, 0.0f);
    float vibrance = MaterialEmissiveFactor.z;
    float blackPoint = saturate(MaterialBaseColorFactor.y);

    if (blackPoint > 0.0001f) {
        color = saturate((color - float3(blackPoint, blackPoint, blackPoint)) / max(1.0f - blackPoint, 0.0001f));
    }

    float luma = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
    float3 gray = float3(luma, luma, luma);
    float maxChannel = max(max(color.r, color.g), color.b);
    float minChannel = min(min(color.r, color.g), color.b);
    float colorfulness = saturate(maxChannel - minChannel);
    float vibranceAmount = vibrance * (1.0f - colorfulness);
    color = lerp(gray, color, saturation + vibranceAmount);
    color = (color - float3(0.5f, 0.5f, 0.5f)) * contrast + float3(0.5f, 0.5f, 0.5f);
    return max(color, float3(0.0f, 0.0f, 0.0f));
}
float3 BloomPrefilter(float3 hdrColor, float threshold) {
    float brightness = max(max(hdrColor.r, hdrColor.g), hdrColor.b);
    float soft = smoothstep(threshold * 0.5f, threshold * 2.0f, brightness);
    return hdrColor * soft * saturate((brightness - threshold) / max(brightness, 0.0001f));
}
float3 SampleBloomRing(float2 uv, float2 texelSize, float threshold, float radiusPixels, float weight) {
    float2 d = texelSize * radiusPixels;
    float3 bloom = float3(0.0f, 0.0f, 0.0f);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2( d.x, 0.0f)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2(-d.x, 0.0f)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2(0.0f,  d.y)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2(0.0f, -d.y)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2( d.x,  d.y)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2(-d.x,  d.y)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2( d.x, -d.y)).rgb, threshold);
    bloom += BloomPrefilter(t0.Sample(samplerStateLC, uv + float2(-d.x, -d.y)).rgb, threshold);
    return bloom * (weight / 8.0f);
}
float3 SampleBloom(float2 uv, float2 texelSize, float threshold, float radius) {
    float r = max(radius, 1.0f);
    float3 bloom = BloomPrefilter(t0.Sample(samplerStateLC, uv).rgb, threshold) * 0.30f;
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 0.50f, 0.90f);
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 1.00f, 0.75f);
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 2.00f, 0.55f);
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 4.00f, 0.35f);
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 8.00f, 0.20f);
    bloom += SampleBloomRing(uv, texelSize, threshold, r * 16.00f, 0.12f);
    return bloom;
}
float3 SampleBloomPyramid(float2 uv, float radius, float levelCount) {
    float wide = saturate((radius - 0.45f) / 1.55f);
    float3 bloom = float3(0.0f, 0.0f, 0.0f);
    float totalWeight = 0.0f;

    if (levelCount > 0.5f) {
        float w = lerp(0.42f, 0.28f, wide);
        bloom += t1.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }
    if (levelCount > 1.5f) {
        float w = lerp(0.30f, 0.26f, wide);
        bloom += t2.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }
    if (levelCount > 2.5f) {
        float w = lerp(0.18f, 0.22f, wide);
        bloom += t3.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }
    if (levelCount > 3.5f) {
        float w = lerp(0.08f, 0.14f, wide);
        bloom += t4.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }
    if (levelCount > 4.5f) {
        float w = lerp(0.035f, 0.075f, wide);
        bloom += t5.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }
    if (levelCount > 5.5f) {
        float w = lerp(0.015f, 0.045f, wide);
        bloom += t6.Sample(samplerStateLC, uv).rgb * w;
        totalWeight += w;
    }

    return totalWeight > 0.0001f ? bloom / totalWeight : bloom;
}
float2 ApplyExplosionShockwaves(float2 uv, float aspectRatio) {
    float2 distortedUv = uv;
    [unroll]
    for (int i = 0; i < 4; ++i) {
        float4 wave = Reserved[1 + i]; // xy=center, z=age, w=strength
        float4 shape = Reserved[5 + i]; // x=max radius, y=ring width
        if (wave.w <= 0.0001f || shape.x <= 0.0001f) {
            continue;
        }
        float progress = saturate(wave.z);
        float easedProgress = 1.0f - (1.0f - progress) * (1.0f - progress);
        float radius = lerp(min(shape.x * 0.08f, 0.012f), shape.x, easedProgress);
        float width = max(shape.y, radius * 0.09f);
        float2 delta = distortedUv - wave.xy;
        float2 deltaAspect = float2(delta.x * aspectRatio, delta.y);
        float distanceToCenter = length(deltaAspect);
        float signedRingDistance = (distanceToCenter - radius) / max(width, 0.0001f);
        float compressionProfile = signedRingDistance * exp(-signedRingDistance * signedRingDistance * 2.8f);
        float fade = pow(saturate(1.0f - progress), 0.65f);
        float2 radialDirection = distanceToCenter > 0.0001f
            ? deltaAspect / distanceToCenter
            : float2(0.0f, 0.0f);
        float2 aspectOffset = radialDirection * compressionProfile * wave.w * fade * 0.010f;
        distortedUv += float2(aspectOffset.x / max(aspectRatio, 0.0001f), aspectOffset.y);
    }
    return saturate(distortedUv);
}
float4 main(PSInput inPSInput):SV_TARGET {
    float2 baseUv = inPSInput.texcoord.xy;
    uint width = 1;
    uint height = 1;
    t0.GetDimensions(width, height);
    float aspectRatio = (float)max(width, 1) / (float)max(height, 1);
    float2 uv = ApplyExplosionShockwaves(baseUv, aspectRatio);
    float3 hdrColor=t0.Sample(samplerStateLC,uv).rgb;

    float2 texelSize = 1.0f / float2(max(width, 1), max(height, 1));
    float threshold = max(MaterialFactors.x, 0.0001f);
    float bloomStrength = max(MaterialFactors.y, 0.0f);
    float bloomRadius = max(MaterialFactors.z, 0.5f);
    float exposure = MaterialFactors.w > 0.0001f ? MaterialFactors.w : 1.0f;
    if (bloomStrength > 0.0001f) {
        if (MaterialBaseColorFactor.z > 0.5f && MaterialBaseColorFactor.w > 0.5f) {
            hdrColor += SampleBloomPyramid(uv, bloomRadius, MaterialBaseColorFactor.w) * bloomStrength;
        }
        else {
            hdrColor += SampleBloom(uv, texelSize, threshold, bloomRadius * 3.0f) * bloomStrength;
        }
    }
    float ssaoIntensity = Reserved[0].x;
	    if (ssaoIntensity > 0.0001f) {
	        float4 aoRGBA = AOTexture.Sample(samplerStateLC, uv);
	        int debugMode = (int)Reserved[0].z;
	        float depthDebugRange = max(Reserved[0].w, 0.0001f);
	        if (debugMode == 1) {
	            float d = aoRGBA.r;
	            return float4(VisualizeViewDepth(d, depthDebugRange).xxx, 1.0f);
	        }
	        if (debugMode == 2) {
	            return float4(aoRGBA.xyz * 0.5f + 0.5f, 1.0f);
	        }
	        if (debugMode >= 3 && debugMode <= 4) {
	            return float4(aoRGBA.rrr, 1.0f);
	        }
	        // AO attenuates only the actual indirect diffuse MRT before transparency/Bloom.
	        // Keep these debug views; never multiply the composed HDR here.
	    }
    hdrColor *= exposure;
    float3 displayLinear = ToDisplayLinear(hdrColor);
    float3 displayColor = EncodeDisplay(ApplyColorGrade(displayLinear));
    if (StudioOutput()) {
        float3 p = frac(floor(inPSInput.position.xy).xyx * 0.1031f);
        p += dot(p, p.yzx + 33.33f);
        displayColor = saturate(displayColor + (frac((p.x + p.y) * p.z) - 0.5f) / 255.0f);
    }
    return float4(displayColor * Reserved[15].x, 1.0f);
}
