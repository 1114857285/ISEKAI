// Two joined surfaces per instance. The world segment is supplied by the
// current gameplay frame. The small front facet stays visible end-on.
cbuffer View : register(b0) {
    row_major float4x4 worldToClip;
    float2 viewport;
    float focalPixels, pixelScale;
};
struct Arrow {
    float3 head;
    float3 tail;
    float speed, glow;
};
StructuredBuffer<Arrow> arrows : register(t0);

struct Vertex {
    float4 pos : SV_Position;
    noperspective float2 local : TEXCOORD0;
    nointerpolation float4 shape : TEXCOORD1; // radius, facet span or -1, intensity, facing
};

Vertex VolleyVS(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    Vertex o = (Vertex)0;
    o.pos = float4(0, 0, -1, 1);
    Arrow a = arrows[instance];
    float4 front = mul(float4(a.head, 1), worldToClip);
    float4 back = mul(float4(a.tail, 1), worldToClip);
    bool facet = vertex >= 6;
    // Clip in homogeneous space before projecting either end. Never turn
    // the intersection with the camera plane into a second bright tip.
    const float guard = 1.25;
    if (max(front.w, back.w) <= guard || (facet && front.w <= guard)) return o;
    if (front.w < guard) front = lerp(front, back, (guard - front.w) / (back.w - front.w));
    if (back.w < guard) back = lerp(back, front, (guard - back.w) / (front.w - back.w));
    float2 halfScreen = .5 * viewport;
    float2 span = (back.xy / back.w - front.xy / front.w) * halfScreen;
    float pixels = length(span);
    float2 axis = pixels > .01 ? span / pixels : float2(1, 0);
    float2 crossAxis = float2(-axis.y, axis.x);
    float speed = saturate((a.speed - 90) / 190);
    float light = .89 + .28 * saturate(a.glow) + .14 * speed;
    uint id = vertex % 6;
    float end = (id == 1 || id == 4 || id == 5) ? 1 : 0;
    float side = (id == 2 || id == 3 || id == 5) ? 1 : -1;
    if (facet) {
        float r = clamp(.224 * focalPixels / front.w, 2.08 * pixelScale, 5.45 * pixelScale);
        float size = clamp(.19 * pixels, 2 * r, 5.8 * r);
        float facing = 1 - smoothstep(.35 * r, 3.5 * r, pixels);
        float along = lerp(-1, size + 1, end);
        float across = (r + 1) * side;
        float2 offset = axis * (along - .5 * size * facing) + crossAxis * across;
        o.pos = front;
        o.pos.xy += offset * front.w / halfScreen;
        o.local = float2(along, across);
        o.shape = float4(r, size, light, facing);
    } else {
        if (pixels < .5) return o;
        // Bound the apparent length on a close pass. Convert the screen
        // fraction back to the segment's homogeneous parameter so depth
        // still intersects roofs and bodies at the right point.
        float fraction = min(1, viewport.y * (.215 + .075 * speed) / pixels);
        float t = fraction * front.w / lerp(back.w, front.w, fraction);
        float4 limit = lerp(front, back, t);
        float r = clamp(.077 * focalPixels / min(front.w, limit.w),
                        1.53 * pixelScale, 3.50 * pixelScale);
        float across = side * (r + 1);
        o.pos = lerp(front, limit, end);
        o.pos.xy += crossAxis * across * o.pos.w / halfScreen;
        o.local = float2(end, across);
        o.shape = float4(r, -1, light, smoothstep(.5, 7, pixels));
    }
    return o;
}

float4 VolleyPS(Vertex v) : SV_Target {
    // The vertex stage already clips in eye space. An additional fade
    // from the pixel shader's SV_Position.w hid the entire incoming wave.
    float visibility = 1;
    float radius = v.shape.x;
    float span = v.shape.y;
    float power = v.shape.z;
    float x = v.local.x, y = abs(v.local.y);
    float d, rim;
    float3 gold;
    [branch] if (span > 0) {
        // The two pitched faces have different values. A near-axial
        // view blends into a circular core as the projected axis vanishes.
        float2 lengths = float2(.64, .36) * span;
        float2 edge = (float2(x, span - x) * radius - y * lengths)
                    * rsqrt(lengths * lengths + radius * radius);
        float face = v.shape.w;
        d = lerp(min(edge.x, edge.y), radius - length(float2(x - .5 * span, y)), face);
        rim = min(.42 * radius, 1.26);
        float spine = 1 - smoothstep(.04, .55, y / radius);
        float lit = lerp(.5 + .5 * v.local.y / radius, .5, face);
        float3 facet = lerp(float3(1.65, .54, .034), float3(3.3, 1.90, .29), saturate(lit));
        gold = lerp(facet, float3(5.85, 4.48, 2.00), lerp(spine, 1, face));
    } else {
        float lead = saturate(1 - x);
        float width = radius * (.22 + .78 * sqrt(lead));
        d = width - y;
        rim = min(.46 * width, 1.04);
        gold = lerp(float3(1.52, .46, .026), float3(3.56, 2.14, .57), lead * lead);
        visibility *= v.shape.w * lead * (.94 + .37 * x);
    }
    float coverage = smoothstep(-.68, .68, d) * visibility;
    float core = smoothstep(rim - .53, rim + .53, d);
    const float3 ink = float3(.008, .018, .065);
    return float4(lerp(ink, gold * power, core) * coverage, coverage);
}
