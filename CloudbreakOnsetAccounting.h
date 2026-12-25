#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Developer-only CPU observation. Windows reports execution time and raw
// thread cycles separately. Do not convert cycles to elapsed milliseconds.
namespace CloudbreakOnsetAccounting {
struct Stamp {
	std::int64_t qpc=0;
	std::uint64_t user100ns=0,kernel100ns=0,cycles=0;
	bool hasThread=false;
};

struct Span {
	std::int64_t wall=0;
	std::uint64_t user100ns=0,kernel100ns=0,cycles=0;
	bool hasWall=false,hasThread=false;
};

inline Span Between(const Stamp& first,const Stamp& last) {
	Span out{};
	if (first.qpc<=0 || last.qpc<first.qpc) return out;
	out.wall=last.qpc-first.qpc;
	out.hasWall=true;
	if (first.hasThread && last.hasThread && last.user100ns>=first.user100ns &&
		last.kernel100ns>=first.kernel100ns && last.cycles>=first.cycles) {
		out.user100ns=last.user100ns-first.user100ns;
		out.kernel100ns=last.kernel100ns-first.kernel100ns;
		out.cycles=last.cycles-first.cycles;
		out.hasThread=true;
	}
	return out;
}

constexpr std::size_t StageCount=8;
constexpr std::size_t PrepareStageIndex=1;
enum class PrepareStage : std::size_t {
	Roaming,
	CommandListReset,
	BackbufferAndGpuClock,
	TerrainAndBrush,
	RenderResources,
	SceneAndEditorRequests,
	BridgeCommands,
	BeforeEcs,
	Count
};
constexpr auto PrepareStageCount=static_cast<std::size_t>(PrepareStage::Count);

// An asset-, scene- and allocator-independent dependency chain. Results are
// compared as unsigned bits. Neither its duration nor its counters drive play.
constexpr unsigned ReferenceIterations=8192;
constexpr std::uint32_t ReferenceSeed=0x8d4055e9u;
constexpr std::uint32_t RunReference(std::uint32_t x,unsigned iterations) {
	for (unsigned i=0;i<iterations;++i) {
		x=((x^(x>>15u))*0x85ebca6bu)+0x9e3779b9u;
		x=(x<<7u)|(x>>25u);
	}
	return x;
}
constexpr auto ReferenceFingerprint=RunReference(ReferenceSeed,ReferenceIterations);
enum class ReferencePoint : std::size_t { BeforeSimulation,AfterSimulation,BeforeCharacter,AfterCharacter,Count };
constexpr auto ReferencePointCount=static_cast<std::size_t>(ReferencePoint::Count);
struct ReferenceMeasurement {
	std::int64_t begin=0,end=0;
	std::uint64_t cyclesBefore=0,cyclesAfter=0;
	std::uint32_t coreBefore=0,coreAfter=0,thread=0,fingerprint=0;
	bool hasCycleCounters=false;
	bool Valid(std::int64_t frameBegin,std::int64_t frameEnd) const {
		return thread!=0 && frameBegin>0 && begin>=frameBegin && end>begin && end<=frameEnd &&
			fingerprint==ReferenceFingerprint;
	}
	bool HasCycles() const { return hasCycleCounters && cyclesAfter>=cyclesBefore; }
};

struct Frame {
	std::array<Stamp,StageCount+1> boundary{};
	// Interior boundaries only: the two ends are the exact outer stamps.
	std::array<Stamp,PrepareStageCount-1> prepareInterior{};
	std::array<ReferenceMeasurement,ReferencePointCount> references{};

	void StartPrepareStage(PrepareStage stage,const Stamp& stamp) {
		const auto index=static_cast<std::size_t>(stage);
		if (index>0 && index<PrepareStageCount) prepareInterior[index-1]=stamp;
	}
	Span PrepareSpan(std::size_t index) const {
		if (index>=PrepareStageCount) return {};
		const auto& first=index==0 ? boundary[PrepareStageIndex] : prepareInterior[index-1];
		const auto& last=index+1==PrepareStageCount ? boundary[PrepareStageIndex+1] : prepareInterior[index];
		return Between(first,last);
	}
	bool PrepareComplete() const {
		for (std::size_t i=0;i<PrepareStageCount;++i) {
			if (!PrepareSpan(i).hasWall) return false;
		}
		return true;
	}
	bool Complete() const {
		for (std::size_t i=0;i<StageCount;++i) {
			if (!Between(boundary[i],boundary[i+1]).hasWall) return false;
		}
		return true;
	}
};

enum class Mark { None, Baseline, FirstSlow, SlowWithoutPrior };
struct Decision {
	Mark kind=Mark::None;
	std::uint64_t priorFrame=0;
	double priorWallMs=0.0;
	std::int64_t outsideTicks=-1;
};

class History {
public:
	Decision Observe(std::uint64_t visit,std::uint64_t round,std::uint64_t frame,
		std::int64_t start,std::int64_t end,double wallMs) {
		if (!visit || !round || !frame || start<=0 || end<=start || !(wallMs>0.0)) {
			*this={};
			return {};
		}
		const bool contiguous=visit_==visit && round_==round && frame_==frame-1 && start>=end_;
		Decision out{};
		if (contiguous) {
			out.priorFrame=frame_;
			out.priorWallMs=wallMs_;
			out.outsideTicks=start-end_;
		}
		if (wallMs>=SlowThresholdMs) {
			if (!contiguous) out.kind=Mark::SlowWithoutPrior;
			else if (wallMs_<SlowThresholdMs) out.kind=Mark::FirstSlow;
		}
		else if (frame%240u==0u) out.kind=Mark::Baseline;
		visit_=visit; round_=round; frame_=frame;
		end_=end; wallMs_=wallMs;
		return out;
	}
	static constexpr double SlowThresholdMs=80.0;
private:
	std::uint64_t visit_=0,round_=0,frame_=0;
	std::int64_t end_=0;
	double wallMs_=0.0;
};
}
