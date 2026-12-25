/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
#include "shadow_receiver_plane.hlsli"
struct PSInput{
    float4 position:SV_POSITION;
    float4 texcoord:TEXCOORD0;
    float4 normal:NORMAL;
    float4 positionWS:TEXCOORD1;
    float3 tangent:TEXCOORD2;
    float3 binormal:TEXCOORD3;
};
cbuffer xx:register(b3){
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors; // x=metallic factor, y=roughness factor
    float4 MaterialEmissiveFactor;
    float4 ShadowPadding0;
    float4 ShadowPadding1;
    float4 ShadowPadding2;
    float4 ShadowPadding3;
    float4x4 ShadowLightViewProjection[4];
    float4 ShadowLightDirection;
    float4 ShadowParams;
    float4 ShadowCascadeSplits;
    float4 ShadowCascadeParams;
    float4 ShadowViewParams; // xyz=camera forward, w=reserved
    float4 Reserved[2275];
};
#define EnvironmentLightingParams Reserved[0]
#define ReflectionProbeCenter Reserved[1]
#define ReflectionProbeExtents Reserved[2]
#define PointLightReservedBase 64
#define PointLightParams Reserved[PointLightReservedBase + 32]
TextureCube DiffuseIrradianceCubeMap:register(t0);//HDRCubeMapTexture
TextureCube PrefilteredColorCubeMap:register(t1);//HDRCubeMapTexture
Texture2D BRDFLUT:register(t2);//HDRCubeMapTexture
Texture2D AlbedoTexture:register(t3);//HDRCubeMapTexture
Texture2D AOTexture:register(t4);//HDRCubeMapTexture
Texture2D EmissiveTexture:register(t5);//HDRCubeMapTexture
Texture2D MetallicTexture:register(t6);//HDRCubeMapTexture
Texture2D NormalTexture:register(t7);//HDRCubeMapTexture
Texture2D RoughnessTexture:register(t8);//HDRCubeMapTexture
Texture2DArray ShadowMap:register(t15);
SamplerState samplerStateLC:register(s0);//linear clamp
SamplerState samplerStateLR:register(s1);//linear repeat
SamplerComparisonState ShadowSampler:register(s2);
float4 GetFixtureRoomMin(uint i) {return Reserved[97+i];}
float4 GetFixtureRoomMax(uint i) {return Reserved[113+i];}
float4 GetFixtureBlockerMin(uint i) {return Reserved[160+i];}
float4 GetFixtureBlockerMax(uint i) {return Reserved[544+i];}
float4 GetFixtureBounce(uint i) {return Reserved[995+i];}
float4 GetFixtureReceiverMin(uint i) {return Reserved[1763+i];}
float4 GetFixtureReceiverMax(uint i) {return Reserved[2019+i];}
float4 GetFixtureShadowInfo(uint i) {return Reserved[976+i];}
float4 FixtureShadowProject(uint i,float3 p) {
    uint r=928+i*4;
    return mul(float4(p,1),float4x4(Reserved[r],Reserved[r+1],Reserved[r+2],Reserved[r+3]));
}
#include "fixture_lighting.hlsli"
#include "diffuse_bounce.hlsli"
static const float PI=3.141592;
float3 F(float3 inF0,float inHDotV){
    return inF0+(float3(1.0f,1.0f,1.0f)-inF0)*pow(1-inHDotV,5.0);
}
float3 FresnelRoughness(float3 inF0,float inNDotV,float inRoughness){
    float temp=1.0f-inRoughness;
    return inF0+(max(float3(temp,temp,temp),inF0)-inF0)*pow(1-inNDotV,5.0);
}
float NDF(float3 inN,float3 inH,float inRoughness){
    float NDotH=max(0.0f,dot(inN,inH));
    float r4=pow(inRoughness,4.0);
    float A=pow(NDotH,2.0);
    float B=r4-1.0f;
    float C=A*B+1.0f;
    float D=pow(C,2.0);
    float E=PI*D;
    return r4/E;
}
float Geometry(float inNDotX,float inRoughness){
    float k=pow(inRoughness+1.0,2.0)/8.0;
    return inNDotX/(inNDotX*(1-k)+k);
}
float4 GetPointLightPositionRadius(uint index) {
    return Reserved[PointLightReservedBase + index];
}
float4 GetPointLightColorIntensity(uint index) {
    return Reserved[PointLightReservedBase + 16 + index];
}
float3 mix(float3 inStart,float3 inEnd,float inPercentage){
    return inStart*(float3(1.0,1.0,1.0)-inPercentage)+inEnd*inPercentage;
}
float3 SafeNormalize(float3 value, float3 fallback) {
    return dot(value, value) < 0.000001f ? fallback : normalize(value);
}
float ComputeSpecularOcclusion(float ao, float nDotV, float roughness) {
    float exponent = exp2(-16.0f * roughness - 1.0f);
    return saturate(pow(saturate(nDotV + ao), exponent) - 1.0f + ao);
}
float3 AccumulatePointLights(float3 positionWS, float3 normal, float3 viewDir, float3 baseColor, float metallic, float roughness, float3 fresnel0, float nDotV) {
    if (PointLightParams.z < 0.5f) {
        return float3(0.0f, 0.0f, 0.0f);
    }
    uint lightCount = (uint)clamp(PointLightParams.x + 0.5f, 0.0f, 16.0f);
    float globalScale = max(PointLightParams.y, 0.0f);
    float3 result = float3(0.0f, 0.0f, 0.0f);
    [loop]
    for (uint i = 0u; i < lightCount; ++i) {
        float4 positionRadius = GetPointLightPositionRadius(i);
        float radius = max(positionRadius.w, 0.01f);
        float3 toLight = positionRadius.xyz - positionWS;
        float distanceSq = dot(toLight, toLight);
        float radiusSq = radius * radius;
        if (distanceSq >= radiusSq) {
            continue;
        }
        float distanceToLight = sqrt(max(distanceSq, 0.0001f));
        float3 lightDir = toLight / distanceToLight;
        float nDotL = saturate(dot(normal, lightDir));
        if (nDotL <= 0.0f) {
            continue;
        }
        float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
        float hDotV = saturate(dot(halfDir, viewDir));
        float3 ks = F(fresnel0, hDotV);
        float3 kd = (float3(1.0f, 1.0f, 1.0f) - ks) * (1.0f - metallic);
        float d = NDF(normal, halfDir, roughness);
        float g = Geometry(nDotL, roughness) * Geometry(nDotV, roughness);
        float3 diffuseColor = kd * baseColor / PI;
        float3 specularColor = (d * ks * g) / max(4.0f * nDotL * nDotV, 0.0001f);
        float range = saturate(1.0f - distanceSq / radiusSq);
        float rangeAttenuation = range * range;
        float inverseSquare = 1.0f / max(distanceSq, 0.25f);
        float4 colorIntensity = GetPointLightColorIntensity(i);
        float3 radiance = colorIntensity.rgb * colorIntensity.w * globalScale * rangeAttenuation * inverseSquare;
        result += (diffuseColor + specularColor) * radiance * nDotL;
    }
    return result;
}
float3 BoxProjectReflectionDir(float3 reflectDir, float3 positionWS) {
    float intensity = saturate(ReflectionProbeCenter.w);
    if (intensity <= 0.0001f || ReflectionProbeExtents.w < 0.5f) {
        return reflectDir;
    }
    float3 extents = max(ReflectionProbeExtents.xyz, float3(0.1f, 0.1f, 0.1f));
    float3 center = ReflectionProbeCenter.xyz;
    float3 boxMin = center - extents;
    float3 boxMax = center + extents;
    float3 absDir = max(abs(reflectDir), float3(0.0001f, 0.0001f, 0.0001f));
    float3 safeDir = float3(
        reflectDir.x >= 0.0f ? absDir.x : -absDir.x,
        reflectDir.y >= 0.0f ? absDir.y : -absDir.y,
        reflectDir.z >= 0.0f ? absDir.z : -absDir.z);
    float3 t0 = (boxMin - positionWS) / safeDir;
    float3 t1 = (boxMax - positionWS) / safeDir;
    float3 tFar = max(t0, t1);
    float distanceToBox = max(min(tFar.x, min(tFar.y, tFar.z)), 0.0f);
    float3 localDir = SafeNormalize(positionWS + reflectDir * distanceToBox - center, reflectDir);
    float maxExtent = max(extents.x, max(extents.y, extents.z));
    float probeWeight = saturate(1.0f - length(positionWS - center) / max(maxExtent, 0.001f));
    return SafeNormalize(lerp(reflectDir, localDir, probeWeight * intensity), reflectDir);
}
float3 GetNormal(PSInput inPSInput){
    float3 normalTS=NormalTexture.Sample(samplerStateLR,inPSInput.texcoord.xy).xyz;
    normalTS=normalize(normalTS*2.0-float3(1.0,1.0,1.0));
    float3 n=normalize(inPSInput.normal.xyz);
    float3x3 tangentToWorld=float3x3(
        inPSInput.tangent,
        inPSInput.binormal,
        n
    );
    float3 normalWS=mul(normalTS,tangentToWorld);
    return normalize(normalWS);
}
uint ResolveShadowCascadeIndex(float3 positionWS) {
    float3 cameraForward = SafeNormalize(ShadowViewParams.xyz, float3(0.0f, 0.0f, 1.0f));
    float viewDistance = max(dot(positionWS - CameraPosition.xyz, cameraForward), 0.0f);
    uint cascadeCount = (uint)clamp(ShadowCascadeParams.x + 0.5f, 1.0f, 4.0f);
    uint cascadeIndex = 0;
    if (cascadeCount > 1u && viewDistance > ShadowCascadeSplits.x) cascadeIndex = 1u;
    if (cascadeCount > 2u && viewDistance > ShadowCascadeSplits.y) cascadeIndex = 2u;
    if (cascadeCount > 3u && viewDistance > ShadowCascadeSplits.z) cascadeIndex = 3u;
    return min(cascadeIndex, cascadeCount - 1u);
}
float SampleSunShadow(float3 positionWS, float3 positionDdx, float3 positionDdy) {
    if (ShadowParams.x < 0.5f) {
        return 1.0f;
    }
    uint cascadeIndex = ResolveShadowCascadeIndex(positionWS);
    uint cascadeCount = (uint)clamp(ShadowCascadeParams.x + 0.5f, 1.0f, 4.0f);
    [loop]
    for (uint sampleCascade = cascadeIndex; sampleCascade < cascadeCount; ++sampleCascade) {
        float4 lightClip = mul(ShadowLightViewProjection[sampleCascade], float4(positionWS, 1.0f));
        if (lightClip.w <= 0.0f) {
            continue;
        }
        float3 ndc = lightClip.xyz / lightClip.w;
        float2 uv = ndc.xy * float2(0.5f, -0.5f) + float2(0.5f, 0.5f);
        if (uv.x <= 0.0f || uv.x >= 1.0f || uv.y <= 0.0f || uv.y >= 1.0f || ndc.z <= 0.0f || ndc.z >= 1.0f) {
            continue;
        }
        float compareDepth = ndc.z - ShadowParams.y;
        float2 receiverGradient = ShadowReceiverDepthGradient(lightClip,
            mul(ShadowLightViewProjection[sampleCascade], float4(positionDdx, 0.0f)),
            mul(ShadowLightViewProjection[sampleCascade], float4(positionDdy, 0.0f)));
        float texelSize = ShadowParams.z;
        uint mapWidth, mapHeight, mapSlices;
        ShadowMap.GetDimensions(mapWidth, mapHeight, mapSlices);
        uint2 mapSize = uint2(mapWidth, mapHeight);
        if (ShadowParams.w < 0.5f) {
            return ShadowReceiverBilinearPCF(ShadowMap, uv, sampleCascade, mapSize, compareDepth, receiverGradient);
        }
        [branch]
        if (ShadowParams.w > 1.5f) {
            return ShadowReceiverContactHardening(ShadowMap, uv, sampleCascade, mapSize,
                compareDepth, receiverGradient, ShadowLightViewProjection[sampleCascade], 1.0f);
        }
        float result = 0.0f;
        [unroll]
        for (int y = -1; y <= 1; ++y) {
            [unroll]
            for (int x = -1; x <= 1; ++x) {
                float2 tapOffset = float2((float)x, (float)y) * texelSize;
                result += ShadowReceiverBilinearPCF(ShadowMap, uv + tapOffset, sampleCascade, mapSize, ShadowReceiverTapDepth(compareDepth, receiverGradient, tapOffset), receiverGradient);
            }
        }
        return result / 9.0f;
    }
    return 1.0f;
}

