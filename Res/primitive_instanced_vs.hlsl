/*
Interview Review Notes / 面接レビュー注釈
JP: この shader は最終画面だけでなく、AI が参照する visual evidence の品質にも影響します。
EN: This shader affects not only the final image but also the visual evidence consumed by AI review.
Focus: render shader.
*/
struct PrimitiveVertex {
	float3 position : POSITION;
	float3 normal : NORMAL;
	float4 tangent : TANGENT;
	float2 texcoord : TEXCOORD0;
	float4 instanceWorld0 : INSTANCEWORLD0;
	float4 instanceWorld1 : INSTANCEWORLD1;
	float4 instanceWorld2 : INSTANCEWORLD2;
	float4 instanceWorld3 : INSTANCEWORLD3;
	float4 instanceNormal0 : INSTANCENORMAL0;
	float4 instanceNormal1 : INSTANCENORMAL1;
	float4 instanceNormal2 : INSTANCENORMAL2;
	float4 instanceNormal3 : INSTANCENORMAL3;
	float4 instanceColor : INSTANCECOLOR0;
	float4 instanceMaterial : INSTANCEMATERIAL0;
	float4 instanceTextureTransform : INSTANCETEXFORM0;
	float4 instanceTextureClampRect : INSTANCETEXCLAMP0;
	float4 instanceSurfaceStain : INSTANCESTAIN0;
#if defined(CROWN_FRONT_FACES)
	uint vertexId : SV_VertexID;
#endif
};

struct PrimitiveVertexOutput {
	float4 position : SV_POSITION;
	float3 normalWS : NORMAL;
	float3 positionWS : TEXCOORD0;
	float2 texcoord : TEXCOORD1;
	float3 localPosition : TEXCOORD2;
	float4 material : TEXCOORD3;
	float4 textureTransform : TEXCOORD4;
	float4 tangentWS : TEXCOORD5;
	float4 textureUvClampRect : TEXCOORD6;
	float4 surfaceStain : TEXCOORD7;
	float4 color : COLOR0;
};

