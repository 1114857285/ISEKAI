#pragma once

#include "CompanionFollowupFeedback.h"
#include "CompanionSharedCueOutput.h"
#include <Windows.h>
#include <mmsystem.h>
#include <xaudio2.h>
#include <atomic>

#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

namespace isekai::companion::feedback {

// Owns only the short cues for one confirmed companion opening. Prepare off
// the combat hot path; immutable PCM outlives each async source voice.
class CuePlayback {
    struct VoiceStamp {
        uint64_t serial = 0; // owned by the scene thread, never read by XAudio
        std::atomic<int64_t> startCounter{0};
    };
    class VoiceTiming final : public IXAudio2VoiceCallback {
        void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
        void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
        void STDMETHODCALLTYPE OnStreamEnd() override {}
        void STDMETHODCALLTYPE OnBufferEnd(void*) override {}
        void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
        void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
        void STDMETHODCALLTYPE OnBufferStart(void* context) override {
            if (auto* stamp = static_cast<VoiceStamp*>(context)) {
                LARGE_INTEGER counter{};
                if (::QueryPerformanceCounter(&counter))
                    stamp->startCounter.store(counter.QuadPart, std::memory_order_release);
            }
        }
    };

public:
	CuePlayback() = default;
	CuePlayback(const CuePlayback&) = delete;
	CuePlayback& operator=(const CuePlayback&) = delete;

	void Prepare(bool tryShared = true) {
		if (mPrepareAttempted) return;
		mPrepareAttempted = true;
		(void)Bank();
		// Short point cues benefit from bypassing optional endpoint processing.
		// This does not change the music, general effects or system audio setup.
		if (tryShared) mShared.Prepare(AUDCLNT_STREAMOPTIONS_RAW,true);
		// Keep the scene/UI thread's existing apartment (WIC also uses it).
		const HRESULT apartment = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		mOwnsCom = SUCCEEDED(apartment);
		mPrepareResult = apartment == RPC_E_CHANGED_MODE ? S_OK : apartment;
		if (SUCCEEDED(mPrepareResult)) mPrepareResult = ::XAudio2Create(&mEngine, 0, XAUDIO2_DEFAULT_PROCESSOR);
		if (SUCCEEDED(mPrepareResult)) mPrepareResult = mEngine->CreateMasteringVoice(&mOutput,
			XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects);
		if (SUCCEEDED(mPrepareResult)) {
			WAVEFORMATEX format{};
			format.wFormatTag = WAVE_FORMAT_PCM;
			format.nChannels = 1;
			format.nSamplesPerSec = Wave::kRate;
			format.wBitsPerSample = 16;
			format.nBlockAlign = 2;
			format.nAvgBytesPerSec = format.nSamplesPerSec * format.nBlockAlign;
			for (auto*& voice : mVoices) {
				mPrepareResult = mEngine->CreateSourceVoice(&voice, &format, 0, 1.f, &mVoiceTiming);
				if (SUCCEEDED(mPrepareResult)) mPrepareResult = voice->Start();
				if (FAILED(mPrepareResult)) break;
			}
		}
		if (FAILED(mPrepareResult)) ReleaseGraph();
	}

	bool Play(Cue cue, uint64_t timingSerial = 0, bool allowSingleVoiceFallback = true) {
		if (cue == Cue::None) return false;
		const auto& wave = Bank()[static_cast<size_t>(cue)];
		if (!wave.samples) return false;
		if (mShared.Play(wave,timingSerial)) {
			mPlaybackBackend = "wasapi_shared";
			mMayBePlaying = true;
			return true;
		}
		// Only fall back for an unqueued cue. Never submit the same cue to
		// both backends or replay an accent already sent to the device.
		if (!mEngine) {
			if (!allowSingleVoiceFallback) return false;
			mPlaybackBackend = "winmm_fallback";
			// Preserve audible feedback on systems with no XAudio endpoint.
			const bool played = ::PlaySoundW(reinterpret_cast<LPCWSTR>(wave.bytes.data()), nullptr,
				SND_MEMORY | SND_ASYNC | SND_NODEFAULT) != FALSE;
			mMayBePlaying = played || mMayBePlaying;
			return played;
		}
		mPlaybackBackend = "xaudio2";
		for (size_t i = 0; i < mVoices.size(); ++i) {
			auto* voice = mVoices[i];
			XAUDIO2_VOICE_STATE state{};
			voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
			if (state.BuffersQueued != 0) continue;
			XAUDIO2_BUFFER source{};
			source.Flags = XAUDIO2_END_OF_STREAM;
			source.AudioBytes = 2u * wave.samples;
			source.pAudioData = wave.bytes.data() + Wave::kHeader;
			// Do not replace unconsumed timing metadata when multiple cues
			// are issued in one scene frame. The old stamp gets drained soon.
			auto& stamp = mStamps[i];
			if (timingSerial && !stamp.startCounter.load(std::memory_order_acquire)) {
				stamp.serial = timingSerial;
				source.pContext = &stamp;
			}
			const bool played = SUCCEEDED(voice->SubmitSourceBuffer(&source));
			mMayBePlaying = played || mMayBePlaying;
			return played;
		}
		// Do not queue a cue behind old effects or steal an active accent.
		return false;
	}

