// SPDX-License-Identifier: MIT
// wos_play for UWP (Xbox Series in Dev Mode, or a Windows PC): the same host as
// wos_play_win32.cpp in a CoreWindow. Built with C++/WinRT (standard C++17,
// so clang-cl can build it together with the recompiled code).
//
// A start screen (wos_launcher.h) finds the game's folder (default.xex and the disc
// files beside it) on a USB drive, in the app's LocalState\game folder or in the
// package's own game folder; WOS_GAME_DIR in settings.txt skips it. Translated shaders come from LocalState\shader-cache,
// where those of the package are copied first
// (new ones are left in its pending folder, for wos_live.py --pending on the PC).
// The probe's reports go to LocalState\wos_play_log.txt; LocalState\settings.txt
// may hold its settings (NAME=value lines).
//
// Controller: Windows.Gaming.Input (the first gamepad), and the keyboard (keys_to_pad).
//
// Without the game (WOS_PLAY_NO_GAME, compiled in CI): LocalState\test.wcap is
// fed through the same path 300 times.
#include "wos_play_common.h"
#include "wos_launcher.h"

#include <set>
#include <winrt/Windows.ApplicationModel.Activation.h>
#include <winrt/Windows.ApplicationModel.Core.h>
#include <winrt/Windows.ApplicationModel.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Gaming.Input.h>
#include <winrt/Windows.Graphics.Display.Core.h>
#include <winrt/Windows.Graphics.Display.h>
#include <winrt/Windows.Storage.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.System.Profile.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.ViewManagement.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <future>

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
std::atomic<bool> g_4k{false};  // the TV shows 3840x2160 (ask_4k())
winrt::agile_ref<CoreWindow> g_core_window;
std::atomic<bool> g_keys[256];

std::string local_folder() {
  return winrt::to_string(winrt::Windows::Storage::ApplicationData::Current().LocalFolder().Path());
}

std::string package_folder() {
  return winrt::to_string(winrt::Windows::ApplicationModel::Package::Current().InstalledLocation().Path());
}

// NAME=value lines: the environment variables of the PC build, for an app
// that cannot be given any.
void read_settings(const std::string& path) {
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    const std::size_t eq = line.find('=');
    if (eq == std::string::npos || eq == 0 || line[0] == '#') continue;
    _putenv_s(line.substr(0, eq).c_str(), line.substr(eq + 1).c_str());
    std::fprintf(stderr, "[uwp] %s\n", line.c_str());
  }
}

// The package's shaders into LocalState, which the app can write to.
void copy_shaders(const std::string& from, const std::string& to) {
  std::error_code ec;
  std::filesystem::create_directories(to, ec);
  for (const auto& e : std::filesystem::directory_iterator(from, ec)) {
    std::error_code each;
    if (e.path().filename() == "pipelines.bin") continue;  // made for another graphics chip
    if (e.path().filename() == "pipelines.txt") {
      // Both lists: the app adds what it meets to its own.
      const std::filesystem::path mine = std::filesystem::path(to) / "pipelines.txt";
      std::set<std::string> known;
      std::string line;
      for (std::ifstream in(mine); std::getline(in, line);) known.insert(line);
      std::ofstream out(mine, std::ios::app);
      for (std::ifstream in(e.path()); std::getline(in, line);)
        if (known.insert(line).second) out << line << "\n";
    } else if (e.is_regular_file(each))
      std::filesystem::copy_file(e.path(), std::filesystem::path(to) / e.path().filename(),
                                 std::filesystem::copy_options::update_existing, each);
  }
}

#if !defined(WOS_PLAY_NO_GAME)
// GamepadButtons to XINPUT_GAMEPAD button bits.
bool read_pad(WosPad& pad) {
  pad = WosPad{};
  keys_to_pad(g_keys, pad);
  const auto pads = Gamepad::Gamepads();
  if (pads.Size() == 0) return true;  // the keyboard counts as a controller
  const Gamepad gamepad = pads.GetAt(0);
  const GamepadReading r = gamepad.GetCurrentReading();
  static std::uint32_t rumble = 0;
  if (rumble != wos_rumble()) {
    rumble = wos_rumble();
    GamepadVibration v{};
    v.LeftMotor = (rumble >> 16) / 65535.0;
    v.RightMotor = (rumble & 0xFFFF) / 65535.0;
    gamepad.Vibration(v);
  }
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
  if (!pad.left_trigger) pad.left_trigger = trigger(r.LeftTrigger);
  if (!pad.right_trigger) pad.right_trigger = trigger(r.RightTrigger);
  if (!pad.lx) pad.lx = axis(r.LeftThumbstickX);
  if (!pad.ly) pad.ly = axis(r.LeftThumbstickY);
  if (!pad.rx) pad.rx = axis(r.RightThumbstickX);
  if (!pad.ry) pad.ry = axis(r.RightThumbstickY);
  return true;
}
#endif

