// World-space splash parcels. A live spray slot owns one litre, withdrawn
// only after allocation; a foam slot advects on the surface and owns none.
// No pool readback is needed to spawn, integrate, return or draw a parcel.
void clearDrops(uint base){
    state.Store4(base,uint4(waterQuadVertices,0,0,0));
    state.Store4(base+16,0);
    state.Store4(base+32,uint4(nx,nz,0,0));
}
[numthreads(64,1,1)]
void BeginDrops(uint3 id:SV_DispatchThreadID){
    if(id.x<binCount)state.Store(binBase(cells())+4*id.x,0);
#if defined(CROWN_FLIP)
    if(id.x<binCount)state.Store(crowdAt(cells(),id.x),0);
#endif
    if(id.x<cohortCount)state.Store(cohortBase(cells())+4*id.x,0);
    if(id.x)return;
    uint base=dropBase(cells(),hOut);
    clearDrops(base);
    state.Store2(waveCounter(cells()),uint2(0,0));
    beginFalls();
    [branch]if(tracing())beginDye();
    state.Store2(base+24,state.Load2(dropBase(cells(),hIn)+24));
}
struct Spray {float3 p;float age;float3 v;uint seed;};
#if defined(CROWN_FLIP)
// AI_NAV_WATER_PUFF. What the parcel in hand holds; a new one is a litre.
static uint heldLitres=1u;
static float heldReach=0;
#define HELD heldLitres
#define heldVolume (dropVolume*float(heldLitres))
#else
#define HELD 1u
#define heldVolume dropVolume
#endif
bool storeDrop(Spray p,float tag){
    uint dst=dropBase(cells(),hOut),ticket,old;
    state.InterlockedAdd(dst+4,1,ticket);
    if(ticket<dropsMax){
#if defined(CROWN_FLIP)
        p.seed=p.age<0?puffPack(p.seed,1u,0):puffPack(p.seed,heldLitres,heldReach);
#endif
        uint atByte=dst+headerBytes+ticket*dropBytes;
        state.Store4(atByte,asuint(float4(p.p,p.age)));
        state.Store4(atByte+16,uint4(asuint(p.v),p.seed));
        [branch]if(tracing()){
            lab.Store(sprayTag(hOut,ticket),asuint(tag));
            if(p.age>=0)measureDye(56,tag*heldVolume);
        }
        if(p.age<0)state.InterlockedAdd(dst+20,1,old);
        else{
            uint2 xy=nearestDrop(p.p.xz);
            state.InterlockedAdd(dst+16,HELD,old);
            state.InterlockedMin(dst+32,xy.x,old);state.InterlockedMin(dst+36,xy.y,old);
            state.InterlockedMax(dst+40,xy.x,old);state.InterlockedMax(dst+44,xy.y,old);
        }
    }
    if(ticket>=dropsMax&&p.age>=0)sprayMeter(4,1);
    return ticket<dropsMax;
}
// Diffuse spray shares the pool with small, local events. Keep a little
// headroom for the latter during a city-wide crest. Existing litres are
// moved first and are never subject to this reservation. Read the current
// count only for *new* broad-area bursts, not for every moving parcel.
bool ambientDrop(Spray p,float tag){
#if defined(CROWN_PURE)
    return false; // AI_NAV_WATER_PURE
#endif
    uint occupied;
    state.InterlockedAdd(dropBase(cells(),hOut)+4,0u,occupied);
    if(occupied<dropsMax-4096u){
        if(storeDrop(p,tag))return true;
    }
    uint old;
    state.InterlockedAdd(sprayReject(cells()),1u,old);
    sprayMeter(9,1);
    return false;
}
bool contactDrop(Spray p,float tag){
#if defined(CROWN_PURE)
    return false; // AI_NAV_WATER_PURE
#endif
    bool stored=storeDrop(p,tag);
    if(!stored){
        uint old;
        state.InterlockedAdd(sprayReject(cells())+4u,1u,old);
        sprayMeter(8,1);
    }
    return stored;
}
void finishDrop(uint i,bool upper,float tag){
    if(tracing()&&tag>0)depositDye(i,upper,tag*heldVolume/(pitch*pitch));
    uint old;
    // Integer return counters are consumed by Depth in this very substep.
    state.InterlockedAdd(4*((upper?RETURN_TOP:RETURN)*cells()+i),HELD,old);
    state.InterlockedAdd(dropBase(cells(),hOut)+28,HELD,old);
}
// Attachment codes 4..7 are not bounce generations. The very same litre
// is redirected at contact. It cannot multiply as it hits another obstacle.
uint sprayGeneration(uint seed){return (seed>>30u)==2u?((seed>>28u)&3u):0u;}
bool splitAtSolid(inout Spray p,float2 normal,float down){
    float hit=max(down,-dot(p.v.xz,normal));
    uint generation=sprayGeneration(p.seed);
    if(generation>=2u||hit<1.45)return false;
    uint key=randomBits(p.seed^unused0);
    float2 ray;
    sincos(6.2831853*randomDrop(key),ray.x,ray.y);
    if(down>0){
        p.v.xz=.24*p.v.xz+ray*(hit*(.15+.31*randomDrop(key+1)));
        p.v.y=hit*(.17+.46*randomDrop(key+2));
    }else{
        float2 tangent=float2(-normal.y,normal.x);
        p.v.xz=(p.v.xz+hit*normal)*.46+hit*(normal*(.17+.25*randomDrop(key+1))+.32*ray.x*tangent);
        p.v.y=p.v.y*.24+hit*(.22+.52*randomDrop(key+2));
    }
    p.seed=0x80000000u|((generation+1u)<<28u)|(key&0x0fffffffu);
    p.age=0;
    return true;
}
[numthreads(64,1,1)]
void MoveDrops(uint3 id:SV_DispatchThreadID){
    uint src=dropBase(cells(),hIn);
    if(id.x>=min(state.Load(src+4),dropsMax))return;
    uint offset=src+headerBytes+id.x*dropBytes;
    float4 a=asfloat(state.Load4(offset));
    uint4 b=state.Load4(offset+16);
    Spray p;p.p=a.xyz;p.age=a.w;p.v=asfloat(b.xyz);p.seed=b.w;
#if defined(CROWN_FLIP)
    if(p.age>.5*puffGone)return;           // has joined another
    if(p.age>=0){heldLitres=puffLitres(p.seed);heldReach=puffReach(p.seed);}
    // A cloud of drops does not strike as one lump of all its water.
    float ring=heldVolume/(1+30*heldReach*heldReach);
#endif
    float tag=0;
    [branch]if(tracing()&&!injecting())tag=asfloat(lab.Load(sprayTag(hIn,id.x)));
    uint2 start=nearestDrop(p.p.xz);
    uint source=at(start.x,start.y);
    bool roof=hasUpper(source)&&p.p.y>=upperY(source)-.18;
    bool floats=p.age<0;
    if(floats){
        p.age+=dt;
        if(p.age>=0)return;
        float d=roof?F(OVER+hIn,source):F(hIn,source);
        if(d<.017)return;
        p.v.xz=lerp(p.v.xz,velocityAt(source,roof),1-exp(-6*dt));
        p.v.y=0;
    }else{
        p.age+=dt;
        p.v.y-=gravity*dt;
        if((p.seed>>28u)==7u){
            // Co-moving skin of a pressure leak. The liquid keeps its
            // launch speed until it strikes either ground or a wet cell.
        }else if((p.seed>>28u)==6u){
            // A free edge carries its neighbouring droplets with it
            // until they separate. Resolve this transition only once.
            float unbind=.11+.41*randomDrop(p.seed+181u);
            // Preserve the optical seed through separation. Only the
            // unshielded fraction of this time interval pays air drag.
            p.v*=rcp(1+clamp(p.age-unbind,0.,dt)*(.19+.33*randomDrop(p.seed+131)));
        }else if((p.seed>>30u)==1u){
            // Entrained in a coherent spout, the droplet is shielded
            // from air drag. As the head slows it separates, taking a
            // share of the transverse velocity into the fine rain.
            float launch=max(.01,p.v.y+gravity*p.age);
            float scatter=.17+.23*randomDrop(p.seed+181u);
            if(p.v.y<=launch*scatter){
                float2 ray;
                sincos(6.2831853*randomDrop(p.seed^0x11a70f5u),ray.x,ray.y);
                p.v.xz+=ray*launch*(.095+.32*randomDrop(p.seed+139u));
                p.seed=0x80000000u|(p.seed&0x0fffffffu);
            }
        }else p.v*=rcp(1+dt*(.19+.33*randomDrop(p.seed+131)));
    }
    float3 nextPos=p.p+p.v*dt;
    uint2 xy=nearestDrop(nextPos.xz);
    uint i=at(xy.x,xy.y);
    bool upper=hasUpper(i)&&p.p.y>=upperY(i)-.11;
    bool wall=!upper&&(floorSolid(i)||nextPos.y>underCeiling(i));
    bool post=false;
    [branch]if(!upper&&!wall&&footMask(i))
        post=touchesPost(i,xy,nextPos)&&(i!=source||!touchesPost(source,start,p.p));
    if(wall||post){
        if(floats)return;
        bool2 crossed=xy!=start;
        if(post)crossed=bool2(int2(xy*4u+quarterCell(nextPos.xz,xy))!=int2(start*4u+quarterCell(p.p.xz,start)));
        if(any(crossed)){
            float2 normal=-sign(p.v.xz)*float2(crossed);
            normal*=rsqrt(max(1.,dot(normal,normal)));
            if(splitAtSolid(p,normal,0))sprayMeter(2,1);
            else p.v.xz-=1.37*dot(p.v.xz,normal)*normal;
        }else if(post){
            p.p.y=ground[i]+obstacleHeight(i)+.018;
            if(splitAtSolid(p,0,-p.v.y))sprayMeter(2,1);
            else{finishDrop(i,false,tag);return;}
        }else{
            p.v.y=-abs(p.v.y)*.3;
            // A newly created solid may enclose a live droplet.
            if(floorSolid(i)){finishDrop(i,true,tag);return;}
            p.p.y=min(p.p.y,underCeiling(i)-.02);
        }
        nextPos=p.p;xy=start;i=source;upper=roof;
    }
    float d=upper?F(OVER+hIn,i):F(hIn,i);
    float y=upper?upperY(i)+d:lowerLevel(i,d);
    if(floats){
        if(d<.012||abs(y-p.p.y)>pitch)return;
        nextPos.y=y+.045;
    }else if(nextPos.y<=y){
        // A changing footprint can enclose the previous position. Return
        // above the new obstruction, never to a sealed lower cell.
        float down=max(0.,-p.v.y);
        // A short drop can arrive inside the coherent skin. Retire
        // its attachment marker before evaluating ordinary re-entry.
        if((p.seed>>28u)==6u)p.seed=0x80000000u|(p.seed&0x0fffffffu);
        // Dry stone, the top of a wall and the receiving edge all peel
        // droplets off the incoming stream at the actual contact point.
        if((d<=.019||(p.seed>>28u)==7u)&&(upper||!floorSolid(i))){
            if(splitAtSolid(p,0,down)){
                p.p=float3(nextPos.x,y+.019,nextPos.z);
                if(storeDrop(p,tag)){sprayMeter(3,1);return;}
            }
        }
        if(d>.019&&down>.32&&(upper||!floorSolid(i))){
            uint generation=sprayGeneration(p.seed);
#if defined(CROWN_WAVE_LINKS)
#if defined(CROWN_FLIP)
            if(upper||!nearSplash(nextPos.xz,ring,down/(1+generation)))
            rippleContact(i,upper,nextPos.xz,ReturnSpeed(ring,down,pitch*.125)/(1+generation));
#else
            if(upper||!nearSplash(nextPos.xz,dropVolume,down/(1+generation)))
            rippleContact(i,upper,nextPos.xz,ReturnSpeed(dropVolume,down,pitch*.125)/(1+generation));
#endif
#else
            rippleContact(i,upper,nextPos.xz,ReturnSpeed(dropVolume,down,pitch*.125)/(1+generation));
#endif
            // Russian roulette removes *secondary emission*, never water.
            // This same parcel can skip, then fall back at lower energy.
            // No extra slot or new litre is created, even on a full pool.
            float keep=(generation==0?.54:.24)*smoothstep(2.2,9.,down);
#if defined(CROWN_FLIP)
            // AI_NAV_WATER_ENERGY. Rain is swallowed: all that a drop leaves on water
            // is its ring. Half of all that came down leapt up again here, as much
            // water as before. Only a mass that strikes throws something back, and
            // that is a hundredth part of it (burst).
            keep=0;
#endif
            uint hash=randomBits(p.seed^unused0);
            if(generation<2u&&randomDrop(hash)<keep){
                float2 ray;
                sincos(6.283185*randomDrop(hash+1),ray.x,ray.y);
                p.v.xz=.34*p.v.xz+ray*(.18*down);
                p.v.y=down*(.23+.21*randomDrop(hash+2));
                p.p=float3(nextPos.x,y+.034,nextPos.z);
                p.age=0;
                p.seed=0x80000000u|((generation+1u)<<28u)|(hash&0x0fffffffu);
                if(storeDrop(p,tag)){
                    if(tracing()){
                        uint ignored;
                        lab.InterlockedAdd(120u+4u*generation,1u,ignored);
                    }
                    return;
                }
            }
        }
#if defined(CROWN_FLIP)
        // AI_NAV_WATER_THROWN. The litre brings its momentum along: as it
        // flew, and outwards from the impact, shared like the free falls.
        uint to=i;
        bool deck=upper||floorSolid(i);
        float2 give=p.v.xz;
        float pick=randomDrop(randomBits(p.seed^unused0)+57u);
        [branch]if(d>.015&&pick>.428&&!floorSolid(i)){
            uint k=min(3u,uint((pick-.428)/.143));
            int2 dir=k==0u?int2(1,0):k==1u?int2(-1,0):k==2u?int2(0,1):int2(0,-1),n=int2(xy)+dir;
            if(all(uint2(n)-uint2(x0,z0)<uint2(wx,wz))){
                uint j=at(n.x,n.y);
                if(wetReceiver(i,j,upper,y,dir.x+dir.y>0?i:j,dir.x!=0?OVER_X:OVER_Z,0)>0){
                    to=j;give+=ImpactSpeed(down)*float2(dir);
                }
            }
        }
        give*=heldVolume/(pitch*pitch);
        addLanding(deck?TOP_U+hOut:uOut,to,give.x);
        addLanding(deck?TOP_W+hOut:wOut,to,give.y);
        finishDrop(to,deck,tag);
#else
        finishDrop(i,upper||floorSolid(i),tag);
#endif
        if(d<.017||nextPos.y>y+.15)return;
        p.age=-.44-1.16*randomDrop(p.seed+7);
        nextPos.y=y+.045;
        p.v=float3(.29*p.v.x,0,.29*p.v.z);
    }
    p.p=nextPos;
    storeDrop(p,tag);
}
// One accepted debit per new parcel. The moving pool is compacted before
// this kernel. A full pool leaves the unallocated water with its donor.
void debitSpray(inout float depth,uint sent){
    if(!sent)return;
    uint old;
    state.InterlockedAdd(dropBase(cells(),hOut)+24,sent,old);
    depth-=float(sent)*(dropVolume/(pitch*pitch));
}
uint randomCount(float expectation,uint key,uint limit){
    return min(limit,(uint)floor(max(0.,expectation)+randomDrop(key)));
}
// Emit on every actual free edge, including a short thin sheet that has
// another stronger outlet in the same cell. All speeds are in m/s.
void edgeSpray(uint i,uint2 xy,float2 dir,float q,float normal,bool roof,float oldH,float tag,uint seed,inout float h){
    uint face=dir.x+dir.y>0?i:(dir.x!=0?i-1u:i-nx);
    float floorY=roof?upperY(i):ground[i],lip=roof?max(floorY,sillAt(face,dir.x!=0?OVER_X:OVER_Z)):floorY;
    float head=oldH-(lip-floorY);
    if(head<=0||h<=.001||normal<=0)return;
    float2 inlet=velocityAt(i,roof);
    uint2 back=uint2(clamp(int2(xy)-int2(dir),0,int2(nx-1,nz-1)));
    float grade=roof?0.:TangentDrop(ground[at(back.x,back.y)],lip,pitch);
    float2 velocity=jetVelocity(dir,inlet,normal);
    float section=q/normal;
    float thickness=min(head,section);
    float speed=length(velocity);
    float sigma=JetFluctuation(speed,0.);
    float volume=dt*pitch*q;
    float amount=min(SprayDemand(volume,normal,dropVolume,gravity,.026),dt*pitch*normal*6.2);
    uint n=min(randomCount(amount,seed+5u,6u),uint(.15*h*pitch*pitch/dropVolume));
    sprayMeter(5,1);
    float2 side=float2(-dir.y,dir.x);
    uint sent=0;
    [loop]for(uint k=0;k<n;k++){
        uint key=randomBits(seed+36973u*k);
        float lane=(k+randomDrop(key+1))/float(n)-.5;
        float2 xz=float2(originX,originZ)+pitch*(float2(xy)+dir*.501+side*lane);
        // Most parcels follow the nappe. A smaller, turbulent fringe
        // escapes sideways and arcs above it, exposing the launch point.
        float spread=2*randomDrop(key+3)-1;
        float fringe=smoothstep(.54,1.,randomDrop(key+8));
        float2 v=velocity+side*spread*((2.48+3.1*fringe)*sigma)+dir*((2*randomDrop(key+4)-1)*sigma);
        float lift=((2.98+3.6*fringe)*randomDrop(key+6)+1.1*fringe-.35)*sigma;
        Spray p;
        p.p=float3(xz.x,lip+thickness*(.69+.31*randomDrop(key+9))+.037,xz.y);
        p.v=float3(v.x,lift-grade*normal,v.y);
        p.seed=0x60000000u|(key&0x0fffffffu);p.age=0;
        if(!contactDrop(p,tag))break;
        ++sent;
    }
    debitSpray(h,sent);
    sprayMeter(0,sent);
}
// Resolve a sub-cell post against the existing 4x4 voxel footprint. Pick
// an upstream occupied edge, never the centre of the whole coarse cell.
void postSpray(uint i,uint2 xy,float2 v,float tag,uint seed,inout float h){
    uint mask=footMask(i);
    if(!mask||dot(v,v)<1.75||h<.025)return;
    float height=obstacleHeight(i);
    float reach=height-h;
    if(reach<-.22||height<.055)return;
    bool useX=abs(v.x)>abs(v.y);
    float2 dir=useX?float2(sign(v.x),0):float2(0,sign(v.y));
    float2 side=float2(-dir.y,dir.x);
    uint behind=useX?(dir.x>0?((mask<<1u)&0xeeeeu):((mask>>1u)&0x7777u)):
                     (dir.y>0?(mask<<4u):(mask>>4u));
    uint edge=mask&~behind;
    float width=.25*pitch*countbits(edge);
    float into=dot(v,dir);
    float exposed=smoothstep(-.22,.15,reach);
    float flux=width*min(height,h)*into;
    float rate=min(SprayDemand(flux,into,dropVolume,gravity,.015),width*into*12.)*exposed;
    uint n=randomCount(dt*rate,seed+11u,4u);
    if(!n)return;
    float y=ground[i]+h;
    uint sent=0;
    [loop]for(uint k=0;k<n;k++){
        uint key=randomBits(seed+43961u*k);
        uint bits=edge;
        uint pick=(key>>8)%max(1u,countbits(edge));
        [loop]for(uint b=0;b<pick;b++)bits&=bits-1u;
        uint bit=firstbitlow(bits);
        float2 addr=float2(bit&3u,bit>>2u);
        float shift=randomDrop(key+1)-.5;
        float2 foot=(addr-1.5+side*shift-.54*dir)*.25;
        float2 xz=float2(originX,originZ)+pitch*(float2(xy)+foot);
        float2 drift=.28*(v-dir*into)+into*(side*(randomDrop(key+2)-.5)-dir*(.11+.29*randomDrop(key+3)));
        Spray p;
        p.p=float3(xz.x,y+.025,xz.y);
        p.v=float3(drift.x,into*(.32+.56*randomDrop(key+4)),drift.y);
        p.age=0;p.seed=0x80000000u|(key&0x0fffffffu);
        if(!contactDrop(p,tag))break;
        ++sent;
    }
    debitSpray(h,sent);
    sprayMeter(1,sent);
}
void emitWater(uint i,uint x,uint z,bool upper,float oldDepth,inout float depth,
    float2 velocity,float compression,float closing,float received,float4 discharge,float4 launch,float tag){
    if(!upper&&floorSolid(i))return;
    float base=upper?upperY(i):ground[i],level=base+depth;
    if(!upper&&underCeiling(i)<level+.18)return;
    uint key=randomBits(sampleCellID(i,x)^((unused0+1)*0x9e3779b9u)^(upper?0x29a9bb1du:0u));
    [branch]if(any(discharge>0)){
        [loop]for(uint k=0;k<4;k++)if(discharge[k]>0){
            float2 dir=k==0?float2(1,0):k==1?float2(-1,0):k==2?float2(0,1):float2(0,-1);
            edgeSpray(i,uint2(x,z),dir,discharge[k],launch[k],upper,oldDepth,tag,randomBits(key+k*71u),depth);
        }
    }
    if(!upper)postSpray(i,uint2(x,z),velocity,tag,key,depth);
#if defined(CROWN_WAVE_LIVELY)||defined(CROWN_NEAR_WAVES)
    // AI_NAV_WATER_FRONT. The head of a flood tumbles over the ground and
    // throws water ahead and up, by its own energy: u^2/2g at the most.
    float run=length(velocity);
    [branch]if(!upper&&oldDepth<.3&&received>.002&&run>3.&&depth-oldDepth>.1*dt){
        float share=1-smoothstep(.1,.3,oldDepth);
        uint thrown=randomCount(share*SprayDemand(received*pitch*pitch,.7*run,dropVolume,gravity,.03),key+91u,5u);
        [loop]for(uint t=0;t<thrown;++t){
            uint one=randomBits(key+t*7177u+13u);
            float2 off=float2(randomDrop(one),randomDrop(one+1u))-.5;
            float tilt=.12+.75*randomDrop(one+2u)*randomDrop(one+3u);
            Spray q;
            q.age=0;q.seed=one&0x0fffffffu;
            q.p=float3(originX+pitch*(x+off.x),level+.1,originZ+pitch*(z+off.y));
            float2 along=velocity*sqrt(1-tilt*tilt)+float2(-velocity.y,velocity.x)*(.5*off.x);
            q.v=float3(along.x,run*tilt,along.y);
            if(ambientDrop(q,tag))debitSpray(depth,1u);
        }
    }
#endif
    // Fine breaking crests must be fed by a compressing current.
    // Standing foam, a receding front or a drop returning in isolation
    // carry no horizontal collision flux for this emitter.
    if(depth<.025||compression<=0||received<=0||closing<=1.3)return;
    float speed=length(velocity);
    float normal=min(closing,speed);
    float volume=min(received,max(0.,depth-oldDepth))*pitch*pitch;
    if(randomDrop(key+7)>=compression*SprayDemand(volume,normal,dropVolume,gravity,.0055))return;
    float2 jitter=float2(randomDrop(key+1),randomDrop(key+2))-.5;
    float2 pos=float2(originX,originZ)+pitch*(float2(x,z)+jitter);
    float2 kick=float2(randomDrop(key+3),randomDrop(key+4))-.5;
    float2 v=velocity*.64+kick*(.47*normal);
    Spray p;
    p.age=0;p.seed=key&0x0fffffffu;
    p.p=float3(pos.x,level+.06,pos.y);
    p.v=float3(v.x,normal*(.19+.42*randomDrop(key+6)),v.y);
    if(ambientDrop(p,tag))debitSpray(depth,1u);
}

