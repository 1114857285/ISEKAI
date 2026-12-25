#ifndef MATERIAL_SPECULAR_HLSLI
#define MATERIAL_SPECULAR_HLSLI

float MaterialGeometricNormalVariance(float3 geometryNormal) {
    const float3 dx = ddx(geometryNormal);
    const float3 dy = ddy(geometryNormal);
    // Variance of a unit-width pixel box filter in each raster axis.
    return (dot(dx, dx) + dot(dy, dy)) / 12.0f;
}

float FilterMaterialSpecularRoughness(float roughness, float geometryVariance, float averageNormalLength, float normalScale) {
    // A filtered tangent-space normal shrinks as its directions diverge. The
    // allowance prevents RGBA8 quantization of a single unit normal from
    // widening the lobe. Already normalized mip texels cannot recover variance
    // that was discarded when their mip level was generated.
    const float meanLength = clamp(averageNormalLength + 0.007f, 0.05f, 1.0f);
    const float meanLengthSquared = meanLength * meanLength;
    const float textureVariance = (1.0f - meanLengthSquared) /
        (4.0f * meanLength * (3.0f - meanLengthSquared));
    const float textureWeight = min(abs(normalScale), 2.0f);
    const float alpha = roughness * roughness;
    const float variance = geometryVariance + textureVariance * textureWeight * textureWeight;
    const float alphaSquared = saturate(alpha * alpha + min(2.0f * variance, 0.04f));
    return sqrt(sqrt(alphaSquared));
}

float MaterialDirectSpecularWeight(float nDotH, float nDotL, float nDotV, float roughness) {
    const float alpha = roughness * roughness;
    const float alphaSquared = alpha * alpha;
    // Stable form of 1 + (alpha^2 - 1) * (N.H)^2. The minimum
    // authored roughness already keeps the denominator strictly positive.
    const float denominator = (1.0f - nDotH) * (1.0f + nDotH) + alphaSquared * nDotH * nDotH;
    const float distribution = 0.3183098862f * alphaSquared / (denominator * denominator);

    // Height-correlated Smith visibility includes the 1/(4 N.L N.V) factor.
    const float view = nDotL * sqrt(nDotV * nDotV * (1.0f - alphaSquared) + alphaSquared);
    const float light = nDotV * sqrt(nDotL * nDotL * (1.0f - alphaSquared) + alphaSquared);
    const float visibility = 0.5f / max(view + light, 1.0e-6f);
    return distribution * visibility;
}

#endif
