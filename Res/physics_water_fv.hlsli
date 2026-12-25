// SI finite volumes. A shared, oriented flux is computed once for each
// face. Both neighbouring threads read precisely the same volume in Depth.
#include "../Physics/PhysicsWaterFlux.h"
#include "../Physics/PhysicsWaterJets.h"
float2 velocityAt(uint i,bool roof) {
    return float2(F(roof?TOP_U+hIn:uIn,i),F(roof?TOP_W+hIn:wIn,i));
}
TraceState traceAt(uint i,bool roof,bool alongX){
    uint v=alongX?uIn:wIn;
    if(roof)v=(alongX?TOP_U:TOP_W)+hIn;
    return StateAt(roof?upperY(i):ground[i],F(roof?OVER+hIn:hIn,i),F(v,i));
}
Discharge facePair(uint i,uint j,bool alongX,bool first,bool last,bool elevated,float sill){
    bool a=hasUpper(i),b=hasUpper(j),leftRoof=elevated&&a,rightRoof=elevated&&b;
    Discharge f=(Discharge)0;
    if(elevated&&!a&&!b)return f;
    TraceState l=traceAt(i,leftRoof,alongX),r=traceAt(j,rightRoof,alongX);
    if(max(l.h,r.h)<=0)return f;
    bool shutL=!leftRoof&&floorSolid(i),shutR=!rightRoof&&floorSolid(j);
    if(shutL||shutR){
        // The portion of the flow above a parapet has its own face.
        float lh=b?min(l.h,max(0,max(upperY(j),sill)-l.bed)):l.h;
        float rh=a?min(r.h,max(0,max(upperY(i),sill)-r.bed)):r.h;
        if(!shutL)f.left=Wall(lh,l.v,gravity);
        if(!shutR)f.right=Wall(rh,-r.v,gravity);
        return f;
    }
    float crest=max(l.bed,r.bed);
    if(!elevated&&a!=b){
        // At an entrance to a covered reach keep the open column's
        // overflow band out of the simultaneous underpass discharge.
        float deck=max(sill,a?upperY(i):upperY(j));
        if(!a)l.h=min(l.h,max(0,deck-l.bed));
        if(!b)r.h=min(r.h,max(0,deck-r.bed));
    }
    if(elevated)crest=max(crest,sill);
    [branch]if(!elevated&&(a||b)){
        uint axis=passage(i)|passage(j);
        if(axis){
            float fraction=CrossesSide(axis,alongX)?0.:.5;
            f=Interface(l.bed,l.h,l.v,r.bed,r.h,r.v,crest,gravity);
            f=TerrainFlux(f,l,r,pitch,gravity);
            return NarrowFace(f,l,r,fraction,gravity);
        }
    }
    if(max(l.h-(crest-l.bed),r.h-(crest-r.bed))<=0){
        f.left=Wall(l.h,l.v,gravity);f.right=Wall(r.h,-r.v,gravity);
        return f;
    }
    // A real overfall has a dry downstream trace above its lip even
    // when there is deep water underneath. Drive the grid and flight
    // from the same critical characteristic.
    [branch]if(elevated){
        float yl=l.bed+l.h,yr=r.bed+r.h;
        if(leftRoof&&l.bed>yr+.08&&yl>crest){
            Lip jet=Launch(yl-crest,l.v,gravity);
            f.q=jet.q;f.left=jet.force;
            return f;
        }
        if(rightRoof&&r.bed>yl+.08&&yr>crest){
            Lip jet=Launch(yr-crest,-r.v,gravity);
            f.q=-jet.q;f.right=jet.force;
            return f;
        }
    }
    // At an actual sill or change of support the stencil ends at this
    // interface. Across open water the CPU and GPU share the same limiter.
    [branch]if(a!=b||(elevated&&sill>max(l.bed,r.bed)+.015)||
        (r.v<l.v&&min(l.h,r.h)>.3*max(l.h,r.h))||max(l.v*l.v,r.v*r.v)<.04*gravity*max(l.h,r.h)){
        f=Interface(l.bed,l.h,l.v,r.bed,r.h,r.v,crest,gravity);
        if(elevated)return f;
        return TerrainFlux(f,l,r,pitch,gravity);
    }
    uint step=alongX?1:nx;
    uint il=first?i:i-step,jr=last?j:j+step;
    if(a!=hasUpper(il)||(!elevated&&floorSolid(il)))il=i;
    if(b!=hasUpper(jr)||(!elevated&&floorSolid(jr)))jr=j;
    f=ReconstructFace(traceAt(il,leftRoof,alongX),l,r,traceAt(jr,rightRoof,alongX),.5*dt/pitch,gravity);
    if(elevated)return f;
    return TerrainFlux(f,l,r,pitch,gravity);
}
// On a pair of uncovered terrain cells the upper face is unused. Route
// the detached part there, so Limit already includes both contributions
// in the same donor budget. Ordinary inclines and supported flow retain
// their original shared face. No second mass path at an overpass.
void breakAtBrink(uint i,uint j,bool alongX,bool first,bool last,float sill,
                  inout Discharge low,inout Discharge high){
    float dz=ground[i]-ground[j];
    [branch]if(abs(dz)<=1.5*pitch||dz*low.q<=0)return;
    if(hasUpper(i)||hasUpper(j)||floorSolid(i)||floorSolid(j))return;
    bool forward=dz>0;
    if(forward?first:last)return;
    uint a=forward?i:j,b=forward?j:i;
    if(sill>ground[a]+.015)return;
    uint previous=forward?i-(j-i):j+(j-i);
    if(hasUpper(previous)||floorSolid(previous))return;
    float grade=TangentDrop(ground[previous],ground[a],pitch);
    float h=F(hIn,a),u=F(alongX?uIn:wIn,a)*(forward?1.:-1.);
    if(h<=.002||u<0.)return;
    Lip trace=Launch(h,u,gravity);
    float tail=F(hIn,b);
    float airborne=DetachedWidth(abs(dz),tail,grade,trace.v,pitch,gravity);
    if(airborne<=0.)return;
    float vn=trace.v*rsqrt(1.+grade*grade);
    float q=trace.h*vn;
    float force=airborne*(q*vn+.5*gravity*(trace.h-h)*(trace.h+h));
    float back=Wall(tail,F(alongX?uIn:wIn,b)*(forward?-1.:1.),gravity)*airborne;
    low.q*=1.-airborne;
    low.left=low.left*(1.-airborne)+(forward?0.:back);
    low.right=low.right*(1.-airborne)+(forward?back:0.);
    high.q=airborne*q*(forward?1.:-1.);
    high.left=forward?force:0.;
    high.right=forward?0.:force;
}
#if defined(CROWN_FLIP)
// AI_NAV_WATER_MUD: how much of the layer is soil, and the slope it stands on.
#include "../Physics/PhysicsWaterMud.h"
float mudAt(uint i){
    float h=F(hIn,i);
    return h>.02?min(MUD_MOST,F(SILT+hIn,i)/h):0;
}
void holdMud(uint i,uint j,inout Discharge f){
    if(hasUpper(i)||hasUpper(j))return;
    float a=ground[i]+F(hIn,i),b=ground[j]+F(hIn,j);
    uint d=a>b?i:j;
    float c=mudAt(d);
    if(c<MUD_FROM)return;
    float2 v=velocityAt(d,false);
    if(dot(v,v)<.0064&&abs(a-b)<pitch*MudHold(c,F(hIn,d),gravity))f=(Discharge)0;
}
#endif
void storeFace(uint i,Discharge f,uint q,uint m){
    S(q,i,f.q);
    // Float16 pair with range extended for high-energy discharges.
    // Water mass stays in float32.
    state.Store(4*(m*cells()+i),packValues(clamp(float2(f.left,f.right)*(1./32.),-65504.,65504.)));
}
[numthreads(8,8,1)]
void Faces(uint3 id:SV_DispatchThreadID){
    uint x,z;
    if(!cell(id.xy,x,z))return;
    uint i=at(x,z);
    reserveWave(i);
    [branch]if(tracing())seedDye(i,uint2(x,z));
    // The inactive ping is landing scratch until Depth consumes it.
    S(LEVEL,i,0); // vertical impact energy until the new stage is committed
    // All previous returns were consumed by Depth. The same word then
    // carried four lip speeds to the mesh. Clear before any new contact.
    state.Store(4*(RETURN*cells()+i),0);
    S(hOut,i,0);S(uOut,i,0);S(wOut,i,0);S(SILT+hOut,i,0);
    S(OVER+hOut,i,0);S(TOP_U+hOut,i,0);S(TOP_W+hOut,i,0);S(SILT_OVER+hOut,i,0);
    Discharge low=(Discharge)0,high=(Discharge)0;
    float2 lip=unpackValues(state.Load(4*(SILLS*cells()+i)));
    if(x+1<nx){
        low=facePair(i,i+1,true,x==0,x+2>=nx,false,lip.x);
        high=facePair(i,i+1,true,x==0,x+2>=nx,true,lip.x);
        breakAtBrink(i,i+1,true,x==0,x+2>=nx,lip.x,low,high);
#if defined(CROWN_FLIP)
        holdMud(i,i+1,low);
#endif
    }
    storeFace(i,low,QX,MOM_X);storeFace(i,high,OVER_X,TOP_MOM_X);
    low=high=(Discharge)0;
    if(z+1<nz){
        low=facePair(i,i+nx,false,z==0,z+2>=nz,false,lip.y);
        high=facePair(i,i+nx,false,z==0,z+2>=nz,true,lip.y);
        breakAtBrink(i,i+nx,false,z==0,z+2>=nz,lip.y,low,high);
#if defined(CROWN_FLIP)
        holdMud(i,i+nx,low);
#endif
    }
    storeFace(i,low,QZ,MOM_Z);storeFace(i,high,OVER_Z,TOP_MOM_Z);
}
float2 outwardSum(uint i,uint x,uint z){
    float2 q=max(0,float2(F(QX,i),F(OVER_X,i)))+max(0,float2(F(QZ,i),F(OVER_Z,i)));
    // Only faces owned by an active cell were written this step.
    // Across the guard ring the same words can still be draw heights
    // or footprint sentinels, not discharges.
    if(x>x0)q+=max(0,-float2(F(QX,i-1),F(OVER_X,i-1)));
    if(z>z0)q+=max(0,-float2(F(QZ,i-nx),F(OVER_Z,i-nx)));
    return q;
}
[numthreads(8,8,1)]
void Limit(uint3 id:SV_DispatchThreadID){
    uint x,z;
    if(!cell(id.xy,x,z))return;
    uint i=at(x,z);
    float2 q=outwardSum(i,x,z);
    if(!hasUpper(i))q=float2(q.x+q.y,0);
    float2 h=float2(F(hIn,i),F(OVER+hIn,i));
    float2 factor=saturate(h*pitch/max(1.e-10,q*dt));
    uint2 k=uint2(factor*65535.);
    state.Store(4*(KF*cells()+i),k.x|(k.y<<16u));
    state.Store(4*(ADVECTED*cells()+i),state.Load(4*(FOAM*cells()+i)));
    S(FOAM,i,0); // upper-layer impact energy, across the MoveFalls barrier
}
float limitAt(uint i,bool roof){
    uint k=state.Load(4*(KF*cells()+i));
    return float(roof?k>>16u:k&65535u)*(1./65535.);
}