	template <class Consume>
	void DrainStarts(Consume&& consume) {
		mShared.DrainStarts(consume);
		for (auto& stamp : mStamps) {
			const int64_t counter = stamp.startCounter.exchange(0, std::memory_order_acq_rel);
			if (counter) consume(stamp.serial, counter);
		}
	}
	template <class Consume>
	void DrainEndpointMarks(Consume&& consume) { mShared.DrainEndpointMarks(consume); }

	void StopOpening() {
		if (!mMayBePlaying) return;
		mMayBePlaying = false;
		mShared.CancelOpening();
		if (!mEngine) { ::PlaySoundW(nullptr, nullptr, 0); return; }
		for (auto* voice : mVoices) {
			XAUDIO2_VOICE_STATE state{};
			voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
			if (!state.BuffersQueued) continue;
			voice->Stop();
			voice->FlushSourceBuffers();
			voice->Start();
		}
	}

	void Shutdown() {
		StopOpening();
		mShared.Shutdown();
		ReleaseGraph();
		mPrepareAttempted = false;
	}

	const char* Backend() const { return mShared.Ready() ? "wasapi_shared" : mEngine ? "xaudio2" : "winmm_fallback"; }
	const char* PlaybackBackend() const { return mPlaybackBackend; }
	HRESULT SharedResult() const { return mShared.Result(); }
	UINT32 SharedPeriod() const { return mShared.PeriodFrames(); }
	bool SharedRawActive() const { return mShared.RawActive(); }
	HRESULT SharedRawAttempt() const { return mShared.RawAttemptResult(); }
	HRESULT PrepareResult() const { return mPrepareResult; }
	DWORD DriverLatencySamples() const {
		XAUDIO2_PERFORMANCE_DATA result{};
		if (mEngine) mEngine->GetPerformanceData(&result);
		return result.CurrentLatencyInSamples;
	}

private:
	static const std::array<Wave, 7>& Bank() {
		static const std::array waves{MakeCueWave(Cue::None), MakeCueWave(Cue::Acknowledge), MakeCueWave(Cue::Pull),
			MakeCueWave(Cue::Interrupt), MakeCueWave(Cue::Release), MakeCueWave(Cue::Impact), MakeCueWave(Cue::JointImpact)};
		static_assert(waves.size() == static_cast<size_t>(Cue::JointImpact) + 1);
		return waves;
	}

	void ReleaseGraph() {
		for (auto*& voice : mVoices) { if (voice) voice->DestroyVoice(); voice = nullptr; }
		for (auto& stamp : mStamps) { stamp.serial = 0; stamp.startCounter.store(0, std::memory_order_relaxed); }
		if (mOutput) { mOutput->DestroyVoice(); mOutput = nullptr; }
		if (mEngine) { mEngine->Release(); mEngine = nullptr; }
		if (mOwnsCom) { ::CoUninitialize(); mOwnsCom = false; }
	}

	IXAudio2* mEngine = nullptr;
	IXAudio2MasteringVoice* mOutput = nullptr;
	std::array<IXAudio2SourceVoice*, 4> mVoices{};
	VoiceTiming mVoiceTiming;
	std::array<VoiceStamp, 4> mStamps{};
	SharedCueOutput mShared;
	const char* mPlaybackBackend = "none";
	HRESULT mPrepareResult = E_PENDING;
	bool mOwnsCom = false, mPrepareAttempted = false, mMayBePlaying = false;
};
} // namespace isekai::companion::feedback
