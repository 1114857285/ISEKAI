#include "../../CubeRigDisplayLocalAffine.h"
#include <array>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <vector>

using namespace CubeRigAnimation;
using namespace DirectX;

static void Require(bool condition,const char* message) {
	if (!condition) { std::cerr<<message<<'\n'; std::exit(1); }
}

static void CompareMatrix(const XMFLOAT4X4& expected,const XMFLOAT4X4& actual,const char* context) {
	for (size_t row=0;row<4;++row) for (size_t col=0;col<4;++col) {
		const float a=expected.m[row][col],b=actual.m[row][col];
		// Numeric zero is identical regardless of its sign; all nonzero finite
		// values must agree exactly, not just within a tolerance.
		if (a==b || (std::isnan(a) && std::isnan(b))) continue;
		std::cerr<<context<<" row="<<row<<" col="<<col<<" reference="<<a<<" affine="<<b<<'\n';
		std::exit(1);
	}
}

static void CompareLocal(const CubeRigV1LocalNodePose& local) {
	XMFLOAT4X4 a,b;
	XMStoreFloat4x4(&a,CubeRigLocalPoseMatrix(local));
	XMStoreFloat4x4(&b,CubeRigDisplayLocalAffine(local));
	CompareMatrix(a,b,"local");
}

static size_t CompareHierarchy(const CubeRigV1Pose& pose,bool valid=true) {
	auto expected=pose,actual=pose;
	Require(EvaluateCubeRigV1ModelPose(expected)==valid,"unexpected reference validity");
	Require(EvaluateCubeRigV1DisplayModelPose(actual)==valid,"display pose validity changed");
	size_t matrices=0;
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		const auto i=CubeRigNodeIndex(spec.id);
		Require(expected.model[i].valid==actual.model[i].valid,"node validity changed");
		if (!actual.model[i].valid) continue;
		CompareLocal(pose.local[i]);
		CompareMatrix(expected.model[i].matrix,actual.model[i].matrix,"model");
		matrices+=2;
	}
	return matrices;
}

template<bool Affine>
static std::pair<double,double> Benchmark(const std::vector<CubeRigV1Pose>& poses) {
	const auto begin=std::chrono::steady_clock::now();
	double checksum=0.0;
	for (size_t batch=0;batch<512;++batch) for (size_t i=0;i<poses.size();++i) {
		auto sample=poses[i];
		const bool valid=Affine ? EvaluateCubeRigV1DisplayModelPose(sample) : EvaluateCubeRigV1ModelPose(sample);
		const auto& row=sample.model[(batch+i)%std::size(sample.model)].matrix;
		checksum+=valid ? row._41+row._22 : 0.f;
	}
	const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
	return { ms,checksum };
}

int main() {
	const char* paths[]={
		"Res/Gameplay/CubeRig/Clips/archer/standing_idle_01.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_walk_forward.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_run_forward.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/archer/standing_draw_arrow.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/sword_shield/sword_and_shield_block_idle.cuberigclip",
		"Res/Gameplay/CubeRig/Clips/great_sword/great_sword_attack.cuberigclip"
	};
	size_t matrices=0;
	std::vector<CubeRigV1Pose> work;
	for (const char* path:paths) {
		CubeRigClipV2Asset clip;
		std::ifstream stream(path);
		Require(stream.good() && ReadCubeRigClipV2(clip,stream),path);
		for (const auto mode:{CubeRigClipSampling::Playback::Once,CubeRigClipSampling::Playback::AuthoredCycle}) {
			for (int step=-64;step<=1088;++step) {
				const float seconds=clip.duration*static_cast<float>(step)/1024.f;
				CubeRigV1Pose sample;
				Require(SampleCubeRigClipV2Pose(clip,seconds,true,sample,mode),path);
				matrices+=CompareHierarchy(sample);
				if (mode==CubeRigClipSampling::Playback::Once && step>=0 && step%128==0) work.push_back(sample);
			}
		}
	}

	CubeRigV1Pose synthetic=work.front();
	for (const auto& spec:kCubeRigV1NodeSpecs) {
		const auto i=CubeRigNodeIndex(spec.id);
		const auto f=static_cast<float>(i);
		auto& node=synthetic.local[i];
		node.position={-0.f,0.25f*f,-0.1f*f};
		node.scale={ f*0.02f-0.6f,0.9f,-1.15f };
		XMStoreFloat4(&node.rotation,XMQuaternionRotationRollPitchYaw(f*0.19f,f*0.08f,f*0.21f));
	}
	matrices+=CompareHierarchy(synthetic);
	const auto root=CubeRigNodeIndex(kCubeRigV1NodeSpecs[0].id);
	synthetic.local[root].valid=false;
	matrices+=CompareHierarchy(synthetic,false);
	const float inf=(std::numeric_limits<float>::infinity)(),nan=(std::numeric_limits<float>::quiet_NaN)();
	for (const auto value:{-1000001.f,-1000000.f,1000000.f,1000001.f,inf,-inf,nan}) {
		CubeRigV1LocalNodePose node;
		node.position.x=value;
		CompareLocal(node);
		node.position.x=1.f;
		node.scale.z=value;
		CompareLocal(node);
		matrices+=2;
	}
	std::cout<<matrices<<" local/model matrices equal across six shipped clips and malformed inputs\n";
	for (size_t order=0;order<6;++order) {
		std::pair<double,double> legacy,affine;
		if (order%2==0) { legacy=Benchmark<false>(work); affine=Benchmark<true>(work); }
		else { affine=Benchmark<true>(work); legacy=Benchmark<false>(work); }
		Require(legacy.second==affine.second,"benchmark output changed");
		std::cout<<work.size()*512<<" poses: legacy="<<legacy.first<<" ms affine="<<affine.first<<" ms\n";
	}
}
