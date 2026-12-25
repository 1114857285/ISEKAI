Texture2D<float> SceneDepth : register(t0);

cbuffer AerialPerspectiveConstants : register(b0) {
	row_major float4x4 InverseViewProjection;
	float4 CameraAndBaseHeight;
	float4 SunDirectionAndStrength;
};

static const float MinDensityExponent = -9.0;
static const float MaxDensityExponent = 1.5;

float DensityIntegral(float exponent) {
	return exp(clamp(exponent, MinDensityExponent, MaxDensityExponent))
		+ exp(MinDensityExponent) * min(exponent - MinDensityExponent, 0.0)
		+ exp(MaxDensityExponent) * max(exponent - MaxDensityExponent, 0.0);
}

float4 main(float4 pixel : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
	const float4 identity = float4(0.0, 0.0, 0.0, 1.0);
	const float depth = SceneDepth.Load(int3(int2(pixel.xy), 0));
	// The ordinary D3D depth buffer clears to 1. The existing HDRI owns sky pixels.
	if (depth >= 1.0) return identity;
	const float4 world = mul(float4(uv * float2(2.0, -2.0) + float2(-1.0, 1.0), depth, 1.0), InverseViewProjection);
	if (abs(world.w) <= 1e-6) return identity;
	const float3 surface = world.xyz / world.w;
	const float3 camera = CameraAndBaseHeight.xyz;
	const float3 ray = surface - camera;
	const float distanceMeters = length(ray);
	// Protect close-range player and attack readability before adding aerial depth.
	// Isekai uses larger overview distances inside each town. Preserve nearby
	// landmarks and reserve the strongest aerial separation for the valley rim.
	const float startMeters = 16.0;
	if (distanceMeters <= startMeters) return identity;
	const float3 direction = ray / distanceMeters;
	const float endMeters = min(distanceMeters, 180.0);
	const float baseHeight = CameraAndBaseHeight.w;
	const float scaleHeight = 23.0;
	const float startExponent = (baseHeight - (camera.y + direction.y * startMeters)) / scaleHeight;
	const float endExponent = (baseHeight - (camera.y + direction.y * endMeters)) / scaleHeight;
	const float difference = endExponent - startExponent;
	// Analytic integral of exponential density along a ray, with its horizontal limit.
	const float meanDensity = abs(difference) < 0.02
		? exp(clamp(0.5 * (startExponent + endExponent), MinDensityExponent, MaxDensityExponent))
		: (DensityIntegral(endExponent) - DensityIntegral(startExponent)) / difference;
	const float extinctionPerMeter = 0.0035;
	const float nearFade = smoothstep(startMeters, 42.0, distanceMeters);
	const float opticalDepth = extinctionPerMeter * meanDensity * (endMeters - startMeters) * nearFade;
	const float transmittance = exp(-min(opticalDepth, 2.0));

	const float3 sunDirection = SunDirectionAndStrength.xyz;
	const float towardsSun = saturate(dot(direction, sunDirection * rsqrt(max(dot(sunDirection, sunDirection), 1e-6))));
	const float solarScattering = towardsSun * towardsSun * towardsSun * saturate(SunDirectionAndStrength.w);
	const float3 fogRadiance = float3(0.37, 0.44, 0.53) + solarScattering * float3(0.27, 0.18, 0.095);
	// The blend state computes C_opaque * T + L * (1-T), preserving HDR alpha.
	return float4(fogRadiance * (1.0 - transmittance), transmittance);
}
