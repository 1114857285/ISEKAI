// AI_NAV_WATER_SOAK. What the banks exchanged with the flood since the last
// frame (Physics/PhysicsSeepage.h Trade, CrownSeep.inl): water that soaked in
// or came out of a face, the fines of soil that fell apart in the current,
// and the state of the column for the ground shader. One entry per column,
// so every thread owns its fields.
[numthreads(64,1,1)]
void WaterSoak(uint3 id:SV_DispatchThreadID){
    if(!id.x)state.Store4(soakBase(cells()),uint4(x0,z0,1u,0u));
    if(id.x>=pours)return;
    Pour t=pourList[id.x];
    float metres=t.centre.y,mud=t.radius,look=t.rate;
    // Its second word comes as an entry of its own, with ~column.
    bool second=t.centre.x<0;
    uint i=uint(second?-1-t.centre.x:t.centre.x);
    if(i>=cells())return;
    uint2 p=uint2(i%nx,i/nx)-uint2(x0,z0);
    if(look>=0&&all(p<soakSide))state.Store(second?soakFlow(cells(),p):soakWord(cells(),p),uint(look));
    if(second)return;
    float h=F(hIn,i);
    // The particles hold the water of their own columns.
    if(metres!=0&&state.Load(flipColumn(cells(),flipSlot(int2(i%nx,i/nx)))+COL_OWNER)!=i+1u){
        h=max(0.,h+metres);
        S(hIn,i,h);
    }
    // AI_NAV_CROWN_ELEMENTS_SLUSH: crystals in the water. `mud` is how near it is
    // to setting, in 255ths, and behind the point what is left of the speed.
    [branch]if(look<-3.5){
        float left=frac(mud),share=floor(mud)*(1./255.);
        S(uIn,i,F(uIn,i)*left);S(wIn,i,F(wIn,i)*left);
        float2 foam=unpackValues(state.Load(4*(FOAM*cells()+i)));
        foam.x=max(foam.x,saturate(1.25*share)*smoothstep(.02,.10,h));
        state.Store(4*(FOAM*cells()+i),packValues(foam));
        return;
    }
    // AI_NAV_WATER_MUD: soil that went into the flow with its water, or came to
    // rest and left it. `metres` is the whole of it.
    [branch]if(look<-2){
        S(SILT+hIn,i,clamp(F(SILT+hIn,i)+mud,0,MUD_MOST*h));
        return;
    }
    [branch]if(mud>0){
        // Water carries no more than a thin slurry. The rest lies on the
        // bed, where the current picks it up again (RESERVE).
        float c=F(SILT+hIn,i),taken=min(mud,max(0.,.35*h-c));
        S(SILT+hIn,i,c+taken);
        S(RESERVE,i,min(.35,F(RESERVE,i)+mud-taken));
    }
}
