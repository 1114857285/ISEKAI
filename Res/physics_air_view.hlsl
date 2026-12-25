// AI_NAV_PHYSICS_AIR_VIEW. The picture of the air (physics_air.hlsl): a ray
// through the window at half the resolution, then laid over the scene. Fire is
// what is hot and full of soot, with the colour that its warmth has.
cbuffer View : register(b0) {
    row_major float4x4 back;      // clip to world, from the eye
    float3 eye; float dx;
    float3 origin; float clock;
    float3 n; float grain;
    float3 sun; float exposure;
    float4 screen;                // size of the scene in pixels, its inverse
    float2 lens; float2 zoom;     // depth of the scene: z = lens.x / (d - lens.y); picture widths per radian, twice
    float4 season;                // weather that is hotter in a circle: x, z, radius, K
    float ground; float lives; float2 pad;
};
Texture3D<float4> speed : register(t0);
Texture3D<float4> mix : register(t1);
Texture3D<float> shade : register(t2);
Texture3D<float> most : register(t3);
Texture3D<float4> noise : register(t4);
Texture2D<float> depth : register(t5);
Texture2D<float4> half_ : register(t6);
Texture2D<float> halfDepth : register(t7);
SamplerState smooth : register(s0);
SamplerState tiled : register(s1);
SamplerState nearest : register(s2);

