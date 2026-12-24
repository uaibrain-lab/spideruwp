// SPDX-License-Identifier: MIT
// What the game window hosts share (wos_play_win32.cpp, wos_play_uwp.cpp):
// the queue the GPU thread hands frames through and the render loop that
// draws them with D3D12Renderer into a swap chain.
#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include "../boot_probe/wos_frames.h"
#include "../boot_probe/xenos_texture.h"
#include "../render/wos_d3d12_renderer.h"
#if defined(WOS_TRANSLATOR)
#include "../render/wos_translator.h"
#endif

#include "wos_log_thread.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#if defined(_WIN32)
#include <psapi.h>
#endif
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace wos_play {

// The keyboard as a controller: WASD left stick, IJKL right stick, arrows the
// d-pad, Enter START, Backspace BACK, Z A, X B, C X, V Y, 1/3 LB/RB, Q/E LT/RT.
template <typename Keys, typename Pad>
void keys_to_pad(const Keys& keys, Pad& pad) {
  auto key = [&](int vk) { return keys[vk & 255].load(); };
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
}

using Microsoft::WRL::ComPtr;

// The process's private memory in MB (0 where Windows does not say, as in UWP).
inline unsigned wos_play_memory_mb() {
#if defined(_WIN32) && !(defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP)
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof pmc;
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc))
    return static_cast<unsigned>(pmc.PrivateUsage >> 20);
#endif
  return 0;
}

// ---- For test tools ----------------------------------------------------------------------
// WOS_PICTURE_SHARE=name: ten times a second the picture, 960x540 RGBA8, goes to
// the shared memory of that name, after four 32-bit words: how many so far, width,
// height, 0. A tool that looks on reads it there; taking pictures of the window
// costs the GPU as much as the game itself on a notebook.
struct PictureShare {
  static constexpr std::uint32_t kWidth = 960, kHeight = 540;
  std::uint32_t* words = nullptr;
  std::chrono::steady_clock::time_point last{};
  PictureShare() {
#if defined(_WIN32) && !(defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP)
    const char* name = std::getenv("WOS_PICTURE_SHARE");
    if (!name) return;
    const HANDLE h = CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, 16 + kWidth * kHeight * 4, name);
    if (h) words = static_cast<std::uint32_t*>(MapViewOfFile(h, FILE_MAP_WRITE, 0, 0, 0));
    if (words) words[1] = kWidth, words[2] = kHeight;
#endif
  }
  void look(wos_render::D3D12Renderer& renderer) {
    const auto now = std::chrono::steady_clock::now();
    if (!words || now - last < std::chrono::milliseconds(90)) return;
    if (const std::uint8_t* px = renderer.glance(kWidth, kHeight)) {
      std::memcpy(words + 4, px, std::size_t(kWidth) * kHeight * 4);
      ++words[0];
      last = now;
    }
  }
};

// ---- Frames from the game ----------------------------------------------------------------
// One frame waits at a time; while one waits the game's frames go by
// unrecorded (want() says no), so the game never waits for us. The next frame
// is recorded while the one before is drawn.
struct FrameQueue {
  std::mutex lock;
  std::condition_variable ready;
  std::vector<std::uint8_t> frame;
  bool has_frame = false, closing = false, open = false, taking = false;
  std::atomic<unsigned> handed{0}, drawn{0};
  // What the render loop is doing, for the watchdog: 0 waiting for a frame,
  // 1 reading it, 2 drawing it, 3 showing it; and since when (steady ms).
  std::atomic<int> phase{0};
  std::atomic<long long> phase_since{0};
  void set_phase(int p) {
    phase = p;
    phase_since = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
  }

  // The game starts when the render loop has its shaders ready.
  void set_open() {
    {
      std::lock_guard<std::mutex> g(lock);
      open = true;
    }
    ready.notify_all();
  }
  void wait_open() {
    std::unique_lock<std::mutex> g(lock);
    ready.wait(g, [&] { return open || closing; });
  }