SwapTarget core_window_target();

#if !defined(WOS_PLAY_NO_GAME)
// An Xbox app gets a 1920x1080 screen, also on a 4K TV, until it asks for more. When it
// cannot be had (a 1080p TV, a PC), the picture is made smaller for the screen there is.
void ask_4k() {
  using namespace winrt::Windows::Graphics::Display::Core;
  if (winrt::Windows::System::Profile::AnalyticsInfo::VersionInfo().DeviceFamily() != L"Windows.Xbox") return;
  const CoreWindow window = g_core_window.get();
  if (!window) return;
  auto done = std::make_shared<std::promise<bool>>();
  auto answer = done->get_future();
  window.Dispatcher().RunAsync(CoreDispatcherPriority::Normal, [done]() -> winrt::fire_and_forget {
    const auto keep = done;  // the lambda itself may be gone after co_await
    bool ok = false;
    try {
      if (const auto hdmi = HdmiDisplayInformation::GetForCurrentView()) {
        HdmiDisplayMode best{nullptr};
        for (const auto& m : hdmi.GetSupportedDisplayModes())
          if (m.ResolutionWidthInRawPixels() == 3840 && m.RefreshRate() > 59 && m.RefreshRate() < 61 &&
              !m.IsSmpte2084Supported() && (!best || m.BitsPerPixel() < best.BitsPerPixel()))
            best = m;
        if (best) ok = co_await hdmi.RequestSetCurrentDisplayModeAsync(best);
      }
    } catch (const winrt::hresult_error& e) {
      std::fprintf(stderr, "[uwp] 4K screen: error %08X\n", unsigned(e.code()));
    }
    keep->set_value(ok);
  });
  g_4k = answer.wait_for(std::chrono::seconds(8)) == std::future_status::ready && answer.get();
  std::fprintf(stderr, "[uwp] 4K screen: %s\n", g_4k ? "yes" : "no, the picture is made smaller");
}

// The game's folder: WOS_GAME_DIR in settings.txt, or the start screen's.
std::string choose_game(const SwapTarget& target, const std::string& local, const std::string& package) {
  if (const char* set = std::getenv("WOS_GAME_DIR")) return set;
  const std::string file = local + "\\launcher.txt";
  wos_launcher::Settings s = wos_launcher::load(file);
  wos_launcher::Host host;
  host.buttons = [] {
    WosPad pad;
    read_pad(pad);
    wos_pad_from_file(pad);
    unsigned b = pad.buttons;
    if (pad.ly > 16000) b |= 1u;
    if (pad.ly < -16000) b |= 2u;
    return b;
  };
  host.extra = {local + "\\game", package + "\\game"};
  host.save = [file](const wos_launcher::Settings& now) { wos_launcher::save(file, now); };
  if (wos_launcher::run(target, host, s) != wos_launcher::Answer::play) {
    std::fprintf(stderr, "[uwp] the start screen cannot be drawn\n");
    return local + "\\game";
  }
  wos_launcher::apply(s);
  if (s.lines == 2160) ask_4k();
  return s.game;
}

