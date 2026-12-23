// SPDX-License-Identifier: MIT
// Clean-room dispatcher objects, threads and critical sections for the boot
// probe, written from the public NT/Xbox 360 calling conventions.
//
// Model: every kernel object is a guest-memory dispatcher header
//   +0 u8 Type, +1 u8 Absolute, +2 u8 Size, +3 u8 Inserted, +4 s32 SignalState
// so Ke* calls on game-owned structures and Nt* calls on handles share one
// representation. All state changes happen under one host mutex; each waiting
// thread has a wake-up of its own (Waiter). Handles map to the guest address
// of their object.
#include "kernel_common.h"

#include <atomic>
#include <chrono>
#include <algorithm>
#include <condition_variable>
#include <list>
#include <deque>
#include <cstdio>
#include <map>
#include <string>
#include <mutex>
#include <thread>
#include <vector>

#include "wos_sleep.h"

using namespace wos_kernel;

namespace {

enum ObjType : std::uint8_t {
  kNotificationEvent = 0, kSynchronizationEvent = 1, kMutant = 2,
  kSemaphore = 5, kThread = 6, kTimerNotification = 8, kTimerSynchronization = 9,
};

struct HostExtra {
  std::int32_t limit = 0;          // semaphore maximum
  std::uint32_t owner = 0;         // mutant owner (guest thread object)
  std::uint32_t recursion = 0;     // mutant recursion count
  std::uint32_t pulses = 0;        // NtPulseEvent count: wakes the threads waiting at the time
  std::uint32_t pulse_taken = 0;   // synchronization events: the last pulse a waiter took
};

std::mutex g_k;                    // guards everything below and SignalState
// One per thread that waits, in the order they came. A single condition for all
// woke every waiting thread at every signal: with the game's job workers that was
// several cores' worth of threads waking up to find it was not for them.
// On Windows an event, not a condition variable: that one spins for a while before
// it sleeps, and these waits are so many and so short that it spun half the time.
class Bell {
 public:
#if defined(_WIN32)
  Bell() : event_(CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS)),
           timer_(CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* high resolution */, TIMER_ALL_ACCESS)) {}
  ~Bell() {
    CloseHandle(event_);
    if (timer_) CloseHandle(timer_);
  }
  void ring() { SetEvent(event_); }
  void wait(std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds t) {
    lock.unlock();
    LARGE_INTEGER due;
    due.QuadPart = -std::max<long long>(1, t.count() / 100);
    if (t < std::chrono::milliseconds(20) && timer_ && SetWaitableTimer(timer_, &due, 0, nullptr, nullptr, FALSE)) {
      const HANDLE both[2] = {event_, timer_};  // the plain time-out is as coarse as the scheduler's tick
      WaitForMultipleObjects(2, both, FALSE, INFINITE);
    } else {
      WaitForSingleObject(event_, DWORD(std::max<long long>(1, std::chrono::duration_cast<std::chrono::milliseconds>(t).count())));
    }
    lock.lock();
  }

 private:
  HANDLE event_, timer_;
#else
  void ring() { cv_.notify_one(); }
  void wait(std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds t) { cv_.wait_for(lock, t); }

 private:
  std::condition_variable cv_;
#endif
};
struct Waiter {
  Bell bell;
  const std::vector<std::uint32_t>* objs = nullptr;
  bool woken = false;  // told since it last looked (a call left over from before means one look too many)
};
std::list<Waiter*> g_waiters;
std::map<std::uint32_t, std::uint32_t> g_handles;   // handle -> guest object
std::map<std::uint32_t, HostExtra> g_extra;          // guest object -> extra
std::uint32_t g_next_handle = 0x1000;
std::uint8_t* g_base = nullptr;

thread_local std::uint32_t t_self = 0;  // current guest thread object

// Wakes who waits for `obj`: everyone, or for something that `count` waits use up
// only that many of those that wait for nothing else.
void wake(std::uint32_t obj, std::int32_t count = 0) {
  const bool everyone = count <= 0;
  for (Waiter* w : g_waiters) {
    if (std::find(w->objs->begin(), w->objs->end(), obj) == w->objs->end()) continue;
    const bool counts = !everyone && w->objs->size() == 1;
    if (counts && (w->woken || count == 0)) continue;
    if (counts) --count;
    if (w->woken) continue;  // called already and not looked yet: the game pulses its workers for every job
    w->woken = true;
    w->bell.ring();
  }
}

// Probe-private fields of our thread objects (beyond what the game reads):
// +0x10 suspend count, +0x14..+0x20 start parameters, +0x24 the thread's PCR,
// +0x28 its processor number, +0x2C its affinity mask. The game's audio
// engine runs one worker per hardware thread and meets them at a barrier
// indexed by the processor number in PCR+0x10C, so every thread must report
// the processor it was created on (or moved to), not all CPU 0.
constexpr std::uint32_t kThreadPcr = 0x24, kThreadCpu = 0x28, kThreadAffinity = 0x2C;
constexpr std::uint32_t kPcrProcessor = 0x10C;
thread_local std::uint32_t t_cpu = 0;  // processor of the current thread

std::uint32_t lowest_cpu(std::uint32_t mask) {
  for (std::uint32_t i = 0; i < 6; ++i)
    if (mask & (1u << i)) return i;
  return 0;
}

// User APCs (ReadFileEx-style I/O completions) run on the thread that queued
// them, at its next alertable wait, as routine(context, arg1, arg2).
struct Apc {
  std::uint32_t routine, context, arg1, arg2;
};
thread_local std::deque<Apc> t_apcs;
thread_local PPCContext* t_ctx = nullptr;  // context of the waiting thread
constexpr std::uint32_t kStatusUserApc = 0x000000C0u;

