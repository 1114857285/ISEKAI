// AI_NAV_WATER_BRINK. Water that runs over an edge, near the view. The depth
// field sends it off in packets, one for each 3 m of edge and twentieth of a
// second, and keeps their litres, their momentum and their landing. From far
// away the packets are drawn as they are (FallVS in crown_falls.hlsli). Near
// the view each one is divided here into the streams that it consists of:
//
// 1. Where they leave. The stones along the edge are drawn once more on cells
//    of 19 cm. That gives, for each sixteenth of a face, how high its sill is
//    and where the stone really ends. A gap in a parapet is a low sill, a
//    merlon a high one, and over each goes what a weir of that height lets
//    pass, head^1.5. The gap does not move, so the stream does not either.
// 2. How they fall. Once over the edge nothing presses on the water: it falls
//    freely, which is a formula and needs no solver. The eddies it had at the
//    edge stay with it as small differences in speed. They gather the sheet
//    into ropes and pull the ropes apart, the further the more.
// 3. Where they land the packet does, and the particles of the pool take over
//    (plunge in physics_falls.hlsli).
//
// A few thousand soft volumes, not one per drop: they go into the same
// low-resolution picture as the packets, melt into one body there, and get
// their detail in the resolve. (Tried before: a quarter of a million drops,
// each its own tuft: cotton wool, 400 ms. A mesh between the rows of the
// fall, with a relief: strips of paper.)
#include "../Physics/PhysicsWaterBed.h"
cbuffer Nappe:register(b0){
    uint nx,nz;int wx,wz;                  // depth grid; first column of the fine window
    float pitch,originX,originZ,gravity;
    uint hF,voxels,ready;float now;        // field of the depth; stones; the window holds something; seconds
    float3 eye;float wide;                 // cosine of half the view
    float3 look;float dt;
    float focal;float3 spare;              // pixels per radian
};
struct Tile {   // fracture_skin.hlsl
    float3 lo; uint base;
    float3 pitch; uint cluster;
    float3 hi; uint level;
    uint3 n; uint count;
    uint foot, mask, source, structure;
};
StructuredBuffer<float> ground:register(t0);
StructuredBuffer<Tile> tiles:register(t2);
StructuredBuffer<uint> cellTiles:register(t3);
StructuredBuffer<uint> owners:register(t4);
RWByteAddressBuffer state:register(u0);
#include "physics_water_fields.hlsli"
#include "../Physics/PhysicsWaterJets.h"
static const uint QX=6,QZ=7,BLOCK_LO=9;
static const float FINE=1./16.;            // of a column
uint cells(){return nx*nz;}
float unkey(uint u){return asfloat(u^((u&0x80000000u)!=0u?0x80000000u:0xffffffffu));}
bool inGrid(int2 s){return s.x>=0&&s.y>=0&&s.x<int(nx)&&s.y<int(nz);}
uint at(int2 s){return uint(s.x)+nx*uint(s.y);}
float F(uint f,uint i){return asfloat(state.Load(4*(f*cells()+i)));}
bool hasUpper(int2 s){return inGrid(s)&&state.Load(4*(UPPER_FLOOR*cells()+at(s)))!=0;}
float upperY(int2 s){return unkey(state.Load(4*(UPPER_FLOOR*cells()+at(s))));}

