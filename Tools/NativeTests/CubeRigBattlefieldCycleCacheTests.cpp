#include "../../CubeRigBattlefieldCycleCache.h"
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>

using namespace CubeRigAnimation;

static void Require(bool value,const char* reason) {
	if (!value) { std::cerr<<reason<<'\n'; std::exit(1); }
}

static void Load(CubeRigClipV2Asset& clip,const char* path) {
	std::ifstream stream(path);
	Require(stream.good() && ReadCubeRigClipV2(clip,stream),path);
}

static bool Compare(CubeRigBattlefieldCycleCache& cache,const CubeRigClipV2Asset& clip,float time,
	CubeRigClipSampling::Playback playback=CubeRigClipSampling::Playback::AuthoredCycle) {
	CubeRigV1Pose baseline,actual;
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		const auto i=CubeRigNodeIndex(spec.id);
		baseline.model[i].valid=actual.model[i].valid=true;
	}
	const bool expected=SampleCubeRigClipV2Pose(clip,time,true,baseline,playback);
	Require(cache.Sample(clip,time,actual,playback)==expected,"sample result changed");
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		const auto i=CubeRigNodeIndex(spec.id);
		const auto& a=baseline.local[i];
		const auto& b=actual.local[i];
		Require(a.valid==b.valid && baseline.model[i].valid==actual.model[i].valid,"validity changed");
		Require(std::memcmp(&a.position,&b.position,sizeof(a.position))==0,"translation changed");
		Require(std::memcmp(&a.rotation,&b.rotation,sizeof(a.rotation))==0,"quaternion changed");
		Require(std::memcmp(&a.scale,&b.scale,sizeof(a.scale))==0,"scale changed");
	}
	return expected;
}

static void CheckSinglePlay(CubeRigBattlefieldCycleCache& cache,const CubeRigClipV2Asset& loop) {
	using CubeRigClipSampling::Playback;
	const CubeRigBattlefieldCycleCache::Lifetime owner{4,5,6};
	const auto time=loop.duration*2.37f;
	Require(loop.looping && CubeRigClipSampling::Seconds(time,loop.duration,loop.looping,Playback::Once)!=
		CubeRigClipSampling::Seconds(time,loop.duration,loop.looping,Playback::AuthoredCycle),"not a distinguishing loop case");
	cache.Begin(true,owner);
	Require(Compare(cache,loop,time) && Compare(cache,loop,time,Playback::Once),"loop/once cache alias");
	Require(Compare(cache,loop,time,Playback::Once) && Compare(cache,loop,time),"playback lane reuse failed");
	const auto same=cache.Tally();
	Require(same.hits==1 && same.misses==1 && same.onceHits==1 && same.onceMisses==1,"playback was not isolated");
	cache.Begin(true,owner);
	Require(Compare(cache,loop,time,Playback::Once) && cache.Tally().onceRetainedHits==1,"lost retained once sample");
	for (const CubeRigBattlefieldCycleCache::Lifetime change : {
		CubeRigBattlefieldCycleCache::Lifetime{4,6,6}, {4,6,7}, {5,6,7}, {} }) {
		cache.Begin(true,change);
		Require(Compare(cache,loop,time,Playback::Once) && cache.Tally().onceMisses==1,"once sample crossed owner");
	}
	const CubeRigClipV2Asset missing{};
	Require(!Compare(cache,missing,0,Playback::Once) && !Compare(cache,missing,0,Playback::Once) &&
		cache.Tally().onceMisses==3,"invalid once sample cached");

	CubeRigClipV2Asset strike,heavy;
	Load(strike,"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_attack.cuberigclip");
	Load(heavy,"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_attack_4.cuberigclip");
	struct Action { const CubeRigClipV2Asset* clip; float time; };
	std::vector<Action> requests;
	for (unsigned frame=0;frame<128;++frame) for (unsigned actor=0;actor<234;++actor) {
		const auto* clip=actor%2u ? &strike : &heavy;
		const auto tick=static_cast<int>((frame+actor%37u)%101u)-3;
		requests.push_back({clip,static_cast<float>(tick)/60.0f});
	}
	std::size_t reused=0,retained=0;
	for (std::size_t i=0;i<requests.size();++i) {
		if (i%234u==0) cache.Begin(true,owner);
		Require(Compare(cache,*requests[i].clip,requests[i].time,Playback::Once),"authored strike differed");
		if (i%234u==233u) {reused+=cache.Tally().onceHits; retained+=cache.Tally().onceRetainedHits;}
	}
	Require(reused>requests.size()/2u && retained>1000,"could not reuse a repeated fixed-step attack sample");
	const auto run=[&](bool useCache) {
		using Clock=std::chrono::steady_clock;
		cache.Begin(false);
		const auto start=Clock::now();
		float fingerprint=0;
		for (std::size_t i=0;i<requests.size();++i) {
			if (i%234u==0 && useCache) cache.Begin(false,owner);
			CubeRigV1Pose pose{};
			const auto& r=requests[i];
			const auto ok=useCache ? cache.Sample(*r.clip,r.time,pose,Playback::Once) :
				SampleCubeRigClipV2Pose(*r.clip,r.time,true,pose,Playback::Once);
			Require(ok,"strike benchmark input invalid");
			fingerprint+=pose.local[CubeRigNodeIndex(CubeRigNodeId::RightWrist)].rotation.y;
		}
		const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
		std::cout<<(useCache?"once-retained":"once-raw")<<" requests="<<requests.size()<<" ms="<<ms<<'\n';
		return fingerprint;
	};
	for (unsigned i=0;i<3;++i) {
		const float a=run(i%2u!=0),b=run(i%2u==0);
		Require(a==b,"strike benchmark changed output");
	}
	std::cout<<requests.size()<<" exact strike requests, reused="<<reused<<" retained="<<retained<<'\n';
}

