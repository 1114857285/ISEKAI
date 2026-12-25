#pragma once

#include "CubeRigAnimationRuntime.h"
#include <memory>
#include <new>

namespace CubeRigAnimation {

// Exact display-only clip samples. The game may retain entries across
// submissions only while its immutable clip owner, binding and round agree.
// A hash collision is only a cache miss; it cannot select another asset or time.
class CubeRigBattlefieldCycleCache {
	using LocalPose = std::array<CubeRigV1LocalNodePose,static_cast<size_t>(CubeRigNodeId::Count)>;
	struct Entry {
		const CubeRigClipV2Asset* asset=nullptr;
		std::uint32_t time=0,epoch=0,submission=0;
		LocalPose locals;
	};
	struct StrideKey {
		const CubeRigClipV2Asset* walk=nullptr;
		const CubeRigClipV2Asset* run=nullptr;
		std::uint32_t walkTime=0,runTime=0,weight=0;
		bool operator==(const StrideKey& rhs) const {
			return walk==rhs.walk && run==rhs.run && walkTime==rhs.walkTime &&
				runTime==rhs.runTime && weight==rhs.weight;
		}
	};
	struct StrideEntry {
		StrideKey key;
		std::uint32_t epoch=0;
		LocalPose locals;
	};
	static constexpr size_t kCount=2048;
	// Isolate single-play poses from locomotion; attack traffic must not evict
	// the gait cache or alias a wrapped loop at the same clip and raw time.
	static constexpr size_t kOnceCount=1024;
	static constexpr size_t kStrideCount=1024;
	using StrideTable = std::array<StrideEntry,kStrideCount>;
public:
	struct Lifetime {
		std::uint64_t world=0,round=0,clipBindings=0;
		bool Stable() const { return world!=0 && round!=0; }
		bool operator==(const Lifetime& rhs) const {
			return world==rhs.world && round==rhs.round && clipBindings==rhs.clipBindings;
		}
	};
	struct Counts {
		unsigned hits=0,misses=0,retainedHits=0;
		unsigned onceHits=0,onceMisses=0,onceRetainedHits=0;
		unsigned strideHits=0,strideMisses=0,strideAuditChecks=0,strideAuditMismatches=0;
	};
	void Begin(bool trace) { Begin(trace,Lifetime{}); }
	void Begin(bool trace,Lifetime owner,bool reuseStride=false,bool auditStride=false) {
		tally_={};
		trace_=trace;
		auditStride_=auditStride;
		if (!reuseStride) strides_.reset();
		else if (!strides_) strides_.reset(new (std::nothrow) StrideTable{});
		const bool serialWrapped=++submission_==0u;
		if (serialWrapped) submission_=1;
		if (!owner.Stable() || !(owner==owner_) || serialWrapped) {
			if (++epoch_==0u) {
				for (auto& entry:entries_) entry.epoch=0;
				for (auto& entry:onceEntries_) entry.epoch=0;
				if (strides_) for (auto& entry:*strides_) entry.epoch=0;
				epoch_=1;
			}
		}
		owner_=owner;
	}

	bool Sample(const CubeRigClipV2Asset& asset,float seconds,CubeRigV1Pose& out,
		CubeRigClipSampling::Playback playback=CubeRigClipSampling::Playback::AuthoredCycle) {
		const auto bits=FloatBits(seconds);
		const auto h=Hash((reinterpret_cast<std::uintptr_t>(&asset)>>4u)^bits);
		const bool once=playback==CubeRigClipSampling::Playback::Once;
		auto& entry=once ? onceEntries_[h&(kOnceCount-1u)] : entries_[h&(kCount-1u)];
		if (entry.epoch==epoch_ && entry.asset==&asset && entry.time==bits) {
			if (trace_) {
				++(once ? tally_.onceHits : tally_.hits);
				if (entry.submission!=submission_) ++(once ? tally_.onceRetainedHits : tally_.retainedHits);
			}
			entry.submission=submission_;
			RestoreLocals(entry.locals,out);
			return true;
		}
		if (trace_) ++(once ? tally_.onceMisses : tally_.misses);
		if (!SampleCubeRigClipV2Pose(asset,seconds,true,out,playback)) return false;
		StoreLocals(out,entry.locals);
		entry.asset=&asset;
		entry.time=bits;
		entry.epoch=epoch_;
		entry.submission=submission_;
		return true;
	}