  bool want() {
    std::lock_guard<std::mutex> g(lock);
    // A frame just put() still counts as waiting until take() wakes up. The
    // game asks for the next one right after put(): saying no then lost every
    // other frame.
    return (!has_frame || taking) && !closing;
  }
  void put(std::vector<std::uint8_t>&& f) {
    {
      std::unique_lock<std::mutex> g(lock);
      // Frames hold only what changed since the one before: none may be lost.
      ready.wait(g, [&] { return !has_frame || closing; });
      frame.swap(f);  // the one drawn before goes back (take() left it here)
      has_frame = true;
    }
    ++handed;
    ready.notify_all();
  }
  bool take(std::vector<std::uint8_t>& out) {
    std::unique_lock<std::mutex> g(lock);
    taking = true;
    ready.wait(g, [&] { return has_frame || closing; });
    taking = false;
    if (closing) return false;
    out.swap(frame);
    has_frame = false;
    g.unlock();
    ready.notify_all();
    return true;
  }
  void close() {
    {
      std::lock_guard<std::mutex> g(lock);
      closing = true;
    }
    ready.notify_all();
  }
};

// Where the render loop draws: a swap chain made for the host's window.
struct SwapTarget {
  // Makes the swap chain on the renderer's queue (nullptr: offscreen only).
  std::function<ComPtr<IDXGISwapChain1>(IDXGIFactory4*, ID3D12CommandQueue*, UINT, UINT)> create;
  // The window's size now, in pixels.
  std::function<void(UINT&, UINT&)> size;
  std::function<void(const wchar_t*)> title;
};

struct RenderOptions {
  std::string shader_dir;
  bool cache = true, warp = false, window = true;
  unsigned stop_after = 0;  // test: frames to draw, then stop
  std::string png;          // test: last picture
  // Shows how many of the shaders are ready, before the game's first picture
  // (0 of 0: all of them, the game starts).
  std::function<void(IDXGISwapChain3*, ID3D12CommandQueue*, unsigned done, unsigned total)> loading;
};

// A translator for new shaders, or none when this build or this machine has no
// dxcompiler.dll (beside the program; in the app package).
inline wos_render::ShaderCache::Translator shader_translator() {
#if defined(WOS_TRANSLATOR)
#if WINAPI_FAMILY == WINAPI_FAMILY_APP
  const HMODULE dll = LoadPackagedLibrary(L"dxcompiler.dll", 0);
#else
  const HMODULE dll = LoadLibraryW(L"dxcompiler.dll");
#endif
  void* create = dll ? reinterpret_cast<void*>(GetProcAddress(dll, "DxcCreateInstance")) : nullptr;
  if (!create) {
    std::fprintf(stderr, "[shaders] no dxcompiler.dll (error %lu): new shaders stay for wos_live.py\n", GetLastError());
    return {};
  }
  return [create](bool pixel, const std::vector<std::uint8_t>& code, std::uint32_t interp, std::string& error) {
    char why[400] = "";
    std::size_t size = 0;
    void* p = wos_translate_shader(create, pixel, code.data(), code.size(), interp, &size, why, sizeof why);
    std::vector<std::uint8_t> dxil;
    if (p) dxil.assign(static_cast<std::uint8_t*>(p), static_cast<std::uint8_t*>(p) + size);
    wos_translator_free(p);
    error = why;
    return dxil;
  };
#else
  return {};
#endif
}

