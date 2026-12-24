// SPDX-License-Identifier: MIT
// GPU thread for the boot probe: runs the PM4 interpreter (pm4.h) over the
// game's ring buffer whenever CP_RB_WPTR is written, then writes the read
// pointer back where the game asked (VdEnableRingBufferRPtrWriteBack).
#include "wos_sleep.h"
#include "wos_waits.h"
#include "guest_memory.h"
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
// probe started), or, in a game host, WOS_CAPTURE_WHEN=path: each time that file
// appears (it is removed again). The file holds game data: keep it private.
wcap::Writer g_cap;
std::string g_cap_path;
std::string g_cap_when;
long g_cap_frame = -1;
double g_cap_after = -1;
bool g_cap_done = false, g_cap_init = false;
bool g_cap_to_file = false;  // the sink frame being recorded also goes to WOS_CAPTURE_FILE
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
  if (const char* w = std::getenv("WOS_CAPTURE_WHEN")) g_cap_when = w;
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

// For a host's sink: a hash of each 4 KB page of guest memory as last handed
// over (0: never) and the pages looked at in this frame. Only pages that
// changed go into a frame. By page, not by block: the game binds vertex
// buffers of 10 MB and more that overlap almost entirely (200 MB of blocks
// over 70 MB of memory in a city frame).
constexpr std::uint32_t kPages = 0x20000000u >> 12;
std::vector<std::uint64_t> g_page_sent(kPages);
std::vector<std::uint8_t> g_page_seen(kPages);
std::uint32_t g_cap_slots = ~0u;  // fetch constant slots changed since the last recorded draw

// Groups of 16 pages (guest_memory.h) that stayed the same for kCalmFrames
// frames are watched for writes instead of hashed in every frame: most of a
// frame's memory is textures and models that never change. A group that was
// written to again must stay calm for longer each time.
constexpr std::uint16_t kCalmFrames = 20;
struct Calm {
  std::uint32_t since = 0;            // the frame it was last seen changing
  std::uint16_t wait = kCalmFrames;   // frames without a change before it is watched
  bool watched = false;
  std::uint32_t epoch = 1;            // counts the times it was watched
};
// The epoch of its group under which a page was last found unchanged: only
// then does the watch speak for the page.
std::vector<std::uint32_t> g_page_epoch(kPages);
std::vector<Calm> g_calm(kPages / kWosWatchPages);
std::uint32_t g_calm_frame = 0;
bool g_watch = false;

// Whether nobody wrote to a page since its hash was taken.
bool page_untouched(std::uint32_t page) {
  Calm& c = g_calm[page / kWosWatchPages];
  if (!c.watched) return false;
  if (wos_watch_clean(page / kWosWatchPages)) return true;
  c.watched = false;
  c.since = g_calm_frame;
  c.wait = std::uint16_t(std::min<unsigned>(c.wait * 2u, 1200u));
  return false;
}

// Called for each page about to be hashed: its group may be calm by now.
void page_watch(std::uint32_t page) {
  Calm& c = g_calm[page / kWosWatchPages];
  if (g_watch && !c.watched && g_calm_frame - c.since >= c.wait) {
    c.watched = wos_watch_group(page / kWosWatchPages);
    ++c.epoch;
    if (!c.watched) c.since = g_calm_frame;
  }
}

WosWaitPoint g_look;  // for the GPU thread's waits: the CPU changed something

void sink_forget() { std::fill(g_page_sent.begin(), g_page_sent.end(), 0); }
std::atomic<bool> g_resend{false};

std::vector<std::uint8_t> cap_read(std::uint32_t gpu, std::uint32_t bytes, bool once = true) {
  std::vector<std::uint8_t> v;
  if (once && !g_cap_seen.insert({gpu, bytes}).second) return v;
  if (!gpu || !bytes || bytes > kCapBlockLimit || g_cap.mem_bytes() + bytes > kCapTotalLimit) return v;
  if ((gpu & 0x1FFFFFFFu) + std::uint64_t(bytes) > 0x20000000ull) return v;  // past 512 MB
  v.resize(bytes);
  read_gpu(gpu & 0x1FFFFFFFu, v.data(), bytes);
  return v;
}

