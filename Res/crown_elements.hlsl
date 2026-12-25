// AI_NAV_CROWN_ELEMENTS_VIEW. What the elements leave to be seen on the ground
// and in the air above it: ice, frost, soot, blocks, rain, hail and lightning
// (CrownElementView.cpp). Fire and steam are in physics_air_view.hlsl.
//
// Ice after photographs of lake ice (Baikal, Abraham Lake) and of frozen falls:
// clear and teal where it is thick over water, white sheets of cracks that go
// down into it a few metres apart, stacks of flat bubbles; milky and blue, in
// rounded folds along the flow, where running water froze.
cbuffer View : register(b0) {
    row_major float4x4 VP;
    row_major float4x4 back;      // clip to world, from the eye
    float3 eye; float pitch;
    float2 origin; uint2 extent;
    uint3 field; float clock;     // of the flood: depth, 1 while wet | u << 8 | w << 16, cells of the state
    float4 screen;
    float2 lens; float groundY; float pad;
    float4 body;                  // the feet of the player, and how tall
};
cbuffer ShadowFrame : register(b1) {
    float4x4 lightVP[4];
    float4 sun;
    float4 shadowParams;
    float4 splits;
    float4 cascadeParams;
};
cbuffer Batch : register(b2) { uint count; uint kind; uint2 pad2; };
StructuredBuffer<float> live : register(t0);
StructuredBuffer<uint4> map : register(t1);       // half ice, half soil on it | soot, frost, 1: down to the ground | how it ran, soil in it, pores | cracks, crystals, half level
ByteAddressBuffer things : register(t2);
ByteAddressBuffer flood : register(t3);
Texture2D<float> depth : register(t4);
Texture2DArray sunMap : register(t5);
RWStructuredBuffer<uint4> outMap : register(u0);
RWStructuredBuffer<float> bed : register(u1);
StructuredBuffer<uint> crumbs : register(t10);        // AI_NAV_CROWN_ELEMENTS_CRUMBS
StructuredBuffer<uint> pageOf : register(t11);        // by tile: 1 + its page of crumbs, 0 none
RWStructuredBuffer<uint> outCrumbs : register(u2);
SamplerState smooth : register(s0);
// AI_NAV_CROWN_ICE_PICTURE. Cracks, bubbles, folds and their slopes, painted once
// when the game starts (PaintCS) and only looked up afterwards: worked out for
// each pixel anew they took more of a frame than all the rest of it together.
Texture2D<float4> glass : register(t12);          // sheets of cracks, bubbles, folds, fine grain
Texture2D<float4> creases : register(t13);        // slope of the folds, x and z, /4; of streaks, across and along, /8
RWTexture2D<float4> outGlass : register(u3);
RWTexture2D<float4> outCreases : register(u4);
SamplerState tiled : register(s1);
static const float wide_=19.2;                    // m from edge to edge

uint at(uint2 p){return p.x+p.y*extent.x;}
struct Cell {float ice,grit,soot,frost,hail,celsius,damp;bool ground;float2 run;float dirt,pores,crack,rot,mud,full;};
Cell cell(uint i){
    uint4 v=map[i];
    Cell c;
    c.run=(float2(v.z&255u,(v.z>>8)&255u)-128)*.1;c.dirt=((v.z>>16)&255u)*(.5/255.);c.pores=(v.z>>24)/255.;c.crack=(v.w&255u)/255.;
    c.ice=f16tof32(v.x);c.grit=f16tof32(v.x>>16);
    c.damp=c.mud=c.full=0;if(!(v.x&0xffffu)){c.damp=c.grit;c.grit=0;c.mud=c.dirt*3;c.full=c.pores;c.dirt=c.pores=0;}
    c.soot=(v.y&255u)/255.;c.frost=((v.y>>8)&255u)/255.;c.hail=0;if(v.x&0xffffu){c.hail=c.frost;c.frost=0;}c.ground=(v.y&65536u)!=0;c.celsius=v.y&0x7fffffffu?float((v.y>>17)&1023u)*(960./1023)-60:15;c.rot=((v.y>>27)&15u)/15.;
    if(c.hail>.02)c.frost=saturate(-c.celsius/12);      // between the stones
    return c;
}
float water(uint i){return field.y?asfloat(flood.Load(4*(field.x*field.z+i))):0;}

// ---------------------------------------------------------------------------
// Tiles of 16 x 16: two words of place, then two per column.
[numthreads(16,16,1)]
void MapCS(uint3 group:SV_GroupID,uint3 lane:SV_GroupThreadID){
    if(group.x>=count)return;
    uint base=group.x*(8+16*16*16);
    uint2 p=things.Load2(base)*16+lane.xy;
    if(all(p<extent))outMap[at(p)]=things.Load4(base+8+16*(lane.x+16*lane.y));
}
// The bed of the water: the ground, and what of the ice lies under its level.
[numthreads(16,16,1)]
void BedCS(uint3 group:SV_GroupID,uint3 lane:SV_GroupThreadID){
    if(group.x>=count)return;
    uint2 p=things.Load2(8*group.x)*16+lane.xy;
    if(any(p>=extent))return;
    uint i=at(p);
    Cell c=cell(i);
    if(c.ice>0)bed[i]=live[i]+(c.ground?c.ice+c.grit:.917*c.ice);
}

// ---------------------------------------------------------------------------
float hash(float2 p);
float noise(float2 p);
float needles(float2 p);
// AI_NAV_CROWN_ELEMENTS_CRUMBS. Every column of ice is 8 x 8 crumbs, .375 m wide,
// and each of them is either water or ice, never both. A crumb that sets does it
// at once, at the level that the water has there and then, and stays at it: ice
// grows by more and more crumbs, not by a sheet that is lifted. What is set and
// what still runs add up to one level (Phys::Elements::Column::Dense), so the
// surface goes on from the one into the other. Which one is next: those beside
// ice, and along the needles of the first crystals (a cell is ice or it is not,
// and joins what is there: Libbrecht's automata; fronts that go out from what is
// frozen: Kim, Henson & Lin 2004).
//   20 bits  height, 1/1024 m over -256; 0: none, 1: it swims, at the level
//   12 bits  when it set, 1/60 s, 0: long ago
static const uint across_=8,page=128;
float heightOf(uint v){return (v>>12)/1024.-256;}
uint crumbOf(float h,uint when){return clamp(uint((h+256)*1024+.5),2u,0xfffffu)<<12|(when&4095u);}
uint tick(){return 1u+uint(frac(clock/68.)*4080);}              // never 0
uint crumbAt(int2 q){
    if(any(q<0)||any(q>=int2(extent*across_)))return ~0u;
    uint2 t=uint2(q)/page;
    uint own=pageOf[t.x+t.y*((extent.x+15)/16)];
    if(!own)return ~0u;
    uint2 r=uint2(q)%page;
    return (own-1)*page*page+r.x+r.y*page;
}
// AI_NAV_CROWN_ELEMENTS_FLOES. The plate that a place belongs to: the nearest of
// the middles that Seed gives in CrownElements.cpp. `at_` in columns.
int2 plateOf(float2 at_){
    int2 c=int2(floor((at_+.5)*.5)),best=c;float near_=1.e9;
    [unroll]for(int k=0;k<9;++k){
        int2 o=c+int2(k%3-1,k/3-1);
        uint h=(uint(o.x)*73856093u)^(uint(o.y)*19349663u);
        h*=2654435761u;h^=h>>15;h*=2246822519u;h^=h>>13;
        float2 d=2*float2(o)+.5+1.3*(float2(h&255u,(h>>8)&255u)/255.-.5)-at_;
        float r=dot(d,d);if(r<near_){near_=r;best=o;}
    }
    return best;
}
float levelAt(uint i){return f16tof32(map[i].w>>16);}          // of ice and water together, over the ground; 0: dry
// The ground and the common level at a crumb, `f` from the middle of its column;
// how much of what is there is ice, and how much of it swims. Even from column to
// column, so that neither the front nor the foot of the ice shows their sides.
// True where a plate has come out of it: what is left lies under the water.
bool between(uint2 p,float2 f,out float ground,out float level,out float share,out float swim){
    float wet=0;share=swim=0;
    float2 left=0;
    float own=live[at(p)]+levelAt(at(p));
    ground=level=0;
    // Where a plate has come out the rest ends along its edge.
    uint parted=0;int2 plate=0;
    [unroll]for(uint m=0;m<4;++m){
        int2 n_=clamp(int2(p)+int2((m&1u)?(f.x<0?-1:1):0,(m>>1)?(f.y<0?-1:1):0),0,int2(extent)-1);
        parted|=map[at(uint2(n_))].y>>31;
    }
    [branch]if(parted)plate=plateOf(float2(p)+f);
    [unroll]for(uint k=0;k<4;++k){
        int2 n=clamp(int2(p)+int2((k&1u)?(f.x<0?-1:1):0,(k>>1)?(f.y<0?-1:1):0),0,int2(extent)-1);
        float w=((k&1u)?abs(f.x):1-abs(f.x))*((k>>1)?abs(f.y):1-abs(f.y));
        uint j=at(uint2(n));
        float h=levelAt(j),b=live[j];
        ground+=w*b;level+=w*(h>.004?b+h:min(b,own));
        [branch]if(parted){
            if(any(plateOf(float2(n))!=plate))w*=1.e-3;
            else if(map[j].y>>31)left+=w*float2(cell(j).ice,1);
        }
        if(h>.004){
            Cell e=cell(j);
            wet+=w;
            if(e.ice>.004){share+=w*saturate(e.ice/h);if(!e.ground)swim+=w*saturate(e.ice/.10);}
        }
    }
    share/=max(wet,1.e-4);swim/=max(wet,1.e-4);
    bool out_=left.y>.05;
    if(out_){float rest=left.x/left.y;level=min(level,ground+rest);share=rest>.03?1:0;}
    ground+=groundY;level+=groundY;
    return out_;
}
groupshared uint crumbBins[32];
groupshared uint crumbHave,crumbWant,crumbOpen;
[numthreads(64,1,1)]
void GrowCS(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    uint n;
    if(lane==0){for(n=0;n<32;++n)crumbBins[n]=0;crumbHave=0;crumbWant=0;crumbOpen=0;}
    GroupMemoryBarrierWithGroupSync();
    uint word=things.Load(4*g.x),i0=0;
    uint2 p=uint2(word&0x3fffu,(word>>16)&0x3fffu);
    bool less=(word&0x8000u)!=0,none=g.x>=count||any(p>=extent);
    p=min(p,extent-1);i0=at(p);
    Cell c=cell(i0);
    int2 q=int2(p*across_+uint2(lane%across_,lane/across_));
    uint where=crumbAt(q);none=none||where==~0u;
    uint v=none?0:outCrumbs[none?0:where];
    float ground,level,share,swim;
    bool out_=between(p,(float2(lane%across_,lane/across_)+.5)/across_-.5,ground,level,share,swim);
    // What lies beside ice has its foot, dry or not: down to nothing at the next column.
    bool any_=c.ice>.004||share>.01;
    bool swims=c.ice>.004?!c.ground:swim>.5*share&&level>ground+.01;
    // One that swam and has come to stand on the ground stays where it was.
    if(!swims&&v>>12==1u)v=any_?crumbOf(max(level,ground+.002),0):0;
    if(swims&&v>>12>1u)v=1u<<12;
    if(!any_)v=0;
    // The plate that came out took its top along, all at once.
    if(out_&&v&&(v>>12==1u||heightOf(v)>level+.05))v=!swims&&share>.5?crumbOf(level,0):0;
    float top=v>>12>1u?heightOf(v):ground;
    if(top<=ground+.001&&!swims)v=0;
    float gap=swims?(v?0:1):max(0,level-max(top,ground));
    // It comes in pieces that can be seen, until there is little left to come.
    if(!swims&&gap<(share>.97?.012:.07)||!any_)gap=0;
    // Who is next.
    uint beside=0;float open_=0,even=0,evens=0;
    [unroll]for(uint k=0;k<4;++k){
        uint a=crumbAt(q+int2(k==0?1:k==1?-1:0,k==2?1:k==3?-1:0));
        uint o=a==~0u?0:outCrumbs[a==~0u?0:a];
        beside+=o>>12==1u||(o>>12>1u&&heightOf(o)>top+.04)?1u:0u;
        if(o>>12>1u&&abs(heightOf(o)-top)<1.2){even+=heightOf(o);evens+=1;}
        open_+=max(0,top-(o>>12==1u?top:o>>12>1u?max(heightOf(o),ground):ground));
    }
    float2 at_=origin+pitch*((float2(q)+.5)/across_-.5);
    float keen=saturate(.17*beside+.20*needles(at_*.8)+.10*noise(at_*2.7)+.04*hash(float2(q))+.42*share+min(.5,.45*max(0,gap-.25)));     // and none is left behind
    float bare=1+min(24.,open_*across_/pitch);             // what the warmth reaches: its top, and its sides as far as they stand free
    uint bin=31u-min(31u,uint(keen*32));
    if(!none){
        InterlockedAdd(crumbHave,swims?(v?1024u:0u):uint(max(0,top-ground)*1024));
        InterlockedAdd(crumbWant,uint(1024*(swims?saturate(swim):share*max(0,level-ground))));
        if(gap>0)InterlockedAdd(crumbBins[bin],uint(gap*1024));
        if(v&&!swims)InterlockedAdd(crumbOpen,uint(bare*256));
    }
    GroupMemoryBarrierWithGroupSync();
    if(none)return;
    // How much of the column is ice: that part of the room under the level.
    float still=float(crumbWant)-float(crumbHave);
    if(still>0&&gap>0){
        float before=0;
        for(n=0;n<bin;++n)before+=crumbBins[n];
        float left=still-before,all_=crumbBins[bin];
        if(left>0&&(left>=all_||hash(float2(q)+frac(clock*7.13)*61)*all_<left)){
            // What is ice already is lifted. It does not set once more, or it
            // would be gone from the picture until it had spread again.
            v=swims?1u<<12|tick():v?crumbOf(top+min(gap,.03+.2*gap),v&4095u):crumbOf(level,tick());
        }
    }else if(less&&still<-(swims?1024.:256.)&&v){
        // It melts from where the warmth gets at it: a crumb that stands free on its
        // sides goes many times as fast as one in the middle of a sheet. That rounds
        // it off, and leaves no posts. What was struck off is gone at once (Shatter).
        if(swims){
            const float rim=beside>3u?.12:1+.8*(4-float(beside));
            if(hash(float2(q)+frac(clock*7.13)*61)*max(1,crumbHave)<-still*rim)v=0;
        }else{
            top-=-still/1024*bare/max(1.,crumbOpen/256.)*(.75+.5*noise(at_*.9+5.1));
            if(evens>0)top=lerp(top,even/evens,.10*evens);       // and it wears smooth
            v=top<=ground+.004?0:crumbOf(top,0);
        }
    }
    // The time is only of use while it comes up.
    uint when=v&4095u;
    if(when&&((tick()+4080u-when)%4080u)>24u)v&=~4095u;
    outCrumbs[where]=v;
}