// ---- Once, when stone breaks or the window moves.
[numthreads(64,1,1)] void ClearCrest(uint3 id:SV_DispatchThreadID){
    if(id.x<crestSide*crestSide/4u)state.Store4(crestCell(cells(),uint2(0,0))+16u*id.x,0);
}
// The top of the stones that stand on or in a deck; what hangs a man's height
// above it lets water pass below.
[numthreads(128,1,1)] void Crest(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    uint id=(g.x+65535u*g.y)*128u+lane;
    if(id>=voxels||owners[id]!=0u)return;
    Tile t=tiles[cellTiles[id]];
    uint k=id-t.base;
    float3 lo=t.lo+t.pitch*float3(k%t.n.x,k/(t.n.x*t.n.z),(k/t.n.x)%t.n.z),hi=lo+t.pitch;
    float2 first=float2(originX,originZ)+(float2(wx,wz)-.5)*pitch;
    float fine=pitch*FINE;
    int2 a=int2(ceil((lo.xz-first)/fine-.65)),b=int2(floor((hi.xz-first)/fine-.35));
    a=max(a,0);b=min(b,int(crestSide)-1);
    if(any(b<a))return;
    int2 s=int2(floor((.5*(lo.xz+hi.xz)-float2(originX,originZ))/pitch+.5));
    float deck=-1.e6;
    [loop]for(int n=0;n<9;++n){
        int2 q=s+int2(n%3,n/3)-1;
        if(hasUpper(q))deck=max(deck,upperY(q));
    }
    if(lo.y>deck+1.3||hi.y<deck-2)return;
    uint top=uint(max(1.,(hi.y+1024.)*256.)),old;
    b=min(b,a+31);
    [loop]for(int z=a.y;z<=b.y;++z)[loop]for(int x=a.x;x<=b.x;++x)
        state.InterlockedMax(crestCell(cells(),uint2(x,z)),top,old);
}
float crestAt(int2 f){
    if(any(f<0)||any(f>=int(crestSide)))return -1.e6;
    uint t=state.Load(crestCell(cells(),uint2(f)));
    return t?t*(1./256.)-1024.:-1.e6;
}
// Each face of the depth grid between a deck and lower ground, in sixteen
// parts: height of the sill over the deck, and how far beyond the face the
// stone ends (in sixteenths, +64). Zero where there is no stone at all.
[numthreads(8,8,1)] void Brink(uint3 id:SV_DispatchThreadID){
    int2 s=int2(wx,wz)+int2(id.xy);
    [loop]for(uint axis=0;axis<2;++axis){
        int2 way=axis?int2(0,1):int2(1,0),o=s+way;
        bool here=hasUpper(s),there=hasUpper(o);
        float yHere=here?upperY(s):-1.e6,yThere=there?upperY(o):-1.e6;
        bool forward=yHere>=yThere;
        float deck=max(yHere,yThere);
        [loop]for(uint k=0;k<16u;++k){
            uint word=0;
            [branch]if(here||there){
                int along=int((axis?id.x:id.y)*16u+k),face=int(((axis?id.y:id.x)+1u)*16u),last=-100,m;
                float tops[26];
                [loop]for(m=0;m<26;++m){
                    int step=m-14,over=forward?face+step:face-1-step;
                    tops[m]=crestAt(axis?int2(along,over):int2(over,along));
                    if(tops[m]>=deck-1.2)last=m;
                }
                if(last>=0){
                    float sill=-1.e6;
                    [loop]for(m=max(0,last-6);m<=last;++m)sill=max(sill,tops[m]);
                    word=0x80000000u|(uint(last-14+1+64)<<16u)|f32tof16(clamp(sill-deck,-8,8));
                }
            }
            state.Store(brinkSlot(cells(),id.xy,axis,k),word);
        }
    }
}
// ---- Every frame.
// AI_NAV_WATER_FLYING. In view, with `r` metres around it.
bool inView(float3 p,float r){
    float3 d=p-eye;float l=length(d);
    return l<14+r||dot(d,look)>l*wide-r;
}
// Which of its blocks of drops are drawn, and what share that is; `wide2` is
// how large it is, in square metres of the view.
uint flyBlocks(float3 p,float drops,float wide2,uint key,out uint code){
    float d=max(1,distance(p,eye)),px=focal/d;
    float part=clamp(min(1,.6*wide2*px*px/drops)*asfloat(state.Load(flyArgs(cells())+32u)),1./32.,1.);
    uint mask=0u;
    [unroll]for(uint b=0;b<8u;++b)if(float(blockDrops*b)<drops&&randomDrop(key+b*977u)<part)mask|=1u<<b;
    code=flyCode(part);
    return mask;
}
[numthreads(1,1,1)] void Begin(){
    uint n=cells(),b=brinkBase(n),falls=min(state.Load(fallBase(n,hF)+4u),fallsMax);
    state.Store4(b,uint4(min(falls,65535u),(falls+65534u)/65535u,1u,0u));
    state.Store4(b+16u,uint4(waterQuadVertices,0,0,0));
    uint drops=min(state.Load(dropBase(n,hF)+4u),dropsMax);
    // The more there is of it, the further it looks for others to join.
    state.Store4(b+32u,uint4(asuint(clamp(1.25*pow(drops/900.,1./3.),1.25,3.75)),0,0,0));
    state.Store4(b+48u,uint4((drops+63u)/64u,1u,1u,0u));
    state.Store4(drapeBase(n),0u);
    state.Store4(drapeBase(n)+16u,uint4(96u*(drapeAcross*drapeDown+1u),0,0,0));
    state.Store4(drapeBase(n)+32u,uint4(6u*puffGrains,drops,0,0)); // MistVS
    // What was drawn last time says what share there is room for (AI_NAV_WATER_FLYING).
    float keep=asfloat(state.Load(flyArgs(n)+32u)),wanted=(state.Load(crestArgs(n)+4u)+state.Load(flyArgs(n)+4u))/(keep>0?keep:1);
    state.Store(flyArgs(n)+32u,asuint(clamp(.92*flyBudget/max(1,wanted),1./60.,1.)));
    state.Store4(flyArgs(n),uint4(3u*blockDrops,0,0,0));           // DropPuffVS
    state.Store4(flyArgs(n)+16u,uint4(6u,0,0,0));                  // MistCrestVS
    state.Store4(flyArgs(n)+48u,uint4(8u,0,1u,0));                 // DrapeMS: eight rows for each strip
    state.Store4(crestArgs(n),uint4(3u*blockDrops,0,0,0));         // DropCrestVS
    state.Store4(drapeBase(n)+48u,uint4(3u*footDrops,0,0,0));      // DropFootVS, MistFootVS
}
float3 eddy(float3 q,uint seed){
    int3 c=int3(floor(q));
    float3 t=q-c,s=t*t*(3-2*t),sum=0;
    [unroll]for(uint k=0;k<8;++k){
        int3 o=int3(k&1u,(k>>1u)&1u,k>>2u),p=c+o;
        uint h=randomBits(uint(p.x*73856093)^uint(p.y*19349663)^uint(p.z*83492791)^seed);
        float3 w=lerp(1-s,s,float3(o));
        sum+=w.x*w.y*w.z*(float3(h&1023u,(h>>10u)&1023u,(h>>20u)&1023u)*(2./1023.)-1);
    }
    return sum;
}
// How a sheet draws together into ropes. How far apart they are follows from
// the flow: a trickle comes down in threads a hand apart, a cubic metre per
// second and metre in sheets of three or four metres. Nowhere is it one width:
// all sizes are there, the ones that suit the flow the strongest, and what
// suits changes along the edge. Returns the speed along the edge (m/s); it
// pulls hard enough to part the sheet about where its flow lets go of it.
float gather(float home,float when,float q){
    static const float sizes[5]={6.1,2.9,1.37,.66,.31};
    float suits=clamp(2.6*sqrt(q),.35,4.)*exp2(1.9*eddy(float3(home/7.3,when*.23,4.4),53u).x);
    float rate=.62/sqrt(max(.05,.2039*6*pow(max(.002,q),.32))),sum=0;
    [unroll]for(uint k=0;k<5u;++k){
        float off=log2(sizes[k]/suits);
        float2 e=float2(eddy(float3(home/sizes[k]+3.1*k,.7,1.3),17u+k).x,eddy(float3(home/sizes[k]+9.7*k,when*1.4/sqrt(sizes[k]),8.1),29u+k).x);
        sum+=sizes[k]*exp(-.55*off*off)*dot(e,float2(.75,.75));
    }
    return rate*sum;
}
groupshared float weir[48];                // this face between its two neighbours
groupshared float jut[16];                 // how far the stone stands out before it
// A place for this stretch of edge among those that have a body of water.
// Deck and ground of one edge look in the same places. When the deck is torn
// away the water goes on over the ground below it: it is the same fall and keeps
// its rows. With a new place each of the two frayed out where they met, and
// that hole slid down the fall for a second.
uint drapeFind(uint key,bool claim){
    uint n=cells(),slot=randomBits(((key-1u)&~0x04000000u)+1u),k,old;
    [loop]for(k=0;k<8u;++k)if(state.Load(drapeHead(n,(slot+k)&(drapeFaces-1u)))==key)return (slot+k)&(drapeFaces-1u);
    uint column=((key-1u)>>2u)&0xffffffu;
    [branch]if(claim&&((key-1u)&0x04000000u)&&!hasUpper(int2(column%nx,column/nx)))[loop]for(k=0;k<8u;++k){
        uint at=(slot+k)&(drapeFaces-1u),twin=((key-1u)&~0x04000000u)+1u;
        if(state.Load(drapeHead(n,at))!=twin)continue;
        state.InterlockedCompareExchange(drapeHead(n,at),twin,key,old);
        if(old==twin||old==key)return at;
    }
    [branch]if(claim)[loop]for(k=0;k<8u;++k){
        uint at=(slot+k)&(drapeFaces-1u);
        state.InterlockedCompareExchange(drapeHead(n,at),0u,key,old);
        if(old==0u||old==key)return at;
    }
    return 0xffffffffu;
}
bool rowEver(uint k,int r){
    uint a=drapeRow(cells(),k,uint(r)&(drapeRows-1u));
    return state.Load(a+12u)!=0u&&abs(asfloat(state.Load(a+28u))-r/drapeRate)<.09;
}
void putRow(uint k,int r,float3 p,float3 v,float seen,float left,float flow,float head,float silt){
    uint a=drapeRow(cells(),k,uint(r)&(drapeRows-1u));
    state.Store4(a,uint4(asuint(p),asuint(seen)));
    state.Store4(a+16u,uint4(f32tof16(v.x)|(f32tof16(v.z)<<16u),f32tof16(v.y)|(f32tof16(flow)<<16u),
        f32tof16(head)|(f32tof16(silt*256.)<<16u),asuint(left)));
}
// AI_NAV_WATER_LIP. A deep river over a step whose foot stands under water. For
// the depth field that is one slope: no packet leaves, until the water below
// has gone down by a hand, and then all of it leaves at once. To the eye it is
// the same fall before and after. A body of water ten metres deep and as fast
// does not bend down within three metres because its foot is wet; it flies on
// and goes into the water below further out. So where the surface goes down a
// step, the rows of the falling surface leave whether the packets do or not.
// Their way is known in advance: they stay until they are below the bed.
[numthreads(8,8,1)] void LipRows(uint3 id:SV_DispatchThreadID){
    int2 s=int2(id.xy)+int2(wx,wz);          // of all that has ever been wet (GpuNappe::Step)
    if(!inGrid(s))return;
    uint i=at(s),n=cells();
    float h=F(hF,i);
    float2 u=float2(F(2+hF,i),F(4+hF,i));
    // AI_NAV_WATER_STAIN. Walls stay wet as far up as the water has stood, and
    // speckled as far as it could throw drops (v^2/2g). They dry from above:
    // 4 cm a second, the drops at 5.5. For the shade on solids only.
    float2 stain=voxels?0:asfloat(state.Load2(stainAt(n,i)));
    float level=h>.05?ground[i]+h+1024:0,over=hasUpper(s)?F(OVER+hF,i):0;
    if(over>.05)level=max(level,upperY(s)+over+1024);
    float3 dry=float3(.04,.055,0)*dt;
    if(stain.x>0||level>0)state.Store2(stainAt(n,i),asuint(float2(max(level,stain.x-dry.x),
        max(level>0?level+.35+min(8.,1.1*dot(u,u)*(.5/gravity)):0,stain.y-dry.y))));
    [branch]if(h<=.5||hasUpper(s))return;
    [loop]for(uint k=0;k<4u;++k){
        int2 dir=k==0?int2(1,0):k==1?int2(-1,0):k==2?int2(0,1):int2(0,-1),o=s+dir,b=s-dir;
        [branch]if(!inGrid(o)||!inGrid(b)||hasUpper(o)||hasUpper(b))continue;
        uint j=at(o);
        float step_=ground[i]-ground[j],below=F(hF,j),out_=dot(u,float2(dir));
        [branch]if(step_<=1.5*pitch||below<=.4||out_<0)continue;
        float grade=TangentDrop(ground[at(b)],ground[i],pitch);
        Lip jet=Launch(h,out_,gravity);
        [branch]if(grade>.6||step_+h-below<.3+.1*h||DetachedWidth(step_,below,grade,jet.v,pitch,gravity)>=1.)continue;
        float vn=jet.v*rsqrt(1+grade*grade),q=jet.h*vn;
        [branch]if(nappeBody(6*pow(max(.002,q),.32))<=0)continue;
        uint edge=(i<<2u)|(dir.x!=0?(dir.x>0?0u:2u):(dir.y>0?1u:3u))|0x04000000u,to=drapeFind(edge+1u,true);
        [branch]if(to>=drapeFaces)continue;
        state.Store3(drapeHead(n,to)+4u,asuint(float3(now,0,ground[i])));
        // As far down as the ground gets on the way.
        float bed=ground[j];
        [loop]for(int m=2;m<8;++m){int2 c=s+m*dir;if(inGrid(c))bed=min(bed,ground[at(c)]);}
        float3 from=float3(originX+pitch*(s.x+.501*dir.x),ground[i]+.53*jet.h,originZ+pitch*(s.y+.501*dir.y));
        float2 beside=u*(1-abs(float2(dir)));
        float3 go=float3(beside.x+dir.x*vn,-grade*vn,beside.y+dir.y*vn);
        float drop=from.y-bed+1,end=min(3.4,(go.y+sqrt(go.y*go.y+2*gravity*drop))/gravity);
        float silt=F(SILT+hF,i)/max(.03,h);
        int r=int(floor(now*drapeRate));
        [loop]for(int e=0;e<=int(end*drapeRate);++e){
            if(rowEver(to,r-e))continue;
            float left=(r-e)/drapeRate;
            putRow(to,r-e,from+go*end-float3(0,.5*gravity*end*end,0),go-float3(0,gravity*end,0),left+end,left,q,jet.h,silt);
        }
    }
}
// What a packet of a body of water is now, for the rows that left with it.
void hang(uint edge,float3 p,float3 v,float age,float period,float flow,float head,float silt,float lip,float stone){
    // Water that runs along the side of a deck and spills over it on the way is
    // no fall of its own: drawn as one it stood beside the deck like feathers.
    float out_=abs((edge&1u)?v.z:v.x),along_=abs((edge&1u)?v.x:v.z);
    [branch]if(!(edge&0x04000000u)&&along_>.8*out_)return;
    uint n=cells(),k=drapeFind(edge+1u,true);
    if(k>=drapeFaces)return;
    float left=now-age;
    // No more leaves than the depth at the edge times how fast it goes there
    // (Launch): single packets said three times as much, and that stretch stood
    // out from the fall like a pillar twelve metres thick.
    flow=min(flow,1.05*head*max(.3,out_));
    state.Store3(drapeHead(n,k)+4u,asuint(float3(now,stone,lip)));
    int first=int(ceil((left-.5*period-.012)*drapeRate)),last=int(floor((left+.5*period+.012)*drapeRate));
    // It is no thinner than it was: what is said of the step at its foot
    // (Lip) goes for the whole fall.
    // A packet ends where it meets water, and that may be a surge that stands
    // there for a second and leaves again. What has gone in goes on down to the
    // bed, unseen as long as it is under water.
    float seen=now;
    int2 c=int2(floor((p.xz-float2(originX,originZ))/pitch+.5)),c1=int2(floor((p.xz+.12*v.xz-float2(originX,originZ))/pitch+.5));
    [branch]if(inGrid(c)&&inGrid(c1)&&!hasUpper(c)&&!hasUpper(c1)&&state.Load(4*(BLOCK_LO*n+at(c)))!=0u){
        float bed=ground[at(c)],h=max(F(hF,at(c)),ground[at(c1)]<lip-1?ground[at(c1)]+F(hF,at(c1))-bed:0);
        [branch]if(h>.4&&p.y-bed-h<1.5+.12*abs(v.y)&&p.y>bed-1){
            float more=min(3.,(v.y+sqrt(v.y*v.y+2*gravity*(p.y-bed+1)))/gravity);
            p+=v*more-float3(0,.5*gravity*more*more,0);v.y-=gravity*more;seen+=more;
        }
    }
    [loop]for(int r=first;r<=min(last,first+2);++r)
        putRow(k,r,p,v,seen,left,rowEver(k,r)?max(flow,f16tof32(state.Load(drapeRow(n,k,uint(r)&(drapeRows-1u))+20u)>>16u)):flow,head,silt);
}
// One packet, sixteen parts of its edge.
[numthreads(16,1,1)] void Shed(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    uint n=cells(),index=g.x+65535u*g.y,b=brinkBase(n);
    uint base=fallBase(n,hF),a=base+fallHeaderBytes+fallBytes*index;
    uint4 w0=state.Load4(a),w1=state.Load4(a+16u),w2=state.Load4(a+32u);
    float3 p=asfloat(w0.xyz),v=asfloat(w1.xyz);
    float age=asfloat(w1.w),period=asfloat(w2.z),head=asfloat(state.Load(a+56u));
    uint edge=w2.w;
    // AI_NAV_WATER_CREST. What a wave throws up is spray, not a fall.
    [branch]if(lane==0u&&(edge&0xc0000000u)!=0&&index<min(state.Load(base+4u),fallsMax)&&w0.w&&age<4.2&&inView(p,4)){
        uint to,old,code,mask=flyBlocks(p,clamp(4000.*float(w0.w)*fallUnit,1.,float(crestDrops)),3.6,randomBits(edge*31u^randomBits(w2.y)),code);
        [branch]if(mask){
            uint many=countbits(mask);
            state.InterlockedAdd(crestArgs(n)+4u,many,to);
            state.InterlockedAdd(flyArgs(n)+20u,many,old);
            [loop]for(;mask;mask&=mask-1u){
                if(to<crestCapacity)state.Store(crestLump(n,to),index|(firstbitlow(mask)<<19u)|(code<<22u));
                ++to;
            }
        }
    }
    float d=distance(p,eye),near=nappeNear(d);
    // Free sheets only: what comes out of a pipe, off a wall or off the crest
    // of a wave has a shape of its own.
    bool on=index<min(state.Load(base+4u),fallsMax)&&(edge>>27u)==0u&&f16tof32(state.Load(a+48u)&65535u)>=0&&near>0&&
        (d<14||dot(p-eye,look)>d*wide);
    uint i=(edge>>2u)&0xffffffu,axis=edge&1u;
    int2 dir=axis?int2(0,1):int2(1,0),along=axis?int2(1,0):int2(0,1);
    if(edge&2u)dir=-dir;
    int2 s=int2(i%nx,i/nx),f=min(s,s+dir)-int2(wx,wz);
    float lip=asfloat(w2.y)-.53*head,stage=lip+1.9*head;
    float sill=lip,over=0,open=on?stage-lip:0,left=open,right=open;
    [branch]if(on&&!(edge&0x04000000u)&&ready&&hasUpper(s)&&all(f>=0)&&all(f<int(brinkSide))){
        float deck=upperY(s);
        [loop]for(int k=-1;k<=1;++k){
            int2 c=f+k*along;
            float room=0;
            if(all(c>=0)&&all(c<int(brinkSide))){
                uint word=state.Load(brinkSlot(n,uint2(c),axis,lane));
                if(word){
                    float y=deck+f16tof32(word&65535u);
                    room=max(0,stage-y);
                    if(k==0){sill=y;over=(float((word>>16u)&127u)-64)*FINE*pitch;}
                }
            }
            if(k<0)left=room;else if(k==0)open=room;else right=room;
        }
    }
    weir[lane]=left;weir[16u+lane]=open;weir[32u+lane]=right;jut[lane]=over;
    GroupMemoryBarrierWithGroupSync();
    uint k;
    float whole=w0.w*fallUnit/max(1.e-4,period*pitch),body=0;
    // While the water below still stands near the edge only a part of the flow
    // leaves it, and the rest clings to the step (DetachedWidth). The surface
    // is cut there all the same: what falls stands for all of it.
    [branch]if((edge&0x04000000u)&&all(s-abs(dir)>=0)){
        uint face=(edge&2u)?at(s+dir):i;
        whole+=max(0,F(axis?QZ:QX,face)*((edge&2u)?-1.:1.));
    }
    [branch]if(index<min(state.Load(base+4u),fallsMax)&&(edge>>27u)==0u&&f16tof32(state.Load(a+48u)&65535u)>=0)
        body=nappeBody(6*pow(max(.002,whole),.32));
    [branch]if(lane==0u&&body>0&&age<3.9){
        float stone=0;
        [unroll]for(k=0;k<16u;++k)stone=max(stone,jut[k]);
        hang(edge,p,v,age,period,whole,head,asfloat(w2.x),lip,stone);
    }
    if(!on||body>=1)return;
    float sum=0,most=1.e-3;
    [unroll]for(k=0;k<16u;++k){sum+=weir[16u+k]*sqrt(weir[16u+k]);most=max(most,weir[16u+k]);}
    // Far away several parts are drawn as one: sixteen up to fifty metres, one
    // for the whole packet beyond four hundred.
    uint many=1u<<min(4u,uint(max(0,log2(max(1.,d*(.88+.24*frac(((edge>>2u)&1023u)*.6180340))/26.)))));
    if(lane%many)return;
    float share=0;
    [loop]for(k=lane;k<lane+many;++k){share+=weir[16u+k]*sqrt(weir[16u+k]);open=max(open,weir[16u+k]);}
    share/=max(1.e-6,sum);
    // Every part of the edge is too high for it: the depth field thinks
    // otherwise, and its water has to go somewhere.
    if(sum<1.e-6){share=many/16.;sill=lip;open=stage-lip;over=0;}
    if(share<=.002)return;
    // Gaps lead the water straight out; only over a long open edge does it
    // keep the speed that it had along the edge. Settled for three metres
    // around: neighbours that part would tear what is between them.
    float broad=0;
    [unroll]for(k=0;k<17u;++k)broad+=(1./17.)*saturate(1.6*weir[8u+lane+k]/most);
    float2 out2=float2(dir),side=float2(along);
    float3 start=float3(v.x,v.y+gravity*age,v.z);
    float2 beside=side*dot(start.xz,side);
    start.xz=(start.xz-beside)+beside*lerp(.15,1,smoothstep(.5,1.,broad));
    float speed0=length(start);
    float volume=w0.w*fallUnit*share*near*(1-body);
    // The parts do not leave in step, or every packet would be a bar.
    float t=max(0,age+(frac(lane*.6180340)-.5)*period);
    float2 brim=float2(originX,originZ)+pitch*(float2(s)+.5*out2)+side*(pitch*((lane+.5*many)*FINE-.5));
    float home=dot(brim,side),when=now-t;
    // The eddies at the edge, by place and moment. Half of them belong to the
    // stones and never change: the ropes hang from the same points.
    float3 u=(.050*speed0+.17)*(.7*eddy(float3(home*.8,3.7,1.3),17u)+.6*eddy(float3(home*.7,when*2.1,8.1),29u)+.5*eddy(float3(home*2.3,when*5.3,2.9),91u));
    u.y*=.8;
    float pull=gather(home,when,whole),apart=gather(home+pitch*FINE,when,whole)-pull;
    u.xz=u.xz-side*dot(u.xz,side)+side*pull;
    float3 go=start+u;
    float3 x=float3(brim.x+out2.x*over,sill+.42*open,brim.y+out2.y*over)+go*t-float3(0,.5*gravity*t*t,0);
    float3 vel=go-float3(0,gravity*t,0);
    int2 c=int2(floor((x.xz-float2(originX,originZ))/pitch+.5));
    if(!inGrid(c))return;
    if(t>.1){
        uint k2=at(c);
        float level=ground[k2]+(state.Load(4*(BLOCK_LO*n+k2))?F(hF,k2):0);
        if(hasUpper(c)&&x.y>upperY(c)-.3&&any(c!=s))level=max(level,upperY(c)+F(OVER+hF,k2));
        if(x.y<level-.2)return;
    }
    // How far it has come apart: metres that it holds together by its flow
    // (Horeni; the falls that Carrillo et al. 2021 measured lie within 5 %).
    float wide4=pitch*FINE*many;
    float flux=w0.w*fallUnit*share/max(1.e-4,period*wide4);
    float fell=.5*gravity*t*t+.15*speed0*t,holds=6*pow(max(.002,flux),.32),torn=smoothstep(.03,.55,fell/holds);
    float speed=max(.5,length(vel));
    // The section that these litres have at this speed, and around it the
    // layer that is mixed with air. It grows by a few hundredths of the way.
    float half_=.5*wide4,core=clamp(flux*wide4/speed/(4*half_),.012,.5*open+.05);
    float haze=.02+.030*fell+.05*t;
    // As wide as the way to its neighbour has become. Between two ropes the
    // sheet is stretched and thin, but it is there: no gap has a sharp edge.
    float stretch=clamp(abs(1+apart*t/(pitch*FINE)),.45,3.2);
    // Where the open edge ends nothing holds the sheet from beside: it fans
    // out there and gets thin.
    float beside4=0;
    [unroll]for(k=0;k<7u;++k)beside4+=(1./7.)*saturate(1.6*weir[13u+lane+k]/most);
    stretch*=1+1.6*torn*smoothstep(.95,.45,beside4);
    float3 size=float3(half_*stretch*lerp(1.45,1.25,torn)+.80*min(.8,haze),core*1.2+min(.6,haze),
        speed*period*lerp(.95,.62,torn)+.10+.35*min(.5,haze));
    float mixed=torn*saturate((.04+haze*1.1)/(core+haze+.05));
    // The threads are laid out along the way that all of this stretch goes,
    // not each stream its own: where two overlap they have to agree, or the
    // picture between them curls like marble. Which stream is thick and where
    // it wanders stays its own matter.
    float since=max(0,t-u.y*t/max(.6,gravity*t-start.y));
    float2 from=brim+side*dot(x.xz-start.xz*since-brim,side);
    uint to;
    state.InterlockedAdd(b+20u,1u,to);
    if(to>=shedCapacity)return;
    to=shedParcel(n,to);
    state.Store4(to,uint4(asuint(x),asuint(volume)));
    state.Store4(to+16u,uint4(asuint(vel),asuint(since)));
    state.Store4(to+32u,uint4(asuint(from),f32tof16(size.x)|(f32tof16(size.y)<<16u),f32tof16(size.z)|(f32tof16(mixed)<<16u)));
    state.Store3(to+48u,uint3(w2.x,axis,asuint(1/holds)));
}

