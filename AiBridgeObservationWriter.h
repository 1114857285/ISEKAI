#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

// The scene still produces an immutable observation for the original frame.
// Only the consumer-side file append runs here; commands, authority, snapshot
// semantics, and observer freshness remain on their existing paths.
template<class Record>
class AiObservationArchiveWriter {
public:
	using Sink = std::function<bool(const Record&)>;
	struct Stats {
		std::size_t written=0, failed=0, producerWaits=0, peakRecords=0, peakBytes=0;
		double maxAppendMs=0.0;
	};
	~AiObservationArchiveWriter() { Stop(); }

	// Start and Stop are owned by the one engine session thread.
	bool Start(Sink sink) {
		Stop();
		std::lock_guard lock(mMutex);
		mStats={};
		mAccepting=true;
		try {
			mThread=std::thread([this,sink=std::move(sink)] { Drain(sink); });
		} catch (...) {
			mAccepting=false;
			return false;
		}
		return true;
	}

	// Return false without consuming the caller's row when no writer is active.
	// A rare sustained disk stall back-pressures the producer: never reorder,
	// silently skip, or replace a frame with a newer (possibly different) scene.
	bool Push(Record& row) {
		const std::size_t bytes=row.size();
		std::unique_lock lock(mMutex);
		const auto ready=[&] {
			return !mAccepting || mOutstanding==0 ||
				(mOutstanding<MaxRecords && mOutstandingBytes<=MaxBytes && bytes<=MaxBytes-mOutstandingBytes);
		};
		if (!ready()) ++mStats.producerWaits;
		mSpace.wait(lock,ready);
		if (!mAccepting) return false;
		mQueue.push_back(std::move(row));
		++mOutstanding;
		mOutstandingBytes+=bytes;
		mStats.peakRecords=(std::max)(mStats.peakRecords,mOutstanding);
		mStats.peakBytes=(std::max)(mStats.peakBytes,mOutstandingBytes);
		lock.unlock();
		mWork.notify_one();
		return true;
	}

	Stats Stop() {
		{
			std::lock_guard lock(mMutex);
			mAccepting=false;
		}
		mWork.notify_all();
		mSpace.notify_all();
		if (mThread.joinable()) mThread.join();
		std::lock_guard lock(mMutex);
		return std::exchange(mStats,Stats{});
	}

	static constexpr std::size_t MaxRecords=32, MaxBytes=2u*1024u*1024u;

private:
	void Drain(const Sink& sink) {
		for (;;) {
			Record row;
			{
				std::unique_lock lock(mMutex);
				mWork.wait(lock,[&] { return !mQueue.empty() || !mAccepting; });
				if (mQueue.empty()) return;
				row=std::move(mQueue.front());
				mQueue.pop_front();
			}
			const auto begin=std::chrono::steady_clock::now();
			bool written=false;
			try { written=sink(row); } catch (...) {}
			const auto ms=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count();
			{
				std::lock_guard lock(mMutex);
				--mOutstanding;
				mOutstandingBytes-=row.size();
				++(written ? mStats.written : mStats.failed);
				mStats.maxAppendMs=(std::max)(mStats.maxAppendMs,ms);
			}
			mSpace.notify_one();
		}
	}
	std::mutex mMutex;
	std::condition_variable mWork,mSpace;
	std::deque<Record> mQueue;
	std::thread mThread;
	bool mAccepting=false;
	std::size_t mOutstanding=0,mOutstandingBytes=0;
	Stats mStats;
};

using AiBridgeObservationWriter = AiObservationArchiveWriter<std::string>;