// ---------------------------------------------------------------------------
float hash(float2 p){float3 h=frac(p.xyx*float3(.1031,.1030,.0973));h+=dot(h,h.yzx+33.33);return frac((h.x+h.y)*h.z);}
float2 hash2(float2 p){float3 h=frac(p.xyx*float3(.1031,.1030,.0973));h+=dot(h,h.yzx+33.33);return frac((h.xx+h.yz)*h.zy);}
float noise(float2 p){
    float2 c=floor(p),f=p-c;f=f*f*(3-2*f);
    return lerp(lerp(hash(c),hash(c+float2(1,0)),f.x),lerp(hash(c+float2(0,1)),hash(c+1),f.x),f.y);
}
float folds(float2 p){return .5*noise(p)+.27*noise(p*2.07+7.3)+.15*noise(p*4.3+1.7)+.08*noise(p*8.9+4.1);}
// Distance to the nearest wall between cells of irregular stones, and which.
float walls(float2 p,out float id){
    float2 c=floor(p),f=p-c,near=0;float best=8;
    [unroll]for(int k=0;k<9;++k){
        float2 o=float2(k%3-1,k/3-1),r=o+hash2(c+o)-f;
        float d=dot(r,r);if(d<best){best=d;near=o;id=hash(c+o+17.7);}
    }
    float2 mine=near+hash2(c+near)-f;
    float edge=8;
    [unroll]for(int j=0;j<9;++j){
        float2 o=near+float2(j%3-1,j/3-1),r=o+hash2(c+o)-f,d=r-mine;
        if(dot(d,d)>1.e-4)edge=min(edge,dot(.5*(mine+r),normalize(d)));
    }
    return edge;
}
// Long cracks: near straight lines in one direction, metres apart, each for a
// part of its run only. x: distance to the line, y: how much of it is there.
float2 fissure(float2 p,float turn,float apart,float seed){
    float2 d;sincos(turn,d.y,d.x);
    float2 q=float2(dot(p,d),dot(p,float2(-d.y,d.x)));
    q.x+=apart*(.22*noise(float2(q.y*.23,seed))+.05*noise(float2(q.y*1.3,seed+4.))+.012*noise(float2(q.y*7,seed)));
    float2 best=float2(8,0);
    float i=floor(q.x/apart);
    [unroll]for(int k=-1;k<=1;++k){
        float h=hash(float2(i+k,seed));
        float off=abs(q.x-(i+k+.15+.7*h)*apart);
        float there=smoothstep(.42,.62,noise(float2(q.y*.045+h*31,seed+h*17)));
        if(off<best.x&&there>0)best=float2(off,there);
    }
    return best;
}
float Sun(float3 p,float3 n,float far_){
    uint levels=uint(clamp(cascadeParams.x+.5,1,4));
    uint k=min(levels-1,(uint)(far_>splits.x)+(uint)(far_>splits.y)+(uint)(far_>splits.z));
    if(shadowParams.x<.5)return 1;
    float4 c=0;
    p+=n*(.06+.0012*far_);
    [loop]for(;k<levels;++k){c=mul(lightVP[k],float4(p,1));if(all(abs(c.xy)<c.w)&&c.z>0&&c.z<c.w)break;}
    if(k>=levels)return 1;
    float2 uv=c.xy/c.w*float2(.5,-.5)+.5;float z=c.z/c.w-.0004;
    uint w,h,l;sunMap.GetDimensions(w,h,l);
    // Compared first and then averaged, over five texels, the outer ones by the part of
    // them that is in reach: the edge of a shadow is soft and has no steps.
    float2 t=uv*float2(w,h)-.5,b=floor(t),f=t-b;float lit=0;
    [unroll]for(uint e=0;e<9;++e){
        int2 o=int2(e%3,e/3)-1;
        float4 open=z<=sunMap.GatherRed(smooth,float3((b+2*o+1)/float2(w,h),k));
        float2 lo=o==-1?1-f:1,hi=o==1?f:1;
        lit+=dot(open,float4(lo.x*hi.y,hi.x*hi.y,hi.x*lo.y,lo.x*lo.y));
    }
    return lerp(1,lit/25,saturate(sun.w));
}
static const float3 keyLight=float3(3.23,2.19,1.33);
float3 heaven(float3 d){
    float up=saturate(d.y);
    return lerp(float3(.62,.58,.56),float3(.21,.31,.52),pow(up,.55));
}

// ---------------------------------------------------------------------------
struct Ice {
    float4 clip:SV_POSITION;
    float3 p:TEXCOORD0;
    float4 body:TEXCOORD1;        // thickness, soil on it, 1 down to the ground, water below
    float3 slope:TEXCOORD2;       // and how much there is of it, 1 inside
    float2 loose:TEXCOORD3;       // share of it that is hail; how rotten it is
    float4 made:TEXCOORD4;        // how it ran, m/s; soil in it; pores
    float2 crack:TEXCOORD5;       // and how high its top is here
};
// The crumbs of a tile as one skin. They say where it is frozen and how high it
// stands, and are never seen themselves: each point of the skin is the smooth mean
// of the 4 x 4 around it (the weights of a quadratic B-spline that has been halved,
// 1 3 3 1), height and slope from the same samples. Its top goes on as far as half
// of them are frozen; the points on both sides of that line are moved on to it, one
// at the top and one at the foot, so that it ends in an upright wall as thick as
// it is. `kind`: 1 before the water; from bit 8 on how many crumbs lie between two
// points.
Ice IceVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint3 word=things.Load3(12*instance);
    uint span=max(1u,kind>>8),row=page/span+1;
    uint2 g=uint2(id%row,id/row)*span;
    // Beside a tile with fewer points, only those that it has too: no gaps.
    uint4 other=(word.zzzz>>uint4(0,8,16,24))&255u;
    if(g.x==0u)g.y-=g.y%max(1u,other.x);else if(g.x==page)g.y-=g.y%max(1u,other.y);
    if(g.y==0u)g.x-=g.x%max(1u,other.z);else if(g.y==page)g.x-=g.x%max(1u,other.w);
    int2 e=int2(word.xy*page+g);
    Ice o=(Ice)0;
    float2 xz=origin+pitch*(float2(e)/across_-.5);
    o.p=float3(xz.x,0,xz.y);
    uint v[16],any_=0;
    [unroll]for(uint a=0;a<16;++a){
        uint c_=crumbAt(e+int2(a&3u,a>>2)-2);
        v[a]=c_==~0u?0:crumbs[c_==~0u?0:c_];any_|=v[a];
    }
    [branch]if(!any_){o.clip=asfloat(0x7fc00000u);return o;}       // no picture of a triangle that has it
    float2 h_=clamp(float2(e)/across_-.5,0,float2(extent)-1.001);
    uint2 p=uint2(h_);float2 f=h_-p;
    float ground=0,wet=0,flood_=0,all_=0,grit=0,hail=0,dirt=0,pores=0,crack=0,below=0,most=0,rot=0;float2 run=0;
    float top[4],low[4],mean_=0,wets=0;bool has_[4];
    [unroll]for(uint k=0;k<4;++k){
        uint j=at(p+uint2(k&1u,k>>1));Cell c=cell(j);
        float up=levelAt(j),l=live[j],h=water(j);
        low[k]=l;top[k]=l;has_[k]=up>.004;
        if(has_[k]){top[k]+=up;mean_+=top[k];wets+=1;}
        float w=((k&1u)?f.x:1-f.x)*((k>>1)?f.y:1-f.y);
        ground+=w*l;
        if(h>.03){flood_+=w*(l+h+(c.ice>0?(c.ground?c.ice+c.grit:.917*c.ice):0));wet+=w;}
        // Of the columns that have ice, each by its share.
        float s=(w+1.e-5)*step(.004,c.ice);
        all_+=s;run+=s*c.run;dirt+=s*c.dirt;pores+=s*c.pores;crack+=s*c.crack;grit+=s*c.grit;hail+=s*c.hail;below+=s*(c.ground?0:h);most+=s*c.ice;rot+=s*c.rot;
    }
    float part_=1/max(all_,1.e-6);
    run*=part_;dirt*=part_;pores*=part_;crack*=part_;grit*=part_;hail*=part_;below*=part_;most*=part_;rot*=part_;
    [unroll]for(uint t=0;t<4;++t)if(!has_[t]&&wets>0)top[t]=min(top[t],mean_/wets);
    float2 lie=clamp(float2(lerp(top[1]-top[0],top[3]-top[2],f.y),lerp(top[2]-top[0],top[3]-top[1],f.x))/pitch,-4,4);
    float2 hill=float2(lerp(low[1]-low[0],low[3]-low[2],f.y),lerp(low[2]-low[0],low[3]-low[1],f.x))/pitch;
    float level=lerp(lerp(top[0],top[1],f.x),lerp(top[2],top[3],f.x),f.y);
    // Heights over the slope of the whole, so that a hillside is no staircase.
    const float cell_=pitch/across_;
    static const float weigh[4]={.125,.375,.375,.125},turn[4]={-.25,-.25,.25,.25};
    float sum=0,floats=0,high=0;float2 dSum=0,dHigh=0;
    [unroll]for(uint b=0;b<16;++b){
        uint x=b&3u,z=b>>2;
        uint is_=min(v[b]>>12,2u),when=v[b]&4095u;
        float there=is_?1:0;
        // It spreads to its full width in a fifth of a second.
        if(when)there*=smoothstep(0,12,float((tick()+4080u-when)%4080u));
        float r=(is_==2u?heightOf(v[b])-groundY:level+dot(lie,(float2(x,z)-1.5)*cell_))-dot(lie,(float2(x,z)-1.5)*cell_);
        float w=weigh[x]*weigh[z]*there;float2 d=float2(turn[x]*weigh[z],weigh[x]*turn[z])*there;
        sum+=w;high+=w*r;dSum+=d;dHigh+=d*r;if(is_==1u)floats+=w;
    }
    float part=floats/max(sum,1.e-4);
    high/=max(sum,1.e-4);
    float2 rise=(dHigh-high*dSum)/max(sum,.05)/cell_+lie;
    bool stands=sum>=.5;
    float foot=lerp(ground-.22,max(ground-.22,level-most),part);
    float y=stands?high:min(foot,high);
    if(sum>.03&&sum<.97){
        float steep=max(length(dSum),.12);
        xz+=normalize(dSum+1.e-5)*clamp((.5-sum)/steep,-.75,.75)*cell_;
    }
    o.slope=float3(clamp(rise,-6,6),sum);
    o.body=float4(lerp(max(-.2,y-ground),most,part),grit,1-part,below);
    o.loose=float2(hail,rot);o.made=float4(run,dirt,pores);
    o.p=float3(xz.x,groundY+y+(stands?(1-part)*grit:0),xz.y);
    o.crack=float2(crack,groundY+high+(1-part)*grit);
    // Whoever has the surface is the only one to be seen there: ice that reaches
    // the level goes before the ripples of the water, ice below it does not.
    float surface=wet>.01?flood_/wet:-1.e4,has=saturate((y+.14-surface)/.06);
    float3 to=normalize(eye-o.p);
    o.clip=mul(float4(o.p+to*(.55*has),1),VP);
    float4 real_=mul(float4(o.p,1),VP);
    o.clip=float4(real_.xy*o.clip.w/real_.w,o.clip.zw);
    return o;
}

