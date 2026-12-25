// ISEKAI / Dawn. Ninety seconds; the wind oscillator below makes two cycles.
// Row-vector convention for DirectXMath. Positions are world metres until project().
cbuffer Lens : register(b0) {
    row_major float4x4 view;
    row_major float4x4 shadow;
    float4 eyeTime, right, up, forward, sun, viewport, focus, controls, counts;
    float4 fires[8];
    row_major float4x4 fixtures[192];
    row_major float4x4 bones[256];
    float4 theatre,steel,nock,strike,palm;
    float4 ward,arrowAxis,knock,flare;
    float4 sweep[7];
    float4 dash[9],blade[25],hilt[25],stone,contact,wake[10];
}
Texture2D<float> sunDepth : register(t0);
Texture2D hdr : register(t1);
Texture2D ink : register(t2);
Texture2D seal : register(t5);
Texture2D fabric : register(t6);
Texture2D normalChart : register(t7);
Texture2D response : register(t8);
Texture2D walls : register(t9);
Texture2D stoneRelief : register(t10);
Texture2D stoneFinish : register(t11);
Texture2D couture : register(t12);
struct Influence {uint4 joint; float4 weight;};
StructuredBuffer<Influence> castLinks : register(t13);
SamplerState film : register(s0);
SamplerComparisonState depthFilter : register(s1);
static const float tau = 6.2831853;
#define NOW eyeTime.w
#define W (NOW*(tau/45.))
float hash(float p) {
    float3 s=frac(p*float3(.1031,.103,.0973));
    s+=dot(s,s.yzx+33.33);
    return frac((s.x+s.y)*s.z);
}
float hash2(float2 p) {
    float3 s=frac(p.xyx*float3(.1031,.103,.0973));
    s+=dot(s,s.yzx+33.33);
    return frac((s.x+s.y)*s.z);
}
float noise(float2 p) {
    float2 b=floor(p), a=frac(p);
    a=a*a*(3-2*a);
    return lerp(lerp(hash2(b),hash2(b+float2(1,0)),a.x),
        lerp(hash2(b+float2(0,1)),hash2(b+1),a.x),a.y);
}
float fbm(float2 p) {
    float v=0, s=.53;
    [unroll] for(int k=0;k<5;k++) {
        v+=s*noise(p);
        p=float2(1.7*p.x+1.24*p.y,1.7*p.y-1.24*p.x)+5.6; s*=.5;
    }
    return v;
}
float2 turn(float2 p,float angle) {
    float c=cos(angle),s=sin(angle);
    return float2(c*p.x-s*p.y,s*p.x+c*p.y);
}
#include "Vow.hlsli"
float3 livery(float faction) {return lerp(float3(.044,.315,.415),float3(.58,.045,.064),faction);}
struct Screen {float4 pos:SV_Position;float2 uv:TEXCOORD0;};
Screen ScreenVS(uint id:SV_VertexID) {
    Screen o;
    o.uv=float2((id<<1)&2,id&2);
    o.pos=float4(o.uv*float2(2,-2)+float2(-1,1),0,1);
    return o;
}
float3 ray(float2 uv) {
    float2 p=(uv-.5)*float2(2*right.w,-2)*up.w;
    return normalize(forward.xyz+p.x*right.xyz+p.y*up.xyz);
}
float3 atmosphere(float3 d) {
    float towards=saturate(dot(d,sun.xyz));
    float h=saturate(d.y*.96);
    float3 farColor=lerp(float3(.98,.45,.33),float3(2.05,1.01,.47),pow(towards,5));
    float3 c=lerp(farColor,float3(.30,.225,.42),smoothstep(-.08,.37,h));
    c=lerp(c,float3(.025,.069,.177),smoothstep(.19,.67,h));
    return c+float3(1.4,.55,.11)*pow(towards,67);
}
float4 SkyPS(Screen s):SV_Target {
    float3 d=ray(s.uv);
    float cosA=saturate(dot(d,sun.xyz)), rad=length(d-sun.xyz);
    float3 c=atmosphere(d);
    float2 p=d.xz/(.17+abs(d.y))*float2(1.8,3.1);
    p+=.21*float2(sin(W),cos(W));
    float n=fbm(p+.35*fbm(p*1.6));
    float clouds=smoothstep(.422,.65,n)*smoothstep(.035,.23,d.y);
    float3 lining=lerp(float3(1.3,.61,.363),float3(.30,.19,.32),smoothstep(.48,.7,n));
    c=lerp(c,lining*(.56+pow(cosA,12)),clouds*.78);
    c+=(1-.74*clouds)*float3(1,.64,.245)*
        (3.7*exp(-rad*15)+8*(1-smoothstep(.033,.0345,rad)));
    if(theatre.x>=0)c=twilight(c,d);
    return float4(c,1);
}
struct Vertex {
    float3 pos:POSITION;
    float3 norm:NORMAL;
    float2 uv:TEXCOORD0;
    float4 color:COLOR0;
    float4 tag:TEXCOORD1;
};
struct Body {
    float4 pos:SV_Position;
    float3 p:TEXCOORD0;
    float3 norm:TEXCOORD1;
    float2 uv:TEXCOORD2;
    float4 tint:COLOR0;
    nointerpolation float4 tag:TEXCOORD3;
    float4 tangentWS:TEXCOORD4;
    float4 textureTransform:TEXCOORD5;
    nointerpolation float4 finish:TEXCOORD6;
};
Body project(Vertex v) {
    Body b=(Body)0;
#if LIGHT_VIEW
    b.pos=mul(float4(v.pos,1),shadow);
#else
    b.pos=mul(float4(v.pos,1),view);
#endif
    b.p=v.pos;b.norm=v.norm;b.uv=v.uv;b.tint=v.color;b.tag=v.tag;
    return b;
}
Body CastVS(Vertex v,uint id:SV_VertexID) {
    // Isolated relay stage. On the reveal only the two active silhouettes
    // cross the cast line. Never leave the other takes frozen in foreground.
    bool handoff=theatre.x>=5.33&&theatre.x<10.34;
    if((handoff&&v.tag.w<2&&v.tag.z!=5)||(theatre.x>=2.68&&theatre.x<5.33&&v.tag.w==0)||
       (theatre.x<5.33&&v.tag.w==3)||
       (theatre.x>=10.34&&v.tag.w==2)||(v.tag.z==5&&(theatre.y<38.94||theatre.y>=51))){
        Body clipped=(Body)0;
        clipped.pos=float4(-2,0,0,1);
        return clipped;
    }
    Influence w=castLinks[id];
    uint first=v.tag.w==3?190:0;
    float3 p=0,n=0;
    [unroll] for(uint i=0;i<4;i++){
        float4x4 m=bones[first+w.joint[i]];
        p+=mul(float4(v.pos,1),m).xyz*w.weight[i];
        n+=mul(float4(v.norm,0),m).xyz*w.weight[i];
    }
    if(v.tag.w==2||v.tag.z==5&&theatre.x>=9.18){
        float angle=knock.w;
        p.xy=turn(p.xy-float2(2.42,1.14),angle)+float2(2.42,1.14)+knock.xy;
        n.xy=turn(n.xy,angle);
        p.z+=knock.z;
    }
    v.pos=p;v.norm=normalize(n);
    return project(v);
}
Body StageVS(Vertex v) {
    // Same placement and disappearance in the colour and shadow passes.
    if(v.tag.x>=16) {
        uint packed=(uint)v.tag.x-16;
        float4x4 pose=fixtures[packed>>1];
        if(pose._44==0)return (Body)0;
        v.pos=mul(float4(v.pos,1),pose).xyz;
        v.norm=mul(float4(v.norm,0),pose).xyz;
        v.tag.x=7+(packed&1);
    }
    if(v.tag.x<7||v.tag.x==8)v.color.rgb*=v.color.rgb;
    if(v.tag.x==2)v.pos.x+=v.uv.y*(.056+.086*sin(v.pos.z*.87-8*W+v.tag.y*.68));
    if(v.tag.x==11) {
        float ripple=.87*v.uv.x+v.uv.y*7.63+v.tag.y-11*W;
        v.pos.z+=v.uv.y*(.083*sin(ripple)-.086);
        v.pos.x+=.22*v.uv.y*v.uv.y*sin(ripple*.65-W*.85);
        v.norm=normalize(float3(-cos(v.uv.x*19.4)*.61,.12*cos(ripple),-1));
    }
    if(v.tag.x==3) {
        float a=v.tag.y+v.uv.x*7-9*W+v.uv.y*.73;
        float b=2*a+v.uv.x-2*W;
        float q=sin(a)*.106+cos(b)*.029;
        v.pos.z+=v.tag.w*v.uv.x*q;
        v.pos.y+=v.tag.w*v.uv.x*(.06*sin(a-.9)+.035*cos(W*5+v.tag.y));
        v.norm=normalize(float3(-q-v.uv.x*(.742*cos(a)-.435*sin(b))-.15,-.11,1));
    }
    return project(v);
}
struct Instance {float4 x,y,z,color,finish;};
StructuredBuffer<Instance> pose:register(t3);
Body RankVS(Vertex v,uint id:SV_InstanceID) {
    Instance rig=pose[id];
    float3 a=rig.x.xyz,b=rig.y.xyz,c=rig.z.xyz;
    float3 base=float3(rig.x.w,rig.y.w,rig.z.w);
    if(rig.finish.x<0) {
        uint role=uint(rig.finish.w)%16;
        bool enemy=rig.finish.w>=16;
        float3 dye=rig.finish.z>.5 ? (enemy?float3(.047,.125,.322):float3(.57,.198,.025)) :
            (enemy?float3(.622,.024,.032):float3(.023,.175,.369));
        if(role==8||role==6)dye=lerp(dye,float3(.28,.039,.45),.65);
        if(role==9)dye=lerp(dye,float3(.0,.355,.185),.5);
        if(role==10)dye=float3(.45,.62,.53);
        if(v.tag.y>0) {
            float h=v.uv.y;
            float r=rig.finish.y*1.34+W*29.-h*5.1+v.uv.x*.84;
            v.pos.x+=h*h*(.15*sin(r)+.076*sin(2*r)+.29);
            v.pos.z-=h*h*(.27*cos(r)+.17);
        }
        float3 paint=v.color.rgb*v.color.rgb;
        v.color=float4(paint*(v.tag.x==0?float3(1,1,1):v.tag.x==1?dye:
            enemy?float3(1,.055,.015):float3(.025,.66,1.0)),1);
        v.pos=base+v.pos.x*a+v.pos.y*b+v.pos.z*c;
        v.norm=normalize(v.norm.x*a/max(.000001,dot(a,a))+v.norm.y*b/max(.000001,dot(b,b))+v.norm.z*c/max(.000001,dot(c,c)));
        v.tag=float4(10,v.tag.xy,rig.finish.y);
        return project(v);
    }
    float3 t=v.tag.xyz,h=cross(v.norm,t)*v.tag.w;
    float3 bitan=h.x*a+h.y*b+h.z*c;
    float3 tanWS=t.x*a+t.y*b+t.z*c;
    float4 chart=float4(length(tanWS),length(bitan),abs(v.norm.y)<.25?1:0,v.norm.z);
    float handed=v.tag.w*(dot(cross(a,b),c)<0?-1:1);
    v.pos=base+v.pos.x*a+v.pos.y*b+v.pos.z*c;
    v.norm=normalize(v.norm.x*a/max(.000001,dot(a,a))+
                     v.norm.y*b/max(.000001,dot(b,b))+
                     v.norm.z*c/max(.000001,dot(c,c)));
    v.color=rig.color;
    v.tag=float4(4,0,0,0);
    Body outBody=project(v);
    outBody.tangentWS=float4(tanWS/max(length(tanWS),.00001),handed);
    outBody.textureTransform=chart;
    outBody.finish=rig.finish;
    return outBody;
}
float visibility(float3 p,float3 n) {
    float3 q=mul(float4(p+n*.016,1),shadow).xyz;
    q.xy=q.xy*float2(.5,-.5)+.5;
    if(any(q<0)||any(q>1))return 1;
    float v=0;
    [unroll] for(int k=0;k<4;k++) {
        float2 r=float2(k&1,k>>1)-.5;
        v+=sunDepth.SampleCmpLevelZero(depthFilter,q.xy+r*(1.44/3072.),q.z-.00007);
    }
    float2 border=min(q.xy,1-q.xy);
    return lerp(1,.25*v,smoothstep(0,.105,min(border.x,border.y)));
}
float3 flag(float2 uv,float side) {
    float2 v=abs(uv-float2(.425,.50));v.x*=1.7;
    float edge=min(min(uv.x,1-uv.x)*1.7,min(uv.y,1-uv.y));
    float mark=1-smoothstep(.012,.018,abs(v.x+v.y-.316));
    float rays=saturate(1-(min(v.x,v.y)*5+max(v.x,v.y)-.242)*100);
    float hem=1-smoothstep(.011,.016,abs(edge-.052));
    float3 dye=livery(side)*(1.12-.47*uv.y);
    return lerp(dye,float3(1,.605,.218),max(max(mark,rays),hem));
}
float3 soil(float2 p, float march) {
    // Wind-worn ochre turf interrupted by strips of churned mud.
    float2 q=p+float2(1,2)*noise(p*.22);
    float grain=noise(q*7.14)*.19+noise(q*2.62)*.31+.5*noise(q*.48);
    float r=abs(q.x+5.7*sin(q.y*.025));
    float turnpike=1-smoothstep(2,6,r+grain);
    float crossroad=1-smoothstep(4,19,abs(p.y+.7*p.x*.18)+noise(q*.17)*4);
    float rut=1-smoothstep(.09,.32,abs(r-1.03));
    float turf=noise(p*.065)*.68+noise(p*.17)*.32;
    float3 grass=lerp(float3(.058,.077,.067),float3(.282,.177,.067),turf);
    float3 earth=lerp(float3(.064,.039,.041),float3(.273,.155,.094),grain);
    float3 c=lerp(grass,earth,saturate(turnpike+crossroad*.65+grain-.64));
    float tracks=smoothstep(.34,.96,noise(float2(p.x*1.43,p.y*.072)))*.3;
    c*=.77+grain*.36+.24*noise(q*19)*(1-smoothstep(13,65,march));
    return c*(1-.34*rut-tracks);
}
// Same charts, metre scale and mirrored tangent convention as primitive_ps.hlsl.
float CharacterRepeatMeters(uint tile) {
	// Artistic scale, not one copy forced across every mesh. XY share one
	// physical unit; anisotropy is painted in the swatch, not from stretching.
	switch(tile) {
	case 1u: return 0.38f; // linen
	case 2u: return 0.43f; // wool
	case 3u: return 0.26f; // leather
	case 4u: return 0.56f; // worked plate
	case 5u: return 0.48f; // wood
	case 6u: return 0.60f; // clean skin
	case 7u: return 0.36f; // hair
	case 8u: return 0.30f; // undercoat
	case 9u: return 0.39f; // scales
	case 10u: return 0.50f; // frost/glass
	case 11u: return 0.82f; // gel
	case 12u: return 0.37f; // horn
	case 13u: return 0.33f; // apron
	case 14u: return 0.45f; // embroidered cloth
	default: return 0.52f; // ground blade
	}
}