// Records what a draw reads at gpu .. gpu + bytes.
void cap_block(std::uint32_t gpu, std::uint32_t bytes) {
  if (!g_sink_set) {
    g_cap.memory(gpu, cap_read(gpu, bytes));
    return;
  }
  const std::uint32_t p = gpu & 0x1FFFFFFFu;
  if (!gpu || !bytes || bytes > kCapBlockLimit || p + std::uint64_t(bytes) > 0x20000000ull) return;
  const std::uint32_t last = (p + bytes - 1) >> 12;
  const std::uint8_t* memory = g_base + wos_gpu_virt(0);
  auto changed = [&](std::uint32_t page) {
    if (g_page_seen[page]) return false;
    g_page_seen[page] = 1;
    const std::uint64_t sent = g_page_sent[page];
    Calm& calm = g_calm[page / kWosWatchPages];
    if (sent && g_page_epoch[page] == calm.epoch && page_untouched(page)) return false;
    if (sent) page_watch(page);
    g_page_epoch[page] = 0;
    if (wcap::hash_page(memory + (std::size_t(page) << 12)) != sent) {
      calm.since = g_calm_frame;
      return true;
    }
    if (calm.watched) g_page_epoch[page] = calm.epoch;
    return false;
  };
  for (std::uint32_t page = p >> 12; page <= last;) {
    if (!changed(page)) {
      ++page;
      continue;
    }
    std::uint32_t end = page + 1;
    while (end <= last && changed(end)) ++end;
    const std::uint8_t* copy = g_cap.memory_run(page << 12, memory + (std::size_t(page) << 12), (end - page) << 12);
    // The game may be writing the page meanwhile: remember what was handed over.
    for (std::uint32_t k = page; k < end; ++k)
      g_page_sent[k] = copy ? wcap::hash_page(copy + (std::size_t(k - page) << 12)) : 0;
    page = end + (end <= last ? 1 : 0);  // `end` was looked at already
  }
}

// Microcode in guest memory already recorded in this frame. The game binds the
// same few hundred shaders over and over: comparing beats copying and hashing.
struct CapCode {
  std::vector<std::uint8_t> code;
  std::uint64_t hash = 0, frame = 0;  // frame: the recorded frame `id` is of
  std::uint32_t id = 0;
};
std::uint64_t g_cap_code_frame = 1;
std::map<std::tuple<int, std::uint32_t, std::uint32_t>, CapCode> g_cap_code;

void cap_shader(int type) {
  const auto& b = g_cp.shader[type];
  if (b.serial == g_cap_serial[type]) return;
  g_cap_serial[type] = b.serial;
  if (b.address && (b.address & 0x1FFFFFFFu) + std::uint64_t(b.dwords) * 4 <= 0x20000000ull) {
    CapCode& known = g_cap_code[{type, b.address, b.dwords}];
    const std::uint8_t* now = g_base + wos_gpu_virt(b.address & 0x1FFFFFFFu);
    const std::size_t size = std::size_t(b.dwords) * 4;
    if (known.code.empty() || known.code.size() != size || std::memcmp(known.code.data(), now, size) != 0) {
      known.code.assign(now, now + size);
      known.hash = wcap::hash64(known.code.data(), size);
      known.frame = 0;
    }
    if (known.frame != g_cap_code_frame) {  // new to this frame
      known.id = g_cap.shader(std::uint32_t(type), b.address, known.code, known.hash);
      known.frame = g_cap_code_frame;
    }
    g_cap_shader_id[type] = known.id;
    return;
  }
  std::vector<std::uint8_t> code;
  if (b.address) {
    code = cap_read(b.address, b.dwords * 4, false);
  } else {
    for (std::uint32_t w : b.inline_code)
      for (int k = 3; k >= 0; --k) code.push_back(std::uint8_t(w >> (8 * k)));
  }
  g_cap_shader_id[type] = g_cap.shader(std::uint32_t(type), b.address, code);
}

