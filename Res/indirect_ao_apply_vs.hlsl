struct IndirectAoPixelInput {
	float4 position : SV_Position;
	float2 uv : TEXCOORD0;
};
IndirectAoPixelInput main(uint vertexId : SV_VertexID) {
	IndirectAoPixelInput output;
	output.uv = float2((vertexId << 1u) & 2u, vertexId & 2u);
	output.position = float4(output.uv * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
	return output;
}
