// Bounded supplemental video. Windows Graphics Capture is limited to one
// already-owned fullscreen HWND; this program never sends input or changes focus.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <dwmapi.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <audioclientactivationparams.h>
#pragma comment(lib, "mmdevapi.lib")
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <thread>
#include <vector>

namespace cap = winrt::Windows::Graphics::Capture;
namespace wdx = winrt::Windows::Graphics::DirectX;
using SurfaceAccess = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;
using namespace std::chrono;

static uint64_t Number(const wchar_t* input) {
	if (!*input || std::wstring_view(input).find_first_not_of(L"0123456789") != std::wstring_view::npos)
		throw std::runtime_error("expected unsigned decimal identity");
	return std::stoull(input);
}
static uint64_t FileTicks(FILETIME t) { return (static_cast<uint64_t>(t.dwHighDateTime) << 32) | t.dwLowDateTime; }
static uint64_t NowFileTicks() { FILETIME t{}; GetSystemTimePreciseAsFileTime(&t); return FileTicks(t); }
struct QpcWallAnchor { int64_t qpc100ns, bracket100ns; uint64_t utcFileTime; };
static QpcWallAnchor ReadQpcWallAnchor() {
	LARGE_INTEGER before{}, after{}, frequency{};
	if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0 || !QueryPerformanceCounter(&before)) winrt::throw_last_error();
	const auto utc = NowFileTicks();
	if (!QueryPerformanceCounter(&after)) winrt::throw_last_error();
	const auto ticks = [&](int64_t qpc) {
		return (qpc / frequency.QuadPart) * 10000000 + (qpc % frequency.QuadPart) * 10000000 / frequency.QuadPart;
	};
	return {ticks(before.QuadPart + (after.QuadPart - before.QuadPart)/2),
		ticks(after.QuadPart) - ticks(before.QuadPart), utc};
}
static void VerifyOwner(HANDLE process, DWORD pid, uint64_t born, HWND window) {
	DWORD owner = 0;
	FILETIME actual{}, exitTime{}, k{}, u{};
	if (!process || WaitForSingleObject(process, 0) != WAIT_TIMEOUT ||
		!GetProcessTimes(process, &actual, &exitTime, &k, &u) || FileTicks(actual) != born ||
		!GetWindowThreadProcessId(window, &owner) || owner != pid || GetAncestor(window, GA_ROOT) != window ||
		!IsWindowVisible(window) || IsIconic(window)) throw std::runtime_error("owned process or source window no longer matches");
}
static RECT VerifyClient(HWND source) {
	DWORD cloak = 0;
	RECT client{}, extended{};
	POINT origin{};
	MONITORINFO monitor{sizeof(MONITORINFO)};
	winrt::check_hresult(DwmGetWindowAttribute(source, DWMWA_CLOAKED, &cloak, sizeof(cloak)));
	if (cloak || !GetClientRect(source, &client) || !ClientToScreen(source, &origin) ||
		!GetMonitorInfoW(MonitorFromWindow(source, MONITOR_DEFAULTTONULL), &monitor))
		throw std::runtime_error("unavailable game client or physical monitor");
	OffsetRect(&client, origin.x, origin.y);
	winrt::check_hresult(DwmGetWindowAttribute(source, DWMWA_EXTENDED_FRAME_BOUNDS, &extended, sizeof(extended)));
	if (!EqualRect(&client, &monitor.rcMonitor) || !EqualRect(&client, &extended))
		throw std::runtime_error("recording requires the complete borderless fullscreen game client");
	return client;
}

static int64_t ReadMonitor(const std::filesystem::path& folder, DWORD pid, HWND window, HWND preview) {
	if (std::filesystem::exists(folder / L"field-monitor.failed") || std::filesystem::exists(folder / L"field-monitor.stop"))
		throw std::runtime_error("live preview stopped; no recording may continue");
	const auto file = folder / L"field-monitor.live";
	DWORD readPid = 0;
	uint64_t readWindow = 0, readPreview = 0;
	int64_t frame = -1;
	// The DWM monitor atomically replaces its publication. Do not use a stale
	// cached value across that race; retry only the transient read briefly.
	for (int retry = 0; retry < 8; ++retry) {
		const auto raw = CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		if (raw != INVALID_HANDLE_VALUE) {
			const winrt::handle fd(raw);
			char text[150]{};
			DWORD bytes = 0;
			if (ReadFile(fd.get(), text, sizeof(text) - 1, &bytes, nullptr) && bytes &&
				sscanf_s(text, "%lu %llu %llu %lld", &readPid, &readWindow, &readPreview, &frame) == 4) break;
		}
		std::this_thread::sleep_for(milliseconds(10));
	}
	if (readPid != pid || readWindow != reinterpret_cast<uint64_t>(window) ||
		readPreview != reinterpret_cast<uint64_t>(preview) || frame < 1) throw std::runtime_error("live preview heartbeat unavailable or foreign");
	return frame;
}

