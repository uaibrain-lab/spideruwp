// SPDX-License-Identifier: MIT
// Minimal, clean-room implementations of the first Xbox 360 kernel imports the
// game reaches in wos_boot_probe (single thread, Linux host). Written from
// public calling conventions; no Microsoft or game code. Every function here
// is named WOS_IMPORT(Name) so gen_import_stubs.py skips its logging stub.
// This is a diagnostic kernel for boot research, not a runtime for the port.
#include "kernel_common.h"
#include "wos_frames.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <functional>
#include <vector>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>

using namespace wos_kernel;

namespace {

// Bump allocator for guest virtual memory, below the probe's stack.
constexpr std::uint32_t kHeapBase = 0x40000000u, kHeapEnd = 0x6F000000u;
std::uint32_t g_heap = kHeapBase;
std::mutex g_heap_lock;

unsigned g_tls_next = 0;
std::mutex g_tls_lock;
thread_local std::uint32_t t_tls[64];

// Neither allocator takes memory back, so the log shows how far each has come.
void note_use(const char* what, std::uint32_t before, std::uint32_t after, std::uint32_t begin, std::uint32_t end) {
  constexpr std::uint32_t kStep = 32u << 20;
  if ((before - begin) / kStep != (after - begin) / kStep)
    std::fprintf(stderr, "[memory] %s: %u of %u MB handed out\n", what, (after - begin) >> 20, (end - begin) >> 20);
}

}  // namespace

std::uint32_t wos_kernel::guest_alloc(std::uint32_t size, std::uint32_t align) {
  std::lock_guard<std::mutex> lock(g_heap_lock);
  if (align == 0 || (align & (align - 1))) align = 16;
  const std::uint32_t at = (g_heap + align - 1) & ~(align - 1);
  if (at < g_heap || size > kHeapEnd - at) return 0;
  note_use("game heap", g_heap, at + size, kHeapBase, kHeapEnd);
  g_heap = at + size;
  return at;
}

// NTSTATUS NtAllocateVirtualMemory(void** base, size_t* size, u32 type, u32 protect, ...)
WOS_IMPORT(NtAllocateVirtualMemory) {
  wos_kernel_trace("NtAllocateVirtualMemory");
  const std::uint32_t pbase = ctx.r3.u32, psize = ctx.r4.u32;
  const std::uint32_t want = rd32(base, pbase);
  std::uint32_t size = (rd32(base, psize) + 0xFFFFu) & ~0xFFFFu;
  if (std::getenv("WOS_VM_LOG"))
    std::fprintf(stderr, "[vm] alloc at %08X size %08X type %08X\n", want, rd32(base, psize), ctx.r5.u32);
  if (want != 0) {  // fixed address: memory is already mapped and zeroed
    ctx.r3.u64 = kStatusSuccess;
    return;
  }
  const std::uint32_t at = size ? guest_alloc(size, 0x10000u) : 0;
  if (at == 0) {
    ctx.r3.u64 = kStatusNoMemory;
    return;
  }
  wr32(base, pbase, at);
  wr32(base, psize, size);
  ctx.r3.u64 = kStatusSuccess;
}

WOS_IMPORT(NtFreeVirtualMemory) {
  wos_kernel_trace("NtFreeVirtualMemory");
  if (std::getenv("WOS_VM_LOG"))
    std::fprintf(stderr, "[vm] free at %08X size %08X type %08X\n", rd32(base, ctx.r3.u32), rd32(base, ctx.r4.u32),
                 ctx.r5.u32);
  // Released regions are never handed out again (bump allocator). Decommitted
  // pages are: the game's heaps decommit and later commit the same addresses,
  // and committed pages come back zeroed on the console. Without the zeroing,
  // objects built on recommitted pages kept old contents, and stale method
  // tables sent the sound thread and the job system into garbage calls a
  // minute or two into the first level.
  constexpr std::uint32_t kMemDecommit = 0x4000u;
  const std::uint32_t at = rd32(base, ctx.r3.u32), size = rd32(base, ctx.r4.u32);
  if ((ctx.r5.u32 & kMemDecommit) && size && at >= kHeapBase && at < kHeapEnd && size <= kHeapEnd - at)
    std::memset(base + at, 0, size);
  ctx.r3.u64 = kStatusSuccess;
}

