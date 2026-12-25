// Passive pulse. Transport h*C through exactly the accepted mass fluxes.
// C has no feedback into momentum, material, spray decisions or optics in
// normal play. This UAV is bound lazily by the test build.
RWByteAddressBuffer lab:register(u2);
bool tracing(){return (flags&4u)!=0;}
void sprayMeter(uint slot,uint n){
    [branch]if((flags&16u)&&n){uint old;lab.InterlockedAdd(sprayMeters+4*slot,n,old);}
}
bool injecting(){return (flags&8u)!=0;}
bool recording(){return (flags&16u)!=0;}
float labelAt(uint i,bool roof){
    return asfloat(lab.Load(dyeField(cells(),hIn+(roof?2u:0u),i)));
}
float tagConcentration(uint i,bool roof,float h){
    return h>0?saturate(labelAt(i,roof)/max(h,1.e-12)):0;
}
// 64-bit fixed-point totals in units of 2^-26 m³. Read only after a
// dispatch barrier. Water masses in the solver retain float precision.
void measureDye(uint address,float volume){
    if(volume<=0)return;
    float blocks=floor(volume*(1./64.));
    uint lo=(uint)round((volume-blocks*64.)*67108864.);
    uint old;
    lab.InterlockedAdd(address,lo,old);
    uint hi=(uint)blocks+(old+lo<old?1u:0u);
    if(hi)lab.InterlockedAdd(address+4,hi,old);
}
// Integrated measurements, not samples of a single substep. Subtraction
// at the recorder gives the exact interval even with two steps per tick.
// 0 free edge, 1 aperture, 2 wall crest, 3 plunge, 4 airborne wall hit,
// 5 collision of two currents, 6 convex ground break. Bench only.
void hydroMeter(uint kind,float volume,float speed,float third,float fourth){
    uint addr=hydroMeters+32u*kind;
    measureDye(addr,volume);
    measureDye(addr+8,volume*speed);
    measureDye(addr+16,third);
    measureDye(addr+24,fourth);
}
void meterExit(uint kind,float volume,float normal,float drop,float vertical){
    [branch]if(recording()&&volume>0&&normal>0){
        float time=drop<=0?0.:(sqrt(vertical*vertical+2.*gravity*drop)+vertical)/gravity;
        hydroMeter(kind,volume,normal,volume/normal,volume*normal*time);
    }
}
void meterLift(uint kind,float volume,float normal,float vy){
    [branch]if(recording()&&volume>0&&vy>0)
        hydroMeter(kind,volume,normal,volume*vy,volume*vy*vy/(2.*gravity));
}
// Signed first-contact distance projected on the original outward normal.
// Store positive and negative moments separately for monotone counters.
void meterLanding(Fall p){
    [branch]if(recording()&&(p.edge>>26u)<2u){
        uint addr=landingMeters+24u*(p.edge>>26u);
        uint cell=(p.edge>>2u)&0xffffffu;
        float2 d=p.p.xz-float2(originX,originZ)-float2(cell%nx,cell/nx)*pitch;
        float range=((p.edge&1u)?d.y:d.x)*((p.edge&2u)?-1.:1.)-.501*pitch;
        float volume=float(p.units)*fallUnit;
        measureDye(addr,volume);
        measureDye(addr+(range<0?16u:8u),volume*abs(range));
    }
}
[numthreads(64,1,1)]
void ClearDye(uint3 id:SV_DispatchThreadID){
    uint i=id.x+65535u*64u*id.y;
    if(i<cells()){
        [unroll]for(uint k=0;k<5;k++)lab.Store(dyeField(cells(),k,i),0);
    }
    for(uint j=i;j<2u*dropsMax;j+=cells()){
        if(i>=cells())break;
        lab.Store(probeBytes+4*j,0);
    }
    if(i<32)lab.Store(i*4,0);
    if(i<8)lab.Store(512u+i*4,0); // integrated breach discharges, before the hit ring
    if(i<16)lab.Store(sprayMeters+i*4,0);
    if(i<8u*hydroKinds)lab.Store(hydroMeters+i*4,0);
    if(i<12u)lab.Store(landingMeters+i*4,0);
}
void beginDye(){
    lab.Store4(32,0);lab.Store4(48,0);lab.Store(68,0);
}
void seedDye(uint i,uint2 xy){
    lab.Store(dyeField(cells(),hOut,i),0);
    lab.Store(dyeField(cells(),hOut+2u,i),0);
    if(!injecting())return;
    float2 dp=float2(originX,originZ)+pitch*float2(xy)-tracer.xy;
    if(dot(dp,dp)>tracer.z*tracer.z)return;
    bool roof=hasUpper(i)&&F(OVER+hIn,i)>.015;
    // By default put a single pulse only in exposed water, never dye
    // the river under a bridge while tracing the traffic above it.
    if(hasUpper(i)&&!roof)return;
    float h=F((roof?OVER:0u)+hIn,i);
    if(h<=.015)return;
    lab.Store(dyeField(cells(),hIn+(roof?2u:0u),i),asuint(h));
    measureDye(0,h*pitch*pitch);
}
void depositDye(uint i,bool roof,float amount){
    uint address=dyeField(cells(),hOut+(roof?2u:0u),i);
    uint before=lab.Load(address),previous;
    [allow_uav_condition]while(true){
        lab.InterlockedCompareExchange(address,before,asuint(asfloat(before)+amount),previous);
        if(previous==before)break;
        before=previous;
    }
}
void traceSample(uint address,Fall p,float time){
    lab.Store4(address,uint4(p.edge,p.birth,asuint(p.p.x),asuint(p.p.y)));
    lab.Store4(address+16,asuint(float4(p.p.z,time,p.dye,float(p.units)*fallUnit)));
    lab.Store4(address+32,asuint(float4(p.v,p.initialY)));
}
void traceImpact(Fall p,float when){
    float v=float(p.units)*fallUnit*p.dye;
    measureDye(24,v);
    if(recording()&&p.dye>=.001){
        uint slot;
        lab.InterlockedAdd(64,1,slot);
        traceSample(hitOffset+48*(slot%hitSlots),p,when);
    }
}
// An initial condition on a rectangular set of dry, exposed cells.
// Coordinates belong to the caller, never to the solver.
[numthreads(8,8,1)]
void FillReservoir(uint3 id:SV_DispatchThreadID){
    uint x,z;
    if(!cell(id.xy,x,z))return;
    uint i=at(x,z);
    // A suspended object leaves the bed below it accessible.
    if(floorSolid(i)||ground[i]+tracer.x>underCeiling(i))return;
#if defined(CROWN_WAVE_LINKS)
    [branch]if(tracer.y>0){
        if(ground[i]<tracer.x){S(hIn,i,tracer.x-ground[i]);S(LEVEL,i,tracer.x);}
        return;
    }
#endif
    S(hIn,i,tracer.x);S(LEVEL,i,ground[i]+tracer.x);
}
void readGauge(uint k){
    float4 pair=gauges[k/2];
    float2 pos=k%2?pair.zw:pair.xy;
    int2 xy=int2(round((pos-float2(originX,originZ))/pitch));
    uint where=128+64*k;
    lab.Store2(72u+8u*k,0);
    if(any(xy<0)||any(xy>=int2(nx,nz))){
        lab.Store4(where,0);lab.Store4(where+16,0);lab.Store4(where+32,0);lab.Store4(where+48,0);return;
    }
    uint i=at(xy.x,xy.y);
    float2 hit=unpackValues(lab.Load(dyeField(cells(),4,i)));
    // CWF5. Centre height and the local normal gradient are independent
    // observations of the short-wave solver, not of the dye colour.
    bool roof=hasUpper(i)&&F(OVER+hIn,i)>.019;
    uint page=rippleIndex(i,roof,hIn);
    if(page&&page<=wavePages){
        uint key=waveOwner(cells(),hIn,page-1u);
        if(state.Load(key)==(i|(roof?waterTileTop:0))){
            uint base=(page-1u)*64u+27u;
            float2 avg=0;
            [unroll]for(uint k2=0;k2<4u;++k2){
                uint n=base+(k2&1u)+8u*(k2>>1u);
                float y=unpackValues(state.Load(waveState(cells(),hIn,n))).x;
                float2 slope=unpackValues(state.Load(waveNormal(cells(),n)));
                avg+=float2(y,length(slope))*.25;
            }
            lab.Store2(72u+8u*k,asuint(avg));
        }
    }
    lab.Store4(where,asuint(float4(ground[i],F(LEVEL,i),F(hIn,i),F(uIn,i))));
    lab.Store4(where+16,asuint(float4(F(wIn,i),upperY(i),F(OVER+hIn,i),F(TOP_U+hIn,i))));
    lab.Store4(where+32,asuint(float4(F(TOP_W+hIn,i),labelAt(i,false),labelAt(i,true),F(SILT+hIn,i))));
    lab.Store4(where+48,asuint(float4(F(SILT_OVER+hIn,i),hit,F(RESERVE,i))));
}
void saveGrid(uint2 id){
    if(any(id>=sampleSide))return;
    int2 centre=int2(round((region.xy-float2(originX,originZ))/pitch));
    int2 xy=centre+int2(id)-int(sampleSide/2);
    uint where=gridOffset+48*(id.x+id.y*sampleSide);
    if(any(xy<0)||any(xy>=int2(nx,nz))){
        lab.Store4(where,0);lab.Store4(where+16,0);lab.Store4(where+32,0);return;
    }
    uint i=at(xy.x,xy.y);
    float2 hit=unpackValues(lab.Load(dyeField(cells(),4,i)));
    lab.Store4(where,asuint(float4(ground[i],F(LEVEL,i),F(uIn,i),F(wIn,i))));
    lab.Store4(where+16,asuint(float4(upperY(i),F(OVER+hIn,i),F(TOP_U+hIn,i),F(TOP_W+hIn,i))));
    lab.Store4(where+32,uint4(asuint(labelAt(i,false)),asuint(labelAt(i,true)),
                             asuint(F(hIn,i)),packValues(hit)));
}