static void CheckStrideKeys(CubeRigBattlefieldCycleCache& cache,const CubeRigClipV2Asset& run) {
	CubeRigClipV2Asset walk;
	Load(walk,"Res/Gameplay/CubeRig/Clips/archer/standing_walk_forward.cuberigclip");
	const CubeRigBattlefieldCycleCache::Lifetime owner{91,22,8};
	const float walkTime=.25f,runTime=.32f,weight=.45f;
	unsigned exact=0;
	auto check=[&](const CubeRigClipV2Asset& a,float ta,const CubeRigClipV2Asset& b,float tb,
		float w,bool hit,float changedInput=0.f) {
		// Exercise the storage/key contract with two real source poses. This
		// local callback is not a second copy of the game's animation mixer.
		const auto sample=[&](CubeRigV1Pose& out,bool = false) {
			CubeRigV1Pose other{};
			if (!SampleCubeRigClipV2Pose(a,ta,true,out) || !SampleCubeRigClipV2Pose(b,tb,true,other)) return false;
			for (const auto& spec:kCubeRigV1NodeSpecs) {
				const auto i=CubeRigNodeIndex(spec.id);
				out.local[i].position.x=CubeRigLerp(out.local[i].position.x,other.local[i].position.x,w)+changedInput;
			}
			return true;
		};
		CubeRigV1Pose reference{},actual{};
		const auto before=cache.Tally();
		Require(sample(reference) && cache.FindOrSampleStride(a,ta,b,tb,w,actual,sample),"stride sample failed");
		const auto counts=cache.Tally();
		Require(counts.strideHits-before.strideHits==unsigned(hit) &&
			counts.strideMisses-before.strideMisses==unsigned(!hit),"stride key/epoch did not distinguish the request");
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& x=reference.local[i]; const auto& y=actual.local[i];
			Require(x.valid==y.valid && actual.model[i].valid==reference.model[i].valid &&
				std::memcmp(&x.position,&y.position,sizeof(x.position))==0 &&
				std::memcmp(&x.rotation,&y.rotation,sizeof(x.rotation))==0 &&
				std::memcmp(&x.scale,&y.scale,sizeof(x.scale))==0,"stride output differed from uncached local parts");
		}
		++exact;
	};
	cache.Begin(true,owner,true,true);
	check(walk,walkTime,run,runTime,weight,false);
	check(walk,walkTime,run,runTime,weight,true);
	Require(cache.Tally().strideAuditChecks==1 && !cache.Tally().strideAuditMismatches,"stride hit lacked exact audit");
	cache.Begin(true,owner,true,true);
	check(walk,walkTime,run,runTime,weight,true);
	check(walk,std::nextafter(walkTime,1.f),run,runTime,weight,false);
	check(walk,walkTime,run,std::nextafter(runTime,1.f),weight,false);
	check(walk,walkTime,run,runTime,std::nextafter(weight,1.f),false);
	check(run,walkTime,walk,runTime,weight,false);
	cache.Begin(true,{91,22,9},true,true);
	check(walk,walkTime,run,runTime,weight,false);
	check(walk,walkTime,run,runTime,weight,true,.125f);
	Require(cache.Tally().strideAuditMismatches==1,"inconsistent stride did not fall back to uncached output");
	check(walk,walkTime,run,runTime,weight,false,.125f);
	cache.Begin(true,{91,23,9},true,true);
	check(walk,walkTime,run,runTime,weight,false);
	cache.Begin(true,{92,23,9},true,true);
	check(walk,walkTime,run,runTime,weight,false);
	std::cout<<exact<<" exact stride output and invalidation cases passed\n";
}

