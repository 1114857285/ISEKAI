/*
Interview Review Notes / 面接レビュー注釈
JP: VFX shader は面接デモの見た目と AI VFX evidence の中心です。
EN: VFX shader is central to interview visuals and AI VFX evidence.
Focus: VFX/effects shader.
*/
struct EffectsInstance {
	float3 origin : POSITION;
	float3 axisRight : NORMAL0;
	float3 axisUp : NORMAL1;
	float3 axisForward : NORMAL2;
	float4 drawParams : TEXCOORD0;
	float4 color : COLOR0;
	float4 colorEnd : COLOR1;
	float4 params : TEXCOORD1;
	float4 params2 : TEXCOORD2;
	float4 params3 : TEXCOORD3;
	float4 params4 : TEXCOORD4;
	float4 params5 : TEXCOORD5;
	float4 params6 : TEXCOORD7;
};

struct EffectsVertexOutput {
	float4 position : SV_POSITION;
	float2 uv : TEXCOORD0;
	float4 color : COLOR;
	float4 params : TEXCOORD1;
	float4 params2 : TEXCOORD2;
	float4 params3 : TEXCOORD3;
	float4 params4 : TEXCOORD4;
	float4 params5 : TEXCOORD5;
	float4 params6 : TEXCOORD6;
	float shapeU : TEXCOORD7;
};

cbuffer EffectsConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 ViewportParams;
};

static const uint kQuadCorners[6] = { 0, 1, 2, 0, 2, 3 };
static const float2 kQuadSigns[4] = {
	float2(-1.0f, -1.0f),
	float2(-1.0f, 1.0f),
	float2(1.0f, 1.0f),
	float2(1.0f, -1.0f)
};
static const float2 kQuadUvs[4] = {
	float2(0.0f, 1.0f),
	float2(0.0f, 0.0f),
	float2(1.0f, 0.0f),
	float2(1.0f, 1.0f)
};
static const uint kCubeCorners[36] = {
	2, 6, 7, 2, 7, 3,
	0, 1, 5, 0, 5, 4,
	1, 3, 7, 1, 7, 5,
	0, 4, 6, 0, 6, 2,
	4, 5, 7, 4, 7, 6,
	0, 2, 3, 0, 3, 1
};
static const float kCubeFaceShade[6] = { 1.08f, 0.46f, 0.82f, 0.62f, 0.92f, 0.70f };

EffectsVertexOutput main(EffectsInstance input, uint vertexId : SV_VertexID) {
	EffectsVertexOutput output;
	float3 worldPosition = input.origin;
	float2 uv = float2(0.5f, 0.5f);
	float4 vertexColor = input.color;
	uint geometryKind = (uint)round(input.drawParams.x);
	if (geometryKind == 2u) {
		uint localVertex = min(vertexId, 35u);
		uint corner = kCubeCorners[localVertex];
		float3 local = float3(
			(corner & 4u) != 0u ? 1.0f : -1.0f,
			(corner & 2u) != 0u ? 1.0f : -1.0f,
			(corner & 1u) != 0u ? 1.0f : -1.0f);
		worldPosition += input.axisRight * local.x + input.axisUp * local.y + input.axisForward * local.z;
		uint triangleCorner = localVertex % 3u;
		uv = triangleCorner == 0u ? float2(0.50f, 0.02f) :
			(triangleCorner == 1u ? float2(0.04f, 0.92f) : float2(0.96f, 0.92f));
		vertexColor.rgb *= kCubeFaceShade[min(localVertex / 6u, 5u)];
	}
	else {
		uint corner = kQuadCorners[min(vertexId, 5u)];
		float2 signValue = kQuadSigns[corner];
		uv = kQuadUvs[corner];
		if (geometryKind == 1u) {
			bool endPoint = signValue.x > 0.0f;
			float3 endpoint = endPoint ? input.axisForward : input.origin;
			float width = endPoint ? input.drawParams.z : input.drawParams.y;
			worldPosition = endpoint + input.axisRight * (signValue.y * width);
			uv.x = endPoint ? input.axisUp.y : input.axisUp.x;
			vertexColor = endPoint ? input.colorEnd : input.color;
		}
		else {
			worldPosition += input.axisRight * signValue.x + input.axisUp * signValue.y;
		}
	}
	float4 viewPosition = mul(ViewMatrix, float4(worldPosition, 1.0f));
	output.position = mul(ProjectionMatrix, viewPosition);
	// Geometry taper is defined over the entire linked strip. Tiling changes only
	// the material coordinate, never how much of the strip survives the shader.
	output.shapeU = uv.x;
	if (geometryKind == 1u) {
		uv.x *= input.drawParams.w;
	}
	output.uv = uv;
	output.color = vertexColor;
	output.params = input.params;
	output.params2 = input.params2;
	output.params3 = input.params3;
	output.params4 = input.params4;
	output.params5 = input.params5;
	output.params6 = input.params6;
	return output;
}
