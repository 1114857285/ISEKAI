Texture2D SceneDepth : register(t0);
SamplerState PointClamp : register(s0);

cbuffer SurfaceMarkFrameConstants : register(b0) {
	float4x4 ViewProjection;
	float4x4 InvProjection;
	float4x4 InvView;
	float4 ScreenParams;
};

struct SurfaceMarkPixelInput {
	float4 position : SV_POSITION;
	nointerpolation float4 centerRadius : TEXCOORD0;
	nointerpolation float4 colorOpacity : COLOR0;
	nointerpolation float4 params : TEXCOORD1;
	nointerpolation float4 shape : TEXCOORD2;
};

float Hash21(float2 value) {
	float3 p = frac(float3(value.xyx) * float3(0.1031f, 0.1030f, 0.0973f));
	p += dot(p, p.yzx + 33.33f);
	return frac((p.x + p.y) * p.z);
}

float ValueNoise(float2 value) {
	float2 cell = floor(value);
	float2 f = frac(value);
	f = f * f * (3.0f - 2.0f * f);
	float a = Hash21(cell);
	float b = Hash21(cell + float2(1.0f, 0.0f));
	float c = Hash21(cell + float2(0.0f, 1.0f));
	float d = Hash21(cell + float2(1.0f, 1.0f));
	return lerp(lerp(a, b, f.x), lerp(c, d, f.x), f.y);
}

float3 ReconstructWorldPosition(float2 uv, float depth) {
	float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
	// Constants follow the same DirectXMath/HLSL transpose convention as the
	// Primitive renderer. Matrix * column vector is required in both inverse steps.
	float4 view = mul(InvProjection, float4(ndc, depth, 1.0f));
	view.xyz /= max(abs(view.w), 0.00001f);
	return mul(InvView, float4(view.xyz, 1.0f)).xyz;
}

float BloodMask(float2 local, float seed) {
	float2 stretched = float2(local.x * 0.92f, local.y * 1.10f);
	float noise = ValueNoise(stretched * 7.0f + seed * 31.0f);
	float central = 1.0f - smoothstep(0.52f + noise * 0.15f, 0.96f, length(stretched));
	float2 dropA = float2(Hash21(float2(seed, 1.3f)), Hash21(float2(seed, 5.7f))) * 1.4f - 0.7f;
	float2 dropB = float2(Hash21(float2(seed, 9.1f)), Hash21(float2(seed, 13.7f))) * 1.6f - 0.8f;
	float droplets = max(
		1.0f - smoothstep(0.10f, 0.18f, length(local - dropA)),
		1.0f - smoothstep(0.07f, 0.14f, length(local - dropB)));
	float smear = (1.0f - smoothstep(0.10f, 0.28f, abs(local.x + sin(local.y * 7.0f + seed * 17.0f) * 0.08f))) *
		saturate(0.82f - abs(local.y + 0.28f));
	return saturate(max(central, max(droplets, smear * 0.54f)));
}

float ScorchMask(float2 local, float seed, float arcane) {
	float radius = length(local);
	float noise = ValueNoise(local * 8.5f + seed * 43.0f);
	float charredBody = 1.0f - smoothstep(0.56f + noise * 0.20f, 1.02f, radius);
	float angle = atan2(local.y, local.x);
	float spokeFrequency = lerp(6.0f, 9.0f, arcane);
	float spokes = pow(saturate(1.0f - abs(sin(angle * spokeFrequency + seed * 29.0f))), 10.0f);
	float cracks = spokes * smoothstep(0.20f, 0.45f, radius) * (1.0f - smoothstep(0.70f, 1.05f, radius));
	float branching = arcane * pow(saturate(1.0f - abs(sin(angle * 3.0f + radius * 22.0f + seed * 41.0f))), 12.0f);
	return saturate(max(charredBody * (0.68f + noise * 0.32f), max(cracks * 0.72f, branching * 0.50f)));
}

float4 main(SurfaceMarkPixelInput input) : SV_TARGET {
	float2 uv = input.position.xy * ScreenParams.zw;
	float depth = SceneDepth.SampleLevel(PointClamp, uv, 0.0f).r;
	if (depth >= 0.99999f) {
		discard;
	}
	float3 worldPosition = ReconstructWorldPosition(uv, depth);
	uint kind = (uint)(input.params.y + 0.5f);
	float receiverHeight = worldPosition.y - input.centerRadius.y;
	float requestedHalfHeight = max(input.params.w * 0.5f, 0.06f);
	float receiverHalfHeight = min(requestedHalfHeight, kind == 0u ? 0.12f : 0.18f);
	// A shallow world-height slab is the receiver classification. Horizontal
	// corpse surfaces used to pass the normal test, but sit above this ground band.
	float absReceiverHeight = abs(receiverHeight);
	if (absReceiverHeight > receiverHalfHeight) {
		discard;
	}
	// Do not derive a receiver normal with ddx/ddy here. At a corpse silhouette a
	// 2x2 derivative quad contains both corpse and ground depths, which incorrectly
	// rejects the neighbouring ground pixels and exposes a bright ground halo.
	// Dynamic actors are rejected by stencil bit 0 before this shader; the shallow
	// current-pixel height band classifies the remaining ground receiver without
	// depending on any neighbouring surface.
	float heightFade = 1.0f - smoothstep(receiverHalfHeight * 0.68f, receiverHalfHeight, absReceiverHeight);
	float2 delta = worldPosition.xz - input.centerRadius.xz;
	float rotation = -input.params.x;
	float cs = cos(rotation);
	float sn = sin(rotation);
	float2 local = float2(delta.x * cs - delta.y * sn, delta.x * sn + delta.y * cs) /
		max(input.centerRadius.w, 0.01f);
	if (max(abs(local.x), abs(local.y)) > 1.05f) {
		discard;
	}

	float seed = input.params.z;
	float mask = kind == 0u ? BloodMask(local, seed) : ScorchMask(local, seed, kind == 2u ? 1.0f : 0.0f);
	if (mask <= 0.01f) {
		discard;
	}

	float3 color = input.colorOpacity.rgb;
	if (kind == 3u) {
		float hotCore = saturate(1.0f - length(local) * 2.6f) * saturate(0.30f - input.shape.y) * 0.24f;
		color += float3(0.55f, 0.09f, 0.005f) * hotCore;
	}
	float alpha = saturate(input.colorOpacity.a * mask * heightFade);
	if (alpha <= 0.003f) {
		discard;
	}
	return float4(color, alpha);
}