// u32 KeGetCurrentProcessType(void): 1 = title process.
WOS_IMPORT(KeGetCurrentProcessType) {
  wos_kernel_trace("KeGetCurrentProcessType");
  ctx.r3.u64 = 1;
}


// void RtlInitAnsiString(ANSI_STRING* dst, const char* src)
WOS_IMPORT(RtlInitAnsiString) {
  const std::uint32_t dst = ctx.r3.u32, src = ctx.r4.u32;
  const std::size_t len = src ? std::strlen(reinterpret_cast<char*>(base + src)) : 0;
  wr16(base, dst, static_cast<std::uint16_t>(len));
  wr16(base, dst + 2, static_cast<std::uint16_t>(src ? len + 1 : 0));
  wr32(base, dst + 4, src);
}

// u32 KeTlsAlloc(void); BOOL KeTlsSetValue(u32, u32); u32 KeTlsGetValue(u32)
WOS_IMPORT(KeTlsAlloc) {
  wos_kernel_trace("KeTlsAlloc");
  (void)base;
  std::lock_guard<std::mutex> lock(g_tls_lock);
  ctx.r3.u64 = g_tls_next < 64 ? g_tls_next++ : 0xFFFFFFFFu;
}
// TLS values are per thread (thread_local), slots are global.
WOS_IMPORT(KeTlsSetValue) {
  (void)base;
  const auto i = ctx.r3.u32;
  if (i < 64) t_tls[i] = ctx.r4.u32;
  ctx.r3.u64 = i < 64;
}
WOS_IMPORT(KeTlsGetValue) {
  (void)base;
  const auto i = ctx.r3.u32;
  ctx.r3.u64 = i < 64 ? t_tls[i] : 0;
}
WOS_IMPORT(KeTlsFree) {
  (void)base;
  ctx.r3.u64 = ctx.r3.u32 < 64;
}

// void KeQuerySystemTime(LARGE_INTEGER*): 100 ns ticks since 1601-01-01.
WOS_IMPORT(KeQuerySystemTime) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() / 100;
  wr64(base, ctx.r3.u32, static_cast<std::uint64_t>(ticks) + 116444736000000000ull);
}

// BOOL XexCheckExecutablePrivilege(u32 privilege): no privileges granted.
WOS_IMPORT(XexCheckExecutablePrivilege) { (void)base; ctx.r3.u64 = 0; }

// Fatal paths: stop the probe and say where the game gave up.
WOS_IMPORT(KeBugCheck) {
  (void)base;
  wos_kernel_fatal("KeBugCheck", ctx.r3.u32, ctx.lr);
}
WOS_IMPORT(KeBugCheckEx) {
  (void)base;
  wos_kernel_fatal("KeBugCheckEx", ctx.r3.u32, ctx.lr);
}
WOS_IMPORT(HalReturnToFirmware) {
  (void)base;
  wos_kernel_fatal("HalReturnToFirmware", ctx.r3.u32, ctx.lr);
}

namespace {
std::mutex g_phys_lock;
// Physical allocations live in their own bump region (the console maps
// physical memory high; exact placement does not matter to the probe).
constexpr std::uint32_t kPhysBase = 0xA0000000u, kPhysEnd = 0xBF000000u;
std::uint32_t g_phys = kPhysBase;
}  // namespace

