/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
cbuffer GenerateMipConstants : register(b0)
{
	uint2 SrcSize;
	uint2 DstSize;
	uint Mode;
	uint3 Padding;
};

Texture2D<float4> SrcMip : register(t0);
RWTexture2D<float4> DstMip : register(u0);

float SrgbToLinear(float value)
{
	return pow(saturate(value), 2.2f);
}

float LinearToSrgb(float value)
{
	return pow(saturate(value), 1.0f / 2.2f);
}

float4 LoadClamped(uint2 texel)
{
	uint2 clampedTexel = min(texel, SrcSize - uint2(1u, 1u));
	return SrcMip.Load(int3(clampedTexel, 0));
}

float4 AverageLinear(float4 s0, float4 s1, float4 s2, float4 s3)
{
	return (s0 + s1 + s2 + s3) * 0.25f;
}

float4 AverageSrgbColor(float4 s0, float4 s1, float4 s2, float4 s3)
{
	float3 linearRgb =
		float3(SrgbToLinear(s0.r), SrgbToLinear(s0.g), SrgbToLinear(s0.b)) +
		float3(SrgbToLinear(s1.r), SrgbToLinear(s1.g), SrgbToLinear(s1.b)) +
		float3(SrgbToLinear(s2.r), SrgbToLinear(s2.g), SrgbToLinear(s2.b)) +
		float3(SrgbToLinear(s3.r), SrgbToLinear(s3.g), SrgbToLinear(s3.b));
	linearRgb *= 0.25f;

	float4 result;
	result.rgb = float3(LinearToSrgb(linearRgb.r), LinearToSrgb(linearRgb.g), LinearToSrgb(linearRgb.b));
	result.a = (s0.a + s1.a + s2.a + s3.a) * 0.25f;
	return result;
}

float4 AverageNormal(float4 s0, float4 s1, float4 s2, float4 s3)
{
	float3 n =
		(s0.rgb * 2.0f - 1.0f) +
		(s1.rgb * 2.0f - 1.0f) +
		(s2.rgb * 2.0f - 1.0f) +
		(s3.rgb * 2.0f - 1.0f);
	n = dot(n, n) > 1e-6f ? normalize(n) : float3(0.0f, 0.0f, 1.0f);

	float4 result;
	result.rgb = n * 0.5f + 0.5f;
	result.a = (s0.a + s1.a + s2.a + s3.a) * 0.25f;
	return result;
}

[numthreads(8, 8, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
	uint2 dstTexel = dispatchThreadId.xy;
	if (dstTexel.x >= DstSize.x || dstTexel.y >= DstSize.y)
	{
		return;
	}

	uint2 srcTexel = dstTexel * 2u;
	float4 s0 = LoadClamped(srcTexel + uint2(0u, 0u));
	float4 s1 = LoadClamped(srcTexel + uint2(1u, 0u));
	float4 s2 = LoadClamped(srcTexel + uint2(0u, 1u));
	float4 s3 = LoadClamped(srcTexel + uint2(1u, 1u));

	float4 result = AverageLinear(s0, s1, s2, s3);
	if (Mode == 1u)
	{
		result = AverageSrgbColor(s0, s1, s2, s3);
	}
	else if (Mode == 2u)
	{
		result = AverageNormal(s0, s1, s2, s3);
	}

	DstMip[dstTexel] = saturate(result);
}
