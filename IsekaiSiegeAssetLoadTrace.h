#pragma once

#include <chrono>
#include <cstdint>
#include <cstdio>

// Thread-local because the caller traces a single render-thread admission
// item; unrelated shader/IO workers and ordinary draws are never tagged.
namespace IsekaiSiegeAssetLoadTrace {
using Clock=std::chrono::steady_clock;
struct Item {
	const char* path{};
	std::uint64_t round{},frame{};
	Clock::time_point start{};
};
inline thread_local const Item* active=nullptr;

inline void Mark(const char* stage,int detail=-1) {
	if (!active) return;
	const auto ms=std::chrono::duration<double,std::milli>(Clock::now()-active->start).count();
	std::printf("[SiegeAssetStage] round=%llu frame=%llu item=%s stage=%s detail=%d elapsedMs=%.3f\n",
		static_cast<unsigned long long>(active->round),static_cast<unsigned long long>(active->frame),
		active->path,stage,detail,ms);
	std::fflush(stdout); // retain the actual last stage if the live guard stops the process
}

class Scope {
	Item mItem;
	const Item* mPrevious{};
	bool mEnabled{};
public:
	Scope(bool enabled,std::uint64_t round,std::uint64_t frame,const char* path)
		:mItem{path,round,frame,enabled?Clock::now():Clock::time_point{}},mPrevious(active),mEnabled(enabled) {
		if (mEnabled) { active=&mItem;Mark("item_enter"); }
	}
	~Scope() {
		if (mEnabled) { Mark("item_exit");active=mPrevious; }
	}
	Scope(const Scope&)=delete;
	Scope& operator=(const Scope&)=delete;
};
}
