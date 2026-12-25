#pragma once

#include <Windows.h>
#include <xaudio2.h>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#pragma comment(lib, "xaudio2.lib")
#pragma comment(lib, "ole32.lib")

namespace isekai::cinematic {

// V4 authored f1 is source time 0. The same markers drive stage VFX and
// sound; no marker is a published battle hit or a gameplay projectile.
inline constexpr unsigned kScriptedV4Fps = 24;
inline constexpr unsigned kScriptedV4Frames = 84;
inline constexpr double kScriptedV4Seconds = double(kScriptedV4Frames) / kScriptedV4Fps;
enum class V4CueKind : uint8_t { Entry, ShieldImpact, BowRelease, ArrowImpact };
struct V4Cue {
	V4CueKind kind;
	unsigned frame;
	const char* name;
	double seconds;
	constexpr V4Cue(V4CueKind cue, unsigned sourceFrame, const char* label)
		: kind(cue), frame(sourceFrame), name(label), seconds((sourceFrame - 1.) / kScriptedV4Fps) {}
};

inline constexpr std::array kScriptedV4Cues{
	V4Cue{V4CueKind::Entry, 1, "entry"},
	V4Cue{V4CueKind::ShieldImpact, 25, "shield_impact"},
	V4Cue{V4CueKind::BowRelease, 42, "bow_release"},
	V4Cue{V4CueKind::ArrowImpact, 49, "arrow_impact"}
};

namespace v4_audio {
constexpr UINT32 rate = 48000, blockAlign = 4;
constexpr UINT32 frameCount = kScriptedV4Frames * rate / kScriptedV4Fps;
constexpr UINT32 StartSample(size_t index) {
	return index < kScriptedV4Cues.size() ? (kScriptedV4Cues[index].frame - 1) * rate / kScriptedV4Fps : frameCount;
}

// A bounded reader for the stage's packaged RIFF PCM, not a generic audio
// loader. No graph or endpoint is touched by asset-format inspection.
inline bool ReadPcm(const std::filesystem::path& path, std::vector<BYTE>& pcm) {
	pcm.clear();
	std::ifstream input(path, std::ios::binary | std::ios::ate);
	if (!input) return false;
	const auto size = input.tellg();
	if (size < 12 || size > 1024 * 1024) return false;
	std::vector<BYTE> bytes(static_cast<size_t>(size));
	input.seekg(0);
	if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) return false;
	const auto isTag = [&](size_t at, const char* tag) { return std::memcmp(bytes.data() + at, tag, 4) == 0; };
	const auto u16 = [&](size_t at) { return UINT32(bytes[at]) | (UINT32(bytes[at + 1]) << 8); };
	const auto u32 = [&](size_t at) { return u16(at) | (u16(at + 2) << 16); };
	if (!isTag(0, "RIFF") || !isTag(8, "WAVE") || u32(4) != bytes.size() - 8) return false;
	bool haveFormat = false;
	size_t dataAt = 0;
	for (size_t chunk = 12; chunk < bytes.size();) {
		if (bytes.size() - chunk < 8) return false;
		const size_t start = chunk + 8, length = u32(chunk + 4);
		if (length > bytes.size() - start || (length & 1u) > bytes.size() - start - length) return false;
		if (isTag(chunk, "fmt ")) {
			if (haveFormat || length < 16 || u16(start) != WAVE_FORMAT_PCM || u16(start + 2) != 2 ||
				u32(start + 4) != rate || u32(start + 8) != rate * blockAlign ||
				u16(start + 12) != blockAlign || u16(start + 14) != 16) return false;
			haveFormat = true;
		} else if (isTag(chunk, "data")) {
			if (dataAt || length != frameCount * blockAlign) return false;
			dataAt = start;
		}
		chunk = start + length + (length & 1u);
	}
	if (!haveFormat || !dataAt) return false;
	pcm.assign(bytes.data() + dataAt, bytes.data() + dataAt + frameCount * blockAlign);
	return true;
}
} // namespace v4_audio

// Own one optional original foley mix and a handful of prefabricated stereo
// voices. Scene-thread methods only. Keep this graph out of ordinary attack
// feedback: muting or cancelling it never stops anybody else's effects.
class ScriptedV4Audio {
public:
	ScriptedV4Audio() = default;
	ScriptedV4Audio(const ScriptedV4Audio&) = delete;
	ScriptedV4Audio& operator=(const ScriptedV4Audio&) = delete;
	~ScriptedV4Audio() { Shutdown(); }