// A plunging stream has its own incoming volume and RMS normal speed
// from landShare. In particular, foam on a lake cannot start a new fan.
#if defined(CROWN_FLIP)
static float2 beaten=0;                     // air that goes under here (Depth), ground and deck
#endif
void burst(uint i,uint2 xy,bool roof,inout float h,float2 velocity,float2 incident,
           float amount,float down,float tag){
    if(amount<=0||h<.004||down<=1.3)return;
    float level=(roof?upperY(i):ground[i])+h;
    if(!roof&&(floorSolid(i)||level+.25>underCeiling(i)))return;
    uint seed=randomBits(sampleCellID(i,xy.x)^((unused0+1)*0xb555607du)^(roof?0xf6b5433bu:0u));
    float volume=amount*pitch*pitch;
    float demand=SprayDemand(volume,down,dropVolume,gravity,.014);
#if defined(CROWN_FLIP)
    // A shower throws up millimetres. Only water that comes down in mass sends
    // something back that one can see (AI_NAV_WATER_AIR).
    demand*=roof?beaten.y:beaten.x;
#endif
    uint n=min(uint(.18*min(h,amount)*pitch*pitch/dropVolume),randomCount(demand,seed+3,16u));
    if(!n)return;
    float2 dir=incident+velocity*.37+float2(.002,.001);
    dir=normalize(dir);
    float2 side=float2(-dir.y,dir.x);
    float2 centre=float2(originX,originZ)+pitch*(float2(xy)+.64*(float2(randomDrop(seed+7),randomDrop(seed+8))-.5));
    float rise=.71*down*sqrt(AirFraction(down,gravity));
#if defined(CROWN_FLIP)
    rise*=.6;                              // to a sixth of the height that it fell, not to half
#endif
    float2 travel=incident*.28+velocity*.19;
    float drift=2*randomDrop(seed+4)-1;
    uint sent=0;
    [loop]for(uint k=0;k<n;k++){
        uint key=randomBits(seed+k*36973u);
        float phase=(float(k)+randomDrop(key+1))/float(n)*2-1;
        float2 foot=centre+side*phase*.61;
        float2 v=travel+rise*(side*.37*(phase+.55*drift)+dir*.14*(2*randomDrop(key+2)-1));
        Spray p;
        p.p=float3(foot.x,level+.065,foot.y);
        p.v=float3(v.x,rise*(.56+.46*randomDrop(key+3))*(1-.29*phase*phase),v.y);
        p.age=0;p.seed=(key&0x0fffffffu)|(k==0?0xc0000000u:0x80000000u);
        if(!ambientDrop(p,tag))break;
        meterLift(3u,dropVolume,down,p.v.y);
        ++sent;
    }
    if(sent){
        uint old;
        state.InterlockedAdd(dropBase(cells(),hOut)+24,sent,old);
        state.InterlockedAdd(statsBase(cells())+8,1,old);
        state.InterlockedAdd(statsBase(cells())+12,sent,old);
        h-=float(sent)*(dropVolume/(pitch*pitch));
    }
}
