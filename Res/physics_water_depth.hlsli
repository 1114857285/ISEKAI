// AI_NAV_PHYSICS_WATER. Column balance (h, hu, hw, suspended fines).
float4 conserved(uint i,bool roof){
    float h=F(roof?OVER+hIn:hIn,i);
    return float4(h,h*velocityAt(i,roof),F((roof?SILT_OVER:SILT)+hIn,i));
}
float4 arrivals(uint i,bool roof){
    return float4(F(roof?OVER+hOut:hOut,i),F(roof?TOP_U+hOut:uOut,i),
                  F(roof?TOP_W+hOut:wOut,i),F((roof?SILT_OVER:SILT)+hOut,i));
}
float4 transfer(uint i,uint j,uint2 xy,float2 dir,bool elevated,out float outflow,out float dyed,out float launch){
    bool alongX=dir.x!=0,positive=dir.x+dir.y>0;
    uint face=positive?i:j;
    uint field=elevated?(alongX?OVER_X:OVER_Z):(alongX?QX:QZ);
    uint normal=elevated?(alongX?TOP_MOM_X:TOP_MOM_Z):(alongX?MOM_X:MOM_Z);
    float q=(positive?1:-1)*F(field,face);
    float2 forces=unpackValues(state.Load(4*(normal*cells()+face)))*32;
    float force=positive?forces.x:forces.y;
    outflow=0;dyed=0;launch=0;
    float correction=0;
    [branch]if(q==0&&force==0)return 0;
    uint donor=q>=0?i:j,receiver=q>=0?j:i;
    bool roof=elevated&&hasUpper(donor);
    float limit=limitAt(donor,roof);
    float2 v=velocityAt(donor,roof);
    float depth=F(roof?OVER+hIn:hIn,donor);
    float sediment=F((roof?SILT_OVER:SILT)+hIn,donor)/max(depth,1.e-10);
    q*=limit;
    [branch]if(elevated&&q!=0&&(roof||!hasUpper(receiver))){
        float base=roof?upperY(donor):ground[donor];
        float lip=roof?max(base,sillAt(face,field)):base;
        float other=hasUpper(receiver)?upperY(receiver)+F(OVER+hIn,receiver):lowerLevel(receiver,F(hIn,receiver));
        // Both ends evaluate the same support test before either updates.
        // No neighbour credit until the actual ballistic collision.
        [branch]if(!roof||base>other+.08){
            if(q<0)return 0;
            float sent=releaseFall(i,xy,dir,q,lip,depth-(lip-base),sediment,other,roof,limit,launch,correction);
            limit*=sent/q;q=sent;
            outflow=sent;
        }
    }
    // Negative means direct receiving flux. Positive identifies only the
    // amount that really entered flight, after limiting and allocation.
    if(q<0)outflow=q;
    [branch]if(tracing())dyed=q*tagConcentration(donor,roof,depth);
    float2 momentum=dir*(force*limit+correction)+(1-abs(dir))*v*q;
    return float4(q,momentum,q*sediment);
}
float friction(float h,float speed){
    return Drag(h,speed,dt*gravity*manning2);
}
float2 finishFlow(float4 balance,float h){
    if(h<=dry)return 0;
    float2 v=balance.yz/max(dry,balance.x);
    float speed=length(v);
    // Keep the explicit two-dimensional CFL bound at very thin fronts
    // and extreme, repeated magical injections.
    float cap=CurrentLimit(h,pitch,dt,gravity);
    return v*min(friction(max(h,.001),speed),cap/max(speed,.001));
}