// Runs queued APCs on a copy of the caller's context, below its stack.
bool deliver_apcs() {
  if (t_apcs.empty() || !t_ctx) return false;
  while (!t_apcs.empty()) {
    const Apc apc = t_apcs.front();
    t_apcs.pop_front();
    if ((apc.routine & 3u) || apc.routine < PPC_CODE_BASE ||
        apc.routine >= PPC_CODE_BASE + PPC_CODE_SIZE) {
      std::fprintf(stderr, "[kernel] APC routine 0x%08X is not code; dropped\n", apc.routine);
      continue;
    }
    PPCFunc* fn = PPC_LOOKUP_FUNC(g_base, apc.routine);
    if (!fn) {
      std::fprintf(stderr, "[kernel] APC routine 0x%08X has no recompiled function\n", apc.routine);
      continue;
    }
    PPCContext c = *t_ctx;
    c.r1.u64 = (t_ctx->r1.u32 - 0x1000u) & ~0xFu;
    c.r3.u64 = apc.context;
    c.r4.u64 = apc.arg1;
    c.r5.u64 = apc.arg2;
    fn(c, g_base);
  }
  return true;
}
std::atomic<std::uint32_t> g_next_tid{0x100};

std::int32_t signal_state(std::uint32_t obj) {
  return static_cast<std::int32_t>(rd32(g_base, obj + 4));
}
void set_signal_state(std::uint32_t obj, std::int32_t v) {
  wr32(g_base, obj + 4, static_cast<std::uint32_t>(v));
}

std::uint32_t new_object(ObjType type, std::uint32_t size, std::int32_t state) {
  const std::uint32_t obj = guest_alloc(size, 16);
  if (!obj) return 0;
  wr8(g_base, obj, type);
  wr8(g_base, obj + 2, static_cast<std::uint8_t>(size / 4));
  set_signal_state(obj, state);
  return obj;
}

std::uint32_t new_handle_locked(std::uint32_t obj) {
  const std::uint32_t h = g_next_handle;
  g_next_handle += 4;
  g_handles[h] = obj;
  return h;
}

std::uint32_t object_of(std::uint32_t handle) {  // caller holds g_k
  // Pseudo handle for the current thread.
  if (handle == 0xFFFFFFFEu) return t_self;
  auto it = g_handles.find(handle);
  return it == g_handles.end() ? 0 : it->second;
}

bool is_signaled(std::uint32_t obj) {
  const std::uint8_t type = rd8(g_base, obj);
  if (type == kMutant) {
    const auto& x = g_extra[obj];
    return x.owner == 0 || x.owner == t_self;
  }
  return signal_state(obj) > 0;
}

void consume(std::uint32_t obj) {
  switch (rd8(g_base, obj)) {
    case kSynchronizationEvent:
    case kTimerSynchronization: set_signal_state(obj, 0); break;
    case kSemaphore: set_signal_state(obj, signal_state(obj) - 1); break;
    case kMutant: {
      auto& x = g_extra[obj];
      x.owner = t_self;
      ++x.recursion;
      set_signal_state(obj, 0);
      break;
    }
    default: break;  // notification events and threads stay signaled
  }
}

// Timeout: null = infinite; negative = relative 100 ns; positive = absolute.
std::chrono::steady_clock::time_point deadline(std::uint32_t ptimeout, bool* infinite) {
  *infinite = ptimeout == 0;
  if (*infinite) return {};
  const auto t = static_cast<std::int64_t>(rd64(g_base, ptimeout));
  const std::int64_t rel = t < 0 ? -t : 0;  // absolute times: treat as now
  return std::chrono::steady_clock::now() + std::chrono::nanoseconds(rel * 100);
}

// Waits for one (wait_all=false) or all objects. Returns index or status.
// ---- wait registry (for the stall report) ---------------------------------
struct WaitRecord {
  const char* what = "";
  std::vector<std::uint32_t> objs;
  std::uint32_t lr = 0;
  std::uint32_t sp = 0;  // guest r1 at the call, for a stack walk
  std::chrono::steady_clock::time_point since;
};
std::mutex g_wait_m;
std::map<std::uint32_t, WaitRecord> g_waits;           // guest thread object -> current wait
std::map<std::uint32_t, std::string> g_thread_label;   // guest thread object -> name
std::map<std::uint32_t, const PPCContext*> g_thread_ctx;  // guest thread object -> its registers
thread_local std::uint32_t t_wait_lr = 0, t_wait_sp = 0;

struct WaitScope {
  WaitScope(const char* what, const std::vector<std::uint32_t>& objs, std::uint32_t lr) {
    std::lock_guard<std::mutex> lock(g_wait_m);
    WaitRecord& r = g_waits[t_self];
    r.what = what;
    r.objs = objs;
    r.lr = lr;
    r.sp = t_wait_sp;
    r.since = std::chrono::steady_clock::now();
  }
  ~WaitScope() {
    std::lock_guard<std::mutex> lock(g_wait_m);
    g_waits.erase(t_self);
  }
};

std::uint32_t wait_objects(const std::vector<std::uint32_t>& objs, bool wait_all,
                           std::uint32_t ptimeout, bool alertable = false) {
  for (auto o : objs)
    if (!o) return kStatusInvalidHandle;
  WaitScope scope(wait_all ? "wait all" : "wait any", objs, t_wait_lr);
  if (alertable && deliver_apcs()) return kStatusUserApc;
  bool infinite = false;
  const auto until = deadline(ptimeout, &infinite);
  std::unique_lock<std::mutex> lock(g_k);
  // A pulse sets and resets an event at once: it releases the threads already
  // waiting, which see it by the pulse count they started with.
  std::vector<std::uint32_t> pulses(objs.size());
  for (std::size_t i = 0; i < objs.size(); ++i) pulses[i] = g_extra[objs[i]].pulses;
  auto pulsed = [&](std::size_t i) {
    auto& x = g_extra[objs[i]];
    if (x.pulses == pulses[i]) return false;
    if (rd8(g_base, objs[i]) == kSynchronizationEvent) {  // one waiter per pulse
      if (x.pulse_taken == x.pulses) return false;
      x.pulse_taken = x.pulses;
    }
    return true;
  };
  thread_local Waiter self;
  self.objs = &objs;
  struct Listed {
    std::list<Waiter*>::iterator at{};
    bool on = false;
    ~Listed() { if (on) g_waiters.erase(at); }  // (under g_k: `lock` goes later)
  } listed;
  for (;;) {
    if (!wait_all)
      for (std::size_t i = 0; i < objs.size(); ++i)
        if (pulsed(i)) return static_cast<std::uint32_t>(i);
    if (wait_all) {
      bool all = true;
      for (auto o : objs) all = all && is_signaled(o);
      if (all) {
        for (auto o : objs) consume(o);
        return kStatusSuccess;
      }
    } else {
      for (std::size_t i = 0; i < objs.size(); ++i)
        if (is_signaled(objs[i])) {
          consume(objs[i]);
          return static_cast<std::uint32_t>(i);
        }
    }
    const auto now = std::chrono::steady_clock::now();
    if (!infinite && now >= until) return kStatusTimeout;
    if (!listed.on) {
      listed.at = g_waiters.insert(g_waiters.end(), &self);
      listed.on = true;
    }
    self.woken = false;
    // A look now and then even when nobody calls, should the game ever signal
    // an object by writing to it. (At the deadline there is one last look too.)
    std::chrono::nanoseconds nap = std::chrono::milliseconds(50);
    if (!infinite) nap = std::min<std::chrono::nanoseconds>(nap, until - now);
    self.bell.wait(lock, nap);
  }
}

