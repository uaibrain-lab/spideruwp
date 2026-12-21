// SPDX-License-Identifier: MIT
// GPU thread for the boot probe: runs the PM4 interpreter (pm4.h) over the
// game's ring buffer whenever CP_RB_WPTR is written, then writes the read
// pointer back where the game asked (VdEnableRingBufferRPtrWriteBack).
#include "kernel_common.h"
#include "pm4.h"
#include "wcap.h"
#include "wos_frames.h"
#include "xenos_texture.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <deque>
#include <filesystem>
#include <system_error>
#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include <mutex>
#include <thread>

using namespace wos_kernel;

namespace {
std::mutex g_m;
std::condition_variable g_cv;
std::uint32_t g_wptr = 0;
bool g_started_wptr = false;
std::uint64_t g_stale_wptr = 0;  // write pointer stores behind the last one, ignored
bool g_pending = false;
bool g_started = false;
std::uint8_t* g_base = nullptr;
wos_pm4::Machine g_cp;
std::uint32_t g_rptr = 0;

// ---- Frame capture --------------------------------------------------------
// Draws are not rasterized yet. To see which screen the game is on, every
// draw records the textures bound in its fetch constants; at a chosen swap
// (WOS_DUMP_FRAMES, comma separated, plus the last frame at exit) the
// textures of that frame are decoded and written to WOS_DUMP_DIR as PNGs,
// with a contact sheet and a list.
using TexKey = std::tuple<std::uint32_t, std::uint32_t, std::uint32_t, std::uint32_t>;
struct FrameTex {
  xenos::TextureInfo info;
  unsigned draws = 0;
};
std::map<TexKey, FrameTex> g_frame, g_last_frame;
unsigned g_frame_draws = 0, g_last_frame_draws = 0, g_last_frame_index = 0;
std::uint32_t g_last_front = 0;
std::set<unsigned> g_dump_frames;
std::string g_dump_dir;
bool g_dump_init = false;
std::mutex g_frame_m;  // guards g_last_frame* against the report thread

void dump_init() {
  if (g_dump_init) return;
  g_dump_init = true;
  if (const char* d = std::getenv("WOS_DUMP_DIR")) g_dump_dir = d;
  if (const char* f = std::getenv("WOS_DUMP_FRAMES")) {
    for (const char* p = f; *p;) {
      char* end = nullptr;
      const unsigned long v = std::strtoul(p, &end, 10);
      if (end == p) { ++p; continue; }
      g_dump_frames.insert(static_cast<unsigned>(v));
      p = end;
    }
  }
}

void read_gpu(std::uint32_t gpu, std::uint8_t* dst, std::uint32_t n) {
  // Physical memory is one run in the guest space (wos_gpu_virt is linear below 512 MB).
  if (std::uint64_t(gpu) + n <= 0x20000000ull) {
    std::memcpy(dst, g_base + wos_gpu_virt(gpu), n);
    return;
  }
  for (std::uint32_t i = 0; i < n; ++i) dst[i] = g_base[wos_gpu_virt(gpu + i)];
}

// ---- WCAP1 capture (wcap.h) ------------------------------------------------
// WOS_CAPTURE_FILE=path plus WOS_CAPTURE_FRAME=n (the frame that ends at swap n)
// or WOS_CAPTURE_AFTER=seconds (the first frame that starts that long after the
// probe started). The file holds game data: keep it private.
wcap::Writer g_cap;
std::string g_cap_path;
long g_cap_frame = -1;
double g_cap_after = -1;
bool g_cap_done = false, g_cap_init = false;
// Live mode: WOS_LIVE_DIR=dir records a frame every WOS_LIVE_EVERY seconds (default
// 10) as dir/live_<frame>.wcap, for tools/render/wos_live.py to draw while the
// game runs. It skips a frame while 2 recorded frames still wait to be drawn.
WosFrameSink g_sink;
std::mutex g_sink_lock;
bool g_sink_set = false;
std::string g_live_dir;
double g_live_every = 10;
std::chrono::steady_clock::time_point g_gpu_start = std::chrono::steady_clock::now();
std::vector<std::uint32_t> g_cap_prev;
std::uint64_t g_cap_serial[2] = {~0ull, ~0ull};
std::uint32_t g_cap_shader_id[2] = {0xFFFFFFFFu, 0xFFFFFFFFu};
constexpr std::uint32_t kCapBlockLimit = 16u << 20;  // per block
constexpr std::uint64_t kCapTotalLimit = 1536ull << 20;

void cap_init() {
  if (g_cap_init) return;
  g_cap_init = true;
  if (const char* p = std::getenv("WOS_CAPTURE_FILE")) g_cap_path = p;
  if (const char* f = std::getenv("WOS_CAPTURE_FRAME")) g_cap_frame = std::strtol(f, nullptr, 10);
  if (const char* a = std::getenv("WOS_CAPTURE_AFTER")) g_cap_after = std::strtod(a, nullptr);
  if (const char* d = std::getenv("WOS_LIVE_DIR")) {
    g_live_dir = d;
    if (const char* e = std::getenv("WOS_LIVE_EVERY")) g_live_every = std::max(1.0, std::strtod(e, nullptr));
    if (g_cap_after < 0) g_cap_after = g_live_every;
  }
  if (g_cap_path.empty() && g_live_dir.empty()) g_cap_done = true;
}

// Blocks already recorded in this frame, by address and size: a texture or
// buffer is read once per frame (not per draw).
std::set<std::pair<std::uint32_t, std::uint32_t>> g_cap_seen;

// For a host's sink: what each block held when it was last handed over. A
// block that has not changed since is left out of the frame (the host keeps it).
std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint64_t> g_sent;
std::atomic<bool> g_resend{false};

std::vector<std::uint8_t> cap_read(std::uint32_t gpu, std::uint32_t bytes, bool once = true) {
  std::vector<std::uint8_t> v;
  if (once && !g_cap_seen.insert({gpu, bytes}).second) return v;
  if (once && g_sink_set && gpu && bytes && bytes <= kCapBlockLimit &&
      (gpu & 0x1FFFFFFFu) + std::uint64_t(bytes) <= 0x20000000ull) {
    const std::uint32_t p = gpu & 0x1FFFFFFFu;
    const std::uint64_t h = wcap::hash64(g_base + wos_gpu_virt(p), bytes);
    auto& known = g_sent[{p, bytes}];
    if (known == h) return v;
    known = h;
  }
  if (!gpu || !bytes || bytes > kCapBlockLimit || g_cap.mem_bytes() + bytes > kCapTotalLimit) return v;
  if ((gpu & 0x1FFFFFFFu) + std::uint64_t(bytes) > 0x20000000ull) return v;  // past 512 MB
  v.resize(bytes);
  read_gpu(gpu & 0x1FFFFFFFu, v.data(), bytes);
  return v;
}

void cap_shader(int type) {
  const auto& b = g_cp.shader[type];
  if (b.serial == g_cap_serial[type]) return;
  g_cap_serial[type] = b.serial;
  std::vector<std::uint8_t> code;
  if (b.address) {
    code = cap_read(b.address, b.dwords * 4, false);
  } else {
    for (std::uint32_t w : b.inline_code)
      for (int k = 3; k >= 0; --k) code.push_back(std::uint8_t(w >> (8 * k)));
  }
  g_cap_shader_id[type] = g_cap.shader(std::uint32_t(type), b.address, code);
}

void cap_draw() {
  // Register changes since the previous draw.
  std::vector<std::pair<std::uint32_t, std::uint32_t>> changed;
  static std::vector<std::uint32_t> written;
  g_cp.take_dirty(written);
  std::sort(written.begin(), written.end());
  for (std::uint32_t r : written)
    if (g_cp.regs[r] != g_cap_prev[r]) {
      changed.emplace_back(r, g_cp.regs[r]);
      g_cap_prev[r] = g_cp.regs[r];
    }
  cap_shader(0);
  cap_shader(1);
  const auto& dc = g_cp.draw;
  // Index buffer.
  if (((dc.initiator >> 6) & 3u) == 0 && dc.index_base) {
    const std::uint32_t count = dc.initiator >> 16, size = ((dc.initiator >> 11) & 1u) ? 4u : 2u;
    g_cap.memory(dc.index_base & ~3u, cap_read(dc.index_base & ~3u, (count * size + 3u) & ~3u));
  }
  // Vertex buffers: every vertex fetch constant (3 per 6-dword slot) of type 3.
  for (std::uint32_t i = 0; i < 96; ++i) {
    const std::uint32_t d0 = g_cp.regs[wos_pm4::kFetchConstantBase + i * 2];
    const std::uint32_t d1 = g_cp.regs[wos_pm4::kFetchConstantBase + i * 2 + 1];
    if ((d0 & 3u) != 3u) continue;
    const std::uint32_t addr = d0 & ~3u, bytes = ((d1 >> 2) & 0xFFFFFFu) * 4u;
    g_cap.memory(addr, cap_read(addr, bytes));
  }
  // Textures: mip 0 of every texture fetch constant (type 2), tiled size rounded up.
  for (std::uint32_t slot = 0; slot < 32; ++slot) {
    const std::uint32_t* d = &g_cp.regs[wos_pm4::kFetchConstantBase + slot * 6];
    if ((d[0] & 3u) != 2u) continue;
    const std::uint32_t format = d[1] & 0x3Fu, base = d[1] & 0xFFFFF000u;
    const std::uint32_t width = (d[2] & 0x1FFFu) + 1, height = ((d[2] >> 13) & 0x1FFFu) + 1;
    std::uint32_t pitch = ((d[0] >> 22) & 0x1FFu) << 5;
    if (!pitch) pitch = (width + 31u) & ~31u;
    const bool bc = xenos::is_block_compressed(format);
    std::uint32_t eb = xenos::element_bytes(format);
    if (!eb) eb = 4;  // formats the dumper cannot decode: assume 32 bits
    const std::uint32_t bw = bc ? 4u : 1u;
    const std::uint32_t rows = (((height + bw - 1) / bw) + 31u) & ~31u;
    const std::uint32_t cols = (((pitch + bw - 1) / bw) + 31u) & ~31u;
    std::uint32_t bytes = cols * rows * eb;
    // A cube map keeps its six faces one after another, each 4 KB aligned.
    if (((d[5] >> 9) & 3u) == 3u) bytes = ((bytes + 0xFFFu) & ~0xFFFu) * 6u;
    g_cap.memory(base, cap_read(base, bytes));
  }
  const std::uint32_t call[8] = {dc.initiator, dc.index_base, dc.index_size, dc.immediate,
                                 g_cap_shader_id[0], g_cap_shader_id[1], g_cp.shader[0].start,
                                 g_cp.shader[1].start};
  g_cap.draw(call, changed);
}

// A host's sink (wos_frames.h): every frame it wants, recorded in memory.
void cap_swap_sink(unsigned index, std::uint32_t front) {
  if (g_resend.exchange(false)) g_sent.clear();
  WosFrameSink sink;
  {
    std::lock_guard<std::mutex> lock(g_sink_lock);
    sink = g_sink;
  }
  if (g_cap.is_open()) {
    g_cap.close();
    if (sink.frame) sink.frame(g_cap.take());
  }
  if (!sink.want || !sink.want()) return;
  g_cap.open_memory(index + 1, front);
  g_cap.regs(g_cp.regs.data());
  g_cap_prev.assign(g_cp.regs.begin(), g_cp.regs.end());
  g_cap_seen.clear();
  {
    std::vector<std::uint32_t> drop;
    g_cp.take_dirty(drop);
    g_cp.track_dirty = true;
  }
  g_cap_serial[0] = g_cap_serial[1] = ~0ull;
}

void cap_swap(unsigned index, std::uint32_t front) {
  if (g_sink_set) {
    cap_swap_sink(index, front);
    return;
  }
  cap_init();
  if (g_cap_done) return;
  const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_gpu_start).count();
  if (g_cap.is_open()) {  // the captured frame ends here
    g_cap.close();
    std::fprintf(stderr, "[capture] frame %u: %u draws, %zu shaders, %.1f MB memory -> %s\n", index,
                 g_cap.draws(), g_cap.shaders(), g_cap.mem_bytes() / 1048576.0, g_cap_path.c_str());
    if (g_live_dir.empty()) {
      g_cap_done = true;
    } else {  // publish it under its final name and plan the next one
      const std::string done = g_cap_path.substr(0, g_cap_path.size() - 4);  // drop ".tmp"
      std::rename(g_cap_path.c_str(), done.c_str());
      g_cap_after = elapsed + g_live_every;
      g_cap_frame = -1;
    }
    return;
  }
  bool start = false;
  if (g_cap_frame >= 0) start = long(index) + 1 == g_cap_frame;
  if (g_cap_after >= 0) start = start || elapsed >= g_cap_after;
  if (!start) return;
  if (!g_live_dir.empty()) {
    unsigned waiting = 0;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(g_live_dir, ec))
      if (e.path().extension() == ".wcap") ++waiting;
    if (waiting >= 2) {  // the drawing side is behind: try again later
      g_cap_after = elapsed + 1;
      return;
    }
    char name[64];
    std::snprintf(name, sizeof name, "/live_%06u.wcap.tmp", index + 1);
    g_cap_path = g_live_dir + name;
  }
  if (!g_cap.open(g_cap_path, index + 1, front)) {
    std::fprintf(stderr, "[capture] cannot write %s\n", g_cap_path.c_str());
    g_cap_done = true;
    return;
  }
  g_cap.regs(g_cp.regs.data());
  g_cap_prev.assign(g_cp.regs.begin(), g_cp.regs.end());
  g_cap_seen.clear();
  {
    std::vector<std::uint32_t> drop;
    g_cp.take_dirty(drop);
    g_cp.track_dirty = true;
  }
  g_cap_serial[0] = g_cap_serial[1] = ~0ull;
  std::fprintf(stderr, "[capture] recording frame %u\n", index + 1);
}

