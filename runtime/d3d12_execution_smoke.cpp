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
using Microsoft::WRL::ComPtr;
static int fail(const char* step, HRESULT hr) {
    std::printf("%s_FAILED 0x%08lx\n", step, static_cast<unsigned long>(hr));
    return EXIT_FAILURE;
}
int main() {
    ComPtr<IDXGIFactory6> factory;
    HRESULT hr = CreateDXGIFactory2(0, IID_PPV_ARGS(&factory));
    if (FAILED(hr)) return fail("DXGI_FACTORY", hr);
    ComPtr<IDXGIAdapter1> adapter;
    ComPtr<ID3D12Device> device;
    for (UINT i = 0;; ++i) {
        adapter.Reset();
        hr = factory->EnumAdapters1(i, &adapter);
        if (hr == DXGI_ERROR_NOT_FOUND) break;
        if (FAILED(hr)) return fail("DXGI_ENUM", hr);
        DXGI_ADAPTER_DESC1 desc{};
        hr = adapter->GetDesc1(&desc);
        if (FAILED(hr)) return fail("DXGI_DESC", hr);
        if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;
        hr = D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0,
                               IID_PPV_ARGS(&device));
        if (SUCCEEDED(hr)) break;
    }
    if (!device) {
        std::puts("D3D12_HARDWARE_DEVICE_UNAVAILABLE");
        return EXIT_FAILURE;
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
        HANDLE event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event) return fail("CREATE_EVENT", HRESULT_FROM_WIN32(GetLastError()));
        hr = fence->SetEventOnCompletion(1, event);
        if (FAILED(hr)) {
            CloseHandle(event);
            return fail("FENCE_WAIT_SETUP", hr);
        }
        DWORD wait = WaitForSingleObject(event, 10000);
        CloseHandle(event);
        if (wait != WAIT_OBJECT_0) {
            std::printf("GPU_FENCE_WAIT_FAILED status=%lu\n",
                        static_cast<unsigned long>(wait));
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
        std::puts("D3D12_GPU_READBACK_MISMATCH");
        return EXIT_FAILURE;
    }
    std::puts("D3D12_GPU_READBACK_OK");
    return EXIT_SUCCESS;
}