int main() {
	const char* paths[]={
		"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip"
	};
	CubeRigClipV2Asset clips[3];
	for (size_t i=0;i<3;++i) Load(clips[i],paths[i]);
	static CubeRigBattlefieldCycleCache cache;
	CheckSinglePlay(cache,clips[0]);
	CheckStrideKeys(cache,clips[1]);
	for (unsigned batch=0;batch<8;++batch) {
		cache.Begin(true);
		for (unsigned i=0;i<384;++i) {
			const auto& clip=clips[(i+batch)%3];
			const float time=static_cast<float>(int(i)-190)/60.0f;
			Require(Compare(cache,clip,time) && Compare(cache,clip,time),"valid asset failed");
		}
		Require(cache.Tally().hits==384 && cache.Tally().misses==384,"lost exact reuse or aliased key");
	}
	cache.Begin(true);
	Require(Compare(cache,clips[0],0.0f),"expected initial start");
	Require(cache.Tally().misses==1 && cache.Tally().hits==0,"new submission reused previous values");
	CubeRigClipV2Asset missing;
	Require(!Compare(cache,missing,0.0f) && !Compare(cache,missing,0.0f),"invalid clip was accepted");
	Require(cache.Tally().misses==3 && cache.Tally().hits==0,"cached a failure");

	const CubeRigBattlefieldCycleCache::Lifetime round{11,28,4};
	std::size_t comparisons=6147;
	unsigned crossFrameHits=0;
	for (unsigned frame=0;frame<32;++frame) {
		cache.Begin(true,round);
		for (unsigned actor=0;actor<234;++actor) {
			const auto i=actor%3;
			const float phase=static_cast<float>((actor+frame)%96)/96.0f;
			const float time=CubeRigClipV2LocomotionPhaseTime(clips[i],phase);
			Require(Compare(cache,clips[i],time),"retained display changed authored samples");
			++comparisons;
		}
		crossFrameHits+=cache.Tally().retainedHits;
	}
	Require(crossFrameHits>1000,"no reuse across actual submissions");

	cache.Begin(true,round);
	Require(Compare(cache,clips[0],0.1f),"seed additional round comparison");
	cache.Begin(true,{11,29,4});
	Require(Compare(cache,clips[0],0.1f) && cache.Tally().misses==1 && !cache.Tally().retainedHits,
		"same world/new round admitted stale content");
	cache.Begin(true,{12,29,4});
	Require(Compare(cache,clips[0],0.1f) && cache.Tally().misses==1 && !cache.Tally().retainedHits,
		"different world admitted stale content");
	CubeRigClipV2Asset replacement;
	Load(replacement,paths[1]);
	clips[0]=std::move(replacement); // Same address, different immutable asset revision.
	cache.Begin(true,{12,29,5});
	Require(Compare(cache,clips[0],0.1f) && cache.Tally().misses==1 && !cache.Tally().retainedHits,
		"binding revision admitted a previous clip at the same address");
	cache.Begin(true);
	Require(Compare(cache,clips[0],0.1f) && cache.Tally().misses==1,"leave battle did not discard retention");
	cache.Begin(true,{12,29,5});
	Require(Compare(cache,clips[0],0.1f) && cache.Tally().misses==1,"reentry reused retired data");
	comparisons+=6;

	struct Work { unsigned clip; float time; };
	std::vector<Work> work;
	for (unsigned f=0;f<120;++f) for (unsigned actor=0;actor<234;++actor) {
		const unsigned role=actor%3;
		const float phase=static_cast<float>((actor+f)%96)/96.0f;
		work.push_back({role,CubeRigClipV2LocomotionPhaseTime(clips[role],phase)});
		// The idle clock advances; not every request will be from a repeating gait.
		work.push_back({(role+1u)%3u,static_cast<float>(f+actor%7u)/60.0f});
	}
	const auto run=[&](bool retain) {
		using Clock=std::chrono::steady_clock;
		cache.Begin(false);
		const auto started=Clock::now();
		unsigned hits=0, retained=0, misses=0;
		float checksum=0;
		for (size_t i=0;i<work.size();++i) {
			if (i%468u==0) cache.Begin(true,retain ? round : CubeRigBattlefieldCycleCache::Lifetime{});
			CubeRigV1Pose pose{};
			Require(cache.Sample(clips[work[i].clip],work[i].time,pose),"benchmark input invalid");
			checksum+=pose.local[CubeRigNodeIndex(CubeRigNodeId::Spine)].rotation.y;
			if (i%468u==467u) { const auto counts=cache.Tally(); hits+=counts.hits; retained+=counts.retainedHits; misses+=counts.misses; }
		}
		const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-started).count();
		std::cout<<(retain?"retain":"frame-only")<<" requests="<<work.size()<<" hits="<<hits<<" retained="<<retained<<" misses="<<misses<<" ms="<<ms<<'\n';
		return checksum;
	};
	for (unsigned i=0;i<3;++i) {
		const auto a=run((i%2u)!=0u),b=run((i%2u)==0u);
		Require(a==b,"timing comparison sampled a different result");
	}
	std::cout<<comparisons<<" exact local-pose comparisons passed; cache bytes="<<sizeof(cache)<<'\n';
}
