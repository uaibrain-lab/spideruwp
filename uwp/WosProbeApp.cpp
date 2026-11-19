// Experimental Windows Runtime CoreApplication host for UWP x64.
// Uses the public Windows SDK C++/CX toolchain (/ZW); no game data.
// A build does not establish that Xbox Series S permits D3D12/ROV.
#include <windows.applicationmodel.core.h>
#include <windows.applicationmodel.activation.h>
#include <windows.ui.core.h>
#include <windows.foundation.h>
#include <windows.h>
#include <cstdio>
using namespace Windows::ApplicationModel::Core;
using namespace Windows::ApplicationModel::Activation;
using namespace Windows::UI::Core;
using namespace Windows::Foundation;

extern int wos_d3d12_execution_smoke();

ref class WosProbeView sealed : IFrameworkView {
internal:
    WosProbeView() : closed_(false) {}
public:
    virtual void Initialize(CoreApplicationView^ appView) {
        appView->Activated += ref new TypedEventHandler<CoreApplicationView^, IActivatedEventArgs^>(
            this, &WosProbeView::OnActivated);
    }
    virtual void SetWindow(CoreWindow^ window) {
        window->Closed += ref new TypedEventHandler<CoreWindow^, CoreWindowEventArgs^>(
            this, &WosProbeView::OnClosed);
    }
    virtual void Load(Platform::String^) {}
    virtual void Run() {
        const int result = wos_d3d12_execution_smoke();
        OutputDebugStringW(result == 0
            ? L"WOS_UWP_D3D12_SMOKE_OK\n"
            : L"WOS_UWP_D3D12_SMOKE_FAILED\n");
        // Keep the CoreWindow event loop alive so the package is observable.
        while (!closed_) {
            CoreWindow::GetForCurrentThread()->Dispatcher->ProcessEvents(
                CoreProcessEventsOption::ProcessOneAndAllPending);
        }
    }
    virtual void Uninitialize() {}
private:
    void OnActivated(CoreApplicationView^, IActivatedEventArgs^) {
        CoreWindow::GetForCurrentThread()->Activate();
    }
    void OnClosed(CoreWindow^, CoreWindowEventArgs^) { closed_ = true; }
    bool closed_;
};
ref class WosProbeViewSource sealed : IFrameworkViewSource {
public:
    virtual IFrameworkView^ CreateView() { return ref new WosProbeView(); }
};
[Platform::MTAThread]
int main(Platform::Array<Platform::String^>^) {
    CoreApplication::Run(ref new WosProbeViewSource());
    return 0;
}
