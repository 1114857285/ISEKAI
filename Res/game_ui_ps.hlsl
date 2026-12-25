Texture2D FontAtlas : register(t0);
Texture2D ItemAtlas : register(t1);
Texture2D CampaignAtlas : register(t2);
SamplerState FontSampler : register(s0);

struct PSInput
{
    float4 position : SV_POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
    float textureKind : TEXCOORD1;
};

float4 main(PSInput input) : SV_TARGET
{
    if (input.textureKind > 2.5f)
    {
        return float4(CampaignAtlas.Sample(FontSampler, input.uv).rgb, 1.0f);
    }
    if (input.textureKind > 1.5f)
    {
        return input.color * ItemAtlas.Sample(FontSampler, input.uv);
    }
    if (input.textureKind > 0.5f)
    {
        return float4(input.color.rgb, input.color.a * FontAtlas.Sample(FontSampler, input.uv).a);
    }
    return input.color;
}
