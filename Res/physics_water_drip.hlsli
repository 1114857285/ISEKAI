// AI_NAV_WATER_NEAR_WAVES: a landing inside the window writes a smooth
// cavity with a raised rim (no net displacement) into the vertical speed of
// the 5 cm grid. Its radius follows the parcel and spans several cells: an
// impulse in one cell only excites grid noise. Returns whether it landed there.
#if defined(CROWN_FLIP)
// AI_NAV_WATER_BASE. The one way to push the water: a crater with a raised
// rim, as a rise in m/s, without any net volume. A wide one has the shape of
// a real crater, (1 - 2 s^2) with a sharp rim, which holds every wavelength
// from its own width down: broad rings run ahead, finer ones follow.
bool pushWater(float2 pos,float radius,float speed){
    uint4 head=state.Load4(swellBase(cells()));
    if(!head.x)return false;
    float dx=asfloat(head.w);
    int2 w=int2(floor(pos/dx)),o=int2(asint(head.y),asint(head.z));
    int reach=int(ceil((radius>.4?1.1:2.3)*radius/dx));
    if(any(w<o+reach)||any(w>=o+int(swellSide)-reach))return false;
    [loop]for(int z=-reach;z<=reach;++z)[loop]for(int x=-reach;x<=reach;++x){
        float2 d=((float2(w+int2(x,z))+.5)*dx-pos)/radius;
        float s=dot(d,d),form=radius>.4?(1-2*s)*smoothstep(1+dx/radius,1-dx/radius,sqrt(s)):(1-s)*exp(-s);
        int k=(int)round(-kickScale*speed*form);
        uint2 q=uint2(w+int2(x,z))&(swellSide-1u);
        uint ignored;
        if(k)state.InterlockedAdd(swellKick(cells(),q.x+swellSide*q.y),asuint(k),ignored);
    }
    return true;
}
#endif
#if defined(CROWN_FLIP)
// White water on the base, `air` of it (AI_NAV_WATER_AIR), over a disk.
void whitenBase(float2 pos,float radius,float air){
    uint4 head=state.Load4(swellBase(cells()));
    if(!head.x||air<.05)return;
    float dx=asfloat(head.w);
    int2 w=int2(floor(pos/dx)),o=int2(asint(head.y),asint(head.z));
    int reach=min(6,int(ceil(radius/dx)));
    if(any(w<o+reach)||any(w>=o+int(swellSide)-reach))return;
    [loop]for(int z=-reach;z<=reach;++z)[loop]for(int x=-reach;x<=reach;++x){
        float part=air*saturate(1.6-1.6*length(float2(x,z))/(reach+.5));
        uint2 q=uint2(w+int2(x,z))&(swellSide-1u);
        uint how=uint(255*saturate(part)),ignored;
        if(how)state.InterlockedMax(swellFroth(cells(),q.x+swellSide*q.y),(how<<16u)|32768u,ignored);
    }
}
#endif
bool nearSplash(float2 pos,float volume,float down){
#if defined(CROWN_FLIP)
    if(down>0&&volume>0){
        // The crater is wider than the lump that made it. A few percent of
        // the kinetic energy leaves as waves.
        float r=clamp(1.7*pow(.2387324*volume,1./3.),.13,2.5);
        if(pushWater(pos,r,min(1.6,.09*down*sqrt(volume/(r*r*r)))))return true;
    }
#endif
    uint4 head=state.Load4(nearBase(cells()));
    if(!head.x||down<=0||volume<=0)return false;
    float dx=asfloat(head.w);
    int2 w=int2(floor(pos/dx)),o=int2(asint(head.y),asint(head.z));
    if(any(w<o+8)||any(w>=o+int(nearSide)-8))return false;
    float radius=clamp(1.6*pow(.2387324*volume,1./3.),2.4*dx,3.*dx);
    // A few percent of the kinetic energy leaves as waves; steeper
    // cavities than the linear grid can carry are capped.
    float speed=min(.7,.09*down*sqrt(volume/(radius*radius*radius)));
    int reach=min(7,int(ceil(2.3*radius/dx)));
    [loop]for(int z=-reach;z<=reach;++z)[loop]for(int x=-reach;x<=reach;++x){
        float2 d=((float2(w+int2(x,z))+.5)*dx-pos)/radius;
        float s=dot(d,d);
        int k=(int)round(-kickScale*speed*(1-s)*exp(-s));
        uint ignored;
        if(k)state.InterlockedAdd(nearCell(cells(),2u,nearSlot(w+int2(x,z))),asuint(k),ignored);
    }
    return true;
}
