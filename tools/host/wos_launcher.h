// SPDX-License-Identifier: MIT
// The start screen of the PC program and of the Xbox/UWP app: finds the game's folder
// (or lets the player pick it), offers the picture's settings, remembers them, and
// shows how far the shaders are before the game starts.
// Everything is drawn into a picture in memory and copied to the window, so it
// needs no shaders and no UI framework.
#pragma once
#include "../boot_probe/host_files.h"
#include "wos_font.h"
#include "wos_keys.h"
#include "wos_play_common.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace wos_launcher {

using wos_play::ComPtr;

// ---- Picture ----------------------------------------------------------------------------
struct Canvas {
  int width = 0, height = 0;
  std::vector<std::uint32_t> px;  // R8G8B8A8
  float scale = 1;                // window pixels per layout unit (the layout is 1280x720)

  void resize(int w, int h) {
    width = w;
    height = h;
    scale = std::min(w / 1280.0f, h / 720.0f);
    px.assign(std::size_t(w) * h, 0xFF000000u);
  }
  static std::uint32_t mix(std::uint32_t a, std::uint32_t b, unsigned t) {  // t: 0..255
    std::uint32_t r = 0xFF000000u;
    for (int s = 0; s < 24; s += 8) r |= ((((a >> s) & 255u) * (255 - t) + ((b >> s) & 255u) * t + 128) * 257 >> 16) << s;
    return r;
  }
  void box(float x, float y, float w, float h, std::uint32_t c) {
    const int x0 = std::max(0, int(x * scale)), x1 = std::min(width, int((x + w) * scale));
    const int y0 = std::max(0, int(y * scale)), y1 = std::min(height, int((y + h) * scale));
    for (int j = y0; j < y1; ++j)
      for (int i = x0; i < x1; ++i) px[std::size_t(j) * width + i] = c;
  }
  // Paints `c` over the part of the box where `cover(x, y)` (window pixels, 0..1) says so.
  template <class Cover>
  void paint(float x0, float y0, float x1, float y1, std::uint32_t c, float alpha, Cover cover) {
    for (int j = std::max(0, int(y0) - 1); j < std::min(height, int(y1) + 2); ++j)
      for (int i = std::max(0, int(x0) - 1); i < std::min(width, int(x1) + 2); ++i) {
        const float a = std::clamp(cover(float(i) + 0.5f, float(j) + 0.5f), 0.0f, 1.0f) * alpha;
        if (a <= 0) continue;
        std::uint32_t& p = px[std::size_t(j) * width + i];
        p = mix(p, c, unsigned(a * 255 + 0.5f));
      }
  }
  // A box with round corners; `edge` > 0: only its outline, that wide.
  void round(float x, float y, float w, float h, float radius, std::uint32_t c, float alpha, float edge = 0) {
    const float s = scale, hw = w * s / 2, hh = h * s / 2, mx = x * s + hw, my = y * s + hh;
    const float r = std::min({radius * s, hw, hh}), wide = edge * s;
    const auto cover = [=](float u, float v) {
      const float dx = std::abs(u - mx) - hw + r, dy = std::abs(v - my) - hh + r;
      const float out = (dx > 0 && dy > 0 ? std::sqrt(dx * dx + dy * dy) : std::max(dx, dy)) - r;
      return wide > 0 ? std::min(0.5f - out, out + wide + 0.5f) : 0.5f - out;
    };
    // Row by row: only the ends need looking at closely.
    const unsigned whole = unsigned(alpha * 255 + 0.5f);
    for (int j = std::max(0, int(y * s) - 1); j < std::min(height, int((y + h) * s) + 2); ++j) {
      const float v = float(j) + 0.5f, dy = std::abs(v - my);
      const bool flat = wide <= 0 ? dy < hh - 1 : dy < hh - wide - 1;  // not in the upper or lower edge
      const float side = dy < hh - r ? hw - 1 : hw - r;                // so far from the middle all is alike
      const int i0 = std::max(0, int(x * s) - 1), i1 = std::min(width, int((x + w) * s) + 2);
      const int a = std::clamp(int(mx - side + (wide > 0 ? wide : 0)) + 1, i0, i1), b = std::clamp(int(mx + side - (wide > 0 ? wide : 0)) - 1, a, i1);
      std::uint32_t* row = px.data() + std::size_t(j) * width;
      auto some = [&](int from, int to) {
        for (int i = from; i < to; ++i) {
          const float k = std::clamp(cover(float(i) + 0.5f, v), 0.0f, 1.0f) * alpha;
          if (k > 0) row[i] = mix(row[i], c, unsigned(k * 255 + 0.5f));
        }
      };
      if (!flat) {
        some(i0, i1);
        continue;
      }
      some(i0, a);
      if (wide <= 0)
        for (int i = a; i < b; ++i) row[i] = mix(row[i], c, whole);
      some(b, i1);
    }
  }
  void line(float x0, float y0, float x1, float y1, float wide, std::uint32_t c, float alpha) {
    x0 *= scale;
    y0 *= scale;
    x1 *= scale;
    y1 *= scale;
    const float half = wide * scale / 2, dx = x1 - x0, dy = y1 - y0, len2 = std::max(1e-6f, dx * dx + dy * dy);
    paint(std::min(x0, x1) - half, std::min(y0, y1) - half, std::max(x0, x1) + half, std::max(y0, y1) + half, c, alpha,
          [=](float x, float y) {
            const float t = std::clamp(((x - x0) * dx + (y - y0) * dy) / len2, 0.0f, 1.0f);
            const float ex = x - x0 - t * dx, ey = y - y0 - t * dy;
            return half + 0.5f - std::sqrt(ex * ex + ey * ey);
          });
  }
  static const std::vector<std::uint8_t>& font() {
    static const std::vector<std::uint8_t> bits = [] {
      std::vector<std::uint8_t> b;
      b.reserve(kFontBytes);
      for (std::size_t i = 0; i < sizeof kFontPacked; ++i) {
        if (kFontPacked[i]) b.push_back(kFontPacked[i]);
        else b.insert(b.end(), kFontPacked[++i], 0);
      }
      return b;
    }();
    return bits;
  }
  static int glyph(char ch) { const auto c = static_cast<unsigned char>(ch); return c >= 32 ? c - 32 : '?' - 32; }
  static float text_width(const std::string& s, float size) {
    float w = 0;
    for (char ch : s) w += float(kFontGlyphs[glyph(ch)].advance);
    return w * size / 48.0f;
  }
  // `size`: letter height unit of the font (48 = as baked). Returns the end x.
  float text(float x, float y, const std::string& s, float size, std::uint32_t c) {
    const auto& bits = font();
    const float k = size / 48.0f * scale;  // window pixels per font pixel
    const float step = 1.0f / k;
    for (char ch : s) {
      const FontGlyph& g = kFontGlyphs[glyph(ch)];
      const int x0 = int(x * scale), y0 = int(y * scale);
      auto cover = [&](int gx, int gy) -> unsigned {
        if (gx < 0 || gy < 0 || gx >= g.width || gy >= kFontHeight) return 0;
        const unsigned i = unsigned(gy) * unsigned(g.width) + unsigned(gx);
        return (bits[g.at + i / 2] >> (i & 1 ? 4 : 0)) & 15u;
      };
      for (int j = 0; j < int(kFontHeight * k); ++j)
        for (int i = 0; i < int(float(g.width) * k); ++i) {
          const int X = x0 + i, Y = y0 + j;
          if (X < 0 || Y < 0 || X >= width || Y >= height) continue;
          std::uint32_t& p = px[std::size_t(Y) * width + X];
          if (step < 1) {  // larger than the font was made: between its pixels
            const float u = (float(i) + 0.5f) * step - 0.5f, v = (float(j) + 0.5f) * step - 0.5f;
            const int gx = int(std::floor(u)), gy = int(std::floor(v));
            const float fx = u - float(gx), fy = v - float(gy);
            const float top = float(cover(gx, gy)) * (1 - fx) + float(cover(gx + 1, gy)) * fx;
            const float low = float(cover(gx, gy + 1)) * (1 - fx) + float(cover(gx + 1, gy + 1)) * fx;
            const float all = top * (1 - fy) + low * fy;
            if (all > 0) p = mix(p, c, unsigned(all * 17));
            continue;
          }
          // Mean of the font pixels under this one.
          const int ax = int(float(i) * step), bx = std::max(ax + 1, int(float(i + 1) * step));
          const int ay = int(float(j) * step), by = std::max(ay + 1, int(float(j + 1) * step));
          unsigned sum = 0;
          for (int v = ay; v < by; ++v)
            for (int u = ax; u < bx; ++u) sum += cover(u, v);
          if (!sum) continue;
          p = mix(p, c, sum * 17 / unsigned((bx - ax) * (by - ay)));
        }
      x += float(g.advance) * size / 48.0f;
    }
    return x;
  }
};

