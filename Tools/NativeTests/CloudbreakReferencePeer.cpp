#include "../../CloudbreakFixedReferenceWin32.h"

#include <chrono>
#include <cstdio>
#include <cwchar>
#include <thread>

int wmain(int argc,wchar_t** argv) {
	using namespace CloudbreakOnsetAccounting;
	using Clock=std::chrono::steady_clock;
	constexpr auto period=std::chrono::milliseconds(40);
	wchar_t* endArg=nullptr;
	const unsigned long seconds=argc==3 ? std::wcstoul(argv[1],&endArg,10) : 0ul;
	if (!endArg || endArg==argv[1] || *endArg || seconds<2ul || seconds>300ul || !*argv[2]) {
		std::fputs("Usage: CloudbreakReferencePeer <seconds from 2 to 300> <session stop marker>\n",stderr);
		return 2;
	}
	LARGE_INTEGER frequency{},start{};
	if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0 || !QueryPerformanceCounter(&start)) return 3;
	std::printf("[CloudbreakPeerStart] pid=%lu thread=%lu qpcHz=%lld periodMs=%lld iterations=%u checksum=%08x startQpc=%lld\n",
		GetCurrentProcessId(),GetCurrentThreadId(),static_cast<long long>(frequency.QuadPart),
		static_cast<long long>(period.count()),ReferenceIterations,ReferenceFingerprint,static_cast<long long>(start.QuadPart));
	std::fflush(stdout);
	auto next=Clock::now();
	const auto deadline=next+std::chrono::seconds(seconds);
	unsigned seq=0;
	bool invalid=false,stopped=false;
	while (next<deadline) {
		std::this_thread::sleep_until(next);
		if (Clock::now()>=deadline) break;
		// Outside the bracket and at most once per second. Never poll the game.
		if (seq%25u==0u && GetFileAttributesW(argv[2])!=INVALID_FILE_ATTRIBUTES) {
			stopped=true;
			break;
		}
		const auto sample=MeasureCloudbreakFixedReference();
		const bool valid=sample.Valid(start.QuadPart,sample.end);
		const bool cycles=valid && sample.HasCycles();
		invalid|=!valid;
		std::printf("[CloudbreakPeerReference] seq=%u beginQpc=%lld endQpc=%lld valid=%u cycleValid=%u cycles=%llu coreBegin=%u coreEnd=%u thread=%u checksum=%08x\n",
			++seq,static_cast<long long>(sample.begin),static_cast<long long>(sample.end),valid?1u:0u,cycles?1u:0u,
			static_cast<unsigned long long>(cycles ? sample.cyclesAfter-sample.cyclesBefore : 0),
			sample.coreBefore,sample.coreAfter,sample.thread,sample.fingerprint);
		if (seq%25u==0u) std::fflush(stdout);
		next+=period;
		const auto now=Clock::now();
		if (next<=now) next=now+period; // Do not catch up in bursts after a stall.
	}
	LARGE_INTEGER finish{};
	if (!QueryPerformanceCounter(&finish)) return 3;
	std::printf("[CloudbreakPeerEnd] count=%u stopped=%u invalid=%u endQpc=%lld\n",
		seq,stopped?1u:0u,invalid?1u:0u,static_cast<long long>(finish.QuadPart));
	return invalid || !seq ? 4 : 0;
}
