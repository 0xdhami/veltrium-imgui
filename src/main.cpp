#include "host.hpp"
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <shellapi.h>
#include <wincodec.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <cwchar>
#include <fstream>
#include <iomanip>
#include <string>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;

constexpr wchar_t className[] = L"VELTRIUM.ImGui";
constexpr int captureFrames = 120;
constexpr int warmupFrames = 32;
constexpr int measuredFrames = 240;
enum class Mode { interactive, capture, benchmark };

LRESULT CALLBACK windowProc(HWND window, UINT message, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(window, message, wParam, lParam))
        return 1;
    if (message == WM_CLOSE || message == WM_DESTROY) {
        PostQuitMessage(0);
        return 0;
    }
    if (message == WM_SYSCOMMAND && (wParam & 0xfff0) == SC_KEYMENU)
        return 0;
    if (message == WM_DPICHANGED && (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION)) {
        const auto& r = *reinterpret_cast<const RECT*>(lParam);
        SetWindowPos(window, nullptr, r.left, r.top, r.right - r.left, r.bottom - r.top,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    return DefWindowProcW(window, message, wParam, lParam);
}

void toggleFullscreen(HWND window) {
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &monitor))
        return;
    const bool fullscreen = (GetWindowLongW(window, GWL_STYLE) & WS_CAPTION) != 0;
    if (IsZoomed(window))
        ShowWindow(window, SW_RESTORE);
    RECT r = monitor.rcMonitor;
    if (!fullscreen) {
        RECT frame{0, 0, 1280, 800};
        AdjustWindowRectExForDpi(&frame, WS_OVERLAPPEDWINDOW, FALSE, 0, GetDpiForWindow(window));
        const RECT& work = monitor.rcWork;
        const LONG w = std::min(frame.right - frame.left, work.right - work.left);
        const LONG h = std::min(frame.bottom - frame.top, work.bottom - work.top);
        r.left = (work.left + work.right - w) / 2;
        r.top = (work.top + work.bottom - h) / 2;
        r.right = r.left + w;
        r.bottom = r.top + h;
    }
    const DWORD style = fullscreen ? WS_POPUP : WS_OVERLAPPEDWINDOW;
    SetWindowLongPtrW(window, GWL_STYLE, static_cast<LONG_PTR>(style | WS_VISIBLE));
    SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, SWP_FRAMECHANGED);
}

bool savePng(const wchar_t* path, UINT width, UINT height, const D3D11_MAPPED_SUBRESOURCE& pixels) {
    ComPtr<IWICImagingFactory> factory;
    ComPtr<IWICStream> stream;
    ComPtr<IWICBitmapEncoder> encoder;
    ComPtr<IWICBitmapFrameEncode> frame;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    return SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(&factory))) &&
           SUCCEEDED(factory->CreateStream(&stream)) &&
           SUCCEEDED(stream->InitializeFromFilename(path, GENERIC_WRITE)) &&
           SUCCEEDED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, &encoder)) &&
           SUCCEEDED(encoder->Initialize(stream.Get(), WICBitmapEncoderNoCache)) &&
           SUCCEEDED(encoder->CreateNewFrame(&frame, nullptr)) &&
           SUCCEEDED(frame->Initialize(nullptr)) &&
           SUCCEEDED(frame->SetSize(width, height)) &&
           SUCCEEDED(frame->SetPixelFormat(&format)) && format == GUID_WICPixelFormat32bppBGRA &&
           SUCCEEDED(frame->WritePixels(height, pixels.RowPitch, height * pixels.RowPitch,
                                        static_cast<BYTE*>(pixels.pData))) &&
           SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

struct Renderer {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    UINT width = 0;
    UINT height = 0;
    UINT swapFlags = 0;
    HANDLE frameSlot = nullptr;
    bool hardware = false;

    Renderer() = default;
    Renderer(const Renderer&) = delete;
    Renderer& operator=(const Renderer&) = delete;
    ~Renderer() {
        if (frameSlot)
            CloseHandle(frameSlot);
    }