// ---- AI_NAV_WATER_DRAPE. A flow of more than a cubic metre per second and
// metre does not come apart into streams; it is the lake itself that bends over
// the edge. Drawn as a heap of soft volumes it had their rims, wherever one
// ended, and looked like jelly. The packets know all that a surface needs: what
// left together is a row, what left later is the next row above it, and the
// stretches of an edge share the points between them. So the surface goes
// wherever the water goes: it starts with a tongue, sways when the flow does,
// and lets go of the edge when nothing comes any more.
struct Row {float3 p,v;float flow,head,silt,flown;bool live,ever;};
Row rowAt(uint k,int r,float moment){
    Row o=(Row)0;
    if(k>=drapeFaces)return o;
    uint a=drapeRow(cells(),k,uint(r)&(drapeRows-1u));
    uint4 x=state.Load4(a),y=state.Load4(a+16u);
    float seen=asfloat(x.w),left=asfloat(y.w);
    o.ever=x.w!=0u&&abs(left-r/drapeRate)<.09;
    // It came down since: a little further, to below the water it fell into.
    o.live=o.ever&&now-seen<.16;
    float later=now-seen+left-moment;
    o.p=asfloat(x.xyz);o.v=float3(f16tof32(y.x&65535u),f16tof32(y.y&65535u),f16tof32(y.x>>16u));
    o.p+=o.v*later-float3(0,.5*gravity*later*later,0);
    o.v.y-=gravity*later;
    o.flow=f16tof32(y.y>>16u);o.head=f16tof32(y.z&65535u);o.silt=f16tof32(y.z>>16u)*(1./256.);
    o.flown=max(0,now-moment);
    return o;
}
// The packet of a row may have been late, or a weak flow missed a beat: then
// the nearest before and after speak. Only a quarter of a second without any
// is the end of the water; a hole used to slide down the fall with less.
Row rowOf(uint k,int r,float moment){
    Row o=rowAt(k,r,moment);
    [loop]for(int e=1;e<=2&&!o.live;++e){
        Row q=rowAt(k,r-e,moment);
        [branch]if(!q.live)q=rowAt(k,r+e,moment);
        if(q.live)o=q;
    }
    // Water before it and after it: then it is no end, whatever kept its packet.
    [branch]if(!o.live){
        int after=0;
        [loop]for(int g=3;g<=8&&!after;++g)if(rowAt(k,r+g,moment).live)after=g;
        [branch]if(after)[loop]for(int b=3;b<=8&&!o.live;++b){
            Row q=rowAt(k,r-b,moment);
            if(q.live){o=q;if(after<b)o=rowAt(k,r+after,moment);}
        }
    }
    return o;
}
// The row as it is drawn. How fast the water leaves is told by single packets,
// and from one sixteenth of a second to the next that went to and fro by a
// metre per second, and so did the place where it left: the streaks came down
// in zigzag. The mean of seven rows is what the water did.
Row rowDrawn(uint k,int r,float moment){
    Row o=rowOf(k,r,moment);
    [branch]if(!o.live)return o;
    float4 sum=float4(o.p.xz-o.v.xz*o.flown,o.v.xz)*4;
    // A thick body turns slowly: what presses it aside has to move all of it, so
    // its mean goes over a second and more, that of a thin sheet over 0.4 s.
    int apart=clamp(int(o.head*.8+.5),1,3);
    float all=4,much=4*o.flow;
    [loop]for(int e=-3;e<=3;++e){
        if(!e)continue;
        Row q=rowAt(k,r+e*apart,moment);
        if(!q.live)continue;
        sum+=float4(q.p.xz-q.v.xz*q.flown,q.v.xz)*(4-abs(e));all+=4-abs(e);much+=q.flow*(4-abs(e));
    }
    sum/=all;o.flow=much/all;
    o.v.xz=sum.zw;o.p.xz=sum.xy+sum.zw*o.flown;
    return o;
}
// How near the tip of the tongue, or where the water ended, this row is: over
// three eighths of a second, for it frays there and has no edge. What went into
// water lives on below it (hang); what has ended in the air met a rock.
float tipOf(uint k,int r,uint lane){
    float tip=1;
    [unroll]for(int way=-1;way<=1;way+=2){
        int gone=0,top=way<0?9:min(9,int(lane)-1);
        [loop]for(int e=1;e<=top;++e){
            uint a=drapeRow(cells(),k,uint(r+way*e)&(drapeRows-1u));
            uint seen=state.Load(a+12u);
            bool ever=seen!=0u&&abs(asfloat(state.Load(a+28u))-(r+way*e)/drapeRate)<.09;
            if(ever&&now-asfloat(seen)<.16){gone=0;continue;}
            // Two that are missing do not count (rowOf).
            gone+=ever?3:1;
            // Nor does a gap with water on its far side (rowOf): a packet that was
            // late, or a stone that fell through and took a few rows with it. Water
            // closes around a stone.
            [branch]if(gone>=3){
                bool on=false;
                [loop]for(int g=1;g<=6&&!on;++g){
                    uint a2=drapeRow(cells(),k,uint(r+way*(e+g))&(drapeRows-1u)),seen2=state.Load(a2+12u);
                    on=seen2!=0u&&abs(asfloat(state.Load(a2+28u))-(r+way*(e+g))/drapeRate)<.09&&now-asfloat(seen2)<.16;
                }
                if(on){gone=-6;continue;}
            }
            if(gone>=3){tip=min(tip,max(0,e-(ever?1:3))/6.);break;}
        }
    }
    return tip;
}
void drapeWay(uint edge,out int2 s,out int2 dir,out int2 along){
    uint i=(edge>>2u)&0xffffffu;
    s=int2(i%nx,i/nx);
    dir=(edge&1u)?int2(0,1):int2(1,0);along=(edge&1u)?int2(1,0):int2(0,1);
    if(edge&2u)dir=-dir;
}
uint drapeKey(uint edge,int2 s,int2 dir){
    return (edge&~0x3ffffffu)|(at(s)<<2u)|(dir.x!=0?(dir.x>0?0u:2u):(dir.y>0?1u:3u));
}
// Which stretch goes on from this one: straight, around the corner of the same
// column, or around the corner of the one across.
// Straight on, a step in the bed does not part them as long as the water stands
// well over it: there the fall was torn from top to bottom, one half in front.
float drapeDeep(uint edge,int2 s){
    uint i=at(s);
    return (edge&0x04000000u)||!hasUpper(s)?F(hF,i):F(OVER+hF,i);
}
uint drapeNext(uint edge,int2 s,int2 dir,int2 side,float lip){
    int2 cell[3]={s+side,s,s+dir+side},way[3]={dir,side,-side};
    float own=drapeDeep(edge,s);
    [loop]for(uint c=0;c<3u;++c){
        if(!inGrid(cell[c]))continue;
        // Natural ground and decks may join.
        [loop]for(uint kind=0;kind<2u;++kind){
            uint key=drapeKey((edge&~0x7ffffffu)|((edge^(kind<<26u))&0x04000000u),cell[c],way[c]),k=drapeFind(key+1u,false);
            if(k>=drapeFaces)continue;
            uint3 h=state.Load3(drapeHead(cells(),k)+4u);
            float step_=.6*pitch;
            if(c==0u)step_=max(step_,.7*min(own,drapeDeep(key,cell[c])));
            if(now-asfloat(h.x)<4.&&abs(asfloat(h.z)-lip)<step_)return k;
        }
    }
    return 0xffffffffu;
}
// The edge has stopped, but the lake behind it still stands over it: the water
// below has come up and both are one slope now. That is drawn as such, and what
// was in the air melts into it within a third of a second. Left to fall it was
// a curtain cut off along its top. 255 is all of it, in the upper half of the word.
uint heldBy(uint k){
    if(k>=drapeFaces)return k;
    uint edge=state.Load(drapeHead(cells(),k))-1u,i=(edge>>2u)&0xffffffu;
    int r=int(floor(now*drapeRate))+1,e=0;
    [loop]for(;e<12&&!rowEver(k,r-e);++e){}
    float idle=now-(r-e)/drapeRate,stands=F((edge&0x04000000u)||!hasUpper(int2(i%nx,i/nx))?hF:OVER+hF,i);
    return k|(uint(255*(1-smoothstep(.12,.45,idle)*smoothstep(.15,.4,stands))+.5)<<16u);
}
float3 lakeEdge(uint edge);
// AI_NAV_WATER_STEADY. The depth field may miss a beat: an edge changes from
// packets to a slope and back within a quarter of a second, and a window with
// the lake's bare side in it slid down the fall. But as long as the lake
// stands over its edge and the other side is lower, water leaves: like the row
// before, until the packets speak again. Their way is known (LipRows).
bool holdOn(uint k,uint edge,int2 s,int2 dir){
    int2 o=s+dir;
    if(!inGrid(o))return false;
    float3 brim=lakeEdge(edge);
    uint j=at(o);
    float across=ground[j]+F(hF,j);
    if(hasUpper(o)&&F(OVER+hF,j)>.05)across=max(across,upperY(o)+F(OVER+hF,j));
    // What stands over the rail of a bridge, not over its deck: behind the rail
    // the water may be a metre deep and none of it goes over.
    bool deck=!(edge&0x04000000u)&&hasUpper(s);
    uint i=at(s);
    float foot=brim.y-brim.z,sill=foot;
    if(deck){uint raw=state.Load(4u*(SILLS*cells()+min(i,j)));sill=max(sill,f16tof32((dir.x!=0?raw:raw>>16u)&65535u));}
    float stands=brim.y-sill;
    if(stands<.5||brim.y-across<.5+.25*brim.z)return false;
    // And only as much, as fast and as muddy as it is now. The row before was
    // copied as it was, and the next from that one: a bridge that a flood had
    // run over for a second poured the same clear water for half a minute.
    float2 u=deck?float2(F(TOP_U+hF,i),F(TOP_W+hF,i)):float2(F(2+hF,i),F(4+hF,i));
    Lip jet=Launch(stands,dot(u,float2(dir)),gravity);
    float silt=F((deck?SILT_OVER:SILT)+hF,i)/max(.03,brim.z);
    if(jet.q<.2)return false;
    int r=int(floor(now*drapeRate));
    bool some=false;
    [loop]for(int e=4;e>=2;--e){
        if(rowEver(k,r-e)||!rowEver(k,r-e-1))continue;
        uint a=drapeRow(cells(),k,uint(r-e-1)&(drapeRows-1u));
        uint4 x=state.Load4(a),y=state.Load4(a+16u);
        float t=asfloat(x.w)-asfloat(y.w),left=(r-e)/drapeRate;
        float3 v=float3(f16tof32(y.x&65535u),f16tof32(y.y&65535u)+gravity*t,f16tof32(y.x>>16u)),p=asfloat(x.xyz)-v*t+float3(0,.5*gravity*t*t,0);
        float flow=min(f16tof32(y.y>>16u),jet.q),head=min(f16tof32(y.z&65535u),stands);
        v.xz+=float2(dir)*(min(jet.v,dot(v.xz,float2(dir)))-dot(v.xz,float2(dir)));
        p.y=min(p.y,sill+.53*jet.h);v.y=min(v.y,0);
        float end=min(3.4,(v.y+sqrt(max(0,v.y*v.y+2*gravity*max(1,p.y-ground[j]+1))))/gravity);
        putRow(k,r-e,p+v*end-float3(0,.5*gravity*end*end,0),v-float3(0,gravity*end,0),left+end,left,flow,head,silt);
        some=true;
    }
    return some;
}
[numthreads(64,1,1)] void Pick(uint3 id:SV_DispatchThreadID){
    uint n=cells(),k=id.x;
    uint4 h=state.Load4(drapeHead(n,k));
    if(h.x==0u)return;
    float seen=asfloat(h.y);
    if(now-seen>4.5||now<seen-1){state.Store(drapeHead(n,k),0u);return;}
    if(h.z>>31u)state.Store(drapeHead(n,k)+8u,h.z&0x7fffffffu); // Drape says again whether it has it
    uint edge=h.x-1u;
    int2 s,dir,along;
    drapeWay(edge,s,dir,along);
    [branch]if(now-seen<.5&&holdOn(k,edge,s,dir)){state.Store(drapeHead(n,k)+4u,asuint(now));seen=now;}
    if(now-seen>.2)return;
    float3 p=float3(originX+pitch*s.x,asfloat(h.w),originZ+pitch*s.y);
    float d=distance(p,eye);
    if(d>40&&dot(p+float3(0,-8,0)-eye,look)<d*wide-28)return;
    uint to;
    state.InterlockedAdd(drapeBase(n),1u,to);
    if(to>=drapeShown)return;
    uint feet;
    state.InterlockedAdd(drapeBase(n)+52u,1u,feet);
    state.Store4(drapeList(n,to),uint4(heldBy(k),heldBy(drapeNext(edge,s,dir,-along,asfloat(h.w))),heldBy(drapeNext(edge,s,dir,along,asfloat(h.w))),edge));
}
// AI_NAV_WATER_JOINT. Where the lake ends over this stretch: how far from the
// middle of its column (in columns), how high it stands and how deep. The same
// points as those of the lake's own mesh (WaterVS): the falling surface begins
// at them. It used to begin where its packets said, somewhat lower and further
// out, and the lake closed the gap with a face of its own, which had another
// pattern: a band with straight ends along every edge that much water ran over.
float3 lakeEdge(uint edge){
    uint i=(edge>>2u)&0xffffffu;
    int2 s=int2(i%nx,i/nx);
    [branch]if((edge&0x04000000u)||!hasUpper(s)){
        float h=F(hF,i);
        return float3(.5,ground[i]+h,h);
    }
    uint mask=state.Load(4*(UPPER_MASK*cells()+i))&65535u;
    bool alongX=(edge&1u)==0u,positive=(edge&2u)==0u;
    uint columns=mask|(mask>>4u)|(mask>>8u)|(mask>>12u),rows=mask|(mask>>1u)|(mask>>2u)|(mask>>3u);
    uint line4=alongX?(columns&15u):((rows&1u)|((rows>>3u)&2u)|((rows>>6u)&4u)|((rows>>9u)&8u));
    float inset=line4==0u?0:.25*(positive?3-firstbithigh(line4):firstbitlow(line4)),over=F(OVER+hF,i);
    return float3(.5-min(.49,inset),upperY(s)+over,over);
}
groupshared uint drapeLive[65];
// One stretch, a row in each lane: its two ends and its middle.
[numthreads(65,1,1)] void Drape(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    uint n=cells(),j=g.x;
    bool on=j<min(state.Load(drapeBase(n)),drapeShown);
    drapeLive[lane]=0;
    [branch]if(on){
        uint4 list=state.Load4(drapeList(n,j));
        float3 held=float3(list.xyz>>16u)*(1./255.);
        [unroll]for(uint u=0;u<3u;++u)if(list[u]!=0xffffffffu)list[u]&=0xffffu;
        int2 s,dir,along;
        drapeWay(list.w,s,dir,along);
        float2 side=float2(along);
        float4 head=asfloat(state.Load4(drapeHead(n,list.x)));
        int r=int(floor(now*drapeRate))-max(0,int(lane)-1);
        float moment=lane?r/drapeRate:now;
        Row own=rowDrawn(list.x,r,moment),nb[2];
        nb[0]=rowDrawn(list.y,r,moment);nb[1]=rowDrawn(list.z,r,moment);
        // How near the tip of the tongue, or the end of the water, is: rows.
        float tip=0;
        [branch]if(own.live)tip=tipOf(list.x,r,lane)*held.x;
        float2 stone=float2(dir)*abs(head.z);
        float stoneNb[2];
        [unroll]for(int b0=0;b0<2;++b0)stoneNb[b0]=nb[b0].live?abs(asfloat(state.Load(drapeHead(n,b0?list.z:list.y)+8u))):0;
        own.p.xz+=stone;
        float3 brim=lakeEdge(list.w),brim3[3];
        brim3[0]=brim3[1]=brim3[2]=brim;
        // A stretch that has no neighbour still leaves the lake at its full
        // width, and draws in on the way down.
        float leaves=1-smoothstep(.05,.40,own.flown);
        // Ends first, the middle needs both.
        float3 at3[3],vel[3];float flow3[3],edge3[3],silt3[3];
        float3 across[3];
        // Beside its end the lake may go down as a slope (a drowned step). That is
        // no air to fray out into, white and thin: it was a pale pane that stood in
        // the water. There it keeps its body, and its side goes under the slope.
        float2 slopes=0;
        at3[1]=own.p;vel[1]=own.v;flow3[1]=own.flow;edge3[1]=tip;silt3[1]=own.silt;
        [unroll]for(int b=0;b<2;++b){
            int c=2*b;
            float sign_=b?1:-1;
            Row q=nb[b];
            [branch]if(q.live){
                uint other=state.Load(drapeHead(n,b?list.z:list.y))-1u;
                int2 s2,dir2,along2;
                drapeWay(other,s2,dir2,along2);
                q.p.xz+=float2(dir2)*stoneNb[b];
                at3[c]=.5*(own.p+q.p);vel[c]=.5*(own.v+q.v);flow3[c]=.5*(own.flow+q.flow);
                silt3[c]=.5*(own.silt+q.silt);// Where one of the two ends their common side ends: half of
                // it there was a cut straight across the last row.
                edge3[c]=min(tip,tipOf(b?list.z:list.y,r,lane)*(b?held.z:held.y));
                float3 theirs=lakeEdge(other);
                brim3[c]=float3(all(dir2==dir)?.5*(brim.x+theirs.x):brim.x,.5*(brim.yz+theirs.yz));
                across[c]=(q.p-own.p)*sign_;
            }else{
                // Nothing holds it from beside: it fans out and thins to nothing.
                // Beside a stretch whose tongue is only shorter it stays its own width.
                int2 beside=s+(b?1:-1)*along,under=beside+dir;
                [branch]if(((list.w&0x04000000u)||!hasUpper(s))&&inGrid(beside)&&inGrid(under)&&!hasUpper(beside)&&!hasUpper(under))
                    slopes[b]=F(hF,at(beside))>.5&&F(hF,at(under))>.3&&ground[at(beside)]+F(hF,at(beside))>head.w+.5?1:0;
                float flare=.5*pitch+((b?list.z:list.y)<drapeFaces?0:min(1.6,.09*own.flown*length(own.v))*(1-slopes[b])),stays=lerp(leaves,1,slopes[b]);
                at3[c]=own.p+float3(side.x,0,side.y)*(sign_*flare);vel[c]=own.v;
                flow3[c]=own.flow*stays;edge3[c]=tip*stays;silt3[c]=own.silt;
                across[c]=float3(side.x,0,side.y)*pitch;
            }
        }
        across[1]=at3[2]-at3[0];
        // Its middle is no thicker than its two sides let it be.
        flow3[1]=.5*own.flow+.25*((nb[0].live?nb[0].flow:own.flow)+(nb[1].live?nb[1].flow:own.flow));
        [unroll]for(int m=0;m<3;++m){
            float3 v=vel[m],a=across[m];
            float speed=max(.3,length(v)),fast=length(v.xz);
            // The lake comes down to the depth that it leaves with. That is not in
            // the packets; the face takes it on in the first third of a second.
            float t=own.flown,melt=exp(-t*(1./.36));
            float3 v0=v+float3(0,gravity*t,0),begin=at3[m]-v0*t+float3(0,.5*gravity*t*t,0),up0=cross(a,v0);
            up0*=(up0.y<0?-1:1)*rsqrt(max(1.e-8,dot(up0,up0)));
            begin+=up0*(.5*clamp(flow3[m]*pitch/max(.2*pitch*max(.3,length(v0)),length(cross(a,v0))),0,12.));
            // From the lake's edge to where the packet left, and that much less
            // of it with every moment since.
            float3 joint=float3(originX+pitch*(s.x+brim3[m].x*dir.x+.5*(m-1)*side.x),brim3[m].y,originZ+pitch*(s.y+brim3[m].x*dir.y+.5*(m-1)*side.y))-begin;
            joint=clamp(joint,-float3(pitch,4,pitch),float3(pitch,12,pitch))*(saturate(5*brim3[m].z)*melt);
            float3 across1=cross(a,v),lean1=cross(a,v-joint*(1./.36)),normal=lean1*rsqrt(max(1.e-8,dot(lean1,lean1)));
            float3 outward=float3(v.x,0,v.z)*(abs(v.y)/max(.05,fast))+float3(0,fast+.05,0);
            if(dot(normal,outward)<0)normal=-normal;
            float3 plain=cross(a,v);
            plain*=(dot(plain,outward)<0?-1:1)*rsqrt(max(1.e-8,dot(plain,plain)));
            float thick=clamp(flow3[m]*pitch/max(.2*pitch*speed,length(across1)),0,12.);
            // Its face and its back meet in a round nose where it ends.
            float nose=sqrt(saturate(1-(1-edge3[m])*(1-edge3[m])));
            thick*=nose;
            float rise=max(-.8*thick,joint.y*nose);
            float2 from=at3[m].xz-v.xz*t;
            float fell=.5*gravity*t*t+.1*speed*t,holds=6*pow(max(.05,flow3[m]),.32);
            // Its shape on the way down is drawn (drapeRelief in crown_drape.hlsli).
            float3 x=at3[m]+float3(joint.x,0,joint.z)
                +(plain-normal)*(.5*thick); // it leans for the light, its face stays where it is
            [branch]if(m!=1&&slopes[m/2]>0){
                float way=max(0,dot((x.xz-float2(originX,originZ))/pitch-float2(s),float2(dir)));
                int2 c0=s+(m-1)*along+int(floor(way))*dir,c1=c0+dir;
                if(inGrid(c0)&&inGrid(c1)&&!hasUpper(c0)&&!hasUpper(c1))
                    x.y=min(x.y,lerp(ground[at(c0)]+F(hF,at(c0)),ground[at(c1)]+F(hF,at(c1)),frac(way))-.4-.5*thick-max(0,rise));
            }
            int2 c2=int2(floor((x.xz-float2(originX,originZ))/pitch+.5));
            float above=100;
            if(inGrid(c2)){
                uint i2=at(c2);
                float level=ground[i2]+(state.Load(4*(BLOCK_LO*n+i2))?F(hF,i2):0);
                // Between the columns, or it went into the water in blocks.
                float2 q2=(x.xz-float2(originX,originZ))/pitch,f2=frac(q2);
                float2 sum2=0;
                [unroll]for(uint e2=0;e2<4u;++e2){
                    int2 c3=int2(floor(q2))+int2(e2&1u,e2>>1u);
                    if(!inGrid(c3)||hasUpper(c3))continue;
                    uint i3=at(c3);
                    float bed3=ground[i3];
                    if(bed3>head.w-1||!state.Load(4*(BLOCK_LO*n+i3)))continue;
                    sum2+=float2(bed3+F(hF,i3),1)*((e2&1u)?f2.x:1-f2.x)*((e2>>1u)?f2.y:1-f2.y);
                }
                if(sum2.y>.05)level=sum2.x/sum2.y;
                if(hasUpper(c2)&&x.y>upperY(c2)-.3&&any(c2!=s))level=max(level,upperY(c2)+F(OVER+hF,i2));
                // Still over the edge it left: the lake there is what it comes from.
                above=t<.12||dot(float2(c2-s),float2(dir))<=0?100:x.y-level;
            }
            float bulk=nappeBody(6*pow(max(.002,m==1||flow3[m]<=0?own.flow:flow3[m]),.32));
            uint to=drapeAt(n,j,lane,m);
            state.Store4(to,uint4(asuint(x),f32tof16(rise)|(f32tof16(.5*thick)<<16u)));
            state.Store4(to+16u,uint4(f32tof16(normal.x)|(f32tof16(normal.y)<<16u),f32tof16(normal.z)|(f32tof16(own.live?edge3[m]:-1.)<<16u),
                asuint(from)));
            state.Store4(to+32u,uint4(asuint(moment),f32tof16(t)|(f32tof16(fell/holds)<<16u),f32tof16(silt3[m]*256.)|(f32tof16(bulk)<<16u),
                f32tof16(clamp(above,-60.,200.))|(f32tof16(speed)<<16u)));
        }
        drapeLive[lane]=own.live?1:0;
        // One painter for each stretch: all of it is here, the lake draws no
        // face of its own (draped in crown_flood.hlsli).
        [branch]if(lane==0u&&own.live&&tip>.99&&nappeBody(6*pow(max(.002,own.flow),.32))>.95)
            state.Store(drapeHead(n,list.x)+8u,asuint(abs(head.z))|0x80000000u);
    }
    GroupMemoryBarrierWithGroupSync();
    if(!on||lane)return;
    uint last=0,k;
    [loop]for(k=0;k<65u;++k)if(drapeLive[k])last=k;
    [loop]for(k=0;k<last;k+=8u){
        uint to;
        state.InterlockedAdd(drapeBase(n)+20u,1u,to);
        if(to<drapeStrips)state.Store(drapeStrip(n,to),j|(k<<16u));
        if(to<drapeStrips)state.InterlockedMax(flyArgs(n)+52u,to+1u);
    }
}

