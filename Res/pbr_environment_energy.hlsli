#ifndef PBR_ENVIRONMENT_ENERGY_HLSLI
#define PBR_ENVIRONMENT_ENERGY_HLSLI

// The existing split-sum LUT stores Schlick response A and B, so A+B
// measures the directional escape of a perfectly reflecting microfacet layer.
float3 PbrEnvironmentReflectance(float3 f0, float2 dfg, float f90) {
    f0 = saturate(f0);
    f90 = saturate(f90);
    const float a = saturate(dfg.x);
    const float b = min(saturate(dfg.y), 1.0f - a);
    const float missing = 1.0f - a - b;
    const float3 firstBounce = a * f0 + b * f90;
    const float3 averageFresnel = lerp(f0, f90.xxx, 1.0f / 21.0f);
    const float3 returnProbability = missing * averageFresnel;
    return saturate(firstBounce / max(1.0f - returnProbability, 1e-5f));
}

float PbrDielectricDiffuseWeight(float metallic, float vDotH) {
    // Appendix B of glTF uses a dielectric/metal mixture. Only the
    // dielectric lobe transmits light into the base diffuse layer.
    const float grazing = 1.0f - saturate(vDotH);
    const float grazingSq = grazing * grazing;
    const float dielectricTransmission = 0.96f * (1.0f - grazingSq * grazingSq * grazing);
    return (1.0f - saturate(metallic)) * dielectricTransmission;
}

#endif