void on_draw() {
  ++g_frame_draws;
  if (g_cap.is_open()) cap_draw();
  for (std::uint32_t slot = 0; slot < 32; ++slot) {
    std::uint32_t d[6];
    for (int k = 0; k < 6; ++k) d[k] = g_cp.regs[wos_pm4::kFetchConstantBase + slot * 6 + k];
    const xenos::TextureInfo t = xenos::parse_fetch(d);
    if (!t.valid) continue;
    auto& e = g_frame[TexKey(t.base, t.format, t.width, t.height)];
    e.info = t;
    ++e.draws;
  }
}

void write_frame(const std::map<TexKey, FrameTex>& frame, unsigned index, unsigned draws,
                 std::uint32_t front) {
  if (g_dump_dir.empty()) return;
  std::vector<const FrameTex*> list;
  for (const auto& kv : frame) list.push_back(&kv.second);
  std::sort(list.begin(), list.end(), [](const FrameTex* a, const FrameTex* b) {
    return a->info.width * a->info.height > b->info.width * b->info.height;
  });
  if (list.size() > 48) list.resize(48);
  char name[512];
  std::snprintf(name, sizeof name, "%s/frame%05u.txt", g_dump_dir.c_str(), index);
  std::FILE* txt = std::fopen(name, "w");
  if (txt) std::fprintf(txt, "frame %u: %u draws, %zu textures, front buffer 0x%08X\n", index, draws,
                        frame.size(), front);
  // Contact sheet: 6 columns of 256x256 cells, alpha over dark grey.
  const std::uint32_t cell = 256, cols = 6;
  const std::uint32_t rows = std::uint32_t((list.size() + cols - 1) / cols);
  std::vector<std::uint32_t> sheet(std::size_t(cell) * cols * cell * (rows ? rows : 1), 0xFF303030u);
  unsigned n = 0;
  for (const FrameTex* ft : list) {
    const auto& t = ft->info;
    const auto img = xenos::decode(t, read_gpu);
    if (img.empty()) continue;
    std::snprintf(name, sizeof name, "%s/frame%05u_tex%02u_%ux%u_%s_%08X.png", g_dump_dir.c_str(), index,
                  n, t.width, t.height, xenos::format_name(t.format), t.base);
    xenos::write_png(name, img, t.width, t.height);
    if (txt)
      std::fprintf(txt, "  tex%02u %4ux%-4u %-4s %s base 0x%08X pitch %u endian %u, used by %u draws\n", n,
                   t.width, t.height, xenos::format_name(t.format), t.tiled ? "tiled " : "linear", t.base,
                   t.pitch, t.endian, ft->draws);
    const std::uint32_t cx = (n % cols) * cell, cy = (n / cols) * cell;
    const std::uint32_t scale_div = std::max(t.width, t.height);
    for (std::uint32_t y = 0; y < cell; ++y)
      for (std::uint32_t x = 0; x < cell; ++x) {
        const std::uint32_t sx = x * scale_div / cell, sy = y * scale_div / cell;
        if (sx >= t.width || sy >= t.height) continue;
        const std::uint32_t c = img[std::size_t(sy) * t.width + sx];
        const std::uint32_t a = c >> 24;
        std::uint32_t out = 0xFF000000u;
        for (int k = 0; k < 3; ++k) {
          const std::uint32_t fg = (c >> (8 * k)) & 0xFFu, bg = 0x30u;
          out |= ((fg * a + bg * (255 - a)) / 255) << (8 * k);
        }
        sheet[std::size_t(cy + y) * cols * cell + cx + x] = out;
      }
    ++n;
  }
  if (txt) std::fclose(txt);
  if (n) {
    std::snprintf(name, sizeof name, "%s/frame%05u_sheet.png", g_dump_dir.c_str(), index);
    xenos::write_png(name, sheet, cell * cols, cell * (rows ? rows : 1));
  }
}

