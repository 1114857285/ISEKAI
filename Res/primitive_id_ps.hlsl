/*
Interview Review Notes
JP: P8R+ の ID バッファ用ピクセルシェーダです。ObjectId/MaterialId だけを書き、画像や元アセットは変更しません。
EN: P8R+ ID-buffer pixel shader. It writes only ObjectId/MaterialId and does not mutate images or source assets.
*/
struct PrimitiveIdPixelInput {
	float4 position : SV_POSITION;
};

cbuffer PrimitiveIdObjectConstants : register(b1) {
	float4x4 WorldMatrix;
	float4 Ids;
};

struct PrimitiveIdOutput {
	uint objectId : SV_Target0;
	uint materialId : SV_Target1;
};

PrimitiveIdOutput main(PrimitiveIdPixelInput input) {
	PrimitiveIdOutput output;
	output.objectId = (uint)(Ids.x + 0.5f);
	output.materialId = (uint)(Ids.y + 0.5f);
	return output;
}
