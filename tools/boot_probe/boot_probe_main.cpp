// SPDX-License-Identifier: MIT
// wos_boot_probe: first boot attempt of the recompiled Web of Shadows code on
// a Linux x64 host. Loads the operator's private XEX with XenonUtils into a
// 4 GiB guest space, installs the XenonRecomp function table and calls
// _xstart. Every kernel/XAM import is a logging stub (gen_import_stubs.py)
// that returns 0, so this shows how far the game's own code runs and which
// imports it needs first. It is NOT an emulator kernel, renders nothing and
// is not a UWP or Xbox test.
//
//   wos_boot_probe <default.xex> [timeout_seconds=20] [import_budget=2000000, 0 = none]
#include "ppc_recomp_shared.h"
#include "guest_memory.h"
#include "wos_import_log.h"
#include "wos_frames.h"

#include <file.h>
#include <image.h>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#else
#include <dlfcn.h>
#include <execinfo.h>
#include <signal.h>
#include <ucontext.h>
#include <unistd.h>
#endif
#include <atomic>
#include <chrono>
#include <thread>

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <mutex>
#include <string>
#include <vector>

namespace {

constexpr unsigned kMaxOrder = 96;
std::uint8_t* g_base = nullptr;
std::uint64_t g_calls = 0;
std::uint64_t g_budget = 2000000;
std::vector<std::uint64_t> g_counts;
unsigned g_order[kMaxOrder];
unsigned g_order_len = 0;
int g_last = -1;
const char* g_impl_order[kMaxOrder];
unsigned g_impl_len = 0;
std::mutex g_log;  // guest threads call imports concurrently
std::vector<std::string> g_thread_names;
std::vector<std::string> g_debug_text;

// Guest layout used by this probe (not the console's real memory map).
constexpr std::uint32_t kStackTop = 0x70100000u;   // 1 MiB stack below
constexpr std::uint32_t kPcr = 0x7F000000u;        // r13: zeroed 64 KiB block

}  // namespace
void (*wos_before_exit)() = nullptr;
namespace {

#if defined(_WIN32)
void out(const char* s) {
  std::fputs(s, stderr);
  std::fflush(stderr);
}
#else
void out(const char* s) { (void)!write(2, s, std::strlen(s)); }
#endif

void report(const char* why) {
  char line[256];
  std::snprintf(line, sizeof line, "\n=== WOS_BOOT_PROBE %s ===\nimport calls: %llu, distinct: %u\n",
                why, static_cast<unsigned long long>(g_calls), g_order_len);
  out(line);
  if (g_last >= 0) {
    std::snprintf(line, sizeof line, "last import: %s\n", kWosImportNames[g_last]);
    out(line);
  }
  std::snprintf(line, sizeof line, "guest threads started: %u\n", wos_kernel_threads_started());
  out(line);
  for (const auto& n : g_thread_names) {
    std::snprintf(line, sizeof line, "  thread name: %s\n", n.c_str());
    out(line);
  }
  wos_kernel_report_files();
  wos_gpu_report();
  wos_audio_report();
  wos_shader_dump_report();
  out("game debug output (DbgPrint, first lines):\n");
  for (const auto& t : g_debug_text) {
    out("  | ");
    out(t.c_str());
    if (t.empty() || t.back() != '\n') out("\n");
  }
  out("implemented imports used, in order:\n");
  for (unsigned i = 0; i < g_impl_len; ++i) {
    std::snprintf(line, sizeof line, "  - %s\n", g_impl_order[i]);
    out(line);
  }
  out("stubbed imports reached, in order (calls):\n");
  for (unsigned i = 0; i < g_order_len; ++i) {
    std::snprintf(line, sizeof line, "  %2u. %s (%llu)\n", i + 1, kWosImportNames[g_order[i]],
                  static_cast<unsigned long long>(g_counts[g_order[i]]));
    out(line);
  }
  if (wos_before_exit) wos_before_exit();
}

#if defined(_WIN32)
// Windows: the same reports from the unhandled-exception filter (it runs only
// when nothing else handled the exception: drivers may raise and handle access
// violations of their own); the time limit is a thread (there is no SIGALRM).
std::uint64_t private_mb() {
#if !(defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP)
  PROCESS_MEMORY_COUNTERS_EX pmc{};
  pmc.cb = sizeof pmc;
  if (K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof pmc))
    return pmc.PrivateUsage >> 20;
#endif
  return 0;
}

