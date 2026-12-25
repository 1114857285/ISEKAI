#include "../../BattlefieldPoseEpochStorage.h"

#include <chrono>
#include <cstdio>

namespace {
struct Pose {
	std::array<std::uint64_t,160> components{};
};
using Key=std::uint64_t;

bool Fill(Key key,unsigned epoch,Pose& out) {
	if (key%97u==61u) return false;
	out.components.front()=key;
	out.components.back()=epoch;
	return true;
}

bool MatchLegacy() {
	BattlefieldPoseEpochStorage<Pose,32> reusable;
	std::unordered_map<Key,Pose> legacy;
	unsigned computedA=0,computedB=0,maxSpill=0;
	for (unsigned epoch=0;epoch<200;++epoch) {
		legacy.clear(); reusable.Clear();
		for (unsigned i=0;i<196;++i) {
			const Key key=(i%121u)*0x1000000001ull;
			auto found=legacy.find(key);
			if (found==legacy.end()) {
				++computedA;
				Pose value{};
				if (Fill(key,epoch,value)) found=legacy.emplace(key,value).first;
			}
			const auto* actual=reusable.FindOrSample(key,[&](Pose& p) { ++computedB;return Fill(key,epoch,p); });
			const auto* expected=found==legacy.end() ? nullptr : &found->second;
			if ((expected==nullptr)!=(actual==nullptr) || (actual && actual->components!=expected->components)) return false;
			if (reusable.ActiveCount()!=legacy.size() || computedA!=computedB) return false;
		}
		if (reusable.OverflowCount()>maxSpill) maxSpill=static_cast<unsigned>(reusable.OverflowCount());
	}
	reusable.Clear();
	return reusable.ActiveCount()==0 && reusable.RetainedCount()==32 && maxSpill>40;
}

template<class Work>
double Timed(Work&& work) {
	const auto begin=std::chrono::steady_clock::now();
	volatile auto check=work();
	(void)check;
	return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
}

template<class Step>
std::uint64_t Work(Step&& step) {
	std::uint64_t check=0;
	for (unsigned epoch=0;epoch<800;++epoch) step(epoch,check);
	return check;
}
}

int main() {
	if (!MatchLegacy()) { std::puts("Pose cache differs from legacy.");return 1; }
	BattlefieldPoseEpochStorage<Pose> reusable;
	std::unordered_map<Key,Pose> legacy;
	legacy.reserve(512);
	const auto keys=[](unsigned ordinal) { return static_cast<Key>(ordinal%174u)*0x1000000001ull; };
	const auto makeLegacy=[&]() {
		return Work([&](unsigned epoch,std::uint64_t& sum) {
			legacy.clear();
			for (unsigned n=0;n<240;++n) {
				const auto key=keys(n);
				auto it=legacy.find(key);
				if (it==legacy.end()) { Pose p{}; if (Fill(key,epoch,p)) it=legacy.emplace(key,p).first; }
				if (it!=legacy.end()) sum+=it->second.components.back()+it->second.components.front();
			}
		});
	};
	const auto makeReusable=[&]() {
		return Work([&](unsigned epoch,std::uint64_t& sum) {
			reusable.Clear();
			for (unsigned n=0;n<240;++n) {
				const auto key=keys(n);
				const auto* result=reusable.FindOrSample(key,[&](Pose& p) { return Fill(key,epoch,p); });
				if (result) sum+=result->components.back()+result->components.front();
			}
		});
	};
	if (makeLegacy()!=makeReusable() || reusable.OverflowCount()!=0 || reusable.RetainedCount()<160) return 2;
	const auto legacyFirst=Timed(makeLegacy), reusableFirst=Timed(makeReusable), reusableSecond=Timed(makeReusable), legacySecond=Timed(makeLegacy);
	std::printf("Pose storage matches legacy: 39,200 epoch/collision/overflow/failed-sample requests.\n");
	std::printf("Synthetic cache-only 800x240 requests: %.2f / %.2f ms before; %.2f / %.2f ms after. Not a scene measurement.\n",
		legacyFirst,legacySecond,reusableFirst,reusableSecond);
}
