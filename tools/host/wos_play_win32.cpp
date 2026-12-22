// SPDX-License-Identifier: MIT
// wos_play: the game in a window on Windows.
//
// The recompiled code runs on its own threads exactly as in the boot probe;
// the GPU thread hands each finished frame to this host (wos_frames.h) and a
// render thread draws it with D3D12Renderer into the window. The controller
// (XInput, or the keyboard) goes to the game through XamInputGetState.
//
//   wos_play default.xex [seconds] [import_budget (default 0: none)]
//       environment as for the probe (WOS_GAME_DIR=<disc files>, ...), plus
//       WOS_SHADER_CACHE=<dir>  translated shaders (default: shader-cache next
//                               to the .exe); shaders it meets for the first
//                               time are left in <dir>/pending for
//                               `tools/render/wos_live.py --pending` on the PC
//       WOS_PLAY_WARP=1         draw with WARP (software) instead of the GPU
//
// Built without the game (WOS_PLAY_NO_GAME, the CI test):
//   wos_play_test capture.wcap shader_dir frames out.png [--warp] [--no-window]
// feeds a capture through the same path `frames` times and writes the last
// presented picture.
//
// Keyboard: arrows = d-pad, Enter = Start, Backspace = Back, Z/X/C/V = A/B/X/Y,
// WASD = left stick, IJKL = right stick, Q/E = triggers, 1/3 = shoulders.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "wos_play_common.h"

#include <xinput.h>

using namespace wos_play;

#if !defined(WOS_PLAY_NO_GAME)
int wos_probe_main(int argc, char** argv);
#endif

namespace {

FrameQueue g_frames;
HWND g_window = nullptr;
std::atomic<bool> g_quit{false};

// ---- Controller ---------------------------------------------------------------------------
std::atomic<bool> g_keys[256];

LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
  switch (msg) {
    case WM_KEYDOWN:
    case WM_KEYUP:
      if (wp < 256) g_keys[wp] = msg == WM_KEYDOWN;
      return 0;
    case WM_KILLFOCUS:
      for (auto& k : g_keys) k = false;
      return 0;
    case WM_CLOSE:
      g_quit = true;
      DestroyWindow(hwnd);
      return 0;
    case WM_DESTROY:
      PostQuitMessage(0);
      return 0;
    default:
      return DefWindowProcW(hwnd, msg, wp, lp);
  }
}

#if !defined(WOS_PLAY_NO_GAME)
bool read_pad(WosPad& pad) {
  pad = WosPad{};
  XINPUT_STATE xs{};
  bool any = false;
  const bool connected = XInputGetState(0, &xs) == ERROR_SUCCESS;
  static int was = -1;
  if (int(connected) != was) {
    was = int(connected);
    std::fprintf(stderr, "[play] controller %s\n", connected ? "connected" : "not found (keyboard works in the window)");
  }
  if (connected) {
    // XINPUT_GAMEPAD on Windows and on the Xbox 360 share the button bits.
    pad.buttons = xs.Gamepad.wButtons;
    pad.left_trigger = xs.Gamepad.bLeftTrigger;
    pad.right_trigger = xs.Gamepad.bRightTrigger;
    pad.lx = xs.Gamepad.sThumbLX;
    pad.ly = xs.Gamepad.sThumbLY;
    pad.rx = xs.Gamepad.sThumbRX;
    pad.ry = xs.Gamepad.sThumbRY;
    any = true;
  }
  if (GetForegroundWindow() == g_window) {
    auto key = [](int vk) { return g_keys[vk & 255].load(); };
    struct { int vk; std::uint16_t bit; } map[] = {
        {VK_UP, 0x0001}, {VK_DOWN, 0x0002}, {VK_LEFT, 0x0004}, {VK_RIGHT, 0x0008}, {VK_RETURN, 0x0010},
        {VK_BACK, 0x0020}, {'1', 0x0100}, {'3', 0x0200}, {'Z', 0x1000}, {'X', 0x2000}, {'C', 0x4000},
        {'V', 0x8000}};
    for (const auto& m : map)
      if (key(m.vk)) pad.buttons |= m.bit;
    auto axis = [&](int neg, int pos) -> std::int16_t { return std::int16_t((key(pos) ? 32767 : 0) - (key(neg) ? 32767 : 0)); };
    if (key('A') || key('D')) pad.lx = axis('A', 'D');
    if (key('S') || key('W')) pad.ly = axis('S', 'W');
    if (key('J') || key('L')) pad.rx = axis('J', 'L');
    if (key('K') || key('I')) pad.ry = axis('K', 'I');
    if (key('Q')) pad.left_trigger = 255;
    if (key('E')) pad.right_trigger = 255;
    any = true;
  }
  return any;
}
#endif

// ---- Drawing --------------------------------------------------------------------------------
SwapTarget window_target() {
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
    ComPtr<IDXGISwapChain1> chain;
    if (!g_window || FAILED(factory->CreateSwapChainForHwnd(queue, g_window, &sd, nullptr, nullptr, &chain)))
      return ComPtr<IDXGISwapChain1>();
    factory->MakeWindowAssociation(g_window, DXGI_MWA_NO_ALT_ENTER);
    return chain;
  };
  t.size = [](UINT& w, UINT& h) {
    RECT rc{};
    if (!g_window || !GetClientRect(g_window, &rc)) return;
    w = UINT(std::max<LONG>(1, rc.right - rc.left));
    h = UINT(std::max<LONG>(1, rc.bottom - rc.top));
  };
  t.title = [](const wchar_t* text) {
    if (g_window) SetWindowTextW(g_window, text);
  };
  return t;
}

int render_thread(const RenderOptions& o) {
  const SwapTarget t = window_target();
  return render_loop(g_frames, o, &t);
}