LONG WINAPI on_exception(EXCEPTION_POINTERS* e) {
  const DWORD code = e->ExceptionRecord->ExceptionCode;
  char line[200];
  if (code == EXCEPTION_ACCESS_VIOLATION && e->ExceptionRecord->NumberParameters >= 2) {
    const auto host = static_cast<std::uintptr_t>(e->ExceptionRecord->ExceptionInformation[1]);
    const auto lo = reinterpret_cast<std::uintptr_t>(g_base);
    if (host >= lo && host - lo < PPC_MEMORY_SIZE)
      std::snprintf(line, sizeof line, "fault: access violation at guest 0x%08llX\n",
                    static_cast<unsigned long long>(host - lo));
    else
      std::snprintf(line, sizeof line, "fault: access violation at host 0x%llX\n",
                    static_cast<unsigned long long>(host));
  } else if (code == EXCEPTION_INT_DIVIDE_BY_ZERO || code == EXCEPTION_INT_OVERFLOW) {
    std::snprintf(line, sizeof line, "fault: integer divide exception 0x%08lX in recompiled code\n", code);
  } else if (code == EXCEPTION_ILLEGAL_INSTRUCTION || code == EXCEPTION_STACK_OVERFLOW) {
    std::snprintf(line, sizeof line, "fault: exception 0x%08lX\n", code);
  } else {
    // Anything else (a C++ exception, a fast-fail, out of memory) goes on to
    // Windows's own report, but leave a line in the log first: without it the
    // window just closed with nothing said.
    std::snprintf(line, sizeof line, "fault: unhandled exception 0x%08lX at host %p; memory in use %llu MB\n", code,
                  e->ExceptionRecord->ExceptionAddress, static_cast<unsigned long long>(private_mb()));
    out(line);
    if (wos_before_exit) wos_before_exit();
    return EXCEPTION_CONTINUE_SEARCH;
  }
  out(line);
  report("FAULT");
  std::_Exit(4);
}