struct Screen { float4 clip:SV_POSITION; float2 uv:TEXCOORD0; };
Screen ScreenVS(uint id:SV_VertexID){
    Screen o;
    o.uv=float2((id<<1)&2,id&2);
    o.clip=float4(o.uv*float2(2,-2)+float2(-1,1),1,1);     // at the far end
    return o;
}
float dew(float kelvin){return .017*exp(clamp(kelvin,-60,85)/15.5);}
float chilled(float kelvin){float w=max(0,.011-dew(kelvin));return w*7/(1+700*w)*lerp(1,.10,smoothstep(-17,-32,kelvin));} // as in physics_air.hlsl
float fog(float4 m){return max(0,m.w-.6*dew(m.x))+chilled(m.x);}
// Radiance of soot, relative to sunlit stone; Planck at three wavelengths.
float3 glow(float kelvin){
    float t=max(500,kelvin);
    // Colour after Planck; the brightness as a camera shows it that is set for
    // daylight: 1500 K a few times the sunlit stone, and not a thousandfold more
    // at 2000 K.
    float3 e=exp(14388/(.61*t)-14388/(float3(.61,.55,.465)*t))*float3(1,1.75,3.6);
    return e*5.5*pow(t/1500,5.);
}
struct Marched { float4 colour:SV_Target0; float reach:SV_Target1; };
float along(float2 uv){return lens.x/(depth.SampleLevel(nearest,uv,0)-lens.y);}
Marched MarchPS(Screen i){
    Marched o;o.colour=float4(0,0,0,1);
    // The farthest of the four, so that nothing shines through an edge twice.
    float2 half1=.5*screen.zw;
    float far_=max(max(along(i.uv+half1*float2(-1,-1)),along(i.uv+half1*float2(1,-1))),
                   max(along(i.uv+half1*float2(-1,1)),along(i.uv+half1)));
    o.reach=far_;
    float4 to=mul(float4(i.uv*float2(2,-2)+float2(-1,1),1,1),back);
    float3 ray=to.xyz/to.w;
    float ahead=length(ray);ray/=ahead;
    // `along` is the distance along the axis of the eye; lens gives it for w.
    float3 axis=normalize(mul(float4(0,0,1,1),back).xyz);
    float stop=far_/max(.05,dot(ray,axis));
    float3 at=(eye-origin)/dx,inv=1/(abs(ray)>1.e-5?ray:1.e-5);
    float3 a=-at*inv,b=(n-at)*inv,lo=min(a,b),hi=max(a,b);
    float t0=max(0,max(lo.x,max(lo.y,lo.z))),t1=min(min(hi.x,min(hi.y,hi.z)),stop/dx);
    if(t0>=t1)return o;
    float jitter=frac(52.9829189*frac(dot(i.clip.xy,float2(.06711056,.00583715))));
    float3 sum=0;float through=1;
    float t=t0+jitter*.9;
    float facing=.5+.5*dot(ray,sun);
    float phase=.55+1.5*pow(facing,6);
    [loop]for(uint k=0;k<150&&t<t1&&through>.015;++k){
        float3 q=at+ray*t;
        float3 uv=q/n;
        float any_=most.SampleLevel(smooth,uv,0);
        // Nothing within a block and its neighbours: go to the next one.
        if(any_<.002){t+=3;continue;}
        float step_=clamp(.9+.006*t,.9,2.2);
        float4 v=speed.SampleLevel(smooth,uv,0),m0=mix.SampleLevel(smooth,uv,0);
        // The block holds something, this place in it does not: nothing to give grain to.
        if(v.w<.003&&m0.x<60&&fog(m0)<.001){t+=step_;continue;}
        // The grain of the smoke rides on the flow, two phases of it in turns.
        float p0=frac(clock*.8),p1=frac(clock*.8+.5),w=1-abs(2*p0-1);
        float3 world=q*dx,drift=v.xyz*1.25;
        float3 g0=(world-drift*(p0-.5))*grain,g1=(world-drift*(p1-.5))*grain+.37;
        float4 r=lerp(noise.SampleLevel(tiled,g1,0),noise.SampleLevel(tiled,g0,0),w);
        float4 f=lerp(noise.SampleLevel(tiled,g1*3.1+.2,0),noise.SampleLevel(tiled,g0*3.1+.2,0),w);
        // Eat into it from the edges: what is thin goes first.
        float3 bent=uv+(float3(r.x,f.x,r.z)-.5)*1.5/n;
        float4 m=mix.SampleLevel(smooth,bent,0);
        v=speed.SampleLevel(smooth,bent,0);
        float bite=.60*r.y+.40*f.z;
        float soot=v.w*lerp(1,saturate(2.0-2.7*bite),smoothstep(.7,.05,v.w));
        // Steam breaks up into tufts; mist that lies on something cold is a veil.
        float veil=chilled(m.x),white=max(0,fog(m)-veil);
        white=white*lerp(1,saturate(2.0-2.7*bite),smoothstep(.5,.03,white))+veil*saturate(1.45-1.5*bite);
        // A flame is thin sheets, drawn out along the flow: the grain, smeared
        // along it, says where in the cell they are.
        float kelvin=m.x,burn=0;
        if(kelvin>330){
            float3 d=v.xyz/(length(v.xyz)+1.5)*.55;
            float tongue=0;
            [unroll]for(int s=-1;s<=1;++s){
                float3 at0=(world+d*s-drift*(p0-.5))*grain*1.7,at1=(world+d*s-drift*(p1-.5))*grain*1.7+.61;
                tongue+=lerp(noise.SampleLevel(tiled,at1,0).z,noise.SampleLevel(tiled,at0,0).z,w);
            }
            tongue=saturate((tongue/3-.5)*2.6+.5);
            tongue=.62*tongue+.38*f.x;
            kelvin=max(0,kelvin*(1.16-.72*tongue)-160*tongue);
            burn=smoothstep(520,900,kelvin)*smoothstep(.86,.36,tongue);
        }
        // Clean hot air does not shine; soot does, and any gas near 3000 K.
        float body=.05+min(2.2,3.2*soot)+.8*smoothstep(1500,2500,m.x);
        float dense=(soot*2.6+white*5+burn*body)*dx;
        if(dense>.0008){
            float light=shade.SampleLevel(smooth,uv,0);
            float3 key=float3(3.23,2.19,1.33)*light*phase,sky=float3(.30,.34,.43);
            float3 dark=float3(.055,.05,.046),pale=float3(.80,.82,.85);
            float3 veil=(soot*2.6*dark*(.35*key+sky)+white*5*pale*(.30*key+sky))*dx;
            float3 fire=glow(kelvin+288)*burn*body*dx;
            float took=exp(-dense*min(step_,t1-t));      // no further than what stands there, or it shows the jitter
            sum+=through*(veil+fire)/max(1.e-5,dense)*(1-took);
            through*=took;
        }
        t+=step_;
    }
    o.colour=float4(sum,through);
    return o;
}
// AI_NAV_PHYSICS_AIR_HAZE. The refractive index of air over one goes with its density:
// 2.77e-4 at 15 degrees, and less the hotter it is. A ray that crosses many eddies of
// size `eddy`, each hotter or colder than the last, is turned at random by each of them;
// so what is behind them wanders about by the root of how many there were. The nearer
// what is behind is to the hot air, the less of that shows.
static const float eddy=.60;      // m
static const float share=.35;     // of its warmth, by how much a rising plume differs from place to place
// Not to scale. What an eye sees tremble, a few minutes of arc, is less than a pixel of a
// wide picture; and no more than `most_` of the picture, or a fire would stir it like water.
// Beyond a sixth of the width of an eddy the picture would fold over itself.
static const float loud=24,most_=.007;
float2 toss(float3 p){return float2(noise.SampleLevel(tiled,p,0).z,noise.SampleLevel(tiled,p.zxy+float3(.37,.11,.73),0).z)-.5;}
float2 stirs(float3 p,float s){
    // Far off the eddies are smaller than what is drawn: the larger ones there.
    float level=max(0,log2(s/22)),whole=floor(level);
    float3 q=float3(p.x,(p.y-3.2*clock)*.5,p.z)/(9.6*exp2(whole));
    return 9*lerp(toss(q),toss(q*.5),level-whole)*float2(1,.6);
}
float bends(float kelvin){return 2.77e-4*max(0,kelvin)/(288+max(0,kelvin));}
float4 HazePS(Screen i):SV_Target {
    float4 to=mul(float4(i.uv*float2(2,-2)+float2(-1,1),1,1),back);
    float3 ray=normalize(to.xyz/to.w),axis=normalize(mul(float4(0,0,1,1),back).xyz);
    float leans=max(.05,dot(ray,axis)),stop=along(i.uv)/leans;
    float2 turned=0;float where_=0,weight=0;
    // The hot weather: a round column, that thins out upwards and at its edge.
    [branch]if(season.z>0&&season.w>0){
        float2 o=eye.xz-season.xy;
        float a=max(1.e-5,dot(ray.xz,ray.xz)),b=dot(o,ray.xz),c=dot(o,o)-season.z*season.z,d=b*b-a*c;
        float tall=ground+.9*season.z;
        if(d>0){
            float r=sqrt(d),t0=max(0,(-b-r)/a),t1=min(stop,(-b+r)/a);
            if(ray.y>1.e-4)t1=min(t1,max(0,(tall-eye.y)/ray.y));else if(eye.y>tall)t0=max(t0,(tall-eye.y)/min(-1.e-4,ray.y));
            float step_=(t1-t0)/18;
            if(step_>0)[loop]for(uint k=0;k<18;++k){
                float s=t0+(k+.5)*step_;
                float3 p=eye+ray*s;
                float warm=season.w*saturate((season.z-length(p.xz-season.xy))/12)*(1-smoothstep(.25,1,(p.y-ground)/(tall-ground)));
                float much=bends(warm)*sqrt(step_/eddy)*(1-s/stop)*smoothstep(.5,2,s);
                turned+=much*stirs(p,s);where_+=much*s;weight+=much;
            }
        }
    }
    // What burns: the window.
    [branch]if(lives>0){
        float3 at=(eye-origin)/dx,inv=1/(abs(ray)>1.e-5?ray:1.e-5);
        float3 a=-at*inv,b=(n-at)*inv,lo=min(a,b),hi=max(a,b);
        float t0=max(0,max(lo.x,max(lo.y,lo.z)))*dx,t1=min(stop,min(hi.x,min(hi.y,hi.z))*dx);
        float step_=max(1.6*dx,(t1-t0)/56);
        if(t1>t0)[loop]for(float s=t0+.5*step_;s<t1;s+=step_){
            float3 p=eye+ray*s;
            float warm=mix.SampleLevel(smooth,(p-origin)/(dx*n),0).x;
            if(warm<4)continue;
            float much=bends(warm)*sqrt(step_/eddy)*(1-s/stop)*smoothstep(.5,2,s);
            turned+=much*stirs(p,s);where_+=much*s;weight+=much;
        }
    }
    // As shares of the picture, with how far off it is for what stands in front.
    float2 shift=loud*share*turned*zoom*.5;
    shift/=sqrt(1+dot(shift,shift)/(most_*most_));
    float w=length(shift);
    return float4(shift,where_/max(1.e-9,weight)*leans*w,w);
}
// The nine half pixels around, by how near they are in depth: the jitter of the march
// repeats in threes, so three by three of them have none of it left.
float4 LayPS(Screen i):SV_Target {
    float here=along(i.uv);
    float2 size=floor(.5*screen.xy),p=i.uv*size;
    float4 sum=0;float all_=0;
    [unroll]for(uint k=0;k<9;++k){
        int2 o=int2(k%3u,k/3u)-1;
        int2 c=clamp(int2(floor(p))+o,0,int2(size)-1);
        float2 near_=max(0,1.5-abs(floor(p)+o+.5-p));
        float w=(near_.x*near_.y+.002)/(.02+abs(halfDepth.Load(int3(c,0))-here)/max(1,here));
        sum+=w*half_.Load(int3(c,0));all_+=w;
    }
    sum/=all_;
    return float4(sum.rgb,1-sum.a);
}
