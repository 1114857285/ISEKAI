// Room-clipped architectural visibility plus opt-in six-face mesh shadow maps.
// Current raster shadow scope: opaque primitive and glTF casters, including skinning.
// Buffers are current native opaque boxes; room clipping deliberately excludes
// portal spill. Normal bias affects the segment start, not lighting distance.
bool FixtureSegmentBlocked(float3 p,float3 light,float3 lo,float3 hi) {
    float3 d=light-p;
    float enter=0.001, leave=0.999;
    [unroll] for(uint a=0;a<3;a++) {
        if(abs(d[a])<0.000001) {if(p[a]<lo[a]||p[a]>hi[a])return false;}
        else {float t0=(lo[a]-p[a])/d[a],t1=(hi[a]-p[a])/d[a];
            enter=max(enter,min(t0,t1));leave=min(leave,max(t0,t1));
            if(enter>leave)return false;}
    }
    return enter<=leave;
}
float FixtureMeshShadow(uint i,float3 p,float3 normal,float3 light) {
    float4 info=GetFixtureShadowInfo(i);if(info.w<.5)return 1;
    float3 d=p-light, a=abs(d);uint f;
    if(a.x>=a.y && a.x>=a.z)f=d.x>=0?0:1;
    else if(a.y>=a.z)f=d.y>=0?2:3;
    else f=d.z>=0?4:5;
    float4 clip=FixtureShadowProject((uint)info.x+f,p+normal*.008);
    if(clip.w<=info.z)return 1;
    float3 ndc=clip.xyz/clip.w;
    float2 uv=ndc.xy*float2(.5,-.5)+.5;
    if(any(uv<0)||any(uv>1)||ndc.z>1)return 1;
    // Bias in world space along the dominant face, not a constant NDC leak.
    float4 biased=FixtureShadowProject((uint)info.x+f,p-normal*0+normalize(light-p)*.008+normal*.008);
    float depth=biased.z/biased.w;
    return ShadowMap.SampleCmpLevelZero(ShadowSampler,float3(uv,info.y+f),depth);
}
bool FixtureReceiverContains(uint i,float3 position) {
    float4 lo=GetFixtureRoomMin(i), hi=GetFixtureRoomMax(i);
    if(any(position<lo.xyz-0.003)||any(position>hi.xyz+0.003))return false;
    uint count=(uint)clamp(GetFixtureReceiverMin(i*16).w,0,16);
    if(count==0)return true; // Existing single-box fixtures retain their domain.
    [loop] for(uint b=0;b<count;b++) {
        uint j=i*16+b;
        if(all(position>=GetFixtureReceiverMin(j).xyz-0.003)&&
           all(position<=GetFixtureReceiverMax(j).xyz+0.003))return true;
    }
    return false;
}
// Presentation belongs to real receiver patches, not the light radius or visibility.
// Disabled fixtures retain zero-emission slots, so on/off does not change this domain.
float FixturePresentationSuppression(float3 position) {
    float suppression=saturate(PointLightParams.w);
    if(suppression<=0)return 0;
    uint count=(uint)clamp(PointLightParams.x,0,16);
    [loop] for(uint i=0;i<count;i++) {
        if(GetFixtureRoomMin(i).w>=0.5 && FixtureReceiverContains(i,position))return suppression;
    }
    return 0;
}
float2 FixtureEnvironmentScale(float3 position,float2 environmentScale) {
    if(FixturePresentationSuppression(position)>0)return float2(0.06,0.10);
    return max(environmentScale,float2(0,0));
}
float FixtureVisibility(uint i,float3 position,float3 normal,float3 light) {
    float4 lo=GetFixtureRoomMin(i), hi=GetFixtureRoomMax(i);
    if(lo.w<0.5)return 1;
    // Clamp receiver ownership at the actual room surfaces, no light sphere hack.
    if(!FixtureReceiverContains(i,position))return 0;
    uint count=(uint)clamp(hi.w,0,24);
    float3 p=position+normal*0.006;
    [loop] for(uint b=0;b<count;b++) {
        uint j=i*24+b;
        if(FixtureSegmentBlocked(p,light,GetFixtureBlockerMin(j).xyz,GetFixtureBlockerMax(j).xyz))return 0;
    }
    return FixtureMeshShadow(i,position,normal,light);
}
