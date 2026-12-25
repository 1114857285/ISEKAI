Texture2D<float4> SceneColor : register(t0);
Texture2D<float> SceneDepth : register(t1);
Texture2D<float> PreviousDepth : register(t2);
#ifdef ISEKAI_DLSS_OBJECTS
Texture2D<float> Slot : register(t3);
struct Reprojection { row_major float4x4 transform; };
StructuredBuffer<Reprojection> Objects : register(t4);
#endif

RWTexture2D<float4> ScalingInput : register(u0);
RWTexture2D<float> HardwareDepth : register(u1);
RWTexture2D<float2> Motion : register(u2);
RWTexture2D<float> Disocclusion : register(u3);

cbuffer Guides : register(b0) {
	row_major float4x4 RasterToCurrent;
	row_major float4x4 RasterToPrevious;
	row_major float4x4 RasterToPreviousSky;
	uint2 InputSize;
	uint Reset;
	uint HistoryValid;
	float2 PreviousJitter;
	float2 PreviousDepthProjection;
};

float PreviousViewDepth(float deviceDepth) {
	return PreviousDepthProjection.y / (deviceDepth - PreviousDepthProjection.x);
}

bool HasPreviousDepth(float2 previousUv, float depth) {
	if (any(previousUv < 0.0) || any(previousUv >= 1.0) || depth < 0.0 || depth > 1.0) return false;
	const int2 first = int2(floor(previousUv * float2(InputSize) - 0.5));
	const int2 maximum = int2(InputSize) - 1;
	const bool sky = depth == 1.0;
	const float expectedZ = PreviousViewDepth(depth);
	const float tolerance = max(0.035, expectedZ * 0.0125);
	// A subpixel reprojected location need not touch exactly the nearest
	// old sample, especially on a sloping surface or thin silhouette.
	[unroll] for (int y = 0; y < 2; ++y) {
		[unroll] for (int x = 0; x < 2; ++x) {
			const float old = PreviousDepth.Load(int3(clamp(first + int2(x, y), 0, maximum), 0));
			if (sky ? old == 1.0 : (old < 1.0 && abs(PreviousViewDepth(old) - expectedZ) <= tolerance)) return true;
		}
	}
	return false;
}

[numthreads(8, 8, 1)]
void main(uint3 threadId : SV_DispatchThreadID) {
	const uint2 pixel = threadId.xy;
	if (any(pixel >= InputSize)) return;

	const float4 color = SceneColor.Load(int3(pixel, 0));
	ScalingInput[pixel] = clamp(color, -65504.0, 65504.0);
	const float depth = SceneDepth.Load(int3(pixel, 0));
	HardwareDepth[pixel] = depth;
	Motion[pixel] = 0.0;
	if (Reset != 0) return;

	// Use jittered depth to reconstruct this sample, then obtain both endpoints
	// in unjittered clip space. Motion points from the current pixel to last frame.
	const float2 uv = (float2(pixel) + 0.5) / float2(InputSize);
	const float4 raster = float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), depth, 1.0);
	const float4 current = mul(raster, RasterToCurrent);
	const bool sky = depth >= 1.0;
	float4 previous = sky ? mul(raster, RasterToPreviousSky) : mul(raster, RasterToPrevious);
#ifdef ISEKAI_DLSS_OBJECTS
	const uint id = (uint)round(Slot.Load(int3(pixel, 0)) * 65535.0);
	[branch] if (id != 0 && !sky) {
		// Zero w rejects history for newly split material, freed/reused
		// slots and short-lived grains which have no persistent transform.
		uint count, stride;
		Objects.GetDimensions(count, stride);
		previous = 0;
		[branch] if (id < count) previous = mul(raster, Objects[id].transform);
	}
#endif
	const bool previousVisible = current.w > 0.00001 && previous.w > 0.00001;
	[branch] if (HistoryValid != 0) {
		bool previousMatch = false;
		if (previousVisible) {
			const float2 previousUv = previous.xy / previous.w * float2(0.5, -0.5) + 0.5 +
				PreviousJitter / float2(InputSize);
			previousMatch = HasPreviousDepth(previousUv, sky ? 1.0 : previous.z / previous.w);
		}
		Disocclusion[pixel] = previousMatch ? 0.0 : 1.0;
	}
	if (!previousVisible) return;
	const float2 velocity = (previous.xy / previous.w - current.xy / current.w) *
		float2(0.5, -0.5) * float2(InputSize);
	if (all(isfinite(velocity))) Motion[pixel] = clamp(velocity, -65504.0, 65504.0);
}
