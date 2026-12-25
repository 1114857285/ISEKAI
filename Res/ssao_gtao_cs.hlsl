/*
Interview Review Notes / 面接レビュー注釈
JP: SSAO shader は画面の奥行き感と視認性に関わります。AI evidence では debug mode と通常描画を区別します。
EN: SSAO shader affects depth perception and readability. AI evidence distinguishes debug modes from normal rendering.
Focus: SSAO / screen-space analysis shader.
*/
// SSAO GTAO Main pass: horizon-based screen-space ambient occlusion
// XeGTAO-lite V1 PostModulate

cbuffer SSAOConstants : register(b0)
{
    float4x4 Projection;
    float4x4 InvProjection;
    float4x4 ViewMatrix;
    float4 SSAOParams;       // x=radius, y=intensity, z=power, w=thickness
    float4 ScreenParams;     // x=outputW, y=outputH, z=1/outputW, w=1/outputH
    float4 SSAODebug;        // x=depthDebugRange, yzw=reserved
    uint4 SSAOFlags;         // x=halfRes, y=debugMode, z=useNormalBuffer, w=debugOverride
};

Texture2D<float>  ViewDepth   : register(t0);
Texture2D<float4> ViewNormal  : register(t1);
Texture2D<float4> NoiseTex    : register(t2);
SamplerState      samplerPointWrap : register(s1);

RWTexture2D<float> OutAO : register(u0);

#define SLICE_COUNT   2
#define STEPS         6

static const float PI = 3.14159265359f;

float VisualizeViewDepthValue(float depthValue)
{
    float d = max(depthValue, 0.0f);
    if (d >= 1e5f)
        return 1.0f;
    float rangeValue = max(SSAODebug.x, 0.0001f);
    return saturate(log2(1.0f + d) / max(log2(1.0f + rangeValue), 1e-5f));
}

// ---------------------------------------------------------------
// GTAO Analytical Inner Integral
// Integrates cos(th - gamma)^+ * |sin(th)| from h2 to h1 (in radians)
// gamma = angle between normal and view direction
// ---------------------------------------------------------------
float GTAOIntegral(float h1, float h2, float gamma)
{
    // Horizon angles relative to tangent plane:
    // h1 = max horizon above tangent plane, h2 = min horizon below
    // Both in [-PI/2, PI/2]

    // Shift by gamma to align with cosine lobe
    float a = h1 - gamma;
    float b = h2 - gamma;

    // Cosine^+ is non-zero on [-PI/2, PI/2]
    float a0 = clamp(a, -PI * 0.5f, PI * 0.5f);
    float b0 = clamp(b, -PI * 0.5f, PI * 0.5f);

    if (a0 <= b0 + 1e-6f)
        return 0.0f;

    // Analytical integral from GTAO paper:
    // 1/pi * integral_theta2^theta1 cos(th-gamma)^+ * |sin(th)| dth
    float termSin = sin(2.0f * a0 - gamma) - sin(2.0f * b0 - gamma);
    float termLin = 2.0f * (a0 - b0) * sin(gamma);
    return (termSin + termLin) * 0.25f / PI;
}

// ---------------------------------------------------------------
// Fetch view-space depth at a screen UV, with bounds check.
// Returns a large far value for out-of-bounds or sky pixels.
// ---------------------------------------------------------------
float FetchViewDepth(float2 uv)
{
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f)
        return 1e6f;
    uint2 coord = uint2(uv * float2(ScreenParams.xy));
    coord = min(coord, uint2(ScreenParams.xy) - 1);
    float d = ViewDepth[coord];
    return (d > 0.0f && d < 1e5f) ? d : 1e6f;
}

