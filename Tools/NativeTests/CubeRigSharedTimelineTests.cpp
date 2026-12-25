#include "../../CubeRigAnimationRuntime.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

using namespace CubeRigAnimation;
namespace {
using Playback=CubeRigClipSampling::Playback;
void Check(bool good,const char* what) { if (!good) { std::cerr<<what<<'\n'; std::exit(1); } }

// Original game sampler, retained only as an independent test oracle.
CubeRigV1LocalNodePose LegacyTrack(const CubeRigClipV2Track& track,float time) {
	const auto& keys=track.keys;
	const auto endpoint=[](const CubeRigClipV2Key& k) {
		CubeRigV1LocalNodePose out{}; out.position=k.position; out.rotation=k.rotation;
		out.scale={1.f,1.f,1.f}; out.valid=true; return out;
	};
	if (time<=keys.front().time || keys.size()==1) return endpoint(keys.front());
	if (time>=keys.back().time) return endpoint(keys.back());
	size_t a=0,b=0;
	if (track.uniformlySampled) {
		const float p=(time-track.firstSampleTime)*track.inverseSampleInterval;
		a=(std::min)(keys.size()-2u,static_cast<size_t>((std::max)(0.f,std::floor(p)))); b=a+1;
	} else {
		const auto next=std::lower_bound(keys.begin()+1,keys.end(),time,
			[](const CubeRigClipV2Key& key,float t){return key.time<t;});
		b=static_cast<size_t>(next-keys.begin()); a=b-1;
	}
	const auto& p=keys[a]; const auto& q=keys[b];
	const float t=CubeRigClamp01((time-p.time)/(std::max)(.000001f,q.time-p.time));
	auto out=endpoint(p);
	out.position={CubeRigLerp(p.position.x,q.position.x,t),CubeRigLerp(p.position.y,q.position.y,t),
		CubeRigLerp(p.position.z,q.position.z,t)};
	out.rotation=CubeRigSlerpShortest(p.rotation,q.rotation,t);
	return out;
}

bool LegacyPose(const CubeRigClipV2Asset& asset,float seconds,bool removeRoot,CubeRigV1Pose& pose,Playback use) {
	const float t=CubeRigClipSampling::Seconds(seconds,asset.duration,asset.looping,use);
	const bool close=asset.canCloseLoop && use==Playback::AuthoredCycle;
	const float weight=close ? CubeRigClipSampling::ClosureWeight(t/asset.duration) : 0.f;
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		const auto i=CubeRigNodeIndex(spec.id);
		const auto& track=asset.tracks[i];
		auto out=LegacyTrack(track,t);
		if (removeRoot && spec.id==CubeRigNodeId::Root) {
			out.position.x=spec.restLocalPosition.x; out.position.z=spec.restLocalPosition.z;
		}
		if (close) CubeRigClipSampling::Apply(track.loopDelta,weight,out.position,out.rotation);
		pose.local[i]=out; pose.model[i]={};
	}
	return true;
}

std::size_t Compare(const CubeRigClipV2Asset& asset) {
	std::vector<float> times{-asset.duration,0.f,asset.duration,std::nextafter(asset.duration,0.f),asset.duration*2.f};
	for (const auto& track:asset.tracks) for (const auto& key:track.keys) {
		times.push_back(key.time); times.push_back(std::nextafter(key.time,0.f));
		times.push_back(std::nextafter(key.time,asset.duration*3.f));
	}
	for (unsigned n=0;n<511;++n) times.push_back((static_cast<float>(n)*.00513f-.9f)*asset.duration);
	std::size_t matched=0;
	for (float time:times) for (auto use:{Playback::Once,Playback::AuthoredCycle}) for (bool remove:{false,true}) {
		CubeRigV1Pose actual{},expected{};
		Check(SampleCubeRigClipV2Pose(asset,time,remove,actual,use) && LegacyPose(asset,time,remove,expected,use),"clip rejected");
		Check(EvaluateCubeRigV1ModelPose(actual) && EvaluateCubeRigV1ModelPose(expected),"FK failed");
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& a=actual.local[i]; const auto& b=expected.local[i];
			Check(a.valid && b.valid && std::memcmp(&a.position,&b.position,sizeof(a.position))==0 &&
				std::memcmp(&a.rotation,&b.rotation,sizeof(a.rotation))==0 && std::memcmp(&a.scale,&b.scale,sizeof(a.scale))==0,
				"changed sampled local transform");
			Check(actual.model[i].valid && std::memcmp(&actual.model[i].matrix,&expected.model[i].matrix,
				sizeof(actual.model[i].matrix))==0,"changed composed model/weapon/socket transform");
			++matched;
		}
	}
	return matched;
}

