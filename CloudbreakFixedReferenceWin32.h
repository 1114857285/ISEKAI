#pragma once

#include "CloudbreakOnsetAccounting.h"
#include <Windows.h>

namespace CloudbreakOnsetAccounting {
// Same bracket for the game thread and the independent, low-duty sampler.
inline ReferenceMeasurement MeasureCloudbreakFixedReference() {
	ReferenceMeasurement sample{};
	const auto thread=GetCurrentThread();
	LARGE_INTEGER begin{},end{};
	PROCESSOR_NUMBER first{},last{};
	ULONG64 cyclesBefore=0,cyclesAfter=0;
	GetCurrentProcessorNumberEx(&first);
	const bool haveBefore=QueryThreadCycleTime(thread,&cyclesBefore)!=FALSE;
	// A volatile runtime seed and observable result keep the work in the bracket.
	volatile std::uint32_t seed=ReferenceSeed;
	QueryPerformanceCounter(&begin);
	volatile std::uint32_t result=RunReference(seed,ReferenceIterations);
	QueryPerformanceCounter(&end);
	const bool haveAfter=QueryThreadCycleTime(thread,&cyclesAfter)!=FALSE;
	GetCurrentProcessorNumberEx(&last);
	sample.begin=begin.QuadPart;
	sample.end=end.QuadPart;
	sample.cyclesBefore=cyclesBefore;
	sample.cyclesAfter=cyclesAfter;
	sample.coreBefore=(static_cast<std::uint32_t>(first.Group)<<16u)|first.Number;
	sample.coreAfter=(static_cast<std::uint32_t>(last.Group)<<16u)|last.Number;
	sample.thread=GetCurrentThreadId();
	sample.fingerprint=result;
	sample.hasCycleCounters=haveBefore && haveAfter;
	return sample;
}
}
