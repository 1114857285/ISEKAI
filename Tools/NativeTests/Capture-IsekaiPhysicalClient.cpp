// Local artwork evidence. Captures exactly one explicitly owned HWND; this
// never captures the desktop and is not an AI Native FrameCapture layer.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#include <chrono>
#include <cstdio>
#include <stdexcept>
#include <string>
#include <thread>

namespace Capture = winrt::Windows::Graphics::Capture;
namespace WinDirectX = winrt::Windows::Graphics::DirectX;
using SurfaceAccess = ::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess;

static unsigned long long ReadDecimal(const wchar_t* text) {
	for (auto* p = text; *p; ++p) if (*p < L'0' || *p > L'9') throw std::runtime_error("invalid identity");
	const auto value = std::stoull(text);
	if (!value) throw std::runtime_error("missing identity");
	return value;
}

static RECT FullClient(HWND window, DWORD pid, unsigned long long creationTime) {
	DWORD owner = 0, cloaked = 0;
	GetWindowThreadProcessId(window, &owner);
	if (owner != pid || GetAncestor(window, GA_ROOT) != window || !IsWindowVisible(window) || IsIconic(window)) {
		throw std::runtime_error("source HWND is not this live top-level process window");
	}
	const auto process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!process) winrt::throw_last_error();
	FILETIME born{}, died{}, kernel{}, user{};
	const bool read = GetProcessTimes(process, &born, &died, &kernel, &user) != FALSE;
	CloseHandle(process);
	const auto observed = (static_cast<unsigned long long>(born.dwHighDateTime) << 32) | born.dwLowDateTime;
	if (!read || observed != creationTime) throw std::runtime_error("source process identity changed");
	RECT client{}, extended{};
	POINT origin{};
	MONITORINFO monitor{};
	monitor.cbSize = sizeof(monitor);
	winrt::check_hresult(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked)));
	if (cloaked || !GetClientRect(window, &client) || !ClientToScreen(window, &origin) ||
		!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONULL), &monitor)) {
		throw std::runtime_error("source client or physical monitor not visible");
	}
	OffsetRect(&client, origin.x, origin.y);
	winrt::check_hresult(DwmGetWindowAttribute(window, DWMWA_EXTENDED_FRAME_BOUNDS, &extended, sizeof(extended)));
	if (!EqualRect(&client, &monitor.rcMonitor) || !EqualRect(&client, &extended)) {
		throw std::runtime_error("source must be a borderless physical-display fullscreen client");
	}
	return client;
}

static void SavePng(const wchar_t* path, const D3D11_TEXTURE2D_DESC& desc, const D3D11_MAPPED_SUBRESOURCE& mapped) {
	winrt::com_ptr<IWICImagingFactory> factory;
	winrt::check_hresult(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put())));
	winrt::com_ptr<IWICStream> stream;
	winrt::check_hresult(factory->CreateStream(stream.put()));
	winrt::check_hresult(stream->InitializeFromFilename(path, GENERIC_WRITE));
	winrt::com_ptr<IWICBitmapEncoder> encoder;
	winrt::check_hresult(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put()));
	winrt::check_hresult(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache));
	winrt::com_ptr<IWICBitmapFrameEncode> picture;
	winrt::check_hresult(encoder->CreateNewFrame(picture.put(), nullptr));
	winrt::check_hresult(picture->Initialize(nullptr));
	winrt::check_hresult(picture->SetSize(desc.Width, desc.Height));
	auto format = GUID_WICPixelFormat32bppBGRA;
	winrt::check_hresult(picture->SetPixelFormat(&format));
	if (!IsEqualGUID(format, GUID_WICPixelFormat32bppBGRA)) throw std::runtime_error("PNG changed format");
	winrt::check_hresult(picture->WritePixels(desc.Height, mapped.RowPitch, mapped.RowPitch * desc.Height,
		static_cast<BYTE*>(mapped.pData)));
	winrt::check_hresult(picture->Commit());
	winrt::check_hresult(encoder->Commit());
}

