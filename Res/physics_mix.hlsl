// AI_NAV_PHYSICS_MIX. Sand, soil, snow, mud and water in one box of material
// points (Physics/PhysicsGpuMix.h). Position-based MPM after Lewin, "A Position
// Based Material Point Method" (EA SEED, SIGGRAPH 2024): each iteration carries
// displacements through a grid with quadratic B-splines (APIC), then corrects
// the displacement gradient of every point until it keeps its volume.
//
// What is ours is the rest of the law, without a deformation gradient and so
// without an SVD. A point keeps two impulses from step to step: a pressure P
// and a shear S (symmetric, no trace), both as changes of the gradient. Shear
// that would deform the point is taken out as long as
//     |S| <= mu (1 - pores) P + c,
// Drucker and Prager's cone on Terzaghi's effective stress: what the water in
// the pores carries does not press the grains together. mu and c are the row of
// the material; water has neither. A gradient of 1 in a step is a stress of
// rho dx^2 / (4 dt^2), which turns c (kPa) into the same unit.
//
// Units: metres, tonnes, seconds. Displacements and gradients per step, in cells.
cbuffer Mix:register(b0){
    float3 origin;float dx;              // corner of the box
    float dt,gravity;uint most,flags;    // 1 first pass of a step, 2 nothing to gather, 4 on a bridge or a roof
    float2 landLower;float landPitch,groundY;
    uint2 landSize;uint fields,serial;
    uint first,count;uint2 tally;        // Emit: slots; Carry: corner of the settling columns
    uint4 lake;                          // fields of the flood: depth, u, w; 1 if there is one
    float4 rain;                         // x, z, radius, m/s of water
};
static const uint NX=96,NY=48,NZ=96,NODES=442368;
struct Stuff {float density,mu,cohesion,viscosity;float tensile,packed,pores,settles;};
StructuredBuffer<Stuff> stuff:register(t0);
StructuredBuffer<float> land:register(t1);
ByteAddressBuffer orders:register(t2);   // Emit: 48 bytes each; Carry: force fields, 64 each
ByteAddressBuffer flood:register(t3);
RWByteAddressBuffer points:register(u0); // 112 bytes each
RWByteAddressBuffer grid:register(u1);   // 6 words a node: momentum, mass, volume, water
RWByteAddressBuffer before:register(u3); // the grid of the pass before this one
RWByteAddressBuffer settled:register(u2);// litres that came to rest, by column of the ground: 16 x 16
static const uint BYTES=112;
static const float fixed_=1048576.;
static const uint WATER=0;

struct Point {float3 x;uint kind;float3 d;float J;float3x3 D;float P,wet,rest;float3x3 S;uint look;float volume,age;};   // look: how crowded, 256 at the surface, share of solids << 16
Point pointAt(uint i){
    uint a=BYTES*i;
    float4 r0=asfloat(points.Load4(a)),r1=asfloat(points.Load4(a+16)),r2=asfloat(points.Load4(a+32)),r3=asfloat(points.Load4(a+48)),
           r4=asfloat(points.Load4(a+64)),r5=asfloat(points.Load4(a+80)),r6=asfloat(points.Load4(a+96));
    Point p;
    p.x=r0.xyz;p.kind=asuint(r0.w);p.d=r1.xyz;p.J=r1.w;
    p.D=float3x3(r2.xyz,r3.xyz,r4.xyz);p.P=r2.w;p.wet=r3.w;p.rest=r4.w;
    p.S=float3x3(r5.x,r5.z,r5.w, r5.z,r5.y,r6.x, r5.w,r6.x,-r5.x-r5.y);
    p.look=asuint(r6.y);p.volume=r6.z;p.age=r6.w;
    return p;
}
void keep(uint i,Point p){
    uint a=BYTES*i;
    points.Store4(a,uint4(asuint(p.x),p.kind));
    points.Store4(a+16,asuint(float4(p.d,p.J)));
    points.Store4(a+32,asuint(float4(p.D[0],p.P)));
    points.Store4(a+48,asuint(float4(p.D[1],p.wet)));
    points.Store4(a+64,asuint(float4(p.D[2],p.rest)));
    points.Store4(a+80,asuint(float4(p.S[0][0],p.S[1][1],p.S[0][1],p.S[0][2])));
    points.Store4(a+96,uint4(asuint(p.S[1][2]),p.look,asuint(p.volume),asuint(p.age)));
}
uint mixed(uint h){h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;return h;}
float roll(uint h){return (mixed(h)>>8)*(1./16777216.);}
uint nodeAt(uint3 c){return c.x+NX*(c.y+NY*c.z);}
float landAt(float2 xz,out float3 n){
    float2 g=clamp((xz-landLower)/landPitch,0,float2(landSize)-1.001);
    uint2 c=uint2(g);float2 f=g-c;uint i=c.x+landSize.x*c.y;
    float a=land[i],b=land[i+1],d=land[i+landSize.x],e=land[i+landSize.x+1];
    float2 slope=f.y>=f.x?float2(e-d,d-a):float2(b-a,e-b);
    n=normalize(float3(-slope.x,landPitch,-slope.y));
    return groundY+a+slope.x*f.x+slope.y*f.y;
}

