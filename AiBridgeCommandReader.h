#pragma once

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// One local JSONL read at a time. Only immutable rows cross the boundary;
// parsing, authorization, lifecycle and application stay on the game thread.
class AiBridgeCommandReader {
public:
	using Rows=std::vector<std::string>;
	using Source=std::function<Rows()>;
	struct Stats { std::size_t polls=0, failures=0, undeliveredRows=0; double maxReadMs=0; };
	~AiBridgeCommandReader() { Stop(); }

	// Only the session owner calls Start/Poll/Stop/Active.
	bool Start(Source source) {
		Stop();
		mStopping=false;
		try { mThread=std::thread([this,source=std::move(source)] { Run(source); }); }
		catch (...) { mStopping=true; return false; }
		return true;
	}
	bool Active() const noexcept { return mThread.joinable(); }

	Rows Poll() {
		Rows rows;
		std::unique_lock lock(mMutex,std::try_to_lock);
		if (!lock.owns_lock() || mStopping || mRequested) return rows;
		rows.swap(mReady);
		mRequested=true;
		lock.unlock();
		mWake.notify_one();
		return rows;
	}

	Stats Stop() {
		{
			std::lock_guard lock(mMutex);
			mStopping=true;
		}
		mWake.notify_one();
		if (mThread.joinable()) mThread.join();
		mStats.undeliveredRows+=mReady.size();
		mReady.clear();
		mRequested=false;
		return std::exchange(mStats,Stats{});
	}

private:
	void Run(const Source& source) {
		for (;;) {
			{
				std::unique_lock lock(mMutex);
				mWake.wait(lock,[&] { return mStopping || mRequested; });
				if (mStopping) return;
			}
			const auto start=std::chrono::steady_clock::now();
			Rows rows;
			bool failed=false;
			try { rows=source(); } catch (...) { failed=true; }
			const auto elapsed=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count();
			{
				std::lock_guard lock(mMutex);
				++mStats.polls;
				if (failed) ++mStats.failures;
				mStats.maxReadMs=(std::max)(mStats.maxReadMs,elapsed);
				mReady.swap(rows);
				mRequested=false;
			}
		}
	}

	std::mutex mMutex;
	std::condition_variable mWake;
	std::thread mThread;
	Rows mReady;
	Stats mStats;
	bool mRequested=false, mStopping=true;
};