std::uint32_t create_handle(std::uint32_t phandle, ObjType type, std::uint32_t size,
                            std::int32_t state) {
  const std::uint32_t obj = new_object(type, size, state);
  if (!obj) return kStatusNoMemory;
  std::lock_guard<std::mutex> lock(g_k);
  wr32(g_base, phandle, new_handle_locked(obj));
  return kStatusSuccess;
}

// ---- threads ------------------------------------------------------------

struct ThreadExit {
  std::uint32_t code;
};

std::atomic<unsigned> g_threads_started{0};

void run_guest_thread(std::uint32_t obj, std::uint32_t startup, std::uint32_t start,
                      std::uint32_t context, std::uint32_t stack_size) {
  g_threads_started.fetch_add(1);
  t_self = obj;
  PPCContext ctx{};
  struct CtxEntry {  // listed for the stall report's register dump while the thread runs
    std::uint32_t obj;
    CtxEntry(std::uint32_t o, const PPCContext* c) : obj(o) {
      std::lock_guard<std::mutex> lock(g_wait_m);
      g_thread_ctx[o] = c;
    }
    ~CtxEntry() {
      std::lock_guard<std::mutex> lock(g_wait_m);
      g_thread_ctx.erase(obj);
    }
  } ctx_entry(obj, &ctx);
  ctx.fpscr.loadFromHost();
  const std::uint32_t size = stack_size < 0x40000u ? 0x40000u : stack_size;
  const std::uint32_t stack = guest_alloc(size, 0x1000u);
  const std::uint32_t pcr = guest_alloc(0x1000u, 0x1000u);
  wos_kernel_init_pcr(pcr, nullptr);
  {
    std::lock_guard<std::mutex> lock(g_k);
    t_cpu = rd32(g_base, obj + kThreadCpu);
    wr32(g_base, obj + kThreadPcr, pcr);
    wr8(g_base, pcr + kPcrProcessor, static_cast<std::uint8_t>(t_cpu));
  }
  ctx.r1.u64 = stack + size - 0x100;
  ctx.r13.u64 = pcr;
  std::uint32_t target = start;
  if (startup) {  // XapiThreadStartup(StartAddress, StartContext)
    ctx.r3.u64 = start;
    ctx.r4.u64 = context;
    target = startup;
  } else {
    ctx.r3.u64 = context;
  }
  PPCFunc* fn = PPC_LOOKUP_FUNC(g_base, target);
  std::uint32_t code = 0;
  if (!fn) {
    std::fprintf(stderr, "[kernel] thread start 0x%08X has no recompiled function\n", target);
  } else {
    try {
      fn(ctx, g_base);
      code = ctx.r3.u32;
    } catch (const ThreadExit& e) {
      code = e.code;
    }
  }
  std::lock_guard<std::mutex> lock(g_k);
  set_signal_state(obj, 1);
  (void)code;
  wake(obj);
}

}  // namespace

void wos_kernel_set_base(std::uint8_t* base) {
  g_base = base;
  wos_gpu_set_base(base);
}

// Static thread-local storage (__declspec(thread)) from the XEX TLS header:
// the compiler reaches it through the pointer at PCR+0, so each thread needs
// its own copy of the image's TLS template there. Without it every thread
// shares address 0 as its TLS, and threads overwrite each other's state.
namespace {
std::uint32_t g_tls_raw = 0, g_tls_raw_size = 0, g_tls_size = 0, g_tls_slots = 0;
}
void wos_kernel_set_tls(std::uint32_t raw_address, std::uint32_t raw_size, std::uint32_t data_size,
                        std::uint32_t slots) {
  g_tls_raw = raw_address;
  g_tls_raw_size = raw_size < data_size ? raw_size : data_size;
  g_tls_size = data_size;
  g_tls_slots = slots;
}

// PCR (r13) layout the game reads: +0x100 current thread object; the thread
// object's +0x14C is its id (read by the renderer's ownership checks).
void wos_kernel_init_pcr(std::uint32_t pcr, const char* role) {
  (void)role;
  if (!t_self) t_self = new_object(kThread, 0x200, 0);
  wr32(g_base, pcr + 0x100, t_self);
  wr32(g_base, t_self + 0x14C, g_next_tid.fetch_add(1));
  wr32(g_base, t_self + kThreadPcr, pcr);
  wr8(g_base, pcr + kPcrProcessor, static_cast<std::uint8_t>(t_cpu));
  if (rd32(g_base, pcr) == 0 && (g_tls_size || g_tls_slots)) {
    // Layout as the kernel lays it out: the static data, then the slots.
    const std::uint32_t tls = guest_alloc(g_tls_size + g_tls_slots * 4u + 16u, 16u);
    std::memset(g_base + tls, 0, g_tls_size + g_tls_slots * 4u);
    if (g_tls_raw && g_tls_raw_size) std::memcpy(g_base + tls, g_base + g_tls_raw, g_tls_raw_size);
    wr32(g_base, pcr, tls);
  }
}