void run_game(const std::string& game, const std::string& local) {
  std::fprintf(stderr, "[uwp] game in %s\n", game.c_str());
  _putenv_s("WOS_GAME_DIR", game.c_str());
  if (!std::getenv("WOS_SAVE_DIR")) _putenv_s("WOS_SAVE_DIR", (local + "\\saves").c_str());
  // The program is read by code that knows nothing of USB drives: a copy.
  const std::string copy = local + "\\default.xex";
  std::FILE* in = wos_host_open(game + "\\default.xex");
  std::FILE* out = in ? std::fopen(copy.c_str(), "wb") : nullptr;
  if (!in || !out) std::fprintf(stderr, "[uwp] cannot read default.xex\n");
  std::vector<char> bytes(1u << 20);
  for (std::size_t n; out && (n = std::fread(bytes.data(), 1, bytes.size(), in)) > 0;) std::fwrite(bytes.data(), 1, n, out);
  if (in) std::fclose(in);
  if (out) std::fclose(out);
  std::string name = "wos_play", xex = copy, seconds = "86400", budget = "0";
  char* args[] = {name.data(), xex.data(), seconds.data(), budget.data()};
  g_frames.wait_open();
  wos_before_exit = drain_log;
  const int rc = wos_probe_main(4, args);
  drain_log();
  std::_Exit(rc);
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
    sd.BufferCount = 3;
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
    w = g_4k ? 3840u : g_width.load();
    h = g_4k ? 2160u : g_height.load();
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
    window.KeyDown([](const auto&, const KeyEventArgs& args) { g_keys[int(args.VirtualKey()) & 255] = true; });
    window.KeyUp([](const auto&, const KeyEventArgs& args) { g_keys[int(args.VirtualKey()) & 255] = false; });
    window.Activated([](const auto&, const WindowActivatedEventArgs& args) {
      if (args.WindowActivationState() == CoreWindowActivationState::Deactivated)
        for (auto& k : g_keys) k = false;
    });
    window.SizeChanged([](const auto&, const WindowSizeChangedEventArgs& args) {
      set_size(args.Size().Width, args.Size().Height);
    });
    set_size(window.Bounds().Width, window.Bounds().Height);
    // Xbox: B is the game's, not "back" (which leaves the app), and the picture
    // takes the whole screen, not the part a TV is sure to show.
    SystemNavigationManager::GetForCurrentView().BackRequested(
        [](const auto&, const BackRequestedEventArgs& args) { args.Handled(true); });
    using namespace winrt::Windows::UI::ViewManagement;
    ApplicationView::GetForCurrentView().SetDesiredBoundsMode(ApplicationViewBoundsMode::UseCoreWindow);
  }
  void Load(const winrt::hstring&) {}
  void Uninitialize() {}

  void Run() {
    const std::string local = local_folder();
    {  // The log of the time before stays: it is the one that tells of a crash.
      std::error_code ec;
      std::filesystem::rename(local + "\\wos_play_log.txt", local + "\\wos_play_log_anterior.txt", ec);
    }
    // Not freopen_s: it opens the file for this process alone.
    if (!std::freopen((local + "\\wos_play_log.txt").c_str(), "w", stderr)) return;
    std::setvbuf(stderr, nullptr, _IONBF, 0);
    start_log_thread();
    {
      using winrt::Windows::System::MemoryManager;
      std::fprintf(stderr, "[uwp] memory limit %llu MB, in use %llu MB\n",
                   (unsigned long long)(MemoryManager::AppMemoryUsageLimit() >> 20),
                   (unsigned long long)(MemoryManager::AppMemoryUsage() >> 20));
    }
    std::thread([] {
      using winrt::Windows::System::MemoryManager;
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(15));
        std::fprintf(stderr, "[uwp] memory in use %llu of %llu MB\n",
                     (unsigned long long)(MemoryManager::AppMemoryUsage() >> 20),
                     (unsigned long long)(MemoryManager::AppMemoryUsageLimit() >> 20));
      }
    }).detach();
    read_settings(local + "\\settings.txt");
    wos_render::texture_file_open = wos_host_open;
    const std::string package = package_folder();
    copy_shaders(package + "\\shader-cache", local + "\\shader-cache");
    RenderOptions o;
    o.shader_dir = local + "\\shader-cache";
#if defined(WOS_PLAY_NO_GAME)
    std::thread([o] {
      const SwapTarget t = core_window_target();
      render_loop(g_frames, o, &t);
    }).detach();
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
    WosFrameSink sink;
    sink.want = [] { return g_frames.want(); };
    sink.frame = [](std::vector<std::uint8_t>&& f) { g_frames.put(std::move(f)); };
    wos_set_frame_sink(std::move(sink));
    wos_set_input_source(read_pad);
    std::thread([o, local, package] {
      const SwapTarget t = core_window_target();
      RenderOptions with = o;
      with.loading = wos_launcher::loading_screen();
      std::string game = choose_game(t, local, package);
      std::thread([game, local] { run_game(game, local); }).detach();
      render_loop(g_frames, with, &t);
    }).detach();
#endif
    CoreWindow window = CoreWindow::GetForCurrentThread();
    while (!closed_) {
      window.Dispatcher().ProcessEvents(CoreProcessEventsOption::ProcessAllIfPresent);
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    drain_log();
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