struct VideoSize { UINT width; UINT height; };
static uint64_t ReadFinishFrame(const std::filesystem::path& path, uint64_t pid, uint64_t born, uint64_t first) {
	// Use the same share permissions as the live preview heartbeat. An
	// atomic publication can remain briefly locked by the rename operation.
	const auto raw=CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,
		nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
	if (raw==INVALID_HANDLE_VALUE) {
		const DWORD error=GetLastError();
		if (error==ERROR_FILE_NOT_FOUND || error==ERROR_SHARING_VIOLATION || error==ERROR_ACCESS_DENIED) return 0;
		winrt::throw_last_error();
	}
	const winrt::handle fd(raw);
	BY_HANDLE_FILE_INFORMATION info{};
	if (!GetFileInformationByHandle(fd.get(),&info)) winrt::throw_last_error();
	if (info.dwFileAttributes&(FILE_ATTRIBUTE_REPARSE_POINT|FILE_ATTRIBUTE_DIRECTORY) || info.nFileSizeHigh ||
		!info.nFileSizeLow || info.nFileSizeLow>128) throw std::runtime_error("invalid owned capture finish request size or type");
	char bytes[129]{};
	DWORD count=0;
	if (!ReadFile(fd.get(),bytes,info.nFileSizeLow,&count,nullptr) || count!=info.nFileSizeLow)
		throw std::runtime_error("unable to read the complete owned capture finish request");
	unsigned long long requestPid=0, requestBorn=0, requestFirst=0, frame=0;
	char extra=0;
	if (sscanf_s(bytes,"%llu %llu %llu %llu %c",&requestPid,&requestBorn,&requestFirst,&frame,&extra,1u)!=4)
		throw std::runtime_error("invalid owned capture finish request tokens");
	if (requestPid!=pid || requestBorn!=born || requestFirst!=first || !frame)
		throw std::runtime_error("finish request carries a foreign PID, creation time, or capture start");
	return frame;
}
static constexpr VideoSize EncodingSize(UINT width, UINT height) {
	const UINT divisor = std::gcd(width, height);
	const UINT unitW = width / divisor, unitH = height / divisor;
	// Encode an even, exact integer aspect ratio; never crop or stretch.
	const UINT factor = std::min({divisor, 1280u / unitW, 800u / unitH}) & ~1u;
	return {unitW * factor, unitH * factor};
}
static_assert(EncodingSize(2560, 1600).width == 1280 && EncodingSize(2560, 1600).height == 800);
static_assert(EncodingSize(1920, 1080).width == 1280 && EncodingSize(1920, 1080).height == 720);

class FullFrameScaler {
	winrt::com_ptr<ID3D11Texture2D> sourceCopy, target, staging;
	winrt::com_ptr<ID3D11ShaderResourceView> sourceView;
	winrt::com_ptr<ID3D11RenderTargetView> targetView;
	winrt::com_ptr<ID3D11VertexShader> vertexShader;
	winrt::com_ptr<ID3D11PixelShader> pixelShader;
	winrt::com_ptr<ID3D11SamplerState> sampler;
	D3D11_VIEWPORT viewport{};
public:
	FullFrameScaler(ID3D11Device* device, VideoSize source, VideoSize encoded) {
		D3D11_TEXTURE2D_DESC desc{};
		desc.Width = encoded.width; desc.Height = encoded.height;
		desc.MipLevels = desc.ArraySize = desc.SampleDesc.Count = 1;
		desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
		desc.Usage = D3D11_USAGE_STAGING; desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
		winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
		if (source.width == encoded.width && source.height == encoded.height) return;
		desc.Usage = D3D11_USAGE_DEFAULT; desc.CPUAccessFlags = 0; desc.BindFlags = D3D11_BIND_RENDER_TARGET;
		winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, target.put()));
		winrt::check_hresult(device->CreateRenderTargetView(target.get(), nullptr, targetView.put()));
		desc.Width = source.width; desc.Height = source.height; desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, sourceCopy.put()));
		winrt::check_hresult(device->CreateShaderResourceView(sourceCopy.get(), nullptr, sourceView.put()));
		static constexpr char shader[] = R"(
			Texture2D color : register(t0); SamplerState linearSampler : register(s0);
			struct Vertex { float4 position : SV_Position; float2 uv : TEXCOORD0; };
			Vertex VS(uint id : SV_VertexID) {
				Vertex v; v.uv = float2((id << 1) & 2, id & 2);
				v.position = float4(v.uv * float2(2, -2) + float2(-1, 1), 0, 1); return v;
			}
			float4 PS(Vertex v) : SV_Target { return color.Sample(linearSampler, v.uv); }
		)";
		winrt::com_ptr<ID3DBlob> vs, ps;
		winrt::check_hresult(D3DCompile(shader, sizeof(shader) - 1, "OwnedArenaFullFrame", nullptr, nullptr, "VS", "vs_4_0", 0, 0, vs.put(), nullptr));
		winrt::check_hresult(D3DCompile(shader, sizeof(shader) - 1, "OwnedArenaFullFrame", nullptr, nullptr, "PS", "ps_4_0", 0, 0, ps.put(), nullptr));
		winrt::check_hresult(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, vertexShader.put()));
		winrt::check_hresult(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, pixelShader.put()));
		D3D11_SAMPLER_DESC sampling{};
		sampling.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
		sampling.AddressU = sampling.AddressV = sampling.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
		sampling.MaxAnisotropy = 1; sampling.ComparisonFunc = D3D11_COMPARISON_ALWAYS; sampling.MaxLOD = D3D11_FLOAT32_MAX;
		winrt::check_hresult(device->CreateSamplerState(&sampling, sampler.put()));
		viewport.Width = static_cast<float>(encoded.width); viewport.Height = static_cast<float>(encoded.height); viewport.MaxDepth = 1;
	}
	ID3D11Texture2D* Readback(ID3D11DeviceContext* context, ID3D11Texture2D* frame) {
		if (!target) { context->CopyResource(staging.get(), frame); return staging.get(); }
		context->CopyResource(sourceCopy.get(), frame);
		auto* output = targetView.get(); auto* texture = sourceView.get(); auto* sampling = sampler.get();
		context->RSSetViewports(1, &viewport);
		context->OMSetRenderTargets(1, &output, nullptr);
		context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
		context->VSSetShader(vertexShader.get(), nullptr, 0);
		context->PSSetShader(pixelShader.get(), nullptr, 0);
		context->PSSetShaderResources(0, 1, &texture);
		context->PSSetSamplers(0, 1, &sampling);
		context->Draw(3, 0);
		texture = nullptr;
		context->PSSetShaderResources(0, 1, &texture);
		context->OMSetRenderTargets(0, nullptr, nullptr);
		context->CopyResource(staging.get(), target.get());
		return staging.get();
	}
};

