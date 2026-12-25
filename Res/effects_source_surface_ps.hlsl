Texture2D<float> SceneDepth : register(t61);
Texture2D Surface : register(t65);
SamplerState SurfaceSampler : register(s1);
cbuffer Frame : register(b0) { float4x4 Projection; float4x4 View; float4 Viewport; };
struct Input {
	float4 position : SV_POSITION; float2 uv : TEXCOORD0; float3 world : TEXCOORD1;
	nointerpolation float4 color : COLOR0; nointerpolation float4 material : TEXCOORD2;
};
float4 main(Input p, bool front : SV_IsFrontFace) : SV_TARGET {
	if (Viewport.x > 0 && Viewport.y > 0) {
		int2 pixel = clamp(int2(p.position.xy), int2(0,0), int2(Viewport.xy)-1);
		clip(SceneDepth.Load(int3(pixel,0)) + 0.00008 - p.position.z);
	}
	if (!front && p.material.w < 0.5) discard;
	if (p.material.y > 1.5) {
		// A clear centre keeps allies and targets visible; bright physical edges
		// show the actual finite arrow-intercept region without an opaque wall.
		float2 e = min(p.uv, 1.0 - p.uv);
		float edge = min(e.x, e.y);
		float aa = max(fwidth(edge), 0.001);
		float rim = 1.0 - smoothstep(0.009, 0.013 + aa, edge);
		float inset = 1.0 - smoothstep(0.0015, 0.0035 + aa, abs(edge - 0.033));
		float2 panel = abs(float2(frac(p.uv.x * 4.0) - 0.5, p.uv.y - 0.5));
		float etching = 1.0 - smoothstep(0.005, 0.009 + aa, abs(panel.x + panel.y * 1.3 - 0.25));
		float alpha = p.color.a * saturate(0.075 + 0.79 * rim + 0.26 * inset + 0.16 * etching);
		return float4(p.color.rgb * (0.55 + 1.7 * rim + 0.28 * inset), alpha);
	}
	if (p.material.y > 0.5) {
		// ONLY the explicitly-labeled geometry diagnostic, not an electric material.
		float3 n = normalize(cross(ddx(p.world), ddy(p.world)));
		float shade = 0.22 + 0.48 * abs(dot(n, normalize(float3(-0.4, 0.7, 0.3))));
		return float4(shade.xxx, 1);
	}
	float4 tex = Surface.Sample(SurfaceSampler, p.uv);
	// Local PNG stores sRGB color with linear alpha. SRV uses UNORM (not sRGB).
	float3 c = lerp(tex.rgb/12.92, pow(abs((tex.rgb+0.055)/1.055), 2.4), step(0.04045, tex.rgb)) * p.color.rgb;
	float alpha = tex.a * p.color.a;
	if (p.material.x >= 0) { clip(alpha - p.material.x); alpha = 1; }
	if (p.material.z > 0.5) alpha = 1;
	return float4(c, alpha);
}
