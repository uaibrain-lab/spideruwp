// D3D12 command submission smoke test. No game assets or proprietary SDK.
// A successful fence wait proves a real command list reached the GPU queue,
// not that Web of Shadows renders or that Xbox UWP is compatible.
#if !defined(_WIN32)
#error Windows SDK required
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
using Microsoft::WRL::ComPtr;
// UWP has no reliable stdout console. Mirror every diagnostic to the debugger.
// Fixed-size stack buffer: no logging allocations inside failure paths.
static void diagnostic(const char* format, ...) {
    char message[512]{};
    va_list args;
    va_start(args, format);
    const int count = vsnprintf(message, sizeof(message), format, args);
    va_end(args);
    if (count < 0) return;
    message[sizeof(message) - 1] = '\0';
    // The AppContainer host reports through the debugger, not a console stream.
#ifndef WOS_D3D12_NO_DESKTOP_MAIN
    std::fputs(message, stdout);
#endif
    OutputDebugStringA(message);
}
static int fail(const char* step, HRESULT hr) {
    diagnostic("%s_FAILED 0x%08lx\n", step, static_cast<unsigned long>(hr));
    return EXIT_FAILURE;
}
// Callable from a UWP AppContainer entrypoint without a console main.
int wos_d3d12_execution_smoke() {
    ComPtr<IDXGIFactory6> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return fail("DXGI_FACTORY", hr);
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    ComPtr<IDXGIAdapter1> fallbackAdapter;
    ComPtr<ID3D12Device> fallbackDevice;
    for (UINT i = 0;; ++i) {
        ComPtr<IDXGIAdapter1> candidateAdapter;
        hr = factory->EnumAdapters1(i, &candidateAdapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) return fail("DXGI_ENUM", hr);
        DXGI_ADAPTER_DESC1 desc{};
        hr = candidateAdapter->GetDesc1(&desc);
        if (FAILED(hr)) return fail("DXGI_DESC", hr);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        ComPtr<ID3D12Device> candidateDevice;
        hr = D3D12CreateDevice(candidateAdapter.Get(), D3D_FEATURE_LEVEL_11_0,
                               IID_PPV_ARGS(&candidateDevice));
        if (FAILED(hr)) continue;
        D3D12_FEATURE_DATA_D3D12_OPTIONS candidateOptions{};
        hr = candidateDevice->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS,
                                                   &candidateOptions, sizeof(candidateOptions));
        if (SUCCEEDED(hr) && candidateOptions.ROVsSupported) {
            adapter = candidateAdapter;
            device = candidateDevice;
            break;
        }
        if (!fallbackDevice) {
            fallbackAdapter = candidateAdapter;
            fallbackDevice = candidateDevice;
        }
    }
    if (!device) {
        adapter = fallbackAdapter;
        device = fallbackDevice;
    }
    if (!device) {
        diagnostic("D3D12_HARDWARE_DEVICE_UNAVAILABLE\n");
        return EXIT_FAILURE;
    }
    // Query ROV and dynamic memory budget on the *same* hardware adapter used
    // for actual GPU execution, including when called from the UWP host.
    D3D12_FEATURE_DATA_D3D12_OPTIONS options{};
    hr = device->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS, &options, sizeof(options));
    if (FAILED(hr)) return fail("D3D12_OPTIONS", hr);
    diagnostic("D3D12_ROV_SUPPORTED=%s\n", options.ROVsSupported ? "YES" : "NO");
    ComPtr<IDXGIAdapter3> budgetAdapter;
    hr = adapter.As(&budgetAdapter);
    if (SUCCEEDED(hr)) {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        hr = budgetAdapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info);
        if (SUCCEEDED(hr)) {
            diagnostic("DXGI_LOCAL_BUDGET bytes=%llu usage=%llu\n",
                static_cast<unsigned long long>(info.Budget),
                static_cast<unsigned long long>(info.CurrentUsage));
        } else {
            diagnostic("DXGI_BUDGET_UNAVAILABLE 0x%08lx\n", static_cast<unsigned long>(hr));
        }
    } else {
        diagnostic("DXGI_ADAPTER3_UNAVAILABLE 0x%08lx\n", static_cast<unsigned long>(hr));
    }
    D3D12_COMMAND_QUEUE_DESC queueDesc{};
    queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
    ComPtr<ID3D12CommandQueue> queue;
    hr = device->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue));
    if (FAILED(hr)) return fail("CREATE_QUEUE", hr);
    ComPtr<ID3D12CommandAllocator> allocator;
    hr = device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
                                         IID_PPV_ARGS(&allocator));
    if (FAILED(hr)) return fail("CREATE_ALLOCATOR", hr);
    ComPtr<ID3D12GraphicsCommandList> list;
    hr = device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT,
                                   allocator.Get(), nullptr, IID_PPV_ARGS(&list));
    if (FAILED(hr)) return fail("CREATE_LIST", hr);
    // Exercise actual GPU memory transfer: upload -> default heap -> readback.
    // This tests command recording, resource transitions, execution and CPU visibility.
    constexpr UINT64 kBytes = 256;
    D3D12_HEAP_PROPERTIES uploadHeap{};
    uploadHeap.Type = D3D12_HEAP_TYPE_UPLOAD;
    D3D12_HEAP_PROPERTIES defaultHeap{};
    defaultHeap.Type = D3D12_HEAP_TYPE_DEFAULT;
    D3D12_HEAP_PROPERTIES readbackHeap{};
    readbackHeap.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC bufferDesc{};
    bufferDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bufferDesc.Width = kBytes;
    bufferDesc.Height = 1;
    bufferDesc.DepthOrArraySize = 1;
    bufferDesc.MipLevels = 1;
    bufferDesc.SampleDesc.Count = 1;
    bufferDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> upload, gpu, readback;
    hr = device->CreateCommittedResource(&uploadHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_GENERIC_READ, nullptr, IID_PPV_ARGS(&upload));
    if (FAILED(hr)) return fail("UPLOAD_RESOURCE", hr);
    hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&gpu));
    if (FAILED(hr)) return fail("GPU_RESOURCE", hr);
    hr = device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE, &bufferDesc,
            D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback));
    if (FAILED(hr)) return fail("READBACK_RESOURCE", hr);
    void* mapped = nullptr;
    hr = upload->Map(0, nullptr, &mapped);
    if (FAILED(hr)) return fail("UPLOAD_MAP", hr);
    for (UINT64 i = 0; i < kBytes; ++i)
        static_cast<unsigned char*>(mapped)[i] = static_cast<unsigned char>((i * 37u + 11u) & 255u);
    D3D12_RANGE written{0, static_cast<SIZE_T>(kBytes)};
    upload->Unmap(0, &written);
    list->CopyBufferRegion(gpu.Get(), 0, upload.Get(), 0, kBytes);
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = gpu.Get();
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    list->ResourceBarrier(1, &barrier);
    list->CopyBufferRegion(readback.Get(), 0, gpu.Get(), 0, kBytes);
    // Offscreen render target: clear to opaque red and copy the texture to a
    // CPU-readable buffer. This exercises a graphics render-target operation,
    // not merely buffer copies. No swap chain or game assets are involved.
    constexpr UINT kWidth = 16;
    constexpr UINT kHeight = 16;
    D3D12_RESOURCE_DESC textureDesc{};
    textureDesc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    textureDesc.Width = kWidth;
    textureDesc.Height = kHeight;
    textureDesc.DepthOrArraySize = 1;
    textureDesc.MipLevels = 1;
    textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    textureDesc.SampleDesc.Count = 1;
    textureDesc.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;
    textureDesc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;
    D3D12_CLEAR_VALUE clearValue{};
    clearValue.Format = textureDesc.Format;
    clearValue.Color[0] = 1.0f;
    clearValue.Color[3] = 1.0f;
    ComPtr<ID3D12Resource> texture;
    hr = device->CreateCommittedResource(&defaultHeap, D3D12_HEAP_FLAG_NONE,
        &textureDesc, D3D12_RESOURCE_STATE_RENDER_TARGET, &clearValue,
        IID_PPV_ARGS(&texture));
    if (FAILED(hr)) return fail("RENDER_TARGET_RESOURCE", hr);
    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = 1;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    hr = device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(&rtvHeap));
    if (FAILED(hr)) return fail("RTV_HEAP", hr);
    auto rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(texture.Get(), nullptr, rtv);
    const FLOAT red[] = {1.f, 0.f, 0.f, 1.f};
    list->ClearRenderTargetView(rtv, red, 0, nullptr);
    D3D12_RESOURCE_BARRIER textureBarrier{};
    textureBarrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    textureBarrier.Transition.pResource = texture.Get();
    textureBarrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    textureBarrier.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    textureBarrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    list->ResourceBarrier(1, &textureBarrier);
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
    UINT64 textureBytes = 0;
    device->GetCopyableFootprints(&textureDesc, 0, 1, 0, &footprint,
                                  nullptr, nullptr, &textureBytes);
    D3D12_RESOURCE_DESC textureReadbackDesc = bufferDesc;
    textureReadbackDesc.Width = textureBytes;
    ComPtr<ID3D12Resource> textureReadback;
    hr = device->CreateCommittedResource(&readbackHeap, D3D12_HEAP_FLAG_NONE,
        &textureReadbackDesc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
        IID_PPV_ARGS(&textureReadback));
    if (FAILED(hr)) return fail("TEXTURE_READBACK_RESOURCE", hr);
    D3D12_TEXTURE_COPY_LOCATION textureSource{};
    textureSource.pResource = texture.Get();
    textureSource.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    textureSource.SubresourceIndex = 0;
    D3D12_TEXTURE_COPY_LOCATION textureDest{};
    textureDest.pResource = textureReadback.Get();
    textureDest.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    textureDest.PlacedFootprint = footprint;
    list->CopyTextureRegion(&textureDest, 0, 0, 0, &textureSource, nullptr);
    hr = list->Close();
    if (FAILED(hr)) return fail("CLOSE_LIST", hr);
    ID3D12CommandList* lists[] = {list.Get()};
    queue->ExecuteCommandLists(1, lists);
    ComPtr<ID3D12Fence> fence;
    hr = device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence));
    if (FAILED(hr)) return fail("CREATE_FENCE", hr);
    hr = queue->Signal(fence.Get(), 1);
    if (FAILED(hr)) return fail("SIGNAL", hr);
    if (fence->GetCompletedValue() < 1) {
        HANDLE event = CreateEventExW(nullptr, nullptr, 0, EVENT_MODIFY_STATE | SYNCHRONIZE);
        if (!event) return fail("CREATE_EVENT", HRESULT_FROM_WIN32(GetLastError()));
        hr = fence->SetEventOnCompletion(1, event);
        if (FAILED(hr)) {
            CloseHandle(event);
            return fail("FENCE_WAIT_SETUP", hr);
        }
        // WaitForSingleObjectEx is available to UWP AppContainer and allows an
        // explicit bounded wait; never hang the CoreApplication indefinitely.
        DWORD wait = WaitForSingleObjectEx(event, 10000, FALSE);
        CloseHandle(event);
        if (wait != WAIT_OBJECT_0) {
            diagnostic("GPU_FENCE_WAIT_FAILED status=%lu removed_reason=0x%08lx\n",
                        static_cast<unsigned long>(wait),
                        static_cast<unsigned long>(device->GetDeviceRemovedReason()));
            return EXIT_FAILURE;
        }
    }
    if (fence->GetCompletedValue() < 1)
        return fail("FENCE_NOT_COMPLETE", E_FAIL);
    D3D12_RANGE readRange{0, static_cast<SIZE_T>(kBytes)};
    mapped = nullptr;
    hr = readback->Map(0, &readRange, &mapped);
    if (FAILED(hr)) return fail("READBACK_MAP", hr);
    bool valid = true;
    for (UINT64 i = 0; i < kBytes; ++i) {
        if (static_cast<const unsigned char*>(mapped)[i] !=
            static_cast<unsigned char>((i * 37u + 11u) & 255u)) {
            valid = false;
            break;
        }
    }
    D3D12_RANGE noWrites{0, 0};
    readback->Unmap(0, &noWrites);
    if (!valid) {
        diagnostic("D3D12_GPU_READBACK_MISMATCH removed_reason=0x%08lx\n",
                    static_cast<unsigned long>(device->GetDeviceRemovedReason()));
        return EXIT_FAILURE;
    }
    D3D12_RANGE textureRange{0, static_cast<SIZE_T>(textureBytes)};
    void* pixels = nullptr;
    hr = textureReadback->Map(0, &textureRange, &pixels);
    if (FAILED(hr)) return fail("TEXTURE_READBACK_MAP", hr);
    bool redPixels = true;
    const auto* bytes = static_cast<const unsigned char*>(pixels);
    for (UINT y = 0; y < kHeight && redPixels; ++y) {
        for (UINT x = 0; x < kWidth; ++x) {
            const auto* pixel = bytes + footprint.Offset +
                static_cast<SIZE_T>(y) * footprint.Footprint.RowPitch + x * 4;
            if (pixel[0] != 255 || pixel[1] != 0 ||
                pixel[2] != 0 || pixel[3] != 255) {
                redPixels = false;
                break;
            }
        }
    }
    textureReadback->Unmap(0, &noWrites);
    if (!redPixels) {
        diagnostic("D3D12_OFFSCREEN_PIXEL_MISMATCH removed_reason=0x%08lx\n",
                    static_cast<unsigned long>(device->GetDeviceRemovedReason()));
        return EXIT_FAILURE;
    }
    diagnostic("D3D12_OFFSCREEN_CLEAR_OK\n");
    diagnostic("D3D12_GPU_READBACK_OK\n");
    return EXIT_SUCCESS;
}

#if !defined(WOS_D3D12_NO_DESKTOP_MAIN)
int main() { return wos_d3d12_execution_smoke(); }
#endif
