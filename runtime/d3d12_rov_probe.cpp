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
        // A machine may expose multiple hardware adapters. Prefer one that
        // actually supports ROV instead of failing on the first D3D12 device.
        ComPtr<ID3D12Device> candidate;
        hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                               IID_PPV_ARGS(&candidate));
        if (FAILED(hr)) {
            adapter.Reset();
            continue;
        }
        D3D12_FEATURE_DATA_D3D12_OPTIONS candidateOptions{};
        hr = candidate->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS,
                                            &candidateOptions, sizeof(candidateOptions));
        if (SUCCEEDED(hr) && candidateOptions.ROVsSupported) {
            device = candidate;
            break;
        }
        // Retain the first working D3D12 adapter for honest diagnostics if
        // none of the hardware adapters support the required feature.
        if (!device) {
            device = candidate;
            // Keep the adapter associated with the fallback device.
            ComPtr<IDXGIAdapter1> fallback = adapter;
            for (UINT j = i + 1; ; ++j) {
                ComPtr<IDXGIAdapter1> next;
                HRESULT enumHr = factory->EnumAdapters1(j, &next);
                if (enumHr == DXGI_ERROR_NOT_FOUND) break;
                if (FAILED(enumHr)) {
                    std::printf("DXGI_ENUM_FAILED 0x%08lx\n",
                                static_cast<unsigned long>(enumHr));
                    return EXIT_FAILURE;
                }
                DXGI_ADAPTER_DESC1 nextDesc{};
                if (FAILED(next->GetDesc1(&nextDesc)) ||
                    (nextDesc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
                ComPtr<ID3D12Device> nextDevice;
                if (FAILED(D3D12CreateDevice(next.Get(), D3D_FEATURE_LEVEL_11_0,
                                              IID_PPV_ARGS(&nextDevice)))) continue;
                D3D12_FEATURE_DATA_D3D12_OPTIONS nextOptions{};
                if (SUCCEEDED(nextDevice->CheckFeatureSupport(
                        D3D12_FEATURE_D3D12_OPTIONS, &nextOptions,
                        sizeof(nextOptions))) && nextOptions.ROVsSupported) {
                    adapter = next;
                    device = nextDevice;
                    break;
                }
            }
            if (device == candidate) adapter = fallback;
            break;
        }
        adapter.Reset();
    }
    if (!device) {
        std::puts("D3D12_HARDWARE_DEVICE_UNAVAILABLE");
        return EXIT_FAILURE;
    }
    // Report the selected hardware adapter and the budget visible to this process.
    // DXGI budgets are dynamic and are NOT a fixed Xbox UWP memory entitlement.
    DXGI_ADAPTER_DESC1 selected{};
    hr = adapter->GetDesc1(&selected);
    if (FAILED(hr)) {
        std::printf("DXGI_DESC_FAILED 0x%08lx\n", static_cast<unsigned long>(hr));
        return EXIT_FAILURE;
    }
    std::printf("ADAPTER vendor=0x%04x device=0x%04x dedicated_video_bytes=%llu shared_system_bytes=%llu\n",
                selected.VendorId, selected.DeviceId,
                static_cast<unsigned long long>(selected.DedicatedVideoMemory),
                static_cast<unsigned long long>(selected.SharedSystemMemory));
    ComPtr<IDXGIAdapter3> budgetAdapter;
    hr = adapter.As(&budgetAdapter);
    if (SUCCEEDED(hr)) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        hr = budgetAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
        if (SUCCEEDED(hr)) {
            std::printf("DXGI_LOCAL_BUDGET bytes=%llu usage=%llu available_reservation=%llu\n",
                        static_cast<unsigned long long>(info.Budget),
                        static_cast<unsigned long long>(info.CurrentUsage),
                        static_cast<unsigned long long>(info.AvailableForReservation));
        } else {
            std::printf("DXGI_BUDGET_UNAVAILABLE 0x%08lx\n", static_cast<unsigned long>(hr));
        }
    } else {
        std::printf("DXGI_ADAPTER3_UNAVAILABLE 0x%08lx\n", static_cast<unsigned long>(hr));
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
