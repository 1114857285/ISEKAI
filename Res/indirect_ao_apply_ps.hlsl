Texture2D<float4> ActualDiffuseIndirect : register(t0);
Texture2D<float> ValidBlurredAO : register(t1);
SamplerState LinearClampSampler : register(s0);
cbuffer IndirectAoParams : register(b0) {
	float Intensity;
	float MinimumAO;
};
struct IndirectAoPixelInput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};
float4 main(IndirectAoPixelInput input) : SV_Target0 {
	float ao = max(saturate(ValidBlurredAO.SampleLevel(LinearClampSampler, input.uv, 0.0f)), saturate(MinimumAO));
	float visibility = saturate(lerp(1.0f, ao, saturate(Intensity)));
	// Pixel-exact I avoids bilinear mixing across foreground/background edges.
	float3 indirect = ActualDiffuseIndirect.Load(int3(int2(input.position.xy), 0)).rgb;
	// REV_SUBTRACT blending computes destination - source = C-I+I*AO.
	// HDR is never bound as an SRV here; alpha is preserved by the RGB write mask.
	return float4(indirect * (1.0f - visibility), 0.0f);
}