// void* MmAllocatePhysicalMemoryEx(u32 flags, u32 size, u32 protect,
//                                  u32 min_addr, u32 max_addr, u32 alignment)
WOS_IMPORT(MmAllocatePhysicalMemoryEx) {
  wos_kernel_trace("MmAllocatePhysicalMemoryEx");
  (void)base;
  const std::uint32_t flags_in = ctx.r3.u32;
  (void)flags_in;
  const std::uint32_t size = (ctx.r4.u32 + 0xFFFu) & ~0xFFFu;
  std::uint32_t align = ctx.r8.u32 ? ctx.r8.u32 : 0x1000u;
  if (align & (align - 1)) align = 0x1000u;
  std::lock_guard<std::mutex> lock(g_phys_lock);
  const std::uint32_t at = (g_phys + align - 1) & ~(align - 1);
  if (size == 0 || at < g_phys || size > kPhysEnd - at) {
    ctx.r3.u64 = 0;
    return;
  }
  note_use("physical memory", g_phys, at + size, kPhysBase, kPhysEnd);
  g_phys = at + size;
  ctx.r3.u64 = at;
  if (std::getenv("WOS_VM_LOG"))
    std::fprintf(stderr, "[phys] alloc %08X size %08X flags %08X protect %08X align %08X lr %08X\n", at, size,
                 flags_in, ctx.r5.u32, align, std::uint32_t(ctx.lr));
}

// NTSTATUS MmQueryStatistics(MM_STATISTICS*): u32 Length, then page counts.
// Values describe a 512 MiB console with most memory free for the title.
WOS_IMPORT(MmQueryStatistics) {
  wos_kernel_trace("MmQueryStatistics");
  const std::uint32_t p = ctx.r3.u32;
  const std::uint32_t fields[] = {
      131072,      // TotalPhysicalPages
      8192,        // KernelPages
      98304,       // TitleAvailablePages
      0x20000000u, // TitleTotalVirtualMemoryBytes
      0x01000000u, // TitleReservedVirtualMemoryBytes
      16384,       // TitlePhysicalPages
      1024,        // TitlePoolPages
      256,         // TitleStackPages
      4096,        // TitleImagePages
      2048,        // TitleHeapPages
      2048,        // TitleVirtualPages
      256,         // TitlePageTablePages
      1024,        // TitleCachePages
      16384,       // SystemAvailablePages
      4096,        // SystemTotalVirtualMemoryBytes / pages (approximate)
  };
  for (std::size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
    wr32(base, p + 4 + 4 * static_cast<std::uint32_t>(i), fields[i]);
  ctx.r3.u64 = kStatusSuccess;
}

// ---- debug output ---------------------------------------------------------
// Minimal printf for guest format strings: %s %d %i %u %x %X %p %c %%, with
// flags/width/length skipped. Integer arguments occupy 8-byte slots.
namespace {
template <typename Arg>
std::string guest_format(std::uint8_t* base, std::uint32_t fmt, Arg next) {
  std::string out;
  const char* f = reinterpret_cast<const char*>(base + fmt);
  for (std::size_t n = 0; *f && n < 4096; ++f, ++n) {
    if (*f != '%') {
      out.push_back(*f);
      continue;
    }
    ++f;
    while (*f && std::strchr("-+ #0123456789.lhIzjt", *f)) ++f;
    char buf[64];
    switch (*f) {
      case 's': {
        const std::uint32_t p = static_cast<std::uint32_t>(next());
        out += p ? std::string(reinterpret_cast<const char*>(base + p)).substr(0, 512) : "(null)";
        break;
      }
      case 'd': case 'i':
        std::snprintf(buf, sizeof buf, "%d", static_cast<std::int32_t>(next()));
        out += buf;
        break;
      case 'u':
        std::snprintf(buf, sizeof buf, "%u", static_cast<std::uint32_t>(next()));
        out += buf;
        break;
      case 'x': case 'X': case 'p':
        std::snprintf(buf, sizeof buf, *f == 'X' ? "%X" : "%x", static_cast<std::uint32_t>(next()));
        out += buf;
        break;
      case 'c': out.push_back(static_cast<char>(next())); break;
      case 'f': case 'g': case 'e': next(); out += "<float>"; break;
      case '%': out.push_back('%'); break;
      case '\0': return out;
      default: out.push_back('?'); break;
    }
  }
  return out;
}
}  // namespace

// u32 DbgPrint(const char* fmt, ...): varargs in r4..r10.
WOS_IMPORT(DbgPrint) {
  unsigned i = 0;
  const std::uint64_t regs[] = {ctx.r4.u64, ctx.r5.u64, ctx.r6.u64, ctx.r7.u64,
                                ctx.r8.u64, ctx.r9.u64, ctx.r10.u64};
  const std::string s = guest_format(base, ctx.r3.u32, [&]() -> std::uint64_t {
    return i < 7 ? regs[i++] : 0;
  });
  wos_kernel_debug_text(s.c_str());
  ctx.r3.u64 = 0;
}

// int _vsnprintf(char* buf, size_t count, const char* fmt, va_list args):
// va_list points at 8-byte argument slots.
WOS_IMPORT(_vsnprintf) {
  const std::uint32_t buf = ctx.r3.u32, count = ctx.r4.u32;
  std::uint32_t ap = ctx.r6.u32;
  const std::string s = guest_format(base, ctx.r5.u32, [&]() -> std::uint64_t {
    const std::uint64_t v = rd64(base, ap);
    ap += 8;
    return v;
  });
  if (count) {
    const std::size_t n = s.size() < count ? s.size() : count - 1;
    std::memcpy(base + buf, s.data(), n);
    base[buf + n] = 0;
  }
  ctx.r3.u64 = s.size() < count ? static_cast<std::uint32_t>(s.size()) : 0xFFFFFFFFu;
}

std::uint64_t wos_timebase() {
  static const auto start = std::chrono::steady_clock::now();
  const auto ns = std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start);
  // WOS_TIMEBASE_SCALE=x runs the time base x times faster (test only: before
  // 21/12 mftb read the host TSC, about 60 times too fast).
  static const double scale = std::getenv("WOS_TIMEBASE_SCALE") ? std::atof(std::getenv("WOS_TIMEBASE_SCALE")) : 1.0;
  if (scale != 1.0 && scale > 0) return static_cast<std::uint64_t>(double(ns.count()) / 20.0 * scale);
  return static_cast<std::uint64_t>(ns.count()) / 20u;  // 50 MHz
}

