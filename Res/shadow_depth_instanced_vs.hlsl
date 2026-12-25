/*
Interview Review Notes / 面接レビュー注釈
JP: Shadow shader は形状の読みやすさに影響します。AI visual validation では影による遮蔽も確認対象です。
EN: Shadow shader affects shape readability; AI visual validation also checks shadow occlusion.
Focus: shadow shader.
*/
struct ShadowInstancedVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float4 tangent : TANGENT;
	float2 texcoord : TEXCOORD0;
	float4 instanceWorld0 : INSTANCEWORLD0;
	float4 instanceWorld1 : INSTANCEWORLD1;
	float4 instanceWorld2 : INSTANCEWORLD2;
	float4 instanceWorld3 : INSTANCEWORLD3;
};

cbuffer ShadowFrameConstants : register(b0) {
	float4x4 LightViewProjection;
	float4 LightDirection;
	float4 ShadowParams;
};

// FractureSkin stores 8 signed xyz offsets in the affine row. Keep this
// decoder identical in both instanced VS files (no runtime include handler).
float3 fractureGrid(float3 v,float3 normal) {
	// Opposite cube faces originally triangulate opposite diagonals.
	// Rotate the positive face chart one corner so the contact triangles fit.
	return dot(normal,1)>0 ? cross(normal,v)+normal*.5f : v;
}
// AI_NAV_FRACTURE_SLICE. The way out of the cut, in the axes of the box, and a
// direction across it by one angle: the axis of a hole.
float3 sliceWay(uint bits){
	float2 e=float2(bits&4095u,(bits>>12u)&4095u)*(2.f/4095.f)-1.f;
	float3 n=float3(e.x,1.f-abs(e.x)-abs(e.y),e.y);
	float t=saturate(-n.y);
	n.xz+=float2(n.x>=0?-t:t,n.z>=0?-t:t);
	return normalize(n);
}
void sliceFrame(float3 n,out float3 a,out float3 b){
	a=normalize(cross(n,abs(n.y)<.9f?float3(0,1,0):float3(1,0,0)));
	b=cross(n,a);
}
// A corner beside a clean cut lies on it. On a side of the tile it stays in that
// side, or the wall outside would bend.
float3 sliceCorner(float3 v,float4 words,float3 size) {
	uint marks=(uint)words.z,bend=marks>>14u;
	uint3 side=(uint3)(v>0);
	if(((marks>>(side.x+2u*side.y+4u*side.z))&1u)==0u)return v;
	float3 n=sliceWay((uint)words.x);
	float3 loose=1-(float3)((marks>>(8u+uint3(0,2,4)+side))&1u);
	float3 p=v*size;
	[branch]if(bend==0u){
		float3 m=n*loose;
		float k=dot(m,m);
		return k<.12f?v:v-m*((dot(n,p)+words.y)/k)/max(size,.0001f);
	}
	// AI_NAV_FRACTURE_HOLE: a ball, or a bore about an axis across the way out.
	float radius=.25f*exp2(bend*(8.f/1023.f));
	uint turn=(uint)((-words.w-33554432.f)*.25f+.5f);
	float3 axis=0;
	if(turn){
		float3 a,b;
		sliceFrame(n,a,b);
		float angle=(turn-1u)*(3.14159265f/4094.f);
		axis=cos(angle)*a+sin(angle)*b;
	}
	float3 centre=-n*(radius+words.y);
	[unroll]for(uint j=0;j<4u;++j){
		float3 q=p-centre;
		q-=axis*dot(axis,q);
		float l=max(.001f,length(q));
		float3 m=q/l*loose;
		p-=m*((l-radius)/max(.12f,dot(m,m)));
	}
	return p/max(size,.0001f);
}
float3 fractureCorner(float3 v,float4 words) {
	float2 pair=v.z>0 ? words.zw : words.xy;
	uint bits=((uint)(-(v.y>0 ? pair.y : pair.x))-1u)>>(v.x>0 ? 12u : 0u);
	return v+((float3)((bits>>uint3(0,4,8))&15u)-8.f)*(1.f/24.f);
}

float4 main(ShadowInstancedVertex input) : SV_POSITION {
	// Match the non-instanced shadow path: row-major CPU matrices reach HLSL
	// cbuffers effectively transposed, so transpose vertex-buffer instance rows.
	float4x4 worldMatrix = transpose(float4x4(
		input.instanceWorld0,
		input.instanceWorld1,
		input.instanceWorld2,
		input.instanceWorld3));
	float4 worldPosition = mul(worldMatrix, float4(input.position, 1.0f));
	[branch] if(input.instanceWorld3.w==2) {
		float3 k=worldMatrix[3].xyz;
		float3 v=input.position;
		float a=max(.0001f,1.f+k.x*v.y+k.y*v.z);
		float3 local=float3(v.x*a,v.y,v.z+k.z*v.y);
		worldPosition=float4(mul((float3x3)worldMatrix,local)+input.instanceWorld3.xyz,1);
	}else [branch] if(input.instanceWorld3.w<0) {
		float3 grid=fractureGrid(input.position,input.normal);
		float3 local=input.instanceWorld3.w<-2.e7f?sliceCorner(grid,worldMatrix[3],float3(length(input.instanceWorld0.xyz),length(input.instanceWorld1.xyz),length(input.instanceWorld2.xyz))):fractureCorner(grid,worldMatrix[3]);
		worldPosition=float4(mul((float3x3)worldMatrix,local)+input.instanceWorld3.xyz,1);
	}
	return mul(LightViewProjection, worldPosition);
}