    bool create(HWND window, UINT w, UINT h, bool interactive) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Width = w;
        desc.BufferDesc.Height = h;
        desc.BufferDesc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.BufferCount = 2;
        desc.OutputWindow = window;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        const auto tryCreate = [&](D3D_DRIVER_TYPE driver, UINT flags) {
            desc.Flags = flags;
            return SUCCEEDED(D3D11CreateDeviceAndSwapChain(nullptr, driver, nullptr,
                D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION, &desc,
                &swap, &device, nullptr, &context));
        };
        for (auto driver : {D3D_DRIVER_TYPE_HARDWARE, D3D_DRIVER_TYPE_WARP}) {
            // Prefer the hardware adapter even if a driver lacks waitable flip chains.
            if ((!interactive || !tryCreate(driver, DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT)) &&
                !tryCreate(driver, 0))
                continue;
            swapFlags = desc.Flags;
            hardware = driver == D3D_DRIVER_TYPE_HARDWARE;
            if (swapFlags & DXGI_SWAP_CHAIN_FLAG_FRAME_LATENCY_WAITABLE_OBJECT) {
                ComPtr<IDXGISwapChain2> chain;
                if (SUCCEEDED(swap.As(&chain)) && SUCCEEDED(chain->SetMaximumFrameLatency(1)))
                    frameSlot = chain->GetFrameLatencyWaitableObject();
            } else if (interactive) {
                ComPtr<IDXGIDevice1> dxgi;
                if (SUCCEEDED(device.As(&dxgi)))
                    dxgi->SetMaximumFrameLatency(1);
            }
            ComPtr<IDXGIFactory> factory;
            if (SUCCEEDED(swap->GetParent(IID_PPV_ARGS(&factory))))
                factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
            return resize(w, h);
        }
        return false;
    }

    bool resize(UINT w, UINT h) {
        if (w == width && h == height)
            return true;
        if (target) {
            context->OMSetRenderTargets(0, nullptr, nullptr);
            target.Reset();
            if (FAILED(swap->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, swapFlags)))
                return false;
        }
        width = w;
        height = h;
        ComPtr<ID3D11Texture2D> buffer;
        return SUCCEEDED(swap->GetBuffer(0, IID_PPV_ARGS(&buffer))) &&
               SUCCEEDED(device->CreateRenderTargetView(buffer.Get(), nullptr, &target));
    }

    void draw() const {
        constexpr float clear[] = {0.f, 0.f, 0.f, 1.f};
        context->OMSetRenderTargets(1, target.GetAddressOf(), nullptr);
        context->ClearRenderTargetView(target.Get(), clear);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    }

    bool capture(const wchar_t* path) const {
        ComPtr<ID3D11Texture2D> buffer;
        if (FAILED(swap->GetBuffer(0, IID_PPV_ARGS(&buffer))))
            return false;
        D3D11_TEXTURE2D_DESC desc{};
        buffer->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        desc.BindFlags = desc.MiscFlags = 0;
        ComPtr<ID3D11Texture2D> staging;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, &staging)))
            return false;
        context->CopyResource(staging.Get(), buffer.Get());
        D3D11_MAPPED_SUBRESOURCE pixels{};
        if (FAILED(context->Map(staging.Get(), 0, D3D11_MAP_READ, 0, &pixels)))
            return false;
        const bool ok = savePng(path, width, height, pixels);
        context->Unmap(staging.Get(), 0);
        return ok;
    }
};

bool pumpMessages() {
    MSG msg{};
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
        if (msg.message == WM_QUIT)
            return false;
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return true;
}

bool waitForGpu(ID3D11DeviceContext* context, ID3D11Query* fence, Clock::time_point deadline) {
    context->End(fence);
    context->Flush();
    while (Clock::now() < deadline) {
        BOOL done = FALSE;
        const HRESULT hr = context->GetData(fence, &done, sizeof(done), D3D11_ASYNC_GETDATA_DONOTFLUSH);
        if (FAILED(hr))
            return false;
        if (hr == S_OK && done)
            return true;
        SwitchToThread();
    }
    return false;
}

