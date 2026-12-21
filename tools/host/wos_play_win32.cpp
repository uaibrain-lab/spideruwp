// SPDX-License-Identifier: MIT
// wos_play: the game in a window on Windows.
//
// The recompiled code runs on its own threads exactly as in the boot probe;
// the GPU thread hands each finished frame to this host (wos_frames.h) and a
// render thread draws it with D3D12Renderer into the window. The controller
// (XInput, or the keyboard) goes to the game through XamInputGetState.
//
//   wos_play default.xex [seconds] [import_budget]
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
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>
#include <xinput.h>

#include "../boot_probe/wos_frames.h"
#include "../boot_probe/xenos_texture.h"
#include "../render/wos_d3d12_renderer.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using Microsoft::WRL::ComPtr;

#if !defined(WOS_PLAY_NO_GAME)
int wos_probe_main(int argc, char** argv);
#endif

namespace {

// ---- Frames from the game ----------------------------------------------------------------
// One frame waits at a time; while one waits or is being drawn the game's
// frames go by unrecorded (want() says no), so the game never waits for us.
struct FrameQueue {
  std::mutex lock;
  std::condition_variable ready;
  std::vector<std::uint8_t> frame;
  bool has_frame = false, busy = false, closing = false;
  std::atomic<unsigned> handed{0}, drawn{0};

  bool want() {
    std::lock_guard<std::mutex> g(lock);
    return !has_frame && !busy && !closing;
  }
  void put(std::vector<std::uint8_t>&& f) {
    {
      std::lock_guard<std::mutex> g(lock);
      frame = std::move(f);
      has_frame = true;
    }
    ++handed;
    ready.notify_one();
  }
  bool take(std::vector<std::uint8_t>& out) {
    std::unique_lock<std::mutex> g(lock);
    ready.wait(g, [&] { return has_frame || closing; });
    if (closing) return false;
    out.swap(frame);
    has_frame = false;
    busy = true;
    return true;
  }
  void done() {
    std::lock_guard<std::mutex> g(lock);
    busy = false;
  }
  void close() {
    {
      std::lock_guard<std::mutex> g(lock);
      closing = true;
    }
    ready.notify_all();
  }
};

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
  if (XInputGetState(0, &xs) == ERROR_SUCCESS) {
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
struct Window {
  ComPtr<IDXGISwapChain3> chain;
  UINT width = 1280, height = 720;
};

bool make_swap_chain(wos_render::D3D12Renderer& r, Window& w) {
  ComPtr<IDXGIFactory4> factory;
  if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) return false;
  DXGI_SWAP_CHAIN_DESC1 sd{};
  sd.Width = w.width;
  sd.Height = w.height;
  sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  sd.SampleDesc.Count = 1;
  sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
  sd.BufferCount = 2;
  sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
  ComPtr<IDXGISwapChain1> chain;
  if (FAILED(factory->CreateSwapChainForHwnd(r.queue(), g_window, &sd, nullptr, nullptr, &chain))) return false;
  factory->MakeWindowAssociation(g_window, DXGI_MWA_NO_ALT_ENTER);
  return SUCCEEDED(chain.As(&w.chain));
}

void resize_if_needed(Window& w) {
  RECT rc{};
  GetClientRect(g_window, &rc);
  const UINT cw = UINT(std::max<LONG>(1, rc.right - rc.left)), ch = UINT(std::max<LONG>(1, rc.bottom - rc.top));
  if (cw == w.width && ch == w.height) return;
  // present() waits for the GPU, so no buffer is in use here.
  if (SUCCEEDED(w.chain->ResizeBuffers(0, cw, ch, DXGI_FORMAT_UNKNOWN, 0))) {
    w.width = cw;
    w.height = ch;
  }
}

void set_title(const wchar_t* text) {
  if (g_window) SetWindowTextW(g_window, text);
}

struct RenderOptions {
  std::string shader_dir;
  bool cache = true, warp = false, window = true;
  unsigned stop_after = 0;  // test: frames to draw, then stop
  std::string png;          // test: last picture
};

int render_thread(const RenderOptions& o) {
  std::unique_ptr<wos_render::ShaderSource> shaders;
  if (o.cache) shaders = std::make_unique<wos_render::ShaderCache>(o.shader_dir);
  else shaders = std::make_unique<wos_render::ShaderDirectory>(o.shader_dir);
  wos_render::D3D12Renderer renderer(*shaders, o.warp);
#if !defined(WOS_PLAY_NO_GAME)
  wos_frames_resend_all();  // a new renderer has none of the game's memory yet
#endif
  Window w;
  const bool windowed = o.window && g_window && make_swap_chain(renderer, w);
  if (o.window && !windowed) std::fprintf(stderr, "[play] no swap chain; drawing offscreen\n");
  std::vector<std::uint8_t> bytes;
  wos_replay::Capture cap;
  unsigned drawn = 0;
  auto since = std::chrono::steady_clock::now();
  unsigned since_drawn = 0;
  int rc = 0;
  while (g_frames.take(bytes)) {
    const bool ok = wos_replay::parse_capture(std::move(bytes), cap, false);
    if (ok) {
      const std::uint8_t* live = nullptr;
#if !defined(WOS_PLAY_NO_GAME)
      live = wos_guest_physical();
#endif
      renderer.frame(cap, 1, ~std::size_t(0), live);
      if (windowed) {
        resize_if_needed(w);
        ComPtr<ID3D12Resource> buffer;
        if (SUCCEEDED(w.chain->GetBuffer(w.chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer)))) {
          renderer.present(buffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_STATE_PRESENT);
          w.chain->Present(0, 0);
        }
      }
      ++drawn;
      ++since_drawn;
    }
    bytes.clear();
    g_frames.done();
    ++g_frames.drawn;
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
    if (s >= 2.0) {
      const auto& st = renderer.stats();
      wchar_t title[200];
      std::swprintf(title, 200, L"Spider-Man: Web of Shadows (recompiled) - %.1f fps, %u draws, %u without shaders",
                    since_drawn / s, st.drawn, st.missing_shader);
      set_title(title);
      std::fprintf(stderr, "[play] %.1f frames per second drawn (%u handed over), %u draws, %u without shaders\n",
                   since_drawn / s, g_frames.handed.load(), st.drawn, st.missing_shader);
      since = std::chrono::steady_clock::now();
      since_drawn = 0;
    }
    if (o.stop_after && drawn >= o.stop_after) break;
  }
  if (!o.png.empty()) {
    const auto px = renderer.present_offscreen(256, 144);
    if (px.empty() || !xenos::write_png(o.png, px, 256, 144)) rc = 1;
    else std::fprintf(stderr, "[play] wrote %s after %u frames\n", o.png.c_str(), drawn);
  }
  if (auto* cache = dynamic_cast<wos_render::ShaderCache*>(shaders.get()))
    if (cache->pending())
      std::fprintf(stderr, "[play] %u shaders were new; translate them with wos_live.py --pending %s\n",
                   cache->pending(), o.shader_dir.c_str());
  return rc;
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
  // The game: as the probe, with a long time limit unless one is given.
  std::vector<std::string> args(argv, argv + argc);
  if (args.size() < 3) args.push_back("86400");
  std::vector<char*> cargs;
  for (auto& a : args) cargs.push_back(a.data());
  std::thread game([&] { std::_Exit(wos_probe_main(int(cargs.size()), cargs.data())); });
  pump_messages_until([] { return g_quit.load(); });
  // The recompiled code cannot be stopped from outside: leave with the window.
  std::_Exit(0);
}
#endif
