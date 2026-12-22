// SPDX-License-Identifier: MIT
// wos_play for UWP (Xbox Series in Dev Mode, or a Windows PC): the same host as
// wos_play_win32.cpp in a CoreWindow. Built with C++/WinRT (standard C++17,
// so clang-cl can build it together with the recompiled code).
//
// The game's files are read from the app's LocalState\game folder (where the
// Xbox Device Portal's file explorer puts files for a dev-mode app): default.xex
// and the disc files beside it. Translated shaders come from LocalState\shader-cache
// (new ones are left in its pending folder, for wos_live.py --pending on the PC).
// The probe's reports go to LocalState\wos_play_log.txt.
//
// Controller: Windows.Gaming.Input (the first gamepad).
//
// Without the game (WOS_PLAY_NO_GAME, compiled in CI): LocalState\test.wcap is
// fed through the same path 300 times.
#include "wos_play_common.h"

#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.UI.Core.h>

#include <algorithm>
#include <cmath>

using namespace winrt::Windows::ApplicationModel::Core;
using namespace winrt::Windows::ApplicationModel::Activation;
using namespace winrt::Windows::Gaming::Input;
using namespace winrt::Windows::UI::Core;
using namespace wos_play;

#if !defined(WOS_PLAY_NO_GAME)
int wos_probe_main(int argc, char** argv);
#endif

namespace {

FrameQueue g_frames;
std::atomic<UINT> g_width{1920}, g_height{1080};
winrt::agile_ref<CoreWindow> g_core_window;

std::string local_folder() {
  return winrt::to_string(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
}

#if !defined(WOS_PLAY_NO_GAME)
// GamepadButtons to XINPUT_GAMEPAD button bits.
bool read_pad(WosPad& pad) {
  pad = WosPad{};
  const auto pads = Gamepad::Gamepads();
  if (pads.Size() == 0) return false;
  const GamepadReading r = pads.GetAt(0).GetCurrentReading();
  const auto b = static_cast<unsigned>(r.Buttons);
  const struct { GamepadButtons from; std::uint16_t to; } map[] = {
      {GamepadButtons::DPadUp, 0x0001},         {GamepadButtons::DPadDown, 0x0002},
      {GamepadButtons::DPadLeft, 0x0004},       {GamepadButtons::DPadRight, 0x0008},
      {GamepadButtons::Menu, 0x0010},           {GamepadButtons::View, 0x0020},
      {GamepadButtons::LeftThumbstick, 0x0040}, {GamepadButtons::RightThumbstick, 0x0080},
      {GamepadButtons::LeftShoulder, 0x0100},   {GamepadButtons::RightShoulder, 0x0200},
      {GamepadButtons::A, 0x1000},              {GamepadButtons::B, 0x2000},
      {GamepadButtons::X, 0x4000},              {GamepadButtons::Y, 0x8000}};
  for (const auto& m : map)
    if (b & static_cast<unsigned>(m.from)) pad.buttons |= m.to;
  auto trigger = [](double v) { return std::uint8_t(std::lround(std::clamp(v, 0.0, 1.0) * 255.0)); };
  auto axis = [](double v) { return std::int16_t(std::lround(std::clamp(v, -1.0, 1.0) * 32767.0)); };
  pad.left_trigger = trigger(r.LeftTrigger);
  pad.right_trigger = trigger(r.RightTrigger);
  pad.lx = axis(r.LeftThumbstickX);
  pad.ly = axis(r.LeftThumbstickY);
  pad.rx = axis(r.RightThumbstickX);
  pad.ry = axis(r.RightThumbstickY);
  return true;
}
#endif

SwapTarget core_window_target() {
  SwapTarget t;
  t.create = [](IDXGIFactory4* factory, ID3D12CommandQueue* queue, UINT w, UINT h) {
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = w;
    sd.Height = h;
    sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.Scaling = DXGI_SCALING_STRETCH;
    ComPtr<IDXGISwapChain1> chain;
    CoreWindow window = g_core_window.get();
    if (!window || FAILED(factory->CreateSwapChainForCoreWindow(queue, winrt::get_unknown(window), &sd, nullptr,
                                                                &chain)))
      return ComPtr<IDXGISwapChain1>();
    return chain;
  };
  t.size = [](UINT& w, UINT& h) {
    w = g_width.load();
    h = g_height.load();
  };
  return t;
}

void set_size(float w, float h) {
  // CoreWindow sizes are in view pixels (1920x1080 on an Xbox at 1080p).
  const float dpi = winrt::Windows::Graphics::Display::DisplayInformation::GetForCurrentView().LogicalDpi();
  g_width = UINT(std::max(1.0f, w * dpi / 96.0f));
  g_height = UINT(std::max(1.0f, h * dpi / 96.0f));
}

struct View : winrt::implements<View, IFrameworkViewSource, IFrameworkView> {
  IFrameworkView CreateView() { return *this; }

  void Initialize(const CoreApplicationView& view) {
    view.Activated([](const auto&, const auto&) { CoreWindow::GetForCurrentThread().Activate(); });
  }
  void SetWindow(const CoreWindow& window) {
    g_core_window = window;
    window.Closed([this](const auto&, const auto&) { closed_ = true; });
    window.SizeChanged([](const auto&, const WindowSizeChangedEventArgs& args) {
      set_size(args.Size().Width, args.Size().Height);
    });
    set_size(window.Bounds().Width, window.Bounds().Height);
  }
  void Load(const winrt::hstring&) {}
  void Uninitialize() {}

  void Run() {
    const std::string local = local_folder();
    RenderOptions o;
    o.shader_dir = local + "\\shader-cache";
    std::thread([o] {
      const SwapTarget t = core_window_target();
      render_loop(g_frames, o, &t);
    }).detach();
#if defined(WOS_PLAY_NO_GAME)
    const std::vector<std::uint8_t> capture = wos_replay::read_file(local + "\\test.wcap");
    std::thread([capture] {
      for (int i = 0; i < 300 && !capture.empty(); ++i) {
        if (g_frames.want()) {
          std::vector<std::uint8_t> f = capture;
          g_frames.put(std::move(f));
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(33));
      }
    }).detach();
#else
    // The probe reads its settings from the environment and reports on stderr.
    const std::string game = local + "\\game";
    _putenv_s("WOS_GAME_DIR", game.c_str());
    std::FILE* log = nullptr;
    freopen_s(&log, (local + "\\wos_play_log.txt").c_str(), "w", stderr);
    WosFrameSink sink;
    sink.want = [] { return g_frames.want(); };
    sink.frame = [](std::vector<std::uint8_t>&& f) { g_frames.put(std::move(f)); };
    wos_set_frame_sink(std::move(sink));
    wos_set_input_source(read_pad);
    std::thread([game] {
      std::string name = "wos_play", xex = game + "\\default.xex", seconds = "86400", budget = "0";
      char* args[] = {name.data(), xex.data(), seconds.data(), budget.data()};
      g_frames.wait_open();
      std::_Exit(wos_probe_main(4, args));
    }).detach();
#endif
    CoreWindow window = CoreWindow::GetForCurrentThread();
    while (!closed_) {
      window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    std::fflush(stderr);
    // The recompiled code cannot be stopped from outside: leave with the window.
    std::_Exit(0);
  }

  std::atomic<bool> closed_{false};
};

}  // namespace

int __stdcall wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
  winrt::init_apartment();
  CoreApplication::Run(winrt::make<View>());
  return 0;
}