const wchar_t* renderHidden(const Renderer& renderer, Mode mode, const std::wstring& path) {
    const bool benchmark = mode == Mode::benchmark;
    const int total = benchmark ? warmupFrames + measuredFrames : captureFrames;
    const auto deadline = Clock::now() + std::chrono::seconds(45);
    const D3D11_QUERY_DESC desc{D3D11_QUERY_EVENT, 0};
    ComPtr<ID3D11Query> fence;
    if (benchmark && FAILED(renderer.device->CreateQuery(&desc, &fence)))
        return L"Could not create the GPU completion query.";
    Clock::time_point start{};
    for (int i = 0; i < total; ++i) {
        if (!pumpMessages() || Clock::now() >= deadline)
            return L"Offscreen rendering interrupted or timed out.";
        if (benchmark && i == warmupFrames) {
            if (!waitForGpu(renderer.context.Get(), fence.Get(), deadline))
                return L"GPU warmup failed or timed out.";
            start = Clock::now();
        }

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(renderer.width), static_cast<float>(renderer.height));
        if (!benchmark)
            io.DeltaTime = 1.f / 60.f;
        ImGui::NewFrame();
        veltrium::frame();
        ImGui::Render();
        renderer.draw();
    }
    if (!benchmark)
        return renderer.capture(path.c_str()) ? nullptr : L"Unable to write the capture PNG.";

    // Time a whole pipelined batch, including its final GPU work, without frame pacing.
    if (!waitForGpu(renderer.context.Get(), fence.Get(), deadline))
        return L"GPU benchmark failed or timed out.";
    const double elapsed = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
    const double mean = elapsed / measuredFrames;
    std::ofstream stats(path.c_str());
    stats << "mode=offscreen_no_present\n"
          << "driver=" << (renderer.hardware ? "hardware" : "WARP") << '\n'
          << "resolution=" << renderer.width << 'x' << renderer.height << '\n'
          << "warmup_frames=" << warmupFrames << '\n'
          << "measured_frames=" << measuredFrames << '\n'
          << std::fixed << std::setprecision(4)
          << "elapsed_ms=" << elapsed << '\n'
          << "mean_frame_ms=" << mean << '\n'
          << "throughput_fps=" << 1000.0 / mean << '\n';
    stats.close();
    return stats ? nullptr : L"Unable to write the benchmark report.";
}

const wchar_t* renderLoop(HWND window, Renderer& renderer) {
    bool occluded = false;
    bool ready = false;
    while (pumpMessages()) {
        RECT client{};
        if (!GetClientRect(window, &client))
            return L"Could not read the window dimensions.";
        const bool minimized = IsIconic(window) || client.right <= 0 || client.bottom <= 0;
        if (!minimized && occluded) {
            const HRESULT status = renderer.swap->Present(0, DXGI_PRESENT_TEST);
            if (FAILED(status))
                return L"Direct3D could not resume presentation.";
            occluded = status == DXGI_STATUS_OCCLUDED;
        }
        if (minimized || occluded) {
            MsgWaitForMultipleObjectsEx(0, nullptr, 100, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        if (renderer.frameSlot && !ready) {
            // Drain input again after acquiring the slot, including on the first frame.
            const DWORD wait = MsgWaitForMultipleObjectsEx(1, &renderer.frameSlot, 250,
                                                            QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            if (wait == WAIT_FAILED)
                return L"Could not wait for the next display frame.";
            // After a display change the last presentation may have been discarded.
            // Probe visibility before submitting a fresh frame to restart the queue.
            occluded = wait == WAIT_TIMEOUT;
            ready = wait == WAIT_OBJECT_0 || occluded;
            continue;
        }
        if (!renderer.resize(static_cast<UINT>(client.right), static_cast<UINT>(client.bottom)))
            return L"Unable to resize the Direct3D back buffer.";
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) &&
            !veltrium::escape() && !ImGui::GetIO().WantTextInput) {
            ImGui::EndFrame();
            return nullptr;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_F11, false))
            toggleFullscreen(window);
        veltrium::frame();
        ImGui::Render();
        renderer.draw();
        if (veltrium::closeRequested()) return nullptr;
        const HRESULT result = renderer.swap->Present(1, 0);
        if (FAILED(result))
            return L"Direct3D could not present a frame.";
        occluded = result == DXGI_STATUS_OCCLUDED;
        ready = false;
    }
    return nullptr;
}

