#include "../../GltfFixtureLightingUniforms.h"
#include "../../UniformVec4BulkWrite.h"

#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

using UniformVec4BulkWrite::CopyChangedPrefix;
struct Vec { float x,y,z,w; };
static_assert(sizeof(Vec)==UniformVec4BulkWrite::VecBytes);
constexpr int Count=2304,TotalFixtures=16;
using Buffer=std::array<Vec,Count>;
struct Frame {
	static constexpr unsigned kMaxPointLights=TotalFixtures;
	Vec fixtureRoomMin[16]{},fixtureRoomMax[16]{};
	Vec fixtureReceiverMin[256]{},fixtureReceiverMax[256]{};
	Vec fixtureBlockerMin[384]{},fixtureBlockerMax[384]{};
	Vec fixtureBounce[768]{};
	Vec pointLightPositionRadius[16]{},pointLightColorIntensity[16]{},pointLightParams{0,1,0,0};
};

static void Check(bool good,const char* what) {
	if (!good) { std::fprintf(stderr,"%s\n",what); std::exit(1); }
}

// Retain the pre-change per-slot writers as the oracle, without sharing the
// batched lengths and endpoints under test.
__declspec(noinline) static std::size_t Scalar(Buffer& buffer,const Frame& ctx) {
	std::size_t prefix=0;
	const auto set=[&](int id,const Vec& v) {
		if (std::memcmp(&buffer[id],&v,sizeof(v))!=0) {
			std::memcpy(&buffer[id],&v,sizeof(v));
			prefix=(std::max)(prefix,static_cast<std::size_t>(id+1)*sizeof(v));
		}
	};
	const auto fixture=[&](int n,const Vec& v) {set(n+29,v);};
	for (int i=0;i<16;++i) {fixture(97+i,ctx.fixtureRoomMin[i]);fixture(113+i,ctx.fixtureRoomMax[i]);}
	for (int i=0;i<256;++i) {fixture(1763+i,ctx.fixtureReceiverMin[i]);fixture(2019+i,ctx.fixtureReceiverMax[i]);}
	for (int l=0;l<16;++l) for (int b=0;b<static_cast<int>(ctx.fixtureRoomMax[l].w);++b) {
		const int i=l*24+b;fixture(160+i,ctx.fixtureBlockerMin[i]);fixture(544+i,ctx.fixtureBlockerMax[i]);
	}
	for (int i=0;i<16*48;++i) set(1024+i,ctx.fixtureBounce[i]);
	for (int i=0;i<16;++i) {set(93+i,ctx.pointLightPositionRadius[i]);set(109+i,ctx.pointLightColorIntensity[i]);}
	set(125,ctx.pointLightParams);
	return prefix;
}

__declspec(noinline) static std::size_t Bulk(Buffer& buffer,const Frame& ctx) {
	std::size_t prefix=0;
	GltfFixtureLightingUniforms::Apply(ctx,[&](int first,const Vec* values,std::size_t count) {
		prefix=(std::max)(prefix,CopyChangedPrefix(buffer.data(),buffer.size(),first,values,count));
	});
	return prefix;
}

int main() {
	Buffer expected{},actual{};
	for (int i=0;i<Count;++i) expected[i]=actual[i]={static_cast<float>(i),0,1,-2};
	for (int i=0;i<600;++i) {
		Frame frame{};
		if (i%5!=0) {
			const int light=i%16;
			frame.fixtureRoomMin[light]={-1,2,3,4};
			frame.fixtureRoomMax[light]={2,3,4,static_cast<float>(i%25)};
			for (int b=0;b<i%25;++b) {
				frame.fixtureBlockerMin[light*24+b]={0,-3,0,1};
				frame.fixtureBlockerMax[light*24+b]={0,2,0,4};
			}
			frame.pointLightColorIntensity[light]={1,3,6,2};
			frame.pointLightPositionRadius[light]={5,9,6,12};
			frame.pointLightParams={1,1,1,-0.f};
			frame.fixtureReceiverMin[255-i%256]={0,-0.f,3,2};
			frame.fixtureReceiverMax[255-i%256]={11,0,-0.f,2};
			const std::uint32_t nan=0x7fc01234u+static_cast<unsigned>(i);
			std::memcpy(&frame.fixtureBounce[767-i%768].z,&nan,sizeof(nan));
			frame.fixtureBounce[767-i%768].w=.9f;
		}
		Check(Scalar(expected,frame)==Bulk(actual,frame),"prefix for dirty upload changed");
		Check(std::memcmp(&actual,&expected,sizeof(actual))==0,"material register payload changed");
		Check(Bulk(actual,frame)==0,"identical material marked dirty");
	}
	const auto before=actual;
	Check(!CopyChangedPrefix(actual.data(),actual.size(),-1,expected.data(),1) &&
		!CopyChangedPrefix(actual.data(),actual.size(),Count-1,expected.data(),2) &&
		!CopyChangedPrefix(actual.data(),actual.size(),0,nullptr,1) &&
		!CopyChangedPrefix(actual.data(),actual.size(),0,expected.data(),0) &&
		std::memcmp(&actual,&before,sizeof(actual))==0,"invalid range changed a buffer");

	const auto timed=[](bool bulk) {
		using Clock=std::chrono::steady_clock;
		constexpr int Draws=117;
		std::vector<Buffer> materials(Draws);
		Frame exterior{};
		std::size_t total=0;
		const auto start=Clock::now();
		for (int n=0;n<160*Draws;++n) {
			exterior.pointLightParams.y=(n/Draws)%2 == 0 ? 1.f : .9f;
			auto& out=materials[static_cast<std::size_t>(n%Draws)];
			total+=bulk ? Bulk(out,exterior) : Scalar(out,exterior);
		}
		std::printf("%s ms=%.4f dirtyPrefixChecksum=%zu\n",bulk?"bulk":"scalar",
			std::chrono::duration<double,std::milli>(Clock::now()-start).count(),total);
		return total;
	};
	for (unsigned n=0;n<3;++n) {
		const auto a=timed((n%2)!=0), b=timed((n%2)==0);
		Check(a==b && a>0,"time trial changed bytes or skipped the upload");
	}
	std::puts("600 whole-buffer comparisons and dirty ranges passed (room teardown, maximum blockers, signed zero, NaN payload).\n");
}
