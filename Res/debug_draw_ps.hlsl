/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct DebugDrawPixelInput {
	float4 position : SV_POSITION;
	float4 color : COLOR;
};

float4 main(DebugDrawPixelInput input) : SV_TARGET {
	return input.color;
}