// ---- Tiled scenes ----------------------------------------------------------
// The console's EDRAM is too small for the scene with two samples per pixel, so
// Direct3D sends it once per band of rows and resolves each band. A host's
// renderer draws the first for all of them: the draws of the others need not be
// recorded. A scene is first seen whole, and checked in every frame after.
struct Bands {
  bool scene = false;            // after the first band's resolve, before the last one's
  std::uint32_t next = 0;        // the row the next band's resolve starts at
  std::uint32_t surface = 0, size = 0;
  bool known = false;            // the frame before had these bands, all alike
  std::uint32_t known_surface = 0, known_size = 0, known_row = 0;
  bool alike = true;
  std::vector<std::uint64_t> first, draws;  // keys of the first band's draws; of the current one's
};
Bands g_bands;
std::uint64_t g_bands_skipped = 0, g_bands_wrong = 0;

// Whether this draw belongs to a band the first stands for.
bool band_repeats() {
  const auto& r = g_cp.regs;
  Bands& b = g_bands;
  const auto& dc = g_cp.draw;
  constexpr std::uint32_t kMode = 0x2208, kSurface = 0x2000, kColor = 0x2001, kDepth = 0x2002, kScissorTl = 0x2081,
                          kScissorBr = 0x2082, kCopyControl = 0x2318, kCopyPitch = 0x231A, kYScale = 0x2111;
  const std::uint32_t mode = r[kMode] & 7u;
  const bool points = (dc.initiator & 0x3Fu) == 1u;
  std::uint64_t key = 0x9E3779B97F4A7C15ull;
  for (std::uint32_t v : {dc.initiator, dc.index_base, dc.index_size, g_cp.shader[0].address, g_cp.shader[1].address, mode,
                          r[kSurface], r[kColor], r[kDepth], points ? 0u : r[kYScale], points ? 0u : r[kYScale + 1]}) {
    key = (key ^ v) * 0x94D049BB133111EBull;
    key ^= key >> 29;
  }
  const bool colour_resolve = mode == 6u && (r[kCopyControl] & 7u) < 4u && ((r[kCopyControl] >> 20) & 3u) != 3u;
  if (!colour_resolve) {
    b.draws.push_back(key);
    return b.scene && b.known;
  }
  const std::uint32_t y0 = (r[kScissorTl] >> 16) & 0x7FFFu, y1 = (r[kScissorBr] >> 16) & 0x7FFFu;
  const std::uint32_t height = (r[kCopyPitch] >> 16) & 0x3FFFu;
  if (b.scene) {
    const bool goes_on = y0 == b.next && y1 > y0 && r[kSurface] == b.surface && r[kCopyPitch] == b.size;
    b.alike = b.alike && goes_on && b.draws.size() <= b.first.size() &&
              std::equal(b.draws.rbegin(), b.draws.rend(), b.first.rbegin());
    b.next = y1;
    if (!goes_on || y1 >= height) {
      if (b.known && !b.alike && ++g_bands_wrong < 20)
        std::fprintf(stderr, "[bands] a scene's bands were not alike: recording them all again\n");
      b.known = b.alike;
      b.scene = false;
    }
  } else if (y0 == 0 && y1 && y1 < height) {
    b.known = b.known && b.known_surface == r[kSurface] && b.known_size == r[kCopyPitch] && b.known_row == y1;
    b.scene = b.alike = true;
    b.next = y1;
    b.surface = b.known_surface = r[kSurface];
    b.size = b.known_size = r[kCopyPitch];
    b.known_row = y1;
    b.first.swap(b.draws);
  }
  b.draws.clear();
  return false;
}

