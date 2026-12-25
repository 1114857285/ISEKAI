/*
Interview Review Notes / 面接レビュー注釈
JP: レンダリング系サブシステムです。AI 証拠化では最終画面だけでなく、段階別の描画情報も参照対象になります。
EN: Rendering subsystem. AI evidence can refer to staged render data, not only final screenshots.
Focus: rendering subsystem.
*/

#include "PrimitiveMeshFactory.h"
#include "CultureCharacterMesh.h"
#include "CultureBootArticulation.h"
#include "CultureAncestryMesh.h"
#include "HeroCharacterLook.h"
#include "HeroCharacterContours.h"

#include <algorithm>
#include <cmath>

using namespace DirectX;

namespace {
	constexpr float kPi = 3.14159265358979323846f;

	uint32_t ClampSegments(uint32_t segments, uint32_t minimum = 3, uint32_t maximum = 96) {
		return (std::max)(minimum, (std::min)(segments, maximum));
	}

	float SafePositive(float value, float fallback) {
		return std::isfinite(value) && value > 0.0001f ? value : fallback;
	}

	XMFLOAT3 Normalize3(float x, float y, float z, const XMFLOAT3& fallback) {
		const float lenSq = x * x + y * y + z * z;
		if (lenSq <= 1e-10f) {
			return fallback;
		}
		const float invLen = 1.0f / std::sqrt(lenSq);
		return { x * invLen, y * invLen, z * invLen };
	}

	uint32_t PushVertex(
		PrimitiveMeshData& mesh,
		const XMFLOAT3& position,
		const XMFLOAT3& normal,
		const XMFLOAT4& tangent,
		const XMFLOAT2& uv) {
		PrimitiveMeshVertex vertex = {};
		vertex.position = position;
		vertex.normal = normal;
		vertex.tangent = tangent;
		vertex.texcoord = uv;
		mesh.vertices.push_back(vertex);
		return static_cast<uint32_t>(mesh.vertices.size() - 1);
	}

	void PushTriangle(PrimitiveMeshData& mesh, uint32_t a, uint32_t b, uint32_t c) {
		mesh.indices.push_back(a);
		mesh.indices.push_back(b);
		mesh.indices.push_back(c);
	}

	void PushQuad(
		PrimitiveMeshData& mesh,
		const XMFLOAT3& a,
		const XMFLOAT3& b,
		const XMFLOAT3& c,
		const XMFLOAT3& d,
		const XMFLOAT3& normal,
		const XMFLOAT4& tangent) {
		const uint32_t ia = PushVertex(mesh, a, normal, tangent, { 0.0f, 1.0f });
		const uint32_t ib = PushVertex(mesh, b, normal, tangent, { 0.0f, 0.0f });
		const uint32_t ic = PushVertex(mesh, c, normal, tangent, { 1.0f, 0.0f });
		const uint32_t id = PushVertex(mesh, d, normal, tangent, { 1.0f, 1.0f });
		PushTriangle(mesh, ia, ib, ic);
		PushTriangle(mesh, ia, ic, id);
	}

	void PushFlatTriangle(
		PrimitiveMeshData& mesh,
		const XMFLOAT3& a,
		const XMFLOAT3& b,
		const XMFLOAT3& c) {
		const float abX = b.x - a.x;
		const float abY = b.y - a.y;
		const float abZ = b.z - a.z;
		const float acX = c.x - a.x;
		const float acY = c.y - a.y;
		const float acZ = c.z - a.z;
		const XMFLOAT3 normal = Normalize3(
			abY * acZ - abZ * acY,
			abZ * acX - abX * acZ,
			abX * acY - abY * acX,
			{ 0.0f, 1.0f, 0.0f });
		const XMFLOAT3 tangent3 = Normalize3(abX, abY, abZ, { 1.0f, 0.0f, 0.0f });
		const XMFLOAT4 tangent = { tangent3.x, tangent3.y, tangent3.z, 1.0f };
		const uint32_t ia = PushVertex(mesh, a, normal, tangent, { 0.0f, 1.0f });
		const uint32_t ib = PushVertex(mesh, b, normal, tangent, { 0.5f, 0.0f });
		const uint32_t ic = PushVertex(mesh, c, normal, tangent, { 1.0f, 1.0f });
		PushTriangle(mesh, ia, ib, ic);
	}

	#include "FractureStone.inl"

