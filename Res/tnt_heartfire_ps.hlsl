// Scarlet lacquer, warm foil, pale fire. This pass writes *premultiplied*
// colour to HDR, preserving the sky, floor, and other effects outside the ink.
cbuffer Heartfire : register(b0) {
    float4x4 WorldToClip;
    float4 OriginRadius;
    float4 EyeRight;
    float4 EyeUp;
    float4 Phase;
    float4 PalmTravel;
};
struct Input {
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
    nointerpolation float4 style : TEXCOORD1;
    nointerpolation float nearFade : TEXCOORD2;
};
static const float tau = 6.283185307;
static const float3 cherry = float3(1.10,.012,.062);
static const float3 wine = float3(.195,.0024,.032);
static const float3 rose = float3(1.8,.061,.15);
static const float3 amber = float3(2.55,.71,.072);
static const float3 milk = float3(3.8,2.68,1.01);

float ink(float d) {
    float aa = max(.0005,.58*fwidth(d));
    return 1-smoothstep(-aa,aa,d);
}
float band(float d,float r,float halfWidth) {
    float aa = max(.00025,.53*fwidth(d));
    return 1-smoothstep(halfWidth-aa,halfWidth+aa,abs(d-r));
}
float4 coat(float4 base,float3 tone,float a) {
    return lerp(base,float4(tone,1),saturate(a));
}
float heart(float2 p) {
    p.y += .09;
    // Rounded split at the crown, longer and narrower at the point.
    p.x *= 1.16;
    p.y -= .615*sqrt(abs(p.x)+.0001);
    return length(p)-.685;
}
float glint(float2 p) {
    float2 q = sqrt(abs(p));
    return q.x+q.y-1;
}
float4 ground(float2 p) {
    float d = length(p);
    float theta = atan2(p.x,p.y+.000001)/tau;
    float turn = frac(theta+1);
    float4 c = 0;
    float3 metal = lerp(rose,amber,Phase.z);
    if (Phase.x < 0) {
        float u = 1-Phase.y;
        float wave = smoothstep(.77,1,u);
        float flash = .5+.5*cos(tau*(2*u+wave));
        float rim = band(d,.971,.029);
        float seam = band(d,.913,.008);
        float dots = 1-smoothstep(.25,.41,abs(frac(turn*32+.5)-.5));
        float charged = step(turn,Phase.y);
        c = coat(c,cherry,(.065+wave*.075)*ink(d-.983));
        c = coat(c,wine,rim*.88);
        c = coat(c,lerp(.45*cherry,metal,charged),band(d,.971,.015));
        c = coat(c,lerp(metal,milk,charged),seam*dots*.92);
        float petal = .64+.036*cos(tau*8*theta);
        c = coat(c,metal,.64*band(d,petal-.18*u,.008)*(.64+.36*flash));
        // Fold to eight spokes in local polar coordinates.
        float local = (frac((theta+.054*u)*8+.5)-.5)*(tau/8);
        float2 l = float2(sin(local)*d,cos(local)*d-.79);
        float pin = glint(l/float2(.071,.115));
        c = coat(c,wine,ink(pin-.19));
        c = coat(c,lerp(milk,metal,saturate(2*abs(l.y)/.13)),ink(pin));
        float signD = heart(p/(.4-.09*u));
        c = coat(c,wine,ink(signD-.07)*.84);
        c = coat(c,metal,ink(signD));
        c = coat(c,cherry,ink(signD+.102));
        c = coat(c,milk,ink(glint((p-float2(-.082,.079))/.045)));
    } else {
        float a = saturate(Phase.x/.35);
        float edge = 1-pow(1-a,3);
        float radial = smoothstep(.19,1,d);
        float spokes = .5+.5*cos(13*theta*tau+.43*sin(theta*5*tau));
        float spike = pow(saturate(spokes),6);
        float body = ink(d-edge*(.48+.43*spike))*(1-smoothstep(.12,.93,a));
        c = coat(c,metal,body*(1-radial)*.71);
        c = coat(c,lerp(milk,metal,a),band(d,.98*edge,.031-.024*a)*(1-a*a));
        c = coat(c,metal,band(d,.79*edge,.013)*spokes*(1-a));
        c = coat(c,amber,band(d,.994,.006)*(1-smoothstep(0,.18,Phase.x)));
    }
    return c;
}
float4 main(Input input) : SV_TARGET {
    float2 p = input.uv;
    float d = length(p);
    float k = input.style.x, a = input.style.y, seed = input.style.z;
    float3 metal = lerp(rose,amber,Phase.z);
    float4 c = 0;
    if (k < .5) return ground(p);
    if (k < 1.5 && Phase.x < 0) {
        float t = 1-Phase.y;
        float pulse = .5+.5*cos(tau*(2*t+smoothstep(.75,1,t)));
        float h = heart(p/(.89+.08*pulse));
        c = coat(c,wine,ink(h-.118)*.96);
        c = coat(c,milk,ink(h-.052));
        c = coat(c,metal,ink(h+.041));
        c = coat(c,cherry*.45,ink(h+.12));
        float charged = 1-smoothstep(-.02,.021,p.y+.66-1.34*t);
        c = coat(c,lerp(metal,milk,Phase.w),ink(h+.12)*charged);
        c = coat(c,milk,ink(glint((p-float2(-.21,.21))/float2(.104,.19))));
        c.rgb += metal*pow(saturate(1-d),2)*(.27+.45*pulse);
    } else if (k < 1.5) {
        float turn = atan2(p.y,p.x+.00001);
        float flare = pow(saturate(.5+.5*cos(8*turn+.39)),5);
        float rim = (.45+.17*cos(5*turn+2*a)+flare*.34)*(1-.53*a);
        c = coat(c,metal,ink(d-rim-.046));
        c = coat(c,amber,ink(d-rim));
        c = coat(c,milk,ink(d-.73*rim));
        c = coat(c,2*milk,ink(glint(p/float2(.98,.84))));
        c.rgb += amber*pow(saturate(1-d),3)*1.9;
        c *= (1-smoothstep(.19,.97,a))*(1-.49*input.nearFade);
    } else if (k < 2.5) {
        // Tapered flame with an asymmetrical scalloped edge and two cut-outs.
        p.y *= 1.02;
        p.x += (.10+.11*seed)*sin(p.y*4.2+seed*tau+5*a);
        float width = .55-.32*p.y+.11*sin(7*p.y+6*a+seed*8);
        float petal = length(float2(p.x/width, p.y+.033))-.87;
        float crescent = .34-length((p-float2(-.31,.38))*float2(1.15,.78));
        float cut = .18-length(p-float2(.36,-.25));
        float edge = max(petal,max(crescent,cut));
        c = coat(c,wine,ink(edge-.096));
        c = coat(c,cherry,ink(edge-.02));
        c = coat(c,lerp(amber,metal,.29),ink(edge+.159+.115*p.y));
        c = coat(c,milk,ink(edge+.39+.22*p.y));
        c *= (1-smoothstep(.42,.97,a))*(1-.54*input.nearFade);
    } else if (k > 3.5) {
        float cut = a<.01 ? glint(p) : d-.72;
        c = coat(c,cherry,ink(cut-.16));
        c = coat(c,lerp(milk,amber,a),ink(cut));
        c *= 1-.83*a;
    } else {
        float star = glint(p);
        c = coat(c,metal,ink(star-.116));
        c = coat(c,milk,ink(star));
        c.rgb += amber*pow(saturate(1-d),4)*.48;
        c *= 1-smoothstep(.55,.985,a);
    }
    return c;
}