// UTF-8 to the font's Latin-1.
inline std::string plain(const std::string& s) {
  std::string r;
  for (std::size_t i = 0; i < s.size(); ++i) {
    const auto c = static_cast<unsigned char>(s[i]);
    if (c < 0x80) r += s[i];
    else if ((c == 0xC2 || c == 0xC3) && i + 1 < s.size()) r += char((c & 3u) << 6 | (static_cast<unsigned char>(s[++i]) & 63u));
    else if (c >= 0xC0) r += '?';
  }
  return r;
}

// A path or a file's name as the font has it. The system gives them to the app as
// UTF-8, and to the PC program in the PC's own code page (Latin-1, but for a few).
inline std::string shown(const std::string& path) {
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP
  return plain(path);
#else
  return path;
#endif
}
// Cuts the beginning off a text (in the font's letters) wider than `most` units.
inline std::string fit(std::string s, float size, float most) {
  if (Canvas::text_width(s, size) <= most) return s;
  while (s.size() > 4 && Canvas::text_width("..." + s, size) > most) s.erase(0, 1);
  return "..." + s;
}
inline std::vector<std::string> wrap(const std::string& s, float size, float most) {
  std::vector<std::string> lines(1);
  for (std::size_t i = 0; i < s.size();) {
    const std::size_t end = std::min(s.size(), s.find(' ', i));
    const std::string word = s.substr(i, end - i);
    std::string& last = lines.back();
    if (last.empty()) last = word;
    else if (Canvas::text_width(last + " " + word, size) <= most) last += " " + word;
    else lines.push_back(word);
    i = end + 1;
  }
  return lines;
}

