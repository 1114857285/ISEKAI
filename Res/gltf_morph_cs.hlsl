/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct SkinnedVertex
{
	float4 position;
	float4 texcoord;
	float4 normal;
	float4 tangent;
	float4 bone;
	float4 weights;
};

struct MorphDelta
{
	float4 positionDelta;
	float4 normalDelta;
};

cbuffer MorphConstants : register(b0)
{
	uint VertexCount;
	uint TargetCount;
	uint Reserved0;
	uint Reserved1;
	float MorphWeights[64];
};

StructuredBuffer<SkinnedVertex> BaseVertices : register(t0);
StructuredBuffer<MorphDelta> MorphDeltas : register(t1);
RWStructuredBuffer<SkinnedVertex> OutVertices : register(u0);

float3 SafeNormalize(float3 value, float3 fallback)
{
	const float lenSq = dot(value, value);
	return lenSq <= 0.00000001f ? fallback : value * rsqrt(lenSq);
}

[numthreads(128, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
	const uint vertexIndex = dispatchThreadId.x;
	if (vertexIndex >= VertexCount)
	{
		return;
	}

	SkinnedVertex vertex = BaseVertices[vertexIndex];
	float3 position = vertex.position.xyz;
	float3 normal = vertex.normal.xyz;
	const float3 baseNormal = SafeNormalize(normal, float3(0.0f, 1.0f, 0.0f));

	const uint targetCount = min(TargetCount, 64u);
	for (uint targetIndex = 0; targetIndex < targetCount; ++targetIndex)
	{
		const float weight = MorphWeights[targetIndex];
		if (abs(weight) <= 0.000001f)
		{
			continue;
		}
		const MorphDelta delta = MorphDeltas[targetIndex * VertexCount + vertexIndex];
		position += delta.positionDelta.xyz * weight;
		normal += delta.normalDelta.xyz * weight;
	}

	normal = SafeNormalize(normal, baseNormal);
	float3 tangent = vertex.tangent.xyz;
	tangent -= normal * dot(normal, tangent);
	tangent = SafeNormalize(tangent, vertex.tangent.xyz);

	vertex.position = float4(position, 1.0f);
	vertex.normal = float4(normal, 0.0f);
	vertex.tangent = float4(tangent, vertex.tangent.w);
	OutVertices[vertexIndex] = vertex;
}
