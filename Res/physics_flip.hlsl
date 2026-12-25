// AI_NAV_WATER_FLIP. A small 3-D particle-in-cell liquid near the camera,
// inside the city-wide shallow-water grid. After Chentanez, Mueller & Kim,
// "Coupling 3D Eulerian, Heightfield and Particle Methods" (SCA 2014) for
// the split, Zhu & Bridson 2005 for FLIP, and Mueller's drift correction.
//
// Unlike the paper the exchange is conservative. A 3 m column that the
// particles own ("core") keeps  depth * area + air = particles * parcel + rest
// at all times: depth is the shallow-water field, air the volume thrown
// clear of the pool, which must not press on the neighbours. Fluxes between two core
// columns are shut (Seal); those through the rim stay with the shallow
// water solver, set the side velocities of the pressure solve, and are
// settled in whole particles (Exchange, Spawn, Move).
#include "../Physics/PhysicsWaterBed.h"
cbuffer Flip:register(b0){
    uint nx,nz;int wox,woz;             // shallow grid; first column of the window
    uint across,perColumn,ping,serial;  // window side, cells per column, source ping
    float pitch,originX,originZ,baseY;
    float dx,dt,gravity,parcel;         // cell size, step, m^3 per particle
    uint hF,uF,wF,flags;                // 1 same window as last step, 2 restart, 4 show the map,
                                        // 8 no push on the sheet, 16 make room for another window,
                                        // 32 measure the layers
    uint rx,rz,rw,rh;                   // active shallow rectangle (fluxes valid)
    uint colour;float deepest;int scoutX,scoutZ; // first column of the 64 x 64 map
    float3 eye;float focal;             // camera, pixels per radian
    float2 facing;float stay,melt;      // seconds: longest wait for another window, way back
    float worth;                        // pixels a motion must reach to be kept
    float fine,wide,wideDeep;           // cells of the two windows, m; deepest water of the wide one
    float floorY;                       // the particles go no deeper than this (AI_NAV_WATER_DEEP)
    float close;uint budget;            // cell of the window for small solids; parcels this window may have
    float carry;                        // the cells have just changed: how many of the new parcels one old one is
};
StructuredBuffer<float> ground:register(t0);
StructuredBuffer<float> reference:register(t1); // the ground as built, then its paving
// AI_NAV_WATER_BODY. Solids that move: count, then 80 bytes each (GpuFlip::Body).
ByteAddressBuffer solids:register(t2);
RWByteAddressBuffer state:register(u0);
RWByteAddressBuffer grid:register(u1);
#include "physics_water_fields.hlsli"
#include "physics_water_air.hlsli"
#include "../Physics/PhysicsWaterJets.h"
static const uint BLOCK_LO=9;
static const uint QX=6,QZ=7,KF=8;
uint cells(){return nx*nz;}
uint at(int2 s){return uint(s.x)+nx*uint(s.y);}
float F(uint f,uint i){return asfloat(state.Load(4*(f*cells()+i)));}
void S(uint f,uint i,float v){state.Store(4*(f*cells()+i),asuint(v));}
float unkey(uint u){return asfloat(u^((u&0x80000000u)!=0u?0x80000000u:0xffffffffu));}
// AI_NAV_WATER_DEEP. A splash moves the upper metres of deep water, about half
// a wavelength. The particles fill only those: below `floorY` the column stays
// one slow block of the depth field and is their bed. What the shallow fluxes
// carry through that block comes in and goes out evenly over the column.
float bedOf(uint i){return max(ground[i],floorY);}
float idle(uint i){return max(0,floorY-ground[i]);}
float layer(uint i){return max(0,F(hF,i)-idle(i));}
bool hasUpper(uint i){return state.Load(4*(UPPER_FLOOR*cells()+i))!=0;}
float upperY(uint i){uint y=state.Load(4*(UPPER_FLOOR*cells()+i));return y?unkey(y):1.e6;}
bool floorSolid(uint i){return state.Load(4*(BLOCK_LO*cells()+i))==0;}
float underCeiling(uint i){
    uint raw=state.Load(4*(BLOCK_LO*cells()+i));
    return raw==0xffffffffu||!raw?1.e6:unkey(raw);
}
static const float kickScale=4096.;
#include "physics_water_drip.hlsli"
uint head(uint o){return flipBase(cells())+o;}
uint col(uint slot,uint o){return flipColumn(cells(),slot)+o;}

// The 3-D grid: 96 x 48 x 96 cells and one guard cell on every side.
static const uint GX=98,GY=50,GZ=98,GN=480200;
static const uint MX=0,AX=3,COUNTS=6,TYPE=7,RHS=8,PRES=9,FU=10,LIST=16; // FU: three (new,old) pairs
static const uint AIRY=18u,airyCells=65536u;  // behind the grid: what flies (AI_NAV_WATER_BULK)
static const uint3 strides=uint3(1,GX,GX*GY);
static const uint SOLID=1,OUTSIDE=2,AIR=3,LIQUID=4;
float3 along(uint a){return float3(a==0u,a==1u,a==2u);}
uint G(uint f,uint i){return grid.Load(4*(f*GN+i));}
void GS(uint f,uint i,uint v){grid.Store(4*(f*GN+i),v);}
uint gridAt(uint3 c){return c.x+GX*(c.y+GY*c.z);}
float2 corner(){return float2(originX,originZ)+(float2(wox,woz)-.5)*pitch;}
float3 toGrid(float3 p){float2 c=corner();return (p-float3(c.x,baseY,c.y))/dx+1;}
float3 toWorld(float3 g){float2 c=corner();return (g-1)*dx+float3(c.x,baseY,c.y);}
int2 columnAt(float2 xz){return int2(floor((xz-float2(originX,originZ))/pitch+.5));}
bool inside(int2 s){return all(s>=int2(wox,woz))&&all(s<int2(wox,woz)+int(across));}
bool core(int2 s,out uint slot){
    slot=flipSlot(s);
    return inside(s)&&state.Load(col(slot,COL_OWNER))==at(s)+1u;
}
bool inGrid(int2 s){return s.x>=0&&s.y>=0&&s.x<int(nx)&&s.y<int(nz);}
// AI_NAV_WATER_ROUGH. The 3 m terrain is as smooth as glass, and over a smooth
// bed even a dam break runs out as a smooth tongue (Lobovsky 2014). Over a
// rough one the front is white and throws water to several times the height of
// the bumps (Chanson 2004). A slope that has just come down is a heap of
// clods: bumps up to .95 m; grass up to .12 m; paving none. They only turn the
// water, the bed takes no energy out and gives none.
float lump(int2 c){return randomDrop(uint(c.x*73856093)^uint(c.y*19349663));}
float clodsAt(float2 xz,uint i){
    float fallen=smoothstep(.4,1.8,abs(ground[i]-reference[i]));
    float tall=lerp(.12*(1-saturate(BedPaving(reference[nx*nz+i]))),.95,fallen);
    [branch]if(tall<.02)return 0;
    float2 g=xz*(1./2.1);
    int2 c=int2(floor(g));float2 f=g-c;f=f*f*(3-2*f);
    float n=lerp(lerp(lump(c),lump(c+int2(1,0)),f.x),lerp(lump(c+int2(0,1)),lump(c+int2(1,1)),f.x),f.y);
    return tall*smoothstep(.35,.85,n);
}
float bedAt(float2 xz){
    float2 g=clamp((xz-float2(originX,originZ))/pitch,0,float2(nx-1.001,nz-1.001));
    uint2 c=uint2(g);float2 f=g-c;uint i=c.x+nx*c.y;
    // Same diagonal as the terrain mesh (Heightfield::Sample).
    float a=ground[i],b=ground[i+1],d=ground[i+nx],e=ground[i+nx+1];
    float at=a+(f.y>=f.x?(e-d)*f.x+(d-a)*f.y:(b-a)*f.x+(e-b)*f.y);
    return at<floorY?floorY:at+clodsAt(xz,i+(f.x>.5?1u:0u)+(f.y>.5?nx:0u));
}
// Projected masonry: whole columns, decks and the 0.75 m posts.
bool masonry(float3 p,int2 s){
    uint i=at(clamp(s,0,int2(nx-1u,nz-1u)));
    if(floorSolid(i))return p.y<upperY(i);
    if(hasUpper(i)&&p.y>underCeiling(i)&&p.y<upperY(i))return true;
    uint mask=state.Load(4*(CONTACT_MASK*cells()+i))&65535u;
    if(!mask)return false;
    uint2 q=uint2(clamp(floor(4.*((p.xz-float2(originX,originZ))/pitch-float2(s)+.5)),0,3));
    float top=f16tof32(state.Load(4*(UPPER_MASK*cells()+i))>>16u);
    return (mask&(1u<<(q.x+4u*q.y)))!=0&&p.y<=ground[i]+top;
}