// ---- Window ------------------------------------------------------------------------------
class Screen {
 public:
  explicit Screen(const wos_play::SwapTarget& target) : target_(target) {
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)))) return;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) return;
    D3D12_COMMAND_QUEUE_DESC qd{};
    device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
    if (!queue_ || !start()) return;
    UINT w = 1280, h = 720;
    target_.size(w, h);
    const ComPtr<IDXGISwapChain1> c = target_.create(factory_.Get(), queue_.Get(), w, h);
    if (c) c.As(&chain_);
    canvas.resize(int(w), int(h));
  }
  // On a window's swap chain that is there already (the game's).
  Screen(IDXGISwapChain3* chain, ID3D12CommandQueue* queue) : queue_(queue) {
    DXGI_SWAP_CHAIN_DESC1 sd{};
    if (FAILED(queue->GetDevice(IID_PPV_ARGS(&device_))) || FAILED(chain->GetDesc1(&sd)) || !start()) return;
    chain_ = chain;
    canvas.resize(int(sd.Width), int(sd.Height));
  }
  Screen(const Screen&) = delete;
  ~Screen() {
    if (fence_) wait();
    if (event_) CloseHandle(event_);
  }
  bool ok() const { return chain_ != nullptr; }
  // Follows the window's size; true when the picture must be drawn again.
  bool resized() {
    UINT w = 0, h = 0;
    target_.size(w, h);
    if (!w || !h || (int(w) == canvas.width && int(h) == canvas.height)) return false;
    wait();
    if (FAILED(chain_->ResizeBuffers(0, w, h, DXGI_FORMAT_UNKNOWN, 0))) return false;
    canvas.resize(int(w), int(h));
    upload_.Reset();
    return true;
  }
  void show() {
    const UINT pitch = (UINT(canvas.width) * 4 + 255u) & ~255u;
    if (!upload_) {
      D3D12_HEAP_PROPERTIES hp{};
      hp.Type = D3D12_HEAP_TYPE_UPLOAD;
      D3D12_RESOURCE_DESC rd{};
      rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
      rd.Width = UINT64(pitch) * UINT(canvas.height);
      rd.Height = rd.DepthOrArraySize = rd.MipLevels = 1;
      rd.SampleDesc.Count = 1;
      rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
      if (FAILED(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, D3D12_RESOURCE_STATE_GENERIC_READ,
                                                  nullptr, IID_PPV_ARGS(&upload_))))
        return;
    }
    std::uint8_t* to = nullptr;
    const D3D12_RANGE none{0, 0};
    if (FAILED(upload_->Map(0, &none, reinterpret_cast<void**>(&to)))) return;
    for (int y = 0; y < canvas.height; ++y)
      std::memcpy(to + std::size_t(y) * pitch, canvas.px.data() + std::size_t(y) * canvas.width, std::size_t(canvas.width) * 4);
    upload_->Unmap(0, nullptr);
    ComPtr<ID3D12Resource> back;
    if (FAILED(chain_->GetBuffer(chain_->GetCurrentBackBufferIndex(), IID_PPV_ARGS(&back)))) return;
    allocator_->Reset();
    list_->Reset(allocator_.Get(), nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition.pResource = back.Get();
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    list_->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{}, src{};
    dst.pResource = back.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    src.pResource = upload_.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, UINT(canvas.width), UINT(canvas.height), 1, pitch};
    list_->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    list_->ResourceBarrier(1, &b);
    list_->Close();
    ID3D12CommandList* lists[] = {list_.Get()};
    queue_->ExecuteCommandLists(1, lists);
    chain_->Present(1, 0);
    wait();
  }

  Canvas canvas;

 private:
  bool start() {
    device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_));
    device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_));
    device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    return list_ && fence_ && SUCCEEDED(list_->Close());
  }
  void wait() {
    if (!queue_ || !fence_) return;
    queue_->Signal(fence_.Get(), ++value_);
    if (fence_->GetCompletedValue() < value_) {
      fence_->SetEventOnCompletion(value_, event_);
      WaitForSingleObject(event_, INFINITE);
    }
  }
  wos_play::SwapTarget target_;
  ComPtr<IDXGIFactory4> factory_;
  ComPtr<ID3D12Device> device_;
  ComPtr<ID3D12CommandQueue> queue_;
  ComPtr<ID3D12CommandAllocator> allocator_;
  ComPtr<ID3D12GraphicsCommandList> list_;
  ComPtr<ID3D12Fence> fence_;
  ComPtr<IDXGISwapChain3> chain_;
  ComPtr<ID3D12Resource> upload_;
  HANDLE event_ = nullptr;
  UINT64 value_ = 0;
};

// ---- Choices ------------------------------------------------------------------------------
struct Settings {
  std::string game;
  int fps = 60;      // 30, 60, or 90 and 120 (experimental, untested)
  bool fps_told = false;  // the notice on 90 and 120 was shown once
  int lines = 1080;  // of the picture: 720 (the game's own), 1080, 1440 or 2160
  bool textures = true;  // the better ones (texturas.wtp in the game's folder)
  bool dark = true;  // our darker look, with shade where things touch; false: the game's own
  int aniso = 16;    // texture filter at low angles: 1 (the game's own) or 16
  int smooth = 0;    // samples per pixel for smooth edges: 0, 2 or 4 (the console's)
  bool full = true;  // the whole monitor (PC)
  wos_keys::Keys keys = wos_keys::first_keys();  // PC
  int mouse = 5;     // how fast the mouse turns the camera, 1..10 (PC)
};
constexpr char kDarkLook[] = "8 2 0.3 0 0 0 0.7 -0.15 0";  // WOS_RENDER_LIGHT
constexpr int kLines[] = {720, 1080, 1440, 2160};
constexpr int kFps[] = {30, 60, 90, 120};
constexpr int kSmooth[] = {0, 2, 4};
// The choice `step` after `now`, or `otherwise` when `now` is none of them.
template <std::size_t N>
int turned(const int (&all)[N], int now, int step, int otherwise) {
  for (std::size_t i = 0; i < N; ++i)
    if (all[i] == now) return all[(i + N + std::size_t(step)) % N];
  return otherwise;
}
inline Settings load(const std::string& path) {
  Settings s;
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("game=", 0) == 0) s.game = line.substr(5);
    if (line.rfind("fps=", 0) == 0) s.fps = turned(kFps, std::atoi(line.c_str() + 4), 0, 30);
    if (line.rfind("fps_told=", 0) == 0) s.fps_told = line != "fps_told=0";
    if (line.rfind("lines=", 0) == 0) s.lines = turned(kLines, std::atoi(line.c_str() + 6), 0, 1080);
    if (line.rfind("dark=", 0) == 0) s.dark = line != "dark=0";
    if (line.rfind("aniso=", 0) == 0) s.aniso = line == "aniso=1" ? 1 : 16;
    if (line.rfind("textures=", 0) == 0) s.textures = line != "textures=0";
    if (line.rfind("smooth=", 0) == 0) s.smooth = turned(kSmooth, std::atoi(line.c_str() + 7), 0, 0);
    if (line.rfind("full=", 0) == 0) s.full = line != "full=0";
    if (line.rfind("mouse=", 0) == 0) s.mouse = std::clamp(std::atoi(line.c_str() + 6), 1, 10);
    for (std::size_t i = 0; line.rfind("key_", 0) == 0 && i < wos_keys::kCount; ++i) {
      const std::string name = std::string("key_") + wos_keys::kActions[i].id + "=";
      if (line.rfind(name, 0) == 0) s.keys[i] = std::atoi(line.c_str() + name.size()) & 255;
    }
  }
  return s;
}
inline void save(const std::string& path, const Settings& s) {
  std::ofstream out(path);
  out << "game=" << s.game << "\nfps=" << s.fps << "\nfps_told=" << (s.fps_told ? 1 : 0) << "\nlines=" << s.lines << "\nsmooth=" << s.smooth
                      << "\ndark=" << (s.dark ? 1 : 0) << "\naniso=" << s.aniso << "\ntextures=" << (s.textures ? 1 : 0)
      << "\nfull=" << (s.full ? 1 : 0) << "\nmouse=" << s.mouse << "\n";
  for (std::size_t i = 0; i < wos_keys::kCount; ++i) out << "key_" << wos_keys::kActions[i].id << "=" << s.keys[i] << "\n";
}