class VideoWriter {
	winrt::com_ptr<IMFSinkWriter> writer;
	DWORD stream = 0, width, height;
	bool direct;
	static BYTE Luma(const BYTE* p) { return static_cast<BYTE>(16 + ((47*p[2] + 157*p[1] + 16*p[0] + 128) >> 8)); }
	void CopyDirectNV12(BYTE* dest, const BYTE* data, UINT pitch) const {
		// NV12 uses a full Y plane followed by interleaved, 2x2-averaged CbCr.
		// Treat the already tone-mapped SDR client as limited-range BT.709.
		BYTE* uv = dest + width*height;
		for (DWORD y = 0; y < height; y += 2) {
			for (DWORD x = 0; x < width; x += 2) {
				const BYTE* a=data+y*pitch+x*4u;
				const BYTE* b=a+4, *c=a+pitch, *d=c+4;
				BYTE* l=dest+y*width+x;
				l[0]=Luma(a); l[1]=Luma(b); l[width]=Luma(c); l[width+1]=Luma(d);
				const int r=(a[2]+b[2]+c[2]+d[2]+2)/4, g=(a[1]+b[1]+c[1]+d[1]+2)/4, blue=(a[0]+b[0]+c[0]+d[0]+2)/4;
				uv[x]=static_cast<BYTE>(std::clamp(128+((-26*r-86*g+112*blue+128)>>8),16,240));
				uv[x+1]=static_cast<BYTE>(std::clamp(128+((112*r-102*g-10*blue+128)>>8),16,240));
			}
			uv += width;
		}
	}
public:
	// The experimental direct path is only selectable by the offline codec
	// A/B. The owned-window recorder keeps the verified RGB path.
	VideoWriter(const wchar_t* path, DWORD w, DWORD h, bool directForComparison=false)
		: width(w), height(h), direct(directForComparison) {
		if (!w || !h || ((w|h)&1u)) throw std::runtime_error("NV12 requires positive even sizes");
		winrt::com_ptr<IMFAttributes> attributes;
		winrt::check_hresult(MFCreateAttributes(attributes.put(), 3));
		winrt::check_hresult(attributes->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));
		winrt::check_hresult(attributes->SetUINT32(MF_SINK_WRITER_DISABLE_THROTTLING, TRUE));
		if (direct) winrt::check_hresult(attributes->SetUINT32(MF_READWRITE_DISABLE_CONVERTERS, TRUE));
		winrt::check_hresult(MFCreateSinkWriterFromURL(path, nullptr, attributes.get(), writer.put()));
		auto mediaType = [&](const GUID& format) {
			winrt::com_ptr<IMFMediaType> type;
			winrt::check_hresult(MFCreateMediaType(type.put()));
			winrt::check_hresult(type->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video));
			winrt::check_hresult(type->SetGUID(MF_MT_SUBTYPE, format));
			winrt::check_hresult(type->SetUINT32(MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
			winrt::check_hresult(MFSetAttributeSize(type.get(), MF_MT_FRAME_SIZE, width, height));
			winrt::check_hresult(MFSetAttributeRatio(type.get(), MF_MT_FRAME_RATE, 30, 1));
			winrt::check_hresult(MFSetAttributeRatio(type.get(), MF_MT_PIXEL_ASPECT_RATIO, 1, 1));
			if (direct) {
				winrt::check_hresult(type->SetUINT32(MF_MT_YUV_MATRIX, MFVideoTransferMatrix_BT709));
				winrt::check_hresult(type->SetUINT32(MF_MT_VIDEO_PRIMARIES, MFVideoPrimaries_BT709));
				winrt::check_hresult(type->SetUINT32(MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_16_235));
			}
			return type;
		};
		const auto output = mediaType(MFVideoFormat_H264);
		winrt::check_hresult(output->SetUINT32(MF_MT_AVG_BITRATE, 6000000));
		winrt::check_hresult(writer->AddStream(output.get(), &stream));
		const auto input = mediaType(direct ? MFVideoFormat_NV12 : MFVideoFormat_RGB32);
		winrt::check_hresult(input->SetUINT32(MF_MT_DEFAULT_STRIDE, width * (direct ? 1u : 4u)));
		winrt::check_hresult(writer->SetInputMediaType(stream, input.get(), nullptr));
		winrt::check_hresult(writer->BeginWriting());
	}
	void Add(const BYTE* data, UINT pitch, int64_t stamp, int64_t duration) {
		winrt::com_ptr<IMFMediaBuffer> buffer;
		const DWORD row = width * 4u, size = direct ? width*height*3u/2u : row*height;
		if (pitch < row) throw std::runtime_error("WGC readback stride is shorter than the full frame");
		winrt::check_hresult(MFCreateMemoryBuffer(size, buffer.put()));
		BYTE* dest = nullptr;
		winrt::check_hresult(buffer->Lock(&dest, nullptr, nullptr));
		if (direct) CopyDirectNV12(dest,data,pitch);
		else for (DWORD y = 0; y < height; ++y) std::memcpy(dest + y * row, data + y * pitch, row);
		winrt::check_hresult(buffer->Unlock());
		winrt::check_hresult(buffer->SetCurrentLength(size));
		winrt::com_ptr<IMFSample> sample;
		winrt::check_hresult(MFCreateSample(sample.put()));
		winrt::check_hresult(sample->AddBuffer(buffer.get()));
		winrt::check_hresult(sample->SetSampleTime(stamp));
		winrt::check_hresult(sample->SetSampleDuration(duration));
		winrt::check_hresult(writer->WriteSample(stream, sample.get()));
	}
	void Close() { winrt::check_hresult(writer->Finalize()); writer = nullptr; }
};

// See Microsoft's ApplicationLoopback sample. No endpoint enumeration, microphone,
// default-output capture, or system-mix fallback. No audio is mixed into the MP4.
struct LoopbackActivation : winrt::implements<LoopbackActivation, IActivateAudioInterfaceCompletionHandler> {
	winrt::handle done{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
	AUDIOCLIENT_ACTIVATION_PARAMS params{};
	PROPVARIANT blob{};
	HRESULT result = E_PENDING;
	winrt::com_ptr<IAudioClient> client;
	HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation* op) noexcept override {
		winrt::com_ptr<IUnknown> u;
		HRESULT activate = E_FAIL;
		result = op->GetActivateResult(&activate, u.put());
		if (SUCCEEDED(result)) result = activate;
		if (SUCCEEDED(result)) result = u ? u->QueryInterface(IID_PPV_ARGS(client.put())) : E_POINTER;
		SetEvent(done.get());
		return S_OK;
	}
};

