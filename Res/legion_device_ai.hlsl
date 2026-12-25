// AI_NAV_LEGION_DEVICE: local squad memory and intent are independent from CPU ECS.
// Every parallel steering query observes the same frozen roots, never the new motion.
#include "legion_device_abi.hlsli"
#include "legion_field_types.hlsli"
#include "legion_device_combat_formation.hlsli"
static const uint Missing=0xffffffffu;
RWStructuredBuffer<LegionUnit> units : register(u0);
RWStructuredBuffer<Actor> frozen : register(u1);
StructuredBuffer<Actor> positions : register(t0);
RWStructuredBuffer<float4> boxes : register(u1);
StructuredBuffer<Decision> decisions : register(t0);
StructuredBuffer<Actor> observed : register(t5);

float Hash01(uint v,uint salt) {
    uint x=v^(salt*0x9E3779B9u);
    x^=x>>16; x*=0x7FEB352Du; x^=x>>15; x*=0x846CA68Bu; x^=x>>16;
    return float(x&65535u)/65535.f;
}
float2 Norm(float2 v,float2 fallback) {
    float d=dot(v,v);
    return d>1.e-8f?v*rsqrt(d):fallback;
}
bool IsRear(uint role) {
    return role==3 || role==4 || role==6 || (role>=8 && role<=10);
}

