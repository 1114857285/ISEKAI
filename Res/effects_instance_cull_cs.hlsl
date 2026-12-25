/*
GPU-driven VFX visibility compaction.
CPU submits one authored instance per particle. This pass performs frustum
culling, compacts all four blend/geometry groups, and writes DrawInstanced
arguments consumed by ExecuteIndirect.
*/
struct EffectInstance {
	float3 origin;
	float3 axisRight;
	float3 axisUp;
	float3 axisForward;
	float4 drawParams;
	float4 color;
	float4 colorEnd;
	float4 params;
	float4 params2;
	float4 params3;
	float4 params4;
	float4 params5;
	float4 params6;
};

cbuffer EffectsGpuCullConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 GroupStarts;
	float4 GroupCounts;
	uint InstanceCount;
	uint FrustumCullingEnabled;
	uint2 Padding;
};

StructuredBuffer<EffectInstance> gInputInstances : register(t0);
RWStructuredBuffer<EffectInstance> gOutputInstances : register(u0);
RWByteAddressBuffer gIndirectArgs : register(u1);

uint GetGroupIndex(uint instanceIndex) {
	[unroll]
	for (uint group = 0u; group < 4u; ++group) {
		uint start = (uint)round(GroupStarts[group]);
		uint count = (uint)round(GroupCounts[group]);
		if (instanceIndex >= start && instanceIndex < start + count) {
			return group;
		}
	}
	return 4u;
}

bool IsVisible(EffectInstance instance) {
	if (FrustumCullingEnabled == 0u) {
		return true;
	}
	uint geometryKind = (uint)round(instance.drawParams.x);
	float3 center = instance.origin;
	float radius = length(instance.axisRight) + length(instance.axisUp);
	if (geometryKind == 1u) {
		center = (instance.origin + instance.axisForward) * 0.5f;
		radius = length(instance.axisForward - instance.origin) * 0.5f + max(instance.drawParams.y, instance.drawParams.z);
	}
	else if (geometryKind == 2u) {
		radius += length(instance.axisForward);
	}
	float4 viewPosition = mul(ViewMatrix, float4(center, 1.0f));
	float4 clipPosition = mul(ProjectionMatrix, viewPosition);
	if (clipPosition.w <= 0.001f) {
		return false;
	}
	float projectionScale = max(abs(ProjectionMatrix[0][0]), abs(ProjectionMatrix[1][1]));
	float clipPadding = max(0.02f * clipPosition.w, radius * projectionScale);
	return abs(clipPosition.x) <= clipPosition.w + clipPadding &&
		abs(clipPosition.y) <= clipPosition.w + clipPadding &&
		clipPosition.z >= -clipPadding &&
		clipPosition.z <= clipPosition.w + clipPadding;
}

[numthreads(128, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID) {
	uint inputIndex = dispatchThreadId.x;
	if (inputIndex >= InstanceCount) {
		return;
	}
	EffectInstance instance = gInputInstances[inputIndex];
	uint group = GetGroupIndex(inputIndex);
	if (group >= 4u || !IsVisible(instance)) {
		return;
	}
	uint localOutputIndex = 0u;
	// D3D12_DRAW_ARGUMENTS.InstanceCount is the second uint in each 16-byte record.
	gIndirectArgs.InterlockedAdd(group * 16u + 4u, 1u, localOutputIndex);
	uint outputIndex = (uint)round(GroupStarts[group]) + localOutputIndex;
	gOutputInstances[outputIndex] = instance;
}