// AI_NAV_WATER_BODY. The nearest moving solid: distance in metres, negative
// inside, the way out of it, and how fast its skin moves there. A body is an
// ellipsoid, a box with round edges, or a hull: an ellipsoid cut off by a deck.
// `swell`: how fast its skin moves outwards, for the gas of an explosion.
#include "physics_water_solids.hlsli"
float solidDistance(Solid b,float3 p,out float3 n){
    float3 l=turned(float4(-b.turn.xyz,b.turn.w),p-b.c);
    float d;
    [branch]if(b.kind==1u){
        float3 q=abs(l)-b.half+b.edge,o=max(q,0);
        float len=length(o),deep=max(q.x,max(q.y,q.z));
        d=len+min(deep,0)-b.edge;
        n=len>1.e-4?o/len:float3(q.x>=deep,q.y>=deep&&q.x<deep,q.z>=deep&&max(q.x,q.y)<deep);
        n*=l>=0?1:-1;
        // Broken stone is not planed. A block that comes down flat, square to the
        // cells, threw all of its splash up in four posts, one at each corner.
        float3 w=l*(4.4/max(.4,min(b.half.x,min(b.half.y,b.half.z))));
        d+=.055*min(b.half.x,min(b.half.y,b.half.z))*(sin(w.x+1.7*sin(.8*w.y+.6))*sin(w.z+1.3*sin(.7*w.x+2.1))*cos(.9*w.y+.8*w.z)-.35);
    }else{
        float3 g=l/(b.half*b.half);
        float k0=length(l/b.half),k1=max(1.e-5,length(g));
        d=k0*(k0-1)/k1;n=k0>1.e-3?g/k1:float3(0,1,0);
        if(k0<=1.e-3)d=-min(b.half.x,min(b.half.y,b.half.z));
        if(b.kind==2u&&l.y-b.edge>d){d=l.y-b.edge;n=float3(0,1,0);}
    }
    n=turned(b.turn,n);
    return d;
}
// What the spells add to the speed of a parcel in this step. The projection
// makes a ball with a surface out of what the hand gathers.
float3 fieldPush(float3 p,float3 v,bool aloft,uint id){
    float3 sum=0;
    for(uint k=0;k<fieldCount();++k){
        Push f=fieldAt(k);
        float3 d=p-f.c;
        float r=length(d);
        [branch]if(f.kind==6u){
            if(r>=f.radius)continue;
            float hold=1-smoothstep(.6*f.radius,f.radius,r);
            // Nothing keeps apart what flies outside of the grid, so each of
            // those has its own place in the ball.
            [branch]if(aloft){
                // Evenly: held in a cube and pushed onto its ball, half of them
                // were a skin around thin spray.
                float z=1-2*randomDrop(id+1u),turn=6.2831853*randomDrop(id+2u);
                float3 own=float3(sqrt(max(0,1-z*z))*float2(cos(turn),sin(turn)),z).xzy*pow(randomDrop(id),1./3.);
                d-=own*(.45*f.radius);r=length(d);
            }
            float3 want=f.drift-d*min(3,f.strength/max(r,.01))+cross(f.way,d)*min(.5,.3*f.strength/max(r,.01));
            float3 dv=want-v+float3(0,gravity*dt,0);
            sum+=dv*min(1,f.most*hold*dt/max(length(dv),1.e-6));
        }else if(f.kind==5u){
            // Drops of three millimetres; the wind only strokes a closed surface.
            float s=dot(d,f.way);
            if(s<0||s>f.most)continue;
            float3 off=d-f.way*s;
            float wide=.35*f.radius+s/7.,share=exp(-dot(off,off)/(wide*wide))*(1-.6*s/f.most);
            float3 u=f.way*(f.strength*share)-v;
            if(share>.02)sum+=u*(1-exp(-(aloft?.15:.006)*length(u)*dt));
        }else if(f.kind==2u&&r<f.radius)sum+=f.way*(f.strength*smoothstep(f.radius,0,r)*dt);
        else if(f.kind==1u&&r<f.radius)sum+=d/max(r,.01)*(f.strength*smoothstep(f.radius,0,r)*dt);
    }
    return sum;
}
// AI_NAV_WATER_BLOB. A body of water that meets something hard cannot go on and
// cannot be pressed together: it turns along the face, away from the middle,
// nearly as fast as it came, and its rim is thrown off the face (the lamella
// of a falling drop, Yarin 2006). `f.strength` is the radius of the body.
bool splay(float3 p,inout float3 v,float3 n,uint key){
    float into=-dot(v,n),had=dot(v,v);
    [branch]if(into<2.5)return false;
    [loop]for(uint k=0;k<fieldCount();++k){
        Push f=fieldAt(k);
        if(f.kind!=6u||f.most>0||f.strength<=0)continue;
        float3 d=p-f.c;
        if(dot(d,d)>2*f.strength*f.strength)continue;
        d-=n*dot(d,n);
        float r=length(d),turn=6.2831853*randomDrop(key+3u),high=randomDrop(key+7u),rim=saturate(r/f.strength);
        float3 any=float3(cos(turn),.7*sin(turn+1.3),sin(turn));any-=n*dot(any,n);
        float3 off=normalize(d*rcp(max(r,.05))+.35*any+1.e-4);
        v=.8*(v+n*into)+into*(off*(lerp(.25,.80,rim)*(.8+.4*randomDrop(key+11u)))+n*(lerp(.04,.5,high*high*high)*(.25+.75*rim)));
        v*=min(1,sqrt(.9*had/max(1.e-4,dot(v,v))));
        return true;
    }
    return false;
}
// How firmly a hand has it: what hangs still in the air lets its bubbles go.
float fieldHeld(float3 p){
    float held=0;
    for(uint k=0;k<fieldCount();++k){Push f=fieldAt(k);if(f.kind==6u)held=max(held,1-smoothstep(.6*f.radius,f.radius,length(p-f.c)));}
    return held;
}
float solidNear(float3 p,out float3 n,out float3 u,out float grip){
    float best=1.e6;
    n=float3(0,1,0);u=0;grip=0;
    uint count=solidCount();
    [loop]for(uint k=0;k<count;++k){
        Solid b=solidAt(k);
        if(b.kind>=3u)continue;              // still on its way: it only makes room; 4: a jet, no solid
        float3 to=p-b.c,way;
        float wide=max(b.half.x,max(b.half.y,b.half.z));
        if(dot(to,to)>(wide+3)*(wide+3))continue;
        float d=solidDistance(b,p,way);
        if(d<best){best=d;n=way;u=b.v+cross(b.spin,to)+b.swell*way;grip=b.grip;}
    }
    return best;
}
// AI_NAV_WATER_ROOF. A deck, an arch or a hanging block over the water is a
// solid for the particles (masonry) and a storey of its own on top. It keeps
// them out only where it hangs so low that no splash has room: less than a
// metre above the surface, .6 m once they are there. Below that the flow is
// that of a pipe, which the depth field carries with its ceiling.
bool lowRoof(uint i,bool was){
    return hasUpper(i)&&underCeiling(i)-ground[i]-F(hF,i)<(was?.6:1.);
}
// ---- One thread, 144 columns: which of them belong to the particles.
bool eligible(int2 s,bool was){
    if(s.x<1||s.y<1||s.x+1>=int(nx)||s.y+1>=int(nz))return false;
    uint i=at(s);
    if(floorSolid(i)||lowRoof(i,was))return false;
    float h=layer(i),g=bedOf(i);
    if(idle(i)>0&&h<(was?.5:1.)*dx*2)return false;
    return h<deepest*(was?1.35:1.)&&g>=baseY+dx&&g+h<baseY+48*dx-1.2;
}
int2 ownerCell(uint owner){return int2((owner-1u)%nx,(owner-1u)/nx);}
void settle(uint slot){
    int fly=int(state.Load(col(slot,COL_FLY)));
    uint last=state.Load(col(slot,COL_LAST));
    if(last&&fly>0)S(hF,last-1u,F(hF,last-1u)+fly*parcel/(pitch*pitch));
    state.Store2(col(slot,COL_LAST),0);
}
// What is still in the air stays there: Move lets that many parcels fly on.
// Commit settles the rest.
void release(uint slot,uint owner){
    settle(slot);
    float up=max(0,asfloat(state.Load(col(slot,COL_AIR))));
    uint fly=uint(up/parcel);
    float h=F(hF,owner-1u)+(asfloat(state.Load(col(slot,COL_AIR)))-fly*parcel)/(pitch*pitch);
    // It gave more to the ones beside it than it had: they have it now, so they
    // stand in for it. Written off, each such column made water out of nothing.
    if(h<0){
        int2 s=ownerCell(owner);
        [loop]for(uint k=0;k<9u&&h<0;++k){
            int2 n=s+int2(int(k%3u)-1,int(k/3u)-1);
            if(k==4u||!inGrid(n)||floorSolid(at(n)))continue;
            float take=min(-h,.5*F(hF,at(n)));
            if(take<=0)continue;
            uint beside=flipSlot(n);
            if(state.Load(col(beside,COL_OWNER))==at(n)+1u)
                state.Store(col(beside,COL_AIR),asuint(asfloat(state.Load(col(beside,COL_AIR)))-take*pitch*pitch));
            else S(hF,at(n),F(hF,at(n))-take);
            h+=take;
        }
    }
    if(h<0)state.Store(head(FLIP_LOST),asuint(asfloat(state.Load(head(FLIP_LOST)))-h*pitch*pitch));
    S(hF,owner-1u,max(0,h));
    state.Store2(col(slot,COL_LAST),uint2(owner,fly));
    state.Store(col(slot,COL_AIR),0);
    state.Store(col(slot,COL_SHOWN),0);
    state.Store(col(slot,COL_OWNER),0);
}
// AI_NAV_WATER_COLUMNS. Select, Exchange and Commit: one group, a thread for
// every column. What each can read and work out alone it does alone; only what
// has an order (the budget, prefix sums, water a column owes the ones beside
// it) is left to the first thread, and that reads groupshared memory. One
// thread for all of it waited for memory 144 times over: .4 ms of every frame.
groupshared uint colOwner[flipSlots],colWish[flipSlots],colNeed[flipSlots],colAct[flipSlots];
groupshared uint colLinger[2];
[numthreads(flipSlots,1,1)]
void Select(uint lane:SV_GroupIndex){
    uint k,slot=lane;
    if(!lane){colLinger[0]=colLinger[1]=0;}
    if(flags&2u){
        // What still flies goes on into the new window (Move).
        [loop]for(uint o=4u*lane;o<flipHeader;o+=4u*flipSlots)
            if(!(carry>0&&(o==FLIP_COUNT+4u*ping||(o>=FLIP_MOVE+12u*ping&&o<FLIP_MOVE+12u*ping+12u))))state.Store(head(o),0);
        state.Store(col(lane,COL_OWNER),0);
    }
    AllMemoryBarrierWithGroupSync();
    // Columns behind the moving window go first; their slots are reused.
    uint owner=state.Load(col(lane,COL_OWNER));
    colOwner[lane]=owner;
    colAct[lane]=owner&&!inside(ownerCell(owner))?1u:0u;
    GroupMemoryBarrierWithGroupSync();
    if(!lane)[loop]for(k=0;k<flipSlots;++k)if(colAct[k]){release(k,colOwner[k]);colOwner[k]=0;}
    AllMemoryBarrierWithGroupSync();
    // The causes first, then their margins, as far as the pool of particles
    // reaches. A column outside any margin stays for as long as its water can
    // still throw itself up by a few pixels of the screen (Commit), and half
    // a second more. Then the sheet of the depth
    // field comes up under it, the particles fade within `melt` seconds, and
    // only after that the column goes back. A new cause turns this round.
    // Nothing here is worth it any more.
    uint idle=state.Load(head(FLIP_SCOUT+4u))?0u:state.Load(head(FLIP_IDLE))+1u;
    AllMemoryBarrierWithGroupSync();
    if(!lane)state.Store(head(FLIP_IDLE),idle);
    int2 s=int2(wox,woz)+int2(lane%across,lane/across);
    bool within=lane<across*across,was=false;
    uint mine=0,ring=15u;
    [branch]if(within){
        mine=flipSlot(s);
        was=colOwner[mine]!=0;
        uint a=flipMap(cells(),s);
        ring=state.Load(a)==at(s)+1u&&idle*dt<.25?(state.Load(a+4u)>>4u)&15u:15u;
        [branch]if(was){
            const uint leaving=0x40000000u;
            uint orphan=state.Load(col(mine,COL_ORPHAN));
            bool yield=(flags&16u)!=0;
            if(ring<=3u&&!yield)orphan=0;
            else if(orphan<leaving){
                ++orphan;
                bool calm=state.Load(col(mine,COL_CALM))*dt>=.5;
                // Two columns before the end of a window that moves on: go
                // over to the sheet in time instead of all at once.
                int2 q=s-int2(wox,woz);
                if(across>4u&&min(min(q.x,q.y),int(across)-1-max(q.x,q.y))<2)calm=true;
                if(calm||orphan*dt>=(yield?stay:12.))orphan=leaving;
            }
            state.Store(col(mine,COL_ORPHAN),orphan);
            // A film thinner than a cell is no body of particles, only loose
            // beads: there the sheet of the depth field is drawn, and of the
            // particles what flies above it. The toe of a head is thin too,
            // but it has deep water behind it.
            float shown=asfloat(state.Load(col(mine,COL_SHOWN))),film=layer(at(s)),behind=0;
            [unroll]for(uint e=0;e<4u;++e){
                int2 to=clamp(s+(e<2u?int2(e?1:-1,0):int2(0,e>2u?1:-1)),0,int2(nx-1u,nz-1u));
                if(!floorSolid(at(to))&&ground[at(to)]<ground[at(s)]+.6)behind=max(behind,layer(at(to)));
            }
            float full=film<.004?shown:smoothstep(.6,1.3,max(film,.5*behind)/dx);
            shown=orphan>=leaving?saturate(shown-dt/melt):shown<full?min(full,shown+dt/.15):max(full,shown-dt/.8);
            state.Store(col(mine,COL_SHOWN),asuint(shown));
            if(orphan>0)InterlockedAdd(colLinger[orphan>=leaving?1:0],1u);
            if(orphan>=leaving&&shown<=0)ring=15u;
            else if(ring>3u)ring=3u;
        }else if(flags&16u)ring=15u;
        bool open=false;
        uint need=0;
        [branch]if(ring<4u)open=eligible(s,was);
        [branch]if(open){
            float volume=layer(at(s))*pitch*pitch+(was?asfloat(state.Load(col(mine,COL_AIR))):0);
            need=uint(max(0,volume)/parcel);
        }
        colWish[lane]=min(ring,4u)|(open?8u:0u);
        colNeed[lane]=need;
    }
    AllMemoryBarrierWithGroupSync();
    if(!lane){
        uint live=0;
        [loop]for(uint turn=0;turn<5u;++turn)
        [loop]for(k=0;k<across*across;++k){
            uint wish=colWish[k];
            if((wish&7u)!=turn)continue;
            slot=flipSlot(int2(wox,woz)+int2(k%across,k/across));
            uint had=colOwner[slot];
            bool open=(wish&8u)!=0&&live+colNeed[k]<=(had?budget/32u*31u:budget/32u*28u);
            if(open)live+=colNeed[k];
            else if(had)release(slot,had);
            colAct[k]=open?1u:0u;
        }
    }
    AllMemoryBarrierWithGroupSync();
    [branch]if(within&&colAct[lane]){
        [branch]if(was)state.Store(col(mine,COL_AGE),asuint(min(60,asfloat(state.Load(col(mine,COL_AGE)))+dt)));
        else{
            state.Store(col(mine,COL_AGE),0);
            state.Store(col(mine,COL_OWNER),at(s)+1u);
            state.Store(col(mine,COL_COUNT),0);
            state.Store(col(mine,COL_AIR),0);
            state.Store(col(mine,COL_CALM),0);
            state.Store(col(mine,COL_ORPHAN),0);
            state.Store(col(mine,COL_PUSH),0);
            state.Store(col(mine,COL_SHOWN),0);
            state.Store(col(mine,COL_SHARE),0);
        }
    }
    if(lane)return;
    // 1 the borders, 2 the base; upper half: where in the tick of the ages (tornFor).
    state.Store(head(FLIP_SHOW),(((flags>>2u)&1u)+((flags>>7u)&1u))|(uint(frac(serial*dt*24)*65535)<<16u));
    state.Store2(head(FLIP_LINGER),uint2(colLinger[0],colLinger[1]));
    state.Store4(head(FLIP_WINDOW),uint4(asuint(wox),asuint(woz),across,asuint(baseY)));
    state.Store(head(FLIP_WINDOW+16u),asuint(dx));
}
// Two core columns exchange particles, never a shallow-water flux.
[numthreads(flipSlots,1,1)]
void Seal(uint3 id:SV_DispatchThreadID){
    uint owner=state.Load(col(id.x,COL_OWNER)),other;
    if(!owner)return;
    int2 s=ownerCell(owner);uint i=owner-1u;
    // The stream on a deck above goes on as before.
    if(core(s+int2(1,0),other)){S(QX,i,0);if(!hasUpper(i)&&!hasUpper(i+1u))S(OVER_X,i,0);}
    if(core(s+int2(0,1),other)){S(QZ,i,0);if(!hasUpper(i)&&!hasUpper(i+nx))S(OVER_Z,i,0);}
    // AI_NAV_WATER_HANDOVER. A particle must not begin on a line. As in a
    // relaxation zone (Jacobsen 2012) the water changes hands over a
    // distance: at the rim it moves as the depth field says, at the cause
    // as the particles do. `steps` columns lie between here and the nearest
    // open water of the depth field, `ring` between here and the cause; the
    // share is steps/(steps+ring), 1 at the cause itself. Dry ground and
    // walls are no rim. The same number blends the picture.
    uint steps=4u,a=flipMap(cells(),s),ring=15u;
    [loop]for(int k=0;k<49;++k){
        int2 o=int2(k%7,k/7)-3,q=s+o;
        uint r=uint(max(abs(o.x),abs(o.y)));
        uint j=at(clamp(q,0,int2(nx-1u,nz-1u))); // || evaluates both sides
        if(!r||r>=steps||core(q,other)||floorSolid(j)||F(hF,j)<.05)continue;
        steps=r;
    }
    if(state.Load(a)==i+1u)ring=(state.Load(a+4u)>>4u)&15u;
    if(ring>3u)ring=1u;                 // calm water that waits to go back
    // The window of the finest cells has one column of border. There the water
    // must stay its own, or the waves of a ball would end at three metres.
    float share=float(steps)/(float(steps)+(dx<.99*fine?.35:1.)*float(ring)),old=asfloat(state.Load(col(id.x,COL_SHARE)));
    state.Store(col(id.x,COL_SHARE),asuint(old+(share-old)*min(1,4*dt)));
}
// The share between the column centres; zero in the depth field.
float shareAt(float2 xz){
    float2 g=clamp((xz-float2(originX,originZ))/pitch,0,float2(nx-1.001,nz-1.001));
    int2 c=int2(floor(g));float2 f=g-c;
    uint slot;
    float own=core(int2(floor(g+.5)),slot)?asfloat(state.Load(col(slot,COL_SHARE))):0,sum=0;
    [unroll]for(uint k=0;k<4u;++k){
        int2 o=int2(k&1u,k>>1u),q=c+o;
        float one=own;
        if(core(q,slot))one=asfloat(state.Load(col(slot,COL_SHARE)));
        else if(!floorSolid(at(q))&&F(hF,at(q))>=.05)one=0;
        sum+=one*(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y);
    }
    return sum;
}
// Velocity with which the shallow water crosses the face between column
// `a` and its neighbour `b` = a + (1,0) or (0,1). Positive along the axis.
float rimVelocity(int2 a,int2 b,bool alongX){
    if(!inGrid(a)||!inGrid(b))return 0;
    if(a.x<int(rx)||a.y<int(rz)||b.x>=int(rx+rw)||b.y>=int(rz+rh))return 0;
    uint i=at(a),j=at(b);
    float q=F(alongX?QX:QZ,i);
    uint k=state.Load(4*(KF*cells()+(q>0?i:j)));
    q*=float(k&65535u)*(1./65535.);
    float section=max(ground[i]+F(hF,i),ground[j]+F(hF,j))-max(ground[i],ground[j]);
    return clamp(q/max(.08,section),-14,14);
}
// Shallow-water inflow through the four sides of a column, in m/s.
float4 inflowAt(int2 s,uint sides){
    float4 q=0;
    if(sides&1u)q.x=max(0,-rimVelocity(s,s+int2(1,0),true));
    if(sides&2u)q.y=max(0,rimVelocity(s-int2(1,0),s,true));
    if(sides&4u)q.z=max(0,-rimVelocity(s,s+int2(0,1),false));
    if(sides&8u)q.w=max(0,rimVelocity(s-int2(0,1),s,false));
    return q;
}
float sectionAt(int2 a,int2 b){
    uint i=at(a),j=at(b);
    return max(.08,max(ground[i]+F(hF,i),ground[j]+F(hF,j))-max(bedOf(i),bedOf(j)));
}
// ---- Settle the depth field with the particles, in whole particles.
[numthreads(flipSlots,1,1)]
void Exchange(uint slot:SV_GroupIndex){
    uint room=flipCapacity-min(flipCapacity,state.Load(head(FLIP_COUNT+4u*ping)));
    uint owner=state.Load(col(slot,COL_OWNER)),spawn=0,gate=0,skim=0,inflow=0,rain=0;
    float rest=0;
    if(owner){
        int2 s=ownerCell(owner);
        uint count=state.Load(col(slot,COL_COUNT)),other,sides=0;
        float volume=layer(owner-1u)*pitch*pitch+asfloat(state.Load(col(slot,COL_AIR)));
        rest=volume-count*parcel;
        if(rest>=2*parcel)spawn=min(uint(rest/parcel),room);
        // Of these, what has just come down through the air.
        uint fell=flipRain(cells(),s);
        rain=min(spawn,uint(state.Load(fell)*(fallUnit/parcel)+.5));
        state.Store(fell+24u,rain);
        // The rim passes a little more than the flux has taken: the depth
        // field owns that surplus and pays it out over the next steps.
        uint slack=16u+count/24u;
        if(rest<parcel*slack)gate=uint(max(0,float(slack)-rest/parcel));
        if(!core(s+int2(1,0),other))sides|=1u;
        if(!core(s-int2(1,0),other))sides|=2u;
        if(!core(s+int2(0,1),other))sides|=4u;
        if(!core(s-int2(0,1),other))sides|=8u;
        // Water the shallow flux took out leaves with the particles that
        // cross the rim (gate). Only a backlog is skimmed off inside.
        if(gate>3u*slack){skim=gate-3u*slack;gate=3u*slack;}
        if(spawn&&sides){
            float4 q=inflowAt(s,sides);
            float area=q.x*sectionAt(s,s+int2(1,0))+q.y*sectionAt(s-int2(1,0),s)
                      +q.z*sectionAt(s,s+int2(0,1))+q.w*sectionAt(s-int2(0,1),s);
            inflow=min(spawn-rain,uint(area*pitch*dt/parcel+.999));
            if(spawn-rain-inflow<2u*slack)spawn=inflow+rain;
        }
        // Many at once: a column taken over, or a breach. Fill it evenly.
        bool fill=spawn-rain>32u&&(spawn-rain)*3u>count;
        state.Store(col(slot,COL_SIDES),sides|(skim>24u+count/8u?16u:0u)|(fill?32u:0u));
        state.Store(col(slot,COL_FILL),asuint(ground[owner-1u]+F(hF,owner-1u)));
    }
    colNeed[slot]=spawn;
    AllMemoryBarrierWithGroupSync();
    uint total=0;
    if(!slot){
        [loop]for(uint k=0;k<flipSlots;++k){
            colWish[k]=total;                    // where the parcels of this one begin
            total+=min(colNeed[k],room-min(room,total));
        }
    }
    GroupMemoryBarrierWithGroupSync();
    uint before=colWish[slot];
    spawn=min(spawn,room-min(room,before));
    rain=min(rain,spawn);inflow=min(inflow,spawn-rain);
    state.Store4(col(slot,COL_NEXT),uint4(0,0,gate,skim));
    state.Store4(col(slot,COL_SPAWN),uint4(spawn,before,asuint(rest),0));
    state.Store(col(slot,COL_MZ),0);
    state.Store4(col(slot,COL_SILT),uint4(0,inflow,0,0));
    state.Store2(col(slot,COL_FOAM),0);
    state.Store3(col(slot,COL_LOWN),0);
    if(slot)return;
    state.Store3(head(FLIP_SPAWN),uint3((total+63u)/64u,1,1));
    state.Store(head(FLIP_SPAWNS),total);
    state.Store3(head(FLIP_MOVE+12u*(ping^1u)),uint3(0,1,1));
    state.Store(head(FLIP_COUNT+4u*(ping^1u)),0);
    state.Store3(head(FLIP_RELAX),uint3(0,1,1));
    state.Store3(head(FLIP_RELAX+12u),uint3(0,1,1));
    state.Store2(head(FLIP_LISTS),uint2(0,0));
    state.Store2(head(FLIP_SCOUT),uint2(0,0));
    state.Store4(head(FLIP_CAUSES),0);
    state.Store4(head(FLIP_RIM),0);
    state.Store(head(FLIP_LOFT),0);
    // How many wanted to be in the list the last time decides who may now.
    float keep=asfloat(state.Load(head(FLIP_KEEP))),wanted=state.Load(loftArgs(cells())+4u)/(keep>0?keep:1);
    state.Store(head(FLIP_KEEP),asuint(clamp(.92*loftCapacity/max(1,wanted),1./60.,1.)));
    state.Store4(loftArgs(cells()),uint4(6u,0,0,0));               // DropTornVS, MistTornVS
    state.Store2(head(FLIP_PUSH),0);
    state.Store4(head(FLIP_WANTED),0);
}
[numthreads(256,1,1)]
void ClearGrid(uint3 id:SV_DispatchThreadID){
    // Momenta, weights and counts (fields 0..6).
    if(id.x*4u<7u*GN)grid.Store4(16u*id.x,0);
    if(id.x*4u<airyCells)grid.Store4(4u*AIRY*GN+16u*id.x,0);
}