class OwnedAudio {
	static constexpr int Channels = 2;
	static constexpr int64_t Ticks = 10000000;
	struct Packet { uint64_t qpc, dequeuedQpc; UINT32 frames; DWORD flags; size_t sampleOffset; };
	DWORD pid;
	DWORD hz;
	size_t budget;
	winrt::handle stop{CreateEventW(nullptr, TRUE, FALSE, nullptr)};
	std::thread worker;
	std::vector<Packet> packets;
	std::vector<int16_t> pcm;
	HRESULT status = E_PENDING;
	const char* stage = "not_started";
	void Capture() noexcept {
		try {
			const auto com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
			winrt::check_hresult(com);
			struct ComScope { ~ComScope() { CoUninitialize(); } } apartment;
			stage = "activate_process_tree";
			auto handler = winrt::make_self<LoopbackActivation>();
			if (!handler->done) winrt::throw_last_error();
			handler->params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
			handler->params.ProcessLoopbackParams.TargetProcessId = pid;
			handler->params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
			handler->blob.vt = VT_BLOB;
			handler->blob.blob = {sizeof(handler->params), reinterpret_cast<BYTE*>(&handler->params)};
			winrt::com_ptr<IActivateAudioInterfaceAsyncOperation> operation;
			winrt::check_hresult(ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient),
				&handler->blob, handler.get(), operation.put()));
			HANDLE waiting[]{stop.get(), handler->done.get()};
			const auto activated = WaitForMultipleObjects(2, waiting, FALSE, 2000);
			if (activated != WAIT_OBJECT_0 + 1) winrt::throw_hresult(HRESULT_FROM_WIN32(activated == WAIT_TIMEOUT ? ERROR_TIMEOUT : ERROR_CANCELLED));
			winrt::check_hresult(handler->result);
			const auto client = handler->client;
			stage = "open_pcm";
			WAVEFORMATEX format{WAVE_FORMAT_PCM, Channels, hz, hz*4, 4, 16, 0};
			winrt::check_hresult(client->Initialize(AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK |
				AUDCLNT_STREAMFLAGS_EVENTCALLBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM, 0, 0, &format, nullptr));
			winrt::handle samples{CreateEventW(nullptr, FALSE, FALSE, nullptr)};
			if (!samples) winrt::throw_last_error();
			winrt::check_hresult(client->SetEventHandle(samples.get()));
			winrt::com_ptr<IAudioCaptureClient> reader;
			winrt::check_hresult(client->GetService(IID_PPV_ARGS(reader.put())));
			pcm.reserve(budget * Channels); packets.reserve(4096);
			winrt::check_hresult(client->Start());
			struct StopAudio { IAudioClient* client; ~StopAudio() { client->Stop(); } } stream{client.get()};
			stage = "read_packets";
			LARGE_INTEGER frequency{};
			if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0) winrt::throw_last_error();
			waiting[1] = samples.get();
			for (;;) {
				const auto ready = WaitForMultipleObjects(2, waiting, FALSE, 80);
				if (ready == WAIT_FAILED) winrt::throw_last_error();
				// On stop, drain what's already in the buffer. Clip by WGC QPC later.
				for (int i=0; i<64; ++i) {
					UINT32 next = 0;
					winrt::check_hresult(reader->GetNextPacketSize(&next));
					if (!next) break;
					BYTE* bytes = nullptr; UINT32 n = 0; DWORD flags = 0; UINT64 qpc = 0;
					const auto get = reader->GetBuffer(&bytes, &n, &flags, nullptr, &qpc);
					winrt::check_hresult(get);
					if (get == AUDCLNT_S_BUFFER_EMPTY) break;
					struct Release { IAudioCaptureClient* reader; UINT32 n; ~Release() { reader->ReleaseBuffer(n); } } buffer{reader.get(), n};
					if (!n || pcm.size()/Channels + n > budget || packets.size() >= 32768) winrt::throw_hresult(E_BOUNDS);
					if (!qpc || (flags & AUDCLNT_BUFFERFLAGS_TIMESTAMP_ERROR) || (!packets.empty() && qpc <= packets.back().qpc)) {
						stage = "unreliable_source_clock"; winrt::throw_hresult(E_UNEXPECTED);
					}
					const auto offset = pcm.size();
					pcm.resize(offset + static_cast<size_t>(n)*Channels);
					if (!(flags & AUDCLNT_BUFFERFLAGS_SILENT)) {
						if (!bytes) winrt::throw_hresult(E_POINTER);
						std::memcpy(pcm.data()+offset, bytes, static_cast<size_t>(n)*4);
					}
					LARGE_INTEGER dequeued{};
					if (!QueryPerformanceCounter(&dequeued)) winrt::throw_last_error();
					const auto readQpc=(dequeued.QuadPart/frequency.QuadPart)*Ticks+
						(dequeued.QuadPart%frequency.QuadPart)*Ticks/frequency.QuadPart;
					packets.push_back({qpc,static_cast<uint64_t>(readQpc),n,flags,offset});
				}
				if (ready == WAIT_OBJECT_0) break;
			}
			status = S_OK; stage = packets.empty() ? "no_packets" : "source_packets";
		} catch (const winrt::hresult_error& e) { status = e.code().value; }
		catch (...) { status = E_FAIL; }
	}
	int64_t FramesAt(int64_t delta) const { return (delta * hz + (delta < 0 ? -Ticks/2 : Ticks/2)) / Ticks; }