// First reduce members, then measure threats about this tick's center.
// Full squads never communicate via a CPU list, including casualties.
groupshared float4 sum[64], sumB[64], sumC[64], sumD[64], sumE[64];
[numthreads(64,1,1)]
void Squads(uint g:SV_GroupID,uint lane:SV_GroupIndex) {
    float4 a=0,b=0,c=0,d=0,e=0;
    for(uint i=lane;i<unitCount;i+=64) {
        LegionUnit u=units[i];
        if((u.unitFlags>>8)!=g) continue;
        a.xy+=u.slotPosition.xz; a.z++;
        a.w=max(a.w,float(i+1));
        if(IsRear(u.role)) { b.xy+=u.slotPosition.xz; b.z++; }
        if(u.hp<=0) continue;
        c+=float4(u.root,1);
        float2 from=u.root.xz-u.slotPosition.xz;
        float travel=dot(from,u.front);
        float err=length(from-u.front*travel)+.65f*(max(0.f,-travel-max(.5f,u.slotRadius))+max(0.f,travel-max(6.f,u.depth)));
        d.x+=min(12.f,err);
        d.y+=u.role==1; d.z+=u.role>=7; d.w+=u.role==4 || u.role==10;
        if(u.target<actorCount) {
            LegionUnit t=units[u.target];
            if(t.hp>0 && t.life==u.targetLife && length(t.root-u.root)<=2.4f) b.w++;
        }
        if(u.role==4 || u.role==10) e.x=max(e.x,float(i+1)+(u.role==10?8192.f:0.f));
    }
    sum[lane]=a; sumB[lane]=b; sumC[lane]=c; sumD[lane]=d; sumE[lane]=e;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint m=32;m>0;m>>=1){
        if(lane<m){
            uint k=lane+m;
            sum[lane].xyz+=sum[k].xyz; sum[lane].w=max(sum[lane].w,sum[k].w);
            sumB[lane]+=sumB[k]; sumC[lane]+=sumC[k]; sumD[lane]+=sumD[k];
            sumE[lane].x=max(sumE[lane].x,sumE[k].x);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    a=sum[0]; b=sumB[0]; c=sumC[0]; d=sumD[0]; e=sumE[0];
    float n=max(1.f,c.w);
    float3 center=c.xyz/n, medic=0;
    float2 rear=b.xy/max(1.f,b.z);
    bool hasMedic=e.x>0;
    if(hasMedic) medic=units[(uint(e.x)&8191u)-1].root;
    LegionUnit leader=units[uint(a.w)-1];
    float4 threat=0;
    for(uint j=lane;j<actorCount;j+=64) {
        LegionUnit q=units[j];
        if(q.side==leader.side || q.hp<=0) continue;
        float dist=length(q.root-center);
        threat.x+=dist<=18.f; threat.w+=dist<=12.f;
        threat.y+=b.z>0 && length(q.root.xz-rear)<=10.5f;
        threat.z+=hasMedic && length(q.root-medic)<=13.5f;
    }
    GroupMemoryBarrierWithGroupSync();
    sum[lane]=threat;
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint l=32;l>0;l>>=1) {
        if(lane<l) sum[lane]+=sum[lane+l];
        GroupMemoryBarrierWithGroupSync();
    }
    if(lane!=0) return;

    float4 r=sum[0]/n;
    Formation f=(Formation)0;
    f.morale=1;
    if(step>1) f=team[g];
    f.medic=medic; f.hasMedic=hasMedic; f.center=center.xz;
    f.slotCenter=a.xy/max(1.f,a.z); f.strength=uint(c.w);
    f.pressure=saturate(.42f+(r.x-1.f)*.30f+b.w/n*.42f+r.y*1.20f+r.z*1.45f);
    f.rallyCooldown=max(0.f,f.rallyCooldown-dt);
    f.routeCooldown=max(0.f,f.routeCooldown-dt);
    f.rallyBoost=max(0.f,f.rallyBoost-dt);
    f.elapsed+=dt;
    bool far=b.w==0 && r.w==0;
    float cohesion=saturate(1.f-d.x/n/6.5f);
    float confidence=(d.z>0?.11f:0.f)+(d.w>0?.08f:0.f)+(cohesion-.55f)*.2f+d.y/n*cohesion*.05f;
    float target=saturate(.76f+confidence+(f.rallyBoost>0?.18f:0.f)+(far?.14f:0.f)-
        (1.f-c.w/max(1.f,a.z))*.72f-f.pressure*.48f-r.y*.16f-r.z*.18f);
    f.morale=lerp(f.morale,target,1.f-exp(-(target<f.morale?.78f:.46f)*dt));
    uint state=f.morale<.43f?Wavering:(r.y+r.z>0?BackThreat:(far?Advancing:
        (f.pressure>=.62f?UnderPressure:(f.pressure<=.4f?Pressing:Engaged))));
    uint key=(leader.army+1)*131u+(leader.squad+1)*977u;
    bool rally=false;
    if(f.state==FallingBack){
        float delay=1.5f+Hash01(key,0x524F5554u)*.7f;
        if(f.elapsed>=delay || (f.elapsed>=delay*.58f && f.morale>=.46f)){
            state=Rallying; rally=d.z>0;
            f.routeCooldown=4.f; f.morale=max(.34f,f.morale);
        } else state=FallingBack;
    } else if(f.state==Rallying){
        if(f.elapsed<.95f) state=Rallying;
    } else if(a.z>=10 && c.w>=4 && f.routeCooldown<=0 && f.morale<.23f && f.pressure>=.58f){
        state=FallingBack;
    } else rally=d.z>0 && f.rallyCooldown<=0 && f.morale<.4f && f.pressure>=.52f &&
        f.elapsed>=.45f+Hash01(key,0x52414C4Cu)*.75f;
    if(rally){
        state=Rallying; f.rallyBoost=2.6f; f.routeCooldown=5.f;
        f.rallyCooldown=7.5f+float((leader.army*3+leader.squad)%5)*.45f;
        f.morale=max(.4f,f.morale);
    }
    if(state!=f.state) f.elapsed=0;
    f.state=state;
    team[g]=f;
}

[numthreads(64,1,1)]
void MakeSnapshot(uint i:SV_DispatchThreadID) {
    if(i>=actorCount) return;
    LegionUnit u=units[i];
    Actor a=(Actor)0;
    a.position=u.root; a.id=i+1; a.generation=u.life; a.faction=u.side+1;
    a.health=saturate(u.hp/max(.01f,u.maxHp));
    if(u.hp>0) {
        a.flags=Eligible;
        if(u.airRemaining<=0) a.flags|=OnGround;
        if(i<unitCount){
            a.flags|=HasTactic;
            a.squad=u.squad;
            if(IsRear(u.role)) a.flags|=Ranged;
            if((a.flags&Ranged) || (u.unitFlags&1)) a.flags|=Backline;
            if(u.role==2 || u.role==5 || u.role==7) a.flags|=Breaker;
            if(u.role==1) a.flags|=Shield;
            if(u.role==7) a.flags|=EliteSword;
            a.front=Norm(u.front,u.facing);
            a.slot=u.slotPosition.xz; a.radius=u.slotRadius; a.depth=u.depth;
            a.targetSquad=u.targetSquad;
            Formation f=team[u.unitFlags>>8];
            if(f.state==BackThreat) a.flags|=Threatened;
            if(f.hasMedic) {
                a.medic=f.medic; a.priority=(a.flags&Shield)?2450:((a.flags&EliteSword)?2250:((a.flags&Backline)?1450:1850));
            }
            if(a.flags&OnGround){
                if(!(a.flags&Backline)) a.flags|=Steer;
                bool valid=false;
                if(u.target<actorCount) valid=units[u.target].hp>0 && units[u.target].life==u.targetLife;
                if(valid){ a.preferred=u.target+1; a.preferredGen=u.targetLife; }
                bool committed=u.actionTarget<actorCount && (u.action!=0u || u.comboRemaining>0.f);
                if(!committed && (!valid || u.refresh<=0)) a.flags|=Scan;
            }
        }
    }
    frozen[i]=a;
}