	bool Prepare(const std::filesystem::path& path = L"Res/Model/Character/AdventurerBefore/WayfarerNiaV4Stage/take.audio.wav") {
		if (mPrepareAttempted) return Ready();
		mPrepareAttempted = true;
		if (!v4_audio::ReadPcm(path, mPcm)) return false;
		const HRESULT apartment = ::CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		mOwnsCom = SUCCEEDED(apartment);
		HRESULT result = apartment == RPC_E_CHANGED_MODE ? S_OK : apartment;
		if (SUCCEEDED(result)) result = ::XAudio2Create(&mEngine, 0, XAUDIO2_DEFAULT_PROCESSOR);
		if (SUCCEEDED(result)) result = mEngine->CreateMasteringVoice(&mOutput,
			XAUDIO2_DEFAULT_CHANNELS, XAUDIO2_DEFAULT_SAMPLERATE, 0, nullptr, nullptr, AudioCategory_GameEffects);
		if (SUCCEEDED(result)) {
			WAVEFORMATEX format{};
			format.wFormatTag = WAVE_FORMAT_PCM;
			format.nChannels = 2;
			format.nSamplesPerSec = v4_audio::rate;
			format.wBitsPerSample = 16;
			format.nBlockAlign = v4_audio::blockAlign;
			format.nAvgBytesPerSec = v4_audio::rate * v4_audio::blockAlign;
			for (auto*& voice : mVoices) {
				result = mEngine->CreateSourceVoice(&voice, &format, XAUDIO2_VOICE_NOPITCH, 1.f);
				if (FAILED(result)) break;
			}
		}
		if (FAILED(result)) { Shutdown(); mPrepareAttempted = true; }
		return Ready();
	}

	bool Ready() const { return mOutput != nullptr; }

	bool Play(const V4Cue& cue, double sourceSeconds) {
		const auto index = static_cast<size_t>(cue.kind);
		if (!Ready() || index >= mVoices.size() || index == mActive || !std::isfinite(sourceSeconds) ||
			sourceSeconds < kScriptedV4Cues[index].seconds ||
			sourceSeconds >= double(v4_audio::StartSample(index + 1)) / v4_audio::rate)
			return false;
		// Start the authored attack transient on the presented marker, not at
		// an offset past it. A fully skipped section is never played late.
		// Reanchor each region so slow stage frames cannot accumulate A/V drift.
		Stop();
		auto* voice = mVoices[index];
		XAUDIO2_VOICE_STATE state{};
		voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
		if (state.BuffersQueued != 0) return false;
		XAUDIO2_BUFFER buffer{};
		buffer.Flags = XAUDIO2_END_OF_STREAM;
		buffer.AudioBytes = static_cast<UINT32>(mPcm.size());
		buffer.pAudioData = mPcm.data();
		buffer.PlayBegin = v4_audio::StartSample(index);
		buffer.PlayLength = v4_audio::StartSample(index + 1) - buffer.PlayBegin;
		if (FAILED(voice->SubmitSourceBuffer(&buffer))) return false;
		mActive = index;
		if (FAILED(voice->Start())) { Stop(); return false; }
		return true;
	}

	void Stop() {
		if (mActive == mVoices.size()) return;
		auto* voice = mVoices[mActive];
		voice->Stop(); // No XAUDIO2_PLAY_TAILS: cancellation owns all stage audio.
		voice->FlushSourceBuffers();
		mActive = mVoices.size();
	}

	void Shutdown() {
		Stop();
		for (auto*& voice : mVoices) { if (voice) voice->DestroyVoice(); voice = nullptr; }
		if (mOutput) { mOutput->DestroyVoice(); mOutput = nullptr; }
		if (mEngine) { mEngine->Release(); mEngine = nullptr; }
		if (mOwnsCom) { ::CoUninitialize(); mOwnsCom = false; }
		mPcm.clear();
		mPrepareAttempted = false;
	}

private:
	IXAudio2* mEngine = nullptr;
	IXAudio2MasteringVoice* mOutput = nullptr;
	std::array<IXAudio2SourceVoice*, kScriptedV4Cues.size()> mVoices{};
	std::vector<BYTE> mPcm;
	size_t mActive = mVoices.size();
	bool mOwnsCom = false;
	bool mPrepareAttempted = false;
};
} // namespace isekai::cinematic