// Depth and speed of the flood around a point.
float3 floodAt(float2 xz){
    float3 sum=0;
    [branch]if(lake.w){
        float2 g=clamp((xz-landLower)/landPitch,0,float2(landSize)-1.001);
        uint2 c=uint2(g);float2 f=g-c;uint cells=landSize.x*landSize.y;
        [loop]for(uint k=0;k<4;++k){
            uint i=c.x+(k&1u)+landSize.x*(c.y+(k>>1u));
            float w=((k&1u)?f.x:1-f.x)*((k>>1u)?f.y:1-f.y);
            sum+=w*asfloat(uint3(flood.Load(4*(lake.x*cells+i)),flood.Load(4*(lake.y*cells+i)),flood.Load(4*(lake.z*cells+i))));
        }
    }
    return sum;
}

// ---------------------------------------------------------------------------
[numthreads(64,1,1)]
void Emit(uint id:SV_DispatchThreadID){
    if(id>=count)return;
    // Orders: centre, radius (a ball) or half (a box), speed, kind, how many before it.
    uint k=0,at;
    [loop]for(;k<fields;++k){at=48u*k;if(id<orders.Load(at+44u))break;}
    if(k>=fields)return;
    float4 c=asfloat(orders.Load4(at)),v=asfloat(orders.Load4(at+16u));
    uint4 w=orders.Load4(at+32u);
    uint slot=(first+id)%most,h=mixed(id*2654435761u+serial*977u);
    Point p=(Point)0;
    float3 r=float3(roll(h),roll(h+1u),roll(h+2u))*2-1;
    if(c.w>0){r*=rcp(max(1.,length(r)));p.x=c.xyz+r*c.w;}
    else{
        // A block: in rows, eight to a cell, and shaken a little.
        uint3 n=uint3(round(asfloat(orders.Load(at+32u))*2/dx*2),round(asfloat(orders.Load(at+36u))*2/dx*2),0);
        n.z=max(1u,n.x);n=max(n,1u);
        // Both sides of ?: are read, and a root buffer has no bounds: k = 0 went
        // four gigabytes past it and hung the GPU.
        uint q=id;
        [branch]if(k>0)q-=orders.Load(48u*k-4u);
        uint3 cell=uint3(q%n.x,q/(n.x*n.z),(q/n.x)%n.z);
        p.x=c.xyz+(float3(cell)+.5-.5*float3(n.x,0,n.z)+.35*r)*.5*dx;
    }
    float3 floorN;
    p.x.y=max(p.x.y,landAt(p.x.xz,floorN)+.1*dx);
    p.kind=asuint(v.w)|(h&0xffffff00u);
    p.d=v.xyz*dt/dx;p.J=1;p.volume=1;p.wet=(p.kind&255u)==WATER?1:0;p.look=0x164u;
    p.age=-1;                                       // not on the grid yet
    keep(slot,p);
}
[numthreads(64,1,1)]
void ClearGrid(uint id:SV_DispatchThreadID){
    if(id<NODES*3u/2u)grid.Store4(16u*id,0);
}

