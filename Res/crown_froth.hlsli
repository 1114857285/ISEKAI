// AI_NAV_WATER_FROTH. White water as a body: clusters of bubbles that lie on
// the surface, one instance each. They are born where the base takes in air
// (any breaking crest, any blow, any hull) and drift with the water (Froth in
// physics_swell.hlsl). A cluster is a flat thing with a ragged edge, never a
// ball: the bubbles are a few millimetres wide and stand side by side. They
// burst one by one, holes open between the rest, and a last lace of them goes.
// A raft decays within about a minute at most, most of it soon after it was
// made (Auregan et al. 2025); without soap single bubbles live a second or so.
struct FrothVertex {
    float4 clip:SV_POSITION;
    float3 p:TEXCOORD0;
    float2 st:TEXCOORD1;
    nointerpolation float4 lump:TEXCOORD2; // seed, radius, share of its life, one pixel (m)
    nointerpolation float3 n:TEXCOORD3;    // of the water below
};
FrothVertex FrothVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    FrothVertex o=(FrothVertex)0;
    o.clip=float4(0,0,0,1);
    uint n=extent.x*extent.y,a=frothLump(n,instance);
    float4 at=asfloat(water.Load4(a));     // x, z, height over the calm level, age
    uint4 more=water.Load4(a+16u);         // life, seed, velocity
    float life=asfloat(more.x);
    // The lace of the sheet lies below and shows through: a thin scatter of
    // clusters on it, not a lid.
    if(life<=0||at.w>=life||randomDrop(more.y+13u)>.28)return o;
    float3 p=float3(at.x,0,at.y);
    float4 far=mul(VP,float4(p.x,eye.y-1.5,p.z,1));
    if(swellCover(p.xz)<=0||(far.w<.2&&length(p.xz-eye.xz)>3))return o;
    float level=poolLevel(p.xz);
    if(level<-1.e5)return o;
    float wide=max(.0625,length(float3(p.x,level,p.z)-eye.xyz)*4*screen.y/length(VP[1].xyz));
    float4 wave=swellAt(p.xz,wide);
    p.y=level+at.z+waveLimit(wave.x-swellBeside(p.xz)*swellAt(p.xz,1.).x,2.).x;
    float4 centre=mul(VP,float4(p,1));
    if(centre.w<.25)return o;
    float metre=centre.w*2*screen.y/length(VP[1].xyz);     // one pixel
    float u=randomDrop(more.y),r=lerp(.012,.046,u*u*u);
    // A cluster is part of a raft. Alone on clear water it goes at once.
    r*=smoothstep(-.03,.10,at.w)*smoothstep(.05,.30,wave.w);
    if(r<.003)return o;
    // Smaller than a pixel: fewer, and as large as one.
    float few=r/(1.2*metre);
    if(few<1){if(randomDrop(more.y+3u)>few*few)return o;r=1.2*metre;}
    float turn=6.2831853*randomDrop(more.y+5u);
    float2 st=waterQuadCorner(id),slope=clamp(wave.yz,-1,1);
    float2 q=float2(cos(turn)*st.x-sin(turn)*st.y,sin(turn)*st.x+cos(turn)*st.y)*(1.15*r);
    // It lies on the slope of the wave. Seen flat along the water its far
    // side is raised a little: foam is a centimetre or two high.
    float2 away=p.xz-eye.xz;away*=rcp(max(.01,length(away)));
    p+=float3(q.x,dot(slope,q)+.38*dot(q,away)+.35*r,q.y);
    o.p=p;o.st=st;
    o.n=unit(float3(-slope.x,1,-slope.y));
    o.lump=float4(randomDrop(more.y+9u),r,at.w/life,metre);
    o.clip=mul(VP,float4(p,1));
    return o;
}
float4 FrothPS(FrothVertex q):SV_Target{
    float2 l=q.st*1.15;
    float seed=q.lump.x*211,r=q.lump.y,old=q.lump.z,metre=q.lump.w;
    // Ragged, and more so with every hour of its short life.
    float broad=noise2(l*1.9+seed),mid=noise2(l*4.7+seed*1.7+9.1);
    float body=1-length(l)*(1+1.1*(broad-.5)+.6*(mid-.5));
    float gone=old*old;
    float edge=smoothstep(.0,.30,body-.55*gone)*smoothstep(gone-.32,gone+.10,.55*mid+.45*broad+.12);
    clip(edge-.01);
    // Single bubbles, where they can be seen: a bright ring, a clear middle.
    float gap=lerp(.0055,.0125,frac(q.lump.x*7.13)),seen=smoothstep(1.,.35,metre/gap);
    float alpha=edge*lerp(.50,.22,old);
    float3 bulge=0;
    float glint=0;
    [branch]if(seen>0){
        float2 w=l*r/gap+seed;int2 c=int2(floor(w));float2 f=w-c;
        float near=9;float2 to=0;float pop=1;
        [unroll]for(int j=-1;j<=1;++j)[unroll]for(int i=-1;i<=1;++i){
            float4 h=random4(c+int2(i,j));
            float2 d=float2(i,j)+.18+.64*h.xy-f;
            float size=.42+.30*h.z,far=dot(d,d)/(size*size);
            if(far<near){near=far;to=d/size;pop=h.w;}
        }
        float ring=sqrt(near),alive=smoothstep(old*1.15-.10,old*1.15-.02,pop);
        float one=alive*smoothstep(1.12,.96,ring)*(.34+.62*smoothstep(.35,.92,ring));
        alpha=lerp(alpha,edge*max(one,.20*(1-old)),seen);
        bulge=float3(-to.x,0,-to.y)*(.8*seen*alive*step(ring,1.));
        glint=seen*alive*step(ring,1.);
    }
    float3 n=unit(q.n+float3(l.x,0,l.y)*.35+float3(broad-.5,0,mid-.5)*.9+bulge);
    float3 color=whiteWater(q.p,n,1)*lerp(.62,1.06,saturate(.35+.6*body+.8*(mid-.5)+.35*(q.lump.x-.5)));
    float3 v=unit(eye.xyz-q.p);
    color+=sunColor*(.35*glint*pow(saturate(dot(n,unit(unit(sun.xyz)+v))),70.));
    alpha*=jetVeil(q.clip.xy,viewZ(q.clip));
    return float4(color*alpha,alpha);
}