// ---------------------------------------------------------------------------
// AI_NAV_CROWN_ICE_PICTURE. Everything in it goes round: it is laid out as tiles.
float2 round_(float2 c,float2 n){return c-n*floor(c/n);}
float ring(float2 p,float2 n,float seed){
    p*=n;
    float2 c=floor(p),f=p-c;f=f*f*(3-2*f);
    float2 a=round_(c,n)+seed,b=round_(c+1,n)+seed;
    return lerp(lerp(hash(a),hash(float2(b.x,a.y)),f.x),lerp(hash(float2(a.x,b.y)),hash(b),f.x),f.y);
}
float rings(float2 p,float2 n,float seed){return .5*ring(p,n,seed)+.27*ring(p,2*n,seed+7)+.15*ring(p,4*n,seed+13)+.08*ring(p,8*n,seed+29);}
// Long cracks, lines that close on themselves around the tile, each there for a
// part of its run only.
float seam_(float2 p,float2 way,float seed,float thick){
    float apart=wide_/length(way);
    float f=dot(p,way)+seed*.37+.10*ring(p,3,seed)+.012*ring(p,24,seed+3)+.0025*ring(p,96,seed+5);
    float off=abs(frac(f)-.5)*apart,there=smoothstep(.46,.62,ring(p,5,seed+11));
    thick*=.4+1.2*ring(p,37,seed+17);
    return there*(exp(-off*off/(thick*thick))+.16*exp(-off*5)*rings(p,64,seed));
}
float cells_(float2 p,float n,out float id){
    p*=n;
    float2 c=floor(p),f=p-c,near=0;float best=8;id=0;
    [unroll]for(int k=0;k<9;++k){
        float2 o=float2(k%3-1,k/3-1),w=round_(c+o,n),r=o+hash2(w)-f;
        float d=dot(r,r);if(d<best){best=d;near=o;id=hash(w+17.7);}
    }
    float2 mine=near+hash2(round_(c+near,n))-f;
    float edge=8;
    [unroll]for(int j=0;j<9;++j){
        float2 o=near+float2(j%3-1,j/3-1),r=o+hash2(round_(c+o,n))-f,d=r-mine;
        if(dot(d,d)>1.e-4)edge=min(edge,dot(.5*(mine+r),normalize(d)));
    }
    return edge*wide_/n;
}
float relief(float2 p){return rings(p,10,1)+.22*(.6*ring(p,64,3)+.4*ring(p,128,5));}
// Bent, of every width, strong here and weak there: at even distances they were a
// ploughed field on each floe.
float streaks(float2 p){
    float much=.25+1.5*smoothstep(.35,.75,ring(p,float2(9,7),55));
    p.x+=.075*(ring(p,float2(5,9),51)-.5)+.020*(ring(p,float2(19,31),53)-.5);
    p.y+=.06*(ring(p,float2(7,5),57)-.5);
    return much*(.46*ring(p,float2(37,9),2)+.32*ring(p,float2(83,21),4)+.22*ring(p,float2(171,47),6));
}
[numthreads(8,8,1)]
void PaintCS(uint3 d:SV_DispatchThreadID){
    [branch]if(kind){
        // The next size down.
        int3 q=int3(d.xy*2,0);
        outGlass[d.xy]=.25*(glass.Load(q)+glass.Load(q+int3(1,0,0))+glass.Load(q+int3(0,1,0))+glass.Load(q+int3(1,1,0)));
        outCreases[d.xy]=.25*(creases.Load(q)+creases.Load(q+int3(1,0,0))+creases.Load(q+int3(0,1,0))+creases.Load(q+int3(1,1,0)));
        return;
    }
    float2 p=(d.xy+.5)/count;
    float id,hair=cells_(p,12,id);
    float sheet=seam_(p,float2(2,1),2.1,.034)+seam_(p,float2(-1,3),9.8,.018)+seam_(p,float2(3,-2),17.5,.018)+seam_(p,float2(-4,-1),23.2,.012);
    sheet+=.55*exp(-hair*hair/(.011*.011))*step(.5,id)*smoothstep(.35,.65,ring(p,4,31));
    sheet=saturate(sheet)*(.55+.6*ring(p,44,37));
    float2 c=p*30,o=floor(c),w=round_(o,30),r=c-o-.25-.5*hash2(w);
    float few=hash(w+5.3),size=.02+.24*few*few*few+.10*step(.62,ring(p,9,41))*step(.45,few);
    float bubble=smoothstep(size,size*.72,length(r)+.05*ring(p,180,43))*step(.09,size)*(.30+.55*ring(p,270,47));
    outGlass[d.xy]=float4(saturate(sheet),saturate(bubble),rings(p,10,1),.6*ring(p,64,3)+.4*ring(p,128,5));
    const float e=1./count,m=2*e*wide_;
    outCreases[d.xy]=clamp(float4(relief(p+float2(e,0))-relief(p-float2(e,0)),relief(p+float2(0,e))-relief(p-float2(0,e)),
        streaks(p+float2(e,0))-streaks(p-float2(e,0)),streaks(p+float2(0,e))-streaks(p-float2(0,e)))/m/float4(4,4,8,8),-1,1);
}
float folds(float2 p,float wide){            // octaves that a pixel can still show
    float4 seen=saturate(1.6-wide*float4(1,2.07,4.3,8.9)*2.2);
    return dot(float4(.5,.27,.15,.08)*seen,float4(noise(p),noise(p*2.07+7.3),noise(p*4.3+1.7),noise(p*8.9+4.1))-.5)+.5;
}
// Slope of long folds that run along `d` (streaks of the picture, turned), for
// sixteen ways and two of them blended: a way that turned from pixel to pixel
// would throw the pattern about.
float2 along(float3 p,float3 px,float3 py,float2 way,float size,float fall){
    float a=atan2(way.y,way.x)*2.546479,k=floor(a);float2 sum=0;
    [unroll]for(uint j=0;j<2;++j){
        float2 d;sincos((k+j)*.3926991,d.y,d.x);
        float2 s=float2(-d.y,d.x);
        float3 u=float3(s.x,0,s.y)*size/wide_,v=float3(d.x,fall,d.y)*size/wide_;
        float2 c=creases.SampleGrad(tiled,float2(dot(p,u),dot(p,v))+round_(k+j,16)*.37,float2(dot(px,u),dot(px,v)),float2(dot(py,u),dot(py,v))).zw*8*size;
        sum+=lerp(1-smoothstep(0,1,a-k),smoothstep(0,1,a-k),j)*(s*c.x+d*c.y);
    }
    return sum;
}
// What the ray meets in ice with a level top (n = 1.31): sheets of cracks, bubbles,
// and the milk of air that the frost has caught. `at_`: where in the picture.
// How much of the water's ripples the ice has kept: a patch here and there. Most of
// a frozen sheet is smooth.
float ripples(float2 at_,float2 gx,float2 gy,float ran){
    return .010*smoothstep(.35,1.2,ran)*min(ran,5.)*smoothstep(.50,.72,glass.SampleGrad(tiled,at_*.55+.19,gx*.55,gy*.55).z);
}
struct Body {float3 colour;float alpha,rough,white;};
Body into(float2 at_,float2 gx,float2 gy,float3 n,float3 v,float3 l,float shade,float thick,float ground,float lean,float ran,float pores,float soil,float crack,float below,float4 here){
    Body o;
    float3 in_=refract(-v,float3(0,1,0),1/1.31);
    float2 slant=in_.xz/max(.35,-in_.y);
    float wide1=glass.SampleGrad(tiled,at_*.3+.31,gx*.3,gy*.3).z,wide2=glass.SampleGrad(tiled,at_*1.37+.12,gx*1.37,gy*1.37).z;
    float milk=lerp(.05,.62,ground*saturate(.35+lean))+.20*smoothstep(.55,.80,wide1);
    // Air that a fast current had beaten in, and crystals that still swim in their water.
    milk+=.30*smoothstep(1.5,5.,ran)*(.4+.9*wide2)+.25*pores;
    float white=0,through=1,deep=clamp(thick,0,1.6);
    // Ice that stands on the ground is milky: what lies deeper in it does not show.
    uint sheets=ground>.5?2:4;
    [loop]for(uint k=0;k<sheets;++k){
        float2 q=at_+slant*((k+.35)/sheets*deep)/wide_;
        float2 s=glass.SampleGrad(tiled,q,gx,gy).xy;
        // Struck: crushed white where the blow fell, long cracks further off.
        [branch]if(crack>.02&&k<2)s.x+=saturate(1.5*crack)*(glass.SampleGrad(tiled,q*2.3+.2*k,gx*2.3,gy*2.3).x+.5*crack*crack*here.w);
        float a=saturate((s.x*exp(-.35*float(k))+.8*s.y*(1-ground)*exp(-.25*float(k)))*(k?1:1.3));
        white+=through*a;through*=1-a;
    }
    float haze=1-exp(-milk*deep*1.9);
    white+=through*haze*.55;through*=1-haze*.55;
    // What still comes up from below is teal, the deeper the more so.
    float path=deep/max(.3,-in_.y);
    float solid=1-exp(-path*(1.1+1.6*milk));                   // how much of the scene below is lost
    float key=saturate(.25+.75*dot(n,l))*shade;
    float3 sky=heaven(n)*.95;
    float3 light=.31831*keyLight*key*1.25+sky*.62;
    float3 inner=lerp(float3(.010,.075,.092),float3(.07,.235,.27),saturate(milk*1.4))*light*1.55*(1-.35*saturate(below/4)*(1-ground));
    // Soil that the water carried froze in it: brown, and not to be looked through.
    float mud=1-exp(-soil*170*max(deep,.25));
    inner=lerp(inner,lerp(float3(.105,.078,.050),float3(.215,.170,.115),wide2)*light,mud*.9);
    solid=lerp(solid,1,mud*.9);
    float3 snow=lerp(float3(.80,.86,.90),float3(.56,.50,.41),.75*mud)*light*.92;
    // Hoarfrost and drifts lie on top in patches, more on what is flat.
    float drift=smoothstep(.62,.80,glass.SampleGrad(tiled,at_*.44+.77,gx*.44,gy*.44).z+.10*here.w)*saturate(1-1.6*lean);
    white=saturate(white+through*drift*.75);
    o.colour=inner*solid+snow*white;
    o.alpha=saturate(max(solid*(.86+.14*milk),white));
    o.rough=lerp(.10,.36,saturate(milk+drift+ground*.35));o.white=white;
    return o;
}
// Full of drained pores it scatters, and is white. Gives how much of it is.
float weathered(inout float3 colour,out float3 light,float3 n,float3 l,float shade,float soil,float rot,float4 here,float least){
    float crust=max(least,saturate(.46+.75*(here.z-.35)+.25*(here.w-.5))*saturate(2*rot));
    light=.31831*keyLight*saturate(.12+.88*dot(n,l))*shade*1.25+heaven(n)*.62;
    colour=lerp(colour,lerp(float3(.78,.84,.88),float3(.56,.50,.41),.8*(1-exp(-soil*90)))*light,crust);
    return crust;
}
// Its wet face at a slant.
float3 mirrored(float3 n,float3 v,float3 l,float rough,float shade){
    float fresnel=.02+.98*pow(1-saturate(dot(n,v)),5);
    float nh=saturate(dot(n,normalize(l+v))),a2=rough*rough;a2*=a2;
    float d=nh*nh*(a2-1)+1;
    float spark=min(24,a2/(3.14159*d*d))*.25*shade*saturate(dot(n,l));
    return heaven(reflect(-v,n))*fresnel*(1-.6*rough)+keyLight*spark*(.04+fresnel);
}
// Cracks that run around the plates before they come away (Holds and Seed in
// CrownElements.cpp): x how dark the gap is, y how white its rims are. They begin
// at some place of an edge and go on from there until the ring is closed.
float2 parting(float2 p,float rot,float aa){
    p+=.16*(glass.SampleLevel(tiled,p*.9/wide_,1).z-.5)+.05*(glass.SampleLevel(tiled,p*1.7/wide_+.3,1).w-.5);
    float2 at_=(p-origin)/pitch;
    int2 c=int2(floor((at_+.5)*.5));
    float2 mid[9];float need[9],near_=1.e9;uint own=0;
    [unroll]for(uint k=0;k<9;++k){
        int2 o=c+int2(int(k%3)-1,int(k/3)-1);
        uint h=(uint(o.x)*73856093u)^(uint(o.y)*19349663u);
        h*=2654435761u;h^=h>>15;h*=2246822519u;h^=h>>13;
        mid[k]=2*float2(o)+.5+1.3*(float2(h&255u,(h>>8)&255u)/255.-.5)-at_;
        need[k]=.34+.42*((h>>16)&255u)/255.;
        float r=dot(mid[k],mid[k]);if(r<near_){near_=r;own=k;}
    }
    float edge=9,most=1;
    [unroll]for(uint j=0;j<9;++j)if(j!=own){
        float2 d=mid[j]-mid[own];
        float r=dot(.5*(mid[j]+mid[own]),normalize(d+1.e-6))*pitch;
        if(r<edge){edge=r;most=min(need[j],need[own]);}
    }
    float far_=rot/most,start=.10+1.15*saturate(1.6*glass.SampleLevel(tiled,p*.16/wide_+.57,1).z-.3);
    float there=saturate((far_-start*.8)*7),wide=.010+.055*saturate((far_-.55)*2.2);
    float drawn=max(wide,.7*aa);
    return there*float2((1-smoothstep(drawn*.6,drawn*1.2,edge))*min(1.,wide/drawn*1.3),exp(-edge*(14-8*saturate(far_)))*.75);
}
// Where it broke: upright, a white rim of snow and frost, clear and teal below it
// with the long crystals that it is made of and flat bubbles in rows, and what
// froze to the bed is brown with it (photographs of stranded river ice). `along`
// the wall and `down` from its top in metres, `foot`: metres to its lower edge.
float3 broken(float along,float down,float2 gx,float2 gy,float foot,float soil,float grounded,float3 p,inout float3 n,float3 v,float3 l,float shade){
    float2 q=float2(along,down)/wide_;
    float long_=glass.SampleGrad(tiled,q*float2(2.4,.45)+.13,gx*float2(2.4,.45),gy*float2(2.4,.45)).z;
    float rows=glass.SampleGrad(tiled,q*float2(.35,3.1)+.41,gx*float2(.35,3.1),gy*float2(.35,3.1)).z;
    float2 rough_=creases.SampleGrad(tiled,q*1.6,gx*1.6,gy*1.6).xy*4;
    float3 side=normalize(float3(-n.z,0,n.x)+1.e-4);
    n=normalize(n+.10*(side*rough_.x+float3(0,1,0)*rough_.y)+side*(long_-.5)*.7);
    float cap=1-smoothstep(.03,.17,down+.16*(long_-.5));
    float white=saturate(cap*.9+.30*smoothstep(.56,.72,rows)+.18*smoothstep(.6,.8,long_));
    float3 light=.31831*keyLight*(saturate(dot(n,l))*.9+.18)*shade*1.25+heaven(n)*.70;
    float3 clear_=lerp(float3(.035,.19,.23),float3(.19,.47,.52),saturate(long_*1.1-.05+.25*exp(-down*2)));
    float mud=saturate(1-exp(-soil*150)+.75*grounded*(1-smoothstep(.05,.40,foot+.25*(rows-.5))));
    clear_=lerp(clear_,lerp(float3(.10,.075,.05),float3(.23,.18,.12),long_),mud*.85);
    float3 colour=lerp(clear_,lerp(float3(.80,.86,.90),float3(.56,.50,.41),.6*mud),white)*light;
    // Light that has come through from the far side.
    colour+=clear_*pow(saturate(dot(-v,l)*.5+.5),3)*shade*.55*keyLight*(1-white)*(1-mud);
    float fresnel=.03+.97*pow(1-saturate(dot(n,v)),5);
    return colour+heaven(reflect(-v,n))*fresnel*.6+keyLight*pow(saturate(dot(n,normalize(l+v))),60)*.30*shade;
}
float4 IcePS(Ice i):SV_Target {
    float3 p=i.p;
    float thick=i.body.x,grit=i.body.y,ground=i.body.z;
    if((ground>.5)!=((kind&1u)!=0))discard;            // what stands on the ground goes under the water, plates over it
    float3 px=ddx(p),py=ddy(p);
    float2 at_=p.xz/wide_,gx=px.xz/wide_,gy=py.xz/wide_;
    float4 here=glass.SampleGrad(tiled,at_,gx,gy);
    float cover=saturate(thick*i.loose.x/.028);
    // Its edge: where a plate broke, or where it runs out on the ground.
    float rim=ground>.5?thick-.025-.05*here.w:thick-.006-.02*here.w;
    if(rim<0&&cover<.01)discard;
    // The wall at its end: much steeper than the top is there.
    float3 face=normalize(cross(py,px));face*=face.y<0?-1:1;
    [branch]if(dot(face,normalize(float3(-i.slope.x,1,-i.slope.y)))<.55&&i.crack.y-p.y>.03){
        float3 v_=normalize(eye-p),l_=normalize(sun.xyz);
        if(dot(face,v_)<0)face=-face;
        float2 t=normalize(float2(-face.z,face.x)+1.e-4);
        float down=i.crack.y-p.y;
        return float4(broken(dot(p.xz,t),down,float2(dot(px.xz,t),-px.y)/wide_,float2(dot(py.xz,t),-py.y)/wide_,thick,i.made.z,ground,p,face,v_,l_,Sun(p,face,rcp(i.clip.w))),1);
    }
    float lean=length(i.slope.xy),steep=saturate(lean*1.3)*ground,ran=length(i.made.xy);
    float2 g=creases.SampleGrad(tiled,at_,gx,gy).xy*4*.018*(1-steep);
    [branch]if(steep>.02)g+=steep*.13*along(p,px,py,i.slope.xy,1,.8);
    // The ripples of the water, held as they were: crests across the way it ran.
    [branch]if(ran>.35&&steep<.95)g+=(1-steep)*ripples(at_,gx,gy,ran)*along(p,px,py,float2(-i.made.y,i.made.x),.6,0);
    float3 n=normalize(float3(-i.slope.x-g.x,1,-i.slope.y-g.y));
    float aa=max(.003,.6*sqrt(max(dot(px,px),dot(py,py))));
    float3 v=normalize(eye-p),l=normalize(sun.xyz);
    float far_=rcp(i.clip.w);
    float shade=Sun(p,float3(0,1,0),far_);
    Body b=into(at_,gx,gy,n,v,l,shade,thick,ground,lean,ran,i.made.w,i.made.z,i.crack.x,i.body.w,here);
    float3 colour=b.colour,sky=heaven(n)*.95;
    float alpha=b.alpha;
    [branch]if(i.loose.y>.02&&ground+i.body.x>.1){
        float3 light;float2 gap=parting(p.xz,i.loose.y,aa);
        float crust=weathered(colour,light,n,l,shade,i.made.z,i.loose.y,here,gap.y);
        colour=lerp(colour,float3(.012,.075,.095)*light,gap.x*.92);
        alpha=max(alpha,max(crust,gap.x));
    }
    // Soil on it.
    float dirt=saturate(grit/.05)*smoothstep(.0,.35,grit*9+here.w-.55);
    float3 earth=lerp(float3(.17,.118,.072),float3(.30,.225,.145),here.w)*(.31831*keyLight*saturate(dot(n,l))*shade+sky*.5);
    // The surface itself: a wet mirror at a slant.
    float grazing=1-saturate(dot(n,v));
    float fresnel=.02+.98*pow(grazing,5);
    float3 mirror=mirrored(n,v,l,b.rough,shade);
    colour+=mirror*(1-dirt);
    alpha=saturate(alpha+fresnel*(1-alpha));
    // On the ground it is a body: what lies behind it does not show.
    alpha=lerp(alpha,1,ground*saturate(thick/.30));
    colour=lerp(colour,earth,dirt);alpha=lerp(alpha,1,dirt);
    float edge=saturate(rim/.07);
    colour*=edge;alpha*=edge;
    // Hail that has fallen on it, or on the grass: stones one by one as long as
    // a pixel can hold one, a white cover of the same density further away.
    [branch]if(cover>.01){
        float2 g_=p.xz/.13,o=floor(g_),best=0;
        float nearest=9,who=0;
        [unroll]for(int s=0;s<9;++s){
            float2 c=o+float2(s%3-1,s/3-1);
            float2 e=(g_-c-.5-.36*(hash2(c)*2-1))/(.30+.24*hash(c+3.3));
            float r=dot(e,e);
            if(r<nearest){nearest=r;best=e;who=hash(c+9.1);}
        }
        float sharp=saturate(1.7-aa/.035),is=nearest<1&&who<cover*1.02?1:0;
        float bed=smoothstep(.45,1,cover);            // more of them lie below
        float on=lerp(cover*.92,max(is,bed),sharp);
        float3 ball=normalize(lerp(float3(-i.slope.x,1,-i.slope.y),float3(best.x,sqrt(max(.05,1-nearest)),best.y),sharp*is));
        float dark=lerp(1,is>0?1:.45,sharp);
        float3 white_=float3(.76,.82,.88)*(.31831*keyLight*(saturate(dot(ball,l))+.10)*1.15*shade+heaven(ball)*.72)*dark
            +pow(saturate(dot(ball,normalize(l+v))),50)*.9*sharp*is*shade*keyLight*.35;
        colour=lerp(colour,white_,on);alpha=lerp(alpha,1,on);
    }
    return float4(colour,alpha);
}