void cap_draw() {
  if (g_sink_set && !g_cap_to_file && band_repeats()) {
    ++g_bands_skipped;
    return;
  }
  // Register changes since the previous draw.
  static std::vector<std::pair<std::uint32_t, std::uint32_t>> changed;
  changed.clear();
  static std::vector<std::uint32_t> written;
  g_cp.take_dirty(written);
  for (std::uint32_t r : written)
    if (g_cp.regs[r] != g_cap_prev[r]) {
      changed.emplace_back(r, g_cp.regs[r]);
      g_cap_prev[r] = g_cp.regs[r];
      const std::uint32_t fetch = r - wos_pm4::kFetchConstantBase;
      if (fetch < 192) g_cap_slots |= 1u << (fetch / 6);
    }
  cap_shader(0);
  cap_shader(1);
  const auto& dc = g_cp.draw;
  // Index buffer.
  if (((dc.initiator >> 6) & 3u) == 0 && dc.index_base) {
    const std::uint32_t count = dc.initiator >> 16, size = ((dc.initiator >> 11) & 1u) ? 4u : 2u;
    cap_block(dc.index_base & ~3u, (count * size + 3u) & ~3u);
  }
  // Fetch constants the last draw had too were recorded with it.
  const std::uint32_t slots = g_cap_slots;
  g_cap_slots = 0;
  // Vertex buffers: every vertex fetch constant (3 per 6-dword slot) of type 3.
  for (std::uint32_t i = 0; slots && i < 96; ++i) {
    if (!((slots >> (i / 3)) & 1u)) {
      i += 2;  // the slot's other two
      continue;
    }
    if ((g_cp.regs[wos_pm4::kFetchConstantBase + i / 3 * 6] & 3u) == 2u) continue;  // the slot is a texture's
    const std::uint32_t d0 = g_cp.regs[wos_pm4::kFetchConstantBase + i * 2];
    const std::uint32_t d1 = g_cp.regs[wos_pm4::kFetchConstantBase + i * 2 + 1];
    if ((d0 & 3u) != 3u) continue;
    const std::uint32_t addr = d0 & ~3u, bytes = ((d1 >> 2) & 0xFFFFFFu) * 4u;
    cap_block(addr, bytes);
  }
  // Textures: mip 0 of every texture fetch constant (type 2), tiled size rounded up.
  for (std::uint32_t slot = 0; slot < 32 && slots >> slot; ++slot) {
    const std::uint32_t* d = &g_cp.regs[wos_pm4::kFetchConstantBase + slot * 6];
    if (!((slots >> slot) & 1u) || (d[0] & 3u) != 2u) continue;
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
    cap_block(base, bytes);
    const xenos::Mips mips = xenos::parse_mips(d, xenos::parse_fetch(d));
    if (mips.count) cap_block(mips.base, mips.bytes);
  }
  const std::uint32_t call[8] = {dc.initiator, dc.index_base, dc.index_size, dc.immediate,
                                 g_cap_shader_id[0], g_cap_shader_id[1], g_cp.shader[0].start,
                                 g_cp.shader[1].start};
  g_cap.draw(call, changed);
}