groupshared float4 limits[32];
[numthreads(32,1,1)]
void Bounds(uint g:SV_GroupID,uint lane:SV_GroupIndex) {
    float2 v=positions[min(actorCount-1,g*32+lane)].position.xz;
    limits[lane]=float4(v,v);
    GroupMemoryBarrierWithGroupSync();
    [unroll] for(uint k=16;k>0;k>>=1) {
        if(lane<k) {
            limits[lane].xy=min(limits[lane].xy,limits[lane+k].xy);
            limits[lane].zw=max(limits[lane].zw,limits[lane+k].zw);
        }
        GroupMemoryBarrierWithGroupSync();
    }
    if(!lane) boxes[g]=limits[0];
}

void Arrive(inout LegionUnit u,float2 dir,float speed,float span) {
    u.direction=dir; u.travelLimit=max(0.f,span);
    u.desiredSpeed=min(speed,sqrt(max(0.f,2.f*u.braking*u.travelLimit)));
}
void SteerUnit(inout LegionUnit u,Actor a,Formation f){
    float2 front=a.front;
    float2 toSlot=a.slot-u.root.xz;
    float slotDistance=length(toSlot);
    float travel=-dot(toSlot,front);
    float lateral=length(toSlot+front*travel);
    bool rear=(a.flags&Backline)!=0;
    bool ranged=(u.combatFlags&1)!=0;
    bool pressure=f.state==UnderPressure, pressing=f.state==Pressing;
    u.disengage=0;
    u.morale=lerp(u.morale,f.morale,1.f-exp(-dt));
    if(f.state==FallingBack || f.state==Rallying){
        u.disengage=1;
        float2 goal=toSlot-front*(f.state==FallingBack?6.f:0.f);
        Arrive(u,Norm(goal,-front),u.moveSpeed,length(goal));
        return;
    }
    if(u.target>=actorCount)return;
    Actor target=observed[u.target];
    float2 delta=target.position.xz-u.root.xz;
    float dist=length(delta);
    float2 direct=Norm(delta,front);
    if(dist>.01f) {
        float yaw=atan2(direct.x*u.facing.y-direct.y*u.facing.x,dot(direct,u.facing));
        float turn=u.turnSpeed*(u.action==0?1.f:.55f);
        float sn,cs; sincos(yaw*(turn>0?1.f-exp(-turn*dt):1.f),sn,cs);
        u.facing=Norm(u.facing*cs+float2(u.facing.y,-u.facing.x)*sn,direct);
    }
    float distAlong=dot(target.position.xz-a.slot,front);
    float radius=max(.5f,a.radius);
    float advance=rear?max(4.f,u.depth*.45f):max(6.f,u.depth);
    float reach=max(.25f,u.attackRange);
    bool hold=rear?(slotDistance>radius || (distAlong>advance && dist>reach*.78f)):
        (lateral>radius || travel< -radius || travel>advance);
    bool flank=(u.role==5 || u.role==7) && (pressing || f.state==Engaged) &&
        distAlong>2.5f && dist>reach*1.35f;
    float2 move=direct;
    float speed=1;

    if(flank){
        float flankSign=((u.army*3+u.squad)&1)?1.f:-1.f;
        float2 flankPoint=delta-front*reach*.58f+float2(-front.y,front.x)*flankSign*clamp(a.depth*.68f,4.f,7.5f);
        move=Norm(Norm(flankPoint,direct)*.82f+direct*.18f,direct);
        speed=u.role==7?1.24f:1.16f; hold=false;
    }
    if(ranged){
        if(dist>reach*.92f) u.advance=1.f;
        else if(dist<=reach*.76f) u.advance=0;
    }
    if(ranged && u.advance>0){
        hold=false; move=direct; speed=1.28f;
    } else if(hold) {
        bool advancing=slotDistance>radius*2.5f && travel< -radius;
        float2 slotDir=Norm(rear?toSlot:toSlot+front*clamp(travel,0.f,advance),front);
        move=Norm(slotDir*saturate(u.hold)+direct*(rear?.12f:.35f),slotDir);
        speed=advancing?(rear?3.f:5.5f):(rear?.72f:.92f);
    } else if(!rear && !flank) {
        float2 correction=toSlot+front*min(distAlong,advance);
        if(dot(correction,correction)>.5f) move=Norm(direct*.58f+Norm(correction,direct)*.42f,direct);
    }
    float depth=max(8.f,u.depth);
    float span=depth-max(0.f,travel);
    float2 bias=Norm(front*.70f+direct*.30f,front);
    float force=0;
    if(!rear && span>.5f){
        force=(u.role==1?.34f:u.role==2?.58f:u.role==5?.70f:u.role==7?.84f:.44f)*saturate(span/depth);
    }
    if(!rear){
        if(dot(u.push,u.push)>.0001f) {
            move=Norm(.82f*move+.55f*u.push,move);
            bias=Norm(.78f*bias+.50f*u.push,bias);
        }
        speed*=u.contactScale; force*=max(.38f,u.contactScale);
        if(pressing) force*=1.22f;
        if(pressure) { move=Norm(move*.56f+front*.44f,front); speed*=.88f; force*=.82f; }
    }
    if(f.state==Wavering) {
        float hesitation=saturate((.54f-u.morale)/.34f);
        speed*=1.f-hesitation*.18f; force*=1.f-hesitation*.64f;
    }
    float prefer=max(.25f,min(u.preferredDistance,reach-max(.22f,reach*.08f+.02f)));
    float inRange=prefer+max(.18f,prefer*.08f),exitRange=prefer+max(.08f,prefer*.035f);
    float close=prefer*(ranged?.58f:.70f),far=prefer*(ranged?.76f:.84f);
    u.intentHold=max(0.f,u.intentHold-dt);
    if(u.intentHold<=0 || (u.intent.y!=0 && u.cooldown<=0) ||
        (u.intent.x>0?dist<=exitRange:u.intent.x<0?dist>=far:dist<close||dist>inRange)) {
        u.intent.x=dist<close?-1.f:(dist>inRange?1.f:0.f);
        u.intent.y=0;
        if(u.intent.x==0 && u.cooldown>0 && u.strafeSpeed>0 &&
            Hash01(u.id^(u.serial*0x9E3779B9u),uint(u.cooldown*17)+0x4F524249u)<=u.repositionChance*(.55f+u.skill*.45f)){
            u.intent.y=Hash01(u.id,u.serial+0x53494445u)>=.5f?1.f:-1.f;
        }
        u.intentHold=.28f+Hash01(u.id,u.serial+0x484F4C44u)*.34f;
    }
    if(f.state==Wavering && !ranged && u.morale<.35f && u.cooldown>0 && dist<=reach*1.28f) {
        u.intent.x=-1; u.intentHold=max(u.intentHold,.24f+Hash01(u.id,0x48455349u)*.30f);
    }
    if(hold && !(dist<=reach && u.cooldown<=0) && dist>reach*(rear?.68f:1.02f))
        Arrive(u,move,u.moveSpeed*speed,slotDistance);
    else if(u.intent.x<0 && (u.cooldown>0||ranged)) {u.direction=-direct; u.desiredSpeed=u.backoff;}
    else if(dist<=reach && u.cooldown<=0) return;
    else if(!rear && force>.01f && dist<=reach*1.35f && u.cooldown>0) {u.direction=bias; u.desiredSpeed=u.moveSpeed*force;}
    else if(!pressure && u.intent.y!=0 && dist<=reach*1.12f && u.cooldown>0){
        float2 vel=float2(-direct.y,direct.x)*u.intent.y*u.strafeSpeed+direct*(prefer-dist)*.35f;
        u.direction=Norm(vel,direct); u.desiredSpeed=length(vel);
    } else if(u.intent.x>0 && dist>exitRange) Arrive(u,move,u.moveSpeed*speed,dist-prefer);
}