void start_time_limit(unsigned seconds) {
  std::thread([seconds] {
    std::this_thread::sleep_for(std::chrono::seconds(seconds));
    report("TIMEOUT (still running: likely a wait loop on a stubbed import)");
    std::_Exit(3);
  }).detach();
}
#else
void on_signal(int sig, siginfo_t* info, void* uctx) {
  char line[160];
  if (sig == SIGALRM) {
    report("TIMEOUT (still running: likely a wait loop on a stubbed import)");
  } else {
    const auto host = reinterpret_cast<std::uintptr_t>(info->si_addr);
    const auto lo = reinterpret_cast<std::uintptr_t>(g_base);
    if (host >= lo && host - lo < PPC_MEMORY_SIZE)
      std::snprintf(line, sizeof line, "fault: signal %d at guest 0x%08llX\n", sig,
                    static_cast<unsigned long long>(host - lo));
    else if (const long long diff = static_cast<long long>(host - lo),
             target = (diff - static_cast<long long>(PPC_IMAGE_BASE + PPC_IMAGE_SIZE)) / 2 +
                      static_cast<long long>(PPC_CODE_BASE);
             target >= 0 && target < (1ll << 32) &&
             (diff < 0 || diff >= static_cast<long long>(PPC_MEMORY_SIZE)))
      // PPC_LOOKUP_FUNC reads base + IMAGE_BASE + IMAGE_SIZE + (target - CODE_BASE) * 2
      // in 64-bit arithmetic, so a target outside the code (often a null function
      // pointer) lands outside the guest space.
      std::snprintf(line, sizeof line,
                    "fault: indirect call to guest 0x%08llX, which is not recompiled code "
                    "(null or corrupt function pointer)\n",
                    static_cast<unsigned long long>(target));
    else if (sig == SIGFPE)
      std::snprintf(line, sizeof line, "fault: SIGFPE at host %p (integer divide by zero in "
                    "recompiled code; PowerPC divw does not trap)\n", info->si_addr);
    else
      std::snprintf(line, sizeof line,
                    "fault: signal %d at host %p, %+lld bytes from guest base (host bug or "
                    "address computed outside guest space)\n",
                    sig, info->si_addr, static_cast<long long>(host - lo));
    out(line);
    // Name the recompiled function (sub_XXXXXXXX = guest address) that faulted.
    const auto* uc = static_cast<const ucontext_t*>(uctx);
    Dl_info di{};
    void* pc = reinterpret_cast<void*>(uc->uc_mcontext.gregs[REG_RIP]);
    if (dladdr(pc, &di) && di.dli_sname) {
      std::snprintf(line, sizeof line, "in host function %s\n", di.dli_sname);
      out(line);
      // The callers, which name the guest call chain (sub_XXXXXXXX).
      void* frames[24];
      const int n = backtrace(frames, 24);
      for (int i = 0, shown = 0; i < n && shown < 12; ++i) {
        Dl_info fi{};
        if (!dladdr(frames[i], &fi) || !fi.dli_sname || !std::strstr(fi.dli_sname, "sub_")) continue;
        std::snprintf(line, sizeof line, "  called from %s\n", fi.dli_sname);
        out(line);
        ++shown;
      }
    } else if (pc == nullptr) {
      // A call through a null host pointer: the return address names the caller.
      void* ret = *reinterpret_cast<void* const*>(uc->uc_mcontext.gregs[REG_RSP]);
      if (dladdr(ret, &di) && di.dli_sname) {
        std::snprintf(line, sizeof line, "called from host function %s (+0x%llx)\n", di.dli_sname,
                      static_cast<unsigned long long>(reinterpret_cast<std::uintptr_t>(ret) -
                                                      reinterpret_cast<std::uintptr_t>(di.dli_saddr)));
        out(line);
      }
    }
    report("FAULT");
  }
  _exit(sig == SIGALRM ? 3 : 4);
}

#endif  // _WIN32

}  // namespace

void wos_heap_watch_report(const std::uint32_t* values, int n);  // wos_heap_watch.cpp