float2 PaintedChartUv(float2 originPx, float2 meshUv) {
	return (originPx+4.5f+saturate(meshUv)*247.0f)/float2(2048.0f,1280.0f);
}

float2 PaintedTunicUv(float2 meshUv, float isVertical, float frontZ) {
	// Original 1024x512 region. Each painted piece has a four-pixel
	// extruded gutter and is sampled once in its own chart, never mirror tiled.
	float2 chart = isVertical < 0.75f ? float2(1,1) :
		frontZ > 0.75f ? float2(0,0) : frontZ < -0.75f ? float2(1,0) : float2(0,1);
	return PaintedChartUv(float2(512.0f,0.0f)+chart*256.0f,meshUv);
}

float2 PaintedPieceUv(uint piece, float2 uv) {
	if (piece==1u) return PaintedChartUv(float2(256,0),uv);
	if (piece==4u) return PaintedChartUv(float2(256,256),uv);
	// Three posed parts use adjacent intervals of a *single* trouser pattern.
	// The seam therefore does not restart at the knee or resize with the pose.
	if (piece==5u) uv.y*=0.17f;
	else if (piece==2u) uv.y=lerp(0.17f,0.53f,uv.y);
	else uv.y=lerp(0.53f,1.0f,uv.y);
	return PaintedChartUv(float2(0,256),uv);
}