// Castle formation orders select a route, not an unrestricted ground chase.
// A hostile below a wall archer is not a valid melee appointment upstairs.
void CastleIntent(inout LegionUnit u, SiegeOrder order) {
    u.disengage=0.f;
    u.intent=0.f;
    if((order.flags&6u)!=0u) {
        u.target=Missing;u.disengage=1.f;u.push=0.f;return;
    }
    bool ranged=(u.combatFlags&1u)!=0u;
    if(u.action==0u && order.enemyRow<actorCount) {
        Actor assigned=observed[order.enemyRow];
        if((assigned.flags&Eligible)!=0u && assigned.faction!=u.side+1u) {
            u.target=order.enemyRow;u.targetLife=assigned.generation;
        }
    }
    bool target=u.target<actorCount;
    if(target) {
        Actor other=observed[u.target];
        target=(other.flags&Eligible)!=0u && other.generation==u.targetLife &&
            other.faction!=u.side+1u && (ranged||abs(other.position.y-u.root.y)<=.95f);
    }
    bool station=(order.flags&1u)!=0u;
    if(!target) {u.target=Missing;u.refresh=0.f;}
    if(!target&&!station)return;
    float2 toGoal=order.destination.xz-u.root.xz;
    float2 toEnemy=0.f;
    if(target)toEnemy=observed[u.target].position.xz-u.root.xz;
    float dist=length(toEnemy);
    bool walk=station && length(toGoal)>((order.flags&16u)!=0u?.02f:.085f);
    bool turnToTarget=target && (!walk || dist<=u.attackRange && !ranged);
    float2 face=Norm(turnToTarget?toEnemy:toGoal,u.facing);
    float angle=atan2(face.x*u.facing.y-face.y*u.facing.x,dot(face,u.facing));
    float s,c; sincos(angle*(u.turnSpeed>0.f?1.f-exp(-u.turnSpeed*dt):1.f),s,c);
    u.facing=Norm(u.facing*c+float2(u.facing.y,-u.facing.x)*s,face);
    if(u.action!=0u)return;
    if(station) {
        if(walk) {
            Arrive(u,Norm(toGoal,u.facing),u.moveSpeed,length(toGoal));
            if(ranged||dist>u.attackRange)u.disengage=1.f;
        }
        return;
    }
    if(target && !ranged && dist>max(.45f,u.preferredDistance))
        Arrive(u,Norm(toEnemy,u.facing),u.moveSpeed,dist-max(.45f,u.preferredDistance));
}