// Called by PPC_CALL_INDIRECT_FUNC (wos_mmio.h) when the target has no function:
// prints the target, the return address and the general registers.
void wos_indirect_miss(std::uint32_t target, const void* ppc_context, std::uint8_t* base) {
  const auto& c = *static_cast<const PPCContext*>(ppc_context);
  char line[256];
  std::snprintf(line, sizeof line,
                "fault: indirect call to guest 0x%08X (no recompiled function there), return address "
                "0x%08X\n", target, std::uint32_t(c.lr));
  out(line);
  const std::uint32_t r[32] = {c.r0.u32,  c.r1.u32,  c.r2.u32,  c.r3.u32,  c.r4.u32,  c.r5.u32,  c.r6.u32,
                                c.r7.u32,  c.r8.u32,  c.r9.u32,  c.r10.u32, c.r11.u32, c.r12.u32, c.r13.u32,
                                c.r14.u32, c.r15.u32, c.r16.u32, c.r17.u32, c.r18.u32, c.r19.u32, c.r20.u32,
                                c.r21.u32, c.r22.u32, c.r23.u32, c.r24.u32, c.r25.u32, c.r26.u32, c.r27.u32,
                                c.r28.u32, c.r29.u32, c.r30.u32, c.r31.u32};
  for (int i = 0; i < 32; i += 4) {
    std::snprintf(line, sizeof line, "  r%-2d %08X  r%-2d %08X  r%-2d %08X  r%-2d %08X\n", i, r[i], i + 1, r[i + 1],
                  i + 2, r[i + 2], i + 3, r[i + 3]);
    out(line);
  }
  wos_heap_watch_report(r, 32);
  // The guest call stack: each frame's back chain at 0(r1), its saved LR at -8 from the caller's r1.
  {
    std::string chain = "  stack:";
    std::uint32_t sp = r[1];
    for (int depth = 0; depth < 16 && sp >= 0x40000000u && sp < 0x80000000u; ++depth) {
      std::uint32_t next, lr;
      std::memcpy(&next, base + sp, 4);
      next = __builtin_bswap32(next);
      if (next <= sp || next - sp > 0x100000u) break;
      std::memcpy(&lr, base + next - 8, 4);
      lr = __builtin_bswap32(lr);
      std::snprintf(line, sizeof line, " %08X", lr);
      chain += line;
      sp = next;
    }
    chain += "\n";
    out(chain.c_str());
  }
  // Optional: dump guest memory around an address (WOS_MISS_DUMP=register number).
  if (const char* reg = std::getenv("WOS_MISS_DUMP")) {
    const int n = std::atoi(reg);
    if (n >= 0 && n < 32) {
      const std::uint32_t at = (r[n] & ~15u) - 0x80u;
      for (std::uint32_t row = 0; row < 0x140u; row += 16) {
        std::snprintf(line, sizeof line, "  %08X:", at + row);
        out(line);
        for (std::uint32_t k = 0; k < 16; k += 4) {
          std::uint32_t v;
          std::memcpy(&v, base + at + row + k, 4);
          std::snprintf(line, sizeof line, " %08X", __builtin_bswap32(v));
          out(line);
        }
        out("\n");
      }
    }
  }
  report("INDIRECT CALL TO UNKNOWN CODE");
  std::_Exit(3);
}

void wos_kernel_debug_text(const char* text) {
  std::lock_guard<std::mutex> lock(g_log);
  if (g_debug_text.size() < 40) g_debug_text.emplace_back(std::string(text).substr(0, 200));
}

void wos_kernel_thread_name(const char* name) {
  std::lock_guard<std::mutex> lock(g_log);
  if (g_thread_names.size() < 32) g_thread_names.emplace_back(name);
}

void wos_kernel_trace(const char* name) {
  std::lock_guard<std::mutex> lock(g_log);
  for (unsigned i = 0; i < g_impl_len; ++i)
    if (g_impl_order[i] == name) return;
  if (g_impl_len < kMaxOrder) g_impl_order[g_impl_len++] = name;
}

void wos_kernel_fatal(const char* name, unsigned code, unsigned long long lr) {
  char line[160];
  std::snprintf(line, sizeof line, "fatal import %s(0x%08X) called from 0x%08llX\n", name, code, lr);
  out(line);
  report("GAME TOOK A FATAL PATH");
  std::_Exit(6);
}

// WOS_TRACE_IMPORT=<name>: print the guest call chain (back chain at 0(r1),
// saved LR at -8 from each caller frame) the first few times a stubbed
// import of that name is called, to find which game path reaches it.
void trace_import(unsigned index, const PPCContext& ctx, const unsigned char* base) {
  static const char* want = std::getenv("WOS_TRACE_IMPORT");
  if (!want || !*want || index >= kWosImportCount || std::strcmp(want, kWosImportNames[index]) != 0) return;
  // WOS_TRACE_IMPORT_SKIP=n skips the first n calls (to see a later loop).
  static long skip = std::getenv("WOS_TRACE_IMPORT_SKIP") ? std::atol(std::getenv("WOS_TRACE_IMPORT_SKIP")) : 0;
  if (skip-- > 0) return;
  static int left = 8;
  if (left-- <= 0) return;
  auto rd = [base](std::uint32_t a) {
    return (std::uint32_t(base[a]) << 24) | (std::uint32_t(base[a + 1]) << 16) |
           (std::uint32_t(base[a + 2]) << 8) | base[a + 3];
  };
  std::fprintf(stderr, "[trace] %s r3 0x%08X r4 0x%08X lr 0x%08X chain", want, ctx.r3.u32, ctx.r4.u32,
               static_cast<std::uint32_t>(ctx.lr));
  std::uint32_t sp = ctx.r1.u32;
  for (int i = 0; i < 16 && sp; ++i) {
    const std::uint32_t next = rd(sp);
    if (!next || next <= sp) break;
    std::fprintf(stderr, " 0x%08X", rd(next - 8));
    sp = next;
  }
  std::fprintf(stderr, "\n");
}