public:
	OwnedAudio(DWORD id, size_t seconds, DWORD sampleRate=44100) : pid(id), hz(sampleRate), budget((seconds+4)*hz) {
		if (!stop) { status=E_FAIL; return; }
		try { worker = std::thread([this] { Capture(); }); } catch (...) { status=E_OUTOFMEMORY; }
	}
	void Stop() { if (worker.joinable()) { SetEvent(stop.get()); worker.join(); } }
	~OwnedAudio() { Stop(); }
	void Export(const std::filesystem::path& wav, const std::filesystem::path& report, uint64_t born,
			int64_t first, int64_t last, std::ostream& timeline, const char* packetKind="process_audio_packet") {
		Stop();
		const auto frames = first > 0 && last > first ? FramesAt(last-first) : 0;
		std::vector<int16_t> aligned;
		int64_t writtenUntil=0, represented=0, nonSilent=0, peak=0, discontinuities=0, overlap=0;
		bool saved=false;
		if (SUCCEEDED(status) && !packets.empty() && frames > 0 && frames <= static_cast<int64_t>(budget)) {
			aligned.resize(static_cast<size_t>(frames)*Channels);
			for (const auto& p : packets) {
				// Reject wrong epochs rather than overflowing the conversion or inventing a sync point.
				const auto qpc=static_cast<int64_t>(p.qpc);
				if (qpc < first-4*Ticks || qpc > last+4*Ticks) { stage="outside_wgc_clock"; break; }
				const auto start=FramesAt(qpc-first), end=std::min(frames,start+p.frames);
				const auto trimmed=std::max<int64_t>({0,start,writtenUntil});
				if (end <= trimmed) continue;
				discontinuities += (p.flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0;
				overlap += trimmed-std::max<int64_t>(0,start);
				const auto count=end-trimmed;
				const auto* src=pcm.data()+p.sampleOffset+(trimmed-start)*Channels;
				std::memcpy(aligned.data()+trimmed*Channels,src,static_cast<size_t>(count)*4);
				for (int64_t i=0;i<count;++i) {
					const int v=std::max(std::abs(static_cast<int>(src[i*2])),std::abs(static_cast<int>(src[i*2+1])));
					nonSilent += v!=0; peak=std::max<int64_t>(peak,v);
				}
				timeline<<"{\"type\":\""<<packetKind<<"\",\"qpc100ns\":\""<<p.qpc<<"\",\"dequeuedQpc100ns\":\""<<p.dequeuedQpc<<"\",\"frames\":"<<p.frames
					<<",\"flags\":"<<p.flags<<",\"wavFrame\":"<<trimmed<<",\"writtenFrames\":"<<count<<"}\n";
				writtenUntil=end; represented+=count;
			}
			if (represented && std::string_view(stage)=="source_packets") {
				std::ofstream out(wav,std::ios::binary);
				const uint32_t size=static_cast<uint32_t>(frames)*4;
				const auto word=[&](uint16_t x){out.write(reinterpret_cast<const char*>(&x),2);};
				const auto dword=[&](uint32_t x){out.write(reinterpret_cast<const char*>(&x),4);};
				out.write("RIFF",4); dword(36+size); out.write("WAVEfmt ",8); dword(16); word(1); word(Channels);
				dword(hz); dword(hz*4); word(4); word(16); out.write("data",4); dword(size);
				out.write(reinterpret_cast<const char*>(aligned.data()),size); out.close(); saved=out.good();
				stage=saved?(nonSilent?"captured_nonzero_pcm":"captured_silence"):"wav_write_failed";
			} else if (!represented && std::string_view(stage)=="source_packets") stage="no_source_overlap";
		}
		std::ofstream r(report);
		r<<"{\"version\":1,\"mode\":\"include_target_process_tree\",\"pid\":"<<pid<<",\"creationFileTime\":\""<<born
			<<"\",\"sampleRate\":"<<hz<<",\"channels\":2,\"bits\":16,\"clock\":\"QPC_100ns\",\"firstWgc100ns\":\""<<first
			<<"\",\"lastWgc100ns\":\""<<last<<"\",\"packets\":"<<packets.size()<<",\"coveredFrames\":"<<represented
			<<",\"wavFrames\":"<<frames<<",\"paddedUnobservedFrames\":"<<(frames-represented)<<",\"overlapTrimmedFrames\":"<<overlap
			<<",\"discontinuities\":"<<discontinuities<<",\"nonzeroFrames\":"<<nonSilent<<",\"peak16\":"<<peak
			<<",\"status\":\""<<stage<<"\",\"hresult\":"<<static_cast<int32_t>(status)<<",\"muxedIntoMp4\":false,\"wavWritten\":"<<(saved?"true":"false")<<"}\n";
		r.close();
		if (!r) std::fputs("Optional process audio receipt could not be written.\n",stderr);
	}
};