[numthreads(64,1,1)]
void Intent(uint i:SV_DispatchThreadID){
    if(i>=unitCount)return;
    LegionUnit u=units[i];
    Actor a=observed[i];
    Decision d=decisions[i];
    u.direction=0; u.desiredSpeed=0; u.travelLimit=-1;
    u.contacts=d.contacts; u.nearby=d.awareness;
    u.push=d.push; u.contactScale=(d.flags&Steer)?d.contactScale:1.f;
    if(a.flags&Scan){
        u.target=(d.flags&Scan)?(d.target-1):Missing;
        u.targetLife=d.targetGen;
        u.refresh=u.refreshInterval*(.75f+Hash01(u.id,31)*.5f);
    }
    // Never face a revived replacement while the attack clock still belongs
    // to the previous life. Advance will cancel or recover the original move.
    if(u.actionTarget<actorCount && (u.action!=0u || u.comboRemaining>0.f)) {
        Actor bound=observed[u.actionTarget];
        u.target=(bound.flags&Eligible) && bound.generation==u.actionLife?u.actionTarget:Missing;
        u.targetLife=u.actionLife;
    }
    if(u.hp>0 && u.airRemaining<=0 && u.stun<=0 && u.landingTime<=0 && u.reviveTime<=0)
    {
        if((fieldFlags&2u)!=0u) CastleIntent(u,siegeOrders[i]);
        else SteerUnit(u,a,team[u.unitFlags>>8]);
    }
    units[i]=u;
}