void wos_import_called(unsigned index, PPCContext& ctx, unsigned char* base) {
  std::lock_guard<std::mutex> lock(g_log);
  trace_import(index, ctx, base);
  if (index < g_counts.size()) {
    if (g_counts[index]++ == 0) {
      if (g_order_len < kMaxOrder) g_order[g_order_len++] = index;
      if (!g_budget) std::fprintf(stderr, "[import] %s is not implemented\n", kWosImportNames[index]);  // a game host's log
    }
    g_last = static_cast<int>(index);
  }
  ctx.r3.u64 = 0;
  // A budget of 0 (the game hosts) never ends the run.
  if (++g_calls >= g_budget && g_budget) {
    report("IMPORT BUDGET EXHAUSTED");
    std::_Exit(5);
  }
}

// The probe's main. A host (tools/host/wos_play_win32.cpp) builds this file
// with WOS_PROBE_NO_MAIN and calls it on a thread of its own.
int wos_probe_main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: %s <default.xex> [timeout_s] [import_budget]\n", argv[0]);
    return 2;
  }
  const unsigned timeout = argc > 2 ? static_cast<unsigned>(std::atoi(argv[2])) : 20u;
  if (argc > 3) g_budget = std::strtoull(argv[3], nullptr, 10);
  g_counts.assign(kWosImportCount, 0);

  const std::vector<std::uint8_t> file = LoadFile(argv[1]);
  if (file.size() < 4) { std::fprintf(stderr, "cannot read XEX\n"); return 1; }
  const Image image = Image::ParseImage(file.data(), file.size());
  if (!image.data || image.base != PPC_IMAGE_BASE || image.size > PPC_IMAGE_SIZE) {
    std::fprintf(stderr, "image does not match the recompiled code (base 0x%zX size 0x%X)\n",
                 image.base, image.size);
    return 1;
  }

  // The function table lives right after the image, inside the 4 GiB space.
  static_assert(PPC_IMAGE_BASE + PPC_IMAGE_SIZE + PPC_CODE_SIZE * 2 + 8 <= PPC_MEMORY_SIZE,
                "function table must fit in guest space");
  g_base = wos_map_guest_memory(PPC_MEMORY_SIZE);
  if (!g_base) return 1;
  std::memcpy(g_base + image.base, image.data.get(), image.size);
  wos_kernel_set_base(g_base);
  wos_kernel_set_variables(reinterpret_cast<const std::uint8_t*>(file.data()), file.size(), g_base);
  {
    // XEX2 optional header 0x00020104 (TLS info): slot count, raw data address,
    // data size, raw data size. The header block is plain text in the file.
    const auto* x = reinterpret_cast<const std::uint8_t*>(file.data());
    auto be = [&](std::size_t at) {
      return at + 4 <= file.size() ? (std::uint32_t(x[at]) << 24 | std::uint32_t(x[at + 1]) << 16 |
                                      std::uint32_t(x[at + 2]) << 8 | x[at + 3])
                                   : 0u;
    };
    const std::uint32_t headers = be(0x14);
    for (std::uint32_t i = 0; i < headers && i < 256; ++i) {
      if (be(0x18 + 8 * i) != 0x00020104u) continue;
      const std::uint32_t at = be(0x1C + 8 * i);
      wos_kernel_set_tls(be(at + 4), be(at + 12), be(at + 8), be(at));
      std::fprintf(stderr, "tls: %u slots, %u bytes of static data from 0x%08X\n", be(at), be(at + 8),
                   be(at + 4));
    }
  }
  // On the console the first 64 KB of the address space are not mapped, so a
  // load or store through a null pointer faults. WOS_GUARD_NULL=1 does the same
  // here, to name the code that touches it instead of letting it corrupt state.
  if (std::getenv("WOS_GUARD_NULL") && !wos_protect_guest(g_base, 0x10000, false)) {
    std::fprintf(stderr, "cannot protect the null page\n");
    return 1;
  }

  std::size_t mapped = 0;
  for (const PPCFuncMapping* m = PPCFuncMappings; m->host; ++m, ++mapped)
    PPC_LOOKUP_FUNC(g_base, m->guest) = m->host;

