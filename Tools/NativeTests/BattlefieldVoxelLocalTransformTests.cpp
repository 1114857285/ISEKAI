#include "../../BattlefieldVoxelLocalTransform.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <vector>

namespace {
using namespace DirectX;
struct Part { XMFLOAT3 scale,rotation,offset; };
__declspec(noinline) XMMATRIX Legacy(const Part& p) {
	return XMMatrixScaling(p.scale.x,p.scale.y,p.scale.z) *
		XMMatrixRotationRollPitchYaw(p.rotation.x,p.rotation.y,p.rotation.z) *
		XMMatrixTranslation(p.offset.x,p.offset.y,p.offset.z);
}
__declspec(noinline) XMMATRIX Prepared(const Part& p) {
	return BattlefieldVoxelLocalTransform::Compose(p.scale,p.rotation,p.offset);
}

bool Same(const XMMATRIX& first,const XMMATRIX& second) {
	XMFLOAT4X4 a{},b{};
	XMStoreFloat4x4(&a,first); XMStoreFloat4x4(&b,second);
	for (unsigned row=0;row<4;++row) for (unsigned col=0;col<4;++col) {
		const auto x=a.m[row][col],y=b.m[row][col];
		if (!(x==y || (std::isnan(x)&&std::isnan(y)))) {
			std::printf("Matrix differs in row %u, column %u: %.9g vs %.9g.\n",row,col,x,y);
			return false;
		}
	}
	return true;
}

template<class Compose>
double Time(const std::vector<Part>& parts,Compose build) {
	const auto begin=std::chrono::steady_clock::now();
	float sum=0;
	for (unsigned pass=0;pass<35;++pass) for (const auto& part:parts) {
		const auto matrix=build(part);
		sum+=XMVectorGetX(matrix.r[pass%4]);
	}
	volatile float preventElision=sum;
	(void)preventElision;
	return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
}
}

int main() {
	std::uint32_t seed=0x491b8dc5u;
	const auto uniform=[&](float radius) {
		seed=seed*1664525u+1013904223u;
		return (static_cast<float>(seed>>8)*(1.f/8388608.f)-1.f)*radius;
	};
	std::vector<Part> parts;
	for (unsigned i=0;i<32768;++i) {
		const Part part{{uniform(2.f),uniform(2.f),uniform(2.f)},
			i%4 ? XMFLOAT3{0,-0.f,0} : XMFLOAT3{uniform(XM_PI),uniform(XM_PI),uniform(XM_PI)},
			{uniform(.9f),uniform(1.7f),uniform(.9f)}};
		const auto node=XMMatrixRotationRollPitchYaw(uniform(XM_PI),uniform(XM_PI),uniform(XM_PI))*
			XMMatrixTranslation(uniform(2.f),uniform(2.f),uniform(2.f));
		const auto rigScale=XMMatrixScaling(1.12f,1.12f,1.12f);
		const auto root=XMMatrixRotationY(uniform(XM_PI))*XMMatrixTranslation(8100.f+uniform(22.f),8.4f,uniform(16.f));
		if (!Same(Legacy(part),Prepared(part)) || !Same(Legacy(part)*node*rigScale*root,Prepared(part)*node*rigScale*root))
			return 1;
		parts.push_back(part);
	}
	const auto invalid=(std::numeric_limits<float>::infinity)(),nan=(std::numeric_limits<float>::quiet_NaN)();
	for (const Part& part : {Part{{invalid,1,1},{},{1,2,3}},Part{{1,1,1},{nan,0,0},{}},
		Part{{1,0,-1},{0,-0.f,0},{1,2,3}},Part{{1,1,1},{104.f,0,0},{1,2,3}},
		Part{{1,1,1},{1,2,3},{1,nan,2}},Part{{(std::numeric_limits<float>::max)(),1,1},{.25f,0,0},{}}})
		if (!Same(Legacy(part),Prepared(part))) return 2;
	const auto legacyFirst=Time(parts,Legacy), preparedFirst=Time(parts,Prepared);
	const auto preparedSecond=Time(parts,Prepared), legacySecond=Time(parts,Legacy);
	std::printf("32768 local/rig/root matrix pairs + 6 edge cases match exactly (signed zero compares equal).\n");
	std::printf("Synthetic transform-only timing, legacy %.2f / %.2f ms, prepared %.2f / %.2f ms; not a scene frame measurement.\n",
		legacyFirst,legacySecond,preparedFirst,preparedSecond);
}