int wmain(int argc, wchar_t** argv) try {
	if (argc != 5) throw std::runtime_error("usage: capture HWND PID PROCESS_CREATION_FILETIME OUTPUT.png");
	if (!SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)) winrt::throw_last_error();
	winrt::init_apartment();
	const auto hwndValue = ReadDecimal(argv[1]);
	const auto pidValue = ReadDecimal(argv[2]);
	if (pidValue > MAXDWORD) throw std::runtime_error("invalid process id");
	const auto window = reinterpret_cast<HWND>(static_cast<UINT_PTR>(hwndValue));
	const auto pid = static_cast<DWORD>(pidValue);
	const auto born = ReadDecimal(argv[3]);
	const auto bounds = FullClient(window, pid, born);
	const auto width = bounds.right - bounds.left, height = bounds.bottom - bounds.top;
	if (width <= 0 || height <= 0 || width > 8192 || height > 8192) throw std::runtime_error("unsupported client dimensions");
	if (!Capture::GraphicsCaptureSession::IsSupported()) throw std::runtime_error("Windows Graphics Capture unavailable");

	const auto itemFactory = winrt::get_activation_factory<Capture::GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
	Capture::GraphicsCaptureItem item{nullptr};
	winrt::check_hresult(itemFactory->CreateForWindow(window, winrt::guid_of<Capture::IGraphicsCaptureItem>(), winrt::put_abi(item)));
	const auto size = item.Size();
	if (size.Width != width || size.Height != height) throw std::runtime_error("window capture size is not the full physical client");
	winrt::com_ptr<ID3D11Device> device;
	winrt::com_ptr<ID3D11DeviceContext> context;
	winrt::check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
		nullptr, 0, D3D11_SDK_VERSION, device.put(), nullptr, context.put()));
	winrt::com_ptr<::IInspectable> bridge;
	winrt::check_hresult(CreateDirect3D11DeviceFromDXGIDevice(device.as<IDXGIDevice>().get(), bridge.put()));
	const auto pool = Capture::Direct3D11CaptureFramePool::CreateFreeThreaded(
		bridge.as<WinDirectX::Direct3D11::IDirect3DDevice>(), WinDirectX::DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, size);
	const auto session = pool.CreateCaptureSession(item);
	session.IsCursorCaptureEnabled(false);
	session.StartCapture();
	Capture::Direct3D11CaptureFrame frame{nullptr};
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
	while (!(frame = pool.TryGetNextFrame()) && std::chrono::steady_clock::now() < deadline) {
		std::this_thread::sleep_for(std::chrono::milliseconds(16));
	}
	if (!frame || frame.ContentSize().Width != width || frame.ContentSize().Height != height) {
		throw std::runtime_error("no fresh, exact-size window capture");
	}
	const auto newBounds = FullClient(window, pid, born);
	if (!EqualRect(&bounds, &newBounds)) throw std::runtime_error("client moved during capture");
	winrt::com_ptr<ID3D11Texture2D> pixels;
	const auto surface = frame.Surface().as<SurfaceAccess>();
	winrt::check_hresult(surface->GetInterface(__uuidof(ID3D11Texture2D), pixels.put_void()));
	D3D11_TEXTURE2D_DESC desc{};
	pixels->GetDesc(&desc);
	if (desc.Width != static_cast<UINT>(width) || desc.Height != static_cast<UINT>(height) ||
		desc.Format != DXGI_FORMAT_B8G8R8A8_UNORM) throw std::runtime_error("capture texture does not match full client");
	desc.BindFlags = desc.MiscFlags = 0;
	desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
	desc.Usage = D3D11_USAGE_STAGING;
	winrt::com_ptr<ID3D11Texture2D> staging;
	winrt::check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
	context->CopyResource(staging.get(), pixels.get());
	D3D11_MAPPED_SUBRESOURCE mapped{};
	winrt::check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
	const std::wstring temporary = std::wstring(argv[4]) + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
	try {
		SavePng(temporary.c_str(), desc, mapped);
		if (!MoveFileW(temporary.c_str(), argv[4])) winrt::throw_last_error();
	} catch (...) {
		context->Unmap(staging.get(), 0);
		DeleteFileW(temporary.c_str());
		throw;
	}
	context->Unmap(staging.get(), 0);
	std::printf("{\"source\":\"windows_graphics_capture_single_window\",\"hwnd\":%llu,\"pid\":%lu,"
		"\"creationFileTime\":\"%llu\",\"width\":%ld,\"height\":%ld,\"left\":%ld,\"top\":%ld,\"systemRelative100ns\":%lld}\n",
		hwndValue, pid, born, width, height, bounds.left, bounds.top, static_cast<long long>(frame.SystemRelativeTime().count()));
	return 0;
} catch (const winrt::hresult_error& e) {
	std::fprintf(stderr, "physical client capture failed (0x%08X): %s\n", static_cast<unsigned>(e.code().value), winrt::to_string(e.message()).c_str());
	return 1;
} catch (const std::exception& e) {
	std::fprintf(stderr, "physical client capture failed: %s\n", e.what());
	return 1;
}