unsigned wos_kernel_threads_started() { return g_threads_started.load(); }

// NTSTATUS ExCreateThread(HANDLE* h, u32 stack, u32* tid, void* xapi_startup,
//                         void* start, void* context, u32 flags)
WOS_IMPORT(ExCreateThread) {
  wos_kernel_trace("ExCreateThread");
  const std::uint32_t phandle = ctx.r3.u32, stack = ctx.r4.u32, ptid = ctx.r5.u32;
  const std::uint32_t startup = ctx.r6.u32, start = ctx.r7.u32, context = ctx.r8.u32;
  const bool suspended = ctx.r9.u32 & 1u;
  const std::uint32_t obj = new_object(kThread, 0x200, 0);
  if (!obj) {
    ctx.r3.u64 = kStatusNoMemory;
    return;
  }
  std::uint32_t h;
  {
    std::lock_guard<std::mutex> lock(g_k);
    h = new_handle_locked(obj);
    // Suspend count lives at +0x10 of our thread object (probe-private).
    wr32(base, obj + 0x10, suspended ? 1 : 0);
    wr32(base, obj + 0x14, startup);
    wr32(base, obj + 0x18, start);
    wr32(base, obj + 0x1C, context);
    wr32(base, obj + 0x20, stack);
    // The top byte of the creation flags is the processor mask; with none
    // the thread starts on its creator's processor.
    const std::uint32_t mask = (ctx.r9.u32 >> 24) & 0x3Fu;
    const std::uint32_t cpu = mask ? lowest_cpu(mask) : t_cpu;
    wr32(base, obj + kThreadCpu, cpu);
    wr32(base, obj + kThreadAffinity, mask ? mask : (1u << cpu));
  }
  if (phandle) wr32(base, phandle, h);
  if (ptid) wr32(base, ptid, h);
  if (!suspended) std::thread(run_guest_thread, obj, startup, start, context, stack).detach();
  ctx.r3.u64 = kStatusSuccess;
}

namespace {
void resume(std::uint32_t obj, std::uint32_t pprev) {
  std::uint32_t prev;
  bool start = false;
  {
    std::lock_guard<std::mutex> lock(g_k);
    prev = rd32(g_base, obj + 0x10);
    if (prev > 0) {
      wr32(g_base, obj + 0x10, prev - 1);
      start = prev == 1;
    }
  }
  if (pprev) wr32(g_base, pprev, prev);
  if (start)
    std::thread(run_guest_thread, obj, rd32(g_base, obj + 0x14), rd32(g_base, obj + 0x18),
                rd32(g_base, obj + 0x1C), rd32(g_base, obj + 0x20)).detach();
}
}  // namespace

WOS_IMPORT(NtResumeThread) {
  std::uint32_t obj;
  {
    std::lock_guard<std::mutex> lock(g_k);
    obj = object_of(ctx.r3.u32);
  }
  if (!obj || rd8(base, obj) != kThread) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  resume(obj, ctx.r4.u32);
  ctx.r3.u64 = kStatusSuccess;
}
WOS_IMPORT(KeResumeThread) {
  (void)base;
  resume(ctx.r3.u32, 0);
  ctx.r3.u64 = 0;
}

[[noreturn]] void exit_thread(std::uint32_t code) { throw ThreadExit{code}; }
WOS_IMPORT(ExTerminateThread) {
  (void)base;
  exit_thread(ctx.r3.u32);
}

WOS_IMPORT(ObReferenceObjectByHandle) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (ctx.r5.u32) wr32(base, ctx.r5.u32, obj);
  ctx.r3.u64 = obj ? kStatusSuccess : kStatusInvalidHandle;
}
WOS_IMPORT(ObReferenceObject) { (void)base; (void)ctx; }
WOS_IMPORT(ObDereferenceObject) { (void)base; (void)ctx; }
// KeSetAffinityThread(KTHREAD* thread, u32 affinity, u32* previous)
WOS_IMPORT(KeSetAffinityThread) {
  std::lock_guard<std::mutex> lock(g_k);
  std::uint32_t obj = ctx.r3.u32;
  if (const std::uint32_t h = object_of(obj)) obj = h;  // a handle, not an object
  const std::uint32_t mask = ctx.r4.u32 & 0x3Fu;
  std::uint32_t prev = 0x3F;
  if (obj && rd8(base, obj) == kThread) {
    prev = rd32(base, obj + kThreadAffinity);
    if (!prev) prev = 1u << rd32(base, obj + kThreadCpu);
    if (mask) {
      const std::uint32_t cpu = lowest_cpu(mask);
      wr32(base, obj + kThreadAffinity, mask);
      wr32(base, obj + kThreadCpu, cpu);
      if (const std::uint32_t pcr = rd32(base, obj + kThreadPcr))
        wr8(base, pcr + kPcrProcessor, static_cast<std::uint8_t>(cpu));
      if (obj == t_self) t_cpu = cpu;
    }
  }
  if (ctx.r5.u32) wr32(base, ctx.r5.u32, prev);
  ctx.r3.u64 = kStatusSuccess;
}
WOS_IMPORT(KeSetBasePriorityThread) { (void)base; ctx.r3.u64 = 0; }
// A yield (a delay of 0) from a loop that waits for something. The first ones
// only give way; a thread that keeps yielding with nothing done in between then
// sleeps in short steps: the game's four job workers and its render thread spin
// whenever they are idle, which held a core each at full speed and took power
// and memory bandwidth from the GPU.
void idle_yield() {
  using clock = std::chrono::steady_clock;
  thread_local clock::time_point last{};
  thread_local unsigned streak = 0;
  const auto now = clock::now();
  streak = now - last < std::chrono::microseconds(3) ? streak + 1 : 0;
  if (streak > 100) wos_sleep(std::chrono::microseconds(100));  // (Windows makes it about 0.5 ms)
  else std::this_thread::yield();
  last = clock::now();
}
WOS_IMPORT(KeDelayExecutionThread) {
  // (mode, alertable, LARGE_INTEGER* interval)
  t_ctx = &ctx;
  if (ctx.r4.u32 && deliver_apcs()) {
    ctx.r3.u64 = kStatusUserApc;
    return;
  }
  const auto t = static_cast<std::int64_t>(rd64(base, ctx.r5.u32));
  const std::int64_t rel = t < 0 ? -t : 0;
  if (rel) wos_sleep(std::chrono::nanoseconds(rel * 100));
  else idle_yield();
  ctx.r3.u64 = kStatusSuccess;
}
// NTSTATUS NtYieldExecution(void): the game spins on it while it waits for
// other threads; as a stub it did nothing and counted against the probe's budget.
WOS_IMPORT(NtYieldExecution) {
  (void)base;
  idle_yield();
  ctx.r3.u64 = kStatusSuccess;
}
// Direct3D's wait for the GPU (one step of it): on the console it spins with
// db16cyc, which the recompiler drops. Give way instead.
extern "C" PPC_FUNC(__imp__sub_82AC0C10);
PPC_FUNC(sub_82AC0C10) {
  idle_yield();
  __imp__sub_82AC0C10(ctx, base);
}
WOS_IMPORT(KiApcNormalRoutineNop) { (void)base; (void)ctx; }
WOS_IMPORT(KeEnterCriticalRegion) { (void)base; (void)ctx; }
WOS_IMPORT(KeLeaveCriticalRegion) { (void)base; (void)ctx; }