void make_window(int w, int h) {
  WNDCLASSEXW wc{};
  wc.cbSize = sizeof wc;
  wc.lpfnWndProc = window_proc;
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  wc.hbrBackground = static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH));
  wc.lpszClassName = L"wos_play";
  RegisterClassExW(&wc);
  RECT rc{0, 0, w, h};
  AdjustWindowRect(&rc, WS_OVERLAPPEDWINDOW, FALSE);
  g_window = CreateWindowExW(0, wc.lpszClassName, L"Spider-Man: Web of Shadows (recompiled)", WS_OVERLAPPEDWINDOW,
                             CW_USEDEFAULT, CW_USEDEFAULT, rc.right - rc.left, rc.bottom - rc.top, nullptr, nullptr,
                             wc.hInstance, nullptr);
  if (g_window) ShowWindow(g_window, SW_SHOW);
}

void pump_messages_until(const std::function<bool()>& done) {
  MSG msg;
  while (!done()) {
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
      if (msg.message == WM_QUIT) g_quit = true;
      TranslateMessage(&msg);
      DispatchMessageW(&msg);
    }
    if (g_quit) return;
    MsgWaitForMultipleObjects(0, nullptr, FALSE, 10, QS_ALLINPUT);
  }
}

#if !defined(WOS_PLAY_NO_GAME)
std::string exe_dir() {
  char path[MAX_PATH];
  const DWORD n = GetModuleFileNameA(nullptr, path, MAX_PATH);
  std::string s(path, n);
  const auto slash = s.find_last_of("\\/");
  return slash == std::string::npos ? std::string(".") : s.substr(0, slash);
}

#endif

}  // namespace

#if defined(WOS_PLAY_NO_GAME)
// The CI test: a capture handed over as the game's GPU thread would, at 30 frames a second.
int main(int argc, char** argv) {
  if (argc < 5) {
    std::fprintf(stderr, "usage: %s capture.wcap shader_dir frames out.png [--warp] [--no-window] [--by-id]\n",
                 argv[0]);
    return 2;
  }
  RenderOptions o;
  o.shader_dir = argv[2];
  o.stop_after = unsigned(std::atoi(argv[3]));
  o.png = argv[4];
  for (int i = 5; i < argc; ++i) {
    if (!std::strcmp(argv[i], "--warp")) o.warp = true;
    else if (!std::strcmp(argv[i], "--no-window")) o.window = false;
    else if (!std::strcmp(argv[i], "--by-id")) o.cache = false;
  }
  const std::vector<std::uint8_t> capture = wos_replay::read_file(argv[1]);
  if (capture.empty()) {
    std::fprintf(stderr, "cannot read %s\n", argv[1]);
    return 1;
  }
  if (o.window) make_window(640, 360);
  WosFrameSink sink;
  sink.want = [] { return g_frames.want(); };
  sink.frame = [](std::vector<std::uint8_t>&& f) { g_frames.put(std::move(f)); };
  std::atomic<bool> feeding{true};
  std::thread feeder([&] {
    unsigned handed = 0;
    while (feeding && handed < o.stop_after) {
      if (sink.want()) {
        std::vector<std::uint8_t> f = capture;
        sink.frame(std::move(f));
        ++handed;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(33));
    }
  });
  int rc = 0;
  std::atomic<bool> finished{false};
  std::thread renderer([&] {
    rc = render_thread(o);
    finished = true;
  });
  if (o.window && g_window) pump_messages_until([&] { return finished.load(); });
  renderer.join();
  feeding = false;
  g_frames.close();
  feeder.join();
  if (g_frames.drawn.load() < o.stop_after) {
    std::fprintf(stderr, "PLAY_TEST_FAILED: %u of %u frames drawn\n", g_frames.drawn.load(), o.stop_after);
    return 1;
  }
  std::fprintf(stderr, rc == 0 ? "PLAY_TEST_OK\n" : "PLAY_TEST_FAILED\n");
  return rc;
}
#else
int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <default.xex> [seconds] [import_budget]\n", argv[0]);
    return 2;
  }
  // Reports go out as they are written (a log redirected to a file keeps them
  // even when the game is closed with Ctrl+C or the window).
  setvbuf(stderr, nullptr, _IONBF, 0);
  std::fprintf(stderr, "[play] %u processor threads\n", std::thread::hardware_concurrency());
  RenderOptions o;
  const char* cache = std::getenv("WOS_SHADER_CACHE");
  o.shader_dir = cache ? cache : exe_dir() + "\\shader-cache";
  o.warp = std::getenv("WOS_PLAY_WARP") != nullptr;
  make_window(1280, 720);
  WosFrameSink sink;
  sink.want = [] { return g_frames.want(); };
  sink.frame = [](std::vector<std::uint8_t>&& f) { g_frames.put(std::move(f)); };
  wos_set_frame_sink(std::move(sink));
  wos_set_input_source(read_pad);
  std::thread renderer([&] { render_thread(o); });
  start_watchdog(g_frames);
  // The game: as the probe, with a long time limit unless one is given.
  std::vector<std::string> args(argv, argv + argc);
  if (args.size() < 3) args.push_back("86400");
  // No import budget: stubbed calls (a busy wait can make millions) must not
  // end the game the way they end a probe run.
  if (args.size() < 4) args.push_back("0");
  std::vector<char*> cargs;
  for (auto& a : args) cargs.push_back(a.data());
  std::thread game([&] {
    g_frames.wait_open();
    std::_Exit(wos_probe_main(int(cargs.size()), cargs.data()));
  });
  pump_messages_until([] { return g_quit.load(); });
  // The recompiled code cannot be stopped from outside: leave with the window.
  std::_Exit(0);
}
#endif
