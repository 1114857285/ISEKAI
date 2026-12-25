/*
Interview Review Notes / 面接レビュー注釈
JP: SSAO shader は画面の奥行き感と視認性に関わります。AI evidence では debug mode と通常描画を区別します。
EN: SSAO shader affects depth perception and readability. AI evidence distinguishes debug modes from normal rendering.
Focus: SSAO / screen-space analysis shader.
*/
// SSAO PrepareDepth pass: linearize hardware depth + reconstruct/transform view-space normal
// XeGTAO-lite V1 PostModulate

cbuffer SSAOConstants : register(b0)
{
    float4x4 Projection;
    float4x4 InvProjection;
    float4x4 ViewMatrix;
    float4 SSAOParams;       // x=radius, y=intensity, z=power, w=thickness
    float4 ScreenParams;     // x=width, y=height, z=1/width, w=1/height
    float4 SSAODebug;        // x=depthDebugRange, yzw=reserved
    uint4 SSAOFlags;         // x=halfRes, y=debugMode, z=useNormalBuffer, w=debugOverride
};

// Input: hardware depth (R24_UNORM_X8_TYPELESS, reads as float via SRV)
Texture2D<float> HardwareDepth    : register(t0);

// Optional: GBuffer world-space normal
Texture2D<float4> GBufferNormal   : register(t1);

// Outputs
RWTexture2D<float>  OutViewDepth  : register(u0); // R16_FLOAT
RWTexture2D<float4> OutViewNormal : register(u1); // R16G16B16A16_FLOAT (xyz=normal, w=valid)

#define THREAD_GROUP_SIZE 16

float3 ScreenToViewPosition(float2 uv, float hwDepth)
{
    // Match the project's existing forward->GBuffer reconstruction path.
    // The shader convention here is row-vector * matrix, with Y flipped into NDC.
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 clipPos = float4(ndc, hwDepth, 1.0f);
    float4 viewPos = mul(clipPos, InvProjection);
    return viewPos.xyz / max(abs(viewPos.w), 0.00001f);
}

float3 ReconstructViewNormal(uint2 px)
{
    uint w, h;
    HardwareDepth.GetDimensions(w, h);

    // central differences in screen space
    int2 dx = int2(1, 0);
    int2 dy = int2(0, 1);

    uint2 pxR = uint2(clamp(int(px.x) + 1, 0, int(w) - 1), px.y);
    uint2 pxL = uint2(clamp(int(px.x) - 1, 0, int(w) - 1), px.y);
    uint2 pxU = uint2(px.x, clamp(int(px.y) - 1, 0, int(h) - 1));
    uint2 pxD = uint2(px.x, clamp(int(px.y) + 1, 0, int(h) - 1));

    float dC = HardwareDepth[px];
    float dR = HardwareDepth[pxR];
    float dL = HardwareDepth[pxL];
    float dU = HardwareDepth[pxU];
    float dD = HardwareDepth[pxD];

    float2 uvC = (float2(px) + 0.5f) * ScreenParams.zw;
    float2 uvR = (float2(pxR) + 0.5f) * ScreenParams.zw;
    float2 uvL = (float2(pxL) + 0.5f) * ScreenParams.zw;
    float2 uvU = (float2(pxU) + 0.5f) * ScreenParams.zw;
    float2 uvD = (float2(pxD) + 0.5f) * ScreenParams.zw;

    // check validity
    if (dR <= 0 || dR >= 1 || dL <= 0 || dL >= 1 ||
        dU <= 0 || dU >= 1 || dD <= 0 || dD >= 1)
    {
        return float3(0, 0, 0);
    }

    float3 pR = ScreenToViewPosition(uvR, dR);
    float3 pL = ScreenToViewPosition(uvL, dL);
    float3 pU = ScreenToViewPosition(uvU, dU);
    float3 pD = ScreenToViewPosition(uvD, dD);

    float3 dx3 = pR - pL;
    float3 dy3 = pD - pU;
    return normalize(cross(dx3, dy3));
}

[numthreads(THREAD_GROUP_SIZE, THREAD_GROUP_SIZE, 1)]
void main(uint3 dt : SV_DispatchThreadID)
{
    uint width, height;
    OutViewDepth.GetDimensions(width, height);

    if (dt.x >= width || dt.y >= height)
        return;

    float hwDepth = HardwareDepth[dt.xy];

    // Sky / far depth: mark as invalid geometry, AO = 1.0
    if (hwDepth >= 0.99999f || hwDepth <= 0.00001f)
    {
        OutViewDepth[dt.xy] = 1e6f; // far marker
        OutViewNormal[dt.xy] = float4(0, 0, 0, 0); // w=0 = invalid
        return;
    }

    float2 uv = (float2(dt.xy) + 0.5f) * ScreenParams.zw;
    float3 viewPos = ScreenToViewPosition(uv, hwDepth);
    // The project uses XMMatrixPerspectiveFovLH + XMMatrixLookAtLH, so view-space
    // depth in front of the camera is positive +Z.
    float viewDepth = max(viewPos.z, 0.0f);
    OutViewDepth[dt.xy] = viewDepth;

    // Normal: prefer GBuffer world normal, else reconstruct from depth
    float3 viewNormal;
    bool validNormal = false;

    if (SSAOFlags.z != 0)
    {
        float4 enc = GBufferNormal[dt.xy];
        if (enc.w > 0.01f)
        {
            // GBuffer stores world normal as: encoded = worldNormal * 0.5 + 0.5
            float3 worldNormal = normalize(enc.xyz * 2.0f - 1.0f);
            viewNormal = normalize(mul(worldNormal, (float3x3)ViewMatrix));
            validNormal = true;
        }
    }

    if (!validNormal)
    {
        viewNormal = ReconstructViewNormal(dt.xy);
    }

    OutViewNormal[dt.xy] = float4(viewNormal, 1.0f);
}