[numthreads(16, 16, 1)]
void main(uint3 dt : SV_DispatchThreadID)
{
    uint w, h;
    OutAO.GetDimensions(w, h);
    if (dt.x >= w || dt.y >= h) return;

    float centerDepth = ViewDepth[dt.xy];
    float4 vn = ViewNormal[dt.xy];

    if (SSAOFlags.w == 1)
    {
        OutAO[dt.xy] = 1.0f;
        return;
    }
    if (SSAOFlags.w == 2)
    {
        OutAO[dt.xy] = 0.5f;
        return;
    }
    if (SSAOFlags.w == 3)
    {
        OutAO[dt.xy] = VisualizeViewDepthValue(centerDepth);
        return;
    }
    if (SSAOFlags.w == 4)
    {
        OutAO[dt.xy] = saturate(vn.z * 0.5f + 0.5f);
        return;
    }

    // Invalid geometry -> AO = 1.0 (fully lit, sky/far depth)
    if (centerDepth <= 0.0f || centerDepth >= 1e5f || vn.w < 0.5f)
    {
        OutAO[dt.xy] = 1.0f;
        return;
    }

    float3 N = normalize(vn.xyz);
    float3 V = float3(0, 0, 1);
    float nDotV = saturate(dot(N, V));
    float gamma = acos(nDotV);

    // Fetch random rotation from 4x4 noise texture
    float2 noiseUV = frac(float2(dt.xy) / 4.0f);
    float cosA = NoiseTex.SampleLevel(samplerPointWrap, noiseUV, 0).x;
    float sinA = NoiseTex.SampleLevel(samplerPointWrap, noiseUV, 0).y;
    float angleOffset = atan2(sinA, cosA);

    float radius = SSAOParams.x;
    float aoSum = 0.0f;

    float2 centerUV = (float2(dt.xy) + 0.5f) * ScreenParams.zw;

    for (int s = 0; s < SLICE_COUNT; ++s)
    {
        // Slice angles evenly distributed + random rotation
        float phi = (float(s) / float(SLICE_COUNT)) * PI * 2.0f + angleOffset;
        float2 dir = float2(cos(phi), sin(phi));
        // Convert the view-space radius into screen-space using the current
        // projection scale. This keeps the effect responsive at a normal
        // radius in our side-on gameplay camera.
        float2 projectionScale = float2(abs(Projection[0][0]), abs(Projection[1][1]));

        float hUpper = -PI * 0.5f;  // horizon above tangent
        float hLower = -PI * 0.5f;  // horizon below tangent

        for (int step = 1; step <= STEPS; ++step)
        {
            float t = float(step) / float(STEPS);
            float stepRadius = radius * t * t; // quadratic steps: finer near, coarser far

            float2 screenOffset = dir * stepRadius * projectionScale * 0.5f / max(centerDepth, 0.0001f);
            float2 sampleUV = centerUV + screenOffset;
            float sampleDepth = FetchViewDepth(sampleUV);

            if (sampleDepth >= 1e5f) continue;

            // Horizon angle
            // Our Prepare pass stores view-space depth as positive +Z in front
            // of the camera (LH convention). Many GTAO snippets assume the
            // opposite sign, so the horizon test must flip with it.
            // Closer samples should raise the occlusion horizon.
            float depthDiff = centerDepth - sampleDepth;
            float horizonAngle = atan(depthDiff / stepRadius);

            // Categorize: positive = above tangent plane (upper horizon)
            //             negative = below tangent plane (lower horizon)
            if (horizonAngle > 0.0f)
                hUpper = max(hUpper, horizonAngle);
            else
                hLower = max(hLower, -horizonAngle); // flip sign for lower horizon
        }

        // Restore lower horizon sign
        float h2 = -hLower; // negative angle below tangent
        float h1 = hUpper;  // positive angle above tangent

        aoSum += GTAOIntegral(h1, h2, gamma);
    }

    float occlusion = saturate(aoSum / float(SLICE_COUNT));
    float visibility = 1.0f - occlusion;
    visibility = pow(saturate(visibility), SSAOParams.z);
    OutAO[dt.xy] = saturate(visibility);
}
