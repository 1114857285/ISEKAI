/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct VertexData{
    float4 position:POSITION;
    float4 texcoord:TEXCOORD0;
    float4 normal:NORMAL;
};
struct VertexOutput{
    float4 position:SV_POSITION;
    float4 texcoord:TEXCOORD0;
};
cbuffer X:register(b0){
    float4x4 ProjectionMatrix;
    float4x4 ViewMatrix;
    float4x4 ModelMatrix;
    float4x4 ITModelMatrix;//normal matrix
    float4x4 Reserverd[1020];
};
VertexOutput main(VertexData inVertexData){
    VertexOutput o;
    float4 positionCS=float4(inVertexData.position.xyz,1.0f);
    o.position=positionCS;
    o.texcoord=inVertexData.texcoord;
    return o;
}