// ---------------------------------------------------------------------------
// AI_NAV_CROWN_ELEMENTS_SLUSH. Crystals in water that still runs: needles and
// feathers that drift with it, more and more of them, until they meet and it is a
// white, wet crust; what sets under it is drawn as ice. `thick` runs from 0 to 1
// and is even between columns, so that the front is a line through the pattern
// and never the side of a column.
struct Slush {float4 clip:SV_POSITION;float3 p:TEXCOORD0;float2 thick:TEXCOORD1;float2 run:TEXCOORD2;float2 slope:TEXCOORD3;};
float field_(uint k,uint i){return field.y?asfloat(flood.Load(4*(k*field.z+i))):0;}
Slush SlushVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint quad=id/6,corner=id%6;
    uint2 q=uint2(quad%32,quad/32)+uint2(corner==1||corner==2||corner==4,corner==2||corner==4||corner==5);
    uint2 base=things.Load2(8*instance)*16;
    uint2 p=min(base+q/2,extent-2);float2 f=(float2(base*2+q)-float2(p*2))/2;
    float y[4],t[4],w[4];float2 r[4];float sum=0,level=0;
    [unroll]for(uint k=0;k<4;++k){
        uint i=at(p+uint2(k&1u,k>>1));
        Cell c=cell(i);
        w[k]=water(i);t[k]=((map[i].w>>8)&255u)/255.;
        if(!c.ground&&c.ice>.004)t[k]=0;                       // a sheet lies on it
        y[k]=groundY+live[i]+(c.ground?c.ice+c.grit:0)+w[k];
        r[k]=w[k]>.004?float2(field_((field.y>>8)&255u,i),field_((field.y>>16)&255u,i)):0;
        if(w[k]>.02){sum+=1;level+=y[k];}
    }
    // Where there is no water it goes on level: the depth test ends it.
    [unroll]for(uint m=0;m<4;++m)if(w[m]<=.02&&sum>0)y[m]=min(y[m]+.02,level/sum);
    Slush o;
    o.p=float3(origin.x+pitch*(p.x+f.x),lerp(lerp(y[0],y[1],f.x),lerp(y[2],y[3],f.x),f.y)+.03,origin.y+pitch*(p.y+f.y));
    o.thick=float2(lerp(lerp(t[0],t[1],f.x),lerp(t[2],t[3],f.x),f.y),lerp(lerp(w[0],w[1],f.x),lerp(w[2],w[3],f.x),f.y));
    o.run=lerp(lerp(r[0],r[1],f.x),lerp(r[2],r[3],f.x),f.y);
    o.slope=float2(lerp(y[1]-y[0],y[3]-y[2],f.y),lerp(y[2]-y[0],y[3]-y[1],f.x))/pitch;
    float3 v=normalize(eye-o.p);
    o.clip=mul(float4(o.p+v*.45,1),VP);                         // the ripples do not stand up through it
    float4 real_=mul(float4(o.p,1),VP);
    o.clip=float4(real_.xy*o.clip.w/real_.w,o.clip.zw);
    return o;
}
// Needles: long cells in three directions. 1 on their middle line.
float needles(float2 p){
    float best=0;
    [unroll]for(uint k=0;k<3;++k){
        float2 d;sincos(k*1.0472+.35,d.y,d.x);
        float2 q=float2(dot(p,d)*.55,dot(p,float2(-d.y,d.x))*3.1)+k*19.7;
        float2 c=floor(q),f=q-c-.5;
        float h=hash(c);
        best=max(best,saturate(1-abs(f.y+.4*(h-.5))*3.2)*saturate(1.5-abs(f.x)*3)*step(.25,h));
    }
    return best;
}
float crystals(float2 p,float thick){
    // Low where the first ones come: threads of needles, in drifts.
    float late=.50*(1-needles(p*2.3))+.30*(1-needles(p*.9+5))+.42*noise(p*.42+3)-.10*noise(p*6.1);
    return smoothstep(0,.22,thick*1.25-late);
}
float4 SlushPS(Slush i):SV_Target {
    float thick=i.thick.x;
    if(thick<.01||i.thick.y<.05)discard;
    // Where it has set there is no water for them.
    float2 g_=((i.p.xz-origin)/pitch+.5)*across_-.5,f_=frac(g_);float set_=0;
    [unroll]for(uint k_=0;k_<4;++k_){
        uint a_=crumbAt(int2(floor(g_))+int2(k_&1u,k_>>1)),v_=a_==~0u?0:crumbs[a_==~0u?0:a_];
        if(v_>>12==1u||(v_>>12>1u&&heightOf(v_)>i.p.y-.30))set_+=((k_&1u)?f_.x:1-f_.x)*((k_>>1)?f_.y:1-f_.y);
    }
    if(set_>.8)discard;
    // It drifts with the water: two pictures of it that take turns.
    float a=frac(clock*.6),b=frac(clock*.6+.5);
    float2 run=i.run*(1/.6);
    float lie=lerp(crystals(i.p.xz-run*b+7.7,thick),crystals(i.p.xz-run*a,thick),1-abs(2*a-1));
    lie=saturate(lie+smoothstep(.75,1,thick)*.55);
    lie*=1-smoothstep(.35,.8,set_);
    float3 n=normalize(float3(-i.slope.x,1,-i.slope.y)+float3(noise(i.p.xz*5.1)-.5,0,noise(i.p.xz*5.1+9)-.5)*.35*lie);
    float3 v=normalize(eye-i.p),l=normalize(sun.xyz);
    float shade=Sun(i.p,float3(0,1,0),rcp(i.clip.w));
    float3 light=.31831*keyLight*(.25+.75*saturate(dot(n,l)))*shade*1.25+heaven(n)*.60;
    // Wet and blue between the needles, white on them.
    float2 drift=i.p.xz-run*a;
    float grain_=needles(drift*1.7+3)*.6+.7*folds(drift*1.3);
    float3 colour=lerp(float3(.24,.50,.56),float3(.70,.90,.97),saturate(.25+.55*thick*grain_+.35*grain_))*light;
    float alpha=lie*lerp(.40,.75,thick)*smoothstep(.05,.18,i.thick.y);
    float grazing=1-saturate(dot(n,v));
    colour+=heaven(reflect(-v,n))*(.02+.98*pow(grazing,5))*.6;
    return float4(colour*alpha,alpha);
}

