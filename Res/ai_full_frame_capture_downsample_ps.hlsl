Texture2D t0 : register(t0);
SamplerState samplerStateLC : register(s0);

cbuffer MaterialCB : register(b3) {
    float4 CameraPosition;
    float4 MaterialBaseColorFactor;
    float4 MaterialFactors; // sourceWidth, sourceHeight, outputWidth, outputHeight
    float4 MaterialEmissiveFactor;
    float4 Reserved[1020];
};

struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
};

float4 main(PSInput input) : SV_TARGET {
    const float2 sourceSize = max(MaterialFactors.xy, float2(1.0f, 1.0f));
    const float2 outputSize = max(MaterialFactors.zw, float2(1.0f, 1.0f));
    const float sourceAspect = sourceSize.x / sourceSize.y;
    const float outputAspect = outputSize.x / outputSize.y;
    float2 uv = input.texcoord.xy;
    if (outputAspect > sourceAspect) {
        const float contentWidth = sourceAspect / outputAspect;
        const float left = (1.0f - contentWidth) * 0.5f;
        if (uv.x < left || uv.x > 1.0f - left) return float4(0.0f, 0.0f, 0.0f, 1.0f);
        uv.x = (uv.x - left) / contentWidth;
    }
    else if (outputAspect < sourceAspect) {
        const float contentHeight = outputAspect / sourceAspect;
        const float top = (1.0f - contentHeight) * 0.5f;
        if (uv.y < top || uv.y > 1.0f - top) return float4(0.0f, 0.0f, 0.0f, 1.0f);
        uv.y = (uv.y - top) / contentHeight;
    }
    return t0.SampleLevel(samplerStateLC, saturate(uv), 0.0f);
}
