// Standalone D3D12 feature probe. This is NOT a Web of Shadows renderer.
// Build with the public Windows SDK; run on the actual target to establish capabilities.
#if !defined(_WIN32)
#error This probe requires Windows and the public Windows SDK
#endif
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
using Microsoft::WRL::ComPtr;

int main() {
    ComPtr<IDXGIFactory6> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) {
        std::printf("DXGI_FACTORY_FAILED 0x%08lx\n", static_cast<unsigned long>(hr));
        return EXIT_FAILURE;
    }
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    for (UINT i = 0; ; ++i) {
        adapter.Reset();
        hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) {
            std::printf("DXGI_ENUM_FAILED 0x%08lx\n", static_cast<unsigned long>(hr));
            return EXIT_FAILURE;
        }
        DXGI_ADAPTER_DESC1 desc{};
        if (FAILED(adapter->GetDesc1(&desc)) || (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) {
            adapter.Reset();
            continue;
        }
        hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device));
        if (SUCCEEDED(hr)) break;
        adapter.Reset();
    }
    if (!device) {
        std::puts("D3D12_HARDWARE_DEVICE_UNAVAILABLE");
        return EXIT_FAILURE;
    }
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    hr = device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    if (FAILED(hr)) {
        std::printf("D3D12_OPTIONS_FAILED 0x%08lx\n", static_cast<unsigned long>(hr));
        return EXIT_FAILURE;
    }
    std::printf("D3D12_DEVICE_OK ROV=%s\n",
                options.ROVsSupported ? "YES" : "NO");
    // ROV is a required capability for the candidate Xenos renderer; absence is a gate failure.
    return options.ROVsSupported ? EXIT_SUCCESS : EXIT_FAILURE;
}
