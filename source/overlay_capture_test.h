#pragma once
// Integration test using the same window-capture API as OBS's WGC method.
// The captured HWND is the game parent, never the overlay itself.
#include <d3d11.h>
#include <dwmapi.h>
#include <windows.graphics.capture.interop.h>
#include <windows.graphics.directx.direct3d11.interop.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Graphics.Capture.h>
#include <winrt/Windows.Graphics.DirectX.Direct3D11.h>
#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "windowsapp.lib")

static void VerifyWindowCapture(HWND game, Gachinko::OverlayManager& mgr) {
    using namespace winrt;
    using namespace winrt::Windows::Graphics::Capture;
    using namespace winrt::Windows::Graphics::DirectX;
    using namespace winrt::Windows::Graphics::DirectX::Direct3D11;
    static const bool initialized = [] { init_apartment(apartment_type::multi_threaded); return true; }();
    (void)initialized;
    Require(GraphicsCaptureSession::IsSupported(), "WGC supported on test desktop");
    com_ptr<ID3D11Device> device;
    com_ptr<ID3D11DeviceContext> context;
    check_hresult(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
        D3D11_CREATE_DEVICE_BGRA_SUPPORT, nullptr, 0, D3D11_SDK_VERSION,
        device.put(), nullptr, context.put()));
    com_ptr<IInspectable> inspectable;
    check_hresult(CreateDirect3D11DeviceFromDXGIDevice(
        device.as<IDXGIDevice>().get(), inspectable.put()));
    auto interop = get_activation_factory<GraphicsCaptureItem, IGraphicsCaptureItemInterop>();
    GraphicsCaptureItem item{nullptr};
    check_hresult(interop->CreateForWindow(game, guid_of<GraphicsCaptureItem>(), put_abi(item)));

    auto saved = mgr.Settings();
    auto test = saved;
    test.innerColor = RGB(255, 0, 255);
    test.outlineColor = RGB(0, 0, 0);
    test.visible = true;
    mgr.ApplySettings(test, false);
    PumpMessages();
    DwmFlush();

    // Capture each state in a fresh session so a queued old frame cannot pass.
    auto countTextPixels = [&]() {
        auto pool = Direct3D11CaptureFramePool::CreateFreeThreaded(
            inspectable.as<IDirect3DDevice>(), DirectXPixelFormat::B8G8R8A8UIntNormalized, 2, item.Size());
        auto session = pool.CreateCaptureSession(item);
        session.IsCursorCaptureEnabled(false);
        session.StartCapture();
        Direct3D11CaptureFrame frame{nullptr};
        ULONGLONG start = GetTickCount64();
        while (!frame && GetTickCount64() - start < 5000) {
            PumpMessages();
            frame = pool.TryGetNextFrame();
            if (!frame) Sleep(10);
        }
        Require(frame != nullptr, "WGC delivered a parent-window frame");
        auto access = frame.Surface().as<::Windows::Graphics::DirectX::Direct3D11::IDirect3DDxgiInterfaceAccess>();
        com_ptr<ID3D11Texture2D> texture;
        check_hresult(access->GetInterface(__uuidof(ID3D11Texture2D), texture.put_void()));
        D3D11_TEXTURE2D_DESC desc{};
        texture->GetDesc(&desc);
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = desc.MiscFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        com_ptr<ID3D11Texture2D> staging;
        check_hresult(device->CreateTexture2D(&desc, nullptr, staging.put()));
        context->CopyResource(staging.get(), texture.get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        check_hresult(context->Map(staging.get(), 0, D3D11_MAP_READ, 0, &mapped));
        RECT parentRect{}, labelRect{};
        check_hresult(DwmGetWindowAttribute(game, DWMWA_EXTENDED_FRAME_BOUNDS, &parentRect, sizeof(parentRect)));
        GetWindowRect(mgr.OverlayWindow(), &labelRect);
        // WGC/DWM use physical pixels; SeedPlus intentionally retains the game's
        // DPI virtualization so existing 640x480 position settings are unchanged.
        POINT topLeft{labelRect.left, labelRect.top}, bottomRight{labelRect.right, labelRect.bottom};
        Require(LogicalToPhysicalPointForPerMonitorDPI(mgr.OverlayWindow(), &topLeft) &&
                LogicalToPhysicalPointForPerMonitorDPI(mgr.OverlayWindow(), &bottomRight), "convert capture bounds to pixels");
        labelRect = {topLeft.x, topLeft.y, bottomRight.x, bottomRight.y};
        int count = 0;
        for (int y = (std::max)(0L, labelRect.top - parentRect.top);
             y < (std::min)(LONG(desc.Height), labelRect.bottom - parentRect.top); ++y) {
            auto row = static_cast<const BYTE*>(mapped.pData) + y * mapped.RowPitch;
            for (int x = (std::max)(0L, labelRect.left - parentRect.left);
                 x < (std::min)(LONG(desc.Width), labelRect.right - parentRect.left); ++x) {
                const BYTE* p = row + x * 4;
                if (p[0] > 200 && p[1] < 80 && p[2] > 200) ++count;
            }
        }
        context->Unmap(staging.get(), 0);
        frame.Close();
        session.Close();
        pool.Close();
        return count;
    };
    Require(countTextPixels() > 100, "parent WGC frame contains rendered text pixels");
    test.visible = false;
    mgr.ApplySettings(test, false);
    PumpMessages();
    DwmFlush();
    Require(countTextPixels() == 0, "hidden text absent from parent WGC frame");
    mgr.ApplySettings(saved, false);
    puts("PASS: WGC parent-window capture contains text; hiding removes it");
}
