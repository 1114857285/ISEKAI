// Incoming fronts, impact craters and their free-flying surface layer.
// All positions in world metres. A crest owns an ordinary Fall slot,
// including its volume, dye, sediment, ballistic path and next contact.
// The upper bits of edge identify the emitter, never an object/scene id.
struct Front { float2 normal;float into,response,bankWidth,blocked,stands; };
// A sealed face turns the flow in a narrow band at the lip. Preserve
// its old centroid (0.37 cells). Open slopes and opposing currents
// can overturn over the whole donor. Fade to the wall limit on cliffs.
float crestBand(float exposure,bool closed){
    return lerp(1.,.26,closed?1.:exposure*exposure);
}
float intercept(inout Front best,uint i,uint j,int2 dir,bool roof,bool covered,float2 v,float h){
    float incoming=dot(v,dir);
    if(incoming<=0||h<=.002)return 0;
    float base=roof?upperY(i):ground[i];
    bool deck=hasUpper(j);
    float lip=0;
    if(deck&&(roof||!covered))lip=max(upperY(j),sillAt(min(i,j),dir.x!=0?OVER_X:OVER_Z));
    FrontFace face=Facing(base,h,ground[j],underCeiling(j),lip,pitch,roof,covered,deck,floorSolid(j));
    if(!roof&&(covered||deck)&&sideWall(i,j,dir.x!=0)){
        face.closed=true;face.exposure=1.;
    }
    float exposure=face.exposure;
    float closing=incoming*exposure;
    float against=0;
    // Sample relative velocity in the band actually reached by the front.
    // This same normal feeds foam, the collision crest and its ejecta.
    [branch]if(!face.closed){
        float neighbor=F((face.upper?OVER:0)+hIn,j);
        float bottom=face.upper?upperY(j):ground[j];
        if(bottom>=base+h)closing=incoming;
        else if(neighbor>.045&&bottom+neighbor>base){
            float other=dot(velocityAt(j,face.upper),dir);
            closing=max(closing,incoming-other);
            if(neighbor>.17&&bottom+neighbor>base+.05)
                against=.68*smoothstep(1.8,8.,-other)*saturate(neighbor/max(.1,h));
        }
    }
    if(incoming<=.25||h<.055)return closing;
    // The value in the wall cell has already been decelerated by the
    // reaction. The feeding column carries the incident characteristic.
    [branch]if(exposure>.12){
        int2 back=int2(i%nx,i/nx)-dir;
        if(all(back>=int2(x0,z0))&&all(back<int2(x0+wx,z0+wz))){
            uint k=at(back.x,back.y);
            float donor=F((roof?OVER:0)+hIn,k);
            if(donor>.15&&(roof?hasUpper(k):!floorSolid(k))){
                float u=max(0.,dot(velocityAt(k,roof),dir));
                float overlap=(roof?upperY(k):ground[k])+donor-base;
                float support=saturate(overlap/max(.65,.33*h));
                incoming+=.86*support*max(0.,u-incoming)*smoothstep(.25,2.6,incoming);
            }
        }
    }
    float response=CrestResponse(max(exposure,against),incoming,h,gravity);
    if(response*incoming<=best.response*best.into)return closing;
    best.into=incoming;best.response=response;best.normal=float2(dir);
    best.bankWidth=crestBand(exposure,face.closed);
    best.blocked=max(exposure,against);
#if defined(CROWN_FLIP)
    // AI_NAV_WATER_SLOPE. A flow leaves the ground only at something that stands
    // up. Up a hillside it runs as a sheet and stays on it. A slope goes on
    // before or behind the step; a wall, a cliff or a stair stands by itself.
    float stands=1;
    [branch]if(!face.closed&&!roof&&!deck&&!covered){
        int2 s=int2(i%nx,i/nx),before=s-dir,after=s+2*dir,lo=int2(x0,z0),hi=lo+int2(wx,wz);
        // At its foot a cliff often fills only a part of the first column.
        float step_=max(.05,ground[j]-ground[i]),goes=0,next=0;
        if(all(before>=lo)&&all(before<hi))goes=ground[i]-ground[at(before.x,before.y)];
        if(all(after>=lo)&&all(after<hi))next=ground[at(after.x,after.y)]-ground[j];
        stands=max(smoothstep(.9,1.8,max(step_,next)/pitch),1-saturate(max(goes,next)/step_));
    }
    best.stands=max(stands*exposure,against)/max(.01,best.blocked);
#endif
    return closing;
}