// ---- events, semaphores, mutants -----------------------------------------

// NtCreateEvent(HANDLE*, OBJECT_ATTRIBUTES*, u32 type, u32 initial)
WOS_IMPORT(NtCreateEvent) {
  wos_kernel_trace("NtCreateEvent");
  (void)base;
  const ObjType type = ctx.r5.u32 ? kSynchronizationEvent : kNotificationEvent;
  ctx.r3.u64 = create_handle(ctx.r3.u32, type, 0x10, ctx.r6.u32 ? 1 : 0);
}
// System notifications. A listener is a notification event with a queue of
// (id, param) pairs; XNotifyGetNext pops one and the event stays signaled
// while any are left. A null listener handle makes the game's sound system
// give up during init. The probe plays a console with one local profile
// signed in, so every new listener starts with a sign-in change for user 0,
// and the sign-in UI only opens and closes.
namespace {
constexpr std::uint32_t kXnSysUi = 0x00000009u, kXnSysSigninChanged = 0x0000000Au;
std::map<std::uint32_t, std::deque<std::pair<std::uint32_t, std::uint32_t>>> g_listeners;  // obj -> queue
std::map<std::uint32_t, std::uint64_t> g_listener_areas;  // obj -> XNOTIFY area mask it asked for

// A notification id carries its area in bits 25..30 (XNID). A listener only
// gets the areas it asked for: the sound system's listener asks for the music
// player area alone and pops only its own ids, so a sign-in notification left
// in its queue kept its event signaled, and the thread that also drains the
// sound command queue spun on it forever (the level load after New Game hung
// with the main thread waiting for room in that queue).
bool listener_wants(std::uint32_t obj, std::uint32_t id) {
  const auto it = g_listener_areas.find(obj);
  const std::uint64_t areas = it == g_listener_areas.end() ? ~0ull : it->second;
  return (areas >> ((id >> 25) & 0x3Fu)) & 1u;
}

void post_notification_locked(std::uint32_t id, std::uint32_t param) {
  for (auto& [obj, q] : g_listeners) {
    if (!listener_wants(obj, id)) continue;
    q.emplace_back(id, param);
    set_signal_state(obj, 1);
    wake(obj);
  }
}
}  // namespace

void wos_kernel_post_notification(std::uint32_t id, std::uint32_t param) {
  std::lock_guard<std::mutex> lock(g_k);
  post_notification_locked(id, param);
}

// HANDLE XamNotifyCreateListener(u64 areas, u32 version)
WOS_IMPORT(XamNotifyCreateListener) {
  wos_kernel_trace("XamNotifyCreateListener");
  const std::uint64_t areas = ctx.r3.u64;
  const std::uint32_t slot = guest_alloc(4u, 4u);
  if (create_handle(slot, kNotificationEvent, 0x10, 0) != kStatusSuccess) {
    ctx.r3.u64 = 0;
    return;
  }
  const std::uint32_t h = rd32(base, slot);
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(h);
  g_listener_areas[obj] = areas;
  auto& q = g_listeners[obj];
  if (listener_wants(obj, kXnSysSigninChanged)) {
    q.emplace_back(kXnSysSigninChanged, 1u);  // user 0 signed in
    set_signal_state(obj, 1);
  }
  ctx.r3.u64 = h;
}

// BOOL XNotifyGetNext(HANDLE listener, u32 match_id, u32* id, u32* param)
WOS_IMPORT(XNotifyGetNext) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32), match = ctx.r4.u32;
  const std::uint32_t pid = ctx.r5.u32, pparam = ctx.r6.u32;
  auto it = g_listeners.find(obj);
  ctx.r3.u64 = 0;
  if (it == g_listeners.end()) return;
  auto& q = it->second;
  auto e = q.begin();
  if (match) {
    while (e != q.end() && e->first != match) ++e;
  }
  if (e != q.end()) {
    if (pid) wr32(base, pid, e->first);
    if (pparam) wr32(base, pparam, e->second);
    q.erase(e);
    ctx.r3.u64 = 1;
  }
  if (q.empty()) set_signal_state(obj, 0);
}

// u32 XamShowSigninUI(u32 panes, u32 flags): the profile is already signed in.
WOS_IMPORT(XamShowSigninUI) {
  std::lock_guard<std::mutex> lock(g_k);
  post_notification_locked(kXnSysUi, 1);
  post_notification_locked(kXnSysUi, 0);
  post_notification_locked(kXnSysSigninChanged, 1);
  ctx.r3.u64 = 0;
  (void)base;
}