// The force fields (PhysicsForceField.h), as in the particle water.
float3 pushes(float3 p,float3 v){
    float3 sum=0;
    [loop]for(uint k=0;k<fields;++k){
        uint a=64u*k,kind=orders.Load(a+48u);
        float4 f0=asfloat(orders.Load4(a)),f1=asfloat(orders.Load4(a+16u)),f2=asfloat(orders.Load4(a+32u));
        float3 d=p-f0.xyz;float r=length(d);
        if(kind==6u&&r<f0.w){
            float hold=1-smoothstep(.6*f0.w,f0.w,r);
            float3 want=f2.xyz-d*min(3,f1.w/max(r,.01))+cross(f1.xyz,d)*min(.6,.35*f1.w/max(r,.01));
            float3 dv=want-v+float3(0,gravity*dt,0);
            sum+=dv*min(1,f2.w*hold*dt/max(length(dv),1.e-6));
        }else if(kind==2u&&r<f0.w)sum+=f1.xyz*(f1.w*smoothstep(f0.w,0,r)*dt);
        else if(kind==5u){
            float s=dot(d,f1.xyz);
            if(s<0||s>f2.w)continue;
            float3 off=d-f1.xyz*s;float wide=.35*f0.w+s/7.,share=exp(-dot(off,off)/(wide*wide))*(1-.6*s/f2.w);
            float3 u=f1.xyz*(f1.w*share)-v;
            if(share>.02)sum+=u*(1-exp(-.012*length(u)*dt));
        }
    }
    return sum;
}

