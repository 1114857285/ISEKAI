// AI_NAV_CROWN_DEFERRED. Deferred opaque lighting for the Crown city,
// following the production project (dx11pbr StaticPbr DeferredGeometry /
// DeferredLighting): the geometry pass stores the surface of the forward
// shader, and one fullscreen pass lights every covered pixel once with the
// same terms as Res/primitive_ps.hlsl main (ISEKAI_CROWN_OPAQUE path).
// Keep CrownGBufferPS / CrownLightingPS in step with that main; the forward
// shader itself is unchanged and still serves the release build.
//
// The layout is leaner than dx11pbr's 40 bytes per pixel: position comes
// from the depth buffer, and both normals are octahedral pairs.
//   t3 RT0 RGBA16F base colour, metallic
//   t4 RT1 RGBA16F shading normal (oct), geometric normal (oct)
//   t5 RT2 RGBA16F sun glints before shadowing, signed roughness
//          (negative on the gilded court; zero means not covered)
//   t6 depth (R24 of the scene depth buffer)
#define ISEKAI_CROWN_OPAQUE 1
#define SHADOW_RECEIVER_GATHER_SOFT 1
float FixturePresentationSuppression(float3 p) { return 0; }
float FixtureVisibility(uint index, float3 p, float3 n, float3 light) { return 1; }
float2 FixtureEnvironmentScale(float3 p, float2 scale) { return max(scale, 0); }
float3 EvaluateFixtureBounce(float3 p, float3 n) { return 0; }
#include "primitive_ps.hlsl"

float2 EncodeCrownNormal(float3 normal) {
	normal /= dot(abs(normal), 1.0f.xxx);
	return normal.z >= 0.0f ? normal.xy : (1.0f - abs(normal.yx)) * SurfaceOctSign(normal.xy);
}
float3 DecodeCrownNormal(float2 oct) {
	float3 normal = float3(oct, 1.0f - abs(oct.x) - abs(oct.y));
	normal.xy += SurfaceOctSign(normal.xy) * min(normal.z, 0.0f);
	return normalize(normal);
}

struct CrownGBuffer {
	float4 baseMetallic : SV_Target0;
	float4 normals : SV_Target1;
	float4 glintRoughness : SV_Target2;
#if defined(CROWN_GBUFFER_OWNERS)
	float4 owner : SV_Target3; // the visible rigid slot, as the forward pass writes it
#endif
};

[earlydepthstencil]
CrownGBuffer CrownGBufferPS(PrimitivePixelInput input) {
	// Same prologue and material as primitive_ps.hlsl main.
	float3 shadowPositionDdx = ddx(input.positionWS);
	float3 shadowPositionDdy = ddy(input.positionWS);
	float metallic = saturate(input.material.x);
	float roughness = clamp(input.material.y, 0.04f, 1.0f);
	float3 normal = SafeNormalize(input.normalWS, float3(0.0f, 1.0f, 0.0f));
	float3 viewDir = SafeNormalize(CameraPosition.xyz - input.positionWS, float3(0.0f, 0.0f, -1.0f));
	float3 lightDir = SafeNormalize(ShadowLightDirection.xyz, float3(0.378f, 0.895f, -0.239f));
	float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	float3 baseColor = input.color.rgb;
	const uint materialFlags = (uint)input.material.w & 512u;
	[branch] if ((materialFlags & 512u) != 0u && input.textureTransform.w < -32.5f) {
		CrownStone(input,shadowPositionDdx,shadowPositionDdy,normal,baseColor,roughness);
	}
	else if ((materialFlags & 512u) != 0u) {
		const float blockMaterialKind = 0.0f;
		baseColor = ApplyBlockSurfaceMaterial(baseColor, input.positionWS, input.localPosition, normal, blockMaterialKind);
		roughness = max(roughness, 0.88f);
	}
	// The glint depends on the shadow only through its last factor,
	// smoothstep(.13,.9,vis), which is one at full light. Evaluate it
	// here and apply that factor after the shadow lookup.
	const bool gilded = (materialFlags & 512u) != 0u && input.textureTransform.w < -32.5f && metallic > .2f;
	float3 glint = 0;
	[branch] if (gilded) {
		const float nDotL = saturate(dot(normal, lightDir));
		glint = CrownGlints(input,normal,halfDir,shadowPositionDdx,shadowPositionDdy,nDotL,1.0f,metallic,baseColor);
	}
	CrownGBuffer output;
	output.baseMetallic = float4(baseColor, metallic);
	output.normals = float4(EncodeCrownNormal(normal),
		EncodeCrownNormal(SafeNormalize(input.normalWS, normal)));
	output.glintRoughness = float4(glint, gilded ? -roughness : roughness);
#if defined(CROWN_GBUFFER_OWNERS)
	output.owner = float4(input.textureUvClampRect.x, 0, 0, 1);
#endif
	return output;
}

