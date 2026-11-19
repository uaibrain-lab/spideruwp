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
    std::puts("D3D12_GPU_SUBMISSION_OK");
    return EXIT_SUCCESS;
}
