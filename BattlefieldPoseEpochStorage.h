#pragma once

#include <array>
#include <cstdint>
#include <cstddef>
#include <type_traits>
#include <unordered_map>
#include <vector>

// Render-thread scratch only. Keep small lookup metadata separate from the
// large poses, and recycle value storage when the caller advances its sample
// window. A pose is never looked up across a window or returned on failure.
template<class Pose,std::size_t PrimaryCount=512>
class BattlefieldPoseEpochStorage {
	static_assert(PrimaryCount && (PrimaryCount&(PrimaryCount-1))==0 && PrimaryCount<=65536);
	static_assert(std::is_trivially_copyable_v<Pose>);
	static constexpr auto SlotCount=2*PrimaryCount;
	struct Slot { std::uint64_t key=0; std::uint32_t stamp=0,index=0; };
public:
	void Clear() {
		used_=0;
		overflow_.clear();
		if (++stamp_==0u) { slots_={}; stamp_=1u; }
	}

	// Pointer is for immediate consumption on the render thread, valid only
	// until the next call that populates/clears this cache.
	template<class Sample>
	const Pose* FindOrSample(std::uint64_t key,Sample&& sample) {
		auto slot=FirstSlot(key);
		while (slots_[slot].stamp==stamp_) {
			if (slots_[slot].key==key) return &poses_[slots_[slot].index];
			slot=(slot+1u)&(SlotCount-1u);
		}
		const bool spill=used_==PrimaryCount;
		if (spill) {
			const auto found=overflow_.find(key);
			if (found!=overflow_.end()) return &found->second;
		}
		Pose pose{};
		if (!sample(pose)) return nullptr;
		if (spill) return &overflow_.emplace(key,pose).first->second;
		if (poses_.empty()) poses_.reserve(PrimaryCount);
		if (used_==poses_.size()) poses_.push_back(pose);
		else poses_[used_]=pose;
		slots_[slot]={key,stamp_,used_};
		return &poses_[used_++];
	}

	std::size_t ActiveCount() const { return used_+overflow_.size(); }
	std::size_t OverflowCount() const { return overflow_.size(); }
	std::size_t RetainedCount() const { return poses_.size(); }

private:
	static std::size_t FirstSlot(std::uint64_t key) {
		key^=key>>33u;
		key*=0xff51afd7ed558ccdull;
		key^=key>>33u;
		return static_cast<std::size_t>(key)&(SlotCount-1u);
	}

	std::array<Slot,SlotCount> slots_{};
	std::vector<Pose> poses_;
	std::unordered_map<std::uint64_t,Pose> overflow_;
	std::uint32_t stamp_=1,used_=0;
};