// A host's sink (wos_frames.h): every frame it wants, recorded in memory.
void cap_swap_sink(unsigned index, std::uint32_t front) {
  if (g_resend.exchange(false)) sink_forget();
  WosFrameSink sink;
  {
    std::lock_guard<std::mutex> lock(g_sink_lock);
    sink = g_sink;
  }
  std::vector<std::uint8_t> spare;  // what the sink left us: new memory for a frame is 300 page faults
  if (g_cap.is_open()) {
    g_cap.close();
    std::vector<std::uint8_t> bytes = g_cap.take();
    if (g_cap_to_file) {  // WOS_CAPTURE_FILE in a game host: this frame, whole, to disk
      g_cap_to_file = false;
      g_cap_done = g_cap_when.empty();
      std::FILE* f = std::fopen(g_cap_path.c_str(), "wb");
      const bool ok = f && std::fwrite(bytes.data(), 1, bytes.size(), f) == bytes.size();
      if (f) std::fclose(f);
      std::fprintf(stderr, ok ? "[capture] frame %u: %u draws, %zu shaders, %.1f MB memory -> %s\n"
                              : "[capture] frame %u: %u draws, %zu shaders, %.1f MB: cannot write %s\n",
                   index, g_cap.draws(), g_cap.shaders(), g_cap.mem_bytes() / 1048576.0, g_cap_path.c_str());
    }
    if (sink.frame) sink.frame(std::move(bytes));
    spare = std::move(bytes);
  }
  if (!sink.want || !sink.want()) return;
  cap_init();
  if (!g_cap_done && !g_cap_path.empty() && g_live_dir.empty()) {
    const double elapsed = std::chrono::duration<double>(std::chrono::steady_clock::now() - g_gpu_start).count();
    bool start = g_cap_frame >= 0 && long(index) + 1 == g_cap_frame;
    start = start || (g_cap_after >= 0 && elapsed >= g_cap_after);
    start = start || (!g_cap_when.empty() && std::remove(g_cap_when.c_str()) == 0);
    if (start) {  // every block goes in, so the file stands alone
      sink_forget();
      g_cap_to_file = true;
      std::fprintf(stderr, "[capture] recording frame %u\n", index + 1);
    }
  }
  g_cap.open_memory(index + 1, front, std::move(spare));
  g_cap.regs(g_cp.regs.data());
  g_cap_prev.assign(g_cp.regs.begin(), g_cp.regs.end());
  g_cap_seen.clear();
  g_cap_slots = ~0u;
  ++g_cap_code_frame;
  if (g_cap_code.size() > 8192) g_cap_code.clear();
  g_bands.scene = false;
  g_bands.draws.clear();
  std::fill(g_page_seen.begin(), g_page_seen.end(), 0);
  ++g_calm_frame;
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
  g_cap_slots = ~0u;
  ++g_cap_code_frame;
  if (g_cap_code.size() > 8192) g_cap_code.clear();
  g_bands.scene = false;
  g_bands.draws.clear();
  std::fill(g_page_seen.begin(), g_page_seen.end(), 0);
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
  // The textures of each frame, for WOS_DUMP_DIR and the reports without a host.
  if (g_sink_set && g_dump_dir.empty()) return;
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
  if (std::getenv("WOS_PM4_IRQ_ALL_BINS")) g_cp.predicate_interrupts = false;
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
  // WOS_NO_WATCH=1 hashes every page a frame uses, in every frame.
  g_watch = !std::getenv("WOS_NO_WATCH") && wos_watch_start(g_base);
  g_cp.host_memory = g_base;
  g_cp.read_be32 = [](std::uint32_t a) { return rd32(g_base, a); };
  g_cp.load_raw32 = [](std::uint32_t a) {
    std::uint32_t v;
    std::memcpy(&v, g_base + a, 4);
    return v;
  };
  g_cp.store_raw32 = [](std::uint32_t a, std::uint32_t v) {
    std::memcpy(g_base + a, &v, 4);
    wos_gpu_wrote(g_base, a);
  };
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
  // WOS_RING_LOG=1 also summarizes the indirect buffers the ring runs: how many,
  // how many distinct, and the most repeated ones (debugging).
  if (std::getenv("WOS_RING_LOG")) {
    g_cp.on_ib = [](std::uint32_t at, std::uint32_t dwords, int depth) {
      static std::map<std::uint64_t, std::uint32_t> seen;
      static std::uint64_t n = 0;
      ++seen[(std::uint64_t(at) << 24) | (std::uint64_t(depth) << 20) | dwords];
      if (++n % 20000) return;
      std::vector<std::pair<std::uint32_t, std::uint64_t>> top;
      for (const auto& e : seen) top.emplace_back(e.second, e.first);
      std::sort(top.rbegin(), top.rend());
      std::fprintf(stderr, "[ib] %llu run, %zu distinct; most:", static_cast<unsigned long long>(n), seen.size());
      for (std::size_t k = 0; k < top.size() && k < 6; ++k)
        std::fprintf(stderr, " %08X/%u d%u x%u", unsigned(top[k].second >> 24), unsigned(top[k].second & 0xFFFFF),
                     unsigned((top[k].second >> 20) & 15), top[k].first);
      std::fprintf(stderr, "\n");
      seen.clear();
    };
  }
  // WOS_GPU_WRITES=1 lists the 64 KB pages the command processor writes to
  // (fences, scratch mirror, screen extents), every 10 s (debugging).
  if (std::getenv("WOS_GPU_WRITES")) {
    g_cp.on_gpu_write = [](std::uint32_t gpu, std::uint32_t at, std::uint32_t bytes) {
      static std::map<std::uint32_t, std::pair<std::uint32_t, std::uint64_t>> pages;  // page -> (a gpu address, count)
      static auto last = std::chrono::steady_clock::now();
      auto& e = pages[at >> 16];
      e.first = gpu;
      e.second += bytes;
      if (std::chrono::steady_clock::now() - last < std::chrono::seconds(10)) return;
      last = std::chrono::steady_clock::now();
      std::fprintf(stderr, "[gpu-writes] %zu pages:", pages.size());
      for (const auto& p : pages)
        std::fprintf(stderr, " %04X0000(gpu %08X x%llu)", p.first, p.second.first, (unsigned long long)p.second.second);
      std::fprintf(stderr, "\n");
      pages.clear();
    };
  }
  if (std::getenv("WOS_RING_LOG")) {
    g_cp.on_pred_irq = [](std::uint64_t mask, std::uint64_t select, std::uint32_t cpus, int depth) {
      static unsigned n = 0;
      if (n++ < 60)
        std::fprintf(stderr, "[irq] predicated interrupt cpus 0x%X mask %016llX select %016llX depth %d buffers %08X %08X\n", cpus,
                     (unsigned long long)mask, (unsigned long long)select, depth, g_cp.ib_stack[0], g_cp.ib_stack[1]);
    };
    g_cp.on_fence = [](std::uint32_t addr, std::uint32_t value, int depth) {
      static std::map<std::uint32_t, std::uint32_t> last;
      static unsigned printed = 0;
      auto it = last.find(addr);
      if (it != last.end() && static_cast<std::int32_t>(value - it->second) < 0 && printed < 40) {
        ++printed;
        std::fprintf(stderr, "[fence] 0x%08X goes back 0x%X -> 0x%X at depth %d, buffers", addr, it->second, value, depth);
        for (int k = 0; k < depth && k < 8; ++k) std::fprintf(stderr, " %08X", g_cp.ib_stack[k]);
        std::fprintf(stderr, " (rptr %u wptr %u)\n", g_rptr, g_wptr);
        if (const char* dir = std::getenv("WOS_RING_DUMP")) {  // the buffers, as the GPU reads them
          std::uint32_t ring, bytes, writeback;
          wos_gpu_ring(&ring, &bytes, &writeback);
          char rname[512];
          std::snprintf(rname, sizeof rname, "%s/ring_%u.bin", dir, printed);
          if (FILE* f = std::fopen(rname, "wb")) {
            std::fwrite(g_base + ring, 1, bytes, f);
            std::fclose(f);
          }
          for (int k = 0; k < depth && k < 8; ++k) {
            char name[512];
            std::snprintf(name, sizeof name, "%s/ib_%08X_%u.bin", dir, g_cp.ib_stack[k], printed);
            if (FILE* f = std::fopen(name, "wb")) {
              std::fwrite(g_base + wos_gpu_virt(g_cp.ib_stack[k] & ~3u), 4, g_cp.ib_size[k], f);
              std::fclose(f);
            }
          }
        }
      }
      last[addr] = value;
    };
  }
  g_cp.yield_wait = [] {
    // A wait on memory the CPU has not written yet: give it up to ~2 s. Most
    // waits are D3D callbacks the CPU answers within microseconds (the command
    // processor sets a scratch register, interrupts, and waits for the CPU to
    // clear it), so spin with yields first and only then sleep. A fixed sleep
    // per poll made every callback cost a scheduler tick: about 0.15 ms on
    // Linux and up to 15.6 ms on Windows, where the queue of commands then
    // fell so far behind that the game stopped right after Start.
    using clock = std::chrono::steady_clock;
    thread_local std::uint64_t wait_no = ~0ull;
    thread_local clock::time_point began;
    thread_local unsigned polls = 0;
    if (wait_no != g_cp.stats.waits) {  // a new wait starts a new budget
      static const bool ring_log = std::getenv("WOS_RING_LOG") != nullptr;
      if (ring_log) {  // how long the waits that needed polling took (debugging)
        thread_local std::uint64_t hist[8] = {}, total_us = 0;
        thread_local clock::time_point last_print = clock::now();
        const auto now = clock::now();
        if (wait_no != ~0ull) {
          const auto us = std::chrono::duration_cast<std::chrono::microseconds>(now - began).count();
          total_us += static_cast<std::uint64_t>(us);
          int b = 0;
          for (long long t = 10; b < 7 && us >= t; t *= 10) ++b;
          ++hist[b];
        }
        if (now - last_print > std::chrono::seconds(10)) {
          std::fprintf(stderr, "[waits] polled waits by length <10us %llu <100us %llu <1ms %llu <10ms %llu <100ms %llu more %llu, %.1f s waiting\n",
                       (unsigned long long)hist[0], (unsigned long long)hist[1], (unsigned long long)hist[2],
                       (unsigned long long)hist[3], (unsigned long long)hist[4],
                       (unsigned long long)(hist[5] + hist[6] + hist[7]), total_us / 1e6);
          for (auto& h : hist) h = 0;
          total_us = 0;
          last_print = now;
        }
      }
      wait_no = g_cp.stats.waits;
      began = clock::now();
      polls = 0;
    }
    // The one long wait of a frame is for a vertical blank to show the frame
    // before: its interrupt says when (wos_pm4_look_again).
    constexpr unsigned kSpins = 256;
    thread_local std::uint32_t seen = 0;
    if (++polls < kSpins) {
      std::this_thread::yield();
      return true;
    }
    if (polls == kSpins) {
      seen = g_look.now();
      return true;
    }
    if (clock::now() - began > std::chrono::seconds(2)) return false;
    seen = g_look.wait(seen, std::chrono::milliseconds(2));
    return true;
  };
  // WOS_PEEK="addr:bytes,..." prints those guest bytes (big-endian words) every
  // 10 s, and WOS_PEEK_TABLE="ptr_addr:entry_bytes:count" the entries of a table
  // whose address is stored at ptr_addr that have a nonzero word (debugging).
  if (std::getenv("WOS_PEEK") || std::getenv("WOS_PEEK_TABLE")) {
    std::thread([] {
      auto be32 = [](std::uint32_t a) {
        const std::uint8_t* p = g_base + a;
        return std::uint32_t(p[0]) << 24 | std::uint32_t(p[1]) << 16 | std::uint32_t(p[2]) << 8 | p[3];
      };
      for (;;) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
        if (!g_base) continue;
        if (const char* e = std::getenv("WOS_PEEK")) {
          for (const char* q = e; *q;) {
            char* end = nullptr;
            const std::uint32_t a = std::uint32_t(std::strtoul(q, &end, 16));
            std::uint32_t n = 16;
            if (*end == ':') n = std::uint32_t(std::strtoul(end + 1, &end, 10));
            std::fprintf(stderr, "[peek] %08X:", a);
            for (std::uint32_t i = 0; i < n; i += 4) std::fprintf(stderr, " %08X", be32(a + i));
            std::fprintf(stderr, "\n");
            q = *end ? end + 1 : end;
          }
        }
        if (const char* e = std::getenv("WOS_PEEK_TABLE")) {
          unsigned ptr = 0, size = 32, count = 64;
          std::sscanf(e, "%x:%u:%u", &ptr, &size, &count);
          const std::uint32_t table = be32(ptr);
          std::fprintf(stderr, "[peek] table at %08X (from %08X)\n", table, ptr);
          for (unsigned i = 0; table && i < count; ++i) {
            bool any = false;
            for (unsigned k = 0; k < size; k += 4) any |= be32(table + i * size + k) != 0;
            if (!any) continue;
            std::fprintf(stderr, "[peek]   %3u:", i);
            for (unsigned k = 0; k < size; k += 4) std::fprintf(stderr, " %08X", be32(table + i * size + k));
            std::fprintf(stderr, "\n");
          }
        }
      }
    }).detach();
  }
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
    {
      static const bool ring_log = std::getenv("WOS_RING_LOG") != nullptr;
      const std::uint32_t size = bytes / 4;
      const std::uint32_t back = (g_rptr + size - wptr % size) % size;
      if (ring_log && back != 0 && back < size / 4)
        std::fprintf(stderr, "[ring] cp rptr %u is %u dwords past the new wptr %u\n", g_rptr, back, wptr);
    }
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
  static const bool ring_log = std::getenv("WOS_RING_LOG") != nullptr;
  if (ring_log && size && g_started_wptr && wptr != g_wptr) {
    const std::uint32_t ahead = (wptr + size - g_rptr) % size, had = (g_wptr + size - g_rptr) % size;
    if (ahead < had)
      std::fprintf(stderr, "[ring] wptr %u -> %u passes behind rptr %u (size %u)\n", g_wptr, wptr, g_rptr, size);
  }
  g_started_wptr = true;
  g_wptr = wptr;
  g_pending = true;
  g_cv.notify_one();
}

void wos_pm4_look_again() { g_look.tell(); }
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
void wos_pm4_write_reg(unsigned reg, unsigned value) { g_cp.write_reg_outside(reg, value); }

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