// ---- Particles to grid, fixed point. The kernel is the trilinear hat.
static const float unit=8192.;
void scatter(float3 p,float3 v){
    float3 g=toGrid(p);
    if(g.y>=48.9)return;                      // above the grid: ballistic
    g=clamp(g,1.001,float3(96.99,48.9,96.99));
    grid.InterlockedAdd(4*(COUNTS*GN+gridAt(uint3(g))),1u);
    [loop]for(uint axis=0;axis<3;++axis){
        float3 q=g-.5+.5*along(axis);
        uint3 c=uint3(q);float3 f=q-c;
        uint i=gridAt(c);
        [loop]for(uint k=0;k<8;++k){
            uint3 o=uint3(k&1u,(k>>1u)&1u,k>>2u);
            float w=(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y)*(o.z?f.z:1-f.z);
            uint a=i+dot(o,strides);
            grid.InterlockedAdd(4*((MX+axis)*GN+a),int(round(w*v[axis]*unit)));
            grid.InterlockedAdd(4*((AX+axis)*GN+a),uint(round(w*unit)));
        }
    }
}
// How muddy the water of a column is, for one of its parcels (loftMud).
uint mudOf(uint i,uint lot){
    return uint(7*smoothstep(.000041,.00095,F(SILT+hF,i)/max(.03,F(hF,i)))+randomDrop(lot));
}
bool store(float3 p,float3 v,uint seed,float foam){
    uint k,old,to=ping^1u;
    state.InterlockedAdd(head(FLIP_COUNT+4u*to),1u,k);
    if(k>=flipCapacity){state.InterlockedAdd(head(FLIP_FULL),1u);return false;}
    if((k&63u)==0u)state.InterlockedAdd(head(FLIP_MOVE+12u*to),1u);
    state.Store4(flipParticle(cells(),to,k),uint4(asuint(p),seed));
    state.Store4(flipParticle(cells(),to,k)+16u,uint4(asuint(v),asuint(foam)));
    return true;
}
// AI_NAV_WATER_BULK. All water, in the grid and flying, is counted in cells
// twice as wide as those of the solver, only to know how much of it is
// together (Blend). It flies far beyond the grid, so the cells are hashed. Two
// that share an entry are taken for denser than they are; one in ten do when
// 7000 are full.
uint airyAt(int3 c){
    return 4u*(AIRY*GN+(randomBits(uint(c.x*73856093)^uint(c.y*19349663)^uint(c.z*83492791))&(airyCells-1u)));
}
void airborne(float3 p){grid.InterlockedAdd(airyAt(int3(floor(p/(2*dx)))),1u);}
// How many parcels a cell of the solver would hold here; 8 is solid water.
float airyCrowd(float3 p){
    float3 q=p/(2*dx)-.5;
    int3 c=int3(floor(q));float3 f=q-c;
    float sum=0;
    [unroll]for(uint k=0;k<8;++k){
        int3 o=int3(k&1u,(k>>1u)&1u,k>>2u);
        sum+=(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y)*(o.z?f.z:1-f.z)*float(grid.Load(airyAt(c+o)));
    }
    return sum*(1./8.);
}
// Whether a parcel is in a thick stream. The air tears it from its skin
// inwards: the crown of a splash, a foot or two thick, comes apart as a whole,
// a fall of five metres stays water inside and frays at its rim. So what is
// here is held against the mean of the 3 m around. Not against full water: a
// stream is drawn out as it falls, and stays one. But a fifth of the space has
// to be water at least, and it counts in full from two fifths: evenly spread
// spray is no stream, and showed as beads of glass.
float bulkOf(float3 p,float crowd){
    float sum=0;
    [unroll]for(uint k=0;k<8;++k){
        float3 o=float3(k&1u,(k>>1u)&1u,k>>2u)*2-1;
        sum+=float(grid.Load(airyAt(int3(floor(p/(2*dx)+o*.9)))));
    }
    float mean=sum*(1./64.);
    return smoothstep(.4,.7,mean/max(crowd,.5))*smoothstep(1.6,3.2,mean)*smoothstep(.8,2.,crowd);
}
// AI_NAV_WATER_SLOPE. The top of the water under a point, between the columns
// around it. A column is 3 m wide and has one level; on a steep bank its water
// stands metres over that on the one side and under it on the other. Held
// against the one number half of a stream that runs down a slope was in the
// air: it was white with drops in squares, and every parcel that crossed the
// rim downhill flew. Dry ground beside it is a bank and not the water's top.
// And how far off it something is, is measured square to it: what slides down
// a cliff is a metre over a point below it, and a hand's breadth off the rock.
float waterOver(float3 p,uint own,out float steep){
    float2 g=clamp((p.xz-float2(originX,originZ))/pitch,0,float2(nx-1.001,nz-1.001));
    uint2 c=uint2(g);float2 f=g-c,tilt=0,lean=0;
    float base=ground[own]+F(hF,own),sum=0,deep=max(.1,F(hF,own));
    [unroll]for(uint k=0;k<4;++k){
        uint i=c.x+(k&1u)+nx*(c.y+(k>>1u));
        float h=F(hF,i),level=ground[i]+h;
        deep=max(deep,h);
        if(h<.05||floorSolid(i))level=min(level,base);
        sum+=((k&1u)?f.x:1-f.x)*((k>>1u)?f.y:1-f.y)*level;
        float bank=floorSolid(i)?ground[own]:ground[i]; // the ground, not the water: a crater has steep sides too
        tilt+=float2((k&1u)?bank:-bank,(k>>1u)?bank:-bank);
        lean+=float2((k&1u)?level:-level,(k>>1u)?level:-level);
    }
    // It runs down the bank if its surface leans as the bank does and it is not
    // much deeper than the bank drops here, on any side: a crater is dry inside. A pool over a sloping bed does not:
    // there its own level counts. What a body lifts lies on the body and has not
    // left the water, though the columns around it stand lower.
    float drop=dot(tilt,tilt),runs=smoothstep(.2,.6,dot(lean,tilt)/max(1.e-3,drop))*smoothstep(.4,.8,.5*sqrt(drop)/deep);
    float across=lerp(1,1/sqrt(1+drop/(4*pitch*pitch)),runs);
    steep=1-across;
    return (p.y-lerp(base,sum,smoothstep(.01,.06,steep)))*across;
}
float waterOver(float3 p,uint own){float steep;return waterOver(p,own,steep);}
void tally(uint slot,float3 p,float3 v,float foam,bool top){
    state.InterlockedAdd(col(slot,COL_NEXT),1u);
    [branch]if(flags&32u){                    // measured only: the eddy behind a bank
        uint i=state.Load(col(slot,COL_OWNER))-1u;
        if(p.y-bedAt(p.xz)<layer(i)/3){
            state.InterlockedAdd(col(slot,COL_LOWN),1u);
            state.InterlockedAdd(col(slot,COL_LOWX),int(v.x*1024));
            state.InterlockedAdd(col(slot,COL_LOWZ),int(v.z*1024));
        }
    }
    state.InterlockedAdd(col(slot,COL_VY),int(v.y*1024));
    state.InterlockedAdd(col(slot,COL_VV),int(min(v.y*v.y,900.)*64));
    [branch]if(top){
        state.InterlockedAdd(col(slot,COL_FOAM),int(foam*1024));
        state.InterlockedAdd(col(slot,COL_TOPS),1u);
    }
    state.InterlockedAdd(col(slot,COL_MX),int(v.x*1024));
    state.InterlockedAdd(col(slot,COL_MZ),int(v.z*1024));
}
// AI_NAV_WATER_THROWN. Water that leaves the window through the air stays
// what it is. It comes down in a shallow-water column and brings its litres
// and its momentum along (Chentanez & Mueller 2010, eq. 18): along the
// surface as it flew, and outwards from the point of impact like the free
// falls of the depth field (PhysicsWaterJets.h). One parcel in many goes to
// each side, so the shares are right on average.
bool wetAt(int2 s,bool roof,float level){
    if(!inGrid(s))return false;
    uint i=at(s),slot;
    if((!roof&&core(s,slot))||hasUpper(i)!=roof||(!roof&&floorSolid(i)))return false;
    float h=F(roof?OVER+hF:hF,i);
    return h>.015&&abs((roof?upperY(i):ground[i])+h-level)<1.;
}
void land(int2 s,bool roof,float3 p,float3 v,uint key){
    s=clamp(s,int2(rx,rz)+1,int2(rx+rw,rz+rh)-2);
    s=clamp(s,int2(scoutX,scoutZ),int2(scoutX,scoutZ)+63);
    float down=max(0,-v.y),pick=randomDrop(key);
    uint i=at(s);
    float h=F(roof?OVER+hF:hF,i),level=(roof?upperY(i):ground[i])+h;
    int2 to=s;
    if(h>.015&&pick>.428){
        uint k=min(3u,uint((pick-.428)/.143));
        int2 d=k==0u?int2(1,0):k==1u?int2(-1,0):k==2u?int2(0,1):int2(0,-1);
        if(wetAt(s+d,roof,level)){to=s+d;v.xz+=ImpactSpeed(down)*float2(d);}
    }
    uint a=flipLand(cells(),to,roof);
    state.InterlockedAdd(a,1u);
    state.InterlockedAdd(a+4u,int(v.x*1024));
    state.InterlockedAdd(a+8u,int(v.z*1024));
    state.InterlockedAdd(a+12u,uint(min(down*down,900.)*16));
    state.InterlockedAdd(head(FLIP_LANDED),1u);
    // Rings from one parcel in sixteen: under a dense shower the rings of all
    // of them would only add up to grid noise.
    if(!roof&&h>.02&&down>.3&&(key&15u)==0u)nearSplash(p.xz,parcel,down);
    if(!roof&&h>.02)whitenBase(p.xz,.7*dx,airTaken(stirOf(unpackValues(state.Load(stirAt(cells(),at(to)))).x)));
}
// A parcel that hits water hard sends a smaller, slower one on. Each time
// it keeps a tenth of its height or less, and Russian roulette ends the
// chain: the chance falls with the height the next one can reach on the
// screen. No water is lost by that. What stops is absorbed where it is, and
// what goes on leaves the difference of its momentum in the surface.
bool rebound(int2 s,bool roof,float3 p,inout float3 v,uint key){
    float down=-v.y;
    uint i=at(s);
    if(down<1.2||F(roof?OVER+hF:hF,i)<.03)return false;
    if(any(s<int2(scoutX,scoutZ))||any(s>int2(scoutX,scoutZ)+63))return false;
    float up=down*(.18+.24*randomDrop(key+11u));
    float pixels=up*up/(2*gravity)*focal/max(2.,distance(p,eye));
    // A drop by itself is swallowed and leaves a ring. Only where water comes
    // down in mass is some of it thrown up again: a fifth of it, with a tenth of
    // the speed squared, so of the energy one part in fifty (AI_NAV_WATER_ENERGY).
    float mass=airTaken(stirOf(unpackValues(state.Load(stirAt(cells(),i)))[roof?1:0]));
    if(randomDrop(key+12u)>=.2*mass*saturate(pixels/(3*worth)))return false;
    float3 next;
    float2 ray;
    sincos(6.2831853*randomDrop(key+13u),ray.x,ray.y);
    next.xz=.5*v.xz+ray*down*(.08+.22*randomDrop(key+14u));
    next.y=up;
    uint a=flipLand(cells(),s,roof);
    state.InterlockedAdd(a+4u,int((v.x-next.x)*1024));
    state.InterlockedAdd(a+8u,int((v.z-next.z)*1024));
    if(!roof&&(key&15u)==0u)nearSplash(p.xz,parcel,down);
    v=next;
    return true;
}
void die(uint slot){
    state.InterlockedAdd(col(slot,COL_EXIT),1u);
    state.InterlockedAdd(head(FLIP_EXITS),1u);
}
static const float siltUnits=65536.;       // per parcel of pure sediment
[numthreads(64,1,1)]
void Move(uint3 id:SV_DispatchThreadID){
    if(id.x>=min(flipCapacity,state.Load(head(FLIP_COUNT+4u*ping))))return;
    uint a=flipParticle(cells(),ping,id.x);
    uint4 raw=state.Load4(a);
    float3 p=asfloat(raw.xyz),v=asfloat(state.Load3(a+16u));
    float foam=asfloat(state.Load(a+28u));
    uint seed=raw.w&0x7effffffu;
    int2 s=columnAt(p.xz);
    uint slot;
    // AI_NAV_WATER_THROWN. Another size of cell means another size of parcel.
    // Every one in the air becomes as many of the new ones as it holds: some
    // are left out by lot, or it comes apart. All of them were brought down at
    // once before, and the crown of a splash was gone from one picture to the next.
    [branch]if(carry>0){
        if(!(raw.w&flipAloft))return;
        uint lot=randomBits(raw.w^(serial*2654435761u)^(id.x*977u)),many=uint(carry+randomDrop(lot));
        if(!many)return;
        [loop]for(uint more=1;more<many;++more){
            uint own=randomBits(lot+more*7919u);
            float3 away=float3(randomDrop(own),randomDrop(own+1u),randomDrop(own+2u))-.5;
            if(store(p+away*dx*pow(carry,1./3.),v,(raw.w&0x7eff0000u)|flipAloft|(raw.w&0xff00u)|(own&255u),foam))state.InterlockedAdd(head(FLIP_LOFT),1u);
        }
    }
    bool home=core(s,slot),aloft=!home;
    // A column given back: the depth field already has this water, but for
    // the parcels still in the air.
    if(!home&&!(raw.w&flipAloft)){
        if(state.Load(col(slot,COL_LAST))!=at(s)+1u||waterOver(p,at(s))<dx)return;
        int fly;
        state.InterlockedAdd(col(slot,COL_FLY),-1,fly);
        if(fly<=0)return;
    }
    if(home&&int(state.Load(col(slot,COL_SKIM)))>0){
        uint sides=state.Load(col(slot,COL_SIDES));
        float2 l=(p.xz-float2(originX,originZ))/pitch-float2(s)+.5;
        float edge=1;
        if(sides&1u)edge=min(edge,1-l.x);
        if(sides&2u)edge=min(edge,l.x);
        if(sides&4u)edge=min(edge,1-l.y);
        if(sides&8u)edge=min(edge,l.y);
        [branch]if((sides&16u)||!(sides&15u)||edge<.25){
            int left;
            state.InterlockedAdd(col(slot,COL_SKIM),-1,left);
            if(left>0){die(slot);return;}
        }
    }
    // AI_NAV_WATER_BLOB: what is taken out of the air is ice from now on.
    [branch]if(aloft&&solids.Load(12)){
        [loop]for(uint take=0;take<solids.Load(12);++take){
            float4 ball=asfloat(solids.Load4(1152u+16u*take));
            float3 far=p-ball.xyz;
            if(dot(far,far)<ball.w*ball.w)return;
        }
    }
    v.y-=gravity*dt;
    [branch]if(fieldCount()){v+=fieldPush(p,v,aloft,raw.w&0xffffu);foam*=exp(-3.*dt*fieldHeld(p));}
    // AI_NAV_WATER_JET (GpuFlip::Cavity): the walls of a cavity have met.
    [branch]if(!aloft)for(uint jet=0;jet<solidCount();++jet){
        Solid b=solidAt(jet);
        if(b.kind!=4u)continue;
        float2 off=p.xz-b.c.xz;
        float r2=dot(off,off)/(1.6*b.half.x*b.half.x),deep=b.c.y-p.y;
        // Not one smooth finger: a few spires side by side, as on any photograph.
        float2 spire=off*(4.2/b.half.x)+b.c.xz;
        float reachUp=1+.30*sin(spire.x+1.3*sin(.7*spire.y))*sin(spire.y*1.1+.9*sin(.6*spire.x));
        // What goes up in the middle comes in from around it, by continuity
        // through a ring as high as the column is wide. With the push alone the
        // jet was tall in one run and a stump in the next, after how much water
        // happened to stand there.
        [branch]if(r2>=1&&r2<5.3&&deep>0){
            float ring=sqrt(r2),want=.20*b.v.y/ring*smoothstep(3.2,2.,deep/b.half.x)*smoothstep(2.3,1.8,ring);
            float2 inward=-off*rcp(max(.01,length(off)));
            float now=dot(v.xz,inward);
            if(now<want)v.xz+=inward*((want-now)*(1-exp(-7*dt)));
        }
        if(r2>=1||deep>2.6*b.half.x)continue;
        // How deep it is around the cavity; in it there is nothing left.
        float pool=0;
        [unroll]for(uint q4=0;q4<4u;++q4){
            int2 c4=columnAt(b.c.xz+2.2*b.half.y*(q4<2u?float2(q4?1:-1,0):float2(0,q4==2u?1:-1)));
            pool+=inGrid(c4)?.25*F(hF,at(c4)):0;
        }
        float core4=(1-r2)*smoothstep(2.6,1.2,deep/b.half.x),up=b.v.y*reachUp*sqrt(saturate(pool/(1.5*b.half.y)))*core4;
        // Above the water it only flies.
        up*=smoothstep(-1.2,-.4,deep/b.half.x);
        // The walls that met were full of air: all of the column is white, also
        // what is ahead of the push.
        foam=max(foam,saturate(4*core4));
        if(v.y<up){
            v.y=lerp(v.y,up,1-exp(-14*dt));
            // The walls come in from all sides: it stays one column.
            v.xz=lerp(v.xz,off*(-.3*up/(1.6*b.half.x)),1-exp(-7*dt));
        }
    }
    // Air holds back the drops that left the grid. The faster water flies, the
    // finer it is torn (drop size as 1/v^2), so the drag grows as v^4: .15 g at
    // 10 m/s, which leaves a slam its way back, and g at 16 m/s. Without it a
    // jet of 30 m/s would rain for six seconds.
    float torn=aloft?float((raw.w>>16u)&255u)/255.:0;
    float fast=dot(v,v)/(16.*16.);
    v*=rcp(1+dt*gravity*torn*torn*fast*fast/max(length(v),.01));
    float3 q=p+v*dt;
    uint key=randomBits(seed^(serial*7919u)^(id.x*31u));
    [branch]if(aloft){
        int2 o=columnAt(q.xz);
        if(!inGrid(o)){land(s,false,p,0,key);return;}
        uint i=at(o),unused;
        bool roof=(hasUpper(i)&&p.y>=upperY(i)-.11)||floorSolid(i);
        if((roof||!core(o,unused))&&(!floorSolid(i)||p.y>=upperY(i)-.11)){
            float level=roof?upperY(i)+F(OVER+hF,i):max(bedAt(q.xz)+.14*dx,ground[i]+F(hF,i));
            if(q.y<=level){
                float3 up=float3(0,1,0);
                if(!roof){
                    float e=.5*dx;
                    up=normalize(float3(bedAt(q.xz-float2(e,0))-bedAt(q.xz+float2(e,0)),2*e,bedAt(q.xz-float2(0,e))-bedAt(q.xz+float2(0,e))));
                }
                [branch]if(fieldCount()&&splay(q,v,up,key)){seed=(seed&0xff00ffffu)|0x700000u;foam=max(foam,.3);}
                else if(!rebound(o,roof,q,v,key)){land(o,roof,q,v,key);return;}
                q.y=level+.02;
            }
        }
    }
    bool blocked=masonry(q,columnAt(q.xz));
    [branch]if(blocked){
        // Slide along the face that was crossed.
        float3 qx=float3(p.x,q.y,q.z),qz=float3(q.x,q.y,p.z),qy=float3(q.x,p.y,q.z);
        bool turned=false;
        [branch]if(aloft&&fieldCount()){
            float3 face=0;
            if(!masonry(qx,columnAt(qx.xz)))face.x=v.x>0?-1:1;
            else if(!masonry(qz,columnAt(qz.xz)))face.z=v.z>0?-1:1;
            else face.y=v.y>0?-1:1;
            turned=splay(p,v,face,key);
            if(turned){q=p;seed=(seed&0xff00ffffu)|0x700000u;foam=max(foam,.3);}
        }
        if(turned){}
        else         if(!masonry(qx,columnAt(qx.xz))){q=qx;v.x*=-.08;}
        else if(!masonry(qz,columnAt(qz.xz))){q=qz;v.z*=-.08;}
        else{
            if(aloft){land(s,floorSolid(at(s)),p,0,key);return;}
            if(!masonry(qy,columnAt(qy.xz))){q=qy;v.y=0;}
            else{q=p;v=0;}
        }
    }
    [branch]if(solidCount()){
        float3 n,u;float grip,d=solidNear(q,n,u,grip);
        [branch]if(d<.9*dx){
            float3 rel=v-u;
            float into=dot(rel,n);
            if(d<.12*dx){q+=n*(.12*dx-d);rel-=min(0,into)*n;}
            // Water wets a solid. Some of the litres next to it stay on it for
            // a while, run down it and drip from its lowest point; the others
            // only slow down a little. Which ones changes with the time, so a
            // body that has come out of the water drips and then runs dry.
            float hold=frac(randomDrop((seed&65535u)+977u)+serial*dt*.42);
            // The film itself is drawn apart from the particles (crown_film.hlsli).
            // Only what lies on its skin: separate drops beside it just fall.
            float reach=lerp(.9,.32,smoothstep(.2,.6,float((raw.w>>16u)&255u)/255.))*dx;
            float film=grip*(1-smoothstep(.12*dx,reach,d))*(hold<.07?1:.12);
            rel*=lerp(1,exp(-dt*9),film*(1-smoothstep(0,6,length(rel))));
            rel-=n*(film*1.6*gravity*dt*(n.y<.2?1:.4));
            v=u+rel;
        }
    }
    float bed=bedAt(q.xz)+.12*dx;
    [branch]if(q.y<bed){
        float e=.5*dx;
        float3 n=normalize(float3(bedAt(q.xz-float2(e,0))-bedAt(q.xz+float2(e,0)),2*e,
                                  bedAt(q.xz-float2(0,e))-bedAt(q.xz+float2(0,e))));
        v-=min(0,dot(v,n))*n;
        q.y=bed;
    }
    uint to;
    bool there=core(columnAt(q.xz),to);
    [branch]if(there&&hasUpper(at(columnAt(q.xz)))&&q.y>=upperY(at(columnAt(q.xz)))-.11){
        // Thrown onto the deck above: from here on it is water in the air,
        // and it comes down on that storey.
        if(store(q,v,seed|flipAloft,foam))state.InterlockedAdd(head(FLIP_LOFT),1u);
        else if(home)die(slot);
        else land(columnAt(q.xz),true,q,v,key);
        return;
    }
    [branch]if(!there){
        // Over the rim through the air: it flies on. Its litres are no longer
        // counted here, they are those of the column it comes down in.
        int2 o=columnAt(q.xz);
        if(!inGrid(o)){if(home)die(slot);else land(s,false,p,0,key);return;}
        float over=waterOver(q,at(o));
        if(aloft||over>dx){
            if(store(q,v,seed|flipAloft,foam)){state.InterlockedAdd(head(FLIP_LOFT),1u);airborne(q);}
            else if(home)die(slot);
            else land(s,false,p,v,key);
            return;
        }
        if(((raw.w>>16u)&255u)>=150u){land(o,false,q,v,key);return;}
        // Out through the water: as many as the shallow flux has taken. The
        // others wait at the face with the rim's speed.
        int left;
        state.InterlockedAdd(col(slot,COL_GATE),-1,left);
        if(left>0){die(slot);return;}
        uint unused;
        bool alongX=o.x!=s.x&&!core(int2(o.x,s.y),unused);
        bool alongZ=o.y!=s.y&&!core(int2(s.x,o.y),unused);
        if(!alongX&&!alongZ)alongX=alongZ=true;
        if(alongX){v.x=rimVelocity(s-int2(o.x<s.x,0),s+int2(o.x>s.x,0),true);q.x=p.x;}
        if(alongZ){v.z=rimVelocity(s-int2(0,o.y<s.y),s+int2(0,o.y>s.y),false);q.z=p.z;}
        q.y=max(q.y,bedAt(q.xz)+.12*dx);
        if(!core(columnAt(q.xz),to)){die(slot);return;}
    }
    if(!store(q,v,seed,foam)){if(home)die(slot);else land(s,false,p,0,key);return;}
    // Fines go along at the concentration of the column left behind.
    [branch]if(home&&to!=slot){
        uint i=at(s);
        int load=int(min(.6,F(SILT+hF,i)/max(.03,F(hF,i)))*siltUnits);
        state.InterlockedAdd(col(slot,COL_SILT),-load);
        state.InterlockedAdd(col(to,COL_SILT),load);
    }
    tally(to,q,v,foam,(raw.w>>31u)!=0);
    scatter(q,v);
}
// AI_NAV_WATER_BLOB (GpuFlip::Pour). A ball of water in the air, or a shell of
// drops on their way in: parcels at even distances (Roberts' sequence), clear,
// and flying from the first.
[numthreads(64,1,1)]
void Pour(uint3 id:SV_DispatchThreadID){
    uint k=id.x,count=solids.Load(8);
    [loop]for(uint b=0;b<count;++b){
        uint at0=960u+48u*b;
        float4 ball=asfloat(solids.Load4(at0)),go=asfloat(solids.Load4(at0+16u)),more=asfloat(solids.Load4(at0+32u));
        uint n=asuint(go.w),salt=asuint(more.z);
        if(k>=n){k-=n;continue;}
        float3 u=frac(float3(.8191725134,.6710436067,.5497004779)*(k+1u)+.5+.61803*salt);
        float inner=more.x/max(ball.w,1.e-3),z=1-2*u.y,turn=6.2831853*u.z;
        float r=ball.w*pow(lerp(inner*inner*inner,1,u.x),1./3.);
        float3 way=float3(sqrt(max(0,1-z*z))*float2(cos(turn),sin(turn)),z).xzy;
        float3 p=ball.xyz+way*r;
        if(store(p,go.xyz-way*more.y,flipAloft|(randomBits(k*7919u+salt*104729u)&0xffffu),0)){
            state.InterlockedAdd(head(FLIP_LOFT),1u);airborne(p);
        }
        return;
    }
}
// The shallow water between its column centres: level, then velocity. Dry
// columns and other storeys do not count; `own` stands in for them.
float3 sheetAt(float2 xz,uint own){
    float2 g=clamp((xz-float2(originX,originZ))/pitch,0,float2(nx-1.001,nz-1.001));
    uint2 c=uint2(g);float2 f=g-c;
    float base=ground[own]+F(hF,own);
    // Its level follows a bank of any steepness (AI_NAV_WATER_SLOPE): left out
    // beyond 45 degrees, parcels were set down there in steps of 3 m. A stream
    // that falls has not the motion of the one that it falls from, though.
    float2 sum=0,top=0;float total=0;
    [unroll]for(uint k=0;k<4;++k){
        uint i=c.x+(k&1u)+nx*(c.y+(k>>1u));
        float h=F(hF,i),level=ground[i]+h,w=((k&1u)?f.x:1-f.x)*((k>>1u)?f.y:1-f.y);
        if(h<.05||floorSolid(i))continue;
        top+=w*float2(level,1);
        if(abs(level-base)>pitch)continue;
        sum+=w*float2(F(uF,i),F(wF,i));total+=w;
    }
    return float3(top.y>.05?top.x/top.y:base,total>.05?sum/total:float2(F(uF,own),F(wF,own)));
}
// ---- New particles: a column taken over, inflow at the rim, or rain.
[numthreads(64,1,1)]
void Spawn(uint3 id:SV_DispatchThreadID){
    if(id.x>=state.Load(head(FLIP_SPAWNS)))return;
    uint slot=0;
    [unroll]for(uint bit=128u;bit;bit>>=1u)
        if(slot+bit<flipSlots&&state.Load(col(slot+bit,COL_PREFIX))<=id.x)slot+=bit;
    // Empty records share their prefix with the next one: step back.
    [loop]while(slot&&id.x-state.Load(col(slot,COL_PREFIX))>=state.Load(col(slot,COL_SPAWN)))--slot;
    uint n=state.Load(col(slot,COL_SPAWN)),k=id.x-state.Load(col(slot,COL_PREFIX));
    uint owner=state.Load(col(slot,COL_OWNER));
    if(!owner||k>=n)return;
    int2 s=ownerCell(owner);uint i=owner-1u;
    uint sides=state.Load(col(slot,COL_SIDES));
    uint key=randomBits(id.x^randomBits(serial*256u+slot));
    // A low-discrepancy sequence (Roberts R3) fills a column evenly.
    float3 r=frac(float3(.8191725134,.6710436067,.5497004779)*float(k+1u)+
                  float3(randomDrop(serial*67u+slot),randomDrop(serial*71u+slot),randomDrop(serial*73u+slot)));
    float2 low=float2(originX,originZ)+(float2(s)-.5)*pitch;
    float3 v,p;
    uint from=i;                             // white water arrives white
    float full=max(.1,1.5*layer(i)),bed;
    float3 there;
    // As many as the water is deep there, with its level and its slope: a
    // column taken over must look the same one step later.
    [loop]for(uint n0=0;n0<4;++n0){
        p.xz=low+frac(r.xz+float2(.7548777*n0,.5698403*n0))*pitch;
        bed=bedAt(p.xz);there=sheetAt(p.xz,i);
        if(randomDrop(key+17u+n0)*full<there.x-bed)break;
    }
    p.y=lerp(bed,max(bed+.2*dx,there.x),r.y);
    v=float3(there.y,0,there.z);
    float2 e=float2(.4,0);
    float2 tiltBed=float2(bedAt(p.xz+e)-bedAt(p.xz-e),bedAt(p.xz+e.yx)-bedAt(p.xz-e.yx))/.8;
    float2 tiltTop=float2(sheetAt(p.xz+e,i).x-sheetAt(p.xz-e,i).x,sheetAt(p.xz+e.yx,i).x-sheetAt(p.xz-e.yx,i).x)/.8;
    v.y=dot(v.xz,lerp(tiltBed,tiltTop,r.y));
    uint inflow=state.Load(col(slot,COL_INFLOW)),fell=flipRain(cells(),s);
    bool plunging=k>=inflow&&k<inflow+state.Load(fell+24u);
    [branch]if(plunging){
        // AI_NAV_WATER_PLUNGE. One packet of a fall holds a twentieth of a
        // second: a slab as wide as the column, that long and on its way down.
        float m=1./max(1.,float(state.Load(fell)));
        float2 at=float2(int2(state.Load2(fell+4u)))*(m/64);
        float3 fall=float3(int3(state.Load3(fell+12u)))*(m/16);
        float2 way=dot(fall.xz,fall.xz)>.04?normalize(fall.xz):float2(1,0);
        at+=.5+float2(-way.y,way.x)*(r.x-.5)+way*(r.z-.5)*(dx+.05*length(fall.xz))/pitch;
        p.xz=low+frac(at)*pitch;
        p.y=max(bedAt(p.xz)+.2*dx,sheetAt(p.xz,i).x)+r.y*.05*abs(fall.y);
        float3 swirl=float3(randomDrop(key+21u),randomDrop(key+22u),randomDrop(key+23u))-.5;
        v=fall+.2*length(fall)*swirl;
    }else if(!(sides&32u)){
        // The inflow enters at its faces, anything else spreads evenly.
        float4 q=k<inflow?inflowAt(s,sides):0;
        float sum=dot(q,1.);
        [branch]if(sum>.05){
            float pick=randomDrop(key)*sum;
            uint side=pick<q.x?0u:pick<q.x+q.y?1u:pick<q.x+q.y+q.z?2u:3u;
            float speed=q[side],reach=max(.35*dx,speed*dt)*randomDrop(key+1u);
            int2 step=side==0?int2(1,0):side==1?int2(-1,0):side==2?int2(0,1):int2(0,-1);
            uint j=at(s+step);
            from=j;
            if(side<2u)p.x=low.x+(side==0?pitch-reach:reach);
            else p.z=low.y+(side==2?pitch-reach:reach);
            bed=max(bedAt(p.xz),bedOf(j));
            p.y=lerp(bed,max(bed+.2*dx,ground[j]+F(hF,j)),r.y);
            v=float3(F(uF,j),0,F(wF,j));
            if(side<2u)v.x=side==0?-speed:speed;else v.z=side==2?-speed:speed;
        }
    }
    // Not above the water that is there: the particles may stand a little lower
    // than the depth field says, and a parcel set down in the air over them
    // was seen for one frame, as a bead of glass, before it fell in.
    [branch]if(!plunging&&state.Load(col(slot,COL_NEXT))>n){
        uint3 c=uint3(clamp(toGrid(p),1.,float3(96.,48.,96.)));
        [loop]for(uint t=0;t<16u&&c.y>1u&&p.y-dx>bed&&!G(COUNTS,gridAt(c));++t){--c.y;p.y-=dx;}
    }
    // Never inside a post: the column keeps the water for the next step.
    bool kept=!masonry(p,s);
    [branch]if(kept&&solidCount()){float3 n,u;float grip;kept=solidNear(p,n,u,grip)>0;}
    // Each parcel looks at a column near it, or the foam would keep the
    // outline of the 3 m columns.
    int2 near=columnAt(p.xz+pitch*float2(randomDrop(key+5u)+randomDrop(key+6u)-1,randomDrop(key+7u)+randomDrop(key+8u)-1));
    float foam=saturate(f16tof32(state.Load(4*(FOAM*cells()+(inGrid(near)?at(near):from)))&65535u));
    if(plunging)foam=max(foam,.75+.25*randomDrop(key+24u));
    [branch]if(kept)kept=store(p,v,(key&0xf8ffu)|(mudOf(inGrid(near)&&F(hF,at(near))>.05?at(near):from,key+31u)<<8u),foam);
    [branch]if(!kept){
        state.InterlockedAdd(col(slot,COL_EXIT),1u);
        return;
    }
    state.InterlockedAdd(head(FLIP_BORN),1u);
    tally(slot,p,v,foam,false);
    scatter(p,v);
}