float3 SafeNormalize(float3 v,float3 alt){return dot(v,v)<1e-9?alt:normalize(v);}
void character(Body input,inout float3 normal,inout float3 baseColor,
               inout float roughness,inout float metallic,inout float materialAo){
    uint materialFlags=uint(input.finish.x);
    const bool useCharacterAtlas=true;
    const bool useLibraryChart=(materialFlags&0x200000u)!=0u;
    const uint characterTile=(materialFlags>>10)&15u;
	[branch] if (useCharacterAtlas && (characterTile != 0u || useLibraryChart)) {
		const bool paintedTunic = (materialFlags & 0x10000u) != 0u;
		const uint paintPiece = (materialFlags >> 18u) & 7u;
		const bool painted = paintedTunic || (paintPiece>0u && input.textureTransform.z>0.75f);
		float3 tangent = SafeNormalize(input.tangentWS.xyz-normal*dot(normal,input.tangentWS.xyz),float3(1,0,0));
		float3 bitangent = SafeNormalize(cross(normal,tangent)*input.tangentWS.w,float3(0,0,1));
		const bool normalEnabled = (materialFlags & 0x8000u)==0u;
		[branch] if (useLibraryChart || painted) {
			const uint libraryIndex = max(1u, characterTile | ((materialFlags >> 14u) & 16u)) - 1u;
			float2 coord = libraryIndex < 8u ? float2(4u+(libraryIndex&3u), libraryIndex>>2u) :
				float2((libraryIndex-8u)&7u, 2u+((libraryIndex-8u)>>3u));
			// Cloth, leather, plate and weapon surface swatches use physical
			// dimensions, not one stretched square per limb face. Individual
			// props and the original tailored garments keep authored UV charts.
			float2 libraryUv = input.uv;
			float2 unwrappedUv = input.uv;
			float2 normalOrientation = 1.0f;
			if (useLibraryChart && libraryIndex < 24u) {
				const float metersPerSwatch = libraryIndex >= 18u && libraryIndex <= 22u ? 0.82f :
					libraryIndex >= 12u ? 0.50f : libraryIndex == 5u ? 0.55f : 0.41f;
				unwrappedUv = 0.5f + (input.uv - 0.5f) * max(input.textureTransform.xy, 0.001f) / metersPerSwatch;
				normalOrientation = 1.0f - 2.0f * step(0.5f, frac(floor(unwrappedUv) * 0.5f));
				libraryUv = 0.5f + (frac(unwrappedUv) - 0.5f) * normalOrientation;
			}
			float2 uv = useLibraryChart ? PaintedChartUv(coord*256.0f,libraryUv) :
				paintedTunic ? PaintedTunicUv(input.uv,input.textureTransform.z,input.textureTransform.w) :
				PaintedPieceUv(paintPiece,input.uv);
			float pixelSpan = max(fwidth(unwrappedUv.x),fwidth(unwrappedUv.y));
			float weight = 1.0f-smoothstep(0.045f,0.18f,pixelSpan);
			float relief = normalEnabled ? 1.0f-smoothstep(0.012f,0.041f,pixelSpan) : 0.0f;
			[branch] if (weight>0.0f) {
				float3 pigment = fabric.SampleLevel(film,uv,0.0f).rgb;
				float3 orm = response.SampleLevel(film,uv,0.0f).rgb;
				if (useLibraryChart) baseColor = lerp(baseColor,pigment * lerp(1.0f,input.tint.rgb,0.18f),weight);
				else baseColor *= lerp(1.0f,saturate(pigment / 0.73f),weight);
				roughness = clamp(lerp(roughness,orm.g,weight),0.04f,1.0f);
				metallic = saturate(lerp(metallic,orm.b,weight));
				materialAo = lerp(1.0f, orm.r, weight);
				[branch] if(relief>0.0f) {
					float3 surface = normalChart.SampleLevel(film,uv,0.0f).rgb;
					float2 slope = (surface.xy*255.0f-128.0f)/127.0f * normalOrientation * relief;
					normal = SafeNormalize(slope.x*tangent+slope.y*bitangent+max(.05f,surface.z*2.0f-1.0f)*normal,normal);
				}
			}
		} else {
		float2 meters = max(input.textureTransform.xy,0.001f);
		float2 repeats = input.uv * (meters / CharacterRepeatMeters(characterTile));
		// Mirror-repeat inside one swatch (not the whole atlas). Flip the two
		// tangent normal components on reflected repeats. Derivatives are taken
		// before wrapping, so a tile seam cannot cause a fake far mip.
		float2 mirroredSign = 1.0f-2.0f*step(0.5f,frac(floor(repeats)*0.5f));
		float2 mirroredUv = lerp(1.0f-frac(repeats),frac(repeats),mirroredSign*0.5f+0.5f);
		float2 footprint = max(abs(ddx(repeats)),abs(ddy(repeats))) * 57.0f;
		float detail = 1.0f - smoothstep(1.15f,4.50f,max(footprint.x,footprint.y));
		[branch] if (detail > 0.0f) {
			float2 tile = float2(characterTile & 3u, characterTile >> 2u);
			float2 texel = tile*64.0f + 3.5f + mirroredUv*57.0f;
			float2 uv = texel / float2(2048.0f,1280.0f);
			float4 surface = normalChart.SampleLevel(film,uv,0.0f);
			float strength = normalEnabled ? detail : 0.0f;
			float3 normalTS = float3((surface.xy*255.0f-128.0f)/127.0f * mirroredSign * strength,max(.05f,surface.z*2.0f-1.0f));
			normal = SafeNormalize(normalTS.x*tangent+normalTS.y*bitangent+normalTS.z*normal,normal);
			float3 detailPaint=fabric.SampleLevel(film,uv,0.0f).rgb;
			baseColor *= lerp(1.0f,detailPaint,detail);
			roughness = clamp(lerp(roughness,surface.a,detail),0.04f,1.0f);
		}
		}
    }
}
float4 ScenePS(Body b):SV_Target {
    float3 n=normalize(b.norm),to=eyeTime.xyz-b.p;
    float dist=length(to);
    float3 v=to/max(.0001,dist);
    float3 col=b.tint.rgb;
    if(b.tag.x==12) {
        if(b.tag.y>=0) {
            float2 cell=float2(fmod(b.tag.y,4.),floor(b.tag.y/4));
            float2 uv=b.tag.z==1?actingUV(b.uv,b.tag.w):b.uv;
            float4 dye=couture.SampleLevel(film,(cell+clamp(uv,.0005,.9995))*.25,0);
            clip(dye.a-.42);
            col*=dye.rgb;
        }
        float key=saturate(dot(n,normalize(.72*v+float3(-.3,.72,-.65))));
        float rim=pow(1-saturate(abs(dot(n,v))),3)*saturate(dot(n,sun.xyz)*.8+.35);
        bool face=b.tag.z==1||b.tag.z==3;
        float occlusion=visibility(b.p,n);
        float3 shade=lerp(float3(.18,.17,.28),float3(.89,.72,.63),smoothstep(.26,.43,key));
        shade*=.55+.32*occlusion+.33*key;
        if(face)shade=lerp(shade,float3(.75,.62,.61),.75);
        if(b.tag.w==2&&!face)shade*=.5;
        float3 c=col*shade;
        c+=float3(1,.48,.14)*rim*(face?.17:1.34);
        if(b.tag.z==4)c+=float3(1,.9,.63)*pow(saturate(dot(reflect(-sun.xyz,n),v)),30);
        if(b.tag.z==2)c+=col*pow(saturate(1-abs(n.y-.45)),8)*.19;
        return float4(surfaceMagic(c,b.p,n,v,b.uv,b.tag),1);
    }
    bool unitPart=b.tag.x==4;
    float roughness=b.finish.y,metallic=b.finish.z,ao=1;
    if(unitPart)character(b,n,col,roughness,metallic,ao);
    if(b.tag.x==7&&b.tag.y>=0){
        float2 cell=float2(fmod(b.tag.y,8.),floor(b.tag.y/8));
        float2 chart=(cell*256.+.75+frac(b.uv)*254.5)/2048.;
        float2 footprint=fwidth(b.uv);
        float weight=1-smoothstep(.07,.25,max(footprint.x,footprint.y));
        float3 pigment=walls.SampleLevel(film,chart,0).rgb;
        col*=lerp(.33,pigment,.56+.44*weight);
        float3 orm=stoneFinish.SampleLevel(film,chart,0).rgb;
        ao=orm.r;roughness=orm.g;metallic=orm.b;
        float3 u=ddx(b.p),z=ddy(b.p);
        float2 a=ddx(b.uv),d=ddy(b.uv);
        float det=a.x*d.y-d.x*a.y;
        float3 tan=SafeNormalize((u*d.y-z*a.y)*sign(det),float3(1,0,0));
        float3 bitan=SafeNormalize((z*a.x-u*d.x)*sign(det),float3(0,0,1));
        float3 bump=stoneRelief.SampleLevel(film,chart,0).rgb*2-1;
        n=normalize(n+(tan*bump.x+bitan*bump.y)*weight*.66);
    }
    if(b.tag.x==8) {
        float2 g=float2(abs(n.x)>.55?b.p.z:b.p.x,abs(n.y)>.55?b.p.z:b.p.y)*float2(1.46,2.63);
        g.x+=.5*fmod(floor(g.y),2.);
        float2 seam=.5-abs(frac(g)-.5);
        col*=.71+.27*hash2(floor(g))-.21*(1-smoothstep(.015,.065,min(seam.x,seam.y)));
    }
    if(b.tag.x==9) {
        float2 g=b.p.xz*float2(2.67,3.91);
        g.x+=.5*fmod(floor(g.y),2.);
        float2 seam=.5-abs(frac(g)-.5);
        float joints=1-smoothstep(0,.08,min(seam.x,seam.y));
        float3 stone=float3(.31,.285,.29)*(.62+.45*hash2(floor(g))-.27*joints);
        col=lerp(soil(b.p.xz,dist),stone,saturate(b.tint.a+b.tint.z*.53));
    }
    // Cool deposits at the base of the curtain and a warm, sooty plume
    // stretching upward. Project in world metres rather than per UV island.
    if(controls.y>.5&&(b.tag.x==7||b.tag.x==8||b.tag.x==9)){
        float2 uv=b.p.xz+float2(0,b.p.y*.63);
        float breakup=noise(uv*1.26)*.59+noise(uv*6.5)*.28+noise(uv*19.5)*.13;
        float2 arch=float2(abs(b.p.x+.5)-3.19,b.p.y-4);
        float foot=1-smoothstep(2.33,4.86,b.p.y-1.41*breakup);
        float ash=exp(-max(0,abs(arch.x)-breakup)*.66)*exp(-abs(b.p.z+2.68)*.18)*foot;
        float grime=1-smoothstep(.0,.59,abs(b.p.z+3.03)*.18+breakup*.6-.13);
        float s=lerp(.95,.48,foot*grime)*lerp(1,.39,ash);
        col*=float3(.91,.94,1.065)*s*(.82+.29*breakup);
    }
    if(b.tag.x==10){
        n=faceforward(n,-v,n);
        roughness=b.tag.y==0?.31:.78;metallic=b.tag.y==0?.59:0;
    }
    if(b.tag.x==11){
        float2 t=b.uv;
        float2 q=abs(t-float2(.5,.44));
        float gold=step(abs(q.x+.63*q.y-.31),.033)+step(abs(q.x+.93*q.y-.16),.017);
        float star=1-smoothstep(.062,.072,min(q.x,q.y)*4.9+max(q.x,q.y)*.47);
        float trim=1-smoothstep(.012,.022,min(abs(q.x-.395),abs(t.y-.91)));
        col=lerp(float3(.024,.086,.175),float3(.96,.59,.21),saturate(gold+star+trim));
        n=faceforward(n,-v,n);
    }
    if(b.tag.x==1)col=soil(b.p.xz,dist);
    if(b.tag.x==2)col*=.54+b.uv.y*.7;
    if(b.tag.x==3) {
        col=flag(b.uv,b.tag.z);
        n=faceforward(n,-v,n);
    }
    float3 hemi=lerp(float3(.235,.112,.08),float3(.262,.394,.63),n.y*.5+.5);
    float shade=visibility(b.p,n);
    float diff=saturate(dot(n,sun.xyz));
    if(b.tag.x==3)diff=.3+.53*abs(dot(n,sun.xyz));
    float3 key=lerp(float3(2.65,1.49,.79),float3(1.83,1.16,.75),controls.y)*shade;
    if(unitPart){
        // Inherited model dyes. Preserve the two team hues in backlighting.
        col=pow(max(.001,col),1.37);
        hemi+=float3(.096,.1,.142);
    }
    float3 c=col*(hemi*ao+key*diff);
    if(b.tag.x==7&&b.tag.y==-2){
        float rim=pow(1-saturate(dot(v,n)),2.8);
        float coal=smoothstep(-.68,-.05,stone.w);
        float seams=1-smoothstep(.004,.048,abs(noise(b.uv*59)-.5));
        c=c*.35+float3(4.5,.98,.052)*coal*(rim+.55*seams);
    }
    if(unitPart||b.tag.x==7||b.tag.x==10){
        float spec=pow(saturate(dot(n,normalize(sun.xyz+v))),lerp(128,8,roughness));
        c+=spec*lerp(.12,col+.16,metallic)*key;
    }
    if(b.tag.x==10&&b.tag.y==2)c+=col*1.78;
    float edge=pow(1-saturate(dot(n,v)),3);
    if(unitPart||b.tag.x==10||b.tag.x==3)c+=edge*(.085+.23*diff)*float3(1,.57,.17);
    if(b.tag.x==1)c+=.12*pow(saturate(dot(reflect(-v,n),sun.xyz)),34)*key*shade;
    [unroll] for(int h=0;h<8;h++) {
        float3 off=fires[h].xyz-b.p;
        float d=dot(off,off)+.31;
        c+=(col+.026)*float3(1,.225,.032)*(fires[h].w*31/d)*(.24+saturate(dot(off,n)*rsqrt(d)));
    }
    float3 sky=atmosphere(-v);
    float3 haze=lerp(float3(.32,.245,.34),float3(.94,.44,.17),pow(saturate(dot(-v,sun.xyz)),6));
    if(b.tag.x==6) {
        c=lerp(float3(.069,.069,.143)+col*.53,sky,.255+.18*b.tag.y);
    } else {
        float amount=1-exp(-.00265*dist);
        if(unitPart)amount*=.75;
        c=lerp(c,haze,amount);
        c+=float3(.66,.22,.059)*pow(saturate(dot(-v,sun.xyz)),30)*saturate(dist/108);
    }
    if(theatre.x>=0) {
        float3 night=twilight(c,-v);
        c=lerp(c*float3(.22,.255,.49),night,.38+.62*saturate(dist*.085));
        c+=cueLight(b.p)*(.076+.24*col);
        if(b.tag.x==1&&theatre.x>=5.33&&theatre.x<6.81)c+=springboard(b.p.xz,theatre.x);
    }
    return float4(c,1);
}
// Derived offline from the original Res/Effects/*.dxvfx first emitters.
// RGB second key / emission, then duration / gravity / speed. No atlas art.
static const float4 prism[12]={
    float4(0.48,0.88,1,7.2), // 0 elite_cleave
    float4(0.66,0.2,1,6.8), // 1 elite_magic_impact
    float4(1,0.58,0.08,8.8), // 2 elite_arrow_impact
    float4(1,0.34,0.025,9.2), // 3 elite_meteor_impact
    float4(0.28,0.84,1,6.2), // 4 elite_melee_mobility
    float4(0.58,0.16,1,5.8), // 5 elite_magic_trail
    float4(0.62,1,0.18,7), // 6 elite_arrow_trail
    float4(1,0.42,0.06,11.5), // 7 elite_meteor_trail
    float4(1,0.58,0.16,7.6), // 8 elite_launch_impact
    float4(1,0.62,0.2,4.8), // 9 arrow_trail
    float4(0.3,0.82,1,7.8), // 10 magic_area_impact
    float4(1,0.46,0.08,5.2) // 11 hit_impact
};
static const float4 span[12]={
    float4(0.74,-3.2,2.8,10.8), // 0 elite_cleave
    float4(1.08,0.02,0.1,0.86), // 1 elite_magic_impact
    float4(0.86,0.18,0.32,1.62), // 2 elite_arrow_impact
    float4(1.36,0.1,0.1,0.82), // 3 elite_meteor_impact
    float4(0.34,-1.2,2.2,8.4), // 4 elite_melee_mobility
    float4(0.3,0.02,0.06,0.42), // 5 elite_magic_trail
    float4(0.24,0,0.02,0.1), // 6 elite_arrow_trail
    float4(0.42,-0.8,0.18,1.25), // 7 elite_meteor_trail
    float4(0.52,-4.8,4.6,13.8), // 8 elite_launch_impact
    float4(0.22,0,0.02,0.08), // 9 arrow_trail
    float4(0.92,-0.24,0.16,1.05), // 10 magic_area_impact
    float4(0.38,-3.8,2.6,8.2) // 11 hit_impact
};