inline bool same(std::string a, const char* b) {
  for (char& c : a) c = char(std::tolower(static_cast<unsigned char>(c)));
  return a == b;
}
// The game's folder holds default.xex and the sound and packs folders.
inline bool is_game(const std::vector<WosHostEntry>& entries) {
  bool xex = false, sound = false, packs = false;
  for (const auto& e : entries) {
    xex = xex || (!e.directory && same(e.name, "default.xex"));
    sound = sound || (e.directory && same(e.name, "sound"));
    packs = packs || (e.directory && same(e.name, "packs"));
  }
  return xex && sound && packs;
}
inline bool is_game(const std::string& folder) {
  std::vector<WosHostEntry> e;
  return !folder.empty() && wos_host_list(folder, e) && is_game(e);
}
inline std::string join(const std::string& a, const std::string& b) {
  return !a.empty() && (a.back() == '\\' || a.back() == '/') ? a + b : a + "\\" + b;
}
// The file of better textures lies in the game's folder.
inline std::string textures_of(const std::string& game) { return join(game, "texturas.wtp"); }
inline bool has_textures(const std::string& game) {
  std::FILE* f = game.empty() ? nullptr : wos_host_open(textures_of(game));
  if (f) std::fclose(f);
  return f != nullptr;
}
inline std::vector<std::string> drives() {
  std::vector<std::string> r;
  std::vector<WosHostEntry> e;
  // WOS_LAUNCHER_ROOT: a folder to show as one more drive (tests on a PC).
  if (const char* root = std::getenv("WOS_LAUNCHER_ROOT")) r.push_back(root);
  for (char c = 'D'; c <= 'Z'; ++c) {
    const std::string root = std::string(1, c) + ":\\";
    if (wos_host_list(root, e) && !e.empty()) r.push_back(root);
  }
  return r;
}
// Looks in the drives' roots and two folders down.
inline void find_games(const std::string& folder, int depth, std::vector<std::string>& found) {
  std::vector<WosHostEntry> e;
  if (!wos_host_list(folder, e)) return;
  if (is_game(e)) {
    found.push_back(folder);
    return;
  }
  if (!depth) return;
  unsigned looked = 0;
  for (const auto& x : e)
    if (x.directory && x.name[0] != '$' && x.name != "System Volume Information" && ++looked <= 64)
      find_games(join(folder, x.name), depth - 1, found);
}

// ---- The start screen ----------------------------------------------------------------------
constexpr std::uint32_t rgb(std::uint32_t c) {  // 0xRRGGBB as the picture keeps it
  return 0xFF000000u | (c & 0xFFu) << 16 | (c & 0xFF00u) | (c >> 16 & 0xFFu);
}
constexpr std::uint32_t kRed = rgb(0xD6202E), kText = rgb(0xF4F4F6), kSoft = rgb(0xA3AABB), kGood = rgb(0x8FE0A0),
                        kBad = rgb(0xFF9C8C), kPanel = rgb(0x141A2C), kWhite = rgb(0xFFFFFF), kTrack = rgb(0x2A3146);

// A city at night with a web in the corner, drawn from numbers alone.
inline void draw_night(Canvas& c) {
  for (int y = 0; y < c.height; ++y) {
    const float t = float(y) / float(c.height);
    const std::uint32_t low =
        Canvas::mix(rgb(0x0A0E1E), rgb(0x5A1220), unsigned(std::clamp((t - 0.35f) / 0.65f, 0.0f, 1.0f) * 255));
    std::fill_n(c.px.begin() + std::ptrdiff_t(y) * c.width, c.width,
                Canvas::mix(rgb(0x05070F), low, unsigned(std::min(1.0f, t * 3) * 255)));
  }
  const float w = float(c.width) / c.scale, h = float(c.height) / c.scale;
  unsigned seed = 7;
  auto dice = [&seed](unsigned n) {
    seed = seed * 1664525u + 1013904223u;
    return (seed >> 16) % n;
  };
  const struct { float top; unsigned spread; std::uint32_t wall, light; unsigned lit; } rows[] = {
      {330, 210, rgb(0x1B1326), rgb(0x4A3038), 9},
      {430, 190, rgb(0x0E0D1A), rgb(0x8A6238), 7},
      {540, 130, rgb(0x07080F), rgb(0xC08A48), 8}};
  for (const auto& r : rows)
    for (float x = -20; x < w;) {
      const float wide = 46 + float(dice(70)), top = r.top + float(dice(r.spread));
      c.box(x, top, wide, h - top, r.wall);
      if (dice(3) == 0) c.box(x + wide / 2 - 1, top - 34, 2, 34, r.wall);
      for (float v = top + 10; v < h - 8; v += 14)
        for (float u = x + 7; u < x + wide - 9; u += 11)
          if (dice(r.lit) == 0) c.box(u, v, 4, 6, r.light);
      x += wide + float(dice(9));
    }
  // The web: threads from the corner, and sagging ones between them.
  constexpr int kThreads = 8, kRings = 9;
  const std::uint32_t thread = rgb(0xAEB6CC);
  auto at = [&](int i, float reach) {
    const float a = 3.14159265f / 2 * (float(i) / float(kThreads));
    return std::array<float, 2>{w - std::cos(a) * reach, std::sin(a) * reach};
  };
  for (int i = 0; i <= kThreads; ++i) {
    const auto end = at(i, 460);
    c.line(w, 0, end[0], end[1], 1.2f, thread, 0.22f);
    for (int k = 1; i < kThreads && k <= kRings; ++k) {
      const float reach = 10 + 4.8f * float(k * k);
      const auto a = at(i, reach), b = at(i + 1, reach);
      const float mx = ((a[0] + b[0]) / 2 - w) * 0.86f + w, my = (a[1] + b[1]) / 2 * 0.86f;
      constexpr int kBits = 10;
      float x = a[0], y = a[1];
      for (int s = 1; s <= kBits; ++s) {
        const float t = float(s) / kBits, u = 1 - t;
        const float nx = u * u * a[0] + 2 * u * t * mx + t * t * b[0], ny = u * u * a[1] + 2 * u * t * my + t * t * b[1];
        c.line(x, y, nx, ny, 1.1f, thread, 0.18f);
        x = nx;
        y = ny;
      }
    }
  }
}
inline void draw_title(Canvas& c, float x, float y) {
  c.box(x, y + 6, 5, 74, kRed);
  c.text(x + 22, y, "Spider UWP", 50, kText);
  c.text(x + 24, y + 56, "Web of Shadows", 23, kSoft);
}

