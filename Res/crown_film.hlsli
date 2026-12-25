// AI_NAV_WATER_FILM. The water that stays on a solid after it has left the pool.
// Weta computes such films apart from the pool, on cells of 0.4 mm (Stomakhin,
// Moffat and Boyle 2019): no grid of ours resolves a millimetre. So it follows
// the lubrication solution instead. Around the top of a sphere of radius R
//     dh/dt = -2 g h^3 / (3 nu R)   ->   h = sqrt(3 nu R / (4 g t)),
// 0.2 mm after a second on 0.6 m. Before that the water that was dragged along
// runs off within a part of sqrt(2 R / g) (Ashraf et al. 2024, cylinders).
// What the film loses leaves the lower half as drops.
// CrownFilm.h fills the buffer: 48 bytes, then one record per solid.
static const uint filmHeader=48u,filmRecord=656u,filmPath=32u;
float4 filmLoad(uint b,uint at){return asfloat(tiles.Load4(filmHeader+b*filmRecord+at));}
float3 turned(float4 q,float3 v){float3 t=2*cross(q.xyz,v);return v+q.w*t+cross(q.xyz,t);}
float poolLevel(float2 xz){
    float2 g=clamp((xz-origin)/pitch,0,float2(extent)-1.001);
    uint k=indexOf(uint2(g));float2 f=frac(g);
    float2 sum=0;
    [unroll]for(uint m=0;m<4u;++m){
        uint j=k+(m&1u)+extent.x*(m>>1u);
        float h=waterDepth(j),w=((m&1u)?f.x:1-f.x)*((m>>1u)?f.y:1-f.y);
        if(h>.02)sum+=w*float2(live[j]+h,1);
    }
    return sum.y>.01?sum.x/sum.y:-1.e6;
}
struct FilmVertex {
    float4 clip:SV_POSITION;
    float3 at:TEXCOORD0;
    nointerpolation uint body:TEXCOORD1;
};
FilmVertex FilmVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    FilmVertex o;
    float3 c=filmLoad(instance,0).xyz,half3=filmLoad(instance,16).xyz;
    float3 view=asfloat(tiles.Load3(16))-c;
    float r=1.04*max(half3.x,max(half3.y,half3.z)),far=max(1.02*r,length(view));
    // The square that holds the outline of the ball, at its nearest point.
    float3 to=view/far,right=unit(cross(float3(0,1,0),to)),up=cross(to,right);
    float2 st=waterQuadCorner(id);
    float reach=r*sqrt(max(.02,(far-r)/(far+r)));
    o.at=c+to*r+(right*st.x+up*st.y)*(1.02*reach);
    o.clip=mul(VP,float4(o.at,1));
    o.body=instance;
    return o;
}
// Drops that sit still: one per cell of a lattice, a dome of a few millimetres.
float filmBeads(float2 q,float amount,float key){
    float2 c=floor(q);float top=0;
    [unroll]for(uint k=0;k<4u;++k){
        float2 o=c+float2(k&1u,k>>1u)-step(frac(q),.5);
        float4 u=random4(int2(o)+int2(key*61.,key*37.));
        float r=.13+.33*u.z*u.z;
        float d=length((q-o-.25-.5*u.xy)*float2(1,.82))/r;
        if(u.w<amount)top=max(top,r*sqrt(saturate(1-d*d)));
    }
    return top;
}
// Height of the water on the solid, metres: x around, y down the surface.
float3 filmHeight(float2 q,float slide,float torrent,float thin,float key){
    // What still runs: ropes that wander and carry waves downward.
    float wander=noise2(float2(q.x*3.1+key*7.,q.y*1.7-slide*.35))-.5;
    float x=q.x+.05*wander;
    float ropes=.62*noise2(float2(x*47.,q.y*2.1-slide*1.3))+.38*noise2(float2(x*19.+3.,q.y*4.7-slide*3.1));
    float waves=noise2(float2(x*31.+4.,q.y*17.-slide*9.));
    float run=.011*smoothstep(.30,.9,ropes)+.0045*waves;
    // Later: single rivulets, and drops held by the surface tension.
    float narrow=smoothstep(.70,.93,noise2(float2(x*17.+9.,q.y*.9-slide*.12)));
    float still=.0032*narrow*(.7+.6*noise2(float2(q.x*40.,q.y*30.-slide*2.)))+.030*filmBeads(q*31.,.62*thin,key)+.015*filmBeads(q*67.+.37,.5*thin,key+.5);
    return float3(run*torrent+still*thin*(1-.7*torrent),ropes,narrow);
}
struct FilmPixel {float4 color:SV_Target;float z:SV_Depth;};
FilmPixel FilmPS(FilmVertex q){
    float4 a=filmLoad(q.body,0),b=filmLoad(q.body,16),turn=filmLoad(q.body,32),m=filmLoad(q.body,48);
    float4 back=float4(-turn.xyz,turn.w);
    float3 half3=b.xyz*1.004+.003,ray=q.at-eye.xyz;
    float3 o=turned(back,eye.xyz-a.xyz)/half3,d=turned(back,ray)/half3;
    float dd=dot(d,d),od=dot(o,d),root=od*od-dd*(dot(o,o)-1);
    clip(root);
    float t=(-od-sqrt(root))/dd;
    clip(t);
    float3 s=o+d*t,p=eye.xyz+ray*t;
    float3 n=unit(turned(turn,s/half3));
    float above=p.y-poolLevel(p.xz);
    clip(above+.02);
    // How long this height has been out of the water.
    float g=clamp((.5+.5*(p.y-a.y)/max(.05,b.w))*16-.5,0,14.999);
    uint k=uint(g);
    float age=lerp(asfloat(tiles.Load(filmHeader+q.body*filmRecord+64u+4*k)),
                   asfloat(tiles.Load(filmHeader+q.body*filmRecord+68u+4*k)),frac(g));
    clip(60-age);
    float torrent=exp(-age/.30),thin=sqrt(.25/(.25+age))*(1-smoothstep(20.,45.,age));
    float key=frac(.37*q.body);
    float R=max(.05,length(half3.xz)*.7071);
    float2 around=(p-a.xyz).xz;
    float level=length(around)/R;
    float2 u=float2(atan2(around.y,around.x)*R,-(p.y-a.y)*1.25);
    float e=.0045;
    // In plan the lines run together at the top; there it is one smooth sheet.
    float waist=smoothstep(.12,.45,level);
    float3 h0=filmHeight(u,m.w,torrent,thin,key);
    float2 grad=float2(filmHeight(u+float2(e,0),m.w,torrent,thin,key).x,filmHeight(u+float2(0,e),m.w,torrent,thin,key).x)-h0.x;
    grad*=waist/e;
    float3 east=unit(float3(-around.y,.0001,around.x)),down=unit(float3(0,-1,0)+n*n.y);
    float3 nrm=unit(n-(east*grad.x+down*grad.y)*min(1,.9*rsqrt(max(1.e-6,dot(grad,grad)))));
    float3 v=unit(eye.xyz-p),light=unit(sun.xyz);
    float nv=saturate(dot(nrm,v)),eyeZ=mul(VP,float4(p,1)).w;
    float shade=lerp(1,Shadow(p+n*.05,ddx(p),ddy(p),eyeZ),saturate(sun.w));
    float fresnel=.02+.98*pow(1-nv,5);
    float3 r=reflect(-v,nrm);
    // Below the horizon it mirrors the pool, not the sky.
    float3 mirror=skyProbe.SampleLevel(waterLinear,float3(r.x,abs(r.y),r.z),.6).rgb;
    mirror=lerp(mirror,.42*mirror*float3(.35,.72,.80),smoothstep(.05,-.35,r.y));
    float3 h=unit(light+v);
    float nh=saturate(dot(nrm,h)),nl=saturate(dot(nrm,light));
    float spark=pow(nh,900)*28+pow(nh,140)*2.2;
    // Water that runs off fast is full of air: white ropes, clear between.
    float tattered=noise2(float2(u.x*60.,u.y*26.-m.w*14.));
    float white=torrent*waist*smoothstep(.46,.72,h0.y+.10*torrent)*(.45+.75*tattered)*(.35+.65*smoothstep(-.7,.3,-n.y));
    white=saturate(max(white,.08*torrent));
    float3 froth=float3(.80,.93,.97)*(float3(.33,.40,.46)+sunColor*(.02+.21*saturate(.42+.58*dot(nrm,light)))*lerp(.55,1.,shade));
    float wet=saturate(max(torrent,thin)),dim=.24*wet;
    // Drops are small lenses: dark towards the light, bright on the far side.
    float lens=smoothstep(.002,.008,h0.x)*sqrt(thin);
    float3 through=(sunColor*(.16*shade*saturate(dot(-nrm,light)*.8+.45))+float3(.10,.13,.15))*lens;
    float edge=saturate(above*18.);
    FilmPixel f;
    float3 color=mirror*fresnel*wet+sunColor*(spark*shade*(nl>0?1:0)*(.02+.98*pow(1-saturate(dot(v,h)),5)))*wet+through;
    float alpha=saturate(dim+fresnel*wet+.18*lens);
    f.color=float4(lerp(color,froth,white),lerp(alpha,1,white))*edge;
    f.z=saturate(screen.z+screen.w/max(.1,eyeZ-.004));
    return f;
}
// ---- What leaves it. Every drop repeats a flight of its own; it starts
// where the solid was at that moment, as often as the film gave water away.
struct DripVertex {
    float4 clip:SV_POSITION;
    float2 st:TEXCOORD0;
    nointerpolation float3 light:TEXCOORD1; // opacity, glint, radius in pixels
    float3 p:TEXCOORD2;
};
DripVertex DripVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    DripVertex o=(DripVertex)0;
    o.clip=float4(0,0,0,1);
    uint each=tiles.Load(4),body=instance/each,k=instance%each;
    float now=asfloat(tiles.Load(8)),spacing=asfloat(tiles.Load(12));
    float span=.62+.5*randomDrop(k*3u+5u),turnAt=now/span+randomDrop(k*3u+1u);
    float age=frac(turnAt)*span;
    uint seed=randomBits(k*7919u+uint(floor(turnAt))*104729u+body*31u);
    // The solid then: 32 places it has been at, the newest first.
    float since=filmLoad(body,48).x;
    float back=min(age<since?age/max(1.e-4,since):1+(age-since)/spacing,float(filmPath)-2.001);
    uint slot=uint(back);
    float4 a=filmLoad(body,128u+16u*slot),b=filmLoad(body,144u+16u*slot),at=lerp(a,b,back-slot);
    float3 half3=filmLoad(body,16).xyz,move=(a.xyz-b.xyz)/spacing;
    // A third of them wait for the way down: the ring of water that is
    // pushed aside flies outward and up, at about the speed of entry.
    bool crown=k%3u==0u;
    float pool=poolLevel(at.xz),cutAt=(pool-at.y)/max(.05,half3.y);
    float entry=smoothstep(.7,2.4,-move.y)*(abs(cutAt)<.97?1:0)*smoothstep(1.,.2,cutAt);
    if(randomDrop(seed)>=(crown?entry:at.w))return o;
    float4 turn=filmLoad(body,32);
    // While much runs off it falls as a curtain from the widest part, then
    // from the lowest point only.
    float much=saturate(1.4*at.w),ring=lerp(.42*sqrt(randomDrop(seed+3u)),sqrt(.12+.88*randomDrop(seed+3u)),much);
    float2 ray;sincos(6.2831853*randomDrop(seed+5u),ray.x,ray.y);
    float3 from=float3(ray.x*ring,-sqrt(max(0,1-ring*ring)),ray.y*ring);
    float3 p=at.xyz+turned(turn,from*half3)-float3(0,.01,0);
    if(!crown&&p.y<poolLevel(p.xz)+.02)return o;    // still in the water there
    float3 v=float3(ray.x,0,ray.y)*(.05+.30*much*randomDrop(seed+7u))+.85*move;
    v.y-=.15+.75*much*randomDrop(seed+9u);
    if(crown){
        float wide=sqrt(1-cutAt*cutAt)+.05,burst=randomDrop(seed+7u);
        p=float3(at.x+ray.x*wide*half3.x,pool+.03,at.z+ray.y*wide*half3.z);
        // In fingers, not all round alike.
        float finger=.55+.45*sin(9*atan2(ray.y,ray.x)+6.28*randomDrop(uint(at.y*0)+body));
        v=float3(ray.x,0,ray.y)*(-move.y*(.25+.45*burst))+float3(0,-move.y*(.35+1.0*randomDrop(seed+9u)*finger),0);
    }
    p+=v*age;p.y-=4.9*age*age;v.y-=9.8*age;
    if(p.y<poolLevel(p.xz))return o;
    float4 centre=mul(VP,float4(p,1));
    if(centre.w<.4)return o;
    float metre=max(.0001,centre.w*screen.y/length(VP[1].xyz)*2.);  // one pixel
    float size=randomDrop(seed+11u),r=lerp(.0016,.0042,size*size)*(1+.8*much*(1-smoothstep(.0,.35,age)));
    float3 right=unit(VP[0].xyz),up=unit(VP[1].xyz);
    float2 speed=float2(dot(right,v),dot(up,v)),along=normalize(speed+float2(.001,-.002));
    float2 side=float2(-along.y,along.x);
    float w=max(r,.60*metre),len=max(w,r+.5*length(speed)*(1./75.));
    float2 st=waterQuadCorner(id),q=side*(w*st.x)+along*(len*st.y);
    o.clip=mul(VP,float4(p+right*q.x+up*q.y,1));
    o.st=st;o.p=p;
    o.light=float3(saturate(r/w)*lerp(1.,.62,saturate(len/(6*w))),randomDrop(seed+13u),r/metre);
    return o;
}
float4 DripPS(DripVertex q):SV_Target{
    float body=saturate(1-q.st.x*q.st.x)*saturate(1-q.st.y*q.st.y);
    float alpha=saturate(1.5*body)*q.light.x;
    float3 v=unit(eye.xyz-q.p),light=unit(sun.xyz);
    // A falling drop shows the sky upside down and the sun as one point.
    float forward=saturate(-dot(v,light));
    // Falling drops are clear (crown_torn.hlsli): what is behind them, upside
    // down, the sky at their edges. Now and then one catches the sun.
    float2 lean=float2(q.st.x,q.st.y);
    float3 n=unit(unit(VP[0].xyz)*lean.x+unit(VP[1].xyz)*lean.y+v*sqrt(saturate(1-dot(lean,lean)))+1.e-3);
    float3 color=clearWater(q.p,q.clip.xy*screen.xy,n,-lean*float2(1,-1)*.006,saturate(1.2-1.2*body))
        +sunColor*(.10*forward*forward+.9*pow(q.light.y,14)*smoothstep(.3,1.,body));
    alpha*=.75;
    return float4(color*alpha,alpha);
}