// ---------------------------------------------------------------------------
// Soot and frost on whatever stands in a column: over the lit picture, by the
// depth that is there. Blend: source + scene * source alpha.
struct Screen {float4 clip:SV_POSITION;float2 uv:TEXCOORD0;};
Screen ScreenVS(uint id:SV_VertexID){
    Screen o;o.uv=float2((id<<1)&2,id&2);
    o.clip=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
    return o;
}
// Fine grain without rows or columns; each octave turned, and gone where a
// pixel covers more than it.
float grain(float2 p,float wide){
    float sum=0,all=0,w=1;
    [unroll]for(uint k=0;k<4;++k){
        const float seen=w*saturate(1.6-wide*2);
        sum+=seen*noise(p);all+=seen;
        p=float2(.80*p.x-.60*p.y,.60*p.x+.80*p.y)*2.13+float2(17.3,5.1);wide*=2.13;w*=.72;
    }
    return all>.01?sum/all:.5;
}
// AI_NAV_CROWN_ELEMENTS_CRUST. Mud that has come to rest (Column::mud). It is the
// brown of the flow that it was while its pores are full; as they drain it stays dark
// for long and then turns pale quickly, by the exponential law of wet soil (Lobell and
// Asner 2002), in patches, from the thin rim inwards. Dry, it has shrunk and is cracked
// into plates some three times as wide as it is thick. Its edge is a blunt step.
struct Lie {float thick,full;float2 slope;};
Lie lieAt(float2 g){                       // quadratic B-spline: none of the 3 m columns shows
    int2 c=int2(g+.5);float2 f=g-c;
    float3 wx=float3(.5*(.5-f.x)*(.5-f.x),.75-f.x*f.x,.5*(.5+f.x)*(.5+f.x)),dx=float3(f.x-.5,-2*f.x,f.x+.5);
    float3 wz=float3(.5*(.5-f.y)*(.5-f.y),.75-f.y*f.y,.5*(.5+f.y)*(.5+f.y)),dz=float3(f.y-.5,-2*f.y,f.y+.5);
    Lie o;o.thick=o.full=0;o.slope=0;
    [unroll]for(uint k=0;k<9;++k){
        uint2 n=uint2(k%3u,k/3u);uint j=at(uint2(c+int2(n)-1));
        uint4 v=map[j];
        float thick=v.x&0xffffu?0:((v.z>>16)&255u)*(1.5/255.),w=wx[n.x]*wz[n.y];
        o.thick+=w*thick;o.full+=w*thick*(v.z>>24)*(1./255.);
        o.slope+=live[j]*float2(dx[n.x]*wz[n.y],wx[n.x]*dz[n.y]);
    }
    o.full/=max(1.e-4,o.thick);o.slope/=pitch;
    return o;
}
// Distance to the edge of the plate that this is in. Its middle keeps off the rim of
// its square, so that the nearest one is always among the nine (walls() can miss it).
float plates(float2 p){
    float2 c=floor(p),f=p-c,near=0;float best=8;
    [unroll]for(int k=0;k<9;++k){
        float2 o=float2(k%3-1,k/3-1),r=o+.16+.68*hash2(c+o)-f;
        float d=dot(r,r);if(d<best){best=d;near=o;}
    }
    float2 mine=near+.16+.68*hash2(c+near)-f;
    float edge=8;
    [unroll]for(int j=0;j<9;++j)if(j!=4){
        float2 o=near+float2(j%3-1,j/3-1),r=o+.16+.68*hash2(c+o)-f;
        edge=min(edge,dot(.5*(mine+r),normalize(r-mine)));
    }
    return max(0,edge);
}
float crustRag(float2 q,float thick){return thick+saturate(thick/.06)*(.16*(folds(q*.7+3)-.5)+.05*(noise(q*3.1+11)-.5));}
// Height over the ground that it covers, m; its first part: 0 beside it, 1 on it.
float2 crustTop(float2 q,float thick,float wide){
    float s=saturate((crustRag(q,thick)-.035)/.20),lip=s*s*(3-2*s);
    float h=.13*lip+lip*(.17*noise(q*.55+9.1)+.08*noise(q*1.7+31.7)+.050*noise(q*4.6+3.3)*(1-smoothstep(.05,.14,wide))+.020*noise(q*13+71)*(1-smoothstep(.025,.06,wide)));
    return float2(s,h);
}
// Colour, and how much of what is there it covers.
float4 crust(float3 p,float up,Lie m){
    float2 q=p.xz;
    float far_=mul(float4(p,1),VP).w,wide=max(length(ddx(q)),length(ddy(q)));
    float2 here=crustTop(q,m.thick,wide);
    float cover_=smoothstep(.02,.16,here.x)*(1-smoothstep(.06,.30,up+.12*(noise(float2(q.x+q.y,p.y)*2.3)-.5)));
    if(cover_<.004)return 0;
    float e=max(.05,.7*wide);
    float2 rise=float2(crustTop(q+float2(e,0),m.thick,wide).y,crustTop(q+float2(0,e),m.thick,wide).y)-here.y;
    float relief=saturate((here.y/max(.05,here.x)-.13)*4.6);
    // How wet it is right here: hollows keep their water longest.
    float spot=.6*folds(q*.42+19)+.4*noise(q*1.9+5)-.35*(relief-.5);
    float full=saturate(1.6*m.full-.3+.6*(spot-.5)),wet=(1-exp(-5*full))*1.0068;
    float open=smoothstep(.40,.95,1-full)*smoothstep(.04,.10,m.thick);
    float gap=0,rim=0;
    [branch]if(open>.01&&wide<.12){
        float size=clamp(3*m.thick,.45,2.8),level=log2(size/.45),k=floor(level),t=level-k;
        [unroll]for(uint j=0;j<2;++j){
            float cell_=.45*exp2(k+j),part=j?t:1-t;
            float2 r=q/cell_+13.7*(k+j);
            float to=plates(r+.24*(float2(noise(r*2.1),noise(r*2.1+7))-.5)+.09*(float2(noise(r*6.3+3),noise(r*6.3+19))-.5))*cell_;
            float broad=.030*cell_*open*smoothstep(0,.5,part);
            gap=max(gap,(1-smoothstep(.4*broad,.6*broad+max(.008,wide),to))*broad/(broad+.6*wide+1.e-4));
            rim=max(rim,(1-smoothstep(0,.12*cell_,to))*open*part);
        }
        gap*=1-smoothstep(.06,.12,wide);
    }
    float3 n=normalize(float3(-m.slope.x-1.3*rise.x/e,1,-m.slope.y-1.3*rise.y/e));
    float3 v=normalize(eye-p),l=normalize(sun.xyz);
    float shade=lerp(1,Sun(p,float3(0,1,0),far_),saturate(sun.w));
    float fine=grain(q*6+2,wide*6);
    float3 pale=float3(.362,.268,.180)*(.80+.40*fine)*(.90+.2*spot)*(1+.10*rim);
    float3 dark=float3(.162,.092,.048)*(.62+.85*relief)*(.74+.52*fine);
    float3 body_=lerp(pale,dark,wet)*(1-.62*gap);
    float3 colour=body_*(lerp(float3(.275,.315,.385),float3(.39,.50,.65),wet)*(.72+.28*relief)+lerp(.318,.28,wet)*keyLight*saturate(dot(n,l))*shade);
    // Water stands in the pores up to the skin: it shines, until they drain.
    float film=smoothstep(.62,1,full)*(1-gap),grazing=1-saturate(dot(n,v));
    colour+=film*(heaven(reflect(-v,n))*(.02+.28*pow(grazing,5))+keyLight*pow(saturate(dot(n,normalize(l+v))),70)*.14*shade);
    return float4(colour,cover_);
}
float4 StainPS(Screen i):SV_Target {
    float z=depth.Load(int3(i.clip.xy,0));
    if(z>=1)discard;
    float4 to=mul(float4(i.uv*float2(2,-2)+float2(-1,1),z,1),back);
    float3 p=eye+to.xyz/to.w;
    // What lies on the ground is not on who stands there.
    float3 b=p-body.xyz;
    if(b.y>.04*body.w&&b.y<1.08*body.w&&dot(b.xz,b.xz)<.16*body.w*body.w)discard;
    float2 g=(p.xz-origin)/pitch;
    if(any(g<1)||any(g>float2(extent)-2))discard;
    g=clamp(g,1,float2(extent)-2);      // the pixel goes on after a discard, and a root buffer has no bounds; lieAt also reads one before
    uint2 c=uint2(g);float2 f=g-c;
    float soot=0,frost=0,ground=0,damp=0;
    [unroll]for(uint k=0;k<4;++k){
        uint2 q=c+uint2(k&1u,k>>1);
        float w=((k&1u)?f.x:1-f.x)*((k>>1)?f.y:1-f.y);
        Cell o=cell(at(q));
        soot+=w*o.soot;frost+=w*o.frost;float h=water(at(q));damp+=w*o.damp*(1-h/(.004+h));
    }
    // The two triangles of the ground (Heightfield::Sample).
    ground=(1-max(f.x,f.y))*live[at(c)]+abs(f.x-f.y)*live[at(c+(f.y>=f.x?uint2(0,1):uint2(1,0)))]+min(f.x,f.y)*live[at(c+1)];
    float up=p.y-groundY-ground;
    Lie lie=lieAt(g);
    float4 mud=0;
    [branch]if(lie.thick>.004&&up<.5)mud=crust(p,up,lie);
    if(soot+frost+damp+mud.a<.01)discard;
    // Soil that drank is dark (AI_NAV_CROWN_ELEMENTS_MUD), and so are the clods
    // that lie on it. Under water the ground has seen to that itself.
    // It comes and goes in patches, as on a bank that drinks (SoakedSkin).
    damp=smoothstep(0,.2,1.5*(damp-.3)+.6*folds(p.xz*.38+7.3)+.4*noise(p.xz*1.17+3)-.70);
    damp*=saturate(2.6-1.4*abs(up));
    float n=folds(p.xz*1.3+p.y*.7);
    soot*=saturate(1.25-up/16);
    soot=smoothstep(.06,.50,soot+.35*(n-.5)*step(.02,soot));
    frost*=saturate(1.2-up/14);
    // On what stands upright it climbs in tongues, never as the square of a cell.
    if(up>1.2)frost-=.95*folds(float2(p.x+p.z,p.y*.6)*.42)+.05*up-.18;
    float3 n3=normalize(cross(ddy(p),ddx(p)));
    float3 lit=.31831*keyLight*.55*saturate(sun.y*.6+.4)+heaven(float3(0,1,0))*.62;
    // Straw scorched brown where the fire died, then charcoal: stubble black,
    // with flecks of grey ash that lie in drifts on what is level.
    float2 at2=p.xz+(up<1.2?0:p.y*.6);
    float wide=max(length(ddx(at2)),length(ddy(at2)));
    float fine=grain(at2*7,wide*7),clod=grain(at2*1.9+40,wide*1.9);
    // On what stands off the ground, and for pixels that hold no blade of grass,
    // it is a thin even veil: dots there would crawl over stones as they roll.
    float turf=step(up,.6)*saturate(1.5-wide*11);
    frost=smoothstep(.25,.85,frost+(.6*(n-.5)+.12*turf*(noise(p.xz*17)-.5))*saturate(frost*20));
    float level2=saturate(n3.y*n3.y)*step(up,1.2);
    // Rime sits on the tips of the grass and on every edge: it whitens them
    // and leaves what is between them as it is.
    frost*=lerp(.34,.16+.62*smoothstep(.40,.64,fine*.6+clod*.4),turf)+.12*n;
    float3 rime=float3(.86,.92,.98)*lit*frost*1.05;
    float ash=soot*level2*smoothstep(.40,.66,folds(p.xz*.55+3.7))*smoothstep(.47,.69,fine);
    float edge=smoothstep(.02,.30,soot)*(1-smoothstep(.35,.80,soot));
    float3 char_=lerp(float3(.020,.018,.016),float3(.060,.050,.040),smoothstep(.35,.75,clod*.55+fine*.45));
    char_=lerp(char_,float3(.21,.135,.055)*(.55+.9*fine),edge*level2*.8);
    char_=lerp(char_,float3(.40,.385,.37)*(.72+.45*fine),ash*.62);
    float cover_=soot*(.80+.16*smoothstep(.3,.6,clod));
    float rest=(1-cover_)*(1-frost);
    return float4(rime+char_*lit*cover_*(1-frost)+rest*mud.rgb*mud.a,rest*(1-mud.a)*(1-.42*damp));
}

// The faces of walls that are or were hot (Elements::Walls): place, degrees,
// outward, soot 0 .. 255 and cracks behind the point. Each a soft patch on what
// the depth shows there; neighbours lie a metre and a half apart.
struct Glow {float4 clip:SV_POSITION;nointerpolation float4 at:TEXCOORD0;nointerpolation float4 out_:TEXCOORD1;};
static const float glowReach=1.9;
Glow GlowVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    static const uint3 corner[6]={uint3(0,0,0),uint3(0,1,0),uint3(0,0,1),uint3(0,0,1),uint3(0,1,0),uint3(0,1,1)};
    Glow o;
    o.at=asfloat(things.Load4(32*instance));o.out_=asfloat(things.Load4(32*instance+16));
    uint side=id/6,axis=side%3;
    float3 k=float3(corner[id%6])*2-1;
    bool up=side>=3;
    k.x=up?1:-1;if(!up)k.yz=k.zy;
    k=axis==0?k:axis==1?k.zxy:k.yzx;
    o.clip=mul(float4(o.at.xyz+k*glowReach*length(o.out_.xyz),1),VP);      // the mark of an ember is a small one
    return o;
}
// What they add up to in a pixel: how black, how hot, cracks and 2 for wood, and by how much.
float4 GlowPS(Glow i):SV_Target {
    float z=depth.Load(int3(i.clip.xy,0));
    float4 to=mul(float4(i.clip.xy*screen.zw*float2(2,-2)+float2(-1,1),z,1),back);
    float3 p=eye+to.xyz/to.w,d=p-i.at.xyz;
    float wide_=length(i.out_.xyz),reach_=glowReach*wide_;
    float w=saturate(1-dot(d,d)/(reach_*reach_));
    if(z>=1||w<=0)discard;
    w*=w/1.7;
    // On the wall and what stands out of it, not on what lies far behind once it is gone.
    w*=1-smoothstep(.55,1.15,abs(dot(d,i.out_.xyz/wide_)));
    if(wide_<.95)w*=saturate(1.4-.8*noise(d.xz*9/reach_+i.at.xz));
    // What shines on a wall does not shine on the floor in front of it.
    float faces_=1;
    if(i.at.w<0)faces_=smoothstep(.25,.6,abs(dot(normalize(cross(ddy(p),ddx(p))+1.e-6),i.out_.xyz/wide_)));
    return w*float4(floor(i.out_.w)/255,abs(i.at.w)*faces_*.001,frac(i.out_.w)/.99+(i.at.w<0?2:0),1);
}

// ---------------------------------------------------------------------------
// Loose blocks: centre, half, turn, seed (12 words). Corners are pulled about
// so that no two are the same box.
// Sunlight comes down through the water to ice that is under it, and the water keeps
// the red of it: the white of a berg goes on below its waterline green and dim
// (the way from there to the eye is the water's own: crown_flood.hlsli, the same numbers).
// In water its skin hardly shows either, 1.31 against 1.33: only what is milky inside does.
// (`soak`: once water has come into its pores, that is, and that takes a second.)
float3 sunken(float3 colour,float3 p,float level,float soak){return colour*exp(-float3(.31,.092,.058)*1.9*soak*clamp(level-p.y,0,9))*lerp(1,.42,soak*smoothstep(-.02,.22,level-p.y));}
struct Block {float4 clip:SV_POSITION;float3 p:TEXCOORD0;float3 local:TEXCOORD1;nointerpolation float4 half_:TEXCOORD2;nointerpolation float4 turn:TEXCOORD3;nointerpolation float4 from:TEXCOORD4;nointerpolation float4 made:TEXCOORD5;nointerpolation float2 level:TEXCOORD9;};
float3 rotate(float4 q,float3 v){return v+2*cross(q.xyz,cross(q.xyz,v)+q.w*v);}
// A plate of seven sides out of the box that the solver moves; one that came out
// of a sheet has the outline that it had there.
float3 rim(uint k,float side,float seed,float3 half_){
    float2 r=hash2(float2(k*3.7+1.3,seed));
    float2 d;sincos((k+.55*(r.x-.5))*.8975979,d.y,d.x);
    float out_=lerp(1/max(abs(d.x),abs(d.y)),1.05,.45)*(.88+.14*r.y);
    out_*=side>0?.90+.10*r.x:1;
    return float3(d.x*out_,side*(1-(side>0?.16:.10)*r.y),d.y*out_)*half_;
}
float3 rim(uint k,float side,uint base,uint corners,float seed,float3 half_){
    if(!corners)return rim(k>=7u?0u:k,side,seed,half_);    // a side too many has no width
    uint first=k/3u,step_=k%3u;
    if(first>=corners){first=0;step_=0;}
    uint2 both=uint2(things.Load(base+80+4*first),things.Load(base+80+4*((first+1)%corners)));
    float2 a=float2(int2(both.x<<16,both.x)>>16)/32767.*2*half_.xz,b=float2(int2(both.y<<16,both.y)>>16)/32767.*2*half_.xz;
    float3 r=float3(hash2(float2(k*2.9+1.7,seed)),hash(float2(k*5.3+.7,seed+3.1)));
    float2 at_=lerp(a,b,step_/3.+(step_?.24*(r.x-.5):0)),out_=normalize(at_+1.e-4);
    // Uneven above, worn round and hollow below where the water has been at it.
    at_-=out_*(step_?.22:.05)*r.y+(side>0?0:out_*(.05+.20*r.z));
    return float3(at_.x,side*half_.y-(side>0?min(.09,.25*half_.y)*r.z:-min(.22,.5*half_.y)*r.y),at_.y);
}
// The water as it is drawn here, or far below where there is none. Not the level that
// the solver was told: that comes from a frame or two ago, and where a sheet had just
// broken the plates went dark for as long, as if they were under.
float drawnLevel(float3 p){
    float2 g_=clamp((p.xz-origin)/pitch,0,float2(extent)-1.001);
    uint2 g0=uint2(g_);float2 f_=g_-g0,sum=0;
    [unroll]for(uint m=0;m<4;++m){
        uint j=at(g0+uint2(m&1u,m>>1));Cell c_=cell(j);float deep=water(j);
        float share=((m&1u)?f_.x:1-f_.x)*((m>>1)?f_.y:1-f_.y)*step(.05,deep);
        sum+=share*float2(live[j]+deep+(c_.ground?c_.ice+c_.grit:.917*c_.ice),1);
    }
    return sum.y>.02?groundY+sum.x/sum.y:-1.e6;
}
// On to the screen. What stands out of the water by a finger is not to be lost
// under its ripples (as in IceVS). Never what is below its level: that came to lie
// in front of the water, and all ice looked as if it stood a hand higher than it does.
float4 placed(float3 p,bool up,float level){
    float has=up&&level>-1.e5?saturate((p.y-level)/.05):0;
    float4 clip=mul(float4(p+normalize(eye-p)*(.55*has),1),VP),real_=mul(float4(p,1),VP);
    return float4(real_.xy*clip.w/real_.w,clip.zw);
}
Block BlockVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint base=112*instance;
    float4 a=asfloat(things.Load4(base)),h=asfloat(things.Load4(base+16)),q=asfloat(things.Load4(base+32)),w=asfloat(things.Load4(base+48));
    uint k=id/12,c=id%12,n=uint(w.w);                 // per side: top, bottom, two of the wall
    if(k>=(n?3*n:7u)){Block none=(Block)0;none.clip=asfloat(0x7fc00000u);return none;}
    bool second=c==1||c==5||c==7||c==8||c==10,up=c<3||c==6||c==7||c==9;
    float3 local=c==0?float3(0,h.y,0):c==3?float3(0,-h.y,0):rim(k+(second?1u:0u),up?1:-1,base,n,h.w,h.xyz);
    Block o;
    o.p=a.xyz+rotate(q,local);
    o.local=local;o.half_=h;o.turn=q;o.from=w;o.made=asfloat(things.Load4(base+64));o.level=float2(drawnLevel(o.p),a.w);
    o.clip=placed(o.p,up,o.level.x);
    return o;
}
float4 blockLook(Block i){
    float3 p=i.p,px=ddx(p),py=ddy(p),face=normalize(cross(py,px));
    float3 v=normalize(eye-p),l=normalize(sun.xyz);
    if(dot(face,v)<0)face=-face;
    float soil=frac(i.from.w);bool floe=i.from.w>=1;
    float3 up=rotate(float4(-i.turn.xyz,i.turn.w),face);   // as the block sees it
    [flatten]if(floe&&abs(up.y)>.6){
        // One face from rim to rim, not a fan of triangles; it falls off a little there.
        float2 far_=i.local.xz/max(i.half_.xz,.1);
        up=normalize(float3(far_*dot(far_,far_)*.07,up.y>0?1:-1).xzy);
        face=rotate(i.turn,up);
    }
    float shade=Sun(p,face,rcp(i.clip.w));
    float3 lx=ddx(i.local),ly=ddy(i.local);
    // The picture on it is where it was in the sheet.
    float2 way;sincos(i.from.z,way.x,way.y);
    float2x2 back_=float2x2(way.y,way.x,-way.x,way.y);
    float2 from=floe?i.from.xy:i.half_.w*float2(3.1,7.7);
    float2 at_=(from+mul(back_,i.local.xz))/wide_,gx=mul(back_,lx.xz)/wide_,gy=mul(back_,ly.xz)/wide_;
    float4 here=glass.SampleGrad(tiled,at_,gx,gy);
    [branch]if(up.y>.6||(floe&&up.y<-.6)){
        // As it was when it was a part of the sheet: the ripples that froze in it, its
        // pores, its soil.
        float ran=length(i.made.xy);
        float2 g=creases.SampleGrad(tiled,at_,gx,gy).xy*4*.018;
        float3 q=float3(at_*wide_,0).xzy,qx=float3(gx*wide_,0).xzy,qy=float3(gy*wide_,0).xzy;
        [branch]if(ran>.35)g+=ripples(at_,gx,gy,ran)*along(q,qx,qy,float2(-i.made.y,i.made.x),.6,0);
        float3 n=normalize(face+rotate(i.turn,float3(-dot(g,back_._11_21),0,-dot(g,back_._12_22))));
        Body b=into(at_,gx,gy,n,v,l,shade,2*i.half_.y,1,0,ran,i.made.z,soil,0,0,here);
        float3 light;
        [branch]if(floe&&up.y>0)weathered(b.colour,light,n,l,shade,soil,i.made.w,here,0);
        return float4(b.colour+mirrored(n,v,l,b.rough,shade),1);
    }
    float2 t=normalize(float2(-up.z,up.x)+1.e-4);
    float down=abs(up.y)>.6?.5:i.half_.y-i.local.y,along_=abs(up.y)>.6?i.local.x+i.local.z:dot(i.local.xz,t);
    float2 sx=float2(dot(lx.xz,t),-lx.y)/wide_,sy=float2(dot(ly.xz,t),-ly.y)/wide_;
    return float4(broken(along_+i.half_.w,down,sx,sy,i.half_.y+i.local.y,soil,.4,p,face,v,l,shade),1);
}
// Alpha 2: ice, which water does not darken as it does stone (ContactPS).
float4 BlockPS(Block i):SV_Target {return float4(sunken(blockLook(i).rgb,i.p,i.level.x,i.level.y),2);}