// One pass over the points: what the grid says, the law, and back onto the grid.
[numthreads(64,1,1)]
void Carry(uint id:SV_DispatchThreadID){
    if(id>=count)return;
    Point p=pointAt(id);
    if(p.volume<=0)return;
    Stuff m=stuff[p.kind&255u];
    float3 g=(p.x-origin)/dx;
    bool starts=(flags&1u)!=0,fresh=p.age<0;
    if(fresh&&!starts&&g.y>NY-2.6)return;
    float crowd=0,pool=0;float3 slope=0;
    uint3 base;float3 f;float3 w[3];
    [branch]if(!fresh&&!(flags&2u)){
        base=uint3(clamp(floor(g-.5),0,float3(NX-3,NY-3,NZ-3)));f=g-base;
        w[0]=.5*(1.5-f)*(1.5-f);w[1]=.75-(f-1)*(f-1);w[2]=.5*(f-.5)*(f-.5);
        float3 d=0;float3x3 B=0;
        [loop]for(uint k=0;k<27;++k){
            uint3 o=uint3(k%3u,(k/3u)%3u,k/9u);
            float s=w[o.x].x*w[o.y].y*w[o.z].z;
            uint a=24u*nodeAt(base+o);
            float3 u=asfloat(before.Load3(a));
            float2 v=asfloat(before.Load2(a+16u));
            float3 off=float3(o)-f;
            d+=s*u;
            B[0]+=s*u.x*off;B[1]+=s*u.y*off;B[2]+=s*u.z*off;
            crowd+=s*v.x;pool+=s*v.y;
            slope+=s*v.x*off;
        }
        p.d=d;p.D=B*4;
    }else crowd=p.volume;
    p.age=max(p.age,0);
    [branch]if(starts){
        // The step before this one is over: move, and begin the next.
        if(!fresh){
            float tr=p.D[0][0]+p.D[1][1]+p.D[2][2];
            p.J=clamp(p.J*(1+tr),.2,1);
            // The crowd on the grid is the measure that does not drift.
            p.J+=.12*(clamp(1/max(crowd,.5),.4,1)-p.J);
            float far_=length(p.d);
            if(far_>.9)p.d*=.9/far_;
            p.x+=p.d*dx;
            p.age+=dt;
            // What a wet neighbour gives, a dry one takes: a third of soil is pores.
            float water=saturate(pool/max(.05,crowd));
            if((p.kind&255u)!=WATER)p.wet+=(max(p.wet*.9995,saturate(2.2*water))-p.wet)*(1-exp(-3*dt));
            // Snow packs under what lies on it.
            if(m.packed<1&&p.P>.012)p.volume=max(m.packed,p.volume-1.5*(p.P-.012)*dt*30);
            p.look=uint(200*saturate(crowd))|(length(slope)>.06||crowd<.8?256u:0u)|uint(255*saturate(1-water))<<16u;
        }
        float3 ln;
        float bed=landAt(p.x.xz,ln),over=(p.x.y-bed)*ln.y;
        if(over<.02*dx){p.x.y+=(.02*dx-over)/max(.3,ln.y);p.d-=min(0,dot(p.d,ln))*ln;}
        g=(p.x-origin)/dx;
        // Out of the box: what has weight on the ground is told to it.
        bool gone=any(g<1.6)||any(g>float3(NX,NY+400,NZ)-2.6);
        float speed=length(p.d)*dx/dt;
        float3 lakeAt=floodAt(p.x.xz);
        bool liquid=(p.kind&255u)==WATER;
        // Water with nothing solid around it is no business of this box: the
        // flood takes it, and draws it. What is in the pores stays.
        bool calm=liquid?(p.look>>16u&255u)<10u&&over<max(1.6*dx,lakeAt.x+.5*dx):speed<.12&&over<1.6*dx;
        p.rest=calm?p.rest+dt:0;
        bool sinks=m.settles>0&&p.rest>((flags&4u)?15:m.settles);
        if((gone||sinks||p.x.y<origin.y)&&p.age>.05){
            int2 c=int2(floor((p.x.xz-landLower)/landPitch+.5))-int2(tally);
            if(all(c>=0)&&all(c<16)){
                uint a=8u*uint(c.x+16*c.y);
                uint litres=uint(1000*p.volume*dx*dx*dx/8+roll(p.kind+serial*7919u+id));
                if((p.kind&255u)==WATER)settled.InterlockedAdd(a+4u,litres);else settled.InterlockedAdd(a,litres);
            }
            points.Store(BYTES*id+104u,0);
            return;
        }
        if(g.y>NY-2.6){                              // over the top it only flies
            p.d.y-=gravity*dt*dt/dx;p.d+=pushes(p.x,p.d*dx/dt)*dt/dx;p.D=0;p.P=0;p.S=0;p.age=-1;
            p.x+=p.d*dx;keep(id,p);return;
        }
        p.d.y-=gravity*dt*dt/dx;
        // What stands in the flood: wet, lighter by the water it displaces, and
        // its surface is dragged along (c = .08, a rough bed).
        float under=saturate((lakeAt.x-over)/(.5*dx));
        [branch]if(under>0&&!liquid){
            p.wet=max(p.wet,min(1,p.wet+under*2.5*dt));
            p.d.y+=under*gravity*min(1.6,1/m.density)*dt*dt/dx;
            float3 rel=float3(lakeAt.y,0,lakeAt.z)-p.d*dx/dt;
            if(p.look&256u)p.d+=rel*min(.5,under*.5*.08*length(rel)*dt/(m.density*.5*dx))*dt/dx;
        }
        // Rain fills the pores of what lies on top, a tenth of 14 cm; from there
        // the wet hands it down.
        [branch]if(rain.w>0&&!liquid&&(p.look&256u)){
            float2 off=p.x.xz-rain.xy;
            if(dot(off,off)<rain.z*rain.z)p.wet=max(p.wet,min(.6,p.wet+70*rain.w*dt));
        }
        [branch]if(fields)p.d+=pushes(p.x,p.d*dx/dt)*dt/dx;
        // What held it up last time holds it again.
        p.P*=.985;p.S*=.985;
        p.D+=p.S;p.D[0][0]+=p.P;p.D[1][1]+=p.P;p.D[2][2]+=p.P;
    }else{
        const float unit=4*dt*dt/(m.density*dx*dx);  // kPa into gradients
        float tr=p.D[0][0]+p.D[1][1]+p.D[2][2];
        float was=p.P;
        float damp=saturate(2.5*p.wet),wetness=saturate((p.wet-.35)/.5);
        // Moist grains hang together; under water they do not.
        float bond=m.cohesion*unit*(1+1.5*damp)*(1-wetness);
        p.P=clamp(p.P+1.25*(1/p.J-1-tr)/3,-m.tensile*unit*(1-wetness),3);
        float dP=p.P-was;
        float3x3 E=.5*(p.D+transpose(p.D));
        E[0][0]-=tr/3;E[1][1]-=tr/3;E[2][2]-=tr/3;
        [branch]if(m.mu>0){
            float3x3 T=p.S-.9*E;
            float size=sqrt(dot(T[0],T[0])+dot(T[1],T[1])+dot(T[2],T[2]));
            float limit=1.4142*(m.mu*(1-m.pores*wetness)*max(p.P,0)+bond);
            T*=min(1,limit/max(size,1.e-9));
            p.D+=T-p.S;p.S=T;
        }
        // Mud is thick, water is not.
        p.D-=E*saturate(m.viscosity*(1+20*wetness*(m.mu>0?1:0))*unit/dt);
        p.D[0][0]+=dP;p.D[1][1]+=dP;p.D[2][2]+=dP;
    }
    keep(id,p);
    base=uint3(clamp(floor(g-.5),0,float3(NX-3,NY-3,NZ-3)));f=g-base;
    w[0]=.5*(1.5-f)*(1.5-f);w[1]=.75-(f-1)*(f-1);w[2]=.5*(f-.5)*(f-.5);
    float mass=m.density*p.volume/8,share=p.volume/8;
    float soaked=(p.kind&255u)==WATER?1:.33*p.wet;
    [loop]for(uint q=0;q<27;++q){
        uint3 o=uint3(q%3u,(q/3u)%3u,q/9u);
        float s=w[o.x].x*w[o.y].y*w[o.z].z;
        float3 u=(p.d+mul(p.D,float3(o)-f))*(s*mass);
        uint a=24u*nodeAt(base+o);
        int3 v=int3(round(clamp(u,-60,60)*fixed_));
        grid.InterlockedAdd(a,v.x);grid.InterlockedAdd(a+4u,v.y);grid.InterlockedAdd(a+8u,v.z);
        grid.InterlockedAdd(a+12u,int(round(s*mass*fixed_)));
        grid.InterlockedAdd(a+16u,int(round(s*share*fixed_)));
        grid.InterlockedAdd(a+20u,int(round(s*share*soaked*fixed_)));
    }
}

// Sums into speeds, and the ground: nothing goes in, and what presses on it rubs.
[numthreads(4,4,4)]
void Nodes(uint3 c:SV_DispatchThreadID){
    if(c.x>=NX||c.y>=NY||c.z>=NZ)return;
    uint a=24u*nodeAt(c);
    int4 r=int4(grid.Load4(a));
    if(r.w<=0){grid.Store4(a,0);grid.Store2(a+16u,0);return;}
    float3 u=float3(r.xyz)/float(r.w);
    float2 v=float2(int2(grid.Load2(a+16u)))/fixed_;
    float3 x=origin+float3(c)*dx,n;
    float bed=landAt(x.xz,n);
    if(x.y<bed+.35*dx){
        float in_=dot(u,n);
        if(in_<0){
            float3 t=u-in_*n;
            float slide=length(t),wet=saturate(v.y/max(v.x,1.e-5));
            float rub=.62*(1-.9*saturate((wet-.3)/.5))*-in_;
            u=t*max(0,1-rub/max(slide,1.e-6));
        }
    }
    grid.Store4(a,asuint(float4(u,float(r.w)/fixed_)));
    grid.Store2(a+16u,asuint(v));
}
