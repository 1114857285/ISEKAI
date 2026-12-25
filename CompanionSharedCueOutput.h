#pragma once

#include "CompanionFollowupFeedback.h"
#include <Windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <propkey.h>
#include <wrl/client.h>
#include <wrl/implements.h>
#include <avrt.h>
#include <atomic>
#include <memory>
#include <thread>

#pragma comment(lib, "avrt.lib")

namespace isekai::companion::feedback {

// Bounded shared-mode render lane for this cue bank only. Windows owns the
// endpoint, clock and mixing with other applications. No sound from other
// apps is read, and no device settings are written.
class SharedCueOutput {
	struct Event {
		HANDLE value = ::CreateEventW(nullptr, FALSE, FALSE, nullptr);
		~Event() { if (value) ::CloseHandle(value); }
	};
	// Notifications must not stop, release or reinitialize COM audio on the
	// notifying thread. Wake our own render worker; the prewarmed virtual
	// XAudio2 output handles subsequent cues on the new default device.
	class DefaultOutputChange final : public Microsoft::WRL::RuntimeClass<
		Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,IMMNotificationClient> {
	public:
		Event changed;
		HRESULT STDMETHODCALLTYPE OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) override {
			if (flow==eRender && role==eConsole && changed.value) ::SetEvent(changed.value);
			return S_OK;
		}
		HRESULT STDMETHODCALLTYPE OnDeviceAdded(LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE OnDeviceRemoved(LPCWSTR) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE OnDeviceStateChanged(LPCWSTR,DWORD) override { return S_OK; }
		HRESULT STDMETHODCALLTYPE OnPropertyValueChanged(LPCWSTR,const PROPERTYKEY) override { return S_OK; }
	};
	struct Packet { const Wave* wave = nullptr; uint64_t serial = 0; uint32_t epoch = 0; };
	struct Start { uint64_t serial = 0; int64_t counter = 0; };
	struct EndpointMark { uint64_t serial = 0, streamFrame = 0, lowQpc100ns = 0, highQpc100ns = 0; };
	struct Voice { Packet packet{}; double position = 0; };
	template<class T> class Queue {
		std::array<T, 16> data{};
		std::atomic<unsigned> front{0}, back{0};
	public:
		bool Push(const T& item) noexcept {
			const auto w = back.load(std::memory_order_relaxed);
			if (w - front.load(std::memory_order_acquire) == data.size()) return false;
			data[w % data.size()] = item;
			back.store(w + 1, std::memory_order_release);
			return true;
		}
		bool Pop(T& item) noexcept {
			const auto r = front.load(std::memory_order_relaxed);
			if (r == back.load(std::memory_order_acquire)) return false;
			item = data[r % data.size()];
			front.store(r + 1, std::memory_order_release);
			return true;
		}
	};

public:
	~SharedCueOutput() { Shutdown(); }
	void Prepare(AUDCLNT_STREAMOPTIONS streamOptions = AUDCLNT_STREAMOPTIONS_NONE,
		bool allowOrdinaryFallback = false) noexcept {
		if (worker.joinable() || !stop.value) return;
		result.store(E_PENDING,std::memory_order_release);
		periodFrames.store(0,std::memory_order_relaxed);
		rawActive.store(false,std::memory_order_relaxed);
		rawAttempt.store(E_PENDING,std::memory_order_relaxed);
		try { worker = std::thread([this,streamOptions,allowOrdinaryFallback] {
			bool started = false;
			HRESULT hr = Run(streamOptions,started);
			// Only retry a rejected setup. The original runtime/endpoint-loss
			// path handles already-started streams; never replay queued cues.
			if (streamOptions == AUDCLNT_STREAMOPTIONS_RAW && !started && FAILED(hr)) {
				rawAttempt.store(hr,std::memory_order_relaxed);
				if (allowOrdinaryFallback) hr = Run(AUDCLNT_STREAMOPTIONS_NONE,started);
			}
			result.store(hr,std::memory_order_release);
		}); }
		catch (...) { result.store(E_OUTOFMEMORY, std::memory_order_release); }
	}
	bool Ready() const noexcept { return result.load(std::memory_order_acquire) == S_OK; }
	HRESULT Result() const noexcept { return result.load(std::memory_order_acquire); }
	UINT32 PeriodFrames() const noexcept { return periodFrames.load(std::memory_order_relaxed); }
	bool RawActive() const noexcept { return Ready() && rawActive.load(std::memory_order_relaxed); }
	HRESULT RawAttemptResult() const noexcept { return rawAttempt.load(std::memory_order_relaxed); }
	bool Play(const Wave& wave, uint64_t serial) noexcept {
		return Ready() && requests.Push({&wave, serial, epoch.load(std::memory_order_relaxed)});
	}
	void CancelOpening() noexcept { epoch.fetch_add(1, std::memory_order_release); }
	void Shutdown() noexcept {
		if (!worker.joinable()) return;
		::SetEvent(stop.value);
		worker.join();
		::ResetEvent(stop.value);
		Packet p; while (requests.Pop(p)) {}
		Start s; while (starts.Pop(s)) {}
		EndpointMark m; while (endpointsPlayed.Pop(m)) {}
	}
	template<class Consumer> void DrainStarts(Consumer&& consume) noexcept {
		Start start;
		while (starts.Pop(start)) consume(start.serial, start.counter);
	}
	template<class Consumer> void DrainEndpointMarks(Consumer&& consume) noexcept {
		EndpointMark m;
		while (endpointsPlayed.Pop(m)) consume(m.serial, m.streamFrame, m.lowQpc100ns, m.highQpc100ns);
	}

private:
	static bool Supported(const WAVEFORMATEX& f) noexcept {
		if (f.nChannels < 1 || f.nChannels > 2 || f.nSamplesPerSec < 16000 || f.nSamplesPerSec > 192000 ||
			f.wBitsPerSample != 32 || f.nBlockAlign != f.nChannels * sizeof(float)) return false;
		if (f.wFormatTag == WAVE_FORMAT_IEEE_FLOAT) return true;
		static constexpr GUID kFloat{3, 0, 0x0010, {0x80,0,0,0xAA,0,0x38,0x9B,0x71}};
		return f.wFormatTag == WAVE_FORMAT_EXTENSIBLE && f.cbSize >= 22 &&
			InlineIsEqualGUID(reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(f).SubFormat, kFloat);
	}
	static float Sample(const Wave& wave, uint32_t frame) noexcept {
		if (frame >= wave.samples) return 0.f;
		const auto offset = Wave::kHeader + 2u * frame;
		const unsigned bits = wave.bytes[offset] | (static_cast<unsigned>(wave.bytes[offset+1]) << 8);
		return static_cast<float>(bits < 32768 ? static_cast<int>(bits) : static_cast<int>(bits) - 65536) / 32768.f;
	}
	HRESULT Run(AUDCLNT_STREAMOPTIONS streamOptions, bool& started) noexcept {
		using Microsoft::WRL::ComPtr;
		const HRESULT apartment = ::CoInitializeEx(nullptr, COINIT_MULTITHREADED);
		if (FAILED(apartment)) return apartment;
		struct Com { ~Com() { ::CoUninitialize(); } } com;
		ComPtr<IMMDeviceEnumerator> endpoints;
		ComPtr<IMMDevice> device;
		ComPtr<IAudioClient3> client;
		ComPtr<IAudioRenderClient> render;
		HRESULT hr = ::CoCreateInstance(__uuidof(MMDeviceEnumerator), nullptr, CLSCTX_INPROC_SERVER,
			IID_PPV_ARGS(endpoints.GetAddressOf()));
		if (FAILED(hr)) return hr;
		const auto notice=Microsoft::WRL::Make<DefaultOutputChange>();
		if (!notice || !notice->changed.value) return E_OUTOFMEMORY;
		if (FAILED(hr=endpoints->RegisterEndpointNotificationCallback(notice.Get()))) return hr;
		struct Subscription {
			IMMDeviceEnumerator* endpoints;
			IMMNotificationClient* callback;
			~Subscription() { endpoints->UnregisterEndpointNotificationCallback(callback); }
		} subscribed{endpoints.Get(),notice.Get()};
		if (FAILED(hr = endpoints->GetDefaultAudioEndpoint(eRender, eConsole, device.GetAddressOf()))) return hr;
		if (streamOptions == AUDCLNT_STREAMOPTIONS_RAW) {
			ComPtr<IPropertyStore> store;
			if (FAILED(hr=device->OpenPropertyStore(STGM_READ,store.GetAddressOf()))) return hr;
			PROPVARIANT supported;
			PropVariantInit(&supported);
			hr=store->GetValue(PKEY_Devices_AudioDevice_RawProcessingSupported,&supported);
			const bool advertisesRaw=SUCCEEDED(hr) && supported.vt==VT_BOOL && supported.boolVal==VARIANT_TRUE;
			PropVariantClear(&supported);
			if (!advertisesRaw) return FAILED(hr)?hr:AUDCLNT_E_RAW_MODE_UNSUPPORTED;
		}
		if (FAILED(hr = device->Activate(__uuidof(IAudioClient3), CLSCTX_INPROC_SERVER, nullptr,
			reinterpret_cast<void**>(client.GetAddressOf())))) return hr;
		AudioClientProperties properties{};
		properties.cbSize = sizeof(properties);
		properties.eCategory = AudioCategory_GameEffects;
		properties.Options = streamOptions;
		if (FAILED(hr = client->SetClientProperties(&properties))) return hr;
		WAVEFORMATEX* mix = nullptr;
		if (FAILED(hr = client->GetMixFormat(&mix))) return hr;
		const std::unique_ptr<WAVEFORMATEX, decltype(&::CoTaskMemFree)> format(mix, ::CoTaskMemFree);
		if (!mix || !Supported(*mix)) return AUDCLNT_E_UNSUPPORTED_FORMAT;
		UINT32 standard = 0, step = 0, minimum = 0, maximum = 0, capacity = 0;
		if (FAILED(hr = client->GetSharedModeEnginePeriod(mix, &standard, &step, &minimum, &maximum))) return hr;
		if (!minimum || !step || minimum % step || minimum > maximum) return AUDCLNT_E_INVALID_DEVICE_PERIOD;
		Event renderEvent;
		if (!renderEvent.value) return HRESULT_FROM_WIN32(::GetLastError());
		if (FAILED(hr = client->InitializeSharedAudioStream(AUDCLNT_STREAMFLAGS_EVENTCALLBACK, minimum, mix, nullptr))) return hr;
		if (FAILED(hr = client->SetEventHandle(renderEvent.value))) return hr;
		if (FAILED(hr = client->GetService(IID_PPV_ARGS(render.GetAddressOf())))) return hr;
		if (FAILED(hr = client->GetBufferSize(&capacity))) return hr;
		ComPtr<IAudioClock> clock;
		UINT64 frequency = 0;
		if (FAILED(hr=client->GetService(IID_PPV_ARGS(clock.GetAddressOf()))) || FAILED(hr=clock->GetFrequency(&frequency))) return hr;
		if (!frequency) return E_FAIL;
		BYTE* buffer = nullptr;
		if (FAILED(hr = render->GetBuffer(capacity, &buffer))) return hr;
		if (FAILED(hr = render->ReleaseBuffer(capacity, AUDCLNT_BUFFERFLAGS_SILENT))) return hr;
		if (FAILED(hr = client->Start())) return hr;
		started = true;
		struct Stream { IAudioClient3* client; ~Stream() { client->Stop(); } } stream{client.Get()};
		DWORD taskIndex = 0;
		struct Task { HANDLE handle; ~Task() { if (handle) ::AvRevertMmThreadCharacteristics(handle); } }
			task{::AvSetMmThreadCharacteristicsW(L"Audio", &taskIndex)};
		periodFrames.store(minimum, std::memory_order_relaxed);
		rawActive.store(streamOptions==AUDCLNT_STREAMOPTIONS_RAW,std::memory_order_relaxed);
		if (streamOptions==AUDCLNT_STREAMOPTIONS_RAW) rawAttempt.store(S_OK,std::memory_order_relaxed);
		result.store(S_OK, std::memory_order_release);
		const HANDLE wait[]{stop.value, notice->changed.value, renderEvent.value};
		const double advance = static_cast<double>(Wave::kRate) / mix->nSamplesPerSec;
		std::array<Voice, 8> voices{};
		std::array<EndpointMark, 16> marks{};
		uint64_t submittedFrames = capacity;
		for (;;) {
			const DWORD woke = ::WaitForMultipleObjects(3, wait, FALSE, 250);
			if (woke == WAIT_OBJECT_0) return S_FALSE;
			if (woke == WAIT_OBJECT_0 + 1) {
				result.store(AUDCLNT_E_DEVICE_INVALIDATED,std::memory_order_release);
				return AUDCLNT_E_DEVICE_INVALIDATED;
			}
			if (woke != WAIT_OBJECT_0 + 2) return woke == WAIT_TIMEOUT ? HRESULT_FROM_WIN32(WAIT_TIMEOUT) : HRESULT_FROM_WIN32(::GetLastError());
			UINT32 padding = 0;
			if (FAILED(hr = client->GetCurrentPadding(&padding))) return hr;
			if (padding >= capacity) continue;
			const UINT32 count = capacity - padding;
			if (FAILED(hr = render->GetBuffer(count, &buffer))) return hr;
			const auto current = epoch.load(std::memory_order_acquire);
			for (auto& voice : voices) if (voice.packet.epoch != current) voice = {};
			bool hasCue = false;
			for (auto& voice : voices) {
				Packet packet;
				while (!voice.packet.wave && requests.Pop(packet)) if (packet.epoch == current) voice = {packet, 0.};
				hasCue |= voice.packet.wave != nullptr;
			}
			if (hasCue) {
				for (auto& voice : voices) if (voice.packet.wave && voice.position == 0. && voice.packet.serial) {
					LARGE_INTEGER counter{};
					if (::QueryPerformanceCounter(&counter)) starts.Push({voice.packet.serial, counter.QuadPart});
					if (frequency) for (auto& mark : marks) if (!mark.serial) {
						mark = {voice.packet.serial, submittedFrames};
						break;
					}
				}
				auto* output = reinterpret_cast<float*>(buffer);
				for (UINT32 f=0; f<count; ++f) {
					float sum = 0.f;
					for (auto& v : voices) if (const auto* w = v.packet.wave) {
						const auto index = static_cast<uint32_t>(v.position);
						const float a = Sample(*w, index), b = Sample(*w, index+1);
						sum += a + (b-a)*static_cast<float>(v.position-index);
						v.position += advance;
						if (v.position >= w->samples) v = {};
					}
					const float gain = mix->nChannels == 2 ? .70710678f : 1.f;
					for (WORD ch=0; ch<mix->nChannels; ++ch) *output++ = std::clamp(sum*gain, -1.f, 1.f);
				}
			}
			if (FAILED(hr = render->ReleaseBuffer(count, hasCue ? 0 : AUDCLNT_BUFFERFLAGS_SILENT))) return hr;
			submittedFrames += count;
			if (frequency && std::any_of(marks.begin(), marks.end(), [](const auto& m){return m.serial != 0;})) {
				UINT64 pos = 0, qpc = 0;
				if (clock->GetPosition(&pos, &qpc) == S_OK && qpc) {
					const double renderedFrame = static_cast<double>(pos)/frequency * mix->nSamplesPerSec;
					for (auto& mark : marks) if (mark.serial) {
						if (renderedFrame < mark.streamFrame) mark.lowQpc100ns = qpc;
						else {
							mark.highQpc100ns = qpc;
							if (mark.lowQpc100ns && mark.lowQpc100ns < qpc && qpc-mark.lowQpc100ns <= 250000)
								endpointsPlayed.Push(mark); // no exact audio time inferred inside the bracket
							mark = {};
						}
					}
				}
			}
		}
	}

	Event stop;
	std::thread worker;
	Queue<Packet> requests;
	Queue<Start> starts;
	Queue<EndpointMark> endpointsPlayed;
	std::atomic<uint32_t> epoch{1};
	std::atomic<UINT32> periodFrames{0};
	std::atomic<bool> rawActive{false};
	std::atomic<HRESULT> rawAttempt{E_PENDING};
	std::atomic<HRESULT> result{E_PENDING};
};
} // namespace isekai::companion::feedback
