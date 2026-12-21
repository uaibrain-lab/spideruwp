// SPDX-License-Identifier: MIT
// GPU thread for the boot probe: runs the PM4 interpreter (pm4.h) over the
// game's ring buffer whenever CP_RB_WPTR is written, then writes the read
// pointer back where the game asked (VdEnableRingBufferRPtrWriteBack).
#include "kernel_common.h"
#include "pm4.h"
#include "xenos_texture.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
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
  for (std::uint32_t i = 0; i < n; ++i) dst[i] = g_base[wos_gpu_virt(gpu + i)];
}

void on_draw() {
  ++g_frame_draws;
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
  g_cp.read_be32 = [](std::uint32_t a) { return rd32(g_base, a); };
  g_cp.load_raw32 = [](std::uint32_t a) {
    std::uint32_t v;
    std::memcpy(&v, g_base + a, 4);
    return v;
  };
  g_cp.store_raw32 = [](std::uint32_t a, std::uint32_t v) { std::memcpy(g_base + a, &v, 4); };
  g_cp.translate = [](std::uint32_t a) { return wos_gpu_virt(a); };
  g_cp.interrupt = [](std::uint32_t source, std::uint32_t cpu) { wos_gpu_interrupt(source, cpu); };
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
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(5));
        const auto& st = g_cp.stats;
        std::fprintf(stderr, "[gpu-watch] swaps %llu draws %llu rptr %u wptr %u%s poll 0x%08X ref 0x%08X saw 0x%08X\n",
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
  g_wptr = wptr;
  g_pending = true;
  g_cv.notify_one();
}

void wos_pm4_set_base(unsigned char* base) { g_base = base; }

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
  std::fprintf(stderr, "\n");
  if (s.wait_timeouts)
    std::fprintf(stderr,
                 "pm4: last wait timeout: %s 0x%08X & 0x%08X func %u ref 0x%08X, saw 0x%08X\n",
                 (s.timeout_info & 0x10u) ? "memory" : "register", s.timeout_poll,
                 s.timeout_mask, s.timeout_info & 7u, s.timeout_ref, s.timeout_value);
}