// ---- The grid.
[numthreads(8,8,8)]
void Types(uint3 c:SV_DispatchThreadID){
    if(c.x>=GX||c.y>=GY||c.z>=GZ)return;
    uint i=gridAt(c),type=AIR,slot;
    float3 p=toWorld(float3(c)+.5);
    int2 s=columnAt(p.xz);
    // A cell cut by the terrain stays open. Its side faces are open in part
    // (Batty et al. 2007): a slope steers the flow, a staircase stops it.
    bool solid=c.y==0||!inGrid(s)||p.y+.44*dx<bedAt(p.xz)||masonry(p,s);
    [branch]if(!solid&&solidCount()){float3 n,u;float grip;solid=solidNear(p,n,u,grip)<0;}
    if(solid)type=SOLID;
    else if(core(s,slot)){
        uint many=G(COUNTS,i);
        if(many){type=LIQUID;grid.InterlockedAdd(airyAt(int3(floor(p/(2*dx)))),many);}
        else if(c.y<GY-2u&&(G(COUNTS,i+strides[1])||G(COUNTS,i+2*strides[1]))){
            // A gap between the parcels under water is no air. With the
            // pressure of the air in it, three metres of water fell into
            // the gap from all sides and a lump shot out of a calm pool.
            uint wet=(G(COUNTS,i-strides[1])?1u:0u)+(G(COUNTS,i+strides[1])?1u:0u);
            if(c.x>0&&G(COUNTS,i-strides[0]))++wet;
            if(c.x<GX-1u&&G(COUNTS,i+strides[0]))++wet;
            if(c.z>0&&G(COUNTS,i-strides[2]))++wet;
            if(c.z<GZ-1u&&G(COUNTS,i+strides[2]))++wet;
            if(wet>=4u)type=LIQUID;
        }
    }
    else if(p.y<ground[at(s)]+F(hF,at(s)))type=OUTSIDE;
    GS(TYPE,i,type);
}
float splat(uint i,uint axis){
    uint w=G(AX+axis,i);
    return w?float(int(G(MX+axis,i)))/float(w):0;
}
// Velocity of the lower face of cell `c` along `axis` before the solve,
// and the open part of that face in fifteenths.
float faceVelocity(uint3 c,uint i,uint axis,out bool shut,out uint open){
    uint a=G(TYPE,i-strides[axis])&255u,b=G(TYPE,i)&255u;
    shut=true;open=0;
    float3 e=.5*along(axis),g=float3(c)+.5-e;
    [branch]if(a==SOLID||b==SOLID){
        // A solid that moves pushes the water with its own speed.
        if(!solidCount())return 0;
        float3 n,u;float grip;
        if(solidNear(toWorld(g),n,u,grip)>.75*dx)return 0;
        open=15u;
        return u[axis];
    }
    open=15u;
    [branch]if(axis!=1u){
        float3 p=toWorld(g);
        open=uint(round(15.*saturate((p.y+.5*dx-bedAt(p.xz))/dx)));
        if(!open)return 0;
        [branch]if((a==OUTSIDE)!=(b==OUTSIDE))
            return rimVelocity(columnAt(toWorld(g-e).xz),columnAt(toWorld(g+e).xz),axis==0);
    }
    shut=false;
    return splat(i,axis);
}
[numthreads(8,8,8)]
void Faces(uint3 c:SV_DispatchThreadID){
    if(c.x>=GX||c.y>=GY||c.z>=GZ)return;
    uint i=gridAt(c);
    if(G(TYPE,i)!=LIQUID){GS(PRES,i,0);return;}
    if(!(flags&1u))GS(PRES,i,0);
    uint mask=0,parts=0;float div=0,weight=0;
    [loop]for(uint axis=0;axis<3;++axis){
        bool shut;uint open,field=axis==0u?14u:22u;
        float v=faceVelocity(c,i,axis,shut,open);
        div-=v*float(open)*(1./15.);
        if(!shut)mask|=1u<<(2u*axis);
        if(axis!=1u)parts|=open<<field;
        uint3 up=c+uint3(along(axis));
        uint j=i+strides[axis];
        v=faceVelocity(up,j,axis,shut,open);
        div+=v*float(open)*(1./15.);
        if(!shut)mask|=2u<<(2u*axis);
        if(axis!=1u)parts|=open<<(field+4u);
        weight+=float(G(AX+axis,i))+float(G(AX+axis,j));
    }
    // Eight particles per full cell. An overfull cell must expand, over
    // about five steps (Mueller 2022, "How to write a FLIP water sim"). With
    // 8 % to spare and twelve steps a pool of 1.8 m settled by .27 m within
    // five seconds, and a boat in it sat in a pit, dry to the keel.
    float crowd=weight*(1./(6.*unit*8.))-.96;
    // A column that has just been filled is uneven by a third, though. With
    // the crowded cells pushing and the thin ones not pulling, a window of
    // the coarse cells blew up into a white block within a tenth of a second.
    // For its first second both count alike: the parcels sort themselves, and
    // the level stays where the depth field had it. (With the finest cells
    // it never blew up, and there this left the pool a sixth too low.)
    uint home;
    float fresh=dx>.2&&core(columnAt(toWorld(float3(c)+.5).xz),home)?1-smoothstep(.3,1.,asfloat(state.Load(col(home,COL_AGE)))):0;
    div-=(1-fresh)*clamp(crowd,0,1)*dx*rcp(5*dt);
    // The other way round as well (Kugelstadt et al. 2019: the density error
    // belongs in the pressure equation with both signs). Where a hull has
    // been, a few parcels spread through the hole, every cell counted as full,
    // and the water never closed: .3 m too little for as long as it was seen.
    // Not near the surface or a wall, where a cell is rightly half empty.
    [branch]if((crowd<-.06||fresh>0)&&c.y+2u<GY){
        bool within=(G(TYPE,i+2u*strides.y)&255u)==LIQUID;
        [unroll]for(uint side=0;side<3;++side)
            within=within&&(G(TYPE,i+strides[side])&255u)==LIQUID&&(G(TYPE,i-strides[side])&255u)==LIQUID;
        if(within)div-=((1-fresh)*clamp(crowd+.06,-.6,0)*rcp(8*dt)+fresh*clamp(crowd-.04,-.3,.3)*rcp(12*dt))*dx;
    }
    GS(RHS,i,asuint(div));
    [branch]if(solidCount()){
        // Water sticks together and to what it wets: a body that is lifted
        // out draws a column up with it, until the air gets in from the side.
        float3 n,u;float grip;
        float away=solidNear(toWorld(float3(c)+.5),n,u,grip);
        // Only below it, and most in the middle: the air comes in all around
        // where a round body curves away, and what follows it is a neck that
        // tapers and snaps. The whole width lifted by .7 m, as it was at
        // first, stood in the air like a block of jelly.
        float hangs=smoothstep(.55,.98,-n.y)*saturate(1.15-away/(4*dx))*(grip>0?1:0);
        parts|=min(3u,uint(3*hangs+randomDrop(i*7919u)))<<30u;
    }
    GS(TYPE,i,LIQUID|(mask<<8u)|parts);
    if(!mask)return;
    uint colour=(c.x+c.y+c.z)&1u,k;
    state.InterlockedAdd(head(FLIP_LISTS+4u*colour),1u,k);
    if((k&63u)==0u)state.InterlockedAdd(head(FLIP_RELAX+12u*colour),1u);
    GS(LIST,colour*(GN/2u)+k,i);
}
// Red-black SOR with p >= 0: water separates from a wall, it never sticks.
[numthreads(64,1,1)]
void Relax(uint3 id:SV_DispatchThreadID){
    if(id.x>=state.Load(head(FLIP_LISTS+4u*colour)))return;
    uint i=G(LIST,colour*(GN/2u)+id.x),bits=G(TYPE,i),mask=(bits>>8u)&63u;
    float sum=0,total=0;
    [unroll]for(uint axis=0;axis<3;++axis){
        float2 open=axis==1u?1:float2((bits>>(axis==0u?14u:22u))&15u,(bits>>(axis==0u?18u:26u))&15u)*(1./15.);
        if(mask&(1u<<(2u*axis))){sum+=open.x*asfloat(G(PRES,i-strides[axis]));total+=open.x;}
        if(mask&(2u<<(2u*axis))){sum+=open.y*asfloat(G(PRES,i+strides[axis]));total+=open.y;}
    }
    float p=(sum-asfloat(G(RHS,i)))/max(.02,total),old=asfloat(G(PRES,i));
    // Suction carries at most .45 m of water, below the middle of a body.
    float least=-.15*float(bits>>30u)*gravity*dt/dx;
    GS(PRES,i,asuint(max(least,old+1.75*(p-old))));
}
static const float invalid=1.e20;
[numthreads(8,8,8)]
void Project(uint3 c:SV_DispatchThreadID){
    if(c.x>=GX||c.y>=GY||c.z>=GZ)return;
    uint i=gridAt(c);
    [loop]for(uint axis=0;axis<3;++axis){
        float2 v=invalid;
        [branch]if(c[axis]>0){
            uint ra=G(TYPE,i-strides[axis]),rb=G(TYPE,i),a=ra&255u,b=rb&255u;
            [branch]if(a==LIQUID||b==LIQUID){
                float old=splat(i,axis),now=old;
                // The liquid cell knows how far this face is open.
                uint field=axis==0u?14u:22u;
                uint open=axis==1u?15u:b==LIQUID?(rb>>field)&15u:(ra>>(field+4u))&15u;
                if(a==SOLID||b==SOLID){
                    now=0;
                    [branch]if(solidCount()){
                        float3 n,u;float grip;
                        if(solidNear(toWorld(float3(c)+.5-.5*along(axis)),n,u,grip)<=.75*dx)now=u[axis];
                    }
                }else if(!open)now=0;
                else if((a==OUTSIDE||b==OUTSIDE)&&axis!=1u){
                    float3 e=.5*along(axis),g=float3(c)+.5-e;
                    now=rimVelocity(columnAt(toWorld(g-e).xz),columnAt(toWorld(g+e).xz),axis==0);
                }else now=old-asfloat(G(PRES,i))+asfloat(G(PRES,i-strides[axis]));
                if(!G(AX+axis,i))old=now;
                v=float2(now,old);
            }
        }
        grid.Store2(4*((FU+2u*axis)*GN)+8u*i,asuint(v));
    }
}
// The cells of the base (6.25 cm) that one surface parcel stands for.
uint swellPatch(){return max(1u,uint(.5*dx/.0625+.5));}
// The store of the base wraps every 64 m. What is written outside of its window
// came up on the other side: the white of a shot, forty metres from it.
bool baseHas(float2 xz){
    uint4 head=state.Load4(swellBase(cells()));
    int2 w=int2(floor(xz/asfloat(max(1u,head.w))))-int2(asint(head.y),asint(head.z));
    return head.x&&all(w>=4)&&all(w<int(swellSide)-4);
}
uint swellCellAt(float2 xz,uint k){
    uint side=swellPatch();
    int2 c=int2(floor(xz/.0625-.5*float(side-1u)))+int2(k%side,k/side);
    uint2 s=uint2(c)&(swellSide-1u);
    return s.x+swellSide*s.y;
}
// The small waves of the particle surface go over to the fine ripples of
// the depth field (0.375 m), along the rim all the time and under a column
// that is about to go back. They run on there after the particles are gone.
// One surface parcel stands for dx^2 / 4 of the 0.14 m^2 under a sample.
// How far inside the columns that have parcels (1; at their rim .5, half a
// column outside 0), and how fast those rise there, between their middles.
// What the parcels give to the base goes by this: given by the nearest column,
// a single one that was left over printed its square on the water.
float heldAt(float2 xz,out float rise){
    float2 g=(xz-float2(originX,originZ))/pitch,t=g-floor(g);
    float held=0;rise=0;
    [unroll]for(uint k=0;k<4;++k){
        uint o;
        float w=((k&1u)?t.x:1-t.x)*((k>>1u)?t.y:1-t.y);
        [branch]if(w>.001&&core(int2(floor(g))+int2(k&1u,k>>1u),o)){
            held+=w;
            rise+=w*2*int(state.Load(col(o,COL_VY)))/(1024.*max(1u,state.Load(col(o,COL_NEXT))));
        }
    }
    rise/=max(.01,held);
    return held;
}
void ripple(float3 p,float up){
    int2 s=columnAt(p.xz);
    uint slot;
    if(!core(s,slot))return;
    float2 l=(p.xz-float2(originX,originZ))/pitch-float2(s)+.5;
    // A body pushes the base by its own weight (Press): not twice.
    [loop]for(uint b=0;b<solidCount();++b){
        Solid body=solidAt(b);
        float2 off=p.xz-body.c.xz;
        float room=max(body.half.x,max(body.half.y,body.half.z))+4;
        if(body.kind<3u&&dot(off,off)<room*room)return;
    }
    // The column as a whole rises and falls in the depth field already.
    float whole=2*int(state.Load(col(slot,COL_VY)))/(1024.*max(1u,state.Load(col(slot,COL_NEXT))));
    // AI_NAV_WATER_BASE: parcels that heave take the base along, everywhere.
    // Only their excess, and only one way: led to the calm surface of the
    // parcels as well, the base was wiped flat by every window that went by,
    // and the wake of a boat ended at its rim.
    [branch]if(baseHas(p.xz)){
        float want=0;
        [branch]if(abs(up)>.3||abs(whole)>.3){
            float rise,held=heldAt(p.xz,rise);
            want=up-rise;
            want=sign(want)*clamp(abs(want)-.35,0,1.2)*smoothstep(.5,1.,held);
        }
        [branch]if(want!=0&&abs(p.y-ground[at(s)]-F(hF,at(s)))<.8)[loop]for(uint q=0;q<swellPatch()*swellPatch();++q){
            uint c=swellCellAt(p.xz,q);
            float lack=want-asfloat(state.Load(swellWave(cells(),c)+4u));
            if(lack*want>0)state.InterlockedAdd(swellKick(cells(),c),asuint(int(round(kickScale*min(1,4*dt)*lack))));
        }
    }
    uint sides=state.Load(col(slot,COL_SIDES));
    float edge=1;
    if(sides&1u)edge=min(edge,1-l.x);
    if(sides&2u)edge=min(edge,l.x);
    if(sides&4u)edge=min(edge,1-l.y);
    if(sides&8u)edge=min(edge,l.y);
    if(edge>.4&&state.Load(col(slot,COL_ORPHAN))<0x40000000u)return;
    uint i=at(s),pair=state.Load(4*((WAVE_MAP+hF)*cells()+i)),page=pair&65535u;
    if(!page||abs(p.y-ground[i]-F(hF,i))>.35)return;
    uint old=state.Load(4*((WAVE_MAP+(hF^1u))*cells()+i))&65535u;
    uint2 d=uint2(clamp(8*l,0,7));
    float now=0;
    if(old&&state.Load(waveOwner(cells(),hF^1u,old-1u))==i)
        now=unpackValues(state.Load(waveState(cells(),hF^1u,(old-1u)*64u+d.x+8u*d.y))).y;
    float share=dx*dx/4/(pitch*pitch/64);
    state.InterlockedAdd(waveForce(cells(),(page-1u)*64u+d.x+8u*d.y),
        asuint(int(round(kickScale*share*min(1,4*dt)*(clamp(up-whole,-.8,.8)-now)))));
}
// Water that nothing holds up any more comes apart and takes in air. The same
// clock runs inside the grid and beyond it: with two of them a jet was clear
// up to the edge of the window and white behind it, a pane of glass in the
// middle of the splash.
static const float frayTime=.35;
// Six bits: for how long the parcel has been in pieces, in 24ths of a second.
// The picture spreads and thins it with that (crown_torn.hlsli).
uint tornFor(uint word,float loose,uint k){
    uint t=(word>>25u)&63u;
    if(loose<.25)t=t>4u?t-4u:0u;
    else if(loose>.45&&frac(serial*dt*24+randomDrop((word&65535u)+5u))<24*dt)t=min(63u,t+1u); // evenly: by lot they aged by leaps
    return t<<25u;
}
float whiten(float foam,float speed){
    return saturate(foam+dt*(1-foam)*9.*smoothstep(2.,7.,speed));
}
// Lumps of a hand's breadth, 0 to 1.
float clumps(float3 p){
    int3 c=int3(floor(p));
    float3 f=p-c;f*=f*(3-2*f);
    float sum=0;
    [unroll]for(uint k=0;k<8;++k){
        int3 o=int3(k&1u,(k>>1u)&1u,k>>2u),q=c+o;
        sum+=(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y)*(o.z?f.z:1-f.z)*randomDrop(uint(q.x*73856093)^uint(q.y*83492791)^uint(q.z*19349663));
    }
    return sum;
}
// It flies: it is drawn as its drops (AI_NAV_WATER_DROPS).
// AI_NAV_WATER_ROULETTE. Eight drops for a parcel that is three pixels wide are
// a smear, and a great splash has more parcels than the list has room: then
// some are left out, each by a number of its own, so that it is the same ones
// in every step, and the rest stand for them. (The list used to take the first
// that came, and drew other ones each time.)
void lofted(uint k,float loose,float3 p,uint word,float jet,bool rough,float crowd){
    if(loose<.155)return;
    float many=float(dropsTorn)*lerp(.14,1.,max(loftThread(word),.45*jet));
    float px=dx*focal/max(1,distance(p,eye));
    float part=clamp(min(1,px*px*(1./9.))*asfloat(state.Load(head(FLIP_KEEP))),1./32.,1.);
    uint code=min(31u,uint(-6*log2(part)+.5))|(uint(7*smoothstep(.4,2.5,crowd)+.5)<<5u),mask=0u,to,sub;
    [unroll]for(sub=0u;sub<dropsTorn/2u;++sub)
        if(2*sub<many&&randomDrop((word&65535u)*4u+sub+911u)<part)mask|=1u<<sub;
    [branch]if(!mask)return;
    state.InterlockedAdd(loftArgs(cells())+4u,countbits(mask),to);
    [loop]for(sub=0u;sub<dropsTorn/2u;++sub)if(mask&(1u<<sub)){
        if(to<loftCapacity)state.Store(loftItem(cells(),to),k|(sub<<21u)|(code<<23u)|(rough?0x80000000u:0u));
        ++to;
    }
}
// AI_NAV_WATER_SLOPE. A bank steeper than 45 degrees hardly carries what runs
// down it, so by its pressure it falls. But as long as it lies on the bank it
// is a sheet of water: only what has left it comes apart, some threads sooner
// than others. 1 where the water is level: there the pressure tells.
float offSlope(float3 p){
    float steep,over=waterOver(p,at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u))),steep);
    [branch]if(steep<.1)return 1;
    float later=1.1*clumps(p*float3(1.3,.35,1.3));
    return lerp(1,smoothstep(0.,.5,over-later),smoothstep(.1,.3,steep));
}
[numthreads(64,1,1)]
void Blend(uint3 id:SV_DispatchThreadID){
    uint to=ping^1u;
    if(id.x>=min(flipCapacity,state.Load(head(FLIP_COUNT+4u*to))))return;
    uint a=flipParticle(cells(),to,id.x);
    uint4 raw=state.Load4(a);
    float3 p=asfloat(raw.xyz),v=asfloat(state.Load3(a+16u)),g=toGrid(p);
    [branch]if(raw.w&flipAloft){
        // Free flight. A parcel by itself goes on coming apart. Many together
        // are one body still, however it fell off its ledge: the air gets at it
        // from outside, and it wears away from its skin inwards. As it falls
        // faster it is drawn out, and where it has become thin it is drops.
        float crowd=airyCrowd(p);
        float bulk=bulkOf(p,crowd),before=float((raw.w>>16u)&255u)/255.,after=1.02*(1-bulk)*offSlope(p);
        // AI_NAV_WATER_BLOB: what a hand holds together the air does not tear,
        // however small it is; drops on their way into it are drops still.
        float held=0;
        [branch]if(fieldCount()){held=fieldHeld(p);after=lerp(after,1-smoothstep(2.2,4.2,crowd),held);}
        float open=lerp(before,after,1-exp(-dt/(after>before?frayTime:.1)));
        state.Store(a+12u,(raw.w&65535u)|(uint(min(1,open)*255.+.5)<<16u)|flipAloft|(crowd<6||held>.5?0x80000000u:0u)|tornFor(raw.w,open,id.x)); // held: how deep it is tells its colour
        lofted(id.x,open,p,raw.w,0,bulk<.5,crowd);
        // The air gets into it at its skin, and out of what hangs in a hand.
        state.Store(a+28u,asuint(whiten(asfloat(state.Load(a+28u))*exp(-2*dt*held),length(v)*(1-.9*held))));
        return;
    }
    float3 mean=v,push=0,flown=v;
    // How much of its own motion a parcel keeps. The rest is replaced by the
    // mean of its cell, and that acts like a viscosity (Zhu & Bridson 2005,
    // 4.2.4): 4 % in each step of 1/120 s made water as thick as honey. Now
    // it is a time: a second in water that moves, a fifth of one in water at
    // rest, where it only takes away the noise.
    float own=exp(-dt/lerp(.2,1.,smoothstep(.15,.9,length(v))));
    uint surface=1u;
    float crowd=0;
    if(g.y<48.9){
        g=clamp(g,1.001,float3(96.99,48.9,96.99));
        [loop]for(uint axis=0;axis<3;++axis){
            float3 q=g-.5+.5*along(axis);
            uint3 c=uint3(q);float3 f=q-c;
            uint i=gridAt(c);
            float2 sum=0;float total=0;
            [loop]for(uint k=0;k<8;++k){
                uint3 o=uint3(k&1u,(k>>1u)&1u,k>>2u);
                float w=(o.x?f.x:1-f.x)*(o.y?f.y:1-f.y)*(o.z?f.z:1-f.z);
                float2 u=asfloat(grid.Load2(4*((FU+2u*axis)*GN)+8u*(i+dot(o,strides))));
                if(u.x<invalid*.5){sum+=w*u;total+=w;}
                if(axis==1u)crowd+=w*float(G(AX+1u,i+dot(o,strides)))*(1./unit);
            }
            if(total>1.e-4){
                sum/=total;
                v=lerp(v,lerp(sum.x,v+sum.x-sum.y,own),along(axis));
                mean=lerp(mean,sum.xxx,along(axis));
                push+=(sum.x-sum.y)*along(axis);
            }
        }
        uint i=gridAt(uint3(g));
        surface=0;
        [unroll]for(uint d=0;d<3;++d)
            if((G(TYPE,i+strides[d])&255u)==AIR||(d!=1u&&(G(TYPE,i-strides[d])&255u)==AIR))surface=1u;
        // One or two parcels in the top cell do not cover it (a full one has
        // 4 at its upper face): what lies below them is seen between them.
        if(g.y<47.&&(G(TYPE,i+2*strides[1])&255u)==AIR&&float(G(AX+1u,i+2*strides[1]))<2.4*unit)surface=1u;
        if(all(g.xz>2.)&&all(g.xz<95.))[unroll]for(uint h=0;h<3;h+=2){
            if((G(TYPE,i+2*strides[h])&255u)==AIR&&G(COUNTS,i+strides[h])<4u)surface=1u;
            if((G(TYPE,i-2*strides[h])&255u)==AIR&&G(COUNTS,i-strides[h])<4u)surface=1u;
        }
    }
    // Drops that have come off fly by themselves. The faces beside a body
    // move as the body does, and a drop that read them hung around a ball in
    // the air and went up and down with it.
    float alone=smoothstep(.40,.80,float((raw.w>>16u)&255u)/255.)*(1-smoothstep(1.6,3.2,crowd));
    v=lerp(v,flown,alone);push*=1-alone;
    // How far this parcel is from the bulk. It comes apart within an eighth
    // of a second and joins again at once: a sheet frays into threads and
    // drops, they do not appear beside it.
    float before=float((raw.w>>16u)&255u)/255.,after=1-smoothstep(1.1,3.2,crowd);
    // Free fall: the pressure carries less than half of the weight.
    // The back of a wave that sinks carries a good half of it: that stays water.
    float weight=length(push)/(gravity*dt),falls=1-smoothstep(.08,.30,weight),free=1;
    // What lies on a body is carried by it and does not fly, however fast that
    // comes up. The pressure in so thin a layer does not tell: a block that rose
    // out of the water was white with drops from edge to edge.
    [branch]if(surface&&weight<.9&&solidCount()){
        float3 way0,skin0;float grip0;
        free=smoothstep(1.,2.4,solidNear(p,way0,skin0,grip0)/dx);
        falls*=free;
    }
    // A thick mass comes apart too, but not all at once: it tears between its
    // lumps first, or its edge stays as even as that of a cup.
    [branch]if(falls>.01)after=max(after,falls*saturate(1.25-smoothstep(3.,7.,crowd)*lerp(.25,1.55,smoothstep(.3,.7,clumps(p*float3(5,3.2,5))))));
    // What flies well above the water is worn away from its skin inwards, also at
    // the top of its way where it hardly moves. Its lumps stayed whole for long, as glass balls on top of a jet.
    float high=0;
    // The lumps of a jet push each other a little all the way up.
    [branch]if(surface&&weight<.9&&free>.01){
        uint i=at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)));
        high=free*(1-smoothstep(.3,.9,weight))*smoothstep(1.,2.8,waterOver(p,i));
        after=max(after,high);
    }
    float thin=1;
    [branch]if(surface&&after>.01){thin=(1-bulkOf(p,crowd))*offSlope(p);after*=thin;}
    float loose=lerp(before,after,after>before?1-exp(-dt/lerp(.10,frayTime,falls*smoothstep(1.5,3.5,crowd)*(1-high))):.3); // a few parcels by themselves: at once
    // AI_NAV_WATER_RAGS. As it tears off it learns which thread or gap of the
    // sheet it was in, and keeps that for as long as it flies: thick or thin,
    // bright or dark with its neighbours (upper half of its key). Threads stand
    // where the water leaves and break along their length, three to a second.
    [branch]if(before<=.3&&loose>.3){
        float3 at0=float3(p.x,.35*p.y-1.9*serial*dt,p.z);
        float thread=.62*clumps(at0*1.9)+.38*clumps(at0*4.3+17.);
        raw.w=(raw.w&0xffff00ffu)|(uint(31*saturate(thread)+.5)<<11u)|(mudOf(at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u))),raw.w^id.x)<<8u);
    }
    state.Store(a+12u,(raw.w&65535u)|(uint(loose*255.+.5)<<16u)|(surface<<31u)|tornFor(raw.w,loose,id.x));
    [branch]if(surface){
        // White water that shoots up in one piece, a jet, is rough with drops too.
        // Only where it flies: at its foot it is still pushed up by the water below,
        // and nothing has left that yet (AI_NAV_WATER_ENERGY).
        float jet=falls*saturate(1.6*asfloat(state.Load(a+28u))-.6)*smoothstep(2.,5.,length(v));
        [branch]if(jet>.02){
            uint i=at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)));
            jet*=thin*smoothstep(1.2,2.6,waterOver(p,i));
        }
        lofted(id.x,max(loose,.62*jet),p,raw.w,jet,thin>.5,crowd);
    }
    // What falls back leaves its ring, as it does outside of the window: these
    // many small ones make the water lively. One in six, for all of them.
    float fall=-flown.y;
    [branch]if(before>.3&&loose<=.3&&fall>.9&&(raw.w^id.x)%6u==0u){
        uint i=at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)));
        if(abs(p.y-ground[i]-F(hF,i))<.7)nearSplash(p.xz,2*parcel,fall);
    }
    // White water: air is drawn in where the surface moves against its
    // surroundings with enough energy, and bubbles out within a second.
    float speed=length(v),foam=asfloat(state.Load(a+28u));
    [branch]if(fieldCount())speed*=1-fieldHeld(p);      // carried along as a whole, not torn
    v*=min(1,30/max(30,speed));
    float shear=length(v-mean),drag=0;
    // Air is trapped where neighbours move against each other (Ihmsen et al.
    // 2012, eq. 2), and the skin of a solid is a neighbour like any other:
    // water that is dragged along a hull, a rock or a leg turns white with
    // the length of its way. No rule for boats.
    [branch]if(surface&&solidCount()){
        float3 way,skin;float grip;
        float away=solidNear(p,way,skin,grip);
        if(away<2.5*dx)drag=length(v-skin)*(1-smoothstep(.8*dx,2.5*dx,away));
    }
    // AI_NAV_WATER_HANDOVER: near the rim the parcel is drawn to the motion
    // of the depth field, along its level and its bed, within an eighth of a
    // second at the rim and not at all at the cause. Water in the air is free.
    float keep=0;
    [branch]if(loose<.5){
        int2 s=clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u));
        keep=1-shareAt(p.xz);
        [branch]if(keep>.02){
            float3 there=sheetAt(p.xz,at(s));
            float2 e=float2(.4,0);
            float bed=bedAt(p.xz),part=saturate((p.y-bed)/max(.1,there.x-bed));
            float2 tiltBed=float2(bedAt(p.xz+e)-bedAt(p.xz-e),bedAt(p.xz+e.yx)-bedAt(p.xz-e.yx))/.8;
            float2 tiltTop=float2(sheetAt(p.xz+e,at(s)).x-sheetAt(p.xz-e,at(s)).x,
                                  sheetAt(p.xz+e.yx,at(s)).x-sheetAt(p.xz-e.yx,at(s)).x)/.8;
            float3 sheet=float3(there.y,dot(there.yz,lerp(tiltBed,tiltTop,part)),there.z);
            v=lerp(v,sheet,(1-exp(-8*keep*keep*dt))*(1-smoothstep(.15,.6,p.y-there.x)));
        }
    }
    // AI_NAV_WATER_AIR. How hard the water here is stirred: the motion of the
    // grid, not that of the parcel, against the stream of the column. One litre
    // that falls into calm water hardly moves its cell.
    float air=1;
    [branch]if(surface&&g.y<48.9){
        uint i=at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)));
        air=airTaken(length(mean-float3(F(uF,i),0,F(wF,i))));
        // White in the air is spray. Under the surface it is something else.
        if(before>.3&&loose<=.3)foam*=air;
    }
    // Pressure that turns the water by several g also tears its surface and
    // beats air into it: the foot of a jet on a wall, a falling crest.
    push.y-=gravity*dt;
    float jolt=length(push)/(gravity*dt);
    // Parcels that have just been set down still sort themselves: no blow.
    uint home;
    float settled=core(columnAt(p.xz),home)?smoothstep(.2,.8,asfloat(state.Load(col(home,COL_AGE)))):1;
    // Bubbles leave the water through its surface, upwards. In a jet that flies
    // nothing rises: it is as white at the top as where it was beaten up.
    float up=0;
    [branch]if(foam>.05){
        uint i=at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)));
        up=smoothstep(.3,1.2,waterOver(p,i))*smoothstep(1.,3.,speed);
    }
    // AI_NAV_WATER_HANDOVER: as white at the rim as the water beyond it, too. A
    // stream that crossed the rim turned white there, along the squares. Only a
    // stream brings its foam along: a pool beyond the rim has nothing to say.
    float still=foam;
    foam=saturate(foam*exp(-dt*(1-.92*up)*(1.1+2*(1-air)*(1-loose)))+settled*dt*(surface?5.:2.)*smoothstep(1.,4.,jolt)*smoothstep(2.,7.,speed)+(surface?dt*(2.4*air*smoothstep(.5,3.,shear)*smoothstep(1.6,6.,speed)+1.9*loose*smoothstep(1.,5.,speed)
        +1.3*air*smoothstep(4.,11.,speed)*(1-smoothstep(1.8,3.6,crowd))):0));
    foam+=(1-foam)*(1-exp(-2.1*dt*smoothstep(1.,4.2,drag)));
    foam=lerp(foam,whiten(foam,speed),falls);
    // AI_NAV_WATER_FRONT. The head of a flood on dry ground is white: nine
    // tenths air at its surface for sqrt(d/g), under a second, after it has
    // passed (Chanson 2004, eq. 4). It bubbles out by the clock above.
    [branch]if(speed>2.5&&foam<.9){
        int2 ahead=clamp(columnAt(p.xz+v.xz*(1.2*pitch/speed)),0,int2(nx-1u,nz-1u));
        float dry=F(hF,at(ahead)),deep=F(hF,at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u))));
        if(dry<.08&&!floorSolid(at(ahead)))
            foam+=(.9-foam)*(1-exp(-7*dt))*smoothstep(2.5,5.,speed)*smoothstep(.05,.2,deep-dry);
    }
    [branch]if(keep>.02){
        uint own=raw.w^id.x;
        int2 near=clamp(columnAt(p.xz+pitch*float2(randomDrop(own+5u)+randomDrop(own+6u)-1,randomDrop(own+7u)+randomDrop(own+8u)-1)),0,int2(nx-1u,nz-1u));
        float beyond=saturate(f16tof32(state.Load(4*(FOAM*cells()+at(near)))&65535u));
        keep*=smoothstep(2.,5.,length(float2(F(uF,at(near)),F(wF,at(near)))));
        foam=lerp(lerp(foam,still,keep),beyond,1-exp(-12*keep*keep*dt));
    }
    state.Store(a+28u,asuint(foam));
    state.Store3(a+16u,asuint(v));
    if(surface&&loose<.4){
        ripple(p,v.y);
        // The white water that lies on the surface is that of the base.
        [branch]if(foam>.06&&baseHas(p.xz))
        {
            // How white, and how high over the calm level it lies.
            float rise,held=smoothstep(.35,.95,heldAt(p.xz,rise));
            uint how=uint(255*saturate(foam)*saturate(1-2.5*loose)*held*held);
            float over=p.y+.25*dx-sheetAt(p.xz,at(clamp(columnAt(p.xz),0,int2(nx-1u,nz-1u)))).x;
            how=how?(how<<16u)|uint(clamp((over+4)*8192,0,65535)):0u;
            [loop]for(uint q=0;q<(swellPatch()+1u)*(swellPatch()+1u);++q){
                uint side=swellPatch()+1u;
                uint2 s=uint2(int2(floor(p.xz/.0625-.5*float(side-1u)))+int2(q%side,q/side))&(swellSide-1u);
                state.InterlockedMax(swellFroth(cells(),s.x+swellSide*s.y),how);
            }
        }
    }
}
// ---- How much of a column is pool, and how much is thrown up. A pillar
// counts from the bed to its first empty cell, at most a little above the
// median pillar: water that climbs a wall is no hydrostatic head.
groupshared uint bins[52];
groupshared uint poolSum;
groupshared uint limitCells;
groupshared int pressSum;
// The pressure over the whole height, as the shallow water would count it:
// g h^2 / 2 for water at rest.
float pressAt(uint2 c){
    float3 low=toWorld(float3(c.x+.5,1,c.y+.5));
    float sum=0;
    [loop]for(uint y=uint(clamp((bedAt(low.xz)-baseY)/dx+1.3,1.,48.));y<49u;++y)
        sum+=asfloat(G(PRES,gridAt(uint3(c.x,y,c.y))));
    return sum*dx*dx/dt;
}
uint scan(uint2 c,uint cap,out uint parcels){
    float3 low=toWorld(float3(c.x+.5,1,c.y+.5));
    uint y=uint(clamp((bedAt(low.xz)-baseY)/dx+1.3,1.,48.)),tall=0;
    parcels=0;
    // One empty cell is sampling noise, two in a row are air.
    uint last=0,gap=0;
    [loop]for(;y<49u&&tall<cap&&gap<2u;++y,++tall){
        uint k=G(COUNTS,gridAt(uint3(c.x,y,c.y)));
        gap=k?0u:gap+1u;
        parcels+=k;
        if(k)last=tall+1u;
    }
    tall=last;
    return tall;
}
[numthreads(64,1,1)]
void Pool(uint3 g:SV_GroupID,uint lane:SV_GroupIndex){
    uint slot=g.x,owner=state.Load(col(slot,COL_OWNER)),k,parcels;
    if(lane<52u)bins[lane]=0;
    if(lane==0u){poolSum=0;limitCells=0;pressSum=0;}
    GroupMemoryBarrierWithGroupSync();
    uint2 first=owner?uint2(ownerCell(owner)-int2(wox,woz))*perColumn+1u:0u;
    if(owner)[loop]for(k=lane;k<perColumn*perColumn;k+=64u)
        InterlockedAdd(bins[scan(first+uint2(k%perColumn,k/perColumn),48u,parcels)],1u);
    GroupMemoryBarrierWithGroupSync();
    if(lane==0u){
        uint below=0;k=0;
        [loop]for(;k<49u;++k){below+=bins[k];if(2u*below>=perColumn*perColumn)break;}
        limitCells=k+k/3u+2u;
    }
    GroupMemoryBarrierWithGroupSync();
    if(owner)[loop]for(k=lane;k<perColumn*perColumn;k+=64u){
        scan(first+uint2(k%perColumn,k/perColumn),limitCells,parcels);
        InterlockedAdd(poolSum,parcels);
        InterlockedAdd(pressSum,int(clamp(pressAt(first+uint2(k%perColumn,k/perColumn)),0,4000.)*256));
    }
    GroupMemoryBarrierWithGroupSync();
    if(lane!=0u)return;
    state.Store(col(slot,COL_BULK),poolSum);
    state.Store(col(slot,COL_PRESS),asuint(pressSum/(256.*perColumn*perColumn)));
    if(!owner)return;
    // The seam, measured: how far level and speed inside the rim depart from
    // the straight line through the two shallow-water columns outside it.
    int2 s=ownerCell(owner);
    float2 kink=0;float depth=0;uint faces=0;
    [loop]for(uint d=0;d<4;++d){
        int2 o=d==0?int2(1,0):d==1?int2(-1,0):d==2?int2(0,1):int2(0,-1),a=s+o,b=s+2*o;
        uint x;
        if(!inGrid(b)||core(a,x)||core(b,x))continue;
        uint i=owner-1u,j=at(a),l=at(b);
        if(min(F(hF,i),min(F(hF,j),F(hF,l)))<.15||floorSolid(j)||floorSolid(l))continue;
        kink.x+=abs(ground[i]+F(hF,i)-2*(ground[j]+F(hF,j))+ground[l]+F(hF,l));
        kink.y+=abs(length(float2(F(uF,i),F(wF,i)))-2*length(float2(F(uF,j),F(wF,j)))+length(float2(F(uF,l),F(wF,l))));
        depth+=F(hF,j);++faces;
    }
    state.InterlockedAdd(head(FLIP_RIM),uint(kink.x*1000));
    state.InterlockedAdd(head(FLIP_RIM+4u),uint(kink.y*1000));
    state.InterlockedAdd(head(FLIP_RIM+8u),uint(depth*1000));
    state.InterlockedAdd(head(FLIP_RIM+12u),faces);
}
// ---- Back to the shallow water: depth and mean velocity of the columns.
groupshared float3 colSum[flipSlots];      // in the air, pressure told outside
groupshared uint colKilled;
[numthreads(flipSlots,1,1)]
void Commit(uint slot:SV_GroupIndex){
    uint to=ping^1u;
    float air=0;
    float2 told=0;
    if(!slot)colKilled=0;
    GroupMemoryBarrierWithGroupSync();
    uint n=min(flipCapacity,state.Load(head(FLIP_COUNT+4u*to)));
    float fill=saturate(2.*n/budget-1);
    uint owner=state.Load(col(slot,COL_OWNER));
    settle(slot);
    [branch]if(owner){
        uint2 a=state.Load2(col(slot,COL_NEXT));      // next, dead
        uint4 b=state.Load4(col(slot,COL_SPAWN));     // spawned, prefix, rest, momentum x
        float rest=asfloat(b.z)+parcel*(float(a.y)-float(b.x));
        float up=float(a.x-min(a.x,state.Load(col(slot,COL_BULK))))*parcel;
        up=min(up,max(0,a.x*parcel+rest));
        float h=(a.x*parcel+rest-up)/(pitch*pitch);
        // More has run out than there was. The column owes it: it goes on with
        // the water in the air, and the gate lets that much less leave.
        if(h<0){up=h*pitch*pitch;h=0;}
        air=up;
        state.Store(col(slot,COL_AIR),asuint(up));
        InterlockedAdd(colKilled,uint(max(0,-int(state.Load(col(slot,COL_GATE))))));
        state.Store(col(slot,COL_COUNT),a.x);
        S(SILT+hF,owner-1u,max(0,F(SILT+hF,owner-1u)
            +float(int(state.Load(col(slot,COL_SILT))))*(parcel/siltUnits/(pitch*pitch))));
        const float below=idle(owner-1u);
        S(hF,owner-1u,below+h);
        S(LEVEL,owner-1u,ground[owner-1u]+below+h);
        // What this column presses with beyond its own depth, over a few steps.
        // The next column outside feels it (Scout).
        // The free surface of the grid lies half a cell above the parcels, and
        // so does its pressure: against the plain .5 g h^2 a pool at rest seemed
        // to push with 14 %, and pumped itself out by .17 m in a few seconds.
        float rests=h+.5*dx*saturate(h/(2*dx)),still=.5*gravity*rests*rests,extra=asfloat(state.Load(col(slot,COL_PRESS)))-still;
        uint sides=state.Load(col(slot,COL_SIDES));int2 s=ownerCell(owner);
        [unroll]for(uint d=0;d<4;++d){
            int2 n=s+(d==0?int2(1,0):d==1?int2(-1,0):d==2?int2(0,1):int2(0,-1));
            if((sides&(1u<<d))&&inGrid(n)&&!floorSolid(at(n))&&F(hF,at(n))>.15){told=float2(extra+still,still);break;}
        }
        state.Store(col(slot,COL_PUSH),asuint(lerp(asfloat(state.Load(col(slot,COL_PUSH))),extra,1-exp(-dt/.05))));
        if(a.x){
            float2 m=float2(int2(b.w,state.Load(col(slot,COL_MZ))))/(1024.*a.x);
            m=(h*m+below*float2(F(uF,owner-1u),F(wF,owner-1u)))/max(1.e-4,h+below);
            S(uF,owner-1u,m.x);S(wF,owner-1u,m.y);
            // What the particles still do here that the depth field cannot: the
            // height their vertical motion can throw water to, in pixels of the
            // screen. A filling pool asks for more, so the least visible goes first.
            float rise=int(state.Load(col(slot,COL_VY)))/(1024.*a.x),square=state.Load(col(slot,COL_VV))/(64.*a.x);
            float3 mid=float3(originX+pitch*s.x,ground[owner-1u]+below+h,originZ+pitch*s.y);
            float pixels=max(0,square-rise*rise)/(2*gravity)*focal/max(3.,distance(mid,eye));
            bool calm=pixels<worth*(1+4*fill)&&up<.05*a.x*parcel;
            state.Store(col(slot,COL_CALM),calm?state.Load(col(slot,COL_CALM))+1u:0u);
            // The foam of the free surface goes on with the shallow water.
            uint tops=state.Load(col(slot,COL_TOPS)),lace=4*(FOAM*cells()+owner-1u);
            if(tops)state.Store(lace,(state.Load(lace)&0xffff0000u)|
                f32tof16(saturate(state.Load(col(slot,COL_FOAM))/(1024.*tops))));
        }
    }
    colSum[slot]=float3(air,told);
    AllMemoryBarrierWithGroupSync();
    if(slot)return;
    float3 sum=float3(state.Load(head(FLIP_LOFT))*parcel,0,0);
    [loop]for(uint k=0;k<flipSlots;++k)sum+=colSum[k];
    air=sum.x;told=sum.yz;
    state.Store(head(FLIP_AIR),asuint(air));
    state.Store2(head(FLIP_PUSH),asuint(told));
    state.InterlockedAdd(head(FLIP_KILLED),colKilled);
    state.Store4(head(FLIP_DRAW),uint4(4,n,0,0));
    state.Store(head(FLIP_WET),state.Load(head(FLIP_LISTS))+state.Load(head(FLIP_LISTS+4u)));
    state.Store(head(FLIP_PING),to);
}

