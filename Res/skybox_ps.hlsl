/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
#include "forward_indirect_output.hlsli"
TextureCube t0:register(t0);//HDRCubeMapTexture
SamplerState samplerStateLC:register(s0);//linear clamp
struct PSInput{
    float4 position:SV_POSITION;
    float4 texcoord:TEXCOORD0;
    float4 normal:NORMAL;
};
ForwardLightingOutput main(PSInput inPSInput) {
    float3 hdrColor=t0.Sample(samplerStateLC,normalize(inPSInput.texcoord.xyz)).rgb;
    return MakeForwardLightingOutput(float4(hdrColor,1.0f), 0.0f);
}