cbuffer PrimitiveFrameConstants : register(b0) {
	float4x4 ProjectionMatrix;
	float4x4 ViewMatrix;
	float4 CameraPosition;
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

#if defined(CROWN_FRONT_FACES)
// AI_NAV_CROWN_FRONT_FACES. A box shows at most one face per axis, the one
// whose outside holds the eye. The index stream draws three quads (ids
// 0..11, one per axis) and degenerate triangles; this rebuilds each id as
// the corner of the facing quad, with the attributes BuildCube gives it, so
// the triangles are those the full cube would rasterize. Faces behind the
// eye on both sides of a slab are back-facing either way.
static const float3 kCubeCorner[24]={
	float3(-.5,-.5,-.5),float3(-.5,.5,-.5),float3(.5,.5,-.5),float3(.5,-.5,-.5),
	float3(.5,-.5,.5),float3(.5,.5,.5),float3(-.5,.5,.5),float3(-.5,-.5,.5),
	float3(-.5,-.5,.5),float3(-.5,.5,.5),float3(-.5,.5,-.5),float3(-.5,-.5,-.5),
	float3(.5,-.5,-.5),float3(.5,.5,-.5),float3(.5,.5,.5),float3(.5,-.5,.5),
	float3(-.5,.5,-.5),float3(-.5,.5,.5),float3(.5,.5,.5),float3(.5,.5,-.5),
	float3(-.5,-.5,.5),float3(-.5,-.5,-.5),float3(.5,-.5,-.5),float3(.5,-.5,.5)};
static const float3 kCubeNormal[6]={float3(0,0,-1),float3(0,0,1),float3(-1,0,0),float3(1,0,0),float3(0,1,0),float3(0,-1,0)};
static const float4 kCubeTangent[6]={float4(1,0,0,1),float4(-1,0,0,1),float4(0,0,-1,1),float4(0,0,1,1),float4(1,0,0,1),float4(1,0,0,1)};
static const float2 kCubeUv[4]={float2(0,1),float2(0,0),float2(1,0),float2(1,1)};
void CrownFrontFace(inout PrimitiveVertex v) {
	const float3 X=v.instanceWorld0.xyz,Y=v.instanceWorld1.xyz,Z=v.instanceWorld2.xyz;
	const float3 d=CameraPosition.xyz-v.instanceWorld3.xyz;
	const float3 eye=float3(dot(d,cross(Y,Z)),dot(d,cross(Z,X)),dot(d,cross(X,Y)))*rcp(dot(X,cross(Y,Z)));
	const uint slot=min(v.vertexId>>2,2u),corner=v.vertexId&3u;
	const uint face=slot==0u?(eye.z>0?1u:0u):slot==1u?(eye.x>0?3u:2u):(eye.y>0?4u:5u);
	v.position=kCubeCorner[face*4u+corner];
	v.normal=kCubeNormal[face];
	v.tangent=kCubeTangent[face];
	v.texcoord=kCubeUv[corner];
}
#endif
PrimitiveVertexOutput main(PrimitiveVertex input) {
	PrimitiveVertexOutput output;
#if defined(CROWN_FRONT_FACES)
	CrownFrontFace(input);
#endif
	// The legacy per-object CBV path uploads DirectX row-major matrices into
	// HLSL's default column-major cbuffer layout. Transpose instance rows here
	// so instanced draws produce the same transform convention.
	float4x4 worldMatrix = transpose(float4x4(
		input.instanceWorld0,
		input.instanceWorld1,
		input.instanceWorld2,
		input.instanceWorld3));
	float4x4 normalWorldMatrix = transpose(float4x4(
		input.instanceNormal0,
		input.instanceNormal1,
		input.instanceNormal2,
		input.instanceNormal3));
	float4 worldPosition = mul(worldMatrix, float4(input.position, 1.0f));
	float3 localNormal=input.normal;
	float3 tint=input.instanceColor.rgb;
	float4 finish=input.instanceMaterial;
	[branch] if(input.instanceWorld3.w==2) {
		// A radial sector spans two rings. Evaluate position and the
		// inverse transpose of its differential in this material frame.
		float3 k=worldMatrix[3].xyz;
		float3 v=input.position;
		float a=max(.0001f,1.f+k.x*v.y+k.y*v.z);
		float3 local=float3(v.x*a,v.y,v.z+k.z*v.y);
		worldPosition=float4(mul((float3x3)worldMatrix,local)+input.instanceWorld3.xyz,1);
		localNormal.x/=a;
		localNormal.z-=v.x*k.y*localNormal.x;
		localNormal.y-=v.x*k.x*localNormal.x+k.z*localNormal.z;
	}else [branch] if(input.instanceWorld3.w<0) {
		float3 grid=fractureGrid(input.position,input.normal);
		const bool sliced=input.instanceWorld3.w<-2.e7f;
		const float3 size=float3(length(input.instanceWorld0.xyz),length(input.instanceWorld1.xyz),length(input.instanceWorld2.xyz));
		float3 local=sliced?sliceCorner(grid,worldMatrix[3],size):fractureCorner(grid,worldMatrix[3]);
		worldPosition=float4(mul((float3x3)worldMatrix,local)+input.instanceWorld3.xyz,1);
		// The two adjacent corners give the derivatives of the bent quad.
		float3 a=abs(input.normal.zxy),b=abs(input.normal.yzx);
		float3 ga=grid-2.f*grid*a,gb=grid-2.f*grid*b;
		float3 da=(sliced?sliceCorner(ga,worldMatrix[3],size):fractureCorner(ga,worldMatrix[3]))-local;
		float3 db=(sliced?sliceCorner(gb,worldMatrix[3],size):fractureCorner(gb,worldMatrix[3]))-local;
		localNormal=cross(da,db)*(4.f*dot(grid,a)*dot(grid,b)*dot(input.normal,1));
		uint face=(uint)dot(abs(input.normal),float3(0,2,4))+(dot(input.normal,1)>0?1u:0u);
		if(((uint)input.instanceNormal3.x & (1u<<face))!=0u) {
			// Exposed cores have a stable mineral tint in the material frame.
			// Suppress the world-grid finish on the moving interior only.
			bool stone=((uint)finish.w & 512u)!=0u;
			float grain=frac(dot(local-grid,float3(11,7,19)));
			tint*=stone ? float3(.39f,.342f,.308f)*(.77f+.36f*grain) : .73f+.16f*grain;
			finish.y=max(finish.y,stone?.94f:.67f);
			if(stone)finish.w=0;
		}
	}
	float4 viewPosition = mul(ViewMatrix, worldPosition);
	output.position = mul(ProjectionMatrix, viewPosition);
	[branch] if(input.instanceWorld3.w<0) {
		// AI_NAV_PHYSICS_RENDER_INTERIOR. fracture_skin Fragments marks faces
		// shared with a same-owner cell of the same tile in bits 8..13. Such
		// a face is enclosed by its own body. Every vertex of it goes to one
		// point outside the clip volume, so its two triangles are discarded
		// before rasterisation in the depth prepass and colour pass alike.
		uint face=(uint)dot(abs(input.normal),float3(0,2,4))+(dot(input.normal,1)>0?1u:0u);
		if(((uint)input.instanceNormal3.x & (256u<<face))!=0u) output.position=float4(2.f,2.f,2.f,1.f);
	}
	output.positionWS = worldPosition.xyz;
	output.normalWS = normalize(mul(normalWorldMatrix, float4(localNormal, 0.0f)).xyz);
#if defined(ISEKAI_CROWN_OPAQUE)
	// The material frame follows detached pieces. There is no UV normal
	// atlas, painted stream or dye channel on these procedural materials.
	output.textureTransform = input.instanceTextureTransform;
	output.tangentWS = float4(1,0,0,1);
#else
	uint flags = (uint)(input.instanceMaterial.w + 0.5f);
	output.textureTransform = input.instanceTextureTransform;
	if ((flags & 0x203C00u) != 0u) {
		// Normal covectors use inverse-transpose; UV tangents are transformed
		// as directions. This matters on a squash/stretch slime and posed limbs.
		float3 tangent = mul(worldMatrix, float4(input.tangent.xyz, 0.0f)).xyz;
		float3 bitangent = mul(worldMatrix, float4(cross(input.normal,input.tangent.xyz)*input.tangent.w,0.0f)).xyz;
		float orientation = dot(cross(input.instanceWorld0.xyz,input.instanceWorld1.xyz),input.instanceWorld2.xyz) < 0.0f ? -1.0f : 1.0f;
		output.tangentWS = float4(normalize(tangent),input.tangent.w*orientation);
		// The normalized mesh chart is not the world size of the panel. Transform
		// both chart directions; a long/skinny limb cannot stretch a weave cell.
		float metersU=length(tangent);
		bool cylinderWall = (flags & 0x20000u) != 0u && abs(input.normal.y)<0.5f;
		if(cylinderWall) {
			// Arc length is integrated around the full wrap. Use the ellipse
			// circumference for non-circular handles rather than local tangent size.
			float a=length(input.instanceWorld0.xyz)*0.5f;
			float b=length(input.instanceWorld2.xyz)*0.5f;
			metersU=3.14159265f*(3.0f*(a+b)-sqrt(max(0.0f,(3.0f*a+b)*(a+3.0f*b))));
		}
		// Preserve the signed face chart: +Z is front, -Z is back, ±X are sides.
		output.textureTransform=float4(metersU,length(bitangent),abs(input.normal.y)<0.25f ? 1.0f : 0.0f,input.normal.z);
	} else {
		output.tangentWS = float4(normalize(mul(normalWorldMatrix, float4(input.tangent.xyz, 0.0f)).xyz), input.tangent.w);
	}
#endif
	output.texcoord = input.texcoord;
	output.localPosition = input.position;
	output.material = finish;
	output.textureUvClampRect = input.instanceTextureClampRect;
	output.surfaceStain = input.instanceSurfaceStain;
	output.color = input.instanceColor;
	output.color.rgb = tint;
#if !defined(ISEKAI_CROWN_OPAQUE)
	// TrialArt: painted geometry has no normal chart. Signed tangent codes
	// outside the ordinary +/-1 range identify the dedicated dye stream.
	if (input.tangent.w <= -4.0f) {
		const float dye = -4.0f - input.tangent.w;
		output.color.rgb = input.tangent.rgb * (dye == 1.0f ? input.instanceColor.rgb :
			(dye == 2.0f ? input.instanceSurfaceStain.rgb : float3(1,1,1)));
		output.textureTransform = float4(1,1,0,0);
		output.surfaceStain = 0;
		output.tangentWS = float4(1,0,0,input.tangent.w);
		output.material.w = (float)(flags & 0xC00000u);
	}
#endif
	return output;
}
