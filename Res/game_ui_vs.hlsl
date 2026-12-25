struct VSInput
{
    float2 position : POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
    float textureKind : TEXCOORD1;
};

struct VSOutput
{
    float4 position : SV_POSITION;
    float4 color : COLOR;
    float2 uv : TEXCOORD0;
    float textureKind : TEXCOORD1;
};

VSOutput main(VSInput input)
{
    VSOutput output;
    output.position = float4(input.position.xy, 0.0f, 1.0f);
    output.color = input.color;
    output.uv = input.uv;
    output.textureKind = input.textureKind;
    return output;
}