// ---- AI_NAV_WATER_PUFF. Parcels of spray that fly alike become one.
// Litres are whole numbers and are added as such; place and velocity are the
// mean by litres, so momentum stays; the spread of the places becomes the
// width of the puff. Two rounds over the parcels with a table between them.
struct Puff {float3 p;float age;float3 v;uint seed;};
uint puffAt(uint k){return dropBase(cells(),hF)+headerBytes+k*dropBytes;}
Puff puffLoad(uint a){
    uint4 x=state.Load4(a),y=state.Load4(a+16u);
    Puff p;p.p=asfloat(x.xyz);p.age=asfloat(x.w);p.v=asfloat(y.xyz);p.seed=y.w;
    return p;
}
// Who takes the others in: the heaviest, since a puff has a face of its own
// (AI_NAV_WATER_RAGS). A third of a second after the blow the eye follows
// single ones; from then on only crumbs still join.
static const float puffYoung=.3;
uint puffRank(uint litres,uint id){return ((1023u-min(litres,1023u))<<20u)|(id&0xfffffu);}
float puffCell(){return asfloat(state.Load(brinkBase(cells())+32u));}
// Where and which way: 2.5 km across before a place comes up again. 0: alone.
uint puffKey(Puff p,float size,out float3 centre){
    centre=0;
    if(p.age>.5*puffGone)return 0;
    bool flake=p.age<0;
    uint kind=p.seed>>28u;
    // What still rides in a spout or on a leak is part of that.
    if(!flake&&(kind==4u||kind==5u||kind==7u||puffLitres(p.seed)>=512u||(p.age>puffYoung&&puffLitres(p.seed)>=8u)))return 0;
    int3 c=int3(floor(p.p/size));
    centre=(float3(c)+.5)*size;
    uint way=flake?0u:(p.v.y<-6?0u:p.v.y<0?1u:p.v.y<6?2u:3u)|(p.v.x<0?4u:0u)|(p.v.z<0?8u:0u);
    uint high=flake?63u:uint(c.y+6300)%63u;
    return 1u+((uint(c.x)&2047u)|((uint(c.z)&2047u)<<11u)|(high<<22u)|(way<<28u))%0xfffffffeu;
}
[numthreads(256,1,1)] void PuffClear(uint3 id:SV_DispatchThreadID){
    uint a=puffSlot(cells(),id.x);
    state.Store4(a,uint4(0,0,0xffffffffu,0));state.Store4(a+16u,0);state.Store4(a+32u,0);
}
[numthreads(64,1,1)] void PuffGather(uint3 id:SV_DispatchThreadID){
    uint n=cells();
    if(id.x>=min(state.Load(dropBase(n,hF)+4u),dropsMax))return;
    uint from=puffAt(id.x),old;
    Puff p=puffLoad(from);
    float3 centre;
    uint key=puffKey(p,puffCell(),centre);
    if(!key)return;
    uint slot=randomBits(key)&(puffSlots-1u),a=0;
    bool found=false;
    [loop]for(uint k=0;k<16u&&!found;++k){
        a=puffSlot(n,(slot+k)&(puffSlots-1u));
        state.InterlockedCompareExchange(a,0u,key,old);
        found=old==0u||old==key;
    }
    if(!found)return;
    state.InterlockedAdd(a+12u,1u,old);
    if(p.age<0){
        // Flakes of foam own no water: three to a place are enough.
        if(old>=3u)state.Store(from+12u,asuint(puffGone));
        return;
    }
    int m=int(puffLitres(p.seed));
    float3 d=p.p-centre;
    float reach=puffReach(p.seed);
    int3 at3=int3(round(d*1024))*m,v3=int3(round(p.v*256))*m;
    state.InterlockedAdd(a+4u,uint(m),old);
    state.InterlockedMin(a+8u,puffRank(m,id.x),old);
    state.InterlockedAdd(a+16u,asuint(at3.x),old);
    state.InterlockedAdd(a+20u,asuint(at3.y),old);
    state.InterlockedAdd(a+24u,asuint(at3.z),old);
    state.InterlockedAdd(a+28u,uint(p.age*256)*uint(m),old);
    state.InterlockedAdd(a+32u,asuint(v3.x),old);
    state.InterlockedAdd(a+36u,asuint(v3.y),old);
    state.InterlockedAdd(a+40u,asuint(v3.z),old);
    state.InterlockedAdd(a+44u,uint((reach*reach+dot(d,d))*256*m+.5),old);
}
[numthreads(64,1,1)] void PuffStore(uint3 id:SV_DispatchThreadID){
    uint n=cells();
    if(id.x>=min(state.Load(dropBase(n,hF)+4u),dropsMax))return;
    uint to=puffAt(id.x);
    Puff p=puffLoad(to);
    if(p.age<0)return;
    float3 centre;
    uint key=puffKey(p,puffCell(),centre);
    if(!key)return;
    uint slot=randomBits(key)&(puffSlots-1u),a=0;
    bool found=false;
    [loop]for(uint k=0;k<16u&&!found;++k){
        a=puffSlot(n,(slot+k)&(puffSlots-1u));
        found=state.Load(a)==key;
    }
    if(!found)return;
    uint4 x=state.Load4(a),y=state.Load4(a+16u),z=state.Load4(a+32u);
    if(x.w<2u||x.y>1023u)return;           // alone, or too much for one
    if(x.z!=puffRank(puffLitres(p.seed),id.x)){state.Store(to+12u,asuint(puffGone));return;}
    float per=rcp(float(x.y));
    float3 d=float3(asint(y.xyz))*(per/1024),v=float3(asint(z.xyz))*(per/256);
    float reach=sqrt(max(0,float(z.w)*(per/256)-dot(d,d)));
    state.Store4(to,asuint(float4(centre+d,float(y.w)*(per/256))));
    state.Store4(to+16u,uint4(asuint(v),puffPack(p.seed,x.y,reach)));
}
// AI_NAV_WATER_FLYING. The list of the puffs, once those that fly alike are one.
[numthreads(64,1,1)] void PuffShow(uint3 id:SV_DispatchThreadID){
    uint n=cells();
    if(id.x>=min(state.Load(dropBase(n,hF)+4u),dropsMax))return;
    Puff p=puffLoad(puffAt(id.x));
    if(p.age<0||p.age>4.2||((p.seed>>30u)==1u&&(p.seed&0x20000000u)==0))return;
    float reach=puffReach(p.seed),wide1=2*reach+.6;
    [branch]if(!inView(p.p,2+2*reach))return;
    uint to,code,mask=flyBlocks(p.p,min(float(dropsPuff),4.*puffLitres(p.seed)),wide1*wide1,randomBits((p.seed&4095u)*97u+13u),code);
    [branch]if(!mask)return;
    state.InterlockedAdd(flyArgs(n)+4u,countbits(mask),to);
    [loop]for(;mask;mask&=mask-1u){
        if(to<flyCapacity)state.Store(flyItem(n,to),id.x|(firstbitlow(mask)<<20u)|(code<<23u));
        ++to;
    }
}
