/*
Interview Review Notes / 面接レビュー注釈
JP: SSAO shader は画面の奥行き感と視認性に関わります。AI evidence では debug mode と通常描画を区別します。
EN: SSAO shader affects depth perception and readability. AI evidence distinguishes debug modes from normal rendering.
Focus: SSAO / screen-space analysis shader.
*/
// SSAO Bilateral Blur: 5x5 depth+normal weighted bilateral filter
// XeGTAO-lite V1, full resolution

cbuffer SSAOConstants : register(b0)
{
    float4x4 Projection;
    float4x4 InvProjection;
    float4x4 ViewMatrix;
    float4 SSAOParams;
    float4 ScreenParams;
    float4 SSAODebug;
    uint4 SSAOFlags;
};

Texture2D<float>  ViewDepth   : register(t0);
Texture2D<float4> ViewNormal  : register(t1);
Texture2D<float>  InputAO     : register(t2);

RWTexture2D<float> OutAO : register(u0);

#define RADIUS 2

[numthreads(16, 16, 1)]
void main(uint3 dt : SV_DispatchThreadID)
{
    uint w, h;
    OutAO.GetDimensions(w, h);
    if (dt.x >= w || dt.y >= h) { return; }

    float cd = ViewDepth[dt.xy];
    float4 cn = ViewNormal[dt.xy];
    if (cd <= 0 || cd >= 1e5f || cn.w < 0.5f) { OutAO[dt.xy] = InputAO[dt.xy]; return; }

    float3 N = cn.xyz;
    float depthSigma = cd * 0.03f + 0.02f;
    float sum = 0, totalW = 0;

    for (int dy = -RADIUS; dy <= RADIUS; ++dy)
    {
        for (int dx = -RADIUS; dx <= RADIUS; ++dx)
        {
            int2 sc = clamp(int2(dt.xy) + int2(dx, dy), int2(0,0), int2(w-1, h-1));
            float sd = ViewDepth[sc];
            float4 sn = ViewNormal[sc];
            if (sd <= 0 || sd >= 1e5f || sn.w < 0.5f) continue;

            float spatialW = exp(-float(dx*dx + dy*dy) / (2.0f * RADIUS * RADIUS));
            float depthW = exp(-abs(cd - sd) / depthSigma);
            float normalW = pow(saturate(dot(N, sn.xyz)), 8.0f);

            float weight = spatialW * depthW * normalW;
            sum += InputAO[sc] * weight;
            totalW += weight;
        }
    }

    OutAO[dt.xy] = totalW > 0.0001f ? sum / totalW : InputAO[dt.xy];
}