// AI_NAV_CROWN_ELEMENTS_CHUNKS. Lumps of ice, after photographs of glacier ice laid
// out in a street to melt (Ice Watch, Paris and London): boulders with a few flat
// breaks, every edge of them round, rounder the longer they lie; milky white where
// they are thick, blue in the shade of themselves, glassy at the rim, and wet.
// A cube of small squares, each point of it pushed on to the lump: what is inside
// the six sides of the box and seven more cuts, the corners where they meet drawn
// together the softer the more of it has melted.
float reach(float3 d,float seed,float worn){       // from the middle to the skin; d in units of the box
    float cut[10];float most=0;uint k;
    cut[7]=abs(d.x);cut[8]=abs(d.y);cut[9]=abs(d.z);
    [unroll]for(k=0;k<7;++k){
        float4 r=float4(hash2(float2(seed*1.7+k*5.1,k+.3)),hash2(float2(k*2.3+seed,seed+9.1)));
        float z=2*r.x-1;float2 t;sincos(6.2831853*r.y,t.y,t.x);
        cut[k]=max(0,dot(d,float3(sqrt(saturate(1-z*z))*t,z)))/(.66+.36*r.z);
    }
    [unroll]for(k=0;k<10;++k)most=max(most,cut[k]);
    float hard=lerp(11,3.2,saturate(worn*1.3)),sum=0;
    [unroll]for(k=0;k<10;++k)sum+=pow(max(1.e-4,cut[k]/most),hard);
    // Hollows that the thaw eats into it.
    float3 u=d*2.1+seed;
    float dents=noise(u.xy)+noise(u.yz+3.7)+noise(u.zx+8.3)-1.5;
    return (1+(.05+.07*worn)*dents)/(most*pow(sum,1/hard));
}
struct Shape {float3 half_;float seed,worn,neck,at_,taper;uint way;};
Shape shapeOf(uint base){
    float4 h=asfloat(things.Load4(base+16)),w=asfloat(things.Load4(base+48)),m=asfloat(things.Load4(base+64));
    Shape s;s.half_=h.xyz;s.seed=h.w;s.worn=m.w;s.neck=w.x;s.at_=w.y;s.way=uint(w.z);s.taper=m.y;
    return s;
}
// AI_NAV_CROWN_ELEMENTS_UNEVEN. Its skin that way, with the groove about its waist
// and what the water has eaten from its foot.
float3 skin(float3 d,Shape s){
    float3 p=d*reach(d,s.seed,s.worn);
    uint w=s.way&3u,f=(s.way>>2)&3u;
    float3 a=float3(w==0u,w==1u,w==2u),b=float3(f==0u,f==1u,f==2u);
    float off=dot(p,a)-s.at_+.30*(noise(d.xy*2.6+s.seed)+noise(d.zx*2.6+s.seed*1.7)-1);
    float3 core=a*dot(p,a);
    p=core+(p-core)*(1-s.neck*exp(-abs(off)/lerp(.05,.13,s.neck)));
    float low=dot(p,b)*((s.way&16u)?1:-1);
    core=b*dot(p,b);
    p=core+(p-core)*(1-.55*s.taper*smoothstep(-.2,.8,low+.25*(noise(d.zx*2.3+s.seed)-.5)));
    return p*s.half_;
}
float3 lump(uint id,uint side,Shape s_,out float3 n){
    uint square=id/6u,corner=id%6u,face=square/(side*side);
    uint2 q=uint2(square%side,(square/side)%side)+(corner==0u||corner==3u?uint2(0,0):corner==1u?uint2(1,0):corner==2u||corner==4u?uint2(1,1):uint2(0,1));
    float2 a=float2(q)/side*2-1;
    a=tan(a*.7853982);                              // the squares about as large everywhere
    float s=face&1u?-1:1;
    float3 c=face<2u?float3(s,a):face<4u?float3(a.y,s,a.x):float3(a,s);
    float3 d=normalize(c),x=normalize(cross(d,abs(d.y)<.9?float3(0,1,0):float3(1,0,0))),y=cross(d,x);
    float3 p0=skin(d,s_),p1=skin(normalize(d+.04*x),s_),p2=skin(normalize(d+.04*y),s_);
    n=normalize(cross(p1-p0,p2-p0));
    if(dot(n,d/s_.half_)<0)n=-n;
    return p0;
}
struct Lump {float4 clip:SV_POSITION;float3 p:TEXCOORD0;float3 local:TEXCOORD1;float3 n:TEXCOORD2;nointerpolation float4 half_:TEXCOORD3;nointerpolation float4 turn:TEXCOORD4;nointerpolation float4 made:TEXCOORD5;};
Lump LumpVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint base=112*(count+instance);
    float4 a=asfloat(things.Load4(base)),h=asfloat(things.Load4(base+16));
    Lump o;
    o.turn=asfloat(things.Load4(base+32));
    Shape s=shapeOf(base);
    o.made=float4(frac(asfloat(things.Load(base+60))),s.worn,asfloat(things.Load(base+72)),0);
    o.local=lump(id,kind,s,o.n);
    o.p=a.xyz+rotate(o.turn,o.local);o.half_=h;
    o.made.w=drawnLevel(o.p);
    o.clip=placed(o.p,true,o.made.w);
    return o;
}
float4 LumpPS(Lump i):SV_Target{
    float3 p=i.p,v=normalize(eye-p),l=normalize(sun.xyz),m=normalize(i.n);
    float4 back_=float4(-i.turn.xyz,i.turn.w);
    float dirt=i.made.x,worn=i.made.y;
    float3 w=pow(abs(m),4);w/=w.x+w.y+w.z;
    float3 q=(i.local+i.half_.w*float3(3.1,5.3,7.7))*1.7/wide_,qx=ddx(i.local)*1.7/wide_,qy=ddy(i.local)*1.7/wide_;
    float4 seen=w.x*glass.SampleGrad(tiled,q.zy,qx.zy,qy.zy)+w.y*glass.SampleGrad(tiled,q.xz,qx.xz,qy.xz)+w.z*glass.SampleGrad(tiled,q.xy,qx.xy,qy.xy);
    float2 sx=creases.SampleGrad(tiled,q.zy*2,qx.zy*2,qy.zy*2).xy,sy=creases.SampleGrad(tiled,q.xz*2,qx.xz*2,qy.xz*2).xy,sz=creases.SampleGrad(tiled,q.xy*2,qx.xy*2,qy.xy*2).xy;
    float3 slope=w.x*float3(0,sx.y,sx.x)+w.y*float3(sy.x,0,sy.y)+w.z*float3(sz.x,sz.y,0);
    float3 n=normalize(rotate(i.turn,m-slope*lerp(.34,.16,worn))),flat_=normalize(rotate(i.turn,m));
    // The water that it loses runs down it, in threads that wander.
    float film=i.made.z*(1-.8*abs(flat_.y))*(1-smoothstep(0,.1,i.made.w-p.y));
    float runs=0;
    [branch]if(film>.02){
        float2 ways=abs(flat_.xz)/(abs(flat_.x)+abs(flat_.z)+1.e-4);
        float2 ux=float2(p.z*2.3,p.y*.8)/wide_,uz=float2(p.x*2.3+5,p.y*.8)/wide_,down=float2(0,clock*1.25*.8/wide_);
        float2 xx=float2(ddx(p.z)*2.3,ddx(p.y)*.8)/wide_,xy=float2(ddy(p.z)*2.3,ddy(p.y)*.8)/wide_;
        float2 zx=float2(ddx(p.x)*2.3,ddx(p.y)*.8)/wide_,zy=float2(ddy(p.x)*2.3,ddy(p.y)*.8)/wide_;
        float tx=creases.SampleGrad(tiled,ux+down,xx,xy).z,tz=creases.SampleGrad(tiled,uz+down,zx,zy).z;
        n=normalize(n+film*1.1*(ways.x*tx*float3(0,0,1)+ways.y*tz*float3(1,0,0)));
        runs=film*saturate(2.2*(ways.x*abs(tx)+ways.y*abs(tz)));
    }
    float shade=Sun(p,flat_,rcp(i.clip.w));
    // How much ice there is behind this point, and between it and the sun.
    float3 o=i.local/i.half_.xyz,see=rotate(back_,-v)/i.half_.xyz,sky_=rotate(back_,l)/i.half_.xyz;
    float path=max(0,-2*dot(o,see)/dot(see,see)),far_=max(0,-2*dot(o,sky_)/dot(sky_,sky_));
    float milk=saturate(lerp(.78,.50,worn)*(.45+.85*seen.z)*(1-exp(-1.8*path)));
    float3 light=.31831*keyLight*(saturate(dot(n,l)*.85+.15))*shade*1.25+heaven(n)*.66;
    light+=.31831*keyLight*exp(-far_*float3(1.5,.62,.46))*.42*(far_>0?1:0)*lerp(1,.5,milk);
    float3 clear_=exp(-min(path,3)*float3(1.25,.36,.25))*float3(.52,.72,.77);
    float3 body_=lerp(clear_,float3(.60,.74,.81),milk);
    // Cracks and strings of bubbles inside; frost on what has not begun to melt.
    float damp=max(saturate(worn*9),i.made.z);
    float white=saturate(seen.x*(.55+.4*milk)+.4*seen.y+(1-damp)*(.12+.45*smoothstep(.45,.8,seen.z)));
    body_=lerp(body_,float3(.78,.85,.89),white);
    float mud=1-exp(-dirt*170);
    body_=lerp(body_,lerp(float3(.33,.24,.16),float3(.60,.48,.33),seen.z),mud*.85);
    float rough=lerp(.46,.10,damp)*(1-.45*runs);
    body_*=1-.18*runs;
    return float4(sunken(body_*light+mirrored(n,v,l,rough,shade)*(1-smoothstep(0,.06,i.made.w-p.y)),p,i.made.w,1),2);
}
// What runs from a lump: threads of water that let go where it overhangs. Each is as
// thick as its share of what melts makes it at the speed that it has there, so it
// gets thinner on its way down, and in the end it is drops.
struct Drip {float4 clip:SV_POSITION;float3 p:TEXCOORD0;float2 uv:TEXCOORD1;nointerpolation float2 what:TEXCOORD2;};
Drip DripVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint base=112*(count+instance),k=id/48u,part=(id/6u)%8u,c=id%6u;
    Drip o=(Drip)0;o.clip=float4(2,2,2,1);
    float runs=asfloat(things.Load(base+64));
    if(runs<.002)return o;
    float4 a=asfloat(things.Load4(base)),q=asfloat(things.Load4(base+32));
    Shape s=shapeOf(base);
    float4 r=float4(hash2(float2(k*3.7+.9,s.seed+1.3)),hash2(float2(s.seed*2.1+k,k*7.3)));
    float3 d;sincos((k+r.x)*6.2831853/kind,d.z,d.x);d.y=-.20-.75*r.y;
    float3 p0=a.xyz+rotate(q,skin(normalize(rotate(float4(-q.xyz,q.w),normalize(d))/s.half_),s));
    float2 g=clamp((p0.xz-origin)/pitch+.5,0,float2(extent)-1);
    uint i=at(uint2(g));Cell c_=cell(i);
    float high=p0.y-(groundY+live[i]+water(i)+(c_.ground?c_.ice+c_.grit:.917*c_.ice));
    if(high<.10)return o;
    float v0=.35,fall=(sqrt(v0*v0+19.62*high)-v0)/9.81;
    bool low=c==1||c==2||c==4,right=c==2||c==4||c==5;
    float t=(part+(low?1:0))/8.*fall,v=v0+9.81*t;
    float3 p=p0-float3(0,v0*t+4.905*t*t,0);
    float3 to=eye-p;float away=length(to);
    float wide=sqrt(runs/kind*(.25+1.5*r.z)/(3.14159*v)),least=away*.0008;
    o.what=float2(min(1,wide/least),s.seed+k*1.37);
    wide=max(.7*wide,least);
    o.what.x*=smoothstep(.25,.9,high);
    p+=normalize(cross(float3(0,1,0),to))*(right?wide:-wide);
    o.p=p;o.uv=float2(right?1:-1,t);o.clip=mul(float4(p,1),VP);
    return o;
}
float4 DripPS(Drip i):SV_Target{
    float left=clock-i.uv.y;                       // when this bit of water let go
    float beads=noise(float2(left*17+i.what.y*3,i.what.y)),gusts=noise(float2(left*2.3,i.what.y+7));
    float part=saturate(i.uv.y*2.4)*.55+.12;
    float a=smoothstep(part-.10,part+.14,beads)*smoothstep(.18,.42,gusts)*(1-i.uv.x*i.uv.x)*i.what.x;
    float3 v=normalize(eye-i.p),l=normalize(sun.xyz);
    float3 side=normalize(cross(float3(0,1,0),v)),n=normalize(side*i.uv.x+v*sqrt(saturate(1-i.uv.x*i.uv.x)));
    float3 lit=heaven(reflect(-v,n))*.55+heaven(float3(0,.4,0))*.5+keyLight*(.06+.9*pow(saturate(dot(n,normalize(l+v))),40));
    return float4(lit*a*.42,a*.36);
}
// All loose ice, for the sun.
float4 CastVS(uint id:SV_VertexID,uint instance:SV_InstanceID):SV_POSITION{
    uint base=112*(count+instance);
    float4 a=asfloat(things.Load4(base)),h=asfloat(things.Load4(base+16)),q=asfloat(things.Load4(base+32));
    float3 local;
    [branch]if(kind){float3 n;local=lump(id,kind,shapeOf(base),n);}
    else{
        uint k=id/12,c=id%12,n=uint(asfloat(things.Load(base+60)));
        if(k>=(n?3*n:7u))return asfloat(0x7fc00000u);
        bool second=c==1||c==5||c==7||c==8||c==10,up=c<3||c==6||c==7||c==9;
        local=c==0?float3(0,h.y,0):c==3?float3(0,-h.y,0):rim(k+(second?1u:0u),up?1:-1,base,n,h.w,h.xyz);
    }
    // What throws the shadow stays well inside of what is seen: a flat top that shades
    // itself at the grain of the shadow map is ploughed with even stripes.
    if(kind)local*=.88;else local.y=min(local.y,-.1*h.y);
    return mul(float4(a.xyz+rotate(q,local),1),VP);
}