// NtCreateSemaphore(HANDLE*, OBJECT_ATTRIBUTES*, s32 initial, s32 maximum)
WOS_IMPORT(NtCreateSemaphore) {
  (void)base;
  const std::uint32_t st = create_handle(ctx.r3.u32, kSemaphore, 0x14,
                                         static_cast<std::int32_t>(ctx.r5.u32));
  if (st == kStatusSuccess) {
    std::lock_guard<std::mutex> lock(g_k);
    g_extra[object_of(rd32(base, ctx.r3.u32))].limit = static_cast<std::int32_t>(ctx.r6.u32);
  }
  ctx.r3.u64 = st;
}
// NtCreateMutant(HANDLE*, OBJECT_ATTRIBUTES*, BOOL initial_owner)
WOS_IMPORT(NtCreateMutant) {
  wos_kernel_trace("NtCreateMutant");
  const std::uint32_t st = create_handle(ctx.r3.u32, kMutant, 0x20, 1);
  if (st == kStatusSuccess && ctx.r5.u32) {
    std::lock_guard<std::mutex> lock(g_k);
    auto& x = g_extra[object_of(rd32(base, ctx.r3.u32))];
    x.owner = t_self;
    x.recursion = 1;
  }
  ctx.r3.u64 = st;
}

namespace {
std::uint32_t set_event_obj(std::uint32_t obj) {
  const std::int32_t prev = signal_state(obj);
  set_signal_state(obj, 1);
  wake(obj, rd8(g_base, obj) == kSynchronizationEvent ? 1 : 0);
  return static_cast<std::uint32_t>(prev);
}
}  // namespace

// Used by kernel_files.cpp: queue an I/O completion APC on this thread.
void wos_kernel_queue_apc(std::uint32_t routine, std::uint32_t context, std::uint32_t arg1,
                          std::uint32_t arg2) {
  t_apcs.push_back({routine, context, arg1, arg2});
}

// Used by kernel_files.cpp: completes I/O by signaling its event handle.
void wos_kernel_signal_handle(std::uint32_t handle) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(handle);
  if (obj) set_event_obj(obj);
}

WOS_IMPORT(NtSetEvent) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (!obj) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  const std::uint32_t prev = set_event_obj(obj);
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, prev);
  ctx.r3.u64 = kStatusSuccess;
}
WOS_IMPORT(NtClearEvent) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (obj) set_signal_state(obj, 0);
  ctx.r3.u64 = obj ? kStatusSuccess : kStatusInvalidHandle;
}
WOS_IMPORT(NtPulseEvent) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  // WOS_PULSE_OLD=1: the pre-21/12 behaviour (set, then reset at once), test only.
  static const bool old = std::getenv("WOS_PULSE_OLD") != nullptr;
  if (obj && old) {
    set_event_obj(obj);
    set_signal_state(obj, 0);
  } else if (obj) {
    auto& x = g_extra[obj];
    ++x.pulses;
    set_signal_state(obj, 0);
    wake(obj);
  }
  ctx.r3.u64 = obj ? kStatusSuccess : kStatusInvalidHandle;
}
// Ke* on game-owned dispatcher headers.
WOS_IMPORT(KeSetEvent) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_k);
  ctx.r3.u64 = set_event_obj(ctx.r3.u32);
}
WOS_IMPORT(KeResetEvent) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_k);
  const std::int32_t prev = signal_state(ctx.r3.u32);
  set_signal_state(ctx.r3.u32, 0);
  ctx.r3.u64 = static_cast<std::uint32_t>(prev);
}
// KeInitializeSemaphore(KSEMAPHORE*, s32 count, s32 limit)
WOS_IMPORT(KeInitializeSemaphore) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = ctx.r3.u32;
  wr8(base, obj, kSemaphore);
  wr8(base, obj + 2, 5);
  set_signal_state(obj, static_cast<std::int32_t>(ctx.r4.u32));
  g_extra[obj].limit = static_cast<std::int32_t>(ctx.r5.u32);
}
namespace {
std::uint32_t release_semaphore(std::uint32_t obj, std::int32_t count, std::uint32_t* status) {
  const std::int32_t prev = signal_state(obj);
  const std::int32_t limit = g_extra[obj].limit;
  if (limit && prev + count > limit) {
    *status = 0xC0000047u;  // STATUS_SEMAPHORE_LIMIT_EXCEEDED
    return static_cast<std::uint32_t>(prev);
  }
  set_signal_state(obj, prev + count);
  wake(obj, count);
  *status = kStatusSuccess;
  return static_cast<std::uint32_t>(prev);
}
}  // namespace
// KeReleaseSemaphore(KSEMAPHORE*, priority, s32 adjustment, BOOL wait)
WOS_IMPORT(KeReleaseSemaphore) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_k);
  std::uint32_t st;
  ctx.r3.u64 = release_semaphore(ctx.r3.u32, static_cast<std::int32_t>(ctx.r5.u32), &st);
}
WOS_IMPORT(NtReleaseSemaphore) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (!obj) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  std::uint32_t st;
  const std::uint32_t prev = release_semaphore(obj, static_cast<std::int32_t>(ctx.r4.u32), &st);
  if (ctx.r5.u32) wr32(base, ctx.r5.u32, prev);
  ctx.r3.u64 = st;
}
WOS_IMPORT(NtReleaseMutant) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (!obj) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  auto& x = g_extra[obj];
  const std::uint32_t prev = x.recursion;
  if (x.owner == t_self && x.recursion > 0 && --x.recursion == 0) {
    x.owner = 0;
    set_signal_state(obj, 1);
    wake(obj, 1);
  }
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, prev);
  ctx.r3.u64 = kStatusSuccess;
}

// ---- waits ----------------------------------------------------------------