cbuffer CrownDeferredConstants : register(b1) {
	float4x4 CrownInverseViewProjection;
	float4 CrownScreen; // width, height, 1/width, 1/height
	float4 CrownViewDepthPlane; // view z as a plane of the world position
};
#define CrownBaseMetallic BaseColorTexture
#define CrownNormals NormalTexture
#define CrownGlintRoughness RoughnessTexture
#define CrownDepth MetallicTexture

float4 CrownLightingVS(uint id : SV_VertexID) : SV_POSITION {
	const float2 uv = float2((id << 1) & 2, id & 2);
	return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// The forward pass takes ddx/ddy of the interpolated position: the step to
// the next pixel along the receiver's own plane. Rebuild exactly that from
// the geometric normal and the neighbouring pixel's eye ray, instead of
// differencing reconstructed positions (dx11pbr DeferredReceiverGradient),
// which has to drop the gradient across silhouettes and at grazing angles.
float3 CrownPlaneStep(float3 p, float3 n, float2 ndc) {
	const float4 farPoint = mul(CrownInverseViewProjection, float4(ndc, 1.0f, 1.0f));
	const float3 ray = farPoint.xyz / farPoint.w - CameraPosition.xyz;
	const float facing = dot(n, ray);
	if (abs(facing) < 1.e-8f) return 0.0f;
	return CameraPosition.xyz + ray * (dot(n, p - CameraPosition.xyz) / facing) - p;
}

float4 CrownLightingPS(float4 screenPosition : SV_POSITION) : SV_Target {
	const int3 texel = int3(int2(screenPosition.xy), 0);
	const float4 glintRoughness = CrownGlintRoughness.Load(texel);
	const bool valid = glintRoughness.w != 0.0f;
	const float depth = CrownDepth.Load(texel).r;
	const float2 ndc = float2(screenPosition.x * CrownScreen.z * 2.0f - 1.0f, 1.0f - screenPosition.y * CrownScreen.w * 2.0f);
	float4 world = mul(CrownInverseViewProjection, float4(ndc, depth, 1.0f));
	const float3 positionWS = world.xyz / world.w;
	if (!valid) discard;

	const float4 baseMetallic = CrownBaseMetallic.Load(texel);
	const float4 normals = CrownNormals.Load(texel);
	const float3 normal = DecodeCrownNormal(normals.xy);
	const float3 geometryNormal = DecodeCrownNormal(normals.zw);
	const float3 baseColor = baseMetallic.rgb;
	const float metallic = baseMetallic.a;
	const float roughness = abs(glintRoughness.w);
	const bool gilded = glintRoughness.w < 0.0f;
	const float3 shadowPositionDdx = CrownPlaneStep(positionWS, geometryNormal, ndc + float2(2.0f * CrownScreen.z, 0.0f));
	const float3 shadowPositionDdy = CrownPlaneStep(positionWS, geometryNormal, ndc - float2(0.0f, 2.0f * CrownScreen.w));

	// Same lighting as primitive_ps.hlsl main for the Crown opaque path.
	const float3 viewDir = SafeNormalize(CameraPosition.xyz - positionWS, float3(0.0f, 0.0f, -1.0f));
	const float3 lightDir = SafeNormalize(ShadowLightDirection.xyz, float3(0.378f, 0.895f, -0.239f));
	const float3 halfDir = SafeNormalize(lightDir + viewDir, lightDir);
	float3 fresnel0 = lerp(float3(0.04f, 0.04f, 0.04f), baseColor, metallic);
	float nDotV = saturate(dot(normal, viewDir));
	float nDotL = saturate(dot(normal, lightDir));
	float hDotV = saturate(dot(halfDir, viewDir));
	float rawShadow = SampleSunShadow(positionWS, shadowPositionDdx, shadowPositionDdy);
	float shadowStrength = saturate(ShadowLightDirection.w);
	float shadowFactor = lerp(1.0f, rawShadow, shadowStrength);

	float3 color = float3(0.0f, 0.0f, 0.0f);
	if (nDotL > 0.0f) {
		float3 ks = FresnelSchlick(fresnel0, hDotV);
		float3 kd = (float3(1.0f, 1.0f, 1.0f) - ks) * (1.0f - metallic);
		float distribution = NormalDistributionGGX(normal, halfDir, roughness);
		float geometry = GeometrySchlickGGX(nDotL, roughness) * GeometrySchlickGGX(nDotV, roughness);
		float3 diffuseColor = kd * baseColor / PI;
		float3 specularColor = (distribution * geometry * ks) / max(4.0f * nDotL * nDotV, 0.0001f);
		color += (diffuseColor + specularColor) * nDotL * 2.0f * shadowFactor * (1.0-FixturePresentationSuppression(positionWS));
	}
	color += AccumulatePointLights(positionWS, normal, viewDir, baseColor, metallic, roughness, fresnel0, nDotV);

	float3 ambientKs = FresnelRoughness(fresnel0, nDotV, roughness);
	float3 ambientKd = (float3(1.0f, 1.0f, 1.0f) - ambientKs) * (1.0f - metallic);
	float2 envScale = FixtureEnvironmentScale(positionWS, EnvironmentLightingParams.xy);
	float envDiffuseScale = envScale.x;
	float envSpecularScale = envScale.y;
	float envSpecularOcclusionStrength = saturate(EnvironmentLightingParams.z);
	float envShadowOcclusionStrength = saturate(EnvironmentLightingParams.w);
	const float ao = 1.0f;
	float3 diffuseLight = DiffuseIrradianceCubeMap.Sample(BaseColorSampler, normal).rgb;
	float3 ambientDiffuse = ambientKd * diffuseLight * baseColor * envDiffuseScale * ao;
	float2 brdf = BRDFLUT.Sample(BaseColorSampler, float2(nDotV, roughness)).rg;
	float3 reflectDir = BoxProjectReflectionDir(SafeNormalize(reflect(-viewDir, normal), normal), positionWS);
	float3 prefilteredColor = PrefilteredColorCubeMap.SampleLevel(BaseColorSampler, reflectDir, roughness * 4.0f).rgb;
	[branch] if (gilded) {
		float gild=smoothstep(.22f,.63f,metallic)*smoothstep(.05f,.27f,baseColor.g-baseColor.b);
		float irradiance=dot(prefilteredColor,float3(.2126f,.7152f,.0722f));
		prefilteredColor=lerp(prefilteredColor,float3(1.15f,.96f,.75f)*irradiance,gild*.81f);
		color+=glintRoughness.rgb*smoothstep(.13,.9,shadowFactor);
	}
	float specularOcclusion = ComputeSpecularOcclusion(ao, nDotV, roughness);
	float3 ambientSpecular = prefilteredColor * (fresnel0 * brdf.x + brdf.y) * envSpecularScale *
		lerp(1.0f, specularOcclusion, envSpecularOcclusionStrength);
	float ambientProxyWeight = SunAmbientProxyWeight(geometryNormal, lightDir);
	float ambientShadow = lerp(1.0f, max(0.30f, shadowFactor), shadowStrength * envShadowOcclusionStrength * ambientProxyWeight);
	color += (ambientDiffuse + ambientSpecular) * ambientShadow;
	color += EvaluateFixtureBounce(positionWS, normal) * baseColor * (1.0f - metallic) * (0.96f / PI) * ao;
	color = ApplyShadowCascadeDebug(color, positionWS);
	return float4(color, 1.0f);
}
