Texture2D<float4> ScalingInput : register(t0);
Texture2D<float> Disocclusion : register(t1);
Texture2D<float4> Reconstructed : register(t2);
RWTexture2D<float4> Composited : register(u0);

cbuffer CompositeExtent : register(b0) {
	uint2 InputSize;
	uint2 OutputSize;
	float2 CurrentJitter;
	float2 Padding;
};

float4 SampleCurrent(float2 texel) {
	const int2 first = int2(floor(texel));
	const float2 weight = frac(texel);
	const int2 maximum = int2(InputSize) - 1;
	const float4 a = ScalingInput.Load(int3(clamp(first, 0, maximum), 0));
	const float4 b = ScalingInput.Load(int3(clamp(first + int2(1, 0), 0, maximum), 0));
	const float4 c = ScalingInput.Load(int3(clamp(first + int2(0, 1), 0, maximum), 0));
	const float4 d = ScalingInput.Load(int3(clamp(first + int2(1, 1), 0, maximum), 0));
	return lerp(lerp(a, b, weight.x), lerp(c, d, weight.x), weight.y);
}

[numthreads(8, 8, 1)]
void main(uint3 threadId : SV_DispatchThreadID) {
	const uint2 pixel = threadId.xy;
	if (any(pixel >= OutputSize)) return;
	const float2 source = (float2(pixel) + 0.5) / float2(OutputSize) * float2(InputSize) + CurrentJitter;
	const int2 nearest = clamp(int2(floor(source)), 0, int2(InputSize) - 1);
	[branch] if (Disocclusion.Load(int3(nearest, 0)) > 0.5) {
		Composited[pixel] = SampleCurrent(source - 0.5);
	} else {
		Composited[pixel] = Reconstructed.Load(int3(pixel, 0));
	}
}