// NtWaitForSingleObjectEx(HANDLE, mode, alertable, LARGE_INTEGER* timeout)
WOS_IMPORT(NtWaitForSingleObjectEx) {
  t_wait_lr = ctx.lr;
  t_wait_sp = ctx.r1.u32;
  (void)base;
  std::uint32_t obj;
  {
    std::lock_guard<std::mutex> lock(g_k);
    obj = object_of(ctx.r3.u32);
  }
  t_ctx = &ctx;
  ctx.r3.u64 = wait_objects({obj}, false, ctx.r6.u32, ctx.r5.u32 != 0);
}
// NtWaitForMultipleObjectsEx(count, HANDLE*, wait_type, mode, alertable, timeout)
WOS_IMPORT(NtWaitForMultipleObjectsEx) {
  t_wait_lr = ctx.lr;
  t_wait_sp = ctx.r1.u32;
  std::vector<std::uint32_t> objs;
  {
    std::lock_guard<std::mutex> lock(g_k);
    for (std::uint32_t i = 0; i < ctx.r3.u32 && i < 64; ++i)
      objs.push_back(object_of(rd32(base, ctx.r4.u32 + 4 * i)));
  }
  t_ctx = &ctx;
  ctx.r3.u64 = wait_objects(objs, ctx.r5.u32 == 0, ctx.r8.u32, ctx.r7.u32 != 0);
}
// KeWaitForSingleObject(object*, reason, mode, alertable, LARGE_INTEGER* timeout)
WOS_IMPORT(KeWaitForSingleObject) {
  t_wait_lr = ctx.lr;
  t_wait_sp = ctx.r1.u32;
  (void)base;
  t_ctx = &ctx;
  ctx.r3.u64 = wait_objects({ctx.r3.u32}, false, ctx.r7.u32, ctx.r6.u32 != 0);
}
// KeWaitForMultipleObjects(count, object**, wait_type, reason, mode, alertable,
//                          timeout, wait_blocks)
WOS_IMPORT(KeWaitForMultipleObjects) {
  t_wait_lr = ctx.lr;
  t_wait_sp = ctx.r1.u32;
  std::vector<std::uint32_t> objs;
  for (std::uint32_t i = 0; i < ctx.r3.u32 && i < 64; ++i)
    objs.push_back(rd32(base, ctx.r4.u32 + 4 * i));
  ctx.r3.u64 = wait_objects(objs, ctx.r5.u32 == 0, ctx.r9.u32);
}

WOS_IMPORT(NtClose) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_k);
  const bool known = g_handles.erase(ctx.r3.u32) > 0;
  ctx.r3.u64 = known || wos_kernel_close_file(ctx.r3.u32) ? kStatusSuccess
                                                           : kStatusInvalidHandle;
}
// NtDuplicateObject(HANDLE source, HANDLE* target, u32 options)
WOS_IMPORT(NtDuplicateObject) {
  std::lock_guard<std::mutex> lock(g_k);
  const std::uint32_t obj = object_of(ctx.r3.u32);
  if (!obj) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, new_handle_locked(obj));
  if (ctx.r5.u32 & 1u) g_handles.erase(ctx.r3.u32);  // DUPLICATE_CLOSE_SOURCE
  ctx.r3.u64 = kStatusSuccess;
}

// ---- critical sections (host recursive mutex per guest address) ----------

namespace {
std::mutex g_cs_lock;
std::map<std::uint32_t, std::recursive_mutex*> g_cs;
std::recursive_mutex& cs(std::uint32_t addr) {
  std::lock_guard<std::mutex> lock(g_cs_lock);
  auto& m = g_cs[addr];
  if (!m) m = new std::recursive_mutex();  // never freed: lives as long as the game
  return *m;
}
}  // namespace

WOS_IMPORT(RtlInitializeCriticalSection) {
  (void)base;
  cs(ctx.r3.u32);
}
WOS_IMPORT(RtlInitializeCriticalSectionAndSpinCount) {
  (void)base;
  cs(ctx.r3.u32);
  ctx.r3.u64 = kStatusSuccess;
}
WOS_IMPORT(RtlEnterCriticalSection) {
  (void)base;
  auto& m = cs(ctx.r3.u32);
  if (m.try_lock()) return;
  t_wait_sp = ctx.r1.u32;
  WaitScope scope("critical section", {ctx.r3.u32}, ctx.lr);
  m.lock();
}
WOS_IMPORT(RtlLeaveCriticalSection) {
  (void)base;
  cs(ctx.r3.u32).unlock();
}
WOS_IMPORT(RtlTryEnterCriticalSection) {
  (void)base;
  ctx.r3.u64 = cs(ctx.r3.u32).try_lock() ? 1 : 0;
}

// ---- exceptions ----------------------------------------------------------

// RtlRaiseException(EXCEPTION_RECORD*): the MSVC "set thread name" exception
// (0x406D1388) is informational; anything else is fatal for the probe.
WOS_IMPORT(RtlRaiseException) {
  const std::uint32_t rec = ctx.r3.u32;
  const std::uint32_t code = rd32(base, rec);
  if (code == 0x406D1388u) {
    // Parameters start at +0x14: type, name pointer, thread id, flags.
    const std::uint32_t name = rd32(base, rec + 0x14 + 4);
    if (name) {
      char buf[64] = {};
      std::strncpy(buf, reinterpret_cast<const char*>(base + name), sizeof buf - 1);
      wos_kernel_thread_name(buf);
      {
        std::lock_guard<std::mutex> lock(g_wait_m);
        g_thread_label[t_self] = buf;
      }
    }
    return;
  }
  wos_kernel_fatal("RtlRaiseException", code, ctx.lr);
}