int wmain(int argc, wchar_t** argv) try {
	if (argc==6 && std::wstring_view(argv[1])==L"--finish-binding-self-test") {
		const auto result=ReadFinishFrame(argv[2],Number(argv[3]),Number(argv[4]),Number(argv[5]));
		if (!result) throw std::runtime_error("no valid finish request in the offline test file");
		std::printf("Finish request independently bound to frame %llu; no video or game.\n",static_cast<unsigned long long>(result));
		return 0;
	}
	if (argc == 4 && std::wstring_view(argv[1]) == L"--codec-source-clock-test") {
		if (!std::wcscmp(argv[2],argv[3]) || std::filesystem::exists(argv[2]) || std::filesystem::exists(argv[3]))
			throw std::runtime_error("codec A/B requires two new output files");
		winrt::init_apartment();
		winrt::check_hresult(MFStartup(MF_VERSION));
		constexpr DWORD w=1280, h=800, pitch=w*4+32; // exercise an actual WGC encoder size and padding
		constexpr int64_t stamps[]{0, 458326, 901980, 1600000, 2780000, 3140000, 3670000,
			4940000, 5340000, 5710000, 6530000, 6900000};
		std::vector<BYTE> pixels(pitch*h);
		for (int trial=0; trial<2; ++trial) {
			VideoWriter writer(argv[2+trial],w,h,trial==1);
			for (size_t i=0; i<std::size(stamps); ++i) {
				for (DWORD y=0; y<h; ++y) for (DWORD x=0; x<w; ++x) {
					BYTE* p=pixels.data()+y*pitch+x*4;
					p[0]=x<w/2 ? 33 : 166;
					p[1]=y<h/2 ? 100 : 188;
					p[2]=static_cast<BYTE>(i*15);
					p[3]=255;
				}
				writer.Add(pixels.data(),pitch,stamps[i],i?stamps[i]-stamps[i-1]:333333ll);
			}
			writer.Close();
		}
		MFShutdown();
		std::puts("Wrote two 12-input codec samples with irregular timestamps. No WGC, audio, or game.");
		return 0;
	}
	if (argc == 3 && std::wstring_view(argv[1]) == L"--codec-self-test") {
		if (std::filesystem::exists(argv[2])) throw std::runtime_error("self-test will not overwrite output");
		winrt::init_apartment();
		winrt::check_hresult(MFStartup(MF_VERSION));
		VideoWriter test(argv[2], 64, 64);
		BYTE data[64 * 64 * 4]{};
		for (int i = 0; i < 12; ++i) {
			std::fill_n(data, sizeof(data), static_cast<BYTE>(16 * i));
			test.Add(data, 64 * 4, i * 333333ll, 333333);
		}
		test.Close();
		MFShutdown();
		std::puts("Media Foundation H264 sink wrote 12 synthetic frames; no capture, window or game.");
		return 0;
	}
	const bool returnBound = argc == 11 && std::wstring_view(argv[10]) == L"return-bound";
	if (argc != 10 && !returnBound) throw std::runtime_error("usage: recorder HWND PID FILETIME PREVIEW_HWND PREVIEW_PID PREVIEW_FILETIME SECONDS SESSION LABEL [return-bound]");
	const auto game = reinterpret_cast<HWND>(Number(argv[1]));
	const auto pid = static_cast<DWORD>(Number(argv[2]));
	const auto born = Number(argv[3]);
	const auto preview = reinterpret_cast<HWND>(Number(argv[4]));
	const auto previewPid = static_cast<DWORD>(Number(argv[5]));
	const auto previewBorn = Number(argv[6]);
	const auto seconds = Number(argv[7]);
	const std::filesystem::path home = argv[8];
	const std::wstring label = argv[9];
	if (label.empty() || label.size() > 32 || label.find_first_not_of(L"abcdefghijklmnopqrstuvwxyz0123456789-") != std::wstring::npos ||
		seconds < 3 || seconds > 20) throw std::runtime_error("invalid label or record length (3 to 20 seconds)");
	const auto path = home / (label + L".mp4"), partial = home / (label + L".partial.mp4"), ready = home / (label + L".video-ready.json");
	const auto timelinePath = home / (label + L".source-timeline.jsonl");
	const auto finishPath = home / (label + L".finish-request");
	const auto audioWav = home / (label + L".process-audio.wav"), audioReport = home / (label + L".process-audio.json");
	const auto compareWav = home / (label + L".process-audio-48000.wav"), compareReport = home / (label + L".process-audio-48000.json");
	wchar_t compareSetting[2]{};
	const bool compareSampleRates = GetEnvironmentVariableW(L"ISEKAI_ARENA_COMPARE_PCM_RATES",compareSetting,2)==1 && compareSetting[0]==L'1';
	if (std::filesystem::exists(audioWav) || std::filesystem::exists(audioReport)) throw std::runtime_error("existing audio artifact");
	if (compareSampleRates && (std::filesystem::exists(compareWav) || std::filesystem::exists(compareReport)))
		throw std::runtime_error("existing process audio comparison artifact");
	if (std::filesystem::exists(path) || std::filesystem::exists(partial) || std::filesystem::exists(ready) || std::filesystem::exists(timelinePath))
		throw std::runtime_error("recording will not overwrite an existing artifact");
	if (returnBound && std::filesystem::exists(finishPath)) throw std::runtime_error("stale return-bound capture request");
	winrt::init_apartment();
	if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) winrt::throw_last_error();
	const winrt::handle owner(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, pid));
	const winrt::handle watcher(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | SYNCHRONIZE, FALSE, previewPid));
	VerifyOwner(owner.get(), pid, born, game);
	VerifyOwner(watcher.get(), previewPid, previewBorn, preview);
	const auto bounds = VerifyClient(game);
	const auto width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
	if (!cap::GraphicsCaptureSession::IsSupported() || width < 320 || height < 240 || width > 3840 || height > 2160 || (width & 1) || (height & 1))
		throw std::runtime_error("unsupported WGC source or H264 dimensions");
	const VideoSize sourceSize{static_cast<UINT>(width), static_cast<UINT>(height)};
	const auto encodedSize = EncodingSize(sourceSize.width, sourceSize.height);
	if (encodedSize.width < 320 || encodedSize.height < 240) throw std::runtime_error("no supported exact-aspect encoded size");
	auto published = ReadMonitor(home, pid, game, preview);
	const auto factory = winrt::get_activation_factory<cap::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
	cap::GraphicsCaptureItem item{nullptr};
	winrt::check_hresult(factory->CreateForWindow(game, winrt::guid_of<cap::IGraphicsCaptureItem>(), winrt::put_abi(item)));
	const auto size = item.Size();
	if (size.Width != width || size.Height != height) throw std::runtime_error("WGC size does not cover the client");
	winrt::com_ptr<ID3D11Device> device;
	winrt::com_ptr<ID3D11DeviceContext> context;
	winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
	winrt::com_ptr<::IInspectable> dxgi;
	winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), dxgi.put()));
	const auto pool = cap::Direct3D11CaptureFramePool::CreateFreeThreaded(dxgi.as<wdx::Direct3D11::IDirect3DDevice>(),
		wdx::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
	const auto capture = pool.CreateCaptureSession(item);
	capture.IsCursorCaptureEnabled(false);
	struct MFGuard { MFGuard() { winrt::check_hresult(MFStartup(MF_VERSION)); } ~MFGuard() { MFShutdown(); } } mf;
	VideoWriter video(partial.c_str(), encodedSize.width, encodedSize.height);
	FullFrameScaler scaler(device.get(), sourceSize, encodedSize);
	std::ofstream timeline(timelinePath);
	if (!timeline) throw std::runtime_error("cannot open source timestamp sidecar");
	timeline << "{\"type\":\"source_timeline\",\"version\":1,\"pid\":" << pid << ",\"hwnd\":" << Number(argv[1])
		<< ",\"creationFileTime\":\"" << born << "\",\"sourceWidth\":" << width << ",\"sourceHeight\":" << height
		<< ",\"encodedWidth\":" << encodedSize.width << ",\"encodedHeight\":" << encodedSize.height
		<< ",\"sourceClock\":\"WGC_SystemRelativeTime_QPC_100ns\",\"continuityLimit100ns\":1500000,"
		"\"mp4PresentationClockMayDiffer\":true}\n";
	OwnedAudio ownedAudio(pid, static_cast<size_t>(seconds));
	std::optional<OwnedAudio> audioCompare;
	if (compareSampleRates) audioCompare.emplace(pid,static_cast<size_t>(seconds),48000);
	capture.StartCapture();
	int frames = 0, framesAcquired = 0, rateSkipped = 0, repeatedStamps = 0, gapsOverLimit = 0, missed30HzSlots = 0;
	double readbackMs = 0, maxReadbackMs = 0, totalEncoderMs = 0, maxEncoderMs = 0;
	int64_t first = 0, lastStamp = 0, lastSourceStamp = 0, gap = 0;
	auto lastSourcePoll = steady_clock::now(), lastLive = lastSourcePoll, nextGuard = lastSourcePoll;
	auto stopAt = lastSourcePoll + std::chrono::seconds(seconds + 2);
	constexpr int64_t kReturnTail100ns = 2400000; // retain real source frames after the witnessed return
	int64_t finishReadQpc = 0;
	uint64_t finishFrame = 0;
	bool endedOnReturn = false;
	const auto exportObservedAudio = [&] {
		if (!first || lastStamp <= first) return;
		try { ownedAudio.Export(audioWav,audioReport,born,first,lastStamp,timeline); }
		catch (...) { std::fputs("Optional process audio sidecar unavailable.\n", stderr); }
		if (audioCompare) {
			try { audioCompare->Export(compareWav,compareReport,born,first,lastStamp,timeline,"process_audio_packet_48000"); }
			catch (...) { std::fputs("Optional 48k process audio comparison unavailable.\n", stderr); }
		}
	};
	const auto writeDiagnostics = [&](const char* reason) {
		std::fprintf(stderr, "WGC reason=%s framesAcquired=%d encoded=%d rateSkipped=%d repeatedTimestamps=%d estimatedMissing30Hz=%d "
			"intervalsOver150ms=%d spanSeconds=%.6f requestedSeconds=%llu maxGapSeconds=%.6f source=%ldx%ld output=%ux%u "
			"readbackAvgMs=%.3f readbackMaxMs=%.3f sinkAvgMs=%.3f sinkMaxMs=%.3f\n",
			reason, framesAcquired, frames, rateSkipped, repeatedStamps, missed30HzSlots, gapsOverLimit,
			static_cast<double>(lastStamp - first) / 10000000.0, seconds, static_cast<double>(gap) / 10000000.0,
			width, height, encodedSize.width, encodedSize.height, readbackMs / std::max(1, frames), maxReadbackMs,
			totalEncoderMs / std::max(1, frames), maxEncoderMs);
		std::fflush(stderr);
		timeline << "{\"type\":\"capture_summary\",\"reason\":\"" << reason << "\",\"sinkSamples\":" << frames
			<< ",\"firstSource100ns\":\"" << first << "\",\"lastSource100ns\":\"" << lastStamp
			<< "\",\"maxGap100ns\":" << gap << ",\"intervalsOver150ms\":" << gapsOverLimit << "}\n";
		timeline.flush();
		if (!timeline) throw std::runtime_error("source timestamp sidecar could not be flushed");
	};
	while (steady_clock::now() < stopAt) {
		const auto now = steady_clock::now();
		if (now >= nextGuard) {
			VerifyOwner(owner.get(), pid, born, game);
			VerifyOwner(watcher.get(), previewPid, previewBorn, preview);
			const auto currentClient = VerifyClient(game);
			if (!EqualRect(&bounds, &currentClient)) throw std::runtime_error("game window moved or resized");
			const auto currentFrame = ReadMonitor(home, pid, game, preview);
			if (currentFrame > published) { published = currentFrame; lastLive = now; }
			if (now - lastLive > milliseconds(750)) throw std::runtime_error("same-scene visible monitor stopped advancing");
			nextGuard = now + milliseconds(160);
		}
		if (returnBound && first && !finishReadQpc) {
			finishFrame=ReadFinishFrame(finishPath,pid,born,static_cast<uint64_t>(first));
			if (finishFrame) {
				finishReadQpc=ReadQpcWallAnchor().qpc100ns;
				timeline << "{\"type\":\"capture_finish_requested\",\"returnFrame\":" << finishFrame
					<< ",\"observedQpc100ns\":\"" << finishReadQpc << "\",\"tail100ns\":" << kReturnTail100ns << "}\n";
			}
		}
		// A GPU readback or sink call can occupy the consumer while a fresh
		// compositor frame is already queued. Poll first; the source's timestamp,
		// not time spent encoding, decides visual continuity below.
		const auto frame = pool.TryGetNextFrame();
		const auto polledAt = steady_clock::now();
		const auto stamp = frame ? static_cast<int64_t>(frame.SystemRelativeTime().count()) : 0;
		if (frame) ++framesAcquired;
		if (!frame || stamp <= lastSourceStamp) {
			if (frame) ++repeatedStamps;
			const auto idleMs = duration<double, std::milli>(polledAt - lastSourcePoll).count();
			if (idleMs > (lastSourceStamp ? 420.0 : 1600.0)) {
				std::fprintf(stderr, "WGC source idleMs=%.3f lastSource100ns=%lld lastEncoded100ns=%lld\n", idleMs,
					static_cast<long long>(lastSourceStamp), static_cast<long long>(lastStamp));
				capture.Close(); pool.Close();
				// Keep only the game-owned PCM bracketed by frames that actually
				// arrived. This is diagnostic; a stalled recording still fails.
				exportObservedAudio();
				writeDiagnostics("source_stall");
				if (frames) {
					try { video.Close(); } catch (const winrt::hresult_error& e) {
						std::fprintf(stderr, "Unable to finalize partial evidence: 0x%08X\n", static_cast<unsigned>(e.code().value));
					}
				}
				throw std::runtime_error("no fresh complete WGC frames after polling capture pool");
			}
			std::this_thread::sleep_for(milliseconds(4)); continue;
		}
		if (frame.ContentSize().Width != width || frame.ContentSize().Height != height)
			throw std::runtime_error("capture frame does not cover the complete source");
		lastSourceStamp = stamp;
		lastSourcePoll = polledAt;
		if (frames && stamp - lastStamp < 300000) { ++rateSkipped; continue; }
		winrt::com_ptr<ID3D11Texture2D> image;
		winrt::check_hresult(frame.Surface().as<SurfaceAccess>()->GetInterface(__uuidof(ID3D11Texture2D), image.put_void()));
		if (!frames) {
			D3D11_TEXTURE2D_DESC desc{};
			image->GetDesc(&desc);
			if (desc.Width != static_cast<UINT>(width) || desc.Height != static_cast<UINT>(height) ||
				desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM) throw std::runtime_error("invalid window capture texture");
		}
		const auto submitAt = steady_clock::now();
		auto* staging = scaler.Readback(context.get(), image.get());
		D3D11_MAPPED_SUBRESOURCE mapped{};
		winrt::check_hresult(context->Map(staging, 0, D3D11_MAP_READ, 0, &mapped));
		const auto mappedAt = steady_clock::now();
		const double frameReadback = duration<double, std::milli>(mappedAt - submitAt).count();
		readbackMs += frameReadback; maxReadbackMs = std::max(maxReadbackMs, frameReadback);
		if (!frames) first = stamp;
		const auto elapsed = frames ? stamp - lastStamp : 333333;
		try { video.Add(static_cast<const BYTE*>(mapped.pData), mapped.RowPitch, stamp - first, elapsed); }
		catch (...) { context->Unmap(staging, 0); throw; }
		context->Unmap(staging, 0);
		const double encodeMs = duration<double, std::milli>(steady_clock::now() - mappedAt).count();
		totalEncoderMs += encodeMs; maxEncoderMs = std::max(maxEncoderMs, encodeMs);
		// Each line means a real WGC frame reached WriteSample successfully.
		// This is not a decoded MP4 PTS nor evidence that the MFT did not resample.
		timeline << "{\"type\":\"sink_input_sample\",\"index\":" << frames + 1 << ",\"sourceQpc100ns\":\"" << stamp
			<< "\",\"requestedPts100ns\":" << stamp - first << "}\n";
		if (!timeline) throw std::runtime_error("failed to append source timestamp after writing sample");
		if (!frames) {
			stopAt = now + std::chrono::seconds(seconds);
			const auto anchor = ReadQpcWallAnchor();
			timeline << "{\"type\":\"ready_clock_anchor\",\"qpc100ns\":\"" << anchor.qpc100ns << "\",\"utcFileTime\":\""
				<< anchor.utcFileTime << "\",\"bracket100ns\":" << anchor.bracket100ns << ",\"observableGameFrame\":" << published << "}\n";
			std::ofstream receipt(ready);
			receipt << "{\"ready\":true,\"pid\":" << pid << ",\"hwnd\":" << Number(argv[1]) << ",\"frame\":" << published
				<< ",\"firstSystem100ns\":\"" << first << "\",\"firstUtcFileTime\":\"" << anchor.utcFileTime
				<< "\",\"anchorQpc100ns\":\"" << anchor.qpc100ns << "\",\"anchorBracket100ns\":" << anchor.bracket100ns << '}';
			if (!receipt) throw std::runtime_error("cannot publish first frame readiness");
		}
		if (frames) {
			if (elapsed > 1500000) ++gapsOverLimit;
			missed30HzSlots += std::max(0, static_cast<int>((elapsed + 166666) / 333333 - 1));
		}
		++frames; gap = std::max(gap, elapsed); lastStamp = stamp;
		if (finishReadQpc && lastStamp>=finishReadQpc+kReturnTail100ns) { endedOnReturn=true; break; }
	}
	capture.Close(); pool.Close();
	VerifyOwner(owner.get(), pid, born, game); VerifyOwner(watcher.get(), previewPid, previewBorn, preview);
	(void)ReadMonitor(home, pid, game, preview);
	exportObservedAudio();
	const double spanSeconds = static_cast<double>(lastStamp - first) / 10000000.0;
	const double maxGapSeconds = static_cast<double>(gap) / 10000000.0;
	const auto completion = endedOnReturn ? "native_return_window_completed" : returnBound ? "native_return_window_incomplete" : "capture_window_completed";
	writeDiagnostics(completion);
	video.Close();
	const int64_t minimumSpan = returnBound ? 30000000 : static_cast<int64_t>(seconds - 1) * 10000000;
	if ((returnBound && !endedOnReturn) || frames < 15 || lastStamp-first<minimumSpan || gap>1500000)
		throw std::runtime_error("continuous coverage insufficient; finalized partial output is not an accepted clip");
	if (!MoveFileW(partial.c_str(), path.c_str())) winrt::throw_last_error();
	std::printf("{\"source\":\"wgc_owned_window_video_no_audio\",\"pid\":%lu,\"hwnd\":%llu,\"runCreatedFileTime\":\"%llu\","
		"\"width\":%ld,\"height\":%ld,\"encodedWidth\":%u,\"encodedHeight\":%u,\"frameCount\":%d,\"framesAcquired\":%d,"
		"\"rateSkipped\":%d,\"estimatedMissing30Hz\":%d,\"spanSeconds\":%.6f,\"firstSystem100ns\":\"%lld\",\"lastSystem100ns\":\"%lld\","
		"\"maxGapSeconds\":%.6f,\"lastUtcFileTime\":\"%llu\",\"sourceTimelineVersion\":1,\"processAudioSidecarVersion\":1,"
		"\"completion\":\"%s\",\"finishReturnFrame\":%llu,\"finishReadQpc100ns\":\"%lld\",\"finishTail100ns\":%lld}\n",
		pid, Number(argv[1]), born, width, height, encodedSize.width, encodedSize.height, frames, framesAcquired, rateSkipped,
		missed30HzSlots, spanSeconds, static_cast<long long>(first), static_cast<long long>(lastStamp), maxGapSeconds, NowFileTicks(),
		completion,static_cast<unsigned long long>(finishFrame),static_cast<long long>(finishReadQpc),static_cast<long long>(endedOnReturn?kReturnTail100ns:0));
	return 0;
} catch (const winrt::hresult_error& e) {
	std::fprintf(stderr, "owned window video failed (0x%08X): %s\n", static_cast<unsigned>(e.code().value), winrt::to_string(e.message()).c_str());
	return 1;
} catch (const std::exception& e) {
	std::fprintf(stderr, "owned window video failed: %s\n", e.what());
	return 1;
}
