// One plane on the ground plus a small, deterministic fan of view-facing quads.
// The spell lives on the combat clock; crossing a frame cannot spawn it twice.
cbuffer Heartfire : register(b0) {
    float4x4 WorldToClip;
    float4 OriginRadius;
    float4 EyeRight;
    float4 EyeUp;
    float4 Phase;   // burst age (negative = waiting), time left ratio, Nia, player
    float4 PalmTravel;
};
struct Out {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float4 style : TEXCOORD1;
    nointerpolation float nearFade : TEXCOORD2;
};
static const float2 corners[6] = {
    float2(-1,-1), float2(1,-1), float2(1,1),
    float2(-1,-1), float2(1,1), float2(-1,1)
};

Out main(uint vertex : SV_VertexID, uint instance : SV_InstanceID) {
    Out o;
    float2 p = corners[vertex];
    float3 world = OriginRadius.xyz;
    const float r = OriginRadius.w;
    float t = max(0,Phase.x);
    float3 right = EyeRight.xyz;
    float3 up = EyeUp.xyz;
    float2 lateral = right.xz / max(length(right.xz),.001);
    float2 away = float2(-lateral.y,lateral.x);
    // The close-up is allowed less vertical coverage. Keep the footprint and
    // clock exact even with a narrow FOV or a dash through the circle.
    float depth = mul(WorldToClip,float4(world,1)).w;
    float coverage = abs(mul(WorldToClip,float4(up*r,0)).y)/max(.01,depth);
    o.nearFade = smoothstep(.33,.68,coverage);
    o.uv = p;
    if (instance == 0) {
        // Keep the readable heart upright. The boundary never expands the rule.
        o.uv = p*1.055;
        world.xz += (o.uv.x*lateral+o.uv.y*away)*r;
        o.style = float4(0,t,0,0);
    } else if (instance == 1) {
        bool charge = Phase.x<0;
        float a = saturate(t/.37);
        float energy = 1-Phase.y;
        float extent = charge ? .105+.045*energy : .44+.21*(1-pow(1-a,4));
        if (!charge) extent *= 1-.24*o.nearFade;
        world.y += r*(charge ? .265+.048*energy : (.196+.225*a)*(1-.38*o.nearFade));
        world += r*extent*(right*p.x+up*p.y);
        o.style = float4(1,a,0,0);
    } else if (Phase.x < 0) {
        // A curved stroke of foil leaves the rendered palm, then dissolves
        // into the heart. It is not an independently simulated projectile.
        float index = float(instance)-2;
        float behind = index/11;
        float travel = PalmTravel.w*1.35-behind*.35;
        float u = saturate(travel);
        float3 goal = world+float3(0,.265*r,0);
        float3 v = goal-PalmTravel.xyz;
        float arch = clamp(.135*length(v),.32,.90);
        world = lerp(PalmTravel.xyz,goal,u);
        world.y += 4*arch*u*(1-u);
        float3 tangent = v+float3(0,4*arch*(1-2*u),0);
        float2 along = float2(dot(right,tangent),dot(up,tangent));
        along /= max(.001,length(along));
        float2 side = float2(-along.y,along.x);
        float size = (travel>=0 ? 1 : 0)*(1-smoothstep(.84,1,u))*(1-.75*behind);
        float2 delta = (side*p.x*(index==0?.115:.043)+along*p.y*.20)*size;
        world += right*delta.x+up*delta.y;
        o.style = float4(4,behind,0,0);
    } else {
        // 11 paper-flame lobes thrust out then curl inward. 16 foil stars
        // outlive them. Golden-ratio phase makes the silhouettes nonuniform.
        bool foil = instance>=13;
        float i = float(instance)-(foil ? 13 : 2);
        float seed = frac((i+.5)*.61803399);
        float seed2 = frac((i+.7)*.41421356);
        float rad = i*(foil ? .39269908 : .57119866) + .21 + seed*.17;
        float2 d = float2(cos(rad),sin(rad));
        float life = foil ? .42+.14*seed : .29+.15*seed;
        float age = saturate((t-seed2*.027)/life);
        float push = 1-pow(1-age,3);
        float range = foil ? .72+.25*seed2 : .41+.26*seed2;
        world.xz += r*range*push*d;
        float rise = foil ? .75 : lerp(.49,.24,o.nearFade);
        world.y += r*(.076+age*(1-age)*rise*(.55+seed)*3.35+push*.074);
        float2 lean = float2(dot(d,lateral)*.89, .76-age*(foil?1.32:.52));
        float2 along = lean / max(length(lean),.005);
        float2 side = float2(along.y,-along.x);
        float swell = smoothstep(0,.17,age)*(1-smoothstep(.41,1,age));
        float width = foil ? (.038+.045*seed)*swell : (.139+.076*seed)*swell;
        if (!foil) width *= 1-.27*o.nearFade;
        float height = foil ? width*(1+3.7*(1-push)) : width*(2.48-1.43*age);
        float2 offset = side*p.x*width + along*p.y*height;
        world += r*(right*offset.x+up*offset.y);
        o.style = float4(foil ? 3 : 2,age,seed,seed2);
    }
    o.position = mul(WorldToClip,float4(world,1));
    return o;
}