CubeRigClipV2Asset MixedClip() {
	std::ostringstream fixture;
	fixture<<"CUBERIG_CLIP 2\nclip timing_fixture\nduration 1\nsampleRate 2\nlooping 0\nspace cubeRigLocalQuaternion\n";
	for (const auto& s:kCubeRigV1NodeSpecs) {
		const bool constant=s.id==CubeRigNodeId::WeaponTip;
		fixture<<"node "<<s.name<<"\nkey 0 pos 0 0 0 rot 0 0 0 1\n"
			<<"key "<<(s.id==CubeRigNodeId::Head ? 0.23 : 0.5)<<" pos "<<(constant ? 0 : .01)
			<<" 0 0 rot 0 0 0 "<<(constant ? 1 : -1)<<"\nkey 1 pos "<<(constant ? 0 : .02)
			<<" 0 0 rot 0 0 0 1\nendnode\n";
	}
	fixture<<"endclip\n";
	std::istringstream stream(fixture.str());
	CubeRigClipV2Asset asset;
	Check(ReadCubeRigClipV2(asset,stream),"mixed fixture not accepted");
	Check(asset.commonTimeline<asset.tracks.size() && asset.tracks[CubeRigNodeIndex(CubeRigNodeId::Hips)].sharesAssetTimeline,
		"actual common timeline not recognized");
	Check(!asset.tracks[CubeRigNodeIndex(CubeRigNodeId::Head)].sharesAssetTimeline &&
		!asset.tracks[CubeRigNodeIndex(CubeRigNodeId::WeaponTip)].sharesAssetTimeline &&
		asset.tracks[CubeRigNodeIndex(CubeRigNodeId::WeaponTip)].interpolationRotations.empty(),
		"irregular/constant track wrongly shared");
	return asset;
}
}

int main() {
	std::array<const char*,3> paths{
		"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip"};
	std::array<CubeRigClipV2Asset,4> clips{};
	for (std::size_t i=0;i<paths.size();++i) {
		std::ifstream stream(paths[i]); Check(stream.good() && ReadCubeRigClipV2(clips[i],stream),paths[i]);
	}
	clips.back()=MixedClip();
	std::size_t compared=0;
	for (const auto& clip:clips) compared+=Compare(clip);
	std::cout<<compared<<" local and composed transforms matched bit-for-bit across both playback modes.\n";
	volatile float checksum=0.f;
	const auto bench=[&](bool shared) {
		const auto begin=std::chrono::steady_clock::now();
		CubeRigV1Pose pose{};
		for (unsigned n=0;n<60000;++n) {
			const auto& clip=clips[n%3u];
			const float seconds=static_cast<float>((n*2189u)%6731u)*.00073f;
			if (shared) SampleCubeRigClipV2Pose(clip,seconds,true,pose);
			else LegacyPose(clip,seconds,true,pose,Playback::AuthoredCycle);
			checksum=checksum+pose.local[n%static_cast<unsigned>(CubeRigNodeId::Count)].rotation.w;
		}
		return std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
	};
	for (unsigned n=0;n<3;++n) {
		const bool swap=n%2u!=0;
		const auto a=bench(swap),b=bench(!swap);
		std::cout<<"60000 loaded clip samples: original="<<(swap ? b:a)<<"ms shared="<<(swap ? a:b)<<"ms\n";
	}
	std::cout<<"benchmark checksum="<<checksum<<"; not renderer or battle frame time.\n";
}