// What the start screen needs of the program it is in.
struct Host {
  // Buttons as XINPUT bits: 1 up, 2 down, 4 left, 8 right, 0x1010 A and Start, 0x2000 B, 0x8000 Y.
  std::function<unsigned()> buttons;
  std::vector<std::string> extra;  // folders to look for the game in, besides the drives
  std::function<void(const Settings&)> save;
  // Only on a PC:
  bool keyboard = false;                                       // names keys instead of buttons
  std::function<bool(float& x, float& y, bool& click)> mouse;  // in window pixels; false: not over it
  std::function<bool(std::string&)> pick_folder;               // the system's own window for it
  std::function<bool()> is_full;
  std::function<void(bool)> set_full;
  bool can_quit = false;
  std::function<std::string(int)> key_name;  // set: the keys can be chosen
  std::function<int(bool)> pressed;          // the key or mouse button pressed since pressed(true); 0: none
  std::function<int()> wheel;                // of the mouse, in steps since the last call; up is above 0
};
enum class Answer { play, quit, failed };

// Runs until the player starts the game; the folder is then in settings.game.
inline Answer run(const wos_play::SwapTarget& target, const Host& host, Settings& settings) {
  Screen screen(target);
  if (!screen.ok()) return Answer::failed;
  Canvas& c = screen.canvas;

  enum class Do { play, game, fps, lines, smooth, aniso, dark, full, textures, quit, open, use, keys, reset, mouse, key };
  struct Item {
    Do act;
    std::string label, value, about;  // as the font has them: plain() or shown()
    std::string path;
    int action = 0;  // Do::key: of wos_keys::kActions
  };
  std::vector<Item> items;
  std::vector<std::string> found;
  std::string folder, message;  // folder: the one being looked into; empty: the drives
  bool browsing = false, bad = false, ready = false;  // browsing: a page of its own, folders or keys
  bool keys_page = false, waiting = false;            // waiting: for the key of the picked action
  int pick = 0;
  std::vector<std::uint32_t> night;
  int night_w = 0, night_h = 0;

  auto say = [&](const std::string& s, bool is_bad) {
    message = plain(s);
    bad = is_bad;
  };
  constexpr int kRows = 9;  // of folders on one page
  auto first_row = [&] { return std::clamp(pick - kRows / 2, 0, std::max(0, int(items.size()) - kRows)); };
  // Where an item is: x, y, w, h in layout units; h 0 when it is out of sight.
  auto place = [&](int i) -> std::array<float, 4> {
    if (browsing) {
      const int row = i - first_row();
      return {64, 150 + float(row) * 50, 1152, row >= 0 && row < kRows ? 44.0f : 0.0f};
    }
    if (i == 0) return {64, 150, 660, 68};
    return {64, 230 + float(i - 1) * 42, 660, 37};
  };
  auto key = [&](float x, const char* pad, const char* keys, std::uint32_t colour, const std::string& what) {
    const std::string name = host.keyboard ? keys : pad;
    const float w = std::max(26.0f, Canvas::text_width(name, 17) + 16);
    c.round(x, 671, w, 26, host.keyboard ? 6.0f : 13.0f, host.keyboard ? rgb(0x39415A) : colour, 1);
    c.text(x + (w - Canvas::text_width(name, 17)) / 2, 672, name, 17, host.keyboard ? kText : rgb(0x0B0F1C));
    return c.text(x + w + 9, 671, what, 19, kSoft) + 30;
  };
  // How much the choices ask of the graphics chip, from the times measured on ours.
  auto weight = [&] {
    const float picture = settings.lines == 2160 ? 37.0f : settings.lines == 1440 ? 19.0f : settings.lines == 1080 ? 12.0f : 7.0f;
    return (picture * (settings.smooth == 4 ? 1.5f : settings.smooth == 2 ? 1.25f : 1.0f) +
            (settings.aniso > 1 ? picture * 0.12f : 0.0f) + (settings.dark ? 2 + picture * 0.12f : 0.0f)) *
           std::max(1.0f, float(settings.fps) / 60.0f);  // more pictures each second, less time for each
  };
  auto draw = [&] {
    const auto t0 = std::chrono::steady_clock::now();
    if (night_w != c.width || night_h != c.height) {
      draw_night(c);
      night = c.px;
      night_w = c.width;
      night_h = c.height;
    }
    c.px = night;
    draw_title(c, 64, 36);
    for (int i = 0; i < int(items.size()); ++i) {
      const auto at = place(i);
      const float x = at[0], y = at[1], w = at[2], h = at[3];
      if (h <= 0) continue;
      const Item& it = items[std::size_t(i)];
      const bool on = i == pick;
      if (it.act == Do::play) {
        c.round(x, y, w, h, 12, ready ? kRed : kPanel, on ? 1.0f : 0.72f);
        if (on) c.round(x - 3, y - 3, w + 6, h + 6, 15, kWhite, 0.85f, 2);
        c.text(x + 26, y + 10, it.label, 34, ready ? kText : kSoft);
        const std::string where = fit(it.value, 17, 400);
        c.text(x + w - 24 - Canvas::text_width(where, 17), y + 23, where, 17, ready ? kText : kSoft);
        continue;
      }
      c.round(x, y, w, h, 8, on ? kRed : kPanel, on ? 0.95f : 0.80f);
      const float size = browsing ? 23.0f : 21.0f, ty = y + (h - size * float(kFontHeight) / 48) / 2;
      c.text(x + 18, ty, fit(it.label, size, 860), size, kText);
      if (it.act == Do::key) c.text(x + 640, ty + 2, plain(wos_keys::kActions[it.action].button), 19, on ? kText : kSoft);
      const bool turns = it.act == Do::mouse || (!browsing && it.act != Do::quit && it.act != Do::keys) && !(it.act == Do::game && found.size() < 2);
      const std::string v = fit(waiting && on ? "aperte uma tecla..." : it.value, size, browsing ? 240.0f : 360.0f);
      const float right = x + w - (turns ? 38 : 18), vw = Canvas::text_width(v, size);
      if (!v.empty()) c.text(right - vw, ty, v, size, on ? kText : browsing ? kGood : kSoft);
      if (turns && on) {
        const float m = y + h / 2, l = right - vw - 12, r = x + w - 24;
        c.line(l, m - 6, l - 6, m, 2, kWhite, 1);
        c.line(l - 6, m, l, m + 6, 2, kWhite, 1);
        c.line(r, m - 6, r + 6, m, 2, kWhite, 1);
        c.line(r + 6, m, r, m + 6, 2, kWhite, 1);
      }
    }
    if (browsing) {
      c.text(470, 60, keys_page ? "Teclas e mouse" : folder.empty() ? "Escolha a unidade" : fit(shown(folder), 24, 740), 24, kText);
    } else if (!items.empty()) {
      const Item& it = items[std::size_t(pick)];
      c.round(764, 150, 452, 436, 14, kPanel, 0.88f);
      c.text(790, 168, it.act == Do::play ? "Come\xE7" "ar" : it.label, 27, kText);
      c.box(790, 212, 44, 3, kRed);
      float y = 232;
      for (const std::string& line : wrap(it.about, 20, 400)) {
        c.text(790, y, line, 20, kSoft);
        y += 29;
      }
      const float ask = weight();
      const int step = ask < 11 ? 0 : ask < 19 ? 1 : ask < 32 ? 2 : 3;
      const char* names[] = {"leve", "m\xE9" "dio", "pesado", "muito pesado"};
      const std::uint32_t colours[] = {rgb(0x57C785), rgb(0xE8C14A), rgb(0xEE8A3C), rgb(0xE0384A)};
      c.text(790, 512, plain("Peso para a placa de vídeo"), 18, kSoft);
      c.text(1190 - Canvas::text_width(names[step], 18), 512, names[step], 18, colours[step]);
      c.round(790, 548, 400, 12, 6, kTrack, 1);
      c.round(790, 548, std::max(12.0f, 400 * std::min(1.0f, ask / 64)), 12, 6, colours[step], 1);
    }
    if (!message.empty()) {
      c.round(64, 620, Canvas::text_width(message, 19) + 32, 36, 10, kPanel, 0.92f);
      c.text(80, 624, message, 19, bad ? kBad : kGood);
    }
    c.round(-20, 662, float(c.width) / c.scale + 40, 80, 0, rgb(0x05070F), 0.82f);
    float x = key(64, "A", "Enter", rgb(0x6CC24A), keys_page ? "trocar" : browsing ? "abrir" : "escolher");
    if (browsing) x = key(x, "B", "Esc", rgb(0xE0484E), "voltar");
    if (!keys_page) x = key(x, "Y", "F5", rgb(0xF0B93A), browsing ? "atualizar" : "procurar o jogo");
    if (host.set_full) key(x, "", "Alt+Enter", 0, "tela cheia");
    screen.show();
    if (std::getenv("WOS_LAUNCHER_TIMES"))
      std::fprintf(stderr, "[launcher] drawn in %.1f ms\n",
                   std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  };
  auto home = [&](Do on) {
    browsing = keys_page = false;
    items.clear();
    ready = is_game(settings.game);
    const bool some = !settings.game.empty();
    auto add = [&](Do act, const char* label, const std::string& value, const std::string& about) {
      items.push_back({act, plain(label), value, plain(about), "", 0});
    };
    add(Do::play, "Jogar", ready ? shown(settings.game) : plain(some ? "pasta não encontrada" : "escolha a pasta do jogo"),
        ready ? "Na primeira vez os shaders são preparados antes de o jogo abrir, o que leva um pouco. Depois disso é rápido."
              : "Escolha antes a pasta com os arquivos do jogo (a que tem default.xex, sound e packs).");
    add(Do::game, "Pasta do jogo", some ? shown(settings.game) : "escolher",
        std::string("A pasta com os arquivos da sua cópia do jogo: default.xex, sound e packs.") +
            (found.size() > 1 ? " Esquerda e direita trocam entre as que foram encontradas." : ""));
    add(Do::lines, "Resolução interna", settings.lines == 2160 ? "4K" : std::to_string(settings.lines) + "p",
        settings.lines == 720    ? "720p: a resolução do jogo original."
        : settings.lines == 1080 ? "1080p: imagem nítida. É a melhor escolha para manter 60 quadros."
        : settings.lines == 1440 ? "1440p: mais nítida. Em uma tela de 1080p também deixa as bordas mais lisas."
                                 : "4K: a mais nítida e a mais pesada. Pede uma placa forte; no Xbox Series S pode não manter "
                                   "60 quadros.");
    add(Do::fps, "Quadros por segundo", std::to_string(settings.fps) + (settings.fps > 60 ? " (experimental)" : ""),
        settings.fps > 60
            ? "Experimental: 90 e 120 não foram testados, por limitações do computador usado para desenvolver. "
              "Entraram a pedido dos usuários. Só fazem diferença numa tela de 90 ou 120 Hz. Se algo correr rápido "
              "demais, como a física, as animações ou o balanço na teia, volte para 60."
            : "60 deixa tudo mais fluido, com o jogo na velocidade certa. 30 é o do Xbox 360. 90 e 120 são "
              "experimentais.");
    add(Do::smooth, "Bordas lisas", settings.smooth ? std::to_string(settings.smooth) + "x" : "desligadas",
        "Tira o serrilhado das bordas dos objetos. Quanto maior a resolução, menos falta faz.");
    add(Do::aniso, "Filtro de texturas", settings.aniso > 1 ? "16x" : "do jogo",
        "Deixa ruas e paredes nítidas ao longe, em vez de borradas. Pesa pouco.");
    add(Do::dark, "Visual", settings.dark ? "escuro" : "original",
        "O escuro dá mais contraste, e sombra onde os objetos se encostam. O original é o do Xbox 360.");
    if (has_textures(settings.game))
      add(Do::textures, "Texturas", settings.textures ? "melhoradas" : "do jogo",
          "Usa o arquivo texturas.wtp que está na pasta do jogo.");
    if (host.set_full)
      add(Do::full, "Tela cheia", settings.full ? "ligada" : "desligada",
          "Ocupa o monitor inteiro, na resolução dele. Alt+Enter ou F11 trocam também durante o jogo.");
    if (host.key_name)
      add(Do::keys, "Teclas e mouse", "configurar",
          "A tecla de cada ação. Vem com as da versão de PC de 2008, e a câmera no mouse. Um controle também funciona, "
          "ao mesmo tempo, sem configurar nada.");
    if (host.can_quit) add(Do::quit, "Sair", "", "Fecha sem abrir o jogo.");
    pick = 0;
    for (std::size_t i = 0; i < items.size(); ++i)
      if (items[i].act == on) pick = int(i);
  };
  auto browse = [&](const std::string& to) {
    browsing = true;
    folder = to;
    items.clear();
    pick = 0;
    if (to.empty()) {
      for (const std::string& d : drives()) items.push_back({Do::open, shown(d), "", "", d, 0});
      if (items.empty()) say("Nenhum pendrive encontrado. Conecte e procure de novo.", true);
      return;
    }
    std::vector<WosHostEntry> e;
    const bool readable = wos_host_list(to, e);
    if (is_game(e)) items.push_back({Do::use, "Usar esta pasta", "jogo encontrado", "", to, 0});
    std::sort(e.begin(), e.end(), [](const WosHostEntry& a, const WosHostEntry& b) { return a.name < b.name; });
    for (const auto& x : e)
      if (x.directory) items.push_back({Do::open, shown(x.name), "", "", join(to, x.name), 0});
    if (!readable) say("Sem acesso a esta pasta.", true);
    else if (items.empty()) say("Esta pasta não tem outras pastas nem o jogo.", true);
  };
  auto show_keys = [&](int on) {
    browsing = keys_page = true;
    items.clear();
    items.push_back({Do::reset, plain("Voltar às teclas da versão de PC"), "", "", "", 0});
    items.push_back({Do::mouse, plain("Velocidade da câmera no mouse"), std::to_string(settings.mouse), "", "", 0});
    for (std::size_t i = 0; i < wos_keys::kCount; ++i)
      items.push_back({Do::key, plain(wos_keys::kActions[i].label), host.key_name(settings.keys[i]), "", "", int(i)});
    pick = on;
  };
  auto keep = [&] {
    if (host.save) host.save(settings);
  };
  auto know = [&](const std::string& g) {
    if (std::find(found.begin(), found.end(), g) == found.end()) found.push_back(g);
  };
  auto search = [&] {
    say("Procurando o jogo...", false);
    home(Do::play);
    draw();
    found.clear();
    if (is_game(settings.game)) know(settings.game);
    for (const std::string& x : host.extra)
      if (is_game(x)) know(x);
    std::vector<std::string> on_drives;
    for (const std::string& d : drives()) find_games(d, 2, on_drives);
    for (const std::string& g : on_drives) know(g);
    if (found.empty()) {
      say(host.pick_folder ? "Jogo não encontrado. Escolha a pasta dele."
                           : "Jogo não encontrado. Copie a pasta dele para um pendrive (NTFS ou exFAT).", true);
    } else {
      message.clear();
      if (!is_game(settings.game)) settings.game = found[0];
      keep();
    }
    home(found.empty() ? Do::game : Do::play);
  };
  auto back = [&] {
    message.clear();
    if (keys_page) return home(Do::keys);
    if (folder.empty()) return home(Do::game);
    std::string up = folder;
    while (!up.empty() && (up.back() == '\\' || up.back() == '/')) up.pop_back();
    const std::size_t cut = up.find_last_of("\\/");
    browse(up.size() <= 2 || cut == std::string::npos ? "" : up.substr(0, cut <= 2 ? 3 : cut));
  };
  auto choose = [&] {  // the folder, in the system's window
    std::string to = settings.game;
    if (!host.pick_folder(to)) return;
    std::vector<std::string> in;
    find_games(to, 2, in);
    if (in.empty()) return say("O jogo não está nesta pasta (precisa ter default.xex, sound e packs).", true);
    settings.game = in[0];
    know(in[0]);
    message.clear();
    keep();
    home(Do::play);
  };
  auto turn = [&](Do act, int step) {
    switch (act) {
      case Do::fps: settings.fps = turned(kFps, settings.fps, step, 60); break;
      case Do::lines: settings.lines = turned(kLines, settings.lines, step, 1080); break;
      case Do::smooth: settings.smooth = turned(kSmooth, settings.smooth, step, 0); break;
      case Do::aniso: settings.aniso = settings.aniso > 1 ? 1 : 16; break;
      case Do::dark: settings.dark = !settings.dark; break;
      case Do::textures: settings.textures = !settings.textures; break;
      case Do::full:
        settings.full = !settings.full;
        host.set_full(settings.full);
        break;
      case Do::game: {
        if (found.size() < 2) return;
        const auto at = std::find(found.begin(), found.end(), settings.game);
        const std::size_t i = at == found.end() ? 0 : std::size_t(at - found.begin()) + found.size() + std::size_t(step);
        settings.game = found[i % found.size()];
        break;
      }
      default: return;
    }
    message.clear();
    // The first time 90 or 120 is picked, a word that they are untested.
    if (act == Do::fps && settings.fps > 60 && !settings.fps_told) {
      settings.fps_told = true;
      say("Aviso: 90 e 120 não foram testados. Leia ao lado antes de jogar.", true);
    }
    keep();
    home(act);
  };

  if (is_game(settings.game)) {
    know(settings.game);
    home(Do::play);
  } else {
    search();
  }
  unsigned held = host.buttons();
  auto repeat = std::chrono::steady_clock::now();
  float old_x = -1, old_y = -1;
  bool dirty = true;
  for (;;) {
    if (screen.resized()) {
      dirty = true;
      old_x = -1;  // the window moved, not the mouse
    }
    if (host.is_full && host.is_full() != settings.full) {  // Alt+Enter
      settings.full = !settings.full;
      keep();
      if (!browsing) home(items[std::size_t(pick)].act);
      dirty = true;
    }
    if (waiting) {
      if (const int k = host.pressed(false)) {
        const std::size_t action = std::size_t(items[std::size_t(pick)].action);
        waiting = false;
        if (k != 0x1B || wos_keys::kActions[action].does == 0x0010u) {  // Esc leaves it as it was
          wos_keys::bind(settings.keys, action, k);
          keep();
        }
        show_keys(pick);
        draw();
        dirty = false;
        while (host.buttons()) std::this_thread::sleep_for(std::chrono::milliseconds(16));
        float x = 0, y = 0;
        bool click = false;
        host.mouse(x, y, click);  // that press was not for the page
      } else {
        if (dirty) draw();
        dirty = false;
        std::this_thread::sleep_for(std::chrono::milliseconds(16));
        continue;
      }
    }
    const unsigned now = host.buttons();
    unsigned hit = now & ~held;
    const auto t = std::chrono::steady_clock::now();
    if (hit & 3u) repeat = t + std::chrono::milliseconds(400);
    else if ((now & 3u) && t >= repeat) {
      hit |= now & 3u;
      repeat = t + std::chrono::milliseconds(90);
    }
    held = now;
    float mx = 0, my = 0;
    bool click = false;
    if (host.mouse && host.mouse(mx, my, click)) {
      mx /= c.scale;
      my /= c.scale;
      const bool moved = old_x >= 0 && (mx != old_x || my != old_y);
      old_x = mx;
      old_y = my;
      // (With more folders than fit, the list would run away from the mouse.)
      const bool follow = moved && (!browsing || int(items.size()) <= kRows);
      for (int i = 0; (follow || click) && i < int(items.size()); ++i) {
        const auto at = place(i);
        if (at[3] <= 0 || mx < at[0] || my < at[1] || mx >= at[0] + at[2] || my >= at[1] + at[3]) continue;
        dirty = dirty || i != pick;
        pick = i;
        if (click) hit |= 0x1000u;
        break;
      }
    }
    if (hit) dirty = true;
    const int n = int(items.size());
    if (const int steps = host.wheel ? host.wheel() : 0; steps && n) {
      pick = std::clamp(pick - steps, 0, n - 1);
      dirty = true;
    }
    if ((hit & 1u) && n) pick = (pick + n - 1) % n;
    if ((hit & 2u) && n) pick = (pick + 1) % n;
    if (hit & 0x8000u) {
      message.clear();
      if (browsing && !keys_page) browse(folder);
      else if (!browsing) search();
    } else if ((hit & 0x2000u) && browsing) {
      back();
    } else if ((hit & 0xCu) && keys_page) {
      if (items[std::size_t(pick)].act == Do::mouse) {
        settings.mouse = std::clamp(settings.mouse + (hit & 4u ? -1 : 1), 1, 10);
        keep();
        show_keys(pick);
      }
    } else if ((hit & 0xCu) && !browsing && n) {
      turn(items[std::size_t(pick)].act, hit & 4u ? -1 : 1);
    } else if ((hit & 0x1010u) && n) {
      const Item it = items[std::size_t(pick)];
      switch (it.act) {
        case Do::play:
          if (is_game(settings.game)) {
            keep();
            return Answer::play;
          }
          home(Do::game);
          say("A pasta do jogo não está acessível.", true);
          break;
        case Do::game:
          message.clear();
          if (host.pick_folder) {
            choose();
            held = ~0u;  // what is still held down was for the other window
          } else {
            browse("");
          }
          break;
        case Do::use:
          settings.game = it.path;
          message.clear();
          keep();
          know(it.path);
          home(Do::play);
          break;
        case Do::open:
          message.clear();
          browse(it.path);
          break;
        case Do::keys: show_keys(2); break;
        case Do::reset:
          settings.keys = wos_keys::first_keys();
          settings.mouse = Settings{}.mouse;
          keep();
          show_keys(0);
          say("Teclas de volta ao padrão.", false);
          break;
        case Do::mouse:
          settings.mouse = settings.mouse % 10 + 1;
          keep();
          show_keys(pick);
          break;
        case Do::key:
          message.clear();
          while (host.buttons()) std::this_thread::sleep_for(std::chrono::milliseconds(16));
          host.pressed(true);
          waiting = true;
          break;
        case Do::quit: return Answer::quit;
        default: turn(it.act, 1); break;
      }
    }
    if (dirty) draw();
    dirty = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
}

// The settings as the variables the renderer and the game's clock read. Those set
// already stay as they are.
inline void apply(const Settings& s) {
  auto set = [](const char* name, const std::string& value) {
    if (!std::getenv(name)) _putenv_s(name, value.c_str());
  };
  // The game draws one picture every two vertical blanks.
  if (s.fps > 30) set("WOS_VBLANK_HZ", std::to_string(s.fps * 2));
  if (s.lines > 720) set("WOS_RENDER_SCALE", s.lines == 2160 ? "3" : s.lines == 1440 ? "2" : "1.5");
  if (s.smooth) set("WOS_RENDER_AA", std::to_string(s.smooth));
  if (s.aniso > 1) set("WOS_RENDER_ANISO", std::to_string(s.aniso));
  if (s.dark) set("WOS_RENDER_LIGHT", kDarkLook);
  if (s.textures && has_textures(s.game)) set("WOS_TEXTURES", textures_of(s.game));
  set("WOS_GAME_DIR", s.game);
  std::fprintf(stderr, "[launcher] %d lines, %d fps, smooth %d, aniso %d, %s look, game in %s\n", s.lines, s.fps, s.smooth,
               s.aniso, s.dark ? "dark" : "original", s.game.c_str());
}

// For RenderOptions::loading: a bar while the shaders are made ready.
inline std::function<void(IDXGISwapChain3*, ID3D12CommandQueue*, unsigned, unsigned)> loading_screen() {
  struct State {
    std::unique_ptr<Screen> screen;
    std::vector<std::uint32_t> night;
    std::chrono::steady_clock::time_point last{};
  };
  auto state = std::make_shared<State>();
  return [state](IDXGISwapChain3* chain, ID3D12CommandQueue* queue, unsigned done, unsigned total) {
    if (total && done < total && std::chrono::steady_clock::now() - state->last < std::chrono::milliseconds(120)) return;
    if (!state->screen) {
      state->screen = std::make_unique<Screen>(chain, queue);
      if (!state->screen->ok()) return;
      draw_night(state->screen->canvas);
      state->night = state->screen->canvas.px;
    }
    if (!state->screen->ok()) return;
    Canvas& c = state->screen->canvas;
    c.px = state->night;
    draw_title(c, 64, 36);
    const float part = total ? float(done) / float(total) : 1.0f;
    c.round(64, 556, 1152, 104, 14, kPanel, 0.88f);
    c.text(92, 570, total ? "Preparando os shaders" : "Iniciando o jogo...", 25, kText);
    const std::string right = total ? std::to_string(int(part * 100)) + "%" : "";
    c.text(1188 - Canvas::text_width(right, 25), 570, right, 25, kText);
    c.round(92, 624, 1096, 12, 6, kTrack, 1);
    c.round(92, 624, std::max(12.0f, 1096 * part), 12, 6, kRed, 1);
    state->screen->show();
    state->last = std::chrono::steady_clock::now();
    if (!total) *state = State{};
  };
}

}  // namespace wos_launcher