void on_swap(std::uint32_t front) {
  dump_init();
  const unsigned index = g_cp.swap_counter;  // already counts this swap
  cap_swap(index, front);
  if (g_dump_frames.count(index)) write_frame(g_frame, index, g_frame_draws, front);
  std::lock_guard<std::mutex> lock(g_frame_m);
  g_last_frame.swap(g_frame);
  g_frame.clear();
  g_last_frame_draws = g_frame_draws;
  g_frame_draws = 0;
  g_last_frame_index = index;
  g_last_front = front;
}

void gpu_thread() {
  g_cp.on_draw = on_draw;
  g_cp.on_swap = on_swap;
  if (std::getenv("WOS_PM4_NO_PREDICATION")) g_cp.honor_predication = false;
  if (const char* tb = std::getenv("WOS_TRACE_BINS")) {  // packets of one frame after N seconds
    static const double after = std::strtod(tb, nullptr);
    static std::uint64_t frame = ~0ull;
    auto active = [] {
      if (frame == ~0ull &&
          std::chrono::duration<double>(std::chrono::steady_clock::now() - g_gpu_start).count() >= after)
        frame = g_cp.stats.swaps + 1;  // the next whole frame
      return g_cp.stats.swaps == frame;
    };
    g_cp.on_bins = [active](std::uint32_t op, std::uint32_t value, std::uint32_t header) {
      if (!active()) return;
      static const char* names[] = {"MASK_LO", "MASK_HI", "SELECT_LO", "SELECT_HI"};
      std::fprintf(stderr, "[bins] %s 0x%08X%s\n", names[(op - 0x60) & 3], value, (header & 1u) ? " (predicated)" : "");
    };
    g_cp.on_packet = [active](std::uint32_t op, std::uint32_t header, int depth) {
      static unsigned n = 0;
      if (!active() || ++n > 4000) return;
      std::fprintf(stderr, "[pkt] op 0x%02X n %u depth %d%s sel %llx mask %llx\n", op,
                   ((header >> 16) & 0x3FFFu) + 1, depth, (header & 1u) ? " P" : "",
                   static_cast<unsigned long long>(g_cp.bin_select), static_cast<unsigned long long>(g_cp.bin_mask));
    };
  }
  g_cp.read_be32 = [](std::uint32_t a) { return rd32(g_base, a); };
  g_cp.load_raw32 = [](std::uint32_t a) {
    std::uint32_t v;
    std::memcpy(&v, g_base + a, 4);
    return v;
  };
  g_cp.store_raw32 = [](std::uint32_t a, std::uint32_t v) { std::memcpy(g_base + a, &v, 4); };
  g_cp.translate = [](std::uint32_t a) { return wos_gpu_virt(a); };
  // Interrupts run on the command processor's thread once the target processor
  // drops below DISPATCH_LEVEL. WOS_ASYNC_IRQ=1 delivers them from a queue on
  // their own thread instead, which lets the command processor run ahead of the
  // handler; with it the game crashes in the city loading (a stale object list).
  g_cp.interrupt = [](std::uint32_t source, std::uint32_t cpu) {
    static std::mutex m;
    static std::condition_variable cv;
    static std::deque<std::pair<std::uint32_t, std::uint32_t>> queue;
    static bool started = false;
    static const bool sync = std::getenv("WOS_ASYNC_IRQ") == nullptr;
    if (sync) return wos_gpu_interrupt(source, cpu);
    std::lock_guard<std::mutex> lock(m);
    if (!started) {
      started = true;
      std::thread([] {
        for (;;) {
          std::pair<std::uint32_t, std::uint32_t> it;
          {
            std::unique_lock<std::mutex> l(m);
            cv.wait(l, [] { return !queue.empty(); });
            it = queue.front();
            queue.pop_front();
          }
          wos_gpu_interrupt(it.first, it.second);
        }
      }).detach();
    }
    queue.emplace_back(source, cpu);
    cv.notify_one();
  };
  g_cp.yield_wait = [] {
    // A wait on memory the CPU has not written yet: give it up to ~2 s.
    thread_local unsigned spins = 0;
    thread_local std::uint64_t wait_no = 0;
    if (wait_no != g_cp.stats.waits) {  // a new wait starts a new budget
      wait_no = g_cp.stats.waits;
      spins = 0;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(100));
    if (++spins < 20000) return true;
    spins = 0;
    return false;
  };
  if (std::getenv("WOS_GPU_WATCH")) {  // every 5 s: where the command processor is
    std::thread([] {
      std::uint64_t last_swaps = ~0ull;
      unsigned still = 0, same = 0;
      std::uint64_t last_draws = 0, last_per = 0;
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const auto& st = g_cp.stats;
        // No swap for 15 s after the game started presenting: say who is blocked, once.
        if (st.swaps == last_swaps && st.swaps > 0) {
          if (++still == 3) wos_kernel_report_waits();
        } else {
          still = 0;
        }
        // Same draw count in every frame for 30 s (a frozen loading screen): report once too.
        const std::uint64_t per = st.swaps > last_swaps ? (st.draws - last_draws) / (st.swaps - last_swaps) : 0;
        if (per && per + 4 >= last_per && last_per + 4 >= per) {
          if (++same == 6) wos_kernel_report_waits();
        } else {
          same = 0;
        }
        last_per = per;
        last_draws = st.draws;
        last_swaps = st.swaps;
        std::fprintf(stderr, "[gpu-watch] stale wptr %llu ", static_cast<unsigned long long>(g_stale_wptr));
        std::fprintf(stderr, "swaps %llu draws %llu rptr %u wptr %u%s poll 0x%08X ref 0x%08X saw 0x%08X\n",
                     static_cast<unsigned long long>(st.swaps), static_cast<unsigned long long>(st.draws),
                     static_cast<unsigned>(g_rptr), static_cast<unsigned>(g_wptr), st.waiting ? " WAITING" : "", st.wait_poll, st.wait_ref,
                     st.wait_value);
      }
    }).detach();
  }
  for (;;) {
    std::uint32_t wptr;
    {
      std::unique_lock<std::mutex> lock(g_m);
      g_cv.wait(lock, [] { return g_pending; });
      g_pending = false;
      wptr = g_wptr;
    }
    std::uint32_t ring, bytes, writeback;
    wos_gpu_ring(&ring, &bytes, &writeback);
    if (!ring || !bytes) continue;
    g_rptr = g_cp.execute_ring(ring, bytes / 4, g_rptr, wptr);
    if (writeback) wr32(g_base, writeback, g_rptr);
  }
}
}  // namespace

