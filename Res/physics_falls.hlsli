// Lagrangian overfalls. Every successful reservation owns an integer
// number of 1/4096 m³ units until collision. No timer or visual LOD can
// make a packet disappear. The live stream itself is the draw list.
uint2 nearestDrop(float2 p){
    return uint2(clamp(floor((p-float2(originX,originZ))/pitch+.5),float2(0,0),float2(nx-1,nz-1)));
}
#include "physics_water_jets.hlsli"
void clearFalls(uint base){
    state.Store4(base,uint4(waterQuadVertices,0,0,0));
    state.Store4(base+16,0);
    state.Store4(base+32,uint4(nx,nz,0,0));
    state.Store4(base+48,0);
}
void beginFalls(){
    uint src=fallBase(cells(),hIn),dst=fallBase(cells(),hOut);
    clearFalls(dst);
    state.Store3(dst+20,state.Load3(src+20)); // departed, arrived, deferred
    state.Store4(dst+48,state.Load4(src+48)); // diagnostics across all substeps
}
bool storeFall(Fall p,uint2 xy){
    uint dst=fallBase(cells(),hOut),ticket,old;
    state.InterlockedAdd(dst+4,1,ticket);
    if(ticket>=fallsMax){
        state.InterlockedAdd(dst+28,1,old);
        return false;
    }
    uint i=dst+fallHeaderBytes+ticket*fallBytes;
    writeFall(i,p,true);
    if(tracing())measureDye(48,float(p.units)*fallUnit*p.dye);
    if((p.edge>>26u)<2u&&p.span>=0&&p.age>0&&p.age+.5*p.period<.054&&p.period<.051&&p.agitation<.08){
        // An index collision only prevents temporal grouping. Always
        // verify the full edge key before using a published slot.
        state.InterlockedCompareExchange(cohort(p.edge),0,ticket+1u,old);
    }
    state.InterlockedAdd(dst+16,p.units,old);
    state.InterlockedMin(dst+32,xy.x,old);state.InterlockedMin(dst+36,xy.y,old);
    state.InterlockedMax(dst+40,xy.x,old);state.InterlockedMax(dst+44,xy.y,old);
    return true;
}
// Merge only consecutive samples from the very same emitter, prior to
// interaction. First moments of position, velocity and suspended load
// are preserved. The physical flight time continues while the slot fills.
bool addToStream(Fall p){
    uint dst=fallBase(cells(),hOut);
    uint slot=state.Load(cohort(p.edge));
    if(!slot)return false;
    uint off=dst+fallHeaderBytes+fallBytes*(slot-1u);
    if(state.Load(off+44)!=p.edge)return false;
    Fall a=readFall(off);
    if(a.age+.5*a.period>.054||a.period+dt>.058||abs(a.initialY-p.initialY)>.41*pitch)return false;
    float r=float(p.units)/float(a.units+p.units);
    a.p=lerp(a.p,p.p,r);
    a.v=lerp(a.v,p.v,r);
    a.age*=1-r;
    a.concentration=lerp(a.concentration,p.concentration,r);
    a.initialY=lerp(a.initialY,p.initialY,r);
    a.dye=lerp(a.dye,p.dye,r);
    if(tracing())measureDye(48,float(p.units)*fallUnit*p.dye);
    a.head=lerp(a.head,p.head,r);
    a.span=lerp(a.span,p.span,r);
    a.period+=p.period;
    a.units+=p.units;
    writeFall(off,a,false);
    uint old;
    state.InterlockedAdd(dst+16,p.units,old);
    state.InterlockedAdd(statsBase(cells())+4,1,old);
    return true;
}
float adjacentFlow(int2 cell,float2 dir,float q,float lip){
    if(uint(cell.x)-x0>=wx||uint(cell.y)-z0>=wz)return 0;
    uint j=at(cell.x,cell.y);
    bool roof=hasUpper(j);
    float brink=roof?upperY(j):ground[j];
    if(abs(brink-lip)>pitch)return 0;
    int2 n=cell+int2(dir);
    if(uint(n.x)-x0>=wx||uint(n.y)-z0>=wz)return 0;
    uint other=at(n.x,n.y);
    uint face=dir.x+dir.y>0?j:other;
    if(!roof&&hasUpper(other))return 0;
    float outward=F(dir.x!=0?OVER_X:OVER_Z,face)*(dir.x+dir.y)*limitAt(j,roof);
    float stage=hasUpper(other)?upperY(other)+F(OVER+hIn,other):lowerLevel(other,F(hIn,other));
    return stage<brink-.08?smoothstep(.025,.4,outward/max(.1,q)):0;
}
// One launch law for the mass-carrying section and the parcels torn
// off its surface. Keep the sideways speed of an oblique approach.
float2 jetVelocity(float2 dir,float2 inlet,float normal){
    return inlet*(1.-abs(dir))+dir*normal;
}
// One packet spans an emitting face and an interval of discharge.
// Never debit a flux before capacity is reserved. Return the amount
// actually launched in m²/s so sediment and momentum use the same debit.
float releaseFall(uint i,uint2 xy,float2 dir,float q,float lip,float head,float concentration,
                  float other,bool roof,float limit,out float normal,out float correction){
    normal=0;correction=0;
    Fall p;
    if(q*dt*pitch<fallUnit||head<=0)return 0;
    float2 edge=float2(originX,originZ)+pitch*(float2(xy)+dir*.501);
    float2 inlet=velocityAt(i,roof);
    Lip jet=Launch(head,dot(dir,inlet),gravity);
    // A wide overflow stays joined across neighbouring faces. A narrow
    // outlet contracts on its unsupported sides.
    int2 side=int2(-dir.y,dir.x);
    p.span=.5*(adjacentFlow(int2(xy)+side,dir,q,lip)+adjacentFlow(int2(xy)-side,dir,q,lip));
    Outlet outlet;
    float grade=0,traceV=jet.v;
    if(roof)outlet=FreeSection(jet,q,head,dot(dir,inlet),pitch,p.span,gravity);
    else{
        // The free width of a natural break is already in q. Recover
        // it before applying the donor limit, never accelerate a trickle.
        uint2 back=uint2(int2(xy)-int2(dir));
        grade=TangentDrop(ground[at(back.x,back.y)],lip,pitch);
        traceV*=rsqrt(1.+grade*grade);
        outlet.q=q;
        outlet.normal=traceV*limit;
        outlet.width=min(1.,q/max(.000001,jet.h*outlet.normal));
    }
    // Preserve the transverse component of oblique flow. The local
    // travel bound is a section capacity, not a post-hoc velocity clamp.
    float tangent=dot(inlet,float2(side));
    float maxV=.43*pitch/dt;
    float vn=min(outlet.normal,sqrt(max(0.,maxV*maxV-tangent*tangent)));
    float admitted=min(outlet.q,jet.h*outlet.width*vn);
    p.units=uint(floor(admitted*(dt*pitch/fallUnit)));
    if(!p.units)return 0;
    float2 v=jetVelocity(dir,inlet,vn);
    p.head=jet.h;p.agitation=0;p.birth=unused0;p.dye=0;
    [branch]if(tracing())p.dye=tagConcentration(i,roof,F((roof?OVER:0)+hIn,i));
    p.initialY=lip+.53*jet.h;
    p.p=float3(edge.x,p.initialY,edge.y);p.v=float3(v.x,-grade*vn,v.y);
    p.age=0;p.period=dt;p.concentration=concentration;
    p.edge=(i<<2u)|(dir.x!=0?(dir.x>0?0u:2u):(dir.y>0?1u:3u));
    if(!roof)p.edge|=0x04000000u;
    if(!addToStream(p)){
        if(!storeFall(p,uint2(int2(xy)+int2(dir))))return 0;
    }
    uint dst=fallBase(cells(),hOut),old;
    state.InterlockedAdd(dst+20,p.units,old);
    if(tracing())measureDye(16,float(p.units)*fallUnit*p.dye);
    state.InterlockedAdd(dst+48,1,old);
    float paid=float(p.units)*fallUnit;
    float sent=paid/(dt*pitch);
    normal=vn;
    correction=sent*(normal-traceV);
    meterExit(roof?0u:6u,paid,normal,p.initialY-other,p.v.y);
    return sent;
}
// FXC SM5.1 has integer atomics. These four floating point accumulators
// live only on touched landing sites, in the just-cleared inactive ping.
void addLanding(uint field,uint i,float amount){
    uint address=4*(field*cells()+i),before=state.Load(address),previous;
    [allow_uav_condition]while(true){
        state.InterlockedCompareExchange(address,before,asuint(asfloat(before)+amount),previous);
        if(previous==before)break;
        before=previous;
    }
}
// Test the same hydraulic support at the receiver and its neighbour.
// Restrict the impact stencil to surfaces already connected by water.
float wetReceiver(uint i,uint j,bool upper,float level,uint face,uint axis,float offset){
    if(upper!=hasUpper(j)&&upper)return 0;
    if(!upper&&floorSolid(j))return 0;
    if(!upper&&sideWall(i,j,axis==OVER_X))return 0;
    float h=F(upper?OVER+hIn:hIn,j);
    if(h<=.015)return 0;
    float bottom=upper?upperY(j):ground[j];
    float y=upper?bottom+h:lowerLevel(j,h);
    if(max(bottom,upper?upperY(i):ground[i])>min(y,level))return 0;
    if(upper&&sillAt(face,axis)>min(y,level))return 0;
    if(!upper&&(y>underCeiling(i)||level>underCeiling(j)))return 0;
    return ImpactWeight(offset);
}
void landShare(Fall p,uint i,bool upper,float h,float2 dir,float2 mean){
    float down=max(0,-p.v.y);
    float2 v=float2(SpreadVelocity(p.v.x,dir.x,mean.x,down),SpreadVelocity(p.v.z,dir.y,mean.y,down));
    addLanding(upper?OVER+hOut:hOut,i,h);
    addLanding(upper?TOP_U+hOut:uOut,i,h*v.x);
    addLanding(upper?TOP_W+hOut:wOut,i,h*v.y);
    addLanding((upper?SILT_OVER:SILT)+hOut,i,h*p.concentration);
    addLanding(upper?FOAM:LEVEL,i,h*down*down);
    if(tracing()&&p.dye>0)depositDye(i,upper,h*p.dye);
}
#if defined(CROWN_FLIP)
// A stream that comes down among particles becomes particles, with the speed
// it has there. Told only by its depth, the pool below would rise a little
// and never notice that something fell from ten metres.
bool plunge(Fall p,uint i,float2 offset){
    uint n=cells(),old;
    int2 s=int2(i%nx,i/nx),o=asint(state.Load2(flipBase(n)+FLIP_SCOUT+8u));
    if(any(s<o)||any(s>=o+64))return false;
    uint a=flipRain(n,s);
    float m=float(p.units);
    state.InterlockedAdd(a,p.units,old);
    state.InterlockedAdd(a+4u,asuint(int(offset.x*64*m)),old);
    state.InterlockedAdd(a+8u,asuint(int(offset.y*64*m)),old);
    state.InterlockedAdd(a+12u,asuint(int(clamp(p.v.x,-40,40)*16*m)),old);
    state.InterlockedAdd(a+16u,asuint(int(clamp(p.v.y,-40,40)*16*m)),old);
    state.InterlockedAdd(a+20u,asuint(int(clamp(p.v.z,-40,40)*16*m)),old);
    return state.Load(flipColumn(n,flipSlot(s))+COL_OWNER)==i+1u;
}
#endif
void receiveFall(Fall p,uint i,bool upper,float level,float contactTime){
    uint x=i%nx,z=i/nx;
    float2 cell=float2(originX,originZ)+float2(x,z)*pitch;
    float2 offset=clamp((p.p.xz-cell)/pitch,-.5,.5);
    float4 w=0;
    bool taken=false;
#if defined(CROWN_FLIP)
    [branch]if(!upper)taken=plunge(p,i,offset);
#endif
    [branch]if(!taken&&F(upper?OVER+hIn:hIn,i)>.015){
        if(x+1<nx)w.x=wetReceiver(i,i+1,upper,level,i,OVER_X,offset.x);
        if(x)w.y=wetReceiver(i,i-1,upper,level,i-1,OVER_X,-offset.x);
        if(z+1<nz)w.z=wetReceiver(i,i+nx,upper,level,i,OVER_Z,offset.y);
        if(z)w.w=wetReceiver(i,i-nx,upper,level,i-nx,OVER_Z,-offset.y);
    }
    w*=rcp(.428+dot(w,1.));
    float2 mean=w.xz-w.yw;
    float h=float(p.units)*(fallUnit/(pitch*pitch));
    float speed=max(0.,-p.v.y);
#if defined(CROWN_WAVE_LINKS)
    if(speed>.33&&(upper||!nearSplash(p.p.xz,float(p.units)*fallUnit,speed)))
#else
    if(speed>.33)
#endif
        rippleContact(i,upper,p.p.xz,ReturnSpeed(float(p.units)*fallUnit,speed,pitch*.125));
    landShare(p,i,upper,h*(1-dot(w,1.)),0,mean);
    if(w.x>0)landShare(p,i+1,upper,h*w.x,float2(1,0),mean);
    if(w.y>0)landShare(p,i-1,upper,h*w.y,float2(-1,0),mean);
    if(w.z>0)landShare(p,i+nx,upper,h*w.z,float2(0,1),mean);
    if(w.w>0)landShare(p,i-nx,upper,h*w.w,float2(0,-1),mean);
    uint dst=fallBase(cells(),hOut),old;
    meterLanding(p);
    if(tracing())traceImpact(p,tracer.w-dt+contactTime);
    state.InterlockedAdd(dst+24,p.units,old);
    state.InterlockedAdd(dst+52,1,old);
    state.InterlockedMax(dst+56,uint(max(0.,100.*(p.initialY-p.p.y))),old);
    state.InterlockedMax(dst+60,uint(1000.*p.age),old);
}
// Traverse the projected trajectory in order (2-D DDA) and intersect
// the vertical parabola only over each column's entry/exit interval.
// The old endpoint-only test could pass straight through a thin crest.
float altitude(Fall p,float t){return p.p.y+t*(p.v.y-.5*gravity*t);}
struct Contact {
    uint2 cell;
    float3 endPos;
    float time,level;
    bool hit,upper;
};
// Split only after a real side contact. Keep a slot for *every* old
// parcel, even those not yet processed by other groups. Only MoveFalls
// may consume this slack, before the barrier and new source emissions.
void splitStream(inout Fall p,Contact c,float2 dir,JetFan fan,float into,float enter){
#if defined(CROWN_PURE)
    return; // AI_NAV_WATER_PURE: all of it stays on the mean ray
#endif
    uint share=uint(float(p.units)*fan.share);
    if(share<4u)return; // less than a litre per child
    p.span=-1.-(p.age+enter);
    p.head=fan.speed;
    uint count=state.Load(fallBase(cells(),hIn)+4u);
    uint spare=fallsMax-min(count,fallsMax),first;
    state.InterlockedAdd(splitCounter(cells()),4u,first);
    if(first+4u>spare)return; // keep the complete mass on the mean ray
    // Sample a disk in velocity space. Equal speeds only sample its
    // circumference and build a conspicuous hollow arc. Complementary
    // squared radii keep the pair energies independent of the seed.
    uint key=p.edge^randomBits(p.birth+317u);
    float2 axis;
    sincos(1.57079633*randomDrop(key),axis.x,axis.y);
    float ratio=randomDrop(key+1u);
    float2 speeds=fan.speed*sqrt(2.*float2(ratio,1.-ratio));
    float3 tangent=float3(-dir.y,0,dir.x),up=float3(0,1,0);
    Fall child=p;
    child.units=share;child.p=c.endPos;child.age+=c.time;
    // The rays separate from their common position at this substep's
    // end. Each then follows its own swept trajectory until deposition.
    [loop]for(uint lane=0u;lane<4u;lane++){
        float2 w=lane<2u?axis:float2(-axis.y,axis.x);
        w*=((lane&1u)?-1.:1.)*(lane<2u?speeds.x:speeds.y);
        child.v=p.v+tangent*w.x+up*(w.y-gravity*c.time);
        // Keep edge for actual landing range and the donor link.
        // Give simultaneous children distinct tracer identities.
        child.birth=p.birth^((lane+1u)<<29u);
        if(storeFall(child,c.cell)){
            p.units-=share;
            meterLift(4u,share*fallUnit,into,fan.centre.up+w.y);
        }
    }
}
Contact castStream(inout Fall p){
    Contact c=(Contact)0;
    c.time=dt;
    c.endPos=p.p+p.v*dt;
    c.endPos.y=altitude(p,dt);
    float2 start=(p.p.xz-float2(originX,originZ))/pitch;
    float2 step=p.v.xz/pitch;
    int2 signDir=int2(sign(step));
    int2 xy=int2(nearestDrop(p.p.xz)),previous=xy;
    float enter=0;
    // A normal substep crosses at most two faces. The travel length
    // sets the bound for atypical fast or deflected trajectories.
    uint visits=1u+uint(ceil(dt*abs(step.x)))+uint(ceil(dt*abs(step.y)));
    [loop]for(uint n=0;n<visits;n++){
        float2 t=float2(NextFace(xy.x,start.x,step.x),NextFace(xy.y,start.y,step.y));
        if(xy.x+signDir.x<0||xy.x+signDir.x>=int(nx))t.x=1.e9;
        if(xy.y+signDir.y<0||xy.y+signDir.y>=int(nz))t.y=1.e9;
        float leave=max(enter,min(dt,min(t.x,t.y)));
        uint i=at(xy.x,xy.y);
        bool deck=hasUpper(i);
        float y=altitude(p,enter);
        bool over=deck&&y>=upperY(i)-.001;
        bool stopped=false;
        bool side=n!=0&&!over&&sideWall(i,at(previous.x,previous.y),xy.x!=previous.x);
        if(!over&&(side||floorSolid(i)||y>underCeiling(i)||(n!=0&&HitsBank(y,ground[i])))){
            if(n!=0){
                // Stop the incoming ray at first contact. Finish the
                // remaining fraction of the step on the wet side.
                stopped=true;
                // Stay on the last accessible side even at a corner.
                float2 centre=float2(originX,originZ)+float2(previous)*pitch;
                c.endPos.xz=clamp(p.p.xz+p.v.xz*enter,centre-.4999*pitch,centre+.4999*pitch);
                float2 dir=normalize(float2(xy-previous));
                xy=previous;i=at(xy.x,xy.y);
                over=hasUpper(i)&&y>=upperY(i)-.001;
                float wet=over?upperY(i)+F(OVER+hIn,i):lowerLevel(i,F(hIn,i));
                float into=max(0.,dot(p.v.xz,dir));
                p.v.xz-=dir*into;
                if(y>wet&&into>0.){
                    float randomRay=randomDrop(p.edge^randomBits(p.birth)^i);
                    float vertical=p.v.y-gravity*enter;
                    bool firstWall=(p.edge>>26u)<2u&&p.span>=0;
                    JetFan fan=ImpactFan(into,vertical,randomRay,gravity);
                    JetTurn turn=fan.centre;
                    if(!firstWall)turn=DeflectJet(into,vertical,randomRay,gravity);
                    p.v.xz-=dir*turn.away;
                    p.agitation=max(p.agitation,AirFraction(into,gravity));
                    // MoveFalls subtracts gravity*c.time once on exit.
                    p.v.y=turn.up+gravity*enter;
                    float remain=dt-enter;
                    c.hit=turn.up*remain-.5*gravity*remain*remain<=wet-y;
                    if(c.hit){
                        remain=min(remain,ArrivalTime(y-wet,turn.up,gravity));
                        c.time=enter+remain;
                        c.level=wet;
                    }
                    c.cell=uint2(xy);c.upper=over;
                    c.endPos.y=c.hit?wet:y+remain*(turn.up-.5*gravity*remain);
                    c.endPos.xz=clamp(c.endPos.xz+p.v.xz*remain,centre-.4999*pitch,centre+.4999*pitch);
                    [branch]if(firstWall&&!c.hit)splitStream(p,c,dir,fan,into,enter);
                    meterLift(4u,p.units*fallUnit,into,turn.up);
                    break;
                }
                leave=dt;
            }else{
                // A changed footprint may enclose a live packet.
                over=deck&&floorSolid(i);
                if(!over)c.endPos.y=min(c.endPos.y,underCeiling(i)-.015);
            }
        }
        c.cell=uint2(xy);c.upper=over;
        float level=over?upperY(i)+F(OVER+hIn,i):lowerLevel(i,F(hIn,i));
        [branch]if(y<=level||altitude(p,leave)<=level){
            c.hit=true;c.level=level;
            c.time=clamp(ArrivalTime(p.p.y-level,p.v.y,gravity),enter,leave);
            if(!stopped)c.endPos.xz=clamp(p.p.xz+p.v.xz*c.time,
                float2(originX,originZ)+(xy-.5)*pitch,float2(originX,originZ)+(xy+.5)*pitch);
            // Separate the receiver's hydraulic stage from the contact
            // position. Crossing its side never lifts the incoming mass.
            c.endPos.y=ContactY(p.p.y,p.v.y,c.time,gravity,level);
            break;
        }
        if(leave>=dt)break;
        previous=xy;enter=leave;
        if(t.x<=t.y)xy.x+=signDir.x;
        if(t.y<=t.x)xy.y+=signDir.y;
    }
    return c;
}
[numthreads(64,1,1)]
void MoveFalls(uint3 id:SV_DispatchThreadID){
    uint src=fallBase(cells(),hIn);
    if(id.x>=min(state.Load(src+4),fallsMax))return;
    uint offset=src+fallHeaderBytes+id.x*fallBytes;
    Fall p=readFall(offset);
    p.agitation*=rcp(1.+1.27*dt);
    if((flags&32u)||injecting())p.dye=0;
    // The head unravels as it decelerates. Release the transverse
    // component stored at launch, in opposite pairs. Integrate the
    // fraction crossed this substep so the spread is frame independent.
    [branch]if(isColumn(p.edge)){
        float rcpLift=rcp(max(.1,p.span));
        float open=smoothstep(.09,.43,p.v.y*rcpLift)-
                   smoothstep(.09,.43,(p.v.y-gravity*dt)*rcpLift);
        if(open>0){
            float2 ray;
            sincos(6.2831853*randomDrop((p.edge&~1u)^randomBits(p.birth)),ray.x,ray.y);
            p.v.xz+=ray*p.head*((p.edge&1u)?-open:open);
        }
    }
    mixFalls(id.x,src,p);
    Contact c=castStream(p);
    p.p=c.endPos;
    p.v.y-=gravity*c.time;p.age+=c.time;
    if(c.hit){
        receiveFall(p,at(c.cell.x,c.cell.y),c.upper,c.level,c.time);
        return;
    }
    // Split reservations always leave enough room for the old live slots.
    storeFall(p,c.cell);
}
