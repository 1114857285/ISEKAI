/*
Interview Review Notes / 面接レビュー注釈
JP: Shadow shader は形状の読みやすさに影響します。AI visual validation では影による遮蔽も確認対象です。
EN: Shadow shader affects shape readability; AI visual validation also checks shadow occlusion.
Focus: shadow shader.
*/
struct VertexData {
	float4 position : POSITION;
	float4 texcoord : TEXCOORD0;
	float4 normal : NORMAL;
	float4 tangent : TANGENT;
	float4 bone : BONE;
	float4 weights : WEIGHTS;
};

cbuffer ShadowFrameConstants : register(b0) {
	row_major float4x4 LightViewProjection;
	float4 LightDirection;
	float4 ShadowParams;
};

cbuffer GltfShadowObjectConstants : register(b1) {
	row_major float4x4 ModelMatrix;
};

cbuffer BoneData : register(b2) {
	float4 BoneRows[1024];
};

float4 GetBoneRow(uint boneIndex, uint rowIndex) {
	return BoneRows[boneIndex * 4 + rowIndex];
}

float4x4 LoadBoneMatrix(uint boneIndex) {
	float4 r0 = GetBoneRow(boneIndex, 0);
	float4 r1 = GetBoneRow(boneIndex, 1);
	float4 r2 = GetBoneRow(boneIndex, 2);
	float4 r3 = GetBoneRow(boneIndex, 3);
	return float4x4(
		r0.x, r0.y, r0.z, r0.w,
		r1.x, r1.y, r1.z, r1.w,
		r2.x, r2.y, r2.z, r2.w,
		r3.x, r3.y, r3.z, r3.w);
}

float4 main(VertexData input) : SV_POSITION {
	float4 skinnedPosition = float4(0.0f, 0.0f, 0.0f, 0.0f);
	float totalWeight = 0.0f;
	for (int j = 0; j < 4; ++j) {
		float weight = input.weights[j];
		if (weight <= 0.0f) {
			continue;
		}
		uint boneIndex = min((uint)(input.bone[j] + 0.5f), 255u);
		float4x4 boneMatrix = LoadBoneMatrix(boneIndex);
		skinnedPosition += mul(float4(input.position.xyz, 1.0f), boneMatrix) * weight;
		totalWeight += weight;
	}
	if (totalWeight <= 0.000001f) {
		skinnedPosition = float4(input.position.xyz, 1.0f);
	}
	else {
		skinnedPosition.xyz /= totalWeight;
		skinnedPosition.w = 1.0f;
	}
	float4 worldPosition = mul(skinnedPosition, ModelMatrix);
	return mul(worldPosition, LightViewProjection);
}
