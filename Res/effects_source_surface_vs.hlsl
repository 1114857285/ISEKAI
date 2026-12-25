cbuffer Frame : register(b0) { float4x4 Projection; float4x4 View; float4 Viewport; };
struct Input {
	float3 local : POSITION0; float2 uv : TEXCOORD0;
	float3 origin : POSITION1;
	float3 right : NORMAL0; float3 up : NORMAL1; float3 forward : NORMAL2;
	float4 color : COLOR0; float4 material : TEXCOORD1;
};
struct Output {
	float4 position : SV_POSITION; float2 uv : TEXCOORD0; float3 world : TEXCOORD1;
	nointerpolation float4 color : COLOR0; nointerpolation float4 material : TEXCOORD2;
};
Output main(Input p) {
	Output o;
	o.world = p.origin + p.right*p.local.x + p.up*p.local.y + p.forward*p.local.z;
	o.position = mul(Projection, mul(View, float4(o.world, 1)));
	o.color = p.color; o.uv = p.uv; o.material = p.material;
	return o;
}
