// AI_NAV_WATER_DRAPE_MESH. The falling surface of crown_drape.hlsli through a
// mesh shader (shader model 6.5, test build). DrapeVS worked out every corner
// of every triangle by itself: 108 for a square that has 28 points, each with
// four knots read from memory and, near the edge, two pieces of the lake. A
// group here reads the six knots of two squares once and makes each point once.
// Two squares that are out of view, or not there, cost no point at all.
// Same points, same normals: only who works them out is different.
#define CROWN_WATER_LAYERS 1
#define CROWN_WATER_STRIP 1
#define CROWN_NEAR_WAVES 1
#define CROWN_FLIP 1
#include "crown_ground.hlsl"

static const uint pointsAcross=drapeAcross+1u,outerPoints=pointsAcross*(drapeDown+1u),outerFaces=2u*drapeAcross*drapeDown;
static const uint squarePoints=outerPoints+4u,squareFaces=outerFaces+2u;       // its back is one square
groupshared Knot knots[6];
groupshared Rim rims[3];

bool knotsSeen(){
    float wide=3;
    uint k,s;
    [unroll]for(k=0u;k<6u;++k)wide=max(wide,3+abs(knots[k].half_)+abs(knots[k].rise));
    [unroll]for(s=0u;s<5u;++s){
        float4 side=s<4u?VP[3]+((s&1u)?-1.:1.)*VP[s>>1u]:VP[3];
        float most=-1.e9;
        [unroll]for(k=0u;k<6u;++k)if(knots[k].inside>=-.5)most=max(most,dot(side,float4(knots[k].p,1)));
        if(most<-wide*length(side.xyz))return false;
    }
    return true;
}
[numthreads(64,1,1)]
[outputtopology("triangle")]
void DrapeMS(uint3 group:SV_GroupID,uint lane:SV_GroupIndex,out vertices DrapeVertex points[2u*squarePoints],out indices uint3 faces[2u*squareFaces]){
    uint word=water.Load(drapeStrip(extent.x*extent.y,group.y)),j=word&0xffffu,row=(word>>16u)+group.x,k;
    [branch]if(lane<6u){
        Knot one=(Knot)0;
        one.inside=-1;
        if(row+1u<drapeTall)one=knotAt(drapeAt(extent.x*extent.y,j,row+lane/3u,lane%3u));
        knots[lane]=one;
    }
    GroupMemoryBarrierWithGroupSync();
    bool left=min(min(knots[0].inside,knots[1].inside),min(knots[3].inside,knots[4].inside))>=-.5;
    bool right=min(min(knots[1].inside,knots[2].inside),min(knots[4].inside,knots[5].inside))>=-.5;
    uint squares=(left?1u:0u)+(right?1u:0u);
    [branch]if(squares&&!knotsSeen())squares=0u;
    float young=min(knots[0].age,min(knots[1].age,knots[2].age));
    [branch]if(lane<3u){
        Rim rim=(Rim)0;
        if(squares&&young<.75)rim=rimAt(j,lane);
        rims[lane]=rim;
    }
    GroupMemoryBarrierWithGroupSync();
    SetMeshOutputCounts(squares*squarePoints,squares*squareFaces);
    [branch]if(lane<squares*squarePoints){
        uint c=left?lane/squarePoints:1u,i=lane%squarePoints;
        bool outer=i<outerPoints;
        float2 w=outer?float2(i%pointsAcross,i/pointsAcross)/float2(drapeAcross,drapeDown):float2((i-outerPoints)&1u,(i-outerPoints)>>1u);
        Knot four[4]={knots[c],knots[c+1u],knots[c+3u],knots[c+4u]};
        float3 joint=0;
        [branch]if(outer&&drapeAge(four,w)<.75)joint=jointOf(rims[c],rims[c+1u],w.x);
        points[lane]=drapePoint(four,w,outer,joint);
    }
    for(k=lane;k<squares*squareFaces;k+=64u){
        uint base=k/squareFaces*squarePoints,f=k%squareFaces,at,wide=pointsAcross;
        if(f<outerFaces)at=(f>>1u)%drapeAcross+(f>>1u)/drapeAcross*pointsAcross;
        else{at=outerPoints;wide=2u;}
        at+=base;
        faces[k]=(f&1u)?uint3(at+1u,at+wide+1u,at+wide):uint3(at,at+1u,at+wide);
    }
}