WOS_IMPORT(KeQueryPerformanceFrequency) {
  (void)base;
  ctx.r3.u64 = 50000000ull;  // Xbox 360 time base: 50 MHz
}
WOS_IMPORT(RtlNtStatusToDosError) {
  (void)base;
  const std::uint32_t st = ctx.r3.u32;
  ctx.r3.u64 = st == 0 ? 0 : st == 0xC0000034u ? 2 /* ERROR_FILE_NOT_FOUND */
                         : st == 0xC000003Au ? 3 /* ERROR_PATH_NOT_FOUND */ : 31;
}

// BOOL VdIsHSIOTrainingSucceeded(void): the GPU link came up. Without this
// the game prints "GPU initialization (HSIO training) has failed".
WOS_IMPORT(VdIsHSIOTrainingSucceeded) {
  (void)base;
  ctx.r3.u64 = 1;
}

// void RtlFillMemoryUlong(void* dest, u32 length, u32 pattern)
WOS_IMPORT(RtlFillMemoryUlong) {
  const std::uint32_t dest = ctx.r3.u32, length = ctx.r4.u32, pattern = ctx.r5.u32;
  for (std::uint32_t i = 0; i + 4 <= length; i += 4) wr32(base, dest + i, pattern);
}

// Wide <-> narrow conversions (guest wide characters are big-endian UTF-16).
// The game builds every file name as a wide string and narrows it with
// WideCharToMultiByte, which ends here; a stub left the buffer as stack
// garbage, so the sound system opened files named after stale pointers and
// the async loader reported a dirty disc. Characters above 0xFF become '?'.
// NTSTATUS RtlUnicodeToMultiByteN(char* out, u32 out_max, u32* out_len,
//                                 const wchar* in, u32 in_bytes)
WOS_IMPORT(RtlUnicodeToMultiByteN) {
  const std::uint32_t out = ctx.r3.u32, out_max = ctx.r4.u32, pout_len = ctx.r5.u32;
  const std::uint32_t in = ctx.r6.u32, in_bytes = ctx.r7.u32;
  const std::uint32_t n = std::min(out_max, in_bytes / 2);
  for (std::uint32_t i = 0; i < n; ++i) {
    const std::uint16_t c = static_cast<std::uint16_t>((base[in + 2 * i] << 8) | base[in + 2 * i + 1]);
    base[out + i] = static_cast<std::uint8_t>(c < 0x100 ? c : '?');
  }
  if (pout_len) wr32(base, pout_len, n);
  ctx.r3.u64 = 0;
}