void wos_pm4_kick(unsigned wptr) {
  std::lock_guard<std::mutex> lock(g_m);
  if (!g_started) {
    g_started = true;
    std::thread(gpu_thread).detach();
  }
  // A write pointer a little behind the last one is a stale store from another
  // thread (two threads kick the ring); taking it would make the command
  // processor see the whole ring as new and run old commands again. A real
  // wrap moves the pointer back by most of the ring.
  std::uint32_t ring, bytes, writeback;
  wos_gpu_ring(&ring, &bytes, &writeback);
  const std::uint32_t size = bytes / 4;
  if (size && g_started_wptr) {
    const std::uint32_t behind = (g_wptr + size - wptr) % size;
    if (behind != 0 && behind < size / 4) {
      ++g_stale_wptr;
      return;
    }
  }
  g_started_wptr = true;
  g_wptr = wptr;
  g_pending = true;
  g_cv.notify_one();
}

void wos_pm4_set_base(unsigned char* base) { g_base = base; }

void wos_set_frame_sink(WosFrameSink sink) {
  std::lock_guard<std::mutex> lock(g_sink_lock);
  g_sink = std::move(sink);
  g_sink_set = bool(g_sink.frame);
  g_resend = true;
}

void wos_frames_resend_all() { g_resend = true; }
const std::uint8_t* wos_guest_physical() { return g_base ? g_base + wos_gpu_virt(0) : nullptr; }

