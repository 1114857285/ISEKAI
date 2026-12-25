// AI_NAV_CROWN_SOAK_SKIN. A bank that water soaks into (CrownSeep.inl): damp
// spots that come up here and there and grow together, a glaze where water
// runs out, a few long cracks in clay before it lets go, and then mud: soil
// that has turned soft creeps and runs downhill as a thick fluid. Its folds
// are real geometry (BankVS, a mesh of 19 cm over the moving columns only)
// and travel with it, at `slip` metres per second.
// Two words per column. First: 6 bits how full, 4 how soft, 7 how churned,
// 6 how cracked, 1 drawn by BankVS instead of the coarse ground. Second: how
// fast the surface moves (11 + 11 bits) and the soil it brought (2 bits).
uint2 soakWordsAt(uint2 p){
    [branch]if(!(waterFields&0x100u)||waterFields==0xffffffffu)return 0;
    uint n=extent.x*extent.y;
    uint4 h=water.Load4(soakBase(n));
    uint2 q=p-h.xy;
    [branch]if(h.z!=1u||any(q>=soakSide))return 0;
    return uint2(water.Load(soakWord(n,q)),water.Load(soakFlow(n,q)));
}
void soakAt(uint2 p,out float4 soak,out float4 slip,inout float2 strata){
    uint2 w=soakWordsAt(p);
    soak=float4(w.x&63u,(w.x>>6u)&15u,(w.x>>10u)&127u,(w.x>>17u)&63u)*rcp(float4(63,15,127,63));
    uint brought=w.y>>22u;
    slip=w.y?float4((float2(w.y&2047u,(w.y>>11u)&2047u)-1024.)*(1./256.),brought?1:0,0):0;
    [flatten]if(brought)strata=float2(brought==1u,brought==3u);
}
// All four faces around this sample belong to the fine mesh.
bool soakFine(uint2 p){
    return (soakWordsAt(p).x&soakWordsAt(p-uint2(1,0)).x&soakWordsAt(p-uint2(0,1)).x&soakWordsAt(p-1u).x&0x800000u)!=0u;
}
// Folds: broad round backs with narrow hollows between them.
float folds(float2 q){
    float2 bend=q+1.1*float2(noise2(q*.31+5.2),noise2(q*.31+47.9));
    float a=abs(2*noise2(bend*.53)-1),b=abs(2*noise2(tilt(bend)*1.21+9)-1);
    return .68*a+.32*b;
}
// A pattern that travels at `pace`: two copies set out in turn from where the
// pattern rests, half a period before they are seen best, and fade into each
// other (Vlachos, "Water Flow in Portal 2", 2010). Neighbours that differ in
// speed are never more than half a metre apart, and at rest both are the same.
static const float flowRate=.9;
float3 flowPhase(){float2 a=frac(clock*flowRate+float2(0,.5));return float3((a-.5)/flowRate,abs(2*a.x-1));}
float flowFolds(float2 xz,float2 pace){
    [branch]if(dot(pace,pace)<1.e-4)return folds(xz);
    float3 f=flowPhase();
    return lerp(folds(xz-pace*f.x),folds(xz-pace*f.y),f.z);
}
float smallFolds(float2 q){return abs(2*noise2(q*2.9)-1)*.6+abs(2*noise2(tilt(q)*6.1+3)-1)*.4;}
// Metres that the mud at xz stands above or below the coarse ground.
float mudShift(float2 xz,float churn,float2 slip,float clay){
    [branch]if(churn<=0)return 0;
    return smoothstep(0,1,churn)*(flowFolds(xz,slip)-.42)*lerp(.42,.62,clay);
}
// AI_NAV_CROWN_MUDFLOW. Soil that slides away (Soil::Skin, only while BankVS
// draws). Eight words: where the list of patches starts, nodes along x and z
// (none: nothing runs), corner of the window, corner of the layer, s since
// this state. Then the ground without the running soil, 64 x 64 columns, then
// two words per node of .5 m: metres; speed, clay, how far it looks like mud.
static const float surgeCell=.5;
float surgeGround(uint2 p,float y){
    uint corner=tiles.Load(12);
    uint2 q=p-uint2(corner&0xffffu,corner>>16u);
    return any(q>=64u)?y:asfloat(tiles.Load(32+4*(q.x+64u*q.y)));
}
// Adds the layer to p and returns its height there.
float runningMud(inout float3 p,inout float2 slope,inout float4 soak,inout float4 slip,inout float2 strata){
    uint4 head=tiles.Load4(0),more=tiles.Load4(16);
    [branch]if(!head.y)return 0;
    int2 most=int2(head.yz)-2;
    float2 g=(p.xz-asfloat(more.xy))/surgeCell;
    [branch]if(any(g<1)||any(g>=float2(most)))return 0;
    const uint nodes=32+4*64*64;
    uint2 near=uint2(g+.5);
    uint kept=tiles.Load(nodes+8*(near.x+near.y*head.y)+4);
    float2 pace=(float2(kept&1023u,(kept>>10u)&1023u)*(1./1023.)-.5)*20;
    g=clamp(g-pace*asfloat(more.z)/surgeCell,1,float2(most)-.01);
    // Quadratic B-spline: no facets of the .5 m grid, and the exact slope.
    int2 c=int2(g+.5);
    float2 f=g-float2(c);
    float3 wx=float3(.5*(.5-f.x)*(.5-f.x),.75-f.x*f.x,.5*(.5+f.x)*(.5+f.x)),dx=float3(f.x-.5,-2*f.x,f.x+.5);
    float3 wz=float3(.5*(.5-f.y)*(.5-f.y),.75-f.y*f.y,.5*(.5+f.y)*(.5+f.y)),dz=float3(f.y-.5,-2*f.y,f.y+.5);
    float h=0;float2 d=0,v=0;float clay=0,tint=0;
    [unroll]for(int b=0;b<3;++b)[unroll]for(int a=0;a<3;++a){
        uint2 n=tiles.Load2(nodes+8*(uint(c.x+a-1)+uint(c.y+b-1)*head.y));
        float y=asfloat(n.x),w=wx[a]*wz[b];
        h+=w*y;d+=y*float2(dx[a]*wz[b],wx[a]*dz[b]);
        v+=w*float2(n.y&1023u,(n.y>>10u)&1023u);clay+=w*float((n.y>>20u)&15u);tint+=w*float(n.y>>24u);
    }
    d/=surgeCell;v=(v*(1./1023.)-.5)*20;clay*=1./15.;tint*=1./255.;
    // The edge of a mudflow is a blunt step, not a thin wedge.
    float s=saturate((h-.04)/.3),k=s*s*(3-2*s);
    d*=k+h*6*s*(1-s)/.3;h*=k;
    p.y+=h;slope+=d;
    // The colour comes in patches that grow together. What has left the bank
    // far behind covers the ground whatever its age.
    float patch=.6*noise2(p.xz*.55+17)+.4*noise2(p.xz*1.7+3);
    float lies=smoothstep(.03,.3,h)*smoothstep(patch-.3,patch+.3,1.6*tint-.3);
    soak=lerp(soak,float4(1,1,.45,0),lies);
    slip.xyz=lerp(slip.xyz,float3(v*min(1,3.5/max(.01,length(v))),1),lies);
    strata=lerp(strata,float2(1-clay,clay),lies);
    return h;
}
// Returns how much water stands on the skin.
float SoakedSkin(float3 p,float4 soak,float2 slip,float clay,float steep,float aa,inout Finish land){
    [branch]if(dot(soak,1)<.004)return 0;
    float2 q=p.xz+p.y*float2(.62,.41)*(1-soak.z);
    float spot=.52*noise2(q*.38+7.3)+.31*noise2(tilt(q)*1.17)+.17*noise2(q*3.9);
    // Full pores darken the skin first where the soil lets water through.
    float wet=max(smoothstep(0,.17,1.5*(soak.x-.3)+spot-.72),smoothstep(.05,.4,soak.z));
    float runs=smoothstep(0,.16,1.7*(soak.x-.62)+spot-.7);
    land.rgb*=lerp(1,float3(.62,.57,.5),wet);
    land.sheen=lerp(land.sheen,.8,.3*wet+.5*runs);
    [branch]if(soak.z>.01){
        // Mud: the coarse grain is drowned, small folds and streaks remain.
        float near=1-smoothstep(.05,.3,aa),mud=smoothstep(.02,.4,soak.z);
        float small;
        [branch]if(dot(slip,slip)<1.e-4)small=smallFolds(q);
        else{float3 f=flowPhase();small=lerp(smallFolds(q-slip*f.x),smallFolds(q-slip*f.y),f.z);}
        land.bump=lerp(land.bump,.4*land.bump+.075*(small-.4)*near,mud);
        float hollow=flowFolds(p.xz,slip);
        land.rgb*=lerp(1,lerp(.7,1.08,smoothstep(.08,.6,hollow))*lerp(1,.86+.3*small,near),mud);
    }
    [branch]if(soak.w*clay>.02&&aa<.6){
        // Tension cracks run along the face, level, where it is about to slip:
        // a few long ones above each other, with gaps.
        float up=p.y+.9*noise2(q*.24+31)+.22*noise2(q*1.13+7)+.06*noise2(q*4.7);
        float off=abs(frac(up/1.7)-.5)*1.7/max(.3,steep);
        float gap=smoothstep(.42,.58,noise2(q*.33+63)+.25*noise2(q*1.6));
        float wide=.09*soak.w*soak.w*clay*gap;
        float crack=(1-smoothstep(wide*.4,wide*.4+max(.02,aa),off))*smoothstep(0,.02,wide)*
            smoothstep(.12,.3,steep)*(1-smoothstep(.1,.5,soak.z));
        land.rgb*=1-.8*crack;land.bump-=1.1*wide*crack;land.sheen*=1-crack;
    }
    return (.12*wet+.5*runs)*(1-.4*smoothstep(.1,.6,soak.z));
}
