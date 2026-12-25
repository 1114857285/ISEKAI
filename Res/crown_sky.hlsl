// Crown Fall / The high valley. Captured once into the same linear HDR cube
// that lights the masonry. The farther ridges are drawn with parallax in
// crown_canvas.hlsl, where the player's actual eye height is available.
struct PSInput {
    float4 position : SV_POSITION;
    float4 texcoord : TEXCOORD0;
    float4 normal : NORMAL;
};

// Project lattice from gy31_valley, kept local to avoid importing its terrain.
float Hash(float2 p) {
    float3 h = frac(p.xyx * float3(.1031, .1030, .0973));
    h += dot(h, h.yzx + 33.33);
    return frac((h.x + h.y) * h.z);
}

float Noise(float2 p) {
    float2 cell = floor(p);
    float2 f = frac(p);
    f = f * f * (3 - 2 * f);
    return lerp(lerp(Hash(cell), Hash(cell + float2(1, 0)), f.x),
                lerp(Hash(cell + float2(0, 1)), Hash(cell + 1), f.x), f.y);
}

float Billows(float2 p) {
    float sum = 0, weight = .535;
    [loop] for (int i = 0; i < 4; ++i) {
        sum += weight * Noise(p);
        p = float2(1.74 * p.x - 1.13 * p.y, 1.13 * p.x + 1.74 * p.y) + 7.41;
        weight *= .5;
    }
    return sum;
}

float2 current(float2 dir) {
    return float2(dir.x*.935-dir.y*.355,dir.x*.355+dir.y*.935);
}

// Integrate sheared density slices only during the initial sky capture.
// Give the distant cirrus and the lower banks different scales and heights.
float3 SkyClouds(float3 sky,float3 d,float3 sun,float forwardScatter,float sideLight) {
    float h=d.y;
    float2 wind=current(d.xz);
    float2 lit=current(sun.xz);
    [branch] if(h>0) {
        // Leave a span of blue behind the highest spires in the north.
        float opening=smoothstep(.53,.8,d.z)*(1-smoothstep(.05,.31,abs(d.x)))*smoothstep(.23,.49,h);
        float2 stream=wind/(.32+h);
        float2 curl=stream*float2(2.7,11.4);
        curl.y+=1.55*Noise(stream*2+4.38);
        float silk=smoothstep(.46,.76,Billows(curl+17.3)+.13*(Noise(curl*3.59)-.5));
        float high=smoothstep(.08,.26,h)*(1-smoothstep(.62,.99,h));
        sky=lerp(sky,float3(.897,.831,.764),silk*.375*high*(1-.72*opening));

        float2 flow=wind/(.225+h);
        float2 scale=float2(2.65,4.31);
        float2 p=flow*scale+float2(8.22,17.83);
        float2 bend=float2(Noise(p*.83+18.6),Noise(p*.85-5))-.5;
        p+=.62*bend;
        float bank=smoothstep(.006,.073,h)*(1-smoothstep(.44,.83,h));
        float coverage=.91*bank*(1-.94*opening);
        float upper=smoothstep(.14,.49,h);
        float3 under=lerp(float3(.331,.292,.299),float3(.116,.173,.262),upper);
        float3 edge=lerp(float3(1.55,1.06,.681),float3(1.19,1.15,1.077),upper);
        edge+=float3(.512,.332,.17)*sideLight+float3(1.09,.648,.37)*forwardScatter;
        // Smaller turbulent lobes stay coherent through all five slices.
        // The variation belongs to the captured volume, not to screen UVs.
        float lobes=Billows(p*3.04+float2(11.57,-4.5))-.5;
        float fringe=Billows(p*3.04+float2(11.57,-4.5)+lit*.232)-.5;
        float3 scatter=0;
        float trans=1;
        [loop] for(int j=0;j<5;++j){
            float z=(j+.5)*.2;
            float2 q=p+z*(.23*flow+float2(.11,-.07));
            float f=Billows(q);
            float erode=Noise(q*8+3.6*z);
            float density=saturate((f-.462-.28*(z-.47)*(z-.47)+.084*(erode-.5)+.127*lobes)*7.15);
            float towardLight=Billows(q+lit*scale*.046);
            float gradient=saturate(.51+.55*z+2.71*(f-towardLight)+.64*(lobes-fringe)-.259*density);
            float3 cloud=lerp(under,edge,gradient*gradient);
            float opacity=(1-exp2(-1.54*density))*coverage;
            scatter+=cloud*(trans*opacity);
            trans*=1-opacity;
        }
        sky=sky*trans+scatter;
    } else {
        // Diffuse light below the rim, without a hard horizon or a floor.
        float2 p=wind*2.31/(.157-h);
        float height=Billows(p+31.27);
        float shade=saturate(.4+2.5*(height-Billows(p+.184*lit+31.27)));
        float3 deck=lerp(float3(.075,.109,.161),float3(.632,.474,.306),
                         shade*smoothstep(.345,.61,height));
        deck*=lerp(.53,1,smoothstep(-.83,-.19,h));
        sky=lerp(sky,deck,1-smoothstep(-.193,0,h));
    }
    return sky;
}

float4 main(PSInput input) : SV_Target {
    float3 d=normalize(input.texcoord.xyz);
    // Same surface-to-sun convention as CrownGame's directional light.
    float3 sun=normalize(float3(-.81,.375,-.45));
    float forwardScatter=saturate(dot(d,sun));
    float aureole=pow(forwardScatter,7);
    float sideLight=smoothstep(-.82,.45,dot(d.xz,sun.xz));
    float3 horizon=lerp(float3(.683,.586,.493),float3(1.578,.888,.477),sideLight);
    float3 sky=lerp(horizon,float3(.237,.428,.686),smoothstep(.036,.354,d.y));
    sky=lerp(sky,float3(.052,.166,.402),smoothstep(.264,.551,d.y));
    sky=lerp(sky,float3(.018,.067,.229),smoothstep(.51,.978,d.y));
    sky+=float3(.494,.294,.14)*aureole;
    float disk=1-smoothstep(.006,.012,length(d-sun));
    sky+=float3(1,.77,.457)*(11.3*disk+1.88*pow(forwardScatter,154));
    return float4(SkyClouds(sky,d,sun,aureole,sideLight),1);
}