// NTSTATUS RtlMultiByteToUnicodeN(wchar* out, u32 out_max_bytes, u32* out_bytes,
//                                 const char* in, u32 in_bytes)
WOS_IMPORT(RtlMultiByteToUnicodeN) {
  const std::uint32_t out = ctx.r3.u32, out_max = ctx.r4.u32, pout_len = ctx.r5.u32;
  const std::uint32_t in = ctx.r6.u32, in_bytes = ctx.r7.u32;
  const std::uint32_t n = std::min(out_max / 2, in_bytes);
  for (std::uint32_t i = 0; i < n; ++i) {
    base[out + 2 * i] = 0;
    base[out + 2 * i + 1] = base[in + i];
  }
  if (pout_len) wr32(base, pout_len, n * 2);
  ctx.r3.u64 = 0;
}

// Controller. With no input the game sees a connected pad with nothing held.
// WOS_PRESS_BUTTONS="start@30,a@35,a@40" presses a button for half a second
// at each time (seconds since the first poll), so the probe can get past
// "press START" and menu screens. Buttons: start, back, a, b, x, y, up, down,
// left, right.
namespace {
struct Press {
  double at;
  std::uint16_t mask;
};
std::vector<Press> parse_presses() {
  std::vector<Press> out;
  const char* env = std::getenv("WOS_PRESS_BUTTONS");
  if (!env) return out;
  static const struct { const char* name; std::uint16_t mask; } kButtons[] = {
      {"up", 0x0001}, {"down", 0x0002}, {"left", 0x0004}, {"right", 0x0008}, {"start", 0x0010},
      {"back", 0x0020}, {"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000}, {"y", 0x8000}};
  std::string s(env);
  std::size_t i = 0;
  while (i < s.size()) {
    std::size_t j = s.find(',', i);
    if (j == std::string::npos) j = s.size();
    const std::string item = s.substr(i, j - i);
    const std::size_t at = item.find('@');
    if (at != std::string::npos) {
      const std::string name = item.substr(0, at);
      for (const auto& b : kButtons)
        if (name == b.name) out.push_back({std::atof(item.c_str() + at + 1), b.mask});
    }
    i = j + 1;
  }
  return out;
}
std::uint16_t buttons_now() {
  static const std::vector<Press> presses = parse_presses();
  static const auto start = std::chrono::steady_clock::now();
  const double t = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  std::uint16_t mask = 0;
  for (const Press& p : presses)
    if (t >= p.at && t < p.at + 0.5) mask |= p.mask;
  return mask;
}
std::atomic<std::uint32_t> g_input_packet{0};
std::atomic<std::uint32_t> g_rumble{0};  // left motor << 16 | right motor
std::mutex g_input_lock;
std::function<bool(WosPad&)> g_input_source;
}  // namespace

// WOS_PAD_FILE=path: a program on the same machine plays by rewriting this
// file: "buttons(hex) lt rt lx ly rx ry", triggers 0..255, axes -32767..32767.
// Read at most every 15 ms; while it cannot be read the last state holds.
void wos_pad_from_file(WosPad& pad) {
  static const char* path = std::getenv("WOS_PAD_FILE");
  if (!path) return;
  static std::mutex m;
  static WosPad held;
  static std::chrono::steady_clock::time_point next;
  std::lock_guard<std::mutex> lock(m);
  const auto now = std::chrono::steady_clock::now();
  if (now >= next) {
    next = now + std::chrono::milliseconds(15);
    if (std::FILE* f = std::fopen(path, "rb")) {
      unsigned b = 0;
      int v[6] = {};
      if (std::fscanf(f, "%x %d %d %d %d %d %d", &b, v, v + 1, v + 2, v + 3, v + 4, v + 5) == 7) {
        held.buttons = std::uint16_t(b);
        held.left_trigger = std::uint8_t(v[0]);
        held.right_trigger = std::uint8_t(v[1]);
        held.lx = std::int16_t(v[2]);
        held.ly = std::int16_t(v[3]);
        held.rx = std::int16_t(v[4]);
        held.ry = std::int16_t(v[5]);
      }
      std::fclose(f);
    }
  }
  if (held.buttons || held.left_trigger || held.right_trigger || held.lx || held.ly || held.rx || held.ry) pad = held;
}

void wos_set_input_source(std::function<bool(WosPad&)> source) {
  std::lock_guard<std::mutex> lock(g_input_lock);
  g_input_source = std::move(source);
}

// u32 XamInputGetState(u32 user, u32 flags, XINPUT_STATE* state)
WOS_IMPORT(XamInputGetState) {
  const std::uint32_t user = ctx.r3.u32, state = ctx.r5.u32;
  if (user != 0 && user != 0xFF) {
    ctx.r3.u64 = 1167;  // ERROR_DEVICE_NOT_CONNECTED
    return;
  }
  if (state) {
    WosPad pad;
    {
      std::lock_guard<std::mutex> lock(g_input_lock);
      if (g_input_source && !g_input_source(pad)) pad = WosPad{};
    }
    wos_pad_from_file(pad);
    pad.buttons |= buttons_now();
    const std::uint16_t b = pad.buttons;
    // XINPUT_STATE, big-endian: packet number, buttons, triggers, four stick axes.
    std::uint8_t now[12];
    now[0] = std::uint8_t(b >> 8);
    now[1] = std::uint8_t(b);
    now[2] = pad.left_trigger;
    now[3] = pad.right_trigger;
    const std::int16_t axes[4] = {pad.lx, pad.ly, pad.rx, pad.ry};
    for (int i = 0; i < 4; ++i) {
      now[4 + 2 * i] = std::uint8_t(std::uint16_t(axes[i]) >> 8);
      now[5 + 2 * i] = std::uint8_t(std::uint16_t(axes[i]));
    }
    static std::uint8_t last[12] = {};
    static std::uint16_t last_buttons = 0;
    if (std::memcmp(now, last, sizeof now) != 0) {
      std::memcpy(last, now, sizeof now);
      g_input_packet.fetch_add(1);
      if (b != last_buttons && b) std::fprintf(stderr, "[input] buttons 0x%04X\n", b);
      last_buttons = b;
    }
    wr32(base, state, g_input_packet.load());
    std::memcpy(&base[state + 4], now, sizeof now);
  }
  ctx.r3.u64 = 0;
}

std::uint32_t wos_rumble() { return g_rumble.load(std::memory_order_relaxed); }

// u32 XamInputSetState(u32 user, u32 flags, XINPUT_VIBRATION*, ...)
WOS_IMPORT(XamInputSetState) {
  const std::uint32_t user = ctx.r3.u32, vibration = ctx.r5.u32;
  if (user != 0 && user != 0xFF) {
    ctx.r3.u64 = 1167;  // ERROR_DEVICE_NOT_CONNECTED
    return;
  }
  if (vibration) g_rumble.store(rd32(base, vibration), std::memory_order_relaxed);
  ctx.r3.u64 = 0;
}

// u32 XamInputGetCapabilities(u32 user, u32 flags, XINPUT_CAPABILITIES* caps)
WOS_IMPORT(XamInputGetCapabilities) {
  const std::uint32_t user = ctx.r3.u32, caps = ctx.r5.u32;
  if (user != 0 && user != 0xFF) {
    ctx.r3.u64 = 1167;
    return;
  }
  if (caps) {
    for (std::uint32_t o = 0; o < 20; ++o) base[caps + o] = 0;
    base[caps] = 1;      // XINPUT_DEVTYPE_GAMEPAD
    base[caps + 1] = 1;  // XINPUT_DEVSUBTYPE_GAMEPAD
    base[caps + 4] = 0xFF;  // every button reported
    base[caps + 5] = 0xFF;
  }
  ctx.r3.u64 = 0;
}