// Sparse projected debris. Each record owns exactly one oriented lower
// face of a real breach. This cannot change the water level on its own.
// Both depth updates and all tracers will consume this same discharge.
[numthreads(64,1,1)]
void ScreenFaces(uint3 id:SV_DispatchThreadID){
    uint k=id.x+65535u*64u*id.y;
    if(k>=unused0)return;
    Pour block=pourList[pours+k];
    uint i=(uint)block.centre.x;
    bool alongX=abs(block.centre.y)<1.5;
    uint j=i+(alongX?1u:nx);
    if(i%nx-x0>=wx||i/nx-z0>=wz||j%nx-x0>=wx||j/nx-z0>=wz)return;
    if(floorSolid(i)||floorSolid(j)||sideWall(i,j,alongX))return;
    uint flow=alongX?QX:QZ,pressure=alongX?MOM_X:MOM_Z;
    float q=F(flow,i);
    bool interior=block.radius<0;
    bool leaving=BreachOutlet(interior,block.centre.y,q);
    if(summaryStride!=0){
        // Observation only, after the normal donor limiter. Count the
        // exit once; the inlet of the same throat is not a second exit.
        if(tracing()&&leaving)measureDye(528,abs(q)*limitAt(q>0?i:j,false)*pitch*dt);
        return;
    }
    if(tracing()&&leaving)measureDye(512,abs(q)*pitch*dt);
    [branch]if(block.rate>1.e-5){
        TraceState l=traceAt(i,false,alongX),r=traceAt(j,false,alongX);
        bool narrow=(passage(i)|passage(j))!=0u;
        float surface=min(max(l.bed+l.h,r.bed+r.h),min(underCeiling(i),underCeiling(j)));
        float section=pitch*max(0.,surface-max(l.bed,r.bed));
        float clear;
        [branch]if(interior){
            // unused0 is the number of face descriptors in this dispatch.
            Pour pair=pourList[pours+unused0+uint(-block.radius)-1u];
            clear=SharedClearance(pair.centre.x,pair.centre.y,pair.radius,pair.rate,section,narrow);
        }else clear=Unobstructed(block.radius,block.rate,section,narrow);
        float2 force=unpackValues(state.Load(4*(pressure*cells()+i)))*32.;
        Discharge f;
        f.q=q;f.left=force.x;f.right=force.y;
        f=NarrowFace(f,l,r,clear,gravity);
        storeFace(i,f,flow,pressure);
        q=f.q;
    }
    if(tracing()&&leaving)measureDye(520,abs(q)*pitch*dt);
}
