#include "../../CloudbreakOnsetAccounting.h"
#include <cstdio>
#include <cstdlib>

using namespace CloudbreakOnsetAccounting;

static void Check(bool good,const char* label) {
	if (!good) { std::fprintf(stderr,"%s\n",label); std::exit(1); }
}

static void CheckReference() {
	static_assert(ReferenceFingerprint==0x38c8688cu);
	volatile std::uint32_t input=ReferenceSeed;
	Check(RunReference(input,ReferenceIterations)==ReferenceFingerprint,"runtime checksum changed");
	Check(RunReference(input,ReferenceIterations-1)!=ReferenceFingerprint,"short kernel falsely identified");
	const ReferenceMeasurement sample{105,110,40,60,1,42,55,ReferenceFingerprint,true};
	Check(sample.Valid(100,115) && sample.HasCycles(),"valid bracket lost");
	Check(!sample.Valid(106,115) && !sample.Valid(100,109),"out-of-frame reference accepted");
	auto invalid=sample; invalid.fingerprint^=1u;
	Check(!invalid.Valid(100,115),"different work accepted");
	invalid=sample; invalid.end=invalid.begin;
	Check(!invalid.Valid(100,115),"clock produced no usable interval");
	invalid=sample; invalid.cyclesAfter=20;
	Check(invalid.Valid(100,115) && !invalid.HasCycles(),"counter regression invalidated usable elapsed interval");
	invalid=sample; invalid.thread=0;
	Check(!invalid.Valid(100,115),"missing thread identity accepted");
}

static void CheckPrepareSubdivision() {
	const auto stamp=[](std::int64_t qpc) -> Stamp {
		return {qpc,static_cast<std::uint64_t>(qpc/3),static_cast<std::uint64_t>(qpc/6),
			static_cast<std::uint64_t>(qpc*1337),true};
	};
	Frame frame{};
	frame.boundary[PrepareStageIndex]=stamp(100);
	frame.boundary[PrepareStageIndex+1]=stamp(1000);
	constexpr std::int64_t boundaries[]{106,112,112,130,155,922,980};
	static_assert(sizeof(boundaries)/sizeof(boundaries[0])==PrepareStageCount-1);
	for (std::size_t i=1;i<PrepareStageCount;++i)
		frame.StartPrepareStage(static_cast<PrepareStage>(i),stamp(boundaries[i-1]));
	frame.StartPrepareStage(PrepareStage::Roaming,stamp(99));
	frame.StartPrepareStage(PrepareStage::Count,stamp(1100));
	Check(frame.PrepareComplete() && !frame.PrepareSpan(PrepareStageCount).hasWall,"complete prepare sequence/bounds");
	const auto parent=Between(frame.boundary[PrepareStageIndex],frame.boundary[PrepareStageIndex+1]);
	Span sum{};
	for (std::size_t i=0;i<PrepareStageCount;++i) {
		const auto piece=frame.PrepareSpan(i);
		Check(piece.hasWall && piece.hasThread,"missing prepare delta");
		sum.wall+=piece.wall;
		sum.user100ns+=piece.user100ns;
		sum.kernel100ns+=piece.kernel100ns;
		sum.cycles+=piece.cycles;
	}
	Check(sum.wall==parent.wall && sum.user100ns==parent.user100ns && sum.kernel100ns==parent.kernel100ns &&
		sum.cycles==parent.cycles,"prepare spans do not tile parent exactly");
	const auto backbuffer=static_cast<std::size_t>(PrepareStage::BackbufferAndGpuClock);
	const auto bridge=static_cast<std::size_t>(PrepareStage::BridgeCommands);
	Check(frame.PrepareSpan(backbuffer).hasWall && frame.PrepareSpan(backbuffer).wall==0,"zero interval is valid");
	Check(frame.PrepareSpan(bridge-1).wall==767 && frame.PrepareSpan(bridge).wall==58,"slow interval placed on wrong call");
	auto missing=frame;
	missing.StartPrepareStage(PrepareStage::BridgeCommands,{});
	Check(!missing.PrepareComplete() && !missing.PrepareSpan(bridge-1).hasWall && !missing.PrepareSpan(bridge).hasWall,
		"missing sample was spliced across adjacent calls");
	auto reordered=frame;
	reordered.StartPrepareStage(PrepareStage::BridgeCommands,stamp(1001));
	Check(!reordered.PrepareComplete() && !reordered.PrepareSpan(bridge).hasWall,"stamp outside prepare was accepted");
	auto withoutThread=stamp(922);
	withoutThread.hasThread=false;
	frame.StartPrepareStage(PrepareStage::BridgeCommands,withoutThread);
	Check(frame.PrepareComplete() && !frame.PrepareSpan(bridge).hasThread && !frame.PrepareSpan(bridge-1).hasThread,
		"lost OS counters should not erase wall time or be counted as no work");
}

int main() {
	CheckReference();
	CheckPrepareSubdivision();
	const Stamp a{100,32,72,87,true},b{140,53,81,233,true};
	const auto ok=Between(a,b);
	Check(ok.hasWall && ok.hasThread && ok.wall==40 && ok.user100ns==21 && ok.kernel100ns==9 && ok.cycles==146,"counter affinities");
	Check(!Between(b,a).hasWall && !Between({},b).hasWall,"reordered or missing wall");
	Check(Between(a,{140,31,81,233,true}).hasWall && !Between(a,{140,31,81,233,true}).hasThread,"OS regression hidden");
	Check(!Between(a,{140,53,81,233,false}).hasThread,"missing OS sample");
	Frame frame{};
	for (std::size_t i=0;i<frame.boundary.size();++i) frame.boundary[i]={static_cast<std::int64_t>(i)+1,0,0,0,true};
	Check(frame.Complete(),"valid sequence");
	frame.boundary[3]={};
	Check(!frame.Complete(),"incomplete sequence falsely passed");
	History history;
	Check(history.Observe(3,1,239,100,120,20).kind==Mark::None,"ordinary work not sampled");
	const auto baseline=history.Observe(3,1,240,134,155,21);
	Check(baseline.kind==Mark::Baseline && baseline.priorFrame==239 && baseline.outsideTicks==14,"baseline/gap binding");
	const auto start=history.Observe(3,1,241,165,245,80);
	Check(start.kind==Mark::FirstSlow && start.priorFrame==240 && start.priorWallMs==21 && start.outsideTicks==10,"onset not located");
	Check(history.Observe(3,1,242,255,650,395).kind==Mark::None,"follow-on work mislabelled");
	Check(history.Observe(3,1,244,660,770,110).kind==Mark::SlowWithoutPrior,"gap was spliced");
	Check(history.Observe(3,2,245,780,890,110).kind==Mark::SlowWithoutPrior,"round crossed");
	Check(history.Observe(4,2,246,900,1010,110).kind==Mark::SlowWithoutPrior,"visit crossed");
	Check(history.Observe(0,2,247,1100,1210,110).kind==Mark::None,"unowned accepted");
	Check(history.Observe(4,2,247,1120,1230,110).kind==Mark::SlowWithoutPrior,"unowned data survived");
	std::puts("Cloudbreak onset accounting: fixed work, exact prepare subdivision, missing data and ownership passed.");
}