	// Cache the authored walk/run blend before per-actor direction mixing. Both
	// sample instants and the original weight identify the exact local result.
	template<class Sample>
	bool FindOrSampleStride(const CubeRigClipV2Asset& walk,float walkTime,
		const CubeRigClipV2Asset& run,float runTime,float weight,CubeRigV1Pose& out,Sample sample) {
		if (!strides_) return sample(out);
		const StrideKey key{&walk,&run,FloatBits(walkTime),FloatBits(runTime),FloatBits(weight)};
		const auto clips=(reinterpret_cast<std::uint64_t>(&walk)>>4u)^
			(reinterpret_cast<std::uint64_t>(&run)<<13u);
		const auto times=(static_cast<std::uint64_t>(key.walkTime)<<32u)|key.runTime;
		const auto hash=Hash(Hash(clips)^Hash(times+0x9e3779b97f4a7c15ull)^key.weight);
		auto& entry=(*strides_)[hash&(kStrideCount-1u)];
		if (entry.epoch==epoch_ && entry.key==key) {
			if (trace_) ++tally_.strideHits;
			if (auditStride_) {
				++tally_.strideAuditChecks;
				CubeRigV1Pose reference{};
				const bool valid=sample(reference,true);
				if (!valid || !SameLocals(reference,entry.locals)) {
					++tally_.strideAuditMismatches;
					entry.epoch=0;
					out=reference;
					return valid;
				}
			}
			RestoreLocals(entry.locals,out);
			return true;
		}
		if (trace_) ++tally_.strideMisses;
		if (!sample(out)) return false;
		StoreLocals(out,entry.locals);
		entry.key=key;
		entry.epoch=epoch_;
		return true;
	}

	Counts Tally() const { return tally_; }
private:
	static std::uint32_t FloatBits(float value) {
		std::uint32_t bits;
		std::memcpy(&bits,&value,sizeof(bits));
		return bits;
	}
	static std::uint64_t Hash(std::uint64_t value) {
		value=(value^(value>>30u))*0xbf58476d1ce4e5b9ull;
		value=(value^(value>>27u))*0x94d049bb133111ebull;
		return value^(value>>31u);
	}
	static void RestoreLocals(const LocalPose& locals,CubeRigV1Pose& output) {
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			output.local[i]=locals[i];
			output.model[i]={};
		}
	}
	static void StoreLocals(const CubeRigV1Pose& source,LocalPose& locals) {
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			locals[i]=source.local[i];
		}
	}
	static bool SameLocals(const CubeRigV1Pose& reference,const LocalPose& locals) {
		for (const auto& spec:kCubeRigV1NodeSpecs) {
			const auto i=CubeRigNodeIndex(spec.id);
			const auto& a=reference.local[i];
			const auto& b=locals[i];
			if (a.valid!=b.valid || std::memcmp(&a.position,&b.position,sizeof(a.position))!=0 ||
				std::memcmp(&a.rotation,&b.rotation,sizeof(a.rotation))!=0 ||
				std::memcmp(&a.scale,&b.scale,sizeof(a.scale))!=0) return false;
		}
		return true;
	}
	std::array<Entry,kCount> entries_{};
	std::array<Entry,kOnceCount> onceEntries_{};
	std::unique_ptr<StrideTable> strides_;
	Lifetime owner_{};
	std::uint32_t epoch_=1,submission_=0;
	bool trace_=false,auditStride_=false;
	Counts tally_{};
};

}