	PrimitiveMeshData BuildCube(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float hx = SafePositive(desc.size.x, 1.0f) * 0.5f;
		const float hy = SafePositive(desc.size.y, 1.0f) * 0.5f;
		const float hz = SafePositive(desc.size.z, 1.0f) * 0.5f;

		PushQuad(mesh, { -hx, -hy, -hz }, { -hx,  hy, -hz }, {  hx,  hy, -hz }, {  hx, -hy, -hz }, { 0.0f, 0.0f, -1.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		PushQuad(mesh, {  hx, -hy,  hz }, {  hx,  hy,  hz }, { -hx,  hy,  hz }, { -hx, -hy,  hz }, { 0.0f, 0.0f,  1.0f }, { -1.0f, 0.0f, 0.0f, 1.0f });
		PushQuad(mesh, { -hx, -hy,  hz }, { -hx,  hy,  hz }, { -hx,  hy, -hz }, { -hx, -hy, -hz }, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f, 1.0f });
		PushQuad(mesh, {  hx, -hy, -hz }, {  hx,  hy, -hz }, {  hx,  hy,  hz }, {  hx, -hy,  hz }, {  1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 1.0f, 1.0f });
		PushQuad(mesh, { -hx,  hy, -hz }, { -hx,  hy,  hz }, {  hx,  hy,  hz }, {  hx,  hy, -hz }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		PushQuad(mesh, { -hx, -hy,  hz }, { -hx, -hy, -hz }, {  hx, -hy, -hz }, {  hx, -hy,  hz }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		return mesh;
	}

	PrimitiveMeshData BuildSiegeQuiverShell(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh{};
		// Raised rim, recessed open mouth, tapered closed foot. The bevels
		// share one periodic UV strip instead of stretching a texture per face.
		struct Ring { float y,radius,v; };
		constexpr Ring profile[]={{-.50f,.64f,1.f},{-.451f,.78f,.93f},
			{.398f,.91f,.11f},{.47f,1.f,.033f},{.50f,.96f,0.f},
			{.50f,.75f,.04f},{.34f,.73f,.18f}};
		constexpr unsigned sides=8;
		const XMFLOAT3 size{SafePositive(desc.size.x,1.f),SafePositive(desc.size.y,1.f),SafePositive(desc.size.z,1.f)};
		const auto point=[&](unsigned step,Ring ring) {
			const float a=2.f*kPi*(step%sides)/sides;
			return XMFLOAT3{std::cos(a)*ring.radius*.5f*size.x,ring.y*size.y,std::sin(a)*ring.radius*.5f*size.z};
		};
		for (unsigned i=0;i+1<sizeof(profile)/sizeof(*profile);++i) for (unsigned face=0;face<sides;++face) {
			const auto a=point(face,profile[i]), b=point(face,profile[i+1]);
			const auto c=point(face+1,profile[i+1]), d=point(face+1,profile[i]);
			const auto normalVector=XMVector3Cross(XMLoadFloat3(&b)-XMLoadFloat3(&a),XMLoadFloat3(&c)-XMLoadFloat3(&a));
			XMFLOAT3 n{},t{};
			XMStoreFloat3(&n,XMVector3Normalize(normalVector));
			XMStoreFloat3(&t,XMVector3Normalize(XMLoadFloat3(&c)-XMLoadFloat3(&b)));
			const XMFLOAT4 tangent{t.x,t.y,t.z,1.f};
			const float u=static_cast<float>(face)/sides, v=static_cast<float>(face+1)/sides;
			const auto ia=PushVertex(mesh,a,n,tangent,{u,profile[i].v});
			const auto ib=PushVertex(mesh,b,n,tangent,{u,profile[i+1].v});
			const auto ic=PushVertex(mesh,c,n,tangent,{v,profile[i+1].v});
			const auto id=PushVertex(mesh,d,n,tangent,{v,profile[i].v});
			PushTriangle(mesh,ia,ib,ic);
			PushTriangle(mesh,ia,ic,id);
		}
		for (unsigned face=0;face<sides;++face) {
			// Recess floor is below the lip; a clear center is not a lid.
			PushFlatTriangle(mesh,{0,profile[0].y*size.y,0},point(face,profile[0]),point(face+1,profile[0]));
			PushFlatTriangle(mesh,{0,profile[6].y*size.y,0},point(face+1,profile[6]),point(face,profile[6]));
		}
		return mesh;
	}

	PrimitiveMeshData BuildSiegeQuiverFletching(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh{};
		const float x=SafePositive(desc.size.x,1.f), y=SafePositive(desc.size.y,1.f), z=SafePositive(desc.size.z,1.f);
		for (unsigned i=0;i<3;++i) {
			const float center=(static_cast<float>(i)-1.f)*.26f*x;
			const float depth=(i==1 ? -.13f : .13f)*z;
			const float top=(i==1 ? .49f : .34f)*y;
			const auto p=[&](float a,float b,float c) { return XMFLOAT3{center+a*x,b,depth+c*z}; };
			// Each visible shaft has two feather vanes with outward faces;
			// all three are drawn as a single instanced bundle.
			for (float side:{-1.f,1.f}) {
				const auto a=p(0,-.5f*y,0),b=p(0,top,0);
				const auto c=p(.16f*side,top-.075f*y,.19f*side);
				const auto d=p(.09f*side,top-.39f*y,.12f*side);
				PushFlatTriangle(mesh,a,b,c); PushFlatTriangle(mesh,a,c,d);
				PushFlatTriangle(mesh,a,c,b); PushFlatTriangle(mesh,a,d,c);
			}
		}
		return mesh;
	}

	// One bevel step: six flat panels, twelve edges and eight corner facets.
	// Keep the same extents and binding as a Cube; intended for instanced near-LOD character parts.
	PrimitiveMeshData BuildCharacterBevelBox(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh{};
		mesh.vertices.reserve(96);
		mesh.indices.reserve(132);
		const float h[3]={.5f*SafePositive(desc.size.x,1.f),.5f*SafePositive(desc.size.y,1.f),
			.5f*SafePositive(desc.size.z,1.f)};
		constexpr float insetRatio=.08f;
		const auto point=[&](const int (&sign)[3], int axis){
			float xyz[3];
			for(int i=0;i<3;++i) xyz[i]=sign[i]*h[i]*(i==axis?1.f:1.f-insetRatio);
			return XMFLOAT3{xyz[0],xyz[1],xyz[2]};
		};
		const auto delta=[](const XMFLOAT3& a,const XMFLOAT3& b){return XMVectorSubtract(XMLoadFloat3(&b),XMLoadFloat3(&a));};
		const auto quad=[&](const XMFLOAT3& a,XMFLOAT3 b,const XMFLOAT3& c,XMFLOAT3 d,const XMFLOAT3& hint){
			if(XMVectorGetX(XMVector3Dot(XMVector3Cross(delta(a,b),delta(a,c)),XMLoadFloat3(&hint)))<0.f)
				std::swap(b,d);
			XMFLOAT3 normal;
			XMFLOAT4 tangent;
			XMStoreFloat3(&normal,XMVector3Normalize(XMVector3Cross(delta(a,b),delta(a,c))));
			XMStoreFloat4(&tangent,XMVectorSetW(XMVector3Normalize(delta(a,d)),1.f));
			PushQuad(mesh,a,b,c,d,normal,tangent);
		};
		for(int axis=0;axis<3;++axis){
			const int u=(axis+1)%3,v=(axis+2)%3;
			for(int s : {-1,1}){
				int sign[3]={}; sign[axis]=s; sign[u]=-1; sign[v]=-1;
				const auto a=point(sign,axis);
				sign[u]=1; const auto b=point(sign,axis);
				sign[v]=1; const auto c=point(sign,axis);
				sign[u]=-1; const auto d=point(sign,axis);
				quad(a,b,c,d,a);
			}
			for(int su : {-1,1}) for(int sv : {-1,1}){
				int sign[3]={}; sign[axis]=-1; sign[u]=su; sign[v]=sv;
				const auto a=point(sign,u), b=point(sign,v);
				sign[axis]=1;
				quad(a,b,point(sign,v),point(sign,u),a);
			}
		}
		for(int x : {-1,1}) for(int y : {-1,1}) for(int z : {-1,1}){
			const int sign[3]={x,y,z};
			const auto a=point(sign,0);
			auto b=point(sign,1),c=point(sign,2);
			if(XMVectorGetX(XMVector3Dot(XMVector3Cross(delta(a,b),delta(a,c)),XMLoadFloat3(&a)))<0.f)
				std::swap(b,c);
			PushFlatTriangle(mesh,a,b,c);
		}
		return mesh;
	}

	// Editable silhouettes on a sixteen-cell *local* grid. Explicit horizontal
	// bands keep right angles rather than interpolating a faceted human surface.
	constexpr int kCharacterGrid=16;
	struct CharacterBand { int top, halfWidth, back, front; }; // back/front in [0,16]
	// Plain skull: a single full footprint from crown to base. A narrower
	// bottom band leaves an unwanted horizontal shelf in the side silhouette,
	// even when the front plane is perfectly flat.
	constexpr CharacterBand kSkull[]={{16,8,0,16}};
	constexpr CharacterBand kHair[]={{12,8,0,16},{16,7,0,15}};
	// Shared work tunic: squared shoulders, modest waist and short hem. No
	// add-on belt or painted relief represented by a protruding cube.
	constexpr CharacterBand kTunic[]={{4,7,1,15},{10,7,1,15},{16,8,0,16}};
	constexpr CharacterBand kCoat[]={{4,8,0,16},{9,6,0,16},{16,8,0,16}};
	constexpr CharacterBand kCuirass[]={{5,6,0,15},{10,7,0,16},{16,8,0,16}};
	constexpr CharacterBand kLimb[]={{4,7,1,15},{12,8,0,16},{16,7,1,15}};
	constexpr CharacterBand kCrest[]={{6,8,0,16},{11,6,1,14},{14,4,1,11},{16,2,2,9}};
	constexpr CharacterBand kMuzzle[]={{3,6,0,15},{13,8,0,16},{16,7,0,14}};
	constexpr CharacterBand kGel[]={{3,8,0,16},{10,7,0,16},{13,6,1,16},{15,5,1,15},{16,3,3,13}};
	// Grounding keeps the full old sole. Above it the upper is one quiet
	// profile instead of stacked equal-depth blocks at the ankle.
	constexpr CharacterBand kBoot[]={{4,8,0,16},{9,7,0,15},{13,7,0,12},{16,6,0,10}};

	template<size_t N>
	const CharacterBand& CharacterBandAt(const CharacterBand (&profile)[N],int y) {
		for(const auto& band:profile) if(y<band.top) return band;
		return profile[N-1];
	}
	template<size_t N>
	float CharacterSurfaceZ(const CharacterBand (&profile)[N],float y,bool front) {
		const auto& band=CharacterBandAt(profile,std::clamp(static_cast<int>((y+.5f)*kCharacterGrid),0,kCharacterGrid-1));
		return (front?band.front:band.back)/static_cast<float>(kCharacterGrid)-.5f;
	}

	template<typename Solid>
	PrimitiveMeshData BuildCharacterVoxels(const PrimitiveMeshBuildDesc& desc,Solid occupancy) {
		PrimitiveMeshData mesh{};
		constexpr int n=kCharacterGrid;
		const float size[3]={SafePositive(desc.size.x,1.f),SafePositive(desc.size.y,1.f),SafePositive(desc.size.z,1.f)};
		const auto solid=[&](const int (&p)[3]){return occupancy(p[0],p[1],p[2]);};
		// Drop all internal faces. Greedily join each exposed plane into uniform
		// rectangles; no coincident faces, bevel triangles or per-actor rebuild.
		for(int axis=0;axis<3;++axis) for(int sign:{-1,1}){
			const int u=(axis+1)%3,v=(axis+2)%3;
			// Mesh construction still visits cyclic axes. The UV chart has its
			// own frame: every vertical wall goes from shoulder to hem, including
			// the sides. Coordinates are shared by all greedy faces on a chart.
			const int texU=axis==0?2:0, texV=axis==1?2:1;
			float normal[3]{},tangent[3]{};
			normal[axis]=static_cast<float>(sign); tangent[texU]=1.f;
			const float handedness=static_cast<float>(axis==2?-sign:sign);
			for(int plane=0;plane<=n;++plane){
				bool mask[n][n]{};
				for(int j=0;j<n;++j) for(int i=0;i<n;++i){
					int p[3]{}; p[u]=i; p[v]=j; p[axis]=plane-(sign>0?1:0);
					const bool inside=solid(p); p[axis]+=sign;
					mask[j][i]=inside&&!solid(p);
				}
				for(int j=0;j<n;++j) for(int i=0;i<n;++i) if(mask[j][i]){
					int iEnd=i+1,jEnd=j+1;
					while(iEnd<n&&mask[j][iEnd]) ++iEnd;
					while(jEnd<n){
						bool row=true;
						for(int k=i;k<iEnd;++k) row&=mask[jEnd][k];
						if(!row) break;
						++jEnd;
					}
					for(int row=j;row<jEnd;++row) for(int k=i;k<iEnd;++k) mask[row][k]=false;
					const auto vertex=[&](int x,int y){
						int p[3]{};p[axis]=plane;p[u]=x;p[v]=y;
						return PushVertex(mesh,
							{(p[0]/static_cast<float>(n)-.5f)*size[0],(p[1]/static_cast<float>(n)-.5f)*size[1],
							 (p[2]/static_cast<float>(n)-.5f)*size[2]},
							{normal[0],normal[1],normal[2]},{tangent[0],tangent[1],tangent[2],handedness},
							{p[texU]/static_cast<float>(n),1.f-p[texV]/static_cast<float>(n)});
					};
					const auto a=vertex(i,j),b=vertex(iEnd,j),c=vertex(iEnd,jEnd),d=vertex(i,jEnd);
					if(sign>0){PushTriangle(mesh,a,b,c); PushTriangle(mesh,a,c,d);}
					else {PushTriangle(mesh,a,c,b); PushTriangle(mesh,a,d,c);}
				}
			}
		}
		return mesh;
	}

	template<size_t N>
	PrimitiveMeshData BuildCharacterProfile(const PrimitiveMeshBuildDesc& desc,const CharacterBand (&profile)[N]) {
		return BuildCharacterVoxels(desc,[&](int x,int y,int z){
			if(y<0||y>=kCharacterGrid) return false;
			const auto& b=CharacterBandAt(profile,y);
			return x>=kCharacterGrid/2-b.halfWidth&&x<kCharacterGrid/2+b.halfWidth&&z>=b.back&&z<b.front;
		});
	}

	PrimitiveMeshData BuildPlane(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float hx = SafePositive(desc.size.x, 1.0f) * 0.5f;
		const float hz = SafePositive(desc.size.z, 1.0f) * 0.5f;
		PushQuad(mesh,
			{ -hx, 0.0f,  hz },
			{ -hx, 0.0f, -hz },
			{  hx, 0.0f, -hz },
			{  hx, 0.0f,  hz },
			{ 0.0f, 1.0f, 0.0f },
			{ 1.0f, 0.0f, 0.0f, 1.0f });
		return mesh;
	}

	PrimitiveMeshData BuildHeroFaceGraphic(const PrimitiveMeshBuildDesc& desc,bool iris) {
		// Perimeter in X/down, on one plane. Positive Y facing; no solid geometry.
		constexpr XMFLOAT2 eye[]={{-.50f,.065f},{-.39f,-.30f},{-.17f,-.49f},{.28f,-.46f},
			{.50f,-.23f},{.38f,.33f},{.16f,.46f},{-.24f,.40f}};
		constexpr XMFLOAT2 round[]={{-.50f,-.195f},{-.31f,-.47f},{.31f,-.47f},{.50f,-.195f},
			{.50f,.22f},{.28f,.49f},{-.28f,.49f},{-.50f,.22f}};
		const auto& curve=iris?round:eye;
		PrimitiveMeshData mesh{};
		const auto vertex=[&](float x,float z){return PushVertex(mesh,
			{x*desc.size.x,0.f,z*desc.size.z},{0.f,1.f,0.f},{1.f,0.f,0.f,-1.f},{x+.5f,z+.5f});};
		for (size_t i=0;i<8;++i) {
			const auto& a=curve[i]; const auto& b=curve[(i+1)%8];
			const auto center=vertex(0.f,0.f), next=vertex(b.x,b.y), first=vertex(a.x,a.y);
			PushTriangle(mesh,center,next,first);
		}
		return mesh;
	}

	PrimitiveMeshData BuildSphere(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float radius = SafePositive(desc.radius, 0.5f);
		const uint32_t slices = ClampSegments(desc.segments, 8, 128);
		const uint32_t stacks = (std::max)(4u, slices / 2u);
		for (uint32_t y = 0; y <= stacks; ++y) {
			const float v = static_cast<float>(y) / static_cast<float>(stacks);
			const float phi = v * kPi;
			const float sinPhi = std::sin(phi);
			const float cosPhi = std::cos(phi);
			for (uint32_t x = 0; x <= slices; ++x) {
				const float u = static_cast<float>(x) / static_cast<float>(slices);
				const float theta = u * kPi * 2.0f;
				const float sinTheta = std::sin(theta);
				const float cosTheta = std::cos(theta);
				const XMFLOAT3 normal = { sinPhi * cosTheta, cosPhi, sinPhi * sinTheta };
				const XMFLOAT3 position = { normal.x * radius, normal.y * radius, normal.z * radius };
				const XMFLOAT4 tangent = { -sinTheta, 0.0f, cosTheta, 1.0f };
				PushVertex(mesh, position, normal, tangent, { u, v });
			}
		}
		const uint32_t row = slices + 1;
		for (uint32_t y = 0; y < stacks; ++y) {
			for (uint32_t x = 0; x < slices; ++x) {
				const uint32_t a = y * row + x;
				const uint32_t b = (y + 1) * row + x;
				const uint32_t c = (y + 1) * row + x + 1;
				const uint32_t d = y * row + x + 1;
				PushTriangle(mesh, a, b, c);
				PushTriangle(mesh, a, c, d);
			}
		}
		return mesh;
	}

	PrimitiveMeshData BuildCylinder(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float radius = SafePositive(desc.radius, 0.5f);
		const float halfHeight = SafePositive(desc.height, 1.0f) * 0.5f;
		const uint32_t slices = ClampSegments(desc.segments, 8, 128);
		for (uint32_t i = 0; i <= slices; ++i) {
			const float u = static_cast<float>(i) / static_cast<float>(slices);
			const float theta = u * kPi * 2.0f;
			const float s = std::sin(theta);
			const float c = std::cos(theta);
			const XMFLOAT3 normal = { c, 0.0f, s };
			const XMFLOAT4 tangent = { -s, 0.0f, c, 1.0f };
			PushVertex(mesh, { c * radius, -halfHeight, s * radius }, normal, tangent, { u, 1.0f });
			PushVertex(mesh, { c * radius,  halfHeight, s * radius }, normal, tangent, { u, 0.0f });
		}
		for (uint32_t i = 0; i < slices; ++i) {
			const uint32_t a = i * 2;
			PushTriangle(mesh, a, a + 1, a + 3);
			PushTriangle(mesh, a, a + 3, a + 2);
		}

		const uint32_t topCenter = PushVertex(mesh, { 0.0f, halfHeight, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f, 0.5f });
		const uint32_t bottomCenter = PushVertex(mesh, { 0.0f, -halfHeight, 0.0f }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f, 0.5f });
		for (uint32_t i = 0; i < slices; ++i) {
			const float u0 = static_cast<float>(i) / static_cast<float>(slices) * kPi * 2.0f;
			const float u1 = static_cast<float>(i + 1) / static_cast<float>(slices) * kPi * 2.0f;
			const uint32_t top0 = PushVertex(mesh, { std::cos(u0) * radius, halfHeight, std::sin(u0) * radius }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(u0) * 0.5f, 0.5f + std::sin(u0) * 0.5f });
			const uint32_t top1 = PushVertex(mesh, { std::cos(u1) * radius, halfHeight, std::sin(u1) * radius }, { 0.0f, 1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(u1) * 0.5f, 0.5f + std::sin(u1) * 0.5f });
			const uint32_t bottom0 = PushVertex(mesh, { std::cos(u0) * radius, -halfHeight, std::sin(u0) * radius }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(u0) * 0.5f, 0.5f + std::sin(u0) * 0.5f });
			const uint32_t bottom1 = PushVertex(mesh, { std::cos(u1) * radius, -halfHeight, std::sin(u1) * radius }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(u1) * 0.5f, 0.5f + std::sin(u1) * 0.5f });
			PushTriangle(mesh, topCenter, top0, top1);
			PushTriangle(mesh, bottomCenter, bottom1, bottom0);
		}
		return mesh;
	}

	PrimitiveMeshData BuildCone(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float radius = SafePositive(desc.radius, 0.5f);
		const float height = SafePositive(desc.height, 1.0f);
		const float halfHeight = height * 0.5f;
		const uint32_t slices = ClampSegments(desc.segments, 8, 128);
		const XMFLOAT3 tip = { 0.0f, halfHeight, 0.0f };
		for (uint32_t i = 0; i < slices; ++i) {
			const float u0 = static_cast<float>(i) / static_cast<float>(slices);
			const float u1 = static_cast<float>(i + 1) / static_cast<float>(slices);
			const float t0 = u0 * kPi * 2.0f;
			const float t1 = u1 * kPi * 2.0f;
			const float c0 = std::cos(t0), s0 = std::sin(t0);
			const float c1 = std::cos(t1), s1 = std::sin(t1);
			const XMFLOAT3 p0 = { c0 * radius, -halfHeight, s0 * radius };
			const XMFLOAT3 p1 = { c1 * radius, -halfHeight, s1 * radius };
			const XMFLOAT3 n0 = Normalize3(c0 * height, radius, s0 * height, { c0, 0.0f, s0 });
			const XMFLOAT3 n1 = Normalize3(c1 * height, radius, s1 * height, { c1, 0.0f, s1 });
			const XMFLOAT3 nt = Normalize3((c0 + c1) * height, radius, (s0 + s1) * height, { 0.0f, 1.0f, 0.0f });
			const uint32_t a = PushVertex(mesh, p0, n0, { -s0, 0.0f, c0, 1.0f }, { u0, 1.0f });
			const uint32_t b = PushVertex(mesh, tip, nt, { -s0, 0.0f, c0, 1.0f }, { (u0 + u1) * 0.5f, 0.0f });
			const uint32_t c = PushVertex(mesh, p1, n1, { -s1, 0.0f, c1, 1.0f }, { u1, 1.0f });
			PushTriangle(mesh, a, b, c);
		}
		const uint32_t center = PushVertex(mesh, { 0.0f, -halfHeight, 0.0f }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f, 0.5f });
		for (uint32_t i = 0; i < slices; ++i) {
			const float t0 = static_cast<float>(i) / static_cast<float>(slices) * kPi * 2.0f;
			const float t1 = static_cast<float>(i + 1) / static_cast<float>(slices) * kPi * 2.0f;
			const uint32_t p0 = PushVertex(mesh, { std::cos(t0) * radius, -halfHeight, std::sin(t0) * radius }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(t0) * 0.5f, 0.5f + std::sin(t0) * 0.5f });
			const uint32_t p1 = PushVertex(mesh, { std::cos(t1) * radius, -halfHeight, std::sin(t1) * radius }, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f }, { 0.5f + std::cos(t1) * 0.5f, 0.5f + std::sin(t1) * 0.5f });
			PushTriangle(mesh, center, p1, p0);
		}
		return mesh;
	}

	PrimitiveMeshData BuildCapsule(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float radius = SafePositive(desc.radius, 0.5f);
		const float height = (std::max)(SafePositive(desc.height, 1.0f), radius * 2.0f);
		const float cylinderHalf = (std::max)(0.0f, height * 0.5f - radius);
		const uint32_t slices = ClampSegments(desc.segments, 8, 128);
		const uint32_t hemisphereSteps = (std::max)(4u, slices / 4u);

		std::vector<uint32_t> previousRing;
		auto addRing = [&](float y, float ringRadius, const XMFLOAT3& normalCenter) {
			std::vector<uint32_t> ring;
			ring.reserve(slices + 1);
			for (uint32_t i = 0; i <= slices; ++i) {
				const float u = static_cast<float>(i) / static_cast<float>(slices);
				const float theta = u * kPi * 2.0f;
				const float s = std::sin(theta);
				const float c = std::cos(theta);
				const XMFLOAT3 position = { c * ringRadius, y, s * ringRadius };
				const XMFLOAT3 normal = Normalize3(position.x - normalCenter.x, position.y - normalCenter.y, position.z - normalCenter.z, { c, 0.0f, s });
				ring.push_back(PushVertex(mesh, position, normal, { -s, 0.0f, c, 1.0f }, { u, 0.5f - y / height }));
			}
			if (!previousRing.empty()) {
				for (uint32_t i = 0; i < slices; ++i) {
					PushTriangle(mesh, previousRing[i], ring[i], ring[i + 1]);
					PushTriangle(mesh, previousRing[i], ring[i + 1], previousRing[i + 1]);
				}
			}
			previousRing = ring;
		};

		for (uint32_t i = 0; i <= hemisphereSteps; ++i) {
			const float t = static_cast<float>(i) / static_cast<float>(hemisphereSteps);
			const float phi = t * kPi * 0.5f;
			addRing(cylinderHalf + std::cos(phi) * radius, std::sin(phi) * radius, { 0.0f, cylinderHalf, 0.0f });
		}
		for (uint32_t i = 1; i <= hemisphereSteps; ++i) {
			const float t = static_cast<float>(i) / static_cast<float>(hemisphereSteps);
			const float phi = kPi * 0.5f + t * kPi * 0.5f;
			addRing(-cylinderHalf + std::cos(phi) * radius, std::sin(phi) * radius, { 0.0f, -cylinderHalf, 0.0f });
		}
		return mesh;
	}

	// Right triangular prism. Useful for tapered blades, shield rims, braces and roofs.
	PrimitiveMeshData BuildWedge(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float hx = SafePositive(desc.size.x, 1.0f) * 0.5f;
		const float hy = SafePositive(desc.size.y, 1.0f) * 0.5f;
		const float hz = SafePositive(desc.size.z, 1.0f) * 0.5f;
		const XMFLOAT3 a = { -hx, -hy, -hz };
		const XMFLOAT3 b = {  hx, -hy, -hz };
		const XMFLOAT3 c = { -hx,  hy, -hz };
		const XMFLOAT3 d = { -hx, -hy,  hz };
		const XMFLOAT3 e = {  hx, -hy,  hz };
		const XMFLOAT3 f = { -hx,  hy,  hz };
		PushFlatTriangle(mesh, a, c, b);
		PushFlatTriangle(mesh, d, e, f);
		PushQuad(mesh, a, b, e, d, { 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		PushQuad(mesh, d, f, c, a, { -1.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, -1.0f, 1.0f });
		const XMFLOAT3 slopeNormal = Normalize3(hy, hx, 0.0f, { 0.707f, 0.707f, 0.0f });
		PushQuad(mesh, b, c, f, e, slopeNormal, { -slopeNormal.y, slopeNormal.x, 0.0f, 1.0f });
		return mesh;
	}

	// Square pyramid with flat faces. It doubles as a low-cost point, cap or roof piece.
	PrimitiveMeshData BuildPyramid(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float hx = SafePositive(desc.size.x, 1.0f) * 0.5f;
		const float hy = SafePositive(desc.size.y, 1.0f) * 0.5f;
		const float hz = SafePositive(desc.size.z, 1.0f) * 0.5f;
		const XMFLOAT3 frontLeft = { -hx, -hy, -hz };
		const XMFLOAT3 frontRight = { hx, -hy, -hz };
		const XMFLOAT3 backRight = { hx, -hy, hz };
		const XMFLOAT3 backLeft = { -hx, -hy, hz };
		const XMFLOAT3 tip = { 0.0f, hy, 0.0f };
		PushFlatTriangle(mesh, frontLeft, tip, frontRight);
		PushFlatTriangle(mesh, frontRight, tip, backRight);
		PushFlatTriangle(mesh, backRight, tip, backLeft);
		PushFlatTriangle(mesh, backLeft, tip, frontLeft);
		PushQuad(mesh, frontLeft, frontRight, backRight, backLeft,
			{ 0.0f, -1.0f, 0.0f }, { 1.0f, 0.0f, 0.0f, 1.0f });
		return mesh;
	}

	// Faceted diamond/gem primitive with even triangular faces in every direction.
	PrimitiveMeshData BuildOctahedron(const PrimitiveMeshBuildDesc& desc) {
		PrimitiveMeshData mesh = {};
		const float hx = SafePositive(desc.size.x, 1.0f) * 0.5f;
		const float hy = SafePositive(desc.size.y, 1.0f) * 0.5f;
		const float hz = SafePositive(desc.size.z, 1.0f) * 0.5f;
		const XMFLOAT3 top = { 0.0f, hy, 0.0f };
		const XMFLOAT3 bottom = { 0.0f, -hy, 0.0f };
		const XMFLOAT3 left = { -hx, 0.0f, 0.0f };
		const XMFLOAT3 right = { hx, 0.0f, 0.0f };
		const XMFLOAT3 front = { 0.0f, 0.0f, -hz };
		const XMFLOAT3 back = { 0.0f, 0.0f, hz };
		PushFlatTriangle(mesh, top, right, front);
		PushFlatTriangle(mesh, top, front, left);
		PushFlatTriangle(mesh, top, left, back);
		PushFlatTriangle(mesh, top, back, right);
		PushFlatTriangle(mesh, bottom, front, right);
		PushFlatTriangle(mesh, bottom, left, front);
		PushFlatTriangle(mesh, bottom, back, left);
		PushFlatTriangle(mesh, bottom, right, back);
		return mesh;
	}
}

#ifdef ISEKAI_GY31_ARENA
namespace isekai::trial { PrimitiveMeshData makeMesh(PrimitiveMeshKind); }
#endif
PrimitiveMeshData PrimitiveMeshFactory::Build(const PrimitiveMeshBuildDesc& desc) {
#ifdef ISEKAI_GY31_ARENA
	if (desc.kind >= PrimitiveMeshKind::TrialHelm && desc.kind <= PrimitiveMeshKind::TrialCityRidge)
		return isekai::trial::makeMesh(desc.kind);
#endif
	switch (desc.kind) {
	case PrimitiveMeshKind::Cube:
		return BuildCube(desc);
	case PrimitiveMeshKind::FractureSpall:
	case PrimitiveMeshKind::FractureShard:
	case PrimitiveMeshKind::FractureSlab:
		return BuildFractureStone(desc);
	case PrimitiveMeshKind::Sphere:
		return BuildSphere(desc);
	case PrimitiveMeshKind::Capsule:
		return BuildCapsule(desc);
	case PrimitiveMeshKind::Cylinder:
		return BuildCylinder(desc);
	case PrimitiveMeshKind::Cone:
		return BuildCone(desc);
	case PrimitiveMeshKind::Plane:
	case PrimitiveMeshKind::Grid:
		return BuildPlane(desc);
	case PrimitiveMeshKind::Wedge:
		return BuildWedge(desc);
	case PrimitiveMeshKind::Pyramid:
		return BuildPyramid(desc);
	case PrimitiveMeshKind::Octahedron:
		return BuildOctahedron(desc);
	case PrimitiveMeshKind::CharacterBevelBox:
		return BuildCharacterBevelBox(desc);
	case PrimitiveMeshKind::CharacterSkull: return BuildCharacterProfile(desc,kSkull);
	case PrimitiveMeshKind::CharacterHair: return BuildCharacterProfile(desc,kHair);
	case PrimitiveMeshKind::CharacterTunic: return BuildCharacterProfile(desc,kTunic);
	case PrimitiveMeshKind::CharacterCoat: return BuildCharacterProfile(desc,kCoat);
	case PrimitiveMeshKind::CharacterCuirass: return BuildCharacterProfile(desc,kCuirass);
	case PrimitiveMeshKind::CharacterLimb: return BuildCharacterProfile(desc,kLimb);
	case PrimitiveMeshKind::CharacterCrest: return BuildCharacterProfile(desc,kCrest);
	case PrimitiveMeshKind::CharacterMuzzle: return BuildCharacterProfile(desc,kMuzzle);
	case PrimitiveMeshKind::CharacterGel: return BuildCharacterProfile(desc,kGel);
	case PrimitiveMeshKind::CharacterBoot: return BuildCharacterProfile(desc,kBoot);
	case PrimitiveMeshKind::CultureSkull: return isekai::culture::BuildContour(desc,isekai::culture::contours::kSkull);
	case PrimitiveMeshKind::CultureTunic: return isekai::culture::BuildContour(desc,isekai::culture::contours::kTunic);
	case PrimitiveMeshKind::CultureBoot: return isekai::culture::BuildContour(desc,isekai::culture::contours::kBoot);
	case PrimitiveMeshKind::CultureSleeve: return isekai::culture::BuildContour(desc,isekai::culture::contours::kSleeve);
	case PrimitiveMeshKind::CultureForearm: return isekai::culture::BuildContour(desc,isekai::culture::contours::kForearm);
	case PrimitiveMeshKind::CultureUpperTrousers: return isekai::culture::BuildContour(desc,isekai::culture::contours::kUpperTrousers);
	case PrimitiveMeshKind::CultureLowerTrousers: return isekai::culture::BuildContour(desc,isekai::culture::contours::kLowerTrousers);
	case PrimitiveMeshKind::CulturePelvis: return isekai::culture::BuildContour(desc,isekai::culture::contours::kPelvis);
	case PrimitiveMeshKind::CultureHand: return isekai::culture::BuildContour(desc,isekai::culture::contours::kHand);
	case PrimitiveMeshKind::CultureGripHand: return isekai::culture::BuildContour(desc,isekai::culture::contours::kGripHand);
	case PrimitiveMeshKind::CultureBootHeel: return isekai::culture::BuildArticulatedBoot(desc,false,false);
	case PrimitiveMeshKind::CultureBootToe: return isekai::culture::BuildArticulatedBoot(desc,false,true);
	case PrimitiveMeshKind::CultureBootWideHeel: return isekai::culture::BuildArticulatedBoot(desc,true,false);
	case PrimitiveMeshKind::CultureBootWideToe: return isekai::culture::BuildArticulatedBoot(desc,true,true);
	case PrimitiveMeshKind::CultureMidPelvis: return isekai::culture::BuildContour(desc,isekai::culture::kMidPelvisContour.loops);
	case PrimitiveMeshKind::CultureMidHand: return isekai::culture::BuildContour(desc,isekai::culture::kMidHandContour.loops);
	case PrimitiveMeshKind::CultureMidBoot: return isekai::culture::BuildContour(desc,isekai::culture::kMidBootContour.loops);
	case PrimitiveMeshKind::CultureMidBootHeel: return isekai::culture::BuildArticulatedBoot(desc,false,false,false);
	case PrimitiveMeshKind::CultureMidBootToe: return isekai::culture::BuildArticulatedBoot(desc,false,true,false);
	case PrimitiveMeshKind::CultureMidBootWideHeel: return isekai::culture::BuildArticulatedBoot(desc,true,false,false);
	case PrimitiveMeshKind::CultureMidBootWideToe: return isekai::culture::BuildArticulatedBoot(desc,true,true,false);
	case PrimitiveMeshKind::SiegeQuiverShell: return BuildSiegeQuiverShell(desc);
	case PrimitiveMeshKind::SiegeQuiverFletching: return BuildSiegeQuiverFletching(desc);
	case PrimitiveMeshKind::HeroHairSweep: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kSweep);
	case PrimitiveMeshKind::HeroHairNia: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kNiaBob);
	case PrimitiveMeshKind::HeroTunic: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kTunic);
	case PrimitiveMeshKind::HeroShoulder: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kShoulder);
	case PrimitiveMeshKind::HeroSleeve: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kSleeve);
	case PrimitiveMeshKind::HeroTravelVest: return BuildCharacterVoxels(desc,isekai::hero_look::TravelVest);
	case PrimitiveMeshKind::HeroSkull: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kSkull);
	case PrimitiveMeshKind::HeroHairLock: return isekai::culture::BuildContour(desc,isekai::hero_look::contour::kLock);
	case PrimitiveMeshKind::HeroEyeGraphic: return BuildHeroFaceGraphic(desc,false);
	case PrimitiveMeshKind::HeroIrisGraphic: return BuildHeroFaceGraphic(desc,true);
	default:
		if (isekai::culture::ancestry::IsPart(desc.kind)) return isekai::culture::ancestry::Build(desc);
		return BuildCube(desc);
	}
}

float PrimitiveMeshFactory::CharacterProfileSurfaceZ(PrimitiveMeshKind kind,float y,bool front) {
	if(kind==PrimitiveMeshKind::HeroSkull && front) return isekai::hero_look::contour::SkullFront(y);
	switch(kind) {
	case PrimitiveMeshKind::CharacterSkull: return CharacterSurfaceZ(kSkull,y,front);
	case PrimitiveMeshKind::CultureSkull: return isekai::culture::SkullSurface(front);
	case PrimitiveMeshKind::CharacterTunic: return CharacterSurfaceZ(kTunic,y,front);
	case PrimitiveMeshKind::CharacterCoat: return CharacterSurfaceZ(kCoat,y,front);
	case PrimitiveMeshKind::CharacterCuirass: return CharacterSurfaceZ(kCuirass,y,front);
	case PrimitiveMeshKind::CharacterMuzzle: return CharacterSurfaceZ(kMuzzle,y,front);
	case PrimitiveMeshKind::CharacterGel: return CharacterSurfaceZ(kGel,y,front);
	default: return front?.5f:-.5f;
	}
}