// ---- spin locks and IRQL -------------------------------------------------
// A spin lock is a guest dword: 0 when free, the owner's thread object while
// held. Stubs that did nothing let two threads into the driver's ring-buffer
// code at once, and the write pointer the GPU saw could move backwards.
// IRQL is tracked per thread. Raising to DISPATCH_LEVEL (2) or above takes
// the processor's gate, which interrupts delivered to that processor also
// take: on the console a CPU at DISPATCH_LEVEL neither switches threads nor
// takes the graphics interrupt, and D3D relies on that when it changes the
// interrupt callback (the vblank handler read a half-replaced callback).
namespace {
thread_local std::uint32_t t_irql = 0;
std::recursive_mutex g_cpu_gate[8];
thread_local int t_gate = -1;

void set_irql(std::uint32_t level) {
  if (level >= 2 && t_gate == -1) {  // -2: inside an interrupt, which holds the gate
    const int c = static_cast<int>(t_cpu & 7u);
    g_cpu_gate[c].lock();
    t_gate = c;
  } else if (level < 2 && t_gate >= 0) {
    g_cpu_gate[t_gate].unlock();
    t_gate = -1;
  }
  t_irql = level;
}

void spin_acquire(std::uint8_t* base, std::uint32_t lock) {
  auto* word = reinterpret_cast<std::uint32_t*>(base + lock);
  const std::uint32_t self = t_self ? t_self : 1u;
  for (unsigned spins = 0;; ++spins) {
    std::uint32_t expected = 0;
    if (__atomic_compare_exchange_n(word, &expected, __builtin_bswap32(self), false, __ATOMIC_ACQUIRE,
                                    __ATOMIC_RELAXED))
      return;
    if (expected == __builtin_bswap32(self)) return;  // already ours (recursive use)
    if (spins > 64) std::this_thread::yield();
  }
}
void spin_release(std::uint8_t* base, std::uint32_t lock) {
  __atomic_store_n(reinterpret_cast<std::uint32_t*>(base + lock), 0u, __ATOMIC_RELEASE);
}
}  // namespace

// u8 KfAcquireSpinLock(KSPIN_LOCK*): returns the previous IRQL.
WOS_IMPORT(KfAcquireSpinLock) {
  const std::uint32_t old = t_irql;
  set_irql(2);
  spin_acquire(base, ctx.r3.u32);
  ctx.r3.u64 = old;
}
// void KfReleaseSpinLock(KSPIN_LOCK*, u8 old_irql)
WOS_IMPORT(KfReleaseSpinLock) {
  spin_release(base, ctx.r3.u32);
  set_irql(ctx.r4.u32 & 0xFF);
}
WOS_IMPORT(KeAcquireSpinLockAtRaisedIrql) { spin_acquire(base, ctx.r3.u32); }
WOS_IMPORT(KeReleaseSpinLockFromRaisedIrql) { spin_release(base, ctx.r3.u32); }
// u8 KeRaiseIrqlToDpcLevel(): returns the previous IRQL.
WOS_IMPORT(KeRaiseIrqlToDpcLevel) {
  (void)base;
  ctx.r3.u64 = t_irql;
  set_irql(2);
}
// void KfLowerIrql(u8 irql)
WOS_IMPORT(KfLowerIrql) {
  (void)base;
  set_irql(ctx.r3.u32 & 0xFF);
}

// Interrupt delivery to a processor: waits until no thread there is at
// DISPATCH_LEVEL or above, and keeps them out while the handler runs.
void wos_kernel_interrupt_enter(unsigned cpu) {
  g_cpu_gate[cpu & 7u].lock();
  t_cpu = cpu & 7u;
  t_gate = -2;  // held by the interrupt, released by wos_kernel_interrupt_leave
  t_irql = 3;
}
void wos_kernel_interrupt_leave(unsigned cpu) {
  t_irql = 0;
  t_gate = -1;
  g_cpu_gate[cpu & 7u].unlock();
}

// Prints every guest thread that has been blocked for more than a second:
// what it waits on (object, type byte, signal state) and where it was called.
void wos_kernel_report_waits() {
  std::lock_guard<std::mutex> lock(g_wait_m);
  const auto now = std::chrono::steady_clock::now();
  // Every guest thread's registers as last stored (a racy read, for a stall that
  // has no kernel wait: a thread polling memory keeps its pointers in r29-r31).
  if (std::getenv("WOS_STALL_REGS") && g_base)
    for (const auto& kv : g_thread_ctx) {
      const PPCContext& c = *kv.second;
      std::fprintf(stderr, "  regs 0x%08X lr %08X r1 %08X r3 %08X r4 %08X r28 %08X r29 %08X r30 %08X r31 %08X\n",
                   kv.first, std::uint32_t(c.lr), c.r1.u32, c.r3.u32, c.r4.u32, c.r28.u32, c.r29.u32, c.r30.u32,
                   c.r31.u32);
      // D3D device fields a thread blocked on a GPU fence polls (r31 = device):
      // +10896 points at the completed fence, +10908 is the last fence issued.
      for (const std::uint32_t d : {c.r29.u32, c.r31.u32}) {
        if (d < 0x40000000u || d >= 0x50000000u) continue;
        const std::uint32_t p = rd32(g_base, d + 10896);
        if (p < 0x10000u) continue;
        std::fprintf(stderr, "    device %08X? fence ptr %08X -> %08X, issued %08X\n", d, p, rd32(g_base, p),
                     rd32(g_base, d + 10908));
      }
    }
  std::fprintf(stderr, "[stall] %zu guest threads blocked:\n", g_waits.size());
  for (const auto& kv : g_waits) {
    const double secs = std::chrono::duration<double>(now - kv.second.since).count();
    if (secs < 1.0) continue;
    auto label = g_thread_label.find(kv.first);
    std::fprintf(stderr, "  thread 0x%08X %-16s %s, %.1f s, called from 0x%08X:", kv.first,
                 label != g_thread_label.end() ? label->second.c_str() : "", kv.second.what, secs, kv.second.lr);
    for (std::uint32_t o : kv.second.objs)
      std::fprintf(stderr, " 0x%08X(type %u, state %d)", o, g_base ? rd8(g_base, o) : 0u,
                   g_base ? static_cast<std::int32_t>(rd32(g_base, o + 4)) : 0);
    std::fprintf(stderr, "\n");
    // Guest stack walk: each frame's back chain at [sp], the caller's LR saved
    // at back chain - 8 (mflr r12 / stw r12,-8(r1) before stwu).
    if (g_base && kv.second.sp) {
      std::fprintf(stderr, "    stack:");
      std::uint32_t sp = kv.second.sp;
      for (int depth = 0; depth < 12; ++depth) {
        const std::uint32_t back = rd32(g_base, sp);
        if (back <= sp || back - sp > 0x100000u) break;
        std::fprintf(stderr, " 0x%08X", rd32(g_base, back - 8));
        sp = back;
      }
      std::fprintf(stderr, "\n");
    }
  }
}