// ---------------------------------------------------------------------------
// Rain and hail: place, size, speed, share that is ice (8 words). One parcel
// stands for a dozen drops around it.
struct Fall {float4 clip:SV_POSITION;float2 uv:TEXCOORD0;nointerpolation float2 what:TEXCOORD1;float3 p:TEXCOORD2;};
Fall FallVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    uint drop=instance/10,k=instance%10;
    float4 a=asfloat(things.Load4(32*drop)),b=asfloat(things.Load4(32*drop+16));
    float ice=b.w,resting=step(a.w,0);
    float2 r=hash2(float2(drop*.37+k*1.7,k*3.1+b.w)),s=hash2(float2(k*5.3,drop*.61));
    float3 c=a.xyz+float3(r.x-.5,(1-resting)*(s.x-.5)*2.2,r.y-.5)*float3(2.6,1,2.6);
    float2 corner=float2((id==1||id==2||id==4)?1:-1,(id==2||id==4||id==5)?1:-1);
    float3 v=normalize(eye-c);
    float reach=length(eye-c);
    Fall o;
    float wide=max(ice>.5?.022+.050*s.y*s.y:.0035,       // stones of 4 to 14 cm
                   reach*(ice>.5?.0011:.00055));
    float3 along=ice>.5?(resting>0?normalize(cross(v,cross(float3(0,1,0),v))):normalize(b.xyz)):normalize(b.xyz+float3(0,-1.e-3,0));
    float3 side=normalize(cross(along,v));
    // The streak of a falling stone is that of a far one.
    float long_=ice>.5?wide*(resting>0?1:lerp(1.08,1.9,saturate(reach/16-.3))):.34+.40*s.y;
    c+=side*corner.x*wide+along*corner.y*long_+float3(0,resting*wide,0);
    o.p=c;o.uv=corner;o.what=float2(ice,saturate(.0035/wide*3.2));
    o.clip=mul(float4(c,1),VP);
    if(k>=(ice>.5?6u:10u))o.clip=float4(2,2,2,1);
    return o;
}
float4 FallPS(Fall i):SV_Target {
    float3 v=normalize(eye-i.p);
    if(i.what.x>.5){
        float r=dot(i.uv,i.uv);if(r>1)discard;
        float3 up=normalize(cross(v,cross(float3(0,1,0),v))),side=normalize(cross(up,v));
        float3 n=normalize(side*i.uv.x+up*i.uv.y+v*sqrt(1-r));
        float3 l=normalize(sun.xyz);
        return float4(float3(.76,.84,.90)*(.31831*keyLight*(saturate(dot(n,l))+.18)*1.2+heaven(n)*.7)+pow(saturate(dot(n,normalize(l+v))),60)*1.5,1);
    }
    float a=(1-abs(i.uv.x))*(1-i.uv.y*i.uv.y)*.42*i.what.y;
    float3 l=normalize(sun.xyz);
    float3 lit=heaven(float3(0,.4,0))*1.25+keyLight*(.10+.7*pow(saturate(dot(-v,l)),10));
    return float4(lit*a,a);
}

// ---------------------------------------------------------------------------
// Lightning: two ends, width, age as a share of its life (8 words). A white
// core and a violet halo that is wider on the screen when it is far away.
struct Arc {float4 clip:SV_POSITION;float2 uv:TEXCOORD0;nointerpolation float2 what:TEXCOORD1;};
Arc ArcVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    float4 a=asfloat(things.Load4(32*instance)),b=asfloat(things.Load4(32*instance+16));
    float2 corner=float2((id==1||id==2||id==4)?1:-1,(id==2||id==4||id==5)?1:0);
    float3 c=lerp(a.xyz,b.xyz,corner.y),d=normalize(b.xyz-a.xyz),v=normalize(eye-c);
    float3 side=normalize(cross(d,v)+1.e-5);
    float wide=max(a.w,length(eye-c)*.0011*saturate(a.w*6+.2)),dim=1;
    // Thinner than a pixel it is drawn a pixel wide and as much dimmer: so the
    // channel stands out from its branches at any distance.
    [branch]if(b.w<2){wide=max(a.w,length(eye-c)*.0008);dim=max(.10,min(1,1.6*a.w/wide));}
    c+=side*corner.x*wide*7+d*(corner.y*2-1)*wide*.6;
    Arc o;o.uv=corner;o.what=float2(b.w,dim);
    o.clip=mul(float4(c,1),VP);
    return o;
}
float4 ArcPS(Arc i):SV_Target {
    float r=abs(i.uv.x)*7;
    float core=exp(-r*r*1.6),halo=exp(-r*1.05);
    // A pull (CrownElementView.cpp): threads of light, faint at the tail.
    // AI_NAV_CROWN_HOLE. A beam as wide as the hole that it bores: white, then thin and gone.
    if(i.what.x>=8){
        float left=1-saturate(i.what.x-8),r_=abs(i.uv.x)*2.8/max(.05,left);
        return float4((exp(-r_*r_*r_*r_)*float3(26,30,34)+exp(-r_*1.6)*float3(1.2,3.2,6.5))*left*left,0);
    }
    if(i.what.x>=2&&i.what.x<4)return float4((core*float3(2.6,1.7,3.4)+halo*float3(.16,.07,.30))*((i.what.x-2)*(.15+.85*i.uv.y*i.uv.y)),0);
    // Embers (CrownElementView.cpp): charcoal at 900 degrees, dull red as it cools.
    if(i.what.x>=4){
        float g=i.what.x-4;
        return float4((core*lerp(float3(.5,.04,.004),float3(2.1,.42,.03),g)+halo*float3(.62,.12,.010)*g)*saturate(g*3),0);
    }
    // Strokes come back down the same channel two or three times.
    float t=i.what.x,flash=exp(-t*7)+.75*exp(-abs(t-.38)*22)+.45*exp(-abs(t-.62)*26);
    float3 c=core*float3(30,31,36)+halo*float3(2.0,1.7,4.6);
    return float4(c*flash*i.what.y,0);
}

// ---------------------------------------------------------------------------
// F4. The push of the flood on a wall a metre wide, .5 rho Cd h v^2 with Cd 2
// (FEMA P-55), over the water; the warmth of the ground where it is not that
// of the weather. Blue is little, red is a great deal, as for the loads.
float3 scale5(float t){
    t=saturate(t)*4;
    float3 c0=float3(.03,.10,.55),c1=float3(.02,.55,.60),c2=float3(.10,.62,.10),c3=float3(.95,.72,.04),c4=float3(.95,.07,.02);
    return t<1?lerp(c0,c1,t):t<2?lerp(c1,c2,t-1):t<3?lerp(c2,c3,t-2):lerp(c3,c4,t-3);
}
float4 HeatPS(Screen i):SV_Target {
    float z=depth.Load(int3(i.clip.xy,0));
    if(z>=1)discard;
    float4 to=mul(float4(i.uv*float2(2,-2)+float2(-1,1),z,1),back);
    float3 p=eye+to.xyz/to.w;
    float2 g=(p.xz-origin)/pitch;
    if(any(g<1)||any(g>float2(extent)-2))discard;
    g=clamp(g,0,float2(extent)-2);      // the pixel goes on after a discard, and a root buffer has no bounds
    uint2 c=uint2(g);float2 f=g-c;
    float push=0,wet=0,level=0,land=0,celsius=0,ice=0;
    [unroll]for(uint k=0;k<4;++k){
        uint j=at(c+uint2(k&1u,k>>1));
        float w=((k&1u)?f.x:1-f.x)*((k>>1)?f.y:1-f.y);
        float h=water(j);
        float2 v=field.y?float2(asfloat(flood.Load(4*(((field.y>>8)&255u)*field.z+j))),asfloat(flood.Load(4*(((field.y>>16)&255u)*field.z+j)))):0;
        Cell o=cell(j);
        push+=w*h*dot(v,v);wet+=w*saturate(h*20);level+=w*(live[j]+h);land+=w*live[j];
        celsius+=w*o.celsius;ice+=w*o.ice;
    }
    float over=p.y-groundY-level;
    float3 colour=0;float a=0;
    // 1, 10, 100, 1000 kN on each metre: a door, a brick wall, a stone wall.
    if(wet>.5&&abs(over)<1.2){colour=scale5((log(max(push,.1))/log(10.)+1)/4);a=.72;}
    else if(p.y-groundY-land<.8&&abs(celsius-15)>2){
        colour=celsius<15?lerp(float3(.55,.80,1),float3(.10,.35,1),saturate((15-celsius)/45)):lerp(float3(1,.75,.2),float3(1,.05,0),saturate((celsius-15)/500));
        a=.7;
    }
    if(ice>.05&&abs(p.y-groundY-land-ice)<1.5){colour=lerp(float3(.75,.95,1),float3(.10,.45,1),saturate(ice/3));a=.7;}
    if(a<=0)discard;
    return float4(colour*a*2.2,a);
}