struct Effect {float4 pointAge,vectorType,details;};
StructuredBuffer<Effect> pulses:register(t4);
struct Sprite {
    float4 pos:SV_Position;
    float2 uv:TEXCOORD0;
    nointerpolation float4 radiance:COLOR;
    nointerpolation float4 style:TEXCOORD1;
};
float3 axis(float a){return float3(cos(a),0,sin(a));}
#include "Cinders.hlsli"
#include "Motion.hlsli"
Sprite FxVS(uint v:SV_VertexID,uint id:SV_InstanceID) {
    // Far smoke, impact scars, bloom, contacts, shafts and finally wind.
    float2 q=float2(v==1||v==2||v==4,v==2||v==4||v==5)*2-1;
    if(theatre.x>=0)return castParticle(q,id);
    if(controls.y>.5&&stone.w>-.9&&contact.w<3.8){
        if(id<224)return siegePulse(q,id);
        id-=224;
    }
    if(controls.y<.5&&dash[0].w>0){
        if(id<144)return charge(q,id);
        id-=144;
    }
    float3 u=right.xyz,z=up.xyz,p=0;
    float2 sz=0;
    float3 c=0;
    float alpha=0, kind=0, seed=hash(id+2),life=0;
    uint4 n=uint4(counts);
    uint e0=SMOKE_N,e1=e0+SCAR_N*(n.w-n.z),e2=e1+NOVA_N*(n.z-n.y),
         e3=e2+CLASH_N*(n.y-n.x),e4=e3+n.x*SHOT_N;
    if(id<e0){
        uint tower=id/32, mote=id%32;
        seed=hash(77+tower*16+mote);
        float age=frac(NOW/15+(mote+seed)/32.);
        float speed=hash(tower*83+126);
        float winds=age*(.54+.46*age);
        p=controls.y>.5?float3(-78+hash(7+tower*91)*172,2.85,35+hash(tower*32+1)*120):
            float3(-179+358.*hash(tower*71+3),.05,(tower%2?1:-1)*(42+52*hash(tower*19+18)));
        p+=float3(-winds*(33+26*speed)+sin(11*age+tower+W*3)*5*age,(19+21*speed)*age,
                  winds*9+age*6*sin(mote+age*2.5));
        kind=1;sz=float2(1.45,1.)*(1.23+9.4*age)*(1+seed*.57);
        alpha=(.11+.14*speed)*(1-smoothstep(.21,1,age));
        c=lerp(float3(.036,.032,.054),float3(.285,.186,.232),age);
        if(age<.09)c+=float3(1,.165,.024)*(1-age/.09);
        life=age;
    }
    else if(id<e4) {
        uint start=id<e1?e0:id<e2?e1:id<e3?e2:e3;
        uint stride=id<e1?SCAR_N:id<e2?NOVA_N:id<e3?CLASH_N:SHOT_N;
        uint base=id<e1?n.z:id<e2?n.y:id<e3?n.x:0;
        uint j=(id-start)%stride;
        Effect e=pulses[base+(id-start)/stride];
        float age=e.pointAge.w;
        float3 vel=e.vectorType.xyz;
        uint type=uint(e.vectorType.w);
        p=e.pointAge.xyz;
        seed=hash(e.details.y+j*32.44+7);
        float rnd=hash(seed*91.43);
        float scale=clamp(e.details.x*.16,.7,1.6);
        float3 drift=axis(seed*tau);
        float3 gold=float3(1,.45,.078),sunlit=float3(1,.825,.476);
        if(id<e1){
            // Deliberately low-contrast marks remain on the same floor as the
            // original casualty. No projected stains floating between levels.
            if(type==99){
                float a=seed*tau;
                u=axis(a);z=axis(a+tau*.25);
                p.y+=.022+.004*j;
                p+=drift*(j==0?.12:.38+.17*j*rnd);
                sz=float2(1,.66+.21*seed)*(j==0?.67+.14*rnd:.25*rnd+.073)*smoothstep(0,.42,age);
                c=lerp(float3(.138,.006,.012),float3(.061,.009,.014),saturate(age/4.2));
                kind=6;life=age;
                alpha=.83;
            }else if(j==0){
                p.y=.036;
                u=float3(1,0,0);z=float3(0,0,1);
                sz=scale*(1.77+.88*rnd)*smoothstep(0,.22,age);
                kind=4;life=age;
                c=float3(.023,.015,.023);
                alpha=.9*(1-smoothstep(5.6,8,age));
            }else{
                float w=saturate(age*.215);
                p+=drift*(.48+age*.8)+float3(-.21*age*age,.29+age*(.42+seed),0);
                sz=float2(1,.79)*(.32+1.37*sqrt(w))*(.9+rnd)*scale;
                c=lerp(float3(.149,.087,.089),float3(.27,.181,.172),w);
                alpha=.48*smoothstep(0,.26,age)*(1-smoothstep(.22,1,w));
                kind=1;life=age*.22;
            }
        }else if(id<e2){
            float radius=e.details.x;
            bool meteor=radius>=9;
            uint preset=meteor?3:(radius>=6?1:(radius>=4?10:2));
            float t=saturate(age/span[preset].x);
            float3 flare=prism[preset].rgb;
            if(j<4){
                float w=saturate(age/(.29+.49*seed));
                p+=(float3(0,.22+t,0)+drift*sqrt(w)*.68)*scale;
                sz=(.11+sqrt(w)*1.08)*(1.47+.37*rnd)*scale;
                c=flare*lerp(prism[preset].w,.65,saturate(w*1.24))+
                    (1-smoothstep(.08,.49,w))*float3(2,1.44,.59);
                alpha=1-smoothstep(.085,1,w);
                kind=2;life=w;
            }else if(j==4){
                p.y=.085;
                u=float3(1,0,0);z=float3(0,0,1);
                sz=scale*(.34+4.55*sqrt(saturate(t*1.6)));
                alpha=.86*(1-smoothstep(.04,.76,t));kind=3;life=t;
                c=flare*3.6;
            }else if(j<8){
                p+=drift*age*2.;p.y+=.23+age*(1.75+seed*1.6);
                kind=1;sz=scale*(.23+sqrt(age)*1.14);
                alpha=.6*smoothstep(.03,.36,age)*(1-smoothstep(.62,1.34,age));
                c=lerp(flare,float3(.087,.064,.082),smoothstep(0,.51,age));life=t;
            }else if(j==8||j==9){
                if(j==8){
                    p.y=.102;
                    u=axis(t*1.25);z=axis(t*1.25+tau*.25);
                }else p.y+=.48*scale;
                float pop=sqrt(saturate(t*5));
                sz=scale*(.31+.28*t+pop*(j==8?3.18:1.58));
                alpha=(j==8?.96:.66)*(1-smoothstep(.16,j==8?.98:.55,t));
                life=t;kind=7;c=flare*prism[preset].w*.66;
            }else if(j<12){
                float reach=meteor?9.2:5.65;
                z=normalize(float3(meteor?.31:-.056,1,meteor?.17:.062));
                p+=z*reach;
                sz=float2(j==10?1.13:.41,reach)*float2(scale,1);
                kind=8;life=t;c=flare*(j==10?3.7:9.1);
                alpha=(1-smoothstep(.064,.46,t))*(radius>=4?1:.34);
            }else{
                float3 path=scale*(drift*(2.3+7.2*rnd)+float3(0,3.7+8.*hash(411*seed),0));
                p+=path*age;p.y+=.38-9.3*age*age;
                u=normalize(path-float3(0,18.6*age,0));
                z=SafeNormalize(cross(forward.xyz,u),up.xyz);
                sz=float2(.35*(1-.91*t),.025+.026*seed);
                alpha=1-smoothstep(.24,1,t);
                c=lerp(sunlit*6,flare*5,t);
            }
        }else if(id<e3){
            uint role=uint(e.details.w)%16;
            bool elite=role>=7&&role<=9;
            bool ward=type==11;
            uint preset=ward?4:(elite?role-7:(type==1?8:11));
            float w=saturate(age/(ward?.61:span[preset].x));
            float side=e.details.w<16?1.:-1.;
            float3 tint=prism[preset].rgb;
            float strength=ward?1.06:(elite?1.25:(controls.y>.5?1.13:.72));
            float signX=dot(vel,right.xyz)<0?-1:1;
            if(j==0){
                // Arc follows the incoming screen direction; shields reflect it.
                float a=ward?0:(.28-.94*w)*signX*side;
                u=right.xyz*cos(a)+up.xyz*sin(a);
                z=up.xyz*cos(a)-right.xyz*sin(a);
                if(ward){kind=10;sz=.42+.66*sqrt(w);}
                else {kind=9;sz=float2(.65+sqrt(w)*.99,.28+.36*w)*strength;z*=side;}
                c=tint*prism[preset].w*.71;
                life=w;alpha=(1-smoothstep(.037,.66,w))*(ward||elite?1:.44);
            }else if(j==1){
                sz=(.16+.67*sqrt(w))*strength;
                kind=11;life=w;alpha=.88*(1-smoothstep(0,.58,w));c=tint*6+sunlit;
            }else{
                float speed=lerp(span[preset].z,span[preset].w,rnd);
                float3 jolt=(drift+float3(0,seed*1.4-.49,0))*(.85+.61*speed);
                p+=jolt*age;p.y+=span[preset].y*age*age;
                u=normalize(jolt);z=SafeNormalize(cross(forward.xyz,u),up.xyz);
                c=lerp(sunlit*5,tint*prism[preset].w*.73,w);
                sz=float2(.106+.22*rnd,.013+.013*rnd)*strength*(1-.81*w);
                alpha=(1-smoothstep(.04,.94,w))*((j>10&&!elite&&!ward)?0:1);
            }
        }else{
            float3 ribbon=SafeNormalize(vel,up.xyz);
            uint preset=type==4?7:(type==3?5:(type==2?6:9));
            float3 fl=prism[preset].rgb*prism[preset].w*.6;
            float width=type==4?.26:type==0?(controls.y>.5?.045:.022):.078;
            if(j==0){
                u=ribbon;z=SafeNormalize(cross(forward.xyz,u),right.xyz);
                sz=float2(type==4?2.75:(type==0?.68:1.69),width);
                p-=ribbon*sz.x;
                c=type==0?(controls.y>.5?sunlit*2:float3(.18,.11,.063)):fl;alpha=.93;kind=5;
            }else if(j==1){
                sz=width*2.1;alpha=.93;c=type==0?sunlit:fl*1.47;
            }else{
                p-=ribbon*((j-2+rnd)*span[preset].x*3.62);
                p+=drift*(.062+.15*seed);
                sz=width*(.27+.39*rnd);c=fl;alpha=type==0?0:.85;kind=11;
            }
        }
    }
    else {
        float heat=hash(id*71.32);
        float rise=frac(NOW/9+heat);
        float phase=hash(id+883)*tau;
        p=float3(238*sin(phase),12*rise,hash(id+331)*164-82);
        p.x+=-14*rise+1.3*sin(8*W+phase+7*rise);
        p.z+=4*sin(5*W+phase);
        sz=float2(.025,.052)*(.6+1.82*seed);
        alpha=smoothstep(.0,.18,rise)*(1-smoothstep(.59,.99,rise));
        c=float3(3.1,1.2,.28);
    }
    float d=length(p-eyeTime.xyz);
    alpha*=smoothstep(.38,1.68,d);
    Sprite s;
    s.pos=mul(float4(p+u*(q.x*sz.x)+z*(q.y*sz.y),1),view);
    s.uv=q;
    s.radiance=float4(c,alpha);
    s.style=float4(kind,seed,life,d);
    return s;
}
float4 FxPS(Sprite s):SV_Target {
    if(theatre.x>=0)return castSpark(s);
    float r=dot(s.uv,s.uv);
    float w=exp(-3.5*r);
    float kind=s.style.x, seed=s.style.y, life=s.style.z;
    float3 c=s.radiance.rgb;
    [branch]if(kind>=1&&kind<=4) {
        float2 p=s.uv*(kind==1?4.1:2.3)+seed*8;
        float n=noise(p+life)*.61+noise(p*2.3-life)*.31+noise(p*4.6)*.15;
        w=smoothstep(.24,.63,n+.35-r*.88);
        if(kind==2)c*=.28+1.16*w;
        if(kind==3)w=exp(-abs(sqrt(r)-.79)*39)*(.54+n*.48);
        if(kind==4)c+=float3(.91,.087,.004)*saturate((n-.54)*16)*exp(-life*.95);
    }
    if(kind==5)w*=2*saturate(s.uv.x*.5+.6);
    [branch]if(kind==6){
        float2 p=s.uv;
        float n=noise(p*5.2+seed*7)*.65+noise(p*13+seed)*.28+noise(p*71+seed)*.09;
        float band=1-smoothstep(.32,.47,r+.67*n-.28);
        w=saturate(band+.62*step(.71,n)*(1-smoothstep(.46,.95,r)));
        c+=float3(.11,.021,.019)*pow(n,6);
    }else if(kind==7){
        float2 p=s.uv;
        float d=sqrt(r), a=atan2(p.y,p.x+.000001)+life*.53;
        float star=abs(max(abs(p.y),abs(dot(p,float2(.866,.5))))-.45);
        star=min(star,abs(max(abs(p.x),abs(dot(p,float2(.5,-.866))))-.45));
        float arc=exp(-abs(d-.77)*82)+.54*exp(-abs(d-.84)*130);
        float glyphs=step(.16,cos(a*24))*step(.73,d)*step(d,.81);
        float spokes=pow(saturate(cos(a*8)),50)*smoothstep(.32,.71,d)*(1-smoothstep(.78,.92,d));
        w=(arc+glyphs*.82+spokes+.71*exp(-star*96)+.38*exp(-abs(d-.765)*13))
            *(1-smoothstep(.9,.985,d));
    }else if(kind==8){
        float2 p=s.uv;
        float n=noise(float2(p.y*11+seed*9,life*9))-.5;
        float d=abs(p.x-.57*n-.066*sin(p.y*47+life*56));
        w=(.92*exp(-d*38)+.8*exp(-d*6)+.25*exp(-d*2))*(1-smoothstep(.42,.995,abs(p.y)));
    }else if(kind==9){
        float2 p=s.uv;
        float d=abs(p.y+.72*p.x*p.x-.11+.55*life);
        w=(.92*exp(-d*36)+.64*exp(-d*11)+.26*exp(-d*3))*
            (1-smoothstep(.32,.956,abs(p.x)))*(1-smoothstep(.77,.98,abs(p.y)));
    }else if(kind==10){
        float2 p=abs(s.uv);
        float d=max(p.y,dot(p,float2(.866,.5)));
        float a=atan2(p.y,p.x+.000001);
        w=.54*exp(-abs(d-.62)*43)+.28*exp(-abs(d-.72)*83)+
            .28*exp(-r*3.1)+pow(saturate(cos(6*a)),64)*saturate(.91-d)*.86;
    }else if(kind==11){
        float2 p=abs(s.uv);
        w=(exp(-r*6)+exp(-min(p.x,p.y)*55))*(1-smoothstep(.22,.97,r));
    }
    if(kind==12) {
        float along=saturate(s.uv.x*.5+.5);
        w=pow(saturate(1-abs(s.uv.y)),2.7)*lerp(s.style.y,s.style.z,along);
    }
    float a=saturate(w*s.radiance.a);
    return float4(c*a,a);
}
float coverage(float d,float aa) {return 1-smoothstep(-aa,aa,d);}
float stroke(float d,float width,float aa) {return coverage(abs(d)-width,aa);}
float diamond(float2 p,float2 span,float aa){
    return coverage((dot(abs(p),1/span)-1)*min(span.x,span.y),aa);
}
float typeset(float2 p,float aa){
    float2 uv=p/float2(2048,1536)+float2(.5,0);
    float2 stepUV=aa*.52/float2(2048,1536);
    return .25*(ink.SampleLevel(film,uv+stepUV,0).r+ink.SampleLevel(film,uv-stepUV,0).r+
        ink.SampleLevel(film,uv+float2(stepUV.x,-stepUV.y),0).r+ink.SampleLevel(film,uv-float2(stepUV.x,-stepUV.y),0).r);
}
// An open bottom-left lock-up. Occlusion is local to the glyphs, not a
// high-contrast rectangle over the field. The player's eye-ribbon stays clear.
float3 title(float3 c,float2 uv) {
    // A selected battle replaces the automatic title plate.  The left-hand
    // ribbon leaves the animation on the right visible; these row centres
    // also define mouse hit areas in Opening.cpp.
    if(controls.x>=3){
        float width=min(.424,.685/right.w);
        float scale=1740/(width*right.w);
        float x=(uv.x-.055-width*.5)*1740/width;
        float aa=scale*viewport.w;
        float3 gold=float3(1,.80,.43),ivory=float3(1,.963,.856);
        c=lerp(c,float3(.027,.044,.084),.91*(1-smoothstep(.06,.69,uv.x)));
        if(abs(x)>980)return c;
        float2 head=float2(x,(uv.y-.213)*scale);
        if(abs(head.y)<52) {
            float mark=diamond(float2(abs(x)-431,head.y),float2(16,19),aa);
            float rule=coverage(max(abs(abs(x)-628)-132,abs(head.y)-1.6),aa);
            c=lerp(c,gold,max(mark,rule));
            int outcome=int(controls.x-3)/4;
            float2 header=outcome==0?float2(0,750):float2(outcome==1?-512:512,188);
            if(abs(head.x)<407)c=lerp(c,ivory,typeset(head+header,aa));
        }
        int row=clamp(int(floor((uv.y-.302)/.106)),0,3);
        float dy=uv.y-(.355+.106*row);
        bool current=row==(int(controls.x-3)%4);
        float2 r=float2(x,dy*scale);
        float d=max(abs(x)+abs(r.y)*.36-871,(abs(dy)-.045)*scale);
        float3 inkColor=current?float3(.047,.117,.168):ivory;
        float3 ground=current?lerp(float3(1,.86,.56),ivory,.74+.26*x/870):float3(.04,.072,.119);
        c=lerp(c,ground,coverage(d,aa)*(current?.98:.78));
        c=lerp(c,gold,stroke(d,1.9,aa)*(current?.93:.39));
        if(abs(r.y)<48&&abs(x)<870){
            float pin=diamond(float2(abs(x)-745,r.y),float2(12,17),aa);
            c=lerp(c,current?float3(.68,.22,.091):gold,pin*(current?1:.6));
            c=lerp(c,inkColor,typeset(r+float2(0,862+100*row),aa));
        }
        float y=(uv.y-.791)*scale;
        if(abs(y)<31)c=lerp(c,ivory,typeset(float2(x,y+1246),aa));
        y=(uv.y-.849)*scale;
        if(abs(y)<31)c=lerp(c,gold,typeset(float2(x,y+1308),aa));
        return c;
    }
    if(controls.x<1) {
        float width=min(.383,.654/right.w);
        uint sealWidth,sealHeight;
        seal.GetDimensions(sealWidth,sealHeight);
        float2 uvSize=float2(width,width*right.w*float(sealHeight)/float(sealWidth));
        float2 q=(uv-float2(.034,.846-uvSize.y))/uvSize;
        float alpha=1-controls.x;
        float2 px=viewport.zw/uvSize;
        if(all(q>0)&&all(q<1)) {
            float2 d=.28*px;
            float4 letter=.25*(seal.SampleLevel(film,q+d,0)+seal.SampleLevel(film,q-d,0)+
                seal.SampleLevel(film,q+d*float2(1,-1),0)+seal.SampleLevel(film,q-d*float2(1,-1),0));
            float glint=exp(-30*abs(q.x+q.y*.17-1.26*sin(3*W)));
            c=c*(1-letter.a*alpha)+alpha*letter.rgb*(1+.18*glint);
        }
        float2 p=(uv-float2(.034+width*.5,.896))*float2(right.w,1)*2048/(width*right.w);
        // Only sample the prompt row. The independent arena legend ends at
        // y=1338, and the offset outline samples up to another 6.5 texels.
        if(abs(p.x)<1018&&abs(p.y)<48) {
            float aa=viewport.z*2048/width;
            float2 at=p+float2(0,1397);
            float pulse=.85+.15*cos(W*8);
            float glyph=typeset(at,aa);
            float2 wing=abs(p)-float2(711,0);
            float compass=diamond(wing,float2(20,26),aa);
            float rule=coverage(max(abs(wing.x-122)-81,abs(p.y)-2.4),aa);
            float dark=0;
            [unroll]for(int j=0;j<6;j++)dark=max(dark,typeset(at+turn(float2(0,6.5),j*1.047),aa));
            c=lerp(c,float3(.021,.027,.055),alpha*dark);
            c=lerp(c,float3(1,.81,.42),max(compass,rule)*alpha*pulse);
            c=lerp(c,float3(1,.962,.838),glyph*alpha*pulse);
        }
    }
    if(controls.z>0){
        // Keep the short audio acknowledgement out of the OS overlay corner.
        float2 m=(uv-float2(.5,.064))*float2(right.w,1)*3380;
        if(abs(m.x)<650&&abs(m.y)<74){
            float2 label=m+float2(0,314+154.5*controls.w);
            float a=controls.z;
            float aa=3380*viewport.w;
            float shade=(1-smoothstep(365,644,abs(m.x)))*(1-smoothstep(29,73,abs(m.y)));
            c=lerp(c,float3(.028,.026,.051),shade*.76*a);
            c=lerp(c,float3(.028,.026,.051),typeset(label+float2(3,4),aa)*a);
            c=lerp(c,float3(1,.94,.81),typeset(label,aa)*a);
        }
    }
    if(controls.x>1) {
        float2 q=(uv-float2(.5,.929))*float2(right.w,1)*(2048/.83);
        float alpha=saturate(controls.x-1);
        float area=1-smoothstep(.75,1.0,length(q*float2(.00095,.007)));
        c*=1-.71*alpha*area;
        if(abs(q.x)<1010&&abs(q.y)<72)c=lerp(c,float3(1,.94,.81),alpha*typeset(q+float2(0,82),viewport.w*2048/.83));
    }
    return c;
}
#include "Imprint.hlsli"
float4 GradePS(Screen s):SV_Target {
    float2 uv=s.uv;
    float3 c=hdr.SampleLevel(film,uv,0).rgb;
    float3 bloom=0;
    [unroll] for(int i=0;i<8;i++) {
        float2 offset=turn(float2(1,0),i*2.4)*((i+.5)*.00141)*float2(1/right.w,1);
        float3 tap=hdr.SampleLevel(film,uv+offset,0).rgb;
        bloom+=min(max(tap-1,0),5);
    }
    c=max(c+bloom*.034,0);
    if(theatre.x>=0)c=finishTake(c,uv);
    c*=1-.29*dot(uv-.5,uv-.5);
    float3 aces=(c*(2.51*c+.03))/(c*(2.43*c+.59)+.14);
    float3 color=pow(saturate(aces),.454545);
    color+=.0035*(hash2(s.pos.xy)-.5);
    return float4(title(color,uv),1);
}
