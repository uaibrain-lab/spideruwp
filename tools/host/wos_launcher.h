// SPDX-License-Identifier: MIT
// The start screen of the Xbox/UWP app: finds the game's folder on the USB
// drives, or lets the player walk to it with the controller, and remembers it.
// Everything is drawn into a picture in memory and copied to the window, so it
// needs no shaders and no UI framework.
#pragma once
#include "../boot_probe/host_files.h"
#include "wos_font.h"
#include "wos_play_common.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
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
    for (int s = 0; s < 24; s += 8) r |= ((((a >> s) & 255u) * (255 - t) + ((b >> s) & 255u) * t) / 255u) << s;
    return r;
  }
  void fill(std::uint32_t c) { std::fill(px.begin(), px.end(), c); }
  void box(float x, float y, float w, float h, std::uint32_t c) {
    const int x0 = std::max(0, int(x * scale)), x1 = std::min(width, int((x + w) * scale));
    const int y0 = std::max(0, int(y * scale)), y1 = std::min(height, int((y + h) * scale));
    for (int j = y0; j < y1; ++j)
      for (int i = x0; i < x1; ++i) px[std::size_t(j) * width + i] = c;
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
          // Mean of the font pixels under this one.
          const int ax = int(float(i) * step), bx = std::max(ax + 1, int(float(i + 1) * step));
          const int ay = int(float(j) * step), by = std::max(ay + 1, int(float(j + 1) * step));
          unsigned sum = 0;
          for (int v = ay; v < by; ++v)
            for (int u = ax; u < bx; ++u) sum += cover(u, v);
          if (!sum) continue;
          const int X = x0 + i, Y = y0 + j;
          if (X < 0 || Y < 0 || X >= width || Y >= height) continue;
          std::uint32_t& p = px[std::size_t(Y) * width + X];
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

// ---- Window ------------------------------------------------------------------------------
class Screen {
 public:
  explicit Screen(const wos_play::SwapTarget& target) : target_(target) {
    if (FAILED(CreateDXGIFactory2(0, IID_PPV_ARGS(&factory_)))) return;
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device_)))) return;
    D3D12_COMMAND_QUEUE_DESC qd{};
    device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_));
    device_->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator_));
    device_->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator_.Get(), nullptr, IID_PPV_ARGS(&list_));
    if (!list_) return;
    list_->Close();
    device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_));
    event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    UINT w = 1280, h = 720;
    target_.size(w, h);
    const ComPtr<IDXGISwapChain1> c = target_.create(factory_.Get(), queue_.Get(), w, h);
    if (c) c.As(&chain_);
    canvas.resize(int(w), int(h));
  }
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
  int fps = 60;
  int lines = 1080;  // of the picture: 720 (the game's own) or 1080
  bool textures = true;  // the better ones (texturas.wtp in the game's folder)
  int smooth = 0;    // samples per pixel for smooth edges: 0, 2 or 4 (the console's)
};
inline Settings load(const std::string& path) {
  Settings s;
  std::ifstream in(path);
  for (std::string line; std::getline(in, line);) {
    while (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.rfind("game=", 0) == 0) s.game = line.substr(5);
    if (line.rfind("fps=", 0) == 0) s.fps = std::atoi(line.c_str() + 4) == 60 ? 60 : 30;
    if (line.rfind("lines=", 0) == 0) s.lines = std::atoi(line.c_str() + 6) == 720 ? 720 : 1080;
    if (line.rfind("textures=", 0) == 0) s.textures = line != "textures=0";
    if (line.rfind("smooth=", 0) == 0) {
      const int n = std::atoi(line.c_str() + 7);
      s.smooth = n == 2 || n == 4 ? n : 0;
    }
  }
  return s;
}
inline void save(const std::string& path, const Settings& s) {
  std::ofstream(path) << "game=" << s.game << "\nfps=" << s.fps << "\nlines=" << s.lines << "\nsmooth=" << s.smooth
                      << "\ntextures=" << (s.textures ? 1 : 0) << "\n";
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

// Buttons as XINPUT bits: 1 up, 2 down, 0x1000 A, 0x2000 B, 0x4000 X, 0x8000 Y.
using ReadButtons = std::function<unsigned()>;

// Runs until the player starts the game; the folder is then in settings.game.
// `extra`: folders to offer besides the ones on drives.
inline bool run(const wos_play::SwapTarget& target, const ReadButtons& buttons, Settings& settings,
                const std::vector<std::string>& extra, const std::string& note) {
  constexpr std::uint32_t kBack = 0xFF2A170Fu, kPanel = 0xFF402619u, kPick = 0xFF2B2BC8u, kText = 0xFFF2F2F2u,
                          kSoft = 0xFFB9A79Au, kGood = 0xFF8FE08Fu, kBad = 0xFF8F9BFFu;
  Screen screen(target);
  if (!screen.ok()) return false;

  enum class Do { play, open_folder, up, browse, fps, lines, smooth, textures, search, use };
  struct Item {
    std::string label, value;
    Do act;
    std::string path;
  };
  std::vector<Item> items;
  std::string folder, message = note;  // folder: the one being browsed; empty: the first page
  bool browsing = false, message_bad = !note.empty();
  int pick = 0;
  std::vector<std::string> found;

  auto frame = [&](const std::string& busy) {
    Canvas& c = screen.canvas;
    c.fill(kBack);
    c.box(0, 0, 1280, 6, kPick);
    c.text(80, 52, "Spider UWP", 46, kText);
    c.text(80, 108, browsing ? plain(folder.empty() ? "Escolha a unidade" : folder) : "Web of Shadows - recompilado", 22, kSoft);
    const int rows = 8, first = std::clamp(pick - rows / 2, 0, std::max(0, int(items.size()) - rows));
    for (int i = first; i < int(items.size()) && i < first + rows; ++i) {
      const float y = 168 + float(i - first) * 54;
      c.box(80, y, 1120, 48, i == pick ? kPick : kPanel);
      std::string label = plain(items[std::size_t(i)].label);
      while (label.size() > 4 && Canvas::text_width(label, 25) > 860) label = "..." + label.substr(4);
      c.text(100, y + 9, label, 25, kText);
      const std::string& v = items[std::size_t(i)].value;
      if (!v.empty()) c.text(1180 - Canvas::text_width(v, 25), y + 9, v, 25, i == pick ? kText : kGood);
    }
    const std::string low = busy.empty() ? message : busy;
    if (!low.empty()) c.text(80, 612, plain(low), 22, message_bad && busy.empty() ? kBad : kGood);
    c.text(80, 656, browsing ? "A: abrir     B: voltar     Y: procurar de novo" : "A: escolher     Y: procurar de novo", 20, kSoft);
    screen.show();
  };
  auto home = [&] {
    browsing = false;
    items.clear();
    if (is_game(settings.game)) items.push_back({"Jogar: " + settings.game, "", Do::play, settings.game});
    for (const std::string& g : found)
      if (g != settings.game) items.push_back({"Jogar: " + g, "", Do::play, g});
    items.push_back({"Escolher a pasta do jogo", ">", Do::browse, ""});
    items.push_back({"Quadros por segundo", settings.fps == 60 ? "60" : "30", Do::fps, ""});
    items.push_back({"Resolução", settings.lines == 720 ? "720p" : "1080p", Do::lines, ""});
    items.push_back({"Suavização de bordas", settings.smooth == 4 ? "4x (como no Xbox 360)" : settings.smooth == 2 ? "2x" : "desligada",
                     Do::smooth, ""});
    const bool pack = has_textures(settings.game);
    items.push_back({"Texturas", !pack ? "do jogo (sem texturas.wtp na pasta)" : settings.textures ? "melhoradas" : "do jogo", Do::textures, ""});
    pick = 0;
  };
  auto browse = [&](const std::string& to) {
    browsing = true;
    folder = to;
    items.clear();
    pick = 0;
    if (to.empty()) {
      for (const std::string& d : drives()) items.push_back({d, ">", Do::open_folder, d});
      if (items.empty()) {
        message = "Nenhum pendrive encontrado. Conecte e aperte Y.";
        message_bad = true;
      }
      return;
    }
    std::vector<WosHostEntry> e;
    const bool readable = wos_host_list(to, e);
    if (is_game(e)) items.push_back({"Usar esta pasta", "jogo encontrado", Do::use, to});
    std::sort(e.begin(), e.end(), [](const WosHostEntry& a, const WosHostEntry& b) { return a.name < b.name; });
    for (const auto& x : e)
      if (x.directory) items.push_back({x.name, ">", Do::open_folder, join(to, x.name)});
    message = !readable ? "Sem acesso a esta pasta." : items.empty() ? "Esta pasta não tem outras pastas nem o jogo." : "";
    message_bad = true;
  };
  auto search = [&] {
    frame("Procurando o jogo...");
    found.clear();
    for (const std::string& x : extra)
      if (is_game(x)) found.push_back(x);
    for (const std::string& d : drives()) find_games(d, 2, found);
    if (found.empty() && message.empty()) {
      message = "Jogo não encontrado. Copie a pasta do jogo para um pendrive (NTFS ou exFAT).";
      message_bad = true;
    } else if (!found.empty() && note.empty()) {
      message.clear();
    }
    home();
  };
  auto back = [&] {
    message.clear();
    if (folder.empty()) return home();
    std::string up = folder;
    while (!up.empty() && (up.back() == '\\' || up.back() == '/')) up.pop_back();
    const std::size_t cut = up.find_last_of("\\/");
    browse(up.size() <= 2 || cut == std::string::npos ? "" : up.substr(0, cut <= 2 ? 3 : cut));
  };

  search();
  unsigned held = buttons();
  auto repeat = std::chrono::steady_clock::now();
  bool draw = true;
  for (;;) {
    if (screen.resized()) draw = true;
    const unsigned now = buttons();
    unsigned hit = now & ~held;
    const auto t = std::chrono::steady_clock::now();
    if (hit & 3u) repeat = t + std::chrono::milliseconds(400);
    else if ((now & 3u) && t >= repeat) {
      hit |= now & 3u;
      repeat = t + std::chrono::milliseconds(90);
    }
    held = now;
    if (hit) draw = true;
    if ((hit & 1u) && !items.empty()) pick = (pick + int(items.size()) - 1) % int(items.size());
    if ((hit & 2u) && !items.empty()) pick = (pick + 1) % int(items.size());
    if (hit & 0x8000u) {
      if (browsing) browse(folder);
      else {
        message.clear();
        search();
      }
    } else if ((hit & 0x2000u) && browsing) {
      back();
    } else if ((hit & 0x1010u) && !items.empty()) {
      const Item it = items[std::size_t(pick)];
      switch (it.act) {
        case Do::play:
          if (!is_game(it.path)) {
            message = "A pasta não esta mais acessível.";
            message_bad = true;
            break;
          }
          settings.game = it.path;
          frame("Carregando...");
          return true;
        case Do::use:
          settings.game = it.path;
          message.clear();
          home();
          break;
        case Do::browse: message.clear(); browse(""); break;
        case Do::open_folder: message.clear(); browse(it.path); break;
        case Do::fps:
        case Do::lines:
        case Do::smooth:
        case Do::textures:
          if (it.act == Do::fps) settings.fps = settings.fps == 60 ? 30 : 60;
          else if (it.act == Do::textures) settings.textures = !settings.textures;
          else if (it.act == Do::smooth) settings.smooth = settings.smooth == 0 ? 2 : settings.smooth == 2 ? 4 : 0;
          else settings.lines = settings.lines == 720 ? 1080 : 720;
          {
            const int keep = pick;
            home();
            pick = keep;
          }
          break;
        default: break;
      }
    }
    if (draw) frame("");
    draw = false;
    std::this_thread::sleep_for(std::chrono::milliseconds(16));
  }
}

}  // namespace wos_launcher