float2 tagBalance(float before,float finalH,float amount){
    float concentration=before>0?saturate(amount/max(before,1.e-12)):0;
    // Debit the labelled share of the actual depth removed. Reconstructing
    // the entire label from h*(tag/h) registered fictitious drain in a
    // sealed tank, by keeping only the positive half of the rounding error.
    float loss=max(0,before-finalH)*concentration;
    measureDye(8,loss*pitch*pitch);
    return float2(concentration,clamp(amount-loss,0,finalH));
}
void storeTag(uint i,bool roof,float label,float retained,float startH,float h){
    float mass=clamp(retained-label*max(0,startH-h),0,h);
    lab.Store(dyeField(cells(),hOut+(roof?2u:0u),i),asuint(mass));
    measureDye(roof?40:32,mass*pitch*pitch);
}
#include "physics_water_strike.hlsli"
// Only this thread writes this column. The surface pass reads history
// after the last substep. Never read the new value in a neighbour flux.
void wetBank(uint i,float h,float u,bool covered){
    uint address=4*(SHORE_HISTORY*cells()+i);
    uint old=state.Load(address);
    if(!old&&max(h,u)<.002)return;
    float2 previous=float2(bankCover(old,false),bankCover(old,true));
    bool sealed=floorSolid(i);
    float2 depth=float2(sealed?0:h,covered?u:0);
    float2 target=smoothstep(.002,.076,depth);
    // Propagating fronts reach full coverage in 90 ms. A dry column
    // takes 210 ms to close, then its material keeps the contact time.
    float2 phase=previous+clamp(target-previous,-dt*4.8,dt*11.);
    uint2 bits=uint2(round(saturate(phase)*63.));
    if(sealed)bits.x=0;
    if(!covered)bits.y=0;
    uint stamp=old&0xfffffu;
    // Deck water alone must not stamp the soil under the bridge.
    if(depth.x>.006)stamp=summaryStride;
    if(stamp&&summaryStride>stamp+96u)stamp=0;
    if(sealed)stamp=0;
    uint next=stamp|(bits.x<<20u)|(bits.y<<26u);
    if(next!=old){
        state.Store(address,next);
        if((flags&16u)&&!sealed){
            if(!((old>>20u)&63u)&&bits.x)sprayMeter(6,1);
            if(((old>>20u)&63u)&&!bits.x)sprayMeter(7,1);
        }
    }
}
[numthreads(8,8,1)]
void Depth(uint3 id:SV_DispatchThreadID){
    uint x,z;
    if(!cell(id.xy,x,z))return;
    uint i=at(x,z);
    bool covered=hasUpper(i);
    float4 impact=arrivals(i,false),topImpact=arrivals(i,true);
    float4 low=conserved(i,false)+impact,top=conserved(i,true)+topImpact;
    float4 bank=0,launch=0;
    float4 approach=0,approachTop=0,feed=0,feedTop=0;
    float2 closing=0;
    Front front=(Front)0,topFront=(Front)0;
    float2 oldDepth=float2(F(hIn,i),F(OVER+hIn,i));
    float2 incoming=0,white=0;
    float2 oldV=velocityAt(i,false),oldTopV=velocityAt(i,true);
    float2 dye=0;
    [branch]if(tracing()){
        dye=float2(labelAt(i,false)+asfloat(lab.Load(dyeField(cells(),hOut,i))),
                    labelAt(i,true)+asfloat(lab.Load(dyeField(cells(),hOut+2u,i))));
    }
    float fluxScale=dt/pitch;
    [loop]for(uint k=0;k<4;++k){
        int2 dir=k==0?int2(1,0):k==1?int2(-1,0):k==2?int2(0,1):int2(0,-1);
        uint2 n=uint2(int2(x,z)+dir);
        float4 axis=max(0.,float4(dir.x,-dir.x,dir.y,-dir.y));
        // The active rectangle grows a dry cell per step. Outside it
        // MOM_X/MOM_Z may be 0xffffffff (no solid). Interpreting that
        // footprint as FP16 can destroy an entire advancing row.
        if(n.x-x0>=wx||n.y-z0>=wz)continue;
        uint j=at(n.x,n.y);
        float q,tagFlux,vn;
        low-=fluxScale*transfer(i,j,uint2(x,z),dir,false,q,tagFlux,vn);
        if(q<0){
            float add=-q*fluxScale;
            incoming.x+=add;white.x+=add*previousFoam(j).x;
            approach+=axis*max(0.,-dot(velocityAt(j,false),dir));
            feed+=add*axis;
        }
        dye.x-=tagFlux*fluxScale;
        closing.x=max(closing.x,intercept(front,i,j,dir,false,covered,oldV,oldDepth.x));
        [branch]if(covered||hasUpper(j)||ground[i]-ground[j]>1.5*pitch){
            float4 crossing=fluxScale*transfer(i,j,uint2(x,z),dir,true,q,tagFlux,vn);
            dye-=fluxScale*tagFlux*(covered?float2(0,1):float2(1,0));
            // An overfall gives no credit here. Its water, sediment and
            // impact arrive through landShare at the actual contact time.
            if(q<0){
                if(covered&&hasUpper(j)){
                    approachTop+=axis*max(0.,-dot(velocityAt(j,true),dir));
                    feedTop+=(-q*fluxScale)*axis;
                }
                float2 faceFoam=previousFoam(j);
                float2 add=-q*fluxScale*(covered?float2(0,1):float2(1,0));
                incoming+=add;white+=add*(hasUpper(j)?faceFoam.y:faceFoam.x);
            }
            if(covered)closing.y=max(closing.y,intercept(topFront,i,j,dir,true,true,oldTopV,oldDepth.y));
            if(covered)top-=crossing;
            else low-=crossing;
            bank+=q*axis;
            launch+=vn*axis;
        }
    }
    // Local stage rise due to the finite-volume transport only. Exclude
    // returning ejecta, sources and disappearing supports on both levels.
    float2 pile=max(0.,(float2(low.x,top.x)-float2(impact.x,topImpact.x)-oldDepth)/dt);
    // A vanishing support joins the open column without losing momentum.
    if(!covered){low+=top;top=0;dye=float2(dye.x+dye.y,0);}
    uint returnedTop=state.Load(4*(RETURN_TOP*cells()+i));
    if(returnedTop)state.Store(4*(RETURN_TOP*cells()+i),0);
    uint returned=state.Load(4*(RETURN*cells()+i));
    float2 returns=float2(returned,returnedTop);
    if(!covered){returns.x+=returns.y;returns.y=0;}
    low.x+=returns.x*(dropVolume/(pitch*pitch));
    top.x+=returns.y*(dropVolume/(pitch*pitch));
    // No read/write alias: MoveDrops has retired and the neighbours
    // never read this cell's return count. Zero launch means no packet.
    if(returned||any(launch>0.)){
        uint4 bytes=uint4(min(255.,round(32.*sqrt(launch))));
        state.Store(4*(RETURN*cells()+i),bytes.x|(bytes.y<<8u)|(bytes.z<<16u)|(bytes.w<<24u));
    }
    if(pours&&openSource(i)){
        float2 pos=float2(originX,originZ)+pitch*float2(x,z);
        for(uint a=0;a<pours;++a){
            Pour s=pourList[a];
            float2 r=(pos-s.centre)/s.radius;
            low.x+=dt*s.rate*max(0,1-dot(r,r))*F(WATER_FIELDS,a);
        }
    }
    bool edgeSink=(flags&1u)&&(x==0||z==0||x+1==nx||z+1==nz);
    float h=edgeSink?0:max(0,low.x-WaterDrainage(F(hIn,i),drain,dt));
    float topWater=edgeSink?0:max(0,top.x-WaterDrainage(F(OVER+hIn,i),drain,dt));
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_MUD. The gutters do not take it, and it has a strength.
    float mud=low.x>.02?min(MUD_MOST,max(0,low.w)/low.x):0;
    [flatten]if(mud>=MUD_FROM&&!edgeSink)h=max(0,low.x);
#endif
    float2 velocity=finishFlow(low,h),topSpeed=finishFlow(top,topWater);
#if defined(CROWN_FLIP)
    [branch]if(mud>=MUD_FROM)velocity*=MudSlow(mud,h,length(velocity),dt);
#endif
    float speed=length(velocity);
    float load=max(0,low.w),reserve=F(RESERVE,i),carried=max(0,top.w);
    if(topWater<dry){reserve+=carried;carried=0;}
    float scour=smoothstep(1.2,11,speed)*smoothstep(.03,.55,h);
    // Original paving shields the available fines until the surface is
    // actually cut or buried. A new deposit can be picked up again.
    float loose=smoothstep(.015,.31,abs(ground[i]-reference[i]));
    float exposed=1-saturate(BedPaving(reference[cells()+i]))*(1-loose);
    float erodible=max(0,reserve-.012*(1-exposed));
    float entrain=min(erodible,min(dt*(.00084+.0035*loose)*scour,max(0,.004*h-load)));
    float heavy=load;
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_SILT. Sand drops out within seconds. The clay and silt in
    // it, about as much as a clear flood can pick up (.4 %), stay in the
    // water for hours: a flood that has taken a bank along is brown for good.
    heavy=max(0,load-.004*h);
    if(mud>=MUD_FROM)heavy=0;       // the grains hold each other up; Elements::Mud lays it down
#endif
    float settle=h<dry?load:min(load,dt*(.07+.36*(1-scour))*heavy);
    load+=entrain-settle;
    S(RESERVE,i,reserve+settle-entrain);
    float2 oldFoam=previousFoam(i);
    float2 remaining=max(0,float2(low.x,top.x)-incoming-float2(impact.x,topImpact.x));
    if(!covered&&oldDepth.y>0)
        oldFoam.x=dot(oldDepth,oldFoam)/max(.000001,oldDepth.x+oldDepth.y);
    float2 foam=(oldFoam*remaining+white)/max(.000001,remaining+incoming);
    float2 amount=float2(impact.x,topImpact.x);
    // Energy never crosses between the bridge and the river below.
    float2 energy=float2(F(LEVEL,i),F(FOAM,i));
    float2 down=sqrt(max(0,energy/max(1.e-9,amount)));
    float2 splash=smoothstep(.005,.17,amount*down)*smoothstep(1.5,10.,down);
    float2 compression=float2(Breaking(closing.x,oldDepth.x,gravity),Breaking(closing.y,oldDepth.y,gravity));
    // Impact foam persists and is then transported by the same fluxes.
#if defined(CROWN_WAVE_LIVELY)||defined(CROWN_NEAR_WAVES)
    // AI_NAV_WATER_FRONT: what reaches dry ground fast arrives as white water,
    // for about sqrt(d/g) behind the edge (Chanson 2004). A head raises the
    // depth as it comes; a thin sheet that runs on evenly is clear.
    foam.x=max(foam.x,.92*smoothstep(2.2,5.,length(oldV)+speed*step(oldDepth.x,.05))*(1-smoothstep(.04,.45,oldDepth.x))*smoothstep(.1,.5,(h-oldDepth.x)/dt));
#endif
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_AIR. Falls, thrown crests and litres of spray (which come
    // down at some 6 m/s) are one power on the square metre.
    float2 stir=unpackValues(state.Load(stirAt(cells(),i)))*exp(-dt/stirMemory);
    stir=min(60000,stir+500.*(energy+sprayStirs*36.*returns*(dropVolume/(pitch*pitch)))*(1./stirMemory));
    state.Store(stirAt(cells(),i),packValues(stir));
    beaten=float2(airTaken(stirOf(stir.x)),airTaken(stirOf(stir.y)));
    // A wave that shoots up a wall, or drops back from it, by three to ten metres
    // a second. The same swell in open water is no blow: nothing stands in its way.
    float climb=airTaken(.13*abs(h-oldDepth.x)/dt)*smoothstep(.3,1.,h);
    [branch]if(climb>.02){
        float wall=0,top0=ground[i]+h;
        [unroll]for(int side=0;side<8;++side){
            int2 away=(side&1?int2(0,1):int2(1,0))*(side&2?-1:1)*(side&4?2:1);
            int2 q=clamp(int2(x,z)+away,0,int2(nx,nz)-1);
            wall=max(wall,smoothstep(-1.,1.,ground[at(q.x,q.y)]-top0));
        }
        beaten.x=max(beaten.x,climb*wall);
    }
    foam=foam*rcp(1+dt*1.08)+2.5*dt*beaten*(1-foam)+dt*2.9*compression;
#else
    foam=foam*rcp(1+dt*1.08)+min(.24,.015*returns)+dt*2.9*compression+.28*splash;
#endif
    if(h<.012)foam.x=0;
#if defined(CROWN_FLIP)
    if(mud>=MUD_FROM)foam.x=0;
#endif
    if(topWater<.012)foam.y=0;
    float2 tag=0,retained=0,preLaunch=float2(h,topWater);
    [branch]if(tracing()){
        float2 lowerTag=tagBalance(low.x,h,dye.x),upperTag=tagBalance(top.x,topWater,dye.y);
        tag=float2(lowerTag.x,upperTag.x);
        retained=float2(lowerTag.y,upperTag.y);
        float2 recent=unpackValues(lab.Load(dyeField(cells(),4,i)));
        lab.Store(dyeField(cells(),4,i),packValues(max(splash,recent*rcp(1+4.*dt))));
    }
#if defined(CROWN_FLIP)
    // The litres of spray brought momentum too: divide by all that came down.
    impact.yz*=impact.x/max(1.e-9,impact.x+returns.x*(dropVolume/(pitch*pitch)));
    topImpact.yz*=topImpact.x/max(1.e-9,topImpact.x+returns.y*(dropVolume/(pitch*pitch)));
#endif
    uint2 xy=uint2(x,z);
    // Keep the original launch order. In each stage, process the bed
    // first, then the optional top layer, sharing the expensive emitter.
    float2 agitation=0;
    uint bands=covered?2u:1u;
    bool parcels=false;
#if defined(CROWN_FLIP)
    // The particles make their own crests and spray (AI_NAV_WATER_FLIP).
    parcels=state.Load(flipColumn(cells(),flipSlot(int2(xy)))+COL_OWNER)==i+1u;
    if(parcels)bands=0u;
#endif
    [loop]for(uint rb=0;rb<bands;rb++){
        bool roof=rb!=0;
        float depth=roof?topWater:h,received=roof?incoming.y:incoming.x;
        if(depth<=.065||received<=.001)continue;
        float suspended=roof?carried:load;
        float a=reboundAt(i,xy,roof,roof?approachTop:approach,roof?feedTop:feed,roof?oldDepth.y:oldDepth.x,
                          received,roof?pile.y:pile.x,roof?tag.y:tag.x,depth,suspended);
#if defined(CROWN_FLIP)
        a*=roof?beaten.y:beaten.x;
#endif
        if(roof){topWater=depth;carried=suspended;agitation.y=a;}
        else{h=depth;load=suspended;agitation.x=a;}
    }
    [loop]for(uint bankLayer=0;bankLayer<bands;bankLayer++){
        bool roof=bankLayer!=0;
        float depth=roof?topWater:h;
        Front wall=front;
        if(roof)wall=topFront;
        if(depth<=.065||wall.response<.018)continue;
        float suspended=roof?carried:load;
        float2 flowNow=roof?topSpeed:velocity;
        float a=turnFront(i,xy,roof,wall,roof?oldDepth.y:oldDepth.x,
                          roof?oldTopV:oldV,roof?pile.y:pile.x,roof?tag.y:tag.x,depth,suspended,flowNow);
#if defined(CROWN_FLIP)
        if(roof)topSpeed=flowNow;else velocity=flowNow;
#endif
        if(roof){topWater=depth;carried=suspended;agitation.y=max(agitation.y,a);}
        else{h=depth;load=suspended;agitation.x=max(agitation.x,a);}
    }
    [branch]if(region.z>0){
        float2 impulse=0;
        [loop]for(uint b=0;b<bands;b++){
            bool roof=b!=0;
            float depth=roof?topWater:h,suspended=roof?carried:load;
            float2 speedNow=roof?topSpeed:velocity;
            float a=strikeWater(i,xy,roof,roof?tag.y:tag.x,depth,speedNow,suspended);
            if(roof){topWater=depth;carried=suspended;topSpeed=speedNow;impulse.y=a;}
            else{h=depth;load=suspended;velocity=speedNow;impulse.x=a;}
        }
        foam+=.62*impulse;
        agitation=max(agitation,impulse);
    }
    [branch]if(h>.02&&openingCount>0&&(openingMask&OpeningBit(i)))
        bleedThrough(i,xy,tag.x,h,load);
    foam+=dt*2.3*agitation;
    S(SILT+hOut,i,max(0,load));
    S(SILT_OVER+hOut,i,max(0,carried));
    if(covered&&(topWater>.025||any(bank>0))){
        emitWater(i,x,z,true,oldDepth.y,topWater,topSpeed,compression.y,closing.y,incoming.y,bank,launch,tag.y);
        burst(i,uint2(x,z),true,topWater,topSpeed,topImpact.x>0?topImpact.yz/topImpact.x:oldTopV,
              amount.y,down.y,tag.y);
    }
    if(h>.025){
        [branch]if(!parcels)
        emitWater(i,x,z,false,oldDepth.x,h,velocity,compression.x,closing.x,incoming.x,
                  covered?0:bank,covered?0:launch,tag.x);
        // Water that comes down from above throws up its fine spray on any
        // water, whoever holds it (AI_NAV_WATER_PLUNGE).
        burst(i,uint2(x,z),false,h,velocity,impact.x>0?impact.yz/impact.x:oldV,
              amount.x,down.x,tag.x);
    }
    [branch]if(tracing()){
        storeTag(i,false,tag.x,retained.x,preLaunch.x,h);
        storeTag(i,true,tag.y,retained.y,preLaunch.y,topWater);
    }
    state.Store(4*(FOAM*cells()+i),packValues(saturate(foam)));
    S(LEVEL,i,lowerLevel(i,h));
    S(hOut,i,h);S(uOut,i,velocity.x);S(wOut,i,velocity.y);
    S(OVER+hOut,i,topWater);S(TOP_U+hOut,i,topSpeed.x);S(TOP_W+hOut,i,topSpeed.y);
    wetBank(i,h,topWater,covered);
}
