#include "primitive_fur_common.hlsli"

// Exact output signature of primitive_instanced_vs.hlsl. In this PSO the
// material texture slots carry fur length/density/profile/LOD and cube size.
struct FurVertex {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float3 localPosition : TEXCOORD2;
	float4 material : TEXCOORD3;
	float4 furParameters : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 dimensionsSeed : TEXCOORD6;
	float4 surfaceStain : TEXCOORD7;
	float4 color : COLOR0;
};

cbuffer FurFrameConstants : register(b0) {
	// The CPU writes raw DirectX rows, read here as HLSL column-major matrices.
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
};

FurPixelInput FurVertexAt(FurVertex vertex, float3 normal, float3 groom,
	float2 maskUV, float height, bool fin, bool frontFace) {
	FurPixelInput result;
	float extent = vertex.furParameters.x;
	// Root lift is shallow. Higher layers turn progressively along the coat,
	// so motion follows the part's animated axes instead of world down.
	float lift = (fin ? 0.43 : 0.62) * height;
	float lean = (0.13 + 0.53 * height) * height;
	result.positionWS = vertex.positionWS + extent * (normal * lift + groom * lean);
	result.position = mul(ProjectionMatrix, mul(ViewMatrix, float4(result.positionWS, 1.0)));
	result.normalWS = vertex.normalWS;
	result.rootLocal = vertex.localPosition;
	result.maskCoordinates = float3(maskUV, fin ? -(1.0 + height) : height);
	result.profile = float4(vertex.furParameters.yz, frontFace ? 1.0 : 0.0, vertex.material.w);
	result.stain = vertex.surfaceStain;
	result.color = float4(vertex.color.rgb, vertex.material.y);
	return result;
}

float2 ShellRootUV(float3 p, uint faceAxis, float seed) {
	float2 uv = faceAxis == 0u ? p.zy : (faceAxis == 1u ? p.xz : p.xy);
	return uv + float2(seed * 0.0327, seed * 0.0541);
}

float3 FurGroomDirection(FurVertex a, FurVertex b, FurVertex c, uint faceAxis) {
	// Resolve one local tangent of the current posed face from its own two
	// edges. Both triangles of a quad recover the same direction under scale.
	// Side coats sweep down local -Y; top and bottom sweep back along -Z.
	uint along = faceAxis == 1u ? 2u : 1u;
	uint across = faceAxis == 0u ? 2u : 0u;
	float3 localB = b.localPosition - a.localPosition;
	float3 localC = c.localPosition - a.localPosition;
	float3 worldB = b.positionWS - a.positionWS;
	float3 worldC = c.positionWS - a.positionWS;
	float determinant = localB[along] * localC[across] - localC[along] * localB[across];
	return -normalize((worldB * localC[across] - worldC * localB[across]) * determinant);
}

// A cube triangle has two exterior edges and one triangulation diagonal.
// The bound also allows all three loop iterations to emit without relying on
// compiler knowledge of the cube topology: 8*3 shell + 3*4 fin vertices.
[maxvertexcount(36)]
void main(triangle FurVertex input[3], inout TriangleStream<FurPixelInput> stream) {
	float3 faceNormal = normalize(input[0].normalWS);
	float3 midpoint = (input[0].positionWS + input[1].positionWS + input[2].positionWS) / 3.0;
	if (dot(faceNormal, CameraPosition.xyz - midpoint) <= 0.0) return;

	float3 varyingAxes = abs(input[1].localPosition - input[0].localPosition) +
		abs(input[2].localPosition - input[0].localPosition);
	uint faceAxis = varyingAxes.x < 0.5 ? 0u : (varyingAxes.y < 0.5 ? 1u : 2u);
	float3 groom = FurGroomDirection(input[0], input[1], input[2], faceAxis);
	bool frontFace = faceAxis == 2u && input[0].localPosition.z > 0.0;
	float3 dimensions = input[0].dimensionsSeed.xyz;
	float seed = input[0].dimensionsSeed.w;
	uint layers = min(8u, (uint)input[0].furParameters.w);
	if (layers == 0u) return;
	if (!frontFace || input[0].furParameters.z < 1.5) {
		[loop] for (uint layer = 1u; layer <= layers; ++layer) {
			float height = (float)layer / (float)layers;
			[unroll] for (uint v = 0u; v < 3u; ++v) {
				float2 uv = ShellRootUV(input[v].localPosition * dimensions, faceAxis, seed);
				stream.Append(FurVertexAt(input[v], faceNormal, groom, uv, height, false, frontFace));
			}
			stream.RestartStrip();
		}
	}
	if (layers < 5u) return;

	[unroll] for (uint i = 0u; i < 3u; ++i) {
		uint j = (i + 1u) % 3u;
		uint k = (i + 2u) % 3u;
		float3 localDelta = input[j].localPosition - input[i].localPosition;
		if (dot(abs(localDelta), float3(1.0, 1.0, 1.0)) > 1.001) continue;
		float3 edge = input[j].positionWS - input[i].positionWS;
		float3 otherNormal = normalize(cross(edge, faceNormal));
		if (dot(otherNormal, input[k].positionWS - input[i].positionWS) > 0.0) otherNormal = -otherNormal;
		float3 eye = CameraPosition.xyz - (input[i].positionWS + input[j].positionWS) * 0.5;
		// The facing side owns the fin. This suppresses duplicates and internal
		// face diagonals without a second mesh or triangle-adjacency index buffer.
		if (dot(otherNormal, eye) > 0.0) continue;
		bool edgeOnFront = frontFace || (input[i].localPosition.z > 0.499 && input[j].localPosition.z > 0.499);
		if (edgeOnFront && input[0].furParameters.z >= 1.5) continue;
		float3 growthNormal = normalize(faceNormal + otherNormal);
		float3 finGroom = normalize(groom - growthNormal * dot(growthNormal, groom));
		float2 uv0 = float2(dot(input[i].localPosition * dimensions, abs(localDelta)) + seed * 0.0617, 0.0);
		float2 uv1 = float2(dot(input[j].localPosition * dimensions, abs(localDelta)) + seed * 0.0617, 0.0);
		stream.Append(FurVertexAt(input[i], growthNormal, finGroom, uv0, 0.045, true, edgeOnFront));
		stream.Append(FurVertexAt(input[j], growthNormal, finGroom, uv1, 0.045, true, edgeOnFront));
		stream.Append(FurVertexAt(input[i], growthNormal, finGroom, uv0, 0.80, true, edgeOnFront));
		stream.Append(FurVertexAt(input[j], growthNormal, finGroom, uv1, 0.80, true, edgeOnFront));
		stream.RestartStrip();
	}
}