float3 ShadowCascadeDebugColor(uint cascadeIndex) {
    if (cascadeIndex == 0u) return float3(1.0f, 0.22f, 0.12f);
    if (cascadeIndex == 1u) return float3(0.15f, 0.95f, 0.20f);
    if (cascadeIndex == 2u) return float3(0.18f, 0.46f, 1.0f);
    return float3(1.0f, 0.82f, 0.10f);
}

float3 ApplyShadowCascadeDebug(float3 color, float3 positionWS) {
    if (ShadowCascadeParams.y < 0.5f || ShadowParams.x < 0.5f) {
        return color;
    }
    const float3 debugColor = ShadowCascadeDebugColor(ResolveShadowCascadeIndex(positionWS));
    return lerp(color, color * 0.45f + debugColor * 0.55f, 0.55f);
}
ForwardLightingOutput main(PSInput inPSInput) {
    float3 shadowPositionDdx = ddx(inPSInput.positionWS.xyz);
    float3 shadowPositionDdy = ddy(inPSInput.positionWS.xyz);
    float3 finalColor=float3(0.0f,0.0f,0.0f);
    float3 lightVector = dot(ShadowLightDirection.xyz, ShadowLightDirection.xyz) < 0.000001f ? float3(1.0f, 1.0f, -1.0f) : ShadowLightDirection.xyz;
    float3 L=normalize(lightVector);
    float3 N=GetNormal(inPSInput);
    float3 V=normalize(CameraPosition.xyz-inPSInput.positionWS.xyz);
    float3 H=normalize(L+V);
    float3 R=BoxProjectReflectionDir(normalize(2.0*dot(V,N)*N-V), inPSInput.positionWS.xyz);//reflect
    float3 F0=float3(0.04,0.04,0.04);//
    float2 uv=inPSInput.texcoord.xy;
    float3 albedo=AlbedoTexture.Sample(samplerStateLR,uv).rgb*MaterialBaseColorFactor.rgb;//
    float roughness=RoughnessTexture.Sample(samplerStateLR,uv).r*MaterialFactors.y;//
    if(roughness<0.000001){
        roughness=0.01;
    }
    float metallic=MetallicTexture.Sample(samplerStateLR,uv).r*MaterialFactors.x;//
    F0=mix(F0,albedo,metallic);//
    float NDotV=max(0.0f,dot(N,V));
    float rawShadow = SampleSunShadow(inPSInput.positionWS.xyz, shadowPositionDdx, shadowPositionDdy);
    float shadowStrength = saturate(ShadowLightDirection.w);
    float shadowFactor = lerp(1.0f, rawShadow, shadowStrength);
    //diffuse + specular;
    {
        float NDotL=max(0.0f,dot(N,L));
        float HDotV=max(0.0f,dot(H,V));
        if(NDotL>0.0f){
            float3 Ks=F(F0,HDotV);
            float3 Kd=float3(1.0f,1.0f,1.0f)-Ks;
            Kd*=1.0-metallic;
            float D=NDF(N,H,roughness);
            float Gl=Geometry(NDotL,roughness);
            float Gv=Geometry(NDotV,roughness);
            float G=Gl*Gv;
            float3 diffuseColor=Kd*albedo/PI;
            float3 specularColor=(D*Ks*G)/(4*NDotL*NDotV+0.0001);
            finalColor+=(diffuseColor+specularColor)*NDotL*float3(1.0,1.0,1.0)*2.0*shadowFactor;
        }
    }
    finalColor += AccumulatePointLights(inPSInput.positionWS.xyz, N, V, albedo, metallic, roughness, F0, NDotV);
    float ao = AOTexture.Sample(samplerStateLR,uv).r;
    float3 indirectDiffuse = 0.0f;
    //ambient color
    {
        float3 Ks=FresnelRoughness(F0,NDotV,roughness);
        float3 Kd=float3(1.0,1.0,1.0)-Ks;
        Kd*=1.0-metallic;
        float2 envScale = FixtureEnvironmentScale(inPSInput.positionWS.xyz, EnvironmentLightingParams.xy);
        float envDiffuseScale = envScale.x;
        float envSpecularScale = envScale.y;
        float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
        float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
        float3 diffuseLight=DiffuseIrradianceCubeMap.Sample(samplerStateLC,N).rgb;
        float3 ambientDiffuse=Kd*diffuseLight*albedo*envDiffuseScale;

        float2 brdf=BRDFLUT.Sample(samplerStateLC,float2(NDotV,roughness)).rg;
        float3 prefilteredColor=PrefilteredColorCubeMap.SampleLevel(samplerStateLC,R,roughness*4.0).rgb;
        float specularOcclusion = ComputeSpecularOcclusion(ao, NDotV, roughness);
        float3 ambientSpecularColor=prefilteredColor*(F0*brdf.x+brdf.y)*envSpecularScale*
            lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength);

        float ambientProxyWeight = SunAmbientProxyWeight(normalize(inPSInput.normal.xyz), L);
        float ambientShadow = lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * ambientProxyWeight);
        finalColor+=(ambientDiffuse*ao+ambientSpecularColor)*ambientShadow;
        indirectDiffuse = ambientDiffuse * ao * ambientShadow;
    }
    float3 fixtureDiffuse = EvaluateFixtureBounce(inPSInput.positionWS.xyz, N) *
        albedo * (1.0f - metallic) * (0.96f / PI) * saturate(ao);
    finalColor += fixtureDiffuse;
    indirectDiffuse += fixtureDiffuse;
    finalColor = ApplyShadowCascadeDebug(finalColor, inPSInput.positionWS.xyz);
    indirectDiffuse *= ForwardCascadeDebugIndirectScale(ShadowCascadeParams.y, ShadowParams.x);
    return MakeOpaqueSurfaceOutput(float4(finalColor + EmissiveTexture.Sample(samplerStateLR, uv).rgb * MaterialEmissiveFactor.rgb, 1.0f),
        indirectDiffuse, inPSInput.normal.xyz, roughness);
}