// ---- AI_NAV_WATER_BORDER. Where does the depth field stop being right?
// Docs/IsekaiSandbox/CrownCity/WATER_BORDER_CN.md has every number with its
// source. A cause starts at the first threshold, ends below the second and
// lasts half a second at least. Its size must fill six cells (three to
// stay): a smaller splash belongs to the ripples and the spray.
float2 flowAt(uint i){return float2(F(uF,i),F(wF,i));}
static const uint WHY_SNUG=1u<<30;          // small enough for the finest cells
float fluxOut(uint i,uint next,uint f){
    float q=F(f,i);
    uint k=state.Load(4*(KF*cells()+(q>0?i:next)));
    return q*float(k&65535u)*(1./65535.);
}
// Masonry, or a bank steeper than 3 : 2 that stands above this level.
bool wallAt(int2 s,float level,float bed){
    if(!inGrid(s))return false;
    uint i=at(s);
    if(floorSolid(i)||countbits(state.Load(4*(CONTACT_MASK*cells()+i))&65535u)>=4u)return true;
    return ground[i]>level&&ground[i]-bed>1.5*pitch;
}
// The face of a cliff: steeper than 45 degrees above it and below. Columns of
// 3 m cannot hold a stream that runs down it, and stood out as squares. What
// falls there has a surface of its own (physics_nappe.hlsl); the particles
// are for the lip it leaves and for the place where it comes down.
bool cliffAt(int2 s){
    if(!inGrid(s)||s.x<1||s.y<1||s.x+1>=int(nx)||s.y+1>=int(nz))return false;
    uint i=at(s);
    if(floorSolid(i)||hasUpper(i))return false;
    float4 side=float4(ground[i-1u],ground[i+1u],ground[i-nx],ground[i+nx])-ground[i];
    return max(max(side.x,side.y),max(side.z,side.w))>pitch&&min(min(side.x,side.y),min(side.z,side.w))<-pitch;
}
// Parcels that came down here since the last step join the depth field.
void receive(int2 s){
    if(!inGrid(s))return;
    uint i=at(s),slot;
    bool mine=core(s,slot);
    [unroll]for(uint roof=0;roof<2;++roof){
        if(mine&&!roof)continue;
        uint a=flipLand(cells(),s,roof!=0);
        uint4 r=state.Load4(a);
        if(!any(r.xyz))continue;
        state.Store4(a,0);
        bool deck=roof!=0&&hasUpper(i);
        uint fh=deck?OVER+hF:hF,fu=deck?TOP_U+hF:uF,fw=deck?TOP_W+hF:wF;
        float add=r.x*parcel/(pitch*pitch),h=F(fh,i);
        if(!r.x&&h<.01)continue;              // a push alone needs water to push
        float2 m=float2(int2(r.yz))*(parcel/(1024.*pitch*pitch));
        S(fh,i,h+add);
        S(fu,i,(h*F(fu,i)+m.x)/(h+add));
        S(fw,i,(h*F(fw,i)+m.y)/(h+add));
        if(!deck)S(LEVEL,i,F(LEVEL,i)+add);
        // Their power joins that of all else that comes down here; the depth
        // field makes the foam from it (AI_NAV_WATER_AIR).
        float2 stir=unpackValues(state.Load(stirAt(cells(),i)));
        float power=sprayStirs*500.*parcel*float(r.w)*(1./16.)/(pitch*pitch*stirMemory);
        if(deck)stir.y+=power;else stir.x+=power;
        state.Store(stirAt(cells(),i),packValues(min(stir,60000)));
    }
}
// The pressure of the particle water beyond its depth acts on the next
// column outside: an outer force of the shallow water (O'Brien & Hodgins
// 1995, eq. 3 to 6), and the way a slam or a falling crest shoves the sheet.
void shoved(int2 s){
    if(!inGrid(s)||s.x<1||s.y<1||s.x+1>=int(nx)||s.y+1>=int(nz))return;
    uint i=at(s),slot;
    float h=F(hF,i);
    if(h<.05||floorSolid(i)||core(s,slot))return;
    float2 force=0;
    [unroll]for(uint d=0;d<4;++d){
        int2 to=d==0?int2(1,0):d==1?int2(-1,0):d==2?int2(0,1):int2(0,-1);
        if(core(s+to,slot))force-=float2(to)*asfloat(state.Load(col(slot,COL_PUSH)));
    }
    if(!any(force!=0))return;
    float2 kick=force*dt/(pitch*max(.25,h));
    kick*=min(1,.12/max(1.e-6,length(kick)));
    S(uF,i,F(uF,i)+kick.x);S(wF,i,F(wF,i)+kick.y);
}
// 5. Bank: a stream that crosses a crest and comes down behind it. It runs up
// the face, bends over the crest and turns over at the toe: under the jet, on
// top of it, or both, as the water behind stands low or high (Fritz & Hager
// 1998). `c` is a column of the crest, `way` the direction of the stream.
bool crestAt(int2 c,int2 way,bool was,out float tall){
    tall=0;
    if(!inGrid(c-4*way)||!inGrid(c+4*way))return false;
    uint i=at(c);
    float top=ground[i],before=top,behind=top;
    if(floorSolid(i))return false;
    // Two cells deep at least: a thinner film stays on the sheet, where the
    // particles would only be loose beads.
    // Critical flow on a free crest, Froude .3 to .6 when it is drowned. The
    // same measure up to nine metres ahead: a flood that starts up the face.
    bool drives=false;
    [loop]for(int m=0;m<4&&!drives;++m){
        uint j=at(c-m*way);
        float h=F(hF,j);
        drives=h>=wide*(was?1.2:2.)&&dot(flowAt(j),float2(way))>=(was?.12:.35)*sqrt(gravity*h);
    }
    if(!drives)return false;
    if(max(ground[at(c+way)],ground[at(c-way)])>top+.1)return false;
    [unroll]for(int n=1;n<=4;++n){
        before=min(before,ground[at(c-n*way)]);behind=min(behind,ground[at(c+n*way)]);
    }
    tall=top-max(before,behind);
    return tall>=wide*(was?3.:6.);
}
[numthreads(8,8,1)]
void Scout(uint3 id:SV_DispatchThreadID){
    int2 s=int2(scoutX,scoutZ)+int2(id.xy);
    uint a=flipMap(cells(),s);
    receive(s);
    if(!(flags&8u))shoved(s);
    // What falls in from above, over a fifth of a second: the packets come
    // one by one. The discharge is per metre of the lip.
    uint fell=flipRain(cells(),s),units=state.Load(fell);
    float2 stream=unpackValues(state.Load(fell+28u));
    stream.x=lerp(stream.x,units*(fallUnit/(pitch*dt)),1-exp(-dt/.2));
    if(units)stream.y=lerp(stream.y,max(0,-float(int(state.Load(fell+16u)))/(16.*units)),1-exp(-dt*6/.2));
    state.Store4(fell,0);state.Store2(fell+16u,0);
    state.Store(fell+28u,packValues(stream));
    if(s.x<int(rx)+3||s.y<int(rz)+3||s.x+3>=int(rx+rw)||s.y+3>=int(rz+rh)){state.Store2(a,0);return;}
    uint i=at(s),slot;
    uint2 last=state.Load2(a);
    uint old=last.x==i+1u?last.y:0u;
    bool body=false;float big=0;
    bool was=(old&WHY_ANY)!=0,mine=core(s,slot);
    float h=F(hF,i),bed=ground[i],level=bed+h;
    float2 v=flowAt(i);
    float least=fine*(was?3.:6.),size=0,reach=.3;
    uint armed=was?0u:(old>>8u)&255u;
    uint why=0,k;
    static const int2 ways[4]={int2(1,0),int2(-1,0),int2(0,1),int2(0,-1)};
    [branch]if(!floorSolid(i)){
        // 1. Wall: water thrown up by u^2/2g, against its own depth.
        float fast=0,depth=.05,front=0,step=0,head=h;
        [loop]for(k=0;k<4;++k){
            uint j=at(s+ways[k]);
            if(!floorSolid(j)){
                float other=F(hF,j),over=ground[j]+other-level;
                front=max(front,min(other,over));
                // The step between the two depths, either way: a river that
                // runs down a steep bed has none.
                float fall=over>0?min(over,other-h):min(-over,h-other);
                if(fall>step){step=fall;head=max(h,other);}
            }
            if(!wallAt(s+ways[k],level,bed))continue;
            [loop]for(int n=0;n<3;++n){
                uint q=at(s-n*ways[k]);
                if(floorSolid(q))break;
                float speed=dot(flowAt(q),float2(ways[k]));
                if(F(hF,q)>.05&&speed>fast){fast=speed;depth=F(hF,q);}
            }
        }
        if(h>.05&&countbits(state.Load(4*(CONTACT_MASK*cells()+i))&65535u)>=4u&&length(v)>fast){fast=length(v);depth=h;}
        float run=fast*fast/(2*gravity);
        if(run>=depth*(was?.3:.8)&&run>=least){why|=WHY_WALL;size=max(size,run);reach=max(reach,depth);}
        // 1b. A solid that moves in the surface pushes it and draws it along.
        // The particles have to be there before it arrives, half a second.
        [loop]for(k=0;k<solidCount();++k){
            Solid b=solidAt(k);
            float high=b.c.y-level,sink=max(0,-b.v.y);
            float2 hits=b.c.xz+b.v.xz*min(.5,max(0,high)/max(.1,sink)); // where it will come down
            float2 off=max(0,abs(float2(originX,originZ)+pitch*float2(s)-hits)-.5*pitch);
            float wide=max(b.half.x,b.half.z),tall=max(b.half.y,min(wide,1.5));
            float moves=length(b.v)+wide*length(b.spin)+b.swell;
            bool near=abs(high)<tall+.4||(high>0&&high<tall+.5*sink+.5*.25*gravity);
            if(h<.1||length(off)>wide+.5*max(1,.12*sink)||!near||moves<(was?.1:.3))continue;
            why|=wide>4?WHY_BANK:WHY_WALL;body=true;big=max(big,max(wide,b.half.y));size=max(size,max(least,.6*tall+moves*moves/(2*gravity)));reach=max(reach,1.);
        }
        // 1c. A hand over the water that is about to lift it.
        [loop]for(k=0;k<fieldCount();++k){
            Push f=fieldAt(k);
            float high=f.c.y-level,over=length(float2(originX,originZ)+pitch*float2(s)-f.c.xz);
            if(f.kind!=6u||h<.1||high>f.radius||high<-.5*f.radius||over>(was?.95:.8)*f.radius)continue;
            why|=WHY_BANK;size=max(size,clamp(high,least,10.));reach=max(reach,2.);
        }
        // 2. Rise: a front lifts the surface faster than .65 sqrt(g h).
        [branch]if(mine){
            if((old&WHY_RISE)&&state.Load(col(slot,COL_CALM))==0){why|=WHY_RISE;size=max(size,least);reach=max(reach,h);}
        }else{
            float rise=-(fluxOut(i,i+1u,QX)-fluxOut(i-1u,i,QX)+fluxOut(i,i+nx,QZ)-fluxOut(i-nx,i,QZ))/pitch;
            float full=max(h,front);
            if(front>=least&&rise>=(was?.15:.65)*sqrt(gravity*full)){why|=WHY_RISE;size=max(size,front);reach=max(reach,full);}
        }
        // 6. Burst: a surface steeper than 30 degrees (stays down to 14; the
        // range of Bacigaluppi 2020) has lost its support, or is about to
        // fall over. Hydrostatic pressure no longer describes it: the water
        // drops, shoots out below and folds over.
        if(step>=pitch*(was?.25:.577)&&head>=2*wide){
            why|=WHY_BURST|(head>(was?2.6:3.5)?WHY_BANK:0u);size=max(size,step);reach=max(reach,head);}
        // 4b. Plunge: a stream at least half a cell thick (stays to a quarter)
        // that has fallen 1.5 m or more. Splash, boil and backwash of its
        // pool reach about half as high as it fell.
        float dropped=stream.y*stream.y/(2*gravity),thick=stream.x/max(1.,stream.y);
        if(thick>=fine*(was?.25:.5)&&dropped>=(was?1.:1.5)){
            why|=WHY_FALL|(thick>=(was?.4:.6)?WHY_BANK:0u);
            size=max(size,clamp(.5*dropped,least,10.));reach=max(reach,1.2);}
        int2 d=abs(v.x)>abs(v.y)?int2(v.x>0?1:-1,0):int2(0,v.y>0?1:-1);
        float speed=max(abs(v.x),abs(v.y));
        [branch]if(h>.1&&speed>.5){
            // 3. Jump: fast water runs under slower, deeper water.
            float after=0;
            [loop]for(k=1;k<3;++k){
                uint j=at(s+int(k)*d);
                if(wallAt(s+int(k)*d,level,bed))break;
                if(ground[j]+F(hF,j)>level)after=max(after,F(hF,j));
            }
            float ratio=after/h,froude=sqrt(max(0,(2*ratio+1)*(2*ratio+1)-1)/8);
            if(speed>=sqrt(gravity*h)&&froude>=(was?1.3:1.6)&&after-h>=least){
                why|=WHY_JUMP;size=max(size,after-h);reach=max(reach,after-h);}
            // 4. Fall: a drop steeper than 3 : 2 above the lower water, or a
            // bed that curves away faster than the stream can fall.
            uint j=at(s+d);
            float drop=bed-ground[j]-F(hF,j);
            // The free fall behind it has its own packets: the lip itself
            // counts for three metres, the place where they land for the rest.
            if(bed-ground[j]>1.5*pitch&&drop>=least){why|=WHY_FALL;size=max(size,min(drop,3.));reach=max(reach,h);}
            float back=ground[at(s-d)],gap=bed+2*(bed-back)-gravity*2*pitch*pitch/(speed*speed)-ground[at(s+2*d)];
            if(speed*speed*(2*bed-back-ground[j])>=(was?.5:1.)*gravity*pitch*pitch&&gap>=least){
                why|=WHY_FALL;size=max(size,gap);reach=max(reach,h);}
        }
        // 5. Bank: the crest itself and nine metres behind it.
        [branch]if(h>.05)[loop]for(k=0;k<16;++k){
            float tall;
            if(crestAt(s-int(k>>2u)*ways[k&3u],ways[k&3u],was,tall)){why|=WHY_BANK;size=max(size,tall);}
        }
    }
    if(!body&&why&&cliffAt(s)){why=0;was=false;}
    // AI_NAV_WATER_LIFE. Every cause says one thing: how high it can throw the
    // water, in metres. The column then lives for as long as that water needs
    // to go up and come down, 2 sqrt(2 H / g): 1.1 s for 1.5 m, 2.9 s for ten.
    // A new cause starts it afresh, like the wake counter of a rigid body.
    // Without one the height left shrinks with the time left. Afterwards
    // Select waits until nothing moves that could be seen.
    const float beat=60.;               // `hold` counts sixtieths of a second
    uint ticks=uint((serial%65536u+1u)*dt*beat)-uint((serial%65536u)*dt*beat);
    uint hold=0,word=0xf0u;
    // AI_NAV_WATER_CLOSE. Six cells across: a solid under two metres needs the
    // cells of 12.5 cm. Only where nothing larger goes on in the same place.
    bool snug=body&&big<=1.&&(why&WHY_ANY)==WHY_WALL;
    // One noisy step is no wave: a start must last a twentieth of a second.
    if(why&&!was&&!body&&(armed+1u)*dt<.05){word|=(armed+1u)<<8u;why=0;}
    else if(why)hold=uint(clamp(2*sqrt(2*size/gravity)*beat,.5*beat,255.));
    else if(was){
        hold=(old>>8u)&255u;hold-=min(hold,ticks);
        if(hold){why=old&WHY_ANY;snug=(old&WHY_SNUG)!=0;size=min(float((old>>20u)&1023u)*(1./16.),max(.35,gravity*hold*hold/(8*beat*beat)));reach=float(((old>>16u)&3u))*pitch/3.5;}
    }
    if(why){
        float3 p=float3(originX+pitch*s.x,level,originZ+pitch*s.y);
        // Far: the smallest lump, two cells, covers less than eight pixels.
        float away=distance(p,eye);
        bool bank=(why&WHY_BANK)!=0;
        bool deep=(bank&&!body&&h>wideDeep*(was?1.35:1.))||lowRoof(i,was),far=away>focal*2*(bank?wide:fine)/8*(was?1.15:1.);
        snug=snug&&!bank&&away<=focal*2*close/8*(was?1.15:1.);
        uint margin=snug?1u:uint(clamp(ceil(3.5*reach/pitch-.01),bank?2:1,3));
        if(snug)word|=WHY_SNUG;
        word|=why|(hold<<8u)|(margin<<16u)|(deep?1u<<18u:0u)|(far?1u<<19u:0u)|(uint(min(1023.,size*16))<<20u);
        if(!deep&&!far)[unroll]for(k=0;k<4;++k)if(why&(1u<<k))state.InterlockedAdd(head(FLIP_CAUSES+4u*k),1u);
        // Nothing is turned down in silence.
        [branch]if((why&WHY_PARTICLES)&&!far){
            state.InterlockedAdd(head(FLIP_WANTED),1u);
            if(deep)state.InterlockedAdd(head(FLIP_WANTED+4u),1u);
            else if(!mine)state.InterlockedAdd(head(FLIP_WANTED+8u),1u);
        }
    }else if(!mine&&h>.1&&!floorSolid(i)){
        // The same question once more without any cause: does the surface go up
        // or down as fast as a breaking wave (.65 sqrt(g h), FUNWAVE)? If so
        // the depth field is wrong here and no rule above has seen it.
        float2 tilt=.5*float2(ground[i+1u]+F(hF,i+1u)-ground[i-1u]-F(hF,i-1u),ground[i+nx]+F(hF,i+nx)-ground[i-nx]-F(hF,i-nx))/pitch;
        float moves=dot(v,tilt)-(fluxOut(i,i+1u,QX)-fluxOut(i-1u,i,QX)+fluxOut(i,i+nx,QZ)-fluxOut(i-nx,i,QZ))/pitch;
        if(moves*moves>2*gravity*.35&&abs(moves)>.65*sqrt(gravity*h)&&
           distance(float3(originX+pitch*s.x,level,originZ+pitch*s.y),eye)<focal*2*fine/8)
            state.InterlockedAdd(head(FLIP_WANTED+12u),1u);
    }
    state.Store2(a,uint2(i+1u,word));
}
// The margin of every cause, and the window that sees the most of them:
// its score adds up their heights on the screen, in pixels.
[numthreads(8,8,1)]
void Spread(uint3 id:SV_DispatchThreadID){
    int2 s=int2(scoutX,scoutZ)+int2(id.xy);
    uint a=flipMap(cells(),s),ring=15u,unused,most=0u,left=0u;
    [loop]for(int k=0;k<49;++k){
        int2 o=int2(k%7,k/7)-3,q=int2(id.xy)+o;
        if(any(q<0)||any(q>63))continue;
        uint w=state.Load(flipMap(cells(),s+o)+4u),r=uint(max(abs(o.x),abs(o.y)));
        if((w&WHY_PARTICLES)&&!(w&0xc0000u)&&r<=((w>>16u)&3u))ring=min(ring,r);
        if(w&WHY_PARTICLES){if(w&0xc0000u)++most;else ++left;}
    }
    // What happens in one place is particles as a whole, or not at all. A flood
    // that is too deep for them left single columns over where it was a hand
    // shallower, and those came and went as white squares in the blue.
    if(ring<15u&&!solidCount()&&most>left*(core(s,unused)?3u:2u))ring=15u;
    if(ring&&ring<15u&&!solidCount()&&cliffAt(s))ring=15u;
    if(ring<15u)state.InterlockedAnd(a+4u,~((15u-ring)<<4u),unused);
    // Three windows with the same corner: 4 columns of close cells, 8 of fine
    // ones, 12 of wide ones.
    uint tiny=uint(96*close/pitch+.5),small=uint(96*fine/pitch+.5),large=min(flipSide,uint(96*wide/pitch+.5));
    if(any(id.xy+large>64u))return;
    float score=0,banks=0,near=0,snug=0;
    [loop]for(uint n=0;n<large*large;++n){
        uint2 o=uint2(n%large,n/large);
        int2 t=s+int2(o);
        uint w=state.Load(flipMap(cells(),t)+4u);
        if(!(w&WHY_PARTICLES)||(w&0xc0000u))continue;
        float2 to=float2(originX,originZ)+pitch*float2(t)-eye.xz;
        float away=max(4.,length(float3(to,ground[at(t)]-eye.y))),pixels=float((w>>20u)&1023u)*(1./16.)*focal/away;
        if(pixels<24)continue;
        // A cause near the edge would lose its margin. Behind the camera
        // the water still matters, but less.
        pixels=min(pixels,2000.)*(dot(to,facing)>.4*length(to)?1.:.25);
        float here=pixels*(all(o>=2u)&&all(o+2u<large)?1.:.4);
        score+=here;if(w&WHY_BANK)banks+=here;
        if(all(o<small))near+=pixels*(all(o>=2u)&&all(o+2u<small)?1.:.4);
        if(all(o<tiny)&&(w&WHY_SNUG))snug+=pixels*(all(o>=1u)&&all(o+1u<tiny)?1.:.4);
    }
    bool spacious=2*banks>score;
    bool tight=!spacious&&2*snug>near;
    float held=dx>1.01*fine?score:dx<.99*fine?snug:near;
    if(!spacious)score=tight?snug:near;
    // A window for a bank takes wider cells: it has to hold all of its water.
    uint points=uint(clamp(score,0,262143));
    if(points)state.InterlockedMax(head(FLIP_SCOUT),(points<<14u)|(tight?8192u:0u)|(spacious?4096u:0u)|id.x|(id.y<<6u));
    if(all(s==int2(wox,woz)))state.Store(head(FLIP_SCOUT+4u),uint(clamp(held,0,262143)));
    if(!any(id))state.Store2(head(FLIP_SCOUT+8u),uint2(asuint(scoutX),asuint(scoutZ)));
}