// ---------------------------------------------------------------------------
// AI_NAV_CROWN_MIX_VIEW. The box of sand, soil, snow and water as two closed
// surfaces, the solid one and the water over it. As with the particle water
// (crown_flip.hlsli): the front of small spheres, evened out over neighbours
// at the same depth, then lit. 1/z is what is kept and evened, because it is
// linear on a plane. Colour, wetness and roughness are summed from the grains
// themselves, so what is seen on a slope slides with it.
Texture2D<float2> cover:register(t6);     // 1/z of the solid and of the water; 0 where there is none
Texture2D<float4> coat:register(t7);      // colour, weight
Texture2D<float4> coatWet:register(t8);   // wet, snow, height, weight
Texture2D<float2> coatMud:register(t9);   // solids around the water, weight
// AI_NAV_CROWN_ELEMENTS_CHAR. The cracks, the soot and the light of what burns or has
// burned, once for each pixel, from the sums of GlowPS.
float4 CharPS(Screen i):SV_Target {
    float4 sums=coat.Load(int3(i.clip.xy,0));
    if(sums.w<.003)discard;
    float3 part_=sums.xyz/sums.w;
    float z=depth.Load(int3(i.clip.xy,0));
    float4 to=mul(float4(i.uv*float2(2,-2)+float2(-1,1),z,1),back);
    float3 p=eye+to.xyz/to.w,n=normalize(cross(ddy(p),ddx(p))+1.e-6),h=abs(n);
    bool wood_=part_.z>=1;
    float soot=part_.x,cracked=saturate(part_.z-(wood_?2:0));
    float2 q=h.y>(wood_?.55:.7)?p.xz:h.x>h.z?p.zy:p.xy;
    // Soot and the grain of the stone take a part of the light.
    float rough=folds(q*1.7),t=1000*part_.y*(.80+.40*rough),grain_=.45+.85*folds(q*6.3+3.1);
    // Dull red from some 520 degrees, orange at 900, yellow beyond 1100.
    float heat=saturate((t-500)/650);
    float3 tint=lerp(float3(1,.07,.012),lerp(float3(1,.24,.03),float3(1,.52,.14),saturate((t-900)/300)),saturate((t-600)/300));
    float3 shine=tint*(2.1*pow(heat,1.9))*grain_;
    float cover_,open_=0;
    [branch]if(wood_){
        // Charcoal: black blocks a hand wide, and the fire shows only down in the gaps, here and there.
        cover_=saturate(soot*(.80+.25*rough));
        [branch]if(heat>.002){
            float block_,gap_=walls(q*float2(6,3.4)+.5*float2(noise(q*2.3),noise(q*2.3+5)),block_);
            float here_=smoothstep(.50,.76,folds(q*.9+7.7)),runs_=smoothstep(.34,.62,noise(q*5.1+3));
            shine*=here_*(.9*runs_*(1-smoothstep(.01,.09,gap_))+.10);
        }
    }else{
        cover_=saturate(soot*(.35+.75*rough)*.72);
        [branch]if(cracked>.004){
            // Hotter in the middle of a stone than along its joints and its cracks.
            float id_,line_=walls(q*2.3+.35*float2(noise(q*3.1),noise(q*3.1+9)),id_);
            open_=cracked*(1-smoothstep(.012,.012+.05*cracked,line_));
            shine*=1-.55*open_;
        }
    }
    // As four of them would, one after the other.
    float left_=1-.25*min(4,sums.w)*saturate(cover_+.8*open_);left_*=left_;
    return float4(shine*min(3,sums.w),left_*left_);
}
struct Bead {
    float4 clip:SV_POSITION;float4 to:TEXCOORD0;             // from the eye; depth
    nointerpolation float4 ball:TEXCOORD1;                   // centre from the eye, radius
    nointerpolation float4 what:TEXCOORD2;                   // kind, its own shade, wet, crowd
    nointerpolation float2 more:TEXCOORD3;                   // solids around it, seed
};
Bead BeadVS(uint id:SV_VertexID,uint instance:SV_InstanceID){
    Bead o=(Bead)0;
    o.clip=float4(0,0,-1,1);
    uint base=112*instance;
    uint2 tail=things.Load2(base+100);
    float volume=asfloat(tail.y);
    if(volume<=0||!(tail.x&256u))return o;
    uint4 raw=things.Load4(base);
    float3 c=asfloat(raw.xyz)-eye;
    uint kind=raw.w&255u;
    float crowd=float(tail.x&255u)/200.,own=float((raw.w>>8u)&255u)/255.;
    // Water that is in the pores of the sand is seen as wet sand, and a little
    // sand that floats in the water as muddy water. Wet solids count .67 here.
    float solids=float((tail.x>>16u)&255u)/255.;
    float shown=kind?smoothstep(.07,.24,solids):smoothstep(.34,.14,solids);
    if(shown<.05)return o;
    float r=(kind?.125:.15)*(.85+.3*own)*pow(abs(volume),.3333)*lerp(kind?.42:.5,1,kind?smoothstep(.08,.36,crowd):smoothstep(.15,.6,crowd))*shown;
    float away=length(c);
    if(away<r+.3)return o;
    float3 v=-c/away,side=normalize(cross(float3(0,1,0),v)+float3(1.e-5,0,0)),up=cross(v,side);
    float2 st=float2((id==1||id==2||id==4)?1:-1,(id==2||id==4||id==5)?1:-1);
    float3 p=c+(side*st.x+up*st.y)*r*1.03*away/sqrt(away*away-r*r);
    o.clip=mul(float4(p+eye,1),VP);
    o.to=float4(p,o.clip.w);o.ball=float4(c,r);
    o.what=float4(kind,own,asfloat(things.Load(base+60)),crowd);
    o.more=float2(solids,float((raw.w>>16u)&1023u)*.37);
    return o;
}
// 1/z, and how much of the sphere is behind the pixel. l: where on it, -1..1.
float2 onBall(Bead i,out float3 l){
    float a=dot(i.to.xyz,i.to.xyz),b=dot(i.to.xyz,i.ball.xyz),d=b*b-a*(dot(i.ball.xyz,i.ball.xyz)-i.ball.w*i.ball.w);
    l=0;
    if(d<=0)return 0;
    float t=(b-sqrt(d))/a;
    l=(i.to.xyz*t-i.ball.xyz)/i.ball.w;
    return float2(rcp(t*i.to.w),sqrt(d/a)/i.ball.w);
}
float2 BeadPS(Bead i):SV_Target {
    float3 l;float2 hit=onBall(i,l);
    // Grains on their own are a handful, not a ball.
    float full=i.what.x>.5?smoothstep(.06,.28,i.what.w):smoothstep(.12,.5,i.what.w);
    if(hit.y<=0||noise(l.xy*(i.what.x>.5?2.6:3.4)+l.z*1.7+i.more.y)>.42+.7*full)discard;
    return i.what.x<.5?float2(0,hit.x):float2(hit.x,0);
}
struct Coat {float4 colour:SV_Target0;float4 state:SV_Target1;float2 mud:SV_Target2;};
Coat CoatPS(Bead i){
    float3 l;float2 hit=onBall(i,l);
    bool liquid=i.what.x<.5;
    float2 all=cover.Load(int3(i.clip.xy,0));
    float front=liquid?all.y:all.x;
    if(hit.y<=0||front<=0||rcp(hit.x)>rcp(front)+1.6*i.ball.w)discard;
    float w=hit.y*hit.y;w*=w;
    Coat o=(Coat)0;
    if(liquid){o.mud=float2(i.more.x,1)*w;return o;}
    float2 q=l.xy*1.9+l.z*float2(1.1,-.7)+i.more.y;
    float fine=.55*noise(q*2.1)+.45*noise(q*5.3+3.1),own=i.what.y;
    float3 body;
    if(i.what.x<1.5)body=lerp(float3(.43,.31,.18),float3(.63,.49,.31),.35*own+.65*fine);
    else if(i.what.x<2.5)body=lerp(float3(.105,.070,.043),float3(.26,.185,.115),.45*own+.55*fine);
    else body=float3(.78,.82,.87)*(.95+.05*fine);
    o.colour=float4(body,1)*w;
    o.state=float4(saturate(i.what.z),i.what.x>2.5?1:0,(i.what.x>2.5?.3:i.what.x>1.5?1.5:.55)*(.6*own+fine),1)*w;
    return o;
}
float3 rayAt(float2 at){       // depth 1
    float4 h=mul(float4(at*screen.zw*float2(2,-2)+float2(-1,1),.5,1),back);
    return h.xyz/h.w*abs((.5-lens.y)/lens.x);
}
// Drops and crumbs on their own keep their outline: 0 for one bead, 1 where they lie close.
float dense(int2 at,uint k){return k?smoothstep(.6,1.5,coatMud.Load(int3(at,0)).y):smoothstep(.12,.5,coatWet.Load(int3(at,0)).w);}
float evened(int2 at,int2 along,uint k,bool vertical){
    float c=cover.Load(int3(at,0))[k];
    [branch]if(c<=0){
        float2 side=0;
        [unroll]for(int j=1;j<=2;++j){
            float a=cover.Load(int3(at+along*j,0))[k],b=cover.Load(int3(at-along*j,0))[k];
            if(side.x<=0)side.x=a;if(side.y<=0)side.y=b;
        }
        return min(side.x,side.y)>0&&dense(at+along,k)*dense(at-along,k)>.5&&abs(rcp(side.x)-rcp(side.y))<.3?.5*(side.x+side.y):0;
    }
    float z=rcp(c),focal=length(float3(VP[0][1],VP[1][1],VP[2][1]))*.5*screen.y;
    float drop=max(.25,abs(rayAt(at+.5).y)*z);
    float slope=z/focal*(vertical?max(1.4,1.5*z/drop):1.8);
    // The rim of a bead has little weight, and it is the rims that must go:
    // ask around, and for the solids not at all.
    float close=1;
    [branch]if(k){
        int s=max(1,int(.05*focal/z));
        close=max(max(dense(at,1),max(dense(at+int2(s,0),1),dense(at-int2(s,0),1))),max(dense(at+int2(0,s),1),dense(at-int2(0,s),1)));
        if(close<=0)return c;
    }
    // First wide, in strides; then every pixel within a stride or two.
    float reach=clamp((k?.34:.36)*focal/z*close,1.,44.);
    if(kind)reach=min(reach,2+reach*.2);
    int radius=int(ceil(reach)),stride=1+radius/12;
    // What lies nearer than a hand's breadth or two belongs to the same heap,
    // in front or behind; what is further behind is taken as just behind, so
    // that the edge bends away instead of ending in a step (Truong and Yuksel
    // 2018, a narrow-range filter for screen-space fluid rendering).
    float sum=c,total=1;
    [loop]for(int j=stride;j<=radius;j+=stride){
        float u=cover.Load(int3(at+along*j,0))[k],v=cover.Load(int3(at-along*j,0))[k];
        if(u<=0||v<=0)continue;
        float zu=rcp(u),zv=rcp(v),lean=slope*j;
        if(min(zu,zv)<z-(k?.16:.42)-lean)continue;
        float far_=z+(k?.10:.12)+lean;
        float w=exp(-3.*float(j*j)/(reach*reach));
        sum+=w*(rcp(min(zu,far_))+rcp(min(zv,far_)));total+=2*w;
    }
    return sum/total;
}
float2 EvenXPS(Screen i):SV_Target {int2 p=int2(i.clip.xy);return float2(evened(p,int2(1,0),0,false),evened(p,int2(1,0),1,false));}
float2 EvenYPS(Screen i):SV_Target {int2 p=int2(i.clip.xy);return float2(evened(p,int2(0,1),0,true),evened(p,int2(0,1),1,true));}
float3 surfaceAt(int2 at,uint k,float c){return rayAt(at+.5)/c;}
// Of the two sides of a pixel, the one that goes on at its depth.
void frameAt(int2 at,uint k,float c,out float3 p,out float3 dx,out float3 dy){
    p=surfaceAt(at,k,c);
    float l=cover.Load(int3(at-int2(1,0),0))[k],r=cover.Load(int3(at+int2(1,0),0))[k],
          u=cover.Load(int3(at-int2(0,1),0))[k],d=cover.Load(int3(at+int2(0,1),0))[k];
    bool left=r<=0||(l>0&&abs(l-c)<abs(r-c)),over=d<=0||(u>0&&abs(u-c)<abs(d-c));
    dx=left?(l>0?p-surfaceAt(at-int2(1,0),k,l):surfaceAt(at+int2(1,0),k,c)-p):surfaceAt(at+int2(1,0),k,r)-p;
    dy=over?(u>0?p-surfaceAt(at-int2(0,1),k,u):surfaceAt(at+int2(0,1),k,c)-p):surfaceAt(at+int2(0,1),k,d)-p;
}
float deepAt(float3 p){float4 h=mul(float4(p+eye,1),VP);return h.z/h.w;}
float heightAt(int2 at){float4 s=coatWet.Load(int3(at,0));return s.z/max(s.w,.01);}
// How much of the picture behind the heap is seen through it: at its foot the
// last centimetres are a sprinkling of grains.
float footAt(int2 at,float c){
    float z=depth.Load(int3(at,0)),gap=abs(lens.x/(z-lens.y))-rcp(c);
    if(gap<=0)return 1;
    float3 ray=rayAt(at+.5);
    float high=gap*max(abs(ray.y),.25*length(ray));
    float2 s=(surfaceAt(at,0,c)+eye).xz;
    return 1-smoothstep(.0,.05,high-.045*noise(s*23)-.03*noise(s*61));
}
void BodyDepthPS(Screen i,out float deep:SV_Depth) {
    int2 at=int2(i.clip.xy);
    float c=cover.Load(int3(at,0)).x;
    if(c<=0)discard;
    deep=deepAt(surfaceAt(at,0,c));
}
float4 BodyPS(Screen i):SV_Target {
    int2 at=int2(i.clip.xy);
    float c=cover.Load(int3(at,0)).x;
    if(c<=0)discard;
    float bare=footAt(at,c);
    if(bare>=1)discard;
    float3 p,dx,dy;frameAt(at,0,c,p,dx,dy);
    float3 v=-normalize(p),n=normalize(cross(dy,dx));
    if(dot(n,v)<0)n=-n;
    float4 b=0,s=0;
    [unroll]for(int k=0;k<5;++k){int2 o=k==0?int2(0,0):k==1?int2(1,0):k==2?int2(-1,0):k==3?int2(0,1):int2(0,-1);
        float w=k?.25:1;b+=w*coat.Load(int3(at+o,0));s+=w*coatWet.Load(int3(at+o,0));}
    float3 body=b.w>.002?b.rgb/b.w:float3(.3,.22,.14);
    s/=max(s.w,.002);
    // The height of the grains, .02 m from hollow to top.
    float hx=heightAt(at+int2(1,0))-heightAt(at-int2(1,0)),hy=heightAt(at+int2(0,1))-heightAt(at-int2(0,1));
    float3 lean=(dx*hx/max(dot(dx,dx),1.e-9)+dy*hy/max(dot(dy,dy),1.e-9))*.5*.017;
    n=normalize(n-lean*min(1,1.1/max(length(lean),1.e-4)));
    float3 l=normalize(sun.xyz),at3=p+eye;
    float wet=s.x*(1-s.y),shade=Sun(at3,n,rcp(c));
    float soft=.18*s.y;                                       // light goes some way into snow
    float3 key=.31831*keyLight*saturate((dot(n,l)+soft)/(1+soft))*shade*1.25;
    float3 sky=heaven(n)*.62*(.62+.38*n.y)*(.72+.28*saturate(s.z));
    body*=lerp(1,.42,saturate(wet*1.2));
    float3 h=normalize(l+v);
    float gloss=saturate(wet*1.5-.35);
    float3 colour=body*(key+sky)+gloss*(keyLight*pow(saturate(dot(n,h)),90)*.22*shade+heaven(reflect(-v,n))*(.03+.4*pow(1-saturate(dot(n,v)),5)));
    return float4(colour*(1-bare),bare);
}
float4 VeilPS(Screen i):SV_Target {
    int2 at=int2(i.clip.xy);
    float c=cover.Load(int3(at,0)).y;
    if(c<=0)discard;
    float z=depth.Load(int3(at,0)),behind=abs(lens.x/(z-lens.y));
    float gap=behind-rcp(c);
    if(gap<=0)discard;
    float3 p,dx,dy;frameAt(at,1,c,p,dx,dy);
    float3 v=-normalize(p),n=normalize(cross(dy,dx));
    if(dot(n,v)<0)n=-n;
    float2 m=coatMud.Load(int3(at,0));
    float murk=saturate(3.2*m.x/max(m.y,.002));
    // Behind a splash there is air, not more water.
    float thick=min(gap*length(rayAt(at+.5)),.10+.55*m.y);
    float through=exp(-thick*lerp(.8,16,murk));
    float3 l=normalize(sun.xyz),h=normalize(l+v);
    float shade=Sun(p+eye,n,rcp(c));
    float3 key=.31831*keyLight*saturate(dot(n,l)*.6+.4)*shade,sky=heaven(n);
    float3 body=lerp(float3(.05,.15,.155),float3(.30,.205,.12),murk)*(key*1.25+sky*.75);
    float fresnel=.02+.98*pow(1-saturate(dot(n,v)),5);
    fresnel*=(1-.5*murk)*lerp(.2,1,smoothstep(.6,1.6,m.y));      // a drop shows the sky on a speck of it
    return float4(body*(1-through)*(1-fresnel)+heaven(reflect(-v,n))*fresnel+keyLight*pow(saturate(dot(n,h)),220)*1.6*shade,through*(1-fresnel));
}
void VeilDepthPS(Screen i,out float deep:SV_Depth) {
    int2 at=int2(i.clip.xy);
    float c=cover.Load(int3(at,0)).y;
    if(c<=0)discard;
    deep=deepAt(surfaceAt(at,1,c));
}