inline int render_loop(FrameQueue& frames, const RenderOptions& o, const SwapTarget* target) {
  std::unique_ptr<wos_render::ShaderSource> shaders;
  if (o.cache) {
    auto cache = std::make_unique<wos_render::ShaderCache>(o.shader_dir);
    if (!o.stop_after) cache->set_translator(shader_translator());
    shaders = std::move(cache);
  }
  else shaders = std::make_unique<wos_render::ShaderDirectory>(o.shader_dir);
  wos_render::D3D12Renderer renderer(*shaders, o.warp);
  renderer.set_background(!o.stop_after);
#if !defined(WOS_PLAY_NO_GAME)
  wos_frames_resend_all();  // a new renderer has none of the game's memory yet
#endif
  ComPtr<IDXGISwapChain3> chain;
  UINT width = 1280, height = 720;
  if (o.window && target && target->create) {
    ComPtr<IDXGIFactory4> factory;
    if (target->size) target->size(width, height);
    if (SUCCEEDED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory)))) {
      ComPtr<IDXGISwapChain1> c1 = target->create(factory.Get(), renderer.queue(), width, height);
      if (c1) c1.As(&chain);
    }
  }
  const bool windowed = chain != nullptr;
  if (o.window && !windowed) std::fprintf(stderr, "[play] no swap chain; drawing offscreen\n");
  {
    const auto t0 = std::chrono::steady_clock::now();
    unsigned shown = ~0u;
    const unsigned n = renderer.preload([&](unsigned done, unsigned total) {
      const unsigned percent = done * 100 / std::max(1u, total);
      if (percent == shown) return;
      shown = percent;
      if (o.loading && chain) o.loading(chain.Get(), renderer.queue(), done, total);
      wchar_t title[120];
      std::swprintf(title, 120, L"Spider-Man: Web of Shadows (recompiled) - loading shaders %u%%", percent);
      if (target && target->title) target->title(title);
    });
    std::fprintf(stderr, "[play] %u pipelines ready in %.1f s\n", n,
                 std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  }
  if (o.loading && chain) o.loading(chain.Get(), renderer.queue(), 0, 0);
  frames.set_open();
  PictureShare share;
  std::vector<std::uint8_t> bytes;
  wos_replay::Capture cap;
  unsigned drawn = 0;
  auto since = std::chrono::steady_clock::now();
  unsigned since_drawn = 0;
  int rc = 0;
  // Where the time went over the last report window (ms, summed).
  double w_parse = 0, w_upload = 0, w_tex = 0, w_draws = 0, w_gpu = 0, w_present = 0, w_gpu_busy = 0;
  unsigned w_decoded = 0;
  double w_block_mb = 0;
  auto last_shown = std::chrono::steady_clock::now();
  std::vector<float> times;  // between the pictures of the last report window
  std::vector<float> gpu_times;  // the GPU's own time for each
  double worst_show = 0;
  // (The frame drawn before goes back through take() for the next one's bytes.)
  while (bytes.swap(cap.bytes), frames.take(bytes)) {
    frames.set_phase(1);
    auto t0 = std::chrono::steady_clock::now();
    const double waited = std::chrono::duration<double, std::milli>(t0 - last_shown).count();
    const bool ok = wos_replay::parse_capture(std::move(bytes), cap, false);
    w_parse += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (ok) {
      const std::uint8_t* live = nullptr;
#if !defined(WOS_PLAY_NO_GAME)
      live = wos_guest_physical();
#endif
      frames.set_phase(2);
      renderer.frame(cap, 1, ~std::size_t(0), live);
      {
        const auto& fs = renderer.stats();
        w_upload += fs.ms_upload;
        w_tex += fs.ms_textures;
        w_draws += fs.ms_draws;
        w_gpu += fs.ms_gpu;
        w_gpu_busy += fs.ms_gpu_busy;
        gpu_times.push_back(float(fs.ms_gpu_busy));
        w_decoded += fs.decoded;
        w_block_mb += double(fs.block_bytes) / (1024.0 * 1024.0);
      }
      frames.set_phase(3);
      t0 = std::chrono::steady_clock::now();
      share.look(renderer);  // before the picture is shown: work sent after that holds up the next one
      if (windowed) {
        UINT cw = width, ch = height;
        if (target->size) target->size(cw, ch);
        const bool resize = (cw != width || ch != height) && cw && ch;
        if (resize) renderer.wait_idle();  // no buffer may be in use
        if (resize && SUCCEEDED(chain->ResizeBuffers(0, cw, ch, DXGI_FORMAT_UNKNOWN, 0))) {
          width = cw;
          height = ch;
        }
        ComPtr<ID3D12Resource> buffer;
        if (SUCCEEDED(chain->GetBuffer(chain->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&buffer)))) {
          renderer.present(buffer.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, D3D12_RESOURCE_STATE_PRESENT);
          chain->Present(0, 0);
        }
      }
      const double show = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      w_present += show;
      worst_show = std::max(worst_show, show);
      ++drawn;
      ++since_drawn;
      // A stutter: say where the time went.
      const auto shown = std::chrono::steady_clock::now();
      const double whole = std::chrono::duration<double, std::milli>(shown - last_shown).count();
      last_shown = shown;
      times.push_back(float(whole));
      if (whole > 60 && drawn > 2) {
        const auto& fs = renderer.stats();
        std::fprintf(stderr,
                     "[slow] frame %u took %.0f ms: waited %.0f for the game, memory %.0f, textures %.0f (%u decoded), "
                     "draws %.0f (%u new pipelines, %u draws left out), gpu wait %.0f, show %.0f\n",
                     drawn, whole, waited, fs.ms_upload, fs.ms_textures, fs.decoded, fs.ms_draws, fs.new_pipelines,
                     fs.missing_shader, fs.ms_gpu, std::chrono::duration<double, std::milli>(shown - t0).count());
      }
    }
    bytes.clear();
    frames.set_phase(0);
    ++frames.drawn;
    const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - since).count();
    if (s >= 2.0) {
      const auto& st = renderer.stats();
      wchar_t title[200];
      std::swprintf(title, 200, L"Spider-Man: Web of Shadows (recompiled) - %.1f fps, %u draws, %u without shaders",
                    since_drawn / s, st.drawn, st.missing_shader);
      if (target && target->title) target->title(title);
      std::fprintf(stderr, "[play] %.1f frames per second drawn (%u handed over), %u draws, %u without shaders\n",
                   since_drawn / s, frames.handed.load(), st.drawn, st.missing_shader);
      if (since_drawn) {
        const double n = since_drawn;
        std::fprintf(stderr,
                     "[play] ms per frame: read %.1f, memory %.1f (%.1f MB changed), textures %.1f (%.1f decoded), "
                     "draws %.1f, gpu wait %.1f (busy %.1f), show %.1f; memory in use %u MB\n",
                     w_parse / n, w_upload / n, w_block_mb / n, w_tex / n, w_decoded / n, w_draws / n, w_gpu / n,
                     w_gpu_busy / n, w_present / n, wos_play_memory_mb());
      }
      if (!times.empty()) {  // drops hide in an average: how even the pictures came
        std::sort(times.begin(), times.end());
        const auto late = times.end() - std::upper_bound(times.begin(), times.end(), 20.0f);
        std::sort(gpu_times.begin(), gpu_times.end());
        std::fprintf(stderr,
                     "[pace] of %zu pictures %d later than 20 ms; half within %.1f, 95%% within %.1f, worst %.1f; GPU 95%% "
                     "within %.1f, worst %.1f; worst show %.1f\n",
                     times.size(), int(late), times[times.size() / 2], times[times.size() * 95 / 100], times.back(),
                     gpu_times[gpu_times.size() * 95 / 100], gpu_times.back(), worst_show);
        times.clear();
        gpu_times.clear();
        worst_show = 0;
      }
      w_parse = w_upload = w_tex = w_draws = w_gpu = w_present = w_gpu_busy = 0;
      w_decoded = 0;
      w_block_mb = 0;
      since = std::chrono::steady_clock::now();
      since_drawn = 0;
    }
    if (o.stop_after && drawn >= o.stop_after) break;
  }
  renderer.wait_idle();  // the swap chain goes away before the renderer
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

// Prints every 5 seconds how far frames got, so a log shows where a stop is.
inline void start_watchdog(FrameQueue& frames) {
  std::thread([&frames] {
    static const char* names[] = {"waiting for the game's next frame", "reading a frame", "drawing a frame",
                                  "showing a frame"};
    for (;;) {
      std::this_thread::sleep_for(std::chrono::seconds(5));
      const long long now = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now().time_since_epoch()).count();
      const int p = frames.phase.load();
      std::fprintf(stderr, "[play] %u frames handed over, %u drawn; %s for %.1f s\n", frames.handed.load(),
                   frames.drawn.load(), names[p & 3], (now - frames.phase_since.load()) / 1000.0);
      std::fflush(stderr);
    }
  }).detach();
}

}  // namespace wos_play