const wchar_t* run(HWND window, UINT width, UINT height, Mode mode, const std::wstring& path) {
    Renderer renderer;
    if (!renderer.create(window, width, height, mode == Mode::interactive))
        return L"Unable to initialize Direct3D 11.";
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    const bool platform = ImGui_ImplWin32_Init(window);
    const bool backend = platform && ImGui_ImplDX11_Init(renderer.device.Get(), renderer.context.Get());
    const wchar_t* error = L"Unable to initialize Dear ImGui.";
    if (backend) {
        if (veltrium::initialize(renderer.device.Get())) {
            if (mode == Mode::interactive) {
                ShowWindow(window, SW_SHOW);
                error = renderLoop(window, renderer);
            } else {
                error = renderHidden(renderer, mode, path);
            }
        } else {
            error = L"Unable to load the menu resources.";
        }
        veltrium::shutdown();
        ImGui_ImplDX11_Shutdown();
    }
    if (platform)
        ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    return error;
}

int captureSize(const wchar_t* name, int fallback) {
    wchar_t value[16]{};
    const DWORD count = GetEnvironmentVariableW(name, value, 16);
    if (count == 0)
        return fallback;
    if (count >= 16)
        return 0;
    wchar_t* end = nullptr;
    const long pixels = std::wcstol(value, &end, 10);
    return (*end == 0 && pixels >= 1 && pixels <= 8192) ? static_cast<int>(pixels) : 0;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    int count = 0;
    auto args = CommandLineToArgvW(GetCommandLineW(), &count);
    if (!args)
        return 1;
    Mode mode = Mode::interactive;
    std::wstring path;
    if (count == 3) {
        if (std::wcscmp(args[1], L"--capture") == 0)
            mode = Mode::capture;
        else if (std::wcscmp(args[1], L"--benchmark") == 0)
            mode = Mode::benchmark;
        if (mode != Mode::interactive)
            path = args[2];
    }
    LocalFree(args);
    if (count != 1 && path.empty())
        return 2;

    ImGui_ImplWin32_EnableDpiAwareness();
    const int width = mode == Mode::capture ? captureSize(L"VELTRIUM_WIDTH", 1920) : GetSystemMetrics(SM_CXSCREEN);
    const int height = mode == Mode::capture ? captureSize(L"VELTRIUM_HEIGHT", 1080) : GetSystemMetrics(SM_CYSCREEN);
    if (width <= 0 || height <= 0)
        return 2;
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)))
        return 1;
    WNDCLASSW wc{};
    wc.lpfnWndProc = windowProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = className;
    const wchar_t* error = L"Unable to create the application window.";
    if (RegisterClassW(&wc)) {
        HWND window = CreateWindowExW(0, className, L"Veltrium", WS_POPUP, 0, 0, width, height,
                                      nullptr, nullptr, instance, nullptr);
        if (window) {
            error = run(window, static_cast<UINT>(width), static_cast<UINT>(height), mode, path);
            DestroyWindow(window);
        }
        UnregisterClassW(className, instance);
    }
    CoUninitialize();
    if (error) {
        if (path.empty())
            MessageBoxW(nullptr, error, L"Veltrium", MB_ICONERROR | MB_OK);
        else
            OutputDebugStringW(error);
        return 1;
    }
    return 0;
}