#if defined(CROWN_FLIP)
// AI_NAV_WATER_STRIKE_TILES (GpuWater::SortStrikes): what can reach this group of cells.
Pour strikesNear(uint2 xy){
    uint2 g=(xy-uint2(x0,z0))>>3u;
    return pourList[(uint)gauges[0].x+g.x+((wx+7u)>>3u)*g.y];
}
uint strikeNumber(uint at){
    Pour four=pourList[at>>2u];
    return (uint)((at&2u)?((at&1u)?four.rate:four.radius):((at&1u)?four.centre.y:four.centre.x));
}
#endif
uint launchCode(float2 normal){
    return abs(normal.x)>abs(normal.y)?(normal.x>0?0u:2u):(normal.y>0?1u:3u);
}
// No debit until allocation succeeds. Moving packets are compacted first.
// Rounding remains with the donor, including when a stream is saturated.
float putCrest(uint2 xy,Fall p){
    if(!p.units)return 0;
    if(!storeFall(p,nearestDrop(p.p.xz)))return 0;
    uint old,dst=fallBase(cells(),hOut);
    state.InterlockedAdd(dst+20,p.units,old);
    state.InterlockedAdd(dst+48,1u,old);
    if(tracing())measureDye(16,float(p.units)*fallUnit*p.dye);
    return float(p.units)*(fallUnit/(pitch*pitch));
}
void countEjecta(uint sprayCount){
    if(!sprayCount)return;
    uint old;
    state.InterlockedAdd(dropBase(cells(),hOut)+24,sprayCount,old);
    state.InterlockedAdd(statsBase(cells())+8,1,old);
    state.InterlockedAdd(statsBase(cells())+12,sprayCount,old);
}
// Sorted apertures are registered by the damaged masonry. The last
// completed CPU reading locates the inlet. Both water levels, clearance,
// actual debit and arrival are resolved on the current GPU substep.
void bleedThrough(uint i,uint2 xy,float tag,inout float h,inout float sediment){
    uint offset=pours+3u*(uint)region.z+2u*(uint)region.w;
    uint first=0,last=openingCount;
    [loop]while(first<last){
        uint m=(first+last)>>1u;
        if((uint)pourList[offset+2u*m].centre.x<i)first=m+1;
        else last=m;
    }
    float start=h;
    [loop]for(uint k=first;k<openingCount&&k<first+4u;++k){
        Pour mouth=pourList[offset+2u*k],throat=pourList[offset+2u*k+1u];
        if((uint)mouth.centre.x!=i)break;
        uint j=(uint)mouth.centre.y,barrier=(uint)throat.radius;
        float lip=mouth.radius;
        if(floorSolid(i)||floorSolid(j)||underCeiling(i)<lip||underCeiling(j)<lip)continue;
        if(!floorSolid(barrier)&&underCeiling(barrier)>lip+.03)continue;
        if(max(ground[i],max(ground[barrier],ground[j]))>=lip)continue;
        float tail=lowerLevel(j,F(hIn,j));
        float head=DrivingHead(lowerLevel(i,h),tail,lip);
        if(head<.012)continue;
        float speed=JetExit(head,gravity);
        float volume=ThroughVolume(head,speed,mouth.rate,h,pitch*pitch,dt);
        volume=min(volume,max(0.,h-.75*start)*pitch*pitch);
        speed=OpeningSpeed(volume,dt,mouth.rate,speed);
        uint units=uint(volume/fallUnit);
        if(!units)continue;
        uint2 end=uint2(j%nx,j/nx);
        float2 dir=normalize(float2(end)-float2(xy));
        float2 side=float2(-dir.y,dir.x);
        float2 centre=float2(originX,originZ)+float2(end)*pitch;
        float2 outlet=clamp(throat.centre,centre-.495*pitch,centre+.495*pitch);
        float2 current=dir*speed+side*(.048*speed*sin(.15*unused0+float(i%31u)));
        Fall p;
        p.p=float3(outlet.x,lip,outlet.y);
        p.v=float3(current.x,.023*speed*cos(.23*unused0+float(i%97u)),current.y);
        p.units=units;p.birth=unused0;p.initialY=lip;
        p.concentration=sediment/max(.0001,h);
        p.period=dt;p.dye=tag;p.age=0;
        p.span=0;p.agitation=.13;p.head=sqrt(mouth.rate*.3183099);
        p.edge=0x30000000u|((uint)throat.rate<<26u)|(i<<2u)|launchCode(dir);
        // Pay the coherent jet and its entrained droplets out of the
        // same orifice flux. All rounding and failed writes stay upstream.
        uint seed=randomBits(p.edge+unused0*7127u);
        uint mist=min(uint(.48*volume/dropVolume),
                      randomCount(SprayDemand(volume,speed,dropVolume,gravity,.24),seed,5u));
#if defined(CROWN_PURE)
        mist=0; // AI_NAV_WATER_PURE
#endif
        p.units=uint(max(0.,volume-mist*dropVolume)/fallUnit);
        float take=putCrest(xy,p);
        if(take<=0)continue;
        uint emitted=0;
        [loop]for(uint b=0;b<mist;++b){
            uint key=randomBits(seed+b*7171u);
            float spread=p.head*(.5+randomDrop(key+1));
            float2 offset=side*(spread*(2.*randomDrop(key+2)-1.));
            float2 lateral=side*(speed*.13*(randomDrop(key+3)-.5));
            Spray s;
            s.p=p.p+float3(offset.x,0.,offset.y);
            s.v=p.v*(.93+.114*randomDrop(key+4))+float3(lateral.x,.11*speed*(randomDrop(key+5)-.5),lateral.y);
            s.age=0;s.seed=0x70000000u|(key&0x0fffffffu);
            if(!contactDrop(s,tag))break;
            ++emitted;
        }
        countEjecta(emitted);
        float paid=take+float(emitted)*(dropVolume/(pitch*pitch));
        meterExit(1,paid*pitch*pitch,speed,lip-tail,p.v.y);
        if(tracing())measureDye(536,paid*pitch*pitch);
        h-=paid;
        sediment=max(0.,sediment-p.concentration*take);
    }
}
// Turn a finite part of a returning front (or a submerged pressure
// pulse) into a dense upwelling. Adjacent samples overlap during ascent.
// Opposite pairs keep their remaining lateral energy until the head slows.
void spout(uint i,uint2 xy,bool roof,float base,float2 focus,float2 drift,float speed,
           float layer,bool pressure,float tag,inout float h,inout float sediment){
#if defined(CROWN_PURE)
    return; // AI_NAV_WATER_PURE
#endif
    if(layer<.0006||speed<3.4)return;
    uint total=uint(min(.29*h,layer)*(pitch*pitch/fallUnit));
    uint lanes=total>=64u?8u:(total>=16u?4u:2u);
    if(total<lanes)return;
    uint count=0;
    float conc=sediment/max(.0001,h),sent=0;
    float2 centre=float2(originX,originZ)+pitch*float2(xy);
    float2 toward=focus-centre;
    float2 foot=centre+toward*min(.76,.24*pitch/max(.001,length(toward)));
    float2 flow=drift*min(.26,.087*speed/max(.01,length(drift)));
    float2 inward=toward*min(.82,.14*speed/max(.01,length(toward)));
    uint source=(pressure?0x10000000u:0x20000000u)|(roof?0x08000000u:0u)|(i<<2u);
    uint key=randomBits(source+unused0*12809u);
    float stage=base+h;
    [loop]for(uint a=0;a<lanes;a++){
        uint lane=source|((a&4u)<<24u)|(a&3u);
        uint seed=key+(a>>1u)*73819u;
        float lobe=float(a>>1u)*.333333;
        float2 radial;
        sincos(6.2831853*randomDrop(seed),radial.x,radial.y);
        radial*=(a&1u)?-1.:1.;
        float u=randomDrop(seed+7u),r=randomDrop(seed+23u);
        float launch=speed*(1.017-.28*lobe+.088*(r-.5));
        float2 footXZ=foot+radial*(pitch*(.011+.087*lobe*u));
        float2 vxz=flow+inward+radial*speed*(.005+(.018+.057*lobe)*lobe*u);
        Fall p;
        p.p=float3(footXZ.x,stage+.058+.059*r,footXZ.y);
        p.v=float3(vxz.x,launch,vxz.y);p.edge=lane;
        p.units=total/lanes;p.birth=unused0;p.concentration=conc;
        p.age=0;p.initialY=p.p.y;p.period=dt;p.span=launch;
        p.head=speed*(.105+.195*u+.043*lobe);
        p.agitation=.14+.18*lobe;p.dye=tag;
        float debit=putCrest(xy,p);
        if(debit<=0)break;
        sent+=debit;
        // Drag and impact for fine rain use the same world-space path
        // as other one-litre droplets. Keep rounding in the source.
        uint n=min(pressure?2u:4u,uint(debit*(pitch*pitch*.12/dropVolume)));
        [loop]for(uint b=0;b<n;++b){
            uint spark=randomBits(key+a*22273u+b*179u);
            float2 ray;
            sincos(6.2831853*randomDrop(spark),ray.x,ray.y);
            Spray d;d.p=p.p;d.v=p.v;
            // Some of the volume stays carried by the core until its
            // crest. Allocate now, so breakup cannot displace an existing
            // droplet on a saturated frame or change the unit of volume.
            bool bound=randomDrop(spark+3)<.76;
            float fan=bound?.015+.074*randomDrop(spark+1):.074+.36*randomDrop(spark+1);
            d.v.xz+=ray*speed*fan;
            d.v.y*=bound?.9+.16*randomDrop(spark+2):.75+.36*randomDrop(spark+2);
            d.age=0;d.seed=(bound?0x40000000u:0x80000000u)|(spark&0x0fffffffu);
            if(!contactDrop(d,tag))break;
            ++count;
        }
    }
    countEjecta(count);
    sediment=max(0,sediment-sent*conc);
    h-=sent+float(count)*(dropVolume/(pitch*pitch));
}
// A fan lifts a finite layer off a donor column. Every launch has a
// different azimuth/height, but adjacent samples share the large lobe.
void throwLayer(uint i,uint2 xy,bool roof,float base,float2 normal,float2 drift,
                float lift,float layer,float period,uint kind,float tag,float4 rim,float into,float bankWidth,float stageSpeed,
                inout float h,inout float sediment){
#if defined(CROWN_PURE)
    return; // AI_NAV_WATER_PURE
#endif
    if(layer<.0006||lift<1.65)return;
    float2 tangent=float2(-normal.y,normal.x);
    uint key=randomBits(sampleCellID(i,xy.x)^((unused0+1u)*0x9e3779b9u)^kind);
    bool bank=kind==0x80000000u;
    bool central=dot(normal,normal)<.5;
    float2 origin=float2(originX,originZ)+pitch*float2(xy);
    bool rebound=kind==0x10000000u;
    uint lanes=bank?4u:(rebound?4u:(central?15u:(rim.z>8.?2u:5u)));
    uint units=uint(min(.47*h,layer)*(pitch*pitch/fallUnit))/lanes;
    if(units==0)return;
    float conc=sediment/max(.0001,h);
    float sent=0;
    uint sprayCount=0;
    bool impact=!bank&&!rebound;
    // One orientation per physical contact, shared across the footprint
    // and the launch interval. Slots and substep indices are unrelated.
    float2 basis=float2(1.,0.);
    if(impact){
        float flowSq=dot(drift,drift);
        if(flowSq>.04)basis=drift*rsqrt(max(.04,flowSq));
        else{
            uint eventKey=randomBits(asuint(rim.x)^randomBits(asuint(rim.y)));
            sincos(6.2831853*randomDrop(eventKey),basis.x,basis.y);
        }
    }
    [loop]for(uint a=0;a<lanes;++a){
        uint seed=randomBits(key+13879u*a);
        float s=(a+randomDrop(seed))/float(lanes);
        float r=randomDrop(seed+1),r2=randomDrop(seed+2);
        float level=base+h;
        float2 ray=normal,side=tangent;
        if(central){
            float angle=s*6.2831853;
            sincos(angle,ray.x,ray.y);
            side=float2(-ray.y,ray.x);
        }
        // Ejecta at the base move further laterally. The highest
        // lobe is carried upward first and falls into the returning wave.
        float fan=central?2*r2-1:2*s-1;
        float2 position=origin+pitch*(ray*(.13+.15*r)+side*(.38*fan));
        if(bank){
            // Four equal volumes, one per quadrant and per stratum on
            // each axis. Reverse the two lane bits and scramble per
            // source interval so adjacent columns never share a comb.
            // Stay inside the owning donor even at world-scale rounding.
            uint row=((a>>1u)|((a&1u)<<1u))^(key>>30u);
            float inward=(float(row)+randomDrop(seed+3u))*.25;
            position=origin+(.499*pitch)*(ray*(1.-2.*bankWidth*inward)+side*fan);
        }
        if(impact){
            // Sweep a thin crown around the displaced footprint. Split
            // its azimuth between neighbouring impact cells. Do not
            // start a string of jets through the submerged object.
            float dist=length(origin-rim.xy);
            float theta=central?0:fan*atan2(.68*pitch,max(.5,dist));
            ray=ray*cos(theta)+side*sin(theta);side=float2(-ray.y,ray.x);
            float radius=max(dist,rim.z*(.78+.31*rim.w))+.24*pitch*(r-.5);
            float2 foot=rim.xy+ray*radius;
            uint2 c=nearestDrop(foot);
            uint j=at(c.x,c.y);
            float depth=F((roof?OVER:0)+hIn,j);
            if(depth>.04&&(roof?hasUpper(j):!floorSolid(j))&&
               abs((roof?upperY(j):ground[j])+depth-level)<.8*pitch){
                position=foot;
                level=(roof?upperY(j):ground[j])+depth;
            }else level=base+h;
        }
        float2 velocity;
        float vy;
        if(impact){
            RimMotion m=ImpactRim(dot(ray,basis),-dot(side,basis),r+r2-1.,rim.w);
            velocity=drift+lift*(m.radial*ray+m.tangent*side);
            vy=lift*m.rise;
        }else{
            float lobe=dot(ray,float2(1.47,1.18));
            float coherence=.83+.08*cos(8*lobe)+.11*sin(13.7*lobe);
            float outSpeed=lift*(bank?-.19:.16)*(.73+.34*r2+.22*coherence);
            velocity=drift+ray*outSpeed+side*(lift*(fan*.142+.08*(r-.5)));
            vy=lift*(bank?(.71+.36*r-.11*r2):(.72*coherence+.32*r-.045*r2));
        }
        // The face is moving. Concentrate only this lane's allotted
        // vertical energy, leaving lateral spread and solid hits intact.
        uint laneUnits=units;
        if(stageSpeed>0.){
            SheetSplit sheet=RisingSheet(vy,stageSpeed,float(units),rebound?2.*gravity*h:0.);
            laneUnits=max(1u,uint(float(units)*sheet.share));
            vy=sheet.up;
        }
        Fall p;
        p.p=float3(position.x,level+.11+.17*r,position.y);p.initialY=p.p.y;
        p.v=float3(velocity.x,vy,velocity.y);
        p.units=laneUnits;p.concentration=conc;p.age=0;p.period=period;
        // For an impact sheet remember launch speed in the same slot
        // as for a column, so the renderer can follow the local apex.
        p.head=layer;p.dye=tag;p.span=impact?vy:(bank?.9:.38);
        p.agitation=impact?.12+.19*r:.44+.49*r;p.birth=unused0;
        uint emitter=bank?(kind|(roof?0x20000000u:0u)):(roof?0xc0000000u:kind);
        // Five bits of variant for an impact. The low 24 bits hold a
        // source in the supported 4096² lattice. Rebound uses a distinct
        // namespace from the initial, outward-moving crown.
        if(rebound)emitter=0x90000000u|(roof?0x20000000u:0u);
        p.edge=emitter|(a<<26u)|(i<<2u)|launchCode(ray);
        float take=putCrest(xy,p);
        if(take<=0)break;
        sent+=take;
        // Atomised fringe. It is launched from the same moving root
        // and continues under gravity, independently of the thick core.
        float volume=take*pitch*pitch;
        uint sprayN=min(4u,uint(volume*(.16/dropVolume)));
        if(!impact){
            meterLift(bank?2u:5u,volume,into,vy);
            float expected=SprayDemand(volume,into,dropVolume,gravity,.021);
            sprayN=min(uint(.12*volume/dropVolume),randomCount(expected,seed+91u,10u));
        }
        [loop]for(uint b=0;b<sprayN;++b){
            uint k=randomBits(seed+b*88951u);
            float lateral=2*randomDrop(k)-1;
            float spread=randomDrop(k+1);
            Spray d;d.p=p.p;
            d.v=p.v;
            d.v.xz=velocity*(.67+.85*spread)+side*lateral*(.31*lift);
            d.v.y=vy*(.74+randomDrop(k+2)*(impact?.97:.59));
            d.age=0;d.seed=(randomDrop(k+4)<.18?0xc0000000u:0x80000000u)|(k&0x0fffffffu);
            bool added;
            if(bank||rebound)added=ambientDrop(d,tag);
            else added=contactDrop(d,tag);
            if(!added)break;
            ++sprayCount;
        }
    }
    countEjecta(sprayCount);
    sediment=max(0,sediment-sent*conc);
    h-=sent+float(sprayCount)*(dropVolume/(pitch*pitch));
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_ENERGY. Water leaves the surface only where a flow is being
// stopped at this moment, and with energy that this flow loses. A flow that is
// stopped piles up: the surface rises. While it stands or goes back nothing is
// thrown, however fast the water runs. Of the energy that comes in most goes
// back with the reflected wave; at the most `thrownShare` of it flies.
static const float thrownShare=.12;
float slam(float rise){return smoothstep(1.2,4.5,rise);}                    // m/s
// The layer that may go, if it leaves with `up` and `arrives` metres of water
// come in with the speed `into`.
float payable(float layer,float arrives,float into,float up){
    return min(layer,thrownShare*arrives*into*into/max(.1,up*up));
}
// What flew off is missing in the flow that threw it.
void pay(float2 normal,float thrown,float up,float h,inout float2 flow){
    float into=dot(flow,normal);
    if(into>0)flow+=normal*(sqrt(max(0,into*into-thrown*up*up/max(.1,h)))-into);
}
#endif
float turnFront(uint i,uint2 xy,bool roof,Front f,float oldH,float2 v,float pile,
                float tag,inout float h,inout float sediment,inout float2 flow){
    if(f.response<.018||h<.065)return 0;
    float base=roof?upperY(i):ground[i];
    if(!roof&&(floorSolid(i)||base+h+.46>underCeiling(i)))return 0;
    // Accumulate one short flight interval, staggered across the front.
    if((unused0+randomBits(sampleCellID(i,xy.x)))%4u==0u){
        float period=4.*dt;
        float layer=CrestLayer(f.response,min(oldH,h),f.into,pitch,period);
        float2 along=(v-f.normal*dot(v,f.normal))*.82;
        // A small fraction of the incident mass can rise faster than the
        // incident bulk speed, at the expense of the rest of the front.
        float lift=TurnSpeed(f.into,min(oldH,h),gravity);
#if defined(CROWN_FLIP)
        float up=sqrt(.72*lift*lift+pile*pile),before=h;     // as throwLayer sends it
        layer=payable(layer*slam(pile)*f.stands,min(min(oldH,h),1.8*pitch)*f.into*period/pitch,f.into,up);
#endif
        throwLayer(i,xy,roof,base,f.normal,along,lift,.76*layer,period,0x80000000u,tag,0,f.into,f.bankWidth,pile*f.blocked,h,sediment);
#if defined(CROWN_FLIP)
        pay(f.normal,before-h,up,h,flow);
#endif
    }
    return f.response;
}
// A small fragment can make several litres of spray, yet not enough for
// a continuous crest in a 3 m cell. Spend only the swept, wet volume at
// the nearest sample. Broad pressure impulses still use the full stencil.
void fragmentSpray(uint i,uint2 xy,float2 centre,float radius,float speed,float fraction,
                   float2 travel,float y,float tag,inout float h){
    float volume=3.14159265*radius*radius*min(h,radius);
    uint seed=randomBits(sampleCellID(i,xy.x)^asuint(centre.x)^randomBits(asuint(centre.y))^unused0);
    float expected=.17*volume*fraction*smoothstep(1.25,5.,speed)/dropVolume;
    uint n=randomCount(expected,seed,6u);
    n=min(n,uint(h*pitch*pitch*.24/dropVolume));
    uint sent=0;
    [loop]for(uint j=0;j<n;j++){
        uint key=randomBits(seed+4931u*j);
        float2 ray;
        sincos(6.2831853*(float(j)+randomDrop(key))/float(n),ray.x,ray.y);
        float2 pt=centre+ray*(radius*(.66+.41*randomDrop(key+1)));
        float2 v=travel*.49+ray*(speed*(.16+.34*randomDrop(key+2)));
        Spray s;
        s.p=float3(pt.x,y+.018,pt.y);
        s.v=float3(v.x,speed*(.34+.47*randomDrop(key+3)),v.y);
        s.seed=0x80000000u|(key&0x0fffffffu);s.age=0;
        if(!contactDrop(s,tag))break;
        ++sent;
    }
    debitSpray(h,sent);
    sprayMeter(14,sent);
}
// Ordered contact pulses from the actual rigid body or magic shot. They
// share the pour buffer but are consumed once, never added as water.
float strikeWater(uint i,uint2 xy,bool roof,float tag,inout float h,
                  inout float2 v,inout float sediment){
    if(h<.045||(!roof&&floorSolid(i)))return 0;
    float base=roof?upperY(i):ground[i];
    float2 pos=float2(originX,originZ)+pitch*float2(xy);
    float agitation=0;
    float amount=0,kinetic=0,peak=0;
    float vertical=0,work=0,strongest=0;
    float2 centre=0,axial=0;
    float2 dv=0,carry=0,axis=0;
    float4 footprint=0;
    bool room=roof||base+h+.46<=underCeiling(i);
#if defined(CROWN_FLIP)
    Pour near=strikesNear(xy);
    [loop]for(uint m=0;m<(uint)near.centre.y;++m){
        uint k=strikeNumber((uint)near.centre.x+m);
#else
    [loop]for(uint k=0;k<(uint)region.z;++k){
#endif
        Pour hit=pourList[pours+3*k];
        float2 delta=pos-hit.centre;
        float r2=dot(delta,delta);
        float reach=max(1.65*pitch,hit.radius+1.25*pitch);
        if(r2>=reach*reach)continue;
        Pour motion=pourList[pours+3*k+1],range=pourList[pours+3*k+2];
        float time=range.centre.x,fracTime=range.centre.y;
        float push=fracTime*.38+(range.radius==0?.62:0.);
        if(roof!=(motion.rate>.5)||abs(base+h-motion.radius)>max(1.6,1.7*hit.radius))continue;
        bool orb=hit.rate<0;
        float radius=max(.08,hit.radius),scale=min(1.,radius/pitch);
        // The blast reaches the whole footprint underwater. Only the
        // central core lifts a crown into the air. A projectile is not a
        // solid piston with the diameter of its blast radius.
        float core=orb?min(.54*radius,sqrt(1.05*pitch*radius)):radius;
        float energy=abs(hit.rate);
        float w=RadialFalloff(r2/(reach*reach));
        float2 dir=delta*rsqrt(max(.00001,r2));
        float d=sqrt(r2);
        float2 drift=motion.centre;
        drift*=min(1.,.32*energy/max(.1,length(drift)));
        // Pressure gives horizontal momentum even outside the object's
        // footprint. Lifting the centre creates an actual depression.
        float u=orb?.84:1.35*min(1.,sqrt(radius/max(.1,h)))*scale;
        dv+=push*w*(dir*(energy*u*saturate(d/max(.45*pitch,.45*radius)))+drift*.32*scale);
        float liftRadius=core+1.25*pitch;
        float ring=max(0.,1.-r2/(liftRadius*liftRadius));
        float speed=energy*(.69+.44*ring)*min(1.,sqrt(scale))*(1.12-.72*time);
        pressureRim(i,roof,delta,orb?.68*radius:radius,energy,push*scale);
        float layer=min(h*.51,(orb?.35:.54)*core)*ring*ring*scale*scale*fracTime*(1.31-.62*time);
        if(d<.39*pitch)dir=0;
        if(room&&layer>.001&&speed>=1.65){
            if(orb){
                // The pressure axis lifts a column. The outside of the
                // footprint still forms the original expanding crown.
                float share=layer*.85*RadialFalloff(r2/max(.1,core*core));
                float e=share*speed*speed;
                axial+=share*drift;vertical+=share;work+=e;
                if(e>strongest||(e==strongest&&(hit.centre.x<centre.x||
                   (hit.centre.x==centre.x&&hit.centre.y<centre.y)))){
                    strongest=e;centre=hit.centre;
                }
                layer-=share;
            }
            float impulse=layer*speed*speed;
            amount+=layer;
            kinetic+=impulse;
            carry+=layer*drift;
            // The strongest real source supplies the rim geometry. An
            // averaged centre could put a jet between two separate hits.
            bool tie=impulse==peak&&(hit.centre.x<footprint.x||
                (hit.centre.x==footprint.x&&hit.centre.y<footprint.y));
            if(impulse>peak||tie){
                peak=impulse;axis=dir;
                footprint=float4(hit.centre,orb?.39*core:core,time);
            }
        }else if(room&&!orb&&radius<.46*pitch&&all(nearestDrop(hit.centre)==xy)){
            fragmentSpray(i,xy,hit.centre,radius,energy,fracTime,drift,base+h,tag,h);
        }
        agitation=max(agitation,w*saturate(energy*.1)*scale*push);
    }
    if(agitation>0){
        v+=dv;
        v*=min(1.,CurrentLimit(h,pitch,dt,gravity)/max(.001,length(v)));
    }
    // One bounded withdrawal and one set of unique (edge,birth) IDs
    // per cell/layer. Each input above still drives its own pressure rim.
    [branch]if(vertical>0)
        spout(i,xy,roof,base,centre,axial/vertical,LayerSpeed(vertical,work),vertical,true,tag,h,sediment);
    [branch]if(amount>0)
        throwLayer(i,xy,roof,base,axis,carry/amount,LayerSpeed(amount,kinetic),amount,
                   dt,0x40000000u,tag,footprint,0.,0.,0.,h,sediment);
    return agitation;
}

// Converging streams refill a local cavity. Require opposed velocity
// components, a rising centre and a real inflow before turning up.
// A lone translating bore, a falling tide and a steady pool are silent.
float reboundAt(uint i,uint2 xy,bool roof,float4 approach,float4 feed,float oldH,float incoming,float pile,float tag,
                inout float h,inout float sediment){
    float rise=(h-oldH)/dt;
    float oppose=min(approach.x,approach.y)+min(approach.z,approach.w);
    if(rise<.7||oppose<.18||h<.13)return 0;
    float base=roof?upperY(i):ground[i];
    if(!roof&&(floorSolid(i)||base+h+.46>underCeiling(i)))return 0;
    [branch]if(region.w>0){
        float2 pos=float2(originX,originZ)+pitch*float2(xy);
        float peak=0,layer=0,lift=0;
        float2 focus=0;
#if defined(CROWN_FLIP)
        Pour near=strikesNear(xy);
        [loop]for(uint m=0;m<(uint)near.rate;++m){
            uint k=strikeNumber((uint)near.radius+m);
#else
        [loop]for(uint k=0;k<(uint)region.w;++k){
#endif
            uint addr=pours+3u*(uint)region.z+2u*k;
            Pour hit=pourList[addr],motion=pourList[addr+1u];
            if(roof!=(motion.rate>.5))continue;
            float2 r=pos-hit.centre;
            float reach=max(1.39*pitch,min(.94*hit.radius,sqrt(.79*pitch*hit.radius)));
            float w=RadialFalloff(dot(r,r)/(reach*reach));
            float deficit=motion.radius-base-oldH;
            if(w==0||deficit<-.65*pitch||deficit>2.64*hit.radius)continue;
            ClosureJet jet=Refocus(rise,incoming/dt,oppose,deficit,abs(hit.rate),w,h,dt,gravity);
            float e=jet.layer*jet.speed*jet.speed;
            if(e>peak||(e==peak&&(hit.centre.x<focus.x||
               (hit.centre.x==focus.x&&hit.centre.y<focus.y)))){
                peak=e;focus=hit.centre;layer=jet.layer;lift=jet.speed;
            }
        }
        // Multiple nearby entries can share a cavity. It owns only
        // one returning flux per cell, even if two pulses hit it.
        if(layer>.0006&&lift>=3.4){
            spout(i,xy,roof,base,focus,velocityAt(i,roof),lift,layer,false,tag,h,sediment);
            return saturate(layer/max(.001,incoming)*2.5);
        }
    }
    if(rise<.85||oppose<.68)return 0;
    Meeting east=Collision(feed.x,feed.y,approach.x,approach.y);
    Meeting north=Collision(feed.z,feed.w,approach.z,approach.w);
    float mixed=east.depth+north.depth;
    if(mixed<=.0001)return 0;
    float normal=LayerSpeed(mixed,east.energy+north.energy);
    float power=smoothstep(.85,4.6,rise)*smoothstep(.68,3.1,normal);
    float lift=1.36*normal;
    float layer=power*min(.12*h,.32*min(mixed,rise*dt));
#if defined(CROWN_FLIP)
    layer=payable(layer*slam(rise),mixed,normal,sqrt(.72*lift*lift+pile*pile));
#endif
    if(layer>.001){
        // The reduced mass already sets the participating volume. The
        // whole surface, not just this fraction, can catch the departing jet.
        throwLayer(i,xy,roof,base,0,0,lift,layer,dt,0x10000000u,tag,0,normal,0.,pile,h,sediment);
    }
    return power;
}