#if defined(_WIN32)
  SetUnhandledExceptionFilter(on_exception);
  std::set_terminate([] {
    out("fault: std::terminate (an exception nobody caught, or out of memory)\n");
    if (wos_before_exit) wos_before_exit();
    std::_Exit(5);
  });
#else
  struct sigaction sa {};
  sa.sa_sigaction = on_signal;
  sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
  static std::vector<std::uint8_t> alt(1 << 16);
  stack_t ss{};
  ss.ss_sp = alt.data();
  ss.ss_size = alt.size();
  sigaltstack(&ss, nullptr);
  for (int s : {SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGALRM}) sigaction(s, &sa, nullptr);
#endif

  std::fprintf(stderr, "image 0x%zX..0x%zX, entry 0x%zX, %zu functions, %u imports stubbed\n",
               image.base, image.base + image.size, image.entry_point, mapped, kWosImportCount);

  static PPCContext ctx{};
  ctx.r1.u64 = kStackTop - 0x100;
  ctx.r13.u64 = kPcr;
  wos_kernel_init_pcr(kPcr, "boot");
  // Seed the cached MXCSR from the host. A zero csr would make the first
  // enableFlushMode() write MXCSR with every FP exception unmasked (SIGFPE).
  ctx.fpscr.loadFromHost();
  wos_shader_dump_start(g_base);
  // WOS_SINK_TEST=1: record every frame in memory as a drawing host would, and
  // report how many and how big (the cost of handing frames over).
  if (std::getenv("WOS_SINK_TEST")) {
    struct Count {
      std::atomic<unsigned> frames{0};
      std::uint64_t bytes = 0;
      std::chrono::steady_clock::time_point since = std::chrono::steady_clock::now();
    };
    static Count count;
    WosFrameSink sink;
    // WOS_SINK_TEST=2: as the window host, a frame is taken only while the
    // drawing side (a thread that takes 40 ms a frame) is idle.
    static std::atomic<bool> busy{false};
    static const bool slow = std::atoi(std::getenv("WOS_SINK_TEST")) == 2;
    if (slow) sink.want = [] { return !busy.load(); };
    else sink.want = [] { return true; };
    sink.frame = [](std::vector<std::uint8_t>&& f) {
      if (slow) {
        busy = true;
        std::thread([] {
          std::this_thread::sleep_for(std::chrono::milliseconds(40));
          busy = false;
        }).detach();
      }
      count.bytes += f.size();
      const unsigned n = ++count.frames;
      const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - count.since).count();
      if (s >= 5.0) {
        std::fprintf(stderr, "[sink] %u frames in %.1f s (%.1f per second), %.1f MB each\n", n, s, n / s,
                     count.bytes / 1048576.0 / n);
        count.frames = 0;
        count.bytes = 0;
        count.since = std::chrono::steady_clock::now();
      }
    };
    wos_set_frame_sink(std::move(sink));
  }
#if defined(_WIN32)
  start_time_limit(timeout);
  _xstart(ctx, g_base);
#else
  alarm(timeout);
  _xstart(ctx, g_base);
  alarm(0);
#endif
  report("_xstart RETURNED");
  return 0;
}

#if !defined(WOS_PROBE_NO_MAIN)
int main(int argc, char** argv) { return wos_probe_main(argc, argv); }
#endif