// CPU-side register access through MMIO. Writes take the CP's side effects
// (scratch mirror); the register file is shared with the GPU thread.
unsigned wos_pm4_read_reg(unsigned reg) { return g_cp.regs[reg & 0xFFFFu]; }
void wos_pm4_write_reg(unsigned reg, unsigned value) { g_cp.write_reg(reg, value); }

void wos_pm4_report() {
  dump_init();
  if (!g_dump_dir.empty() && g_last_frame_index) {
    std::map<TexKey, FrameTex> frame;
    unsigned index, draws;
    std::uint32_t front;
    {
      std::lock_guard<std::mutex> lock(g_frame_m);
      frame = g_last_frame;
      index = g_last_frame_index;
      draws = g_last_frame_draws;
      front = g_last_front;
    }
    write_frame(frame, index, draws, front);
    std::fprintf(stderr, "pm4: textures of frame %u written to %s\n", index, g_dump_dir.c_str());
  }
  const auto& s = g_cp.stats;
  std::fprintf(stderr,
               "pm4: packets %llu, reg writes %llu, mem writes %llu, fences %llu, waits %llu "
               "(timeouts %llu), draws %llu, swaps %llu, interrupts %llu, indirect %llu, "
               "unknown %llu, malformed %llu, rptr %u\n",
               (unsigned long long)s.packets, (unsigned long long)s.type0,
               (unsigned long long)s.mem_writes, (unsigned long long)s.fences,
               (unsigned long long)s.waits, (unsigned long long)s.wait_timeouts,
               (unsigned long long)s.draws, (unsigned long long)s.swaps,
               (unsigned long long)s.interrupts, (unsigned long long)s.indirect,
               (unsigned long long)s.unknown, (unsigned long long)s.bad, g_rptr);
  std::fprintf(stderr, "pm4: constant loads %llu, deepest indirect buffer %llu, too deep %llu\n",
               (unsigned long long)s.constant_loads, (unsigned long long)s.max_ib_depth,
               (unsigned long long)s.ib_too_deep);
  std::fprintf(stderr, "pm4: scratch writebacks %llu (umsk 0x%02X, addr 0x%08X, reg0..3 %u %u %u %u), unknown opcodes:",
               (unsigned long long)s.scratch_writebacks, g_cp.regs[wos_pm4::kScratchUmsk],
               g_cp.regs[wos_pm4::kScratchAddr], g_cp.regs[wos_pm4::kScratchReg0],
               g_cp.regs[wos_pm4::kScratchReg0 + 1], g_cp.regs[wos_pm4::kScratchReg0 + 2],
               g_cp.regs[wos_pm4::kScratchReg0 + 3]);
  for (std::size_t op = 0; op < s.unknown_ops.size(); ++op)
    if (s.unknown_ops[op]) std::fprintf(stderr, " 0x%02zX x%llu", op, (unsigned long long)s.unknown_ops[op]);
  std::fprintf(stderr, "\npm4: stale write pointer stores ignored: %llu", (unsigned long long)g_stale_wptr);
  std::fprintf(stderr, "\npm4: predicated packets skipped %llu:", (unsigned long long)s.predicated_skips);
  for (std::size_t op = 0; op < s.predicated_ops.size(); ++op)
    if (s.predicated_ops[op])
      std::fprintf(stderr, " 0x%02zX x%llu", op, (unsigned long long)s.predicated_ops[op]);
  std::fprintf(stderr, "\n");
  if (s.wait_timeouts)
    std::fprintf(stderr,
                 "pm4: last wait timeout: %s 0x%08X & 0x%08X func %u ref 0x%08X, saw 0x%08X\n",
                 (s.timeout_info & 0x10u) ? "memory" : "register", s.timeout_poll,
                 s.timeout_mask, s.timeout_info & 7u, s.timeout_ref, s.timeout_value);
}
