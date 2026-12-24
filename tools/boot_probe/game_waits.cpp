// SPDX-License-Identifier: MIT
// The game's own waiting loops, made to sleep until there is something to see:
// its job system's (four workers and whoever waits for their work) and
// Direct3D's wait for a fence. On the console a core that spins costs nothing;
// here it takes power from the GPU and time from the threads that work.
#include "kernel_common.h"
#include "wos_mmio.h"
#include "wos_sleep.h"
#include "wos_waits.h"

#include <thread>

using namespace wos_kernel;

thread_local bool wos_skip_delay = false;

// The first yields only give way; a thread that keeps yielding with nothing
// done in between then sleeps in short steps.
void wos_idle_yield() {
  using clock = std::chrono::steady_clock;
  thread_local clock::time_point last{};
  thread_local unsigned streak = 0;
  const auto now = clock::now();
  streak = now - last < std::chrono::microseconds(3) ? streak + 1 : 0;
  if (streak > 100) wos_sleep(std::chrono::microseconds(100));  // (Windows makes it about 0.5 ms)
  else std::this_thread::yield();
  last = clock::now();
}

// ---- Jobs -----------------------------------------------------------------
// The state: three queues and the count of jobs in each; a count of all queued
// jobs and one of those taken and not finished; and the same two counts for
// each group a job may belong to (32 bytes each, the queued ones first). Each
// worker has three queues of its own besides, which only it takes from. The
// third queue is for long work (files): one worker, of kind 4, takes from no
// other, so that long work never waits for the rest.
namespace {
constexpr std::uint32_t kJobs = 0x82F718C8u, kQueueCounts = 48, kGroups = kJobs + 60, kQueued = kJobs + 72, kRunning = kJobs + 76,
                        kQuit = 0x82F71920u;
constexpr std::uint32_t kGroupQueued = 0, kGroupRunning = 28, kGroupBytes = 32;
constexpr std::uint32_t kJobBytes = 44, kJobObject = 28, kJobGroup = 32;
// What a worker's record holds: its kind, where it puts the jobs it takes, how
// many it takes at once and how many it has.
constexpr std::uint32_t kWorkerKind = 0, kWorkerQueues = 16, kWorkerJobs = 80, kWorkerBatch = 84, kWorkerTaken = 88;
constexpr std::uint32_t kNobody = 0xFFFFFFFFu;

enum : std::uint32_t { kLong = 1, kShort = 2, kFinished = 4 };  // (who waits for less is called first)
WosWaitPoint g_jobs;
thread_local std::uint32_t t_jobs_seen = 0;  // g_jobs.now() before the last look at the queues

// One less, as the game does it. Returns what is left.
std::uint32_t one_less(std::uint8_t* base, std::uint32_t at) {
  for (;;) {
    const std::uint32_t raw = wos_lwarx32(base, at), left = __builtin_bswap32(raw) - 1u;
    if (wos_stwcx32(base, at, std::int32_t(raw), __builtin_bswap32(left))) return left;
  }
}

void run_job(PPCContext& ctx, std::uint8_t* base, std::uint32_t job) {
  ctx.r3.u64 = job;
  const std::uint32_t code = rd32(base, rd32(base, job + kJobObject));
  PPC_CALL_INDIRECT_FUNC(code);
  const bool all = one_less(base, kRunning) == 0 && rd32(base, kQueued) == 0;
  const std::uint32_t group = rd32(base, job + kJobGroup);
  bool done = all;
  if (group != kNobody) {
    const std::uint32_t at = rd32(base, kGroups) + group * kGroupBytes;
    done = (one_less(base, at + kGroupRunning) == 0 && rd32(base, at + kGroupQueued) == 0) || all;
  }
  // Only that lets somebody go on: who waits for the group, or a job that
  // may not start before another group is done.
  if (done) g_jobs.tell(kFinished);
}
}  // namespace

extern "C" PPC_FUNC(__imp__sub_829633A0);  // takes a job (worker, where to, only of this group)

// Queues one (the job, which queue, whose queues).
extern "C" PPC_FUNC(__imp__sub_82962480);
PPC_FUNC(sub_82962480) {
  const std::uint32_t queue = ctx.r4.u32, whose = ctx.r5.u32;
  __imp__sub_82962480(ctx, base);
  if (whose == kJobs) g_jobs.tell_one(queue == 2 ? kLong : kShort);
  else g_jobs.tell_to(whose - kWorkerQueues);
}

// Takes jobs and runs them (worker, group, once). A worker does so until the
// game ends; a thread that waits for others' jobs calls it with `once`, as
// long as some are left: until then it helps, and here it waits.
extern "C" PPC_FUNC(__imp__sub_82963600);
PPC_FUNC(sub_82963600) {
  const std::uint32_t worker = ctx.r3.u32, group = ctx.r4.u32, sp = ctx.r1.u32;
  const bool once = ctx.r5.u32 & 0xFFu;
  const std::uint32_t jobs = rd32(base, worker + kWorkerJobs);
  ctx.r1.u32 = sp - 160;
  wr32(base, ctx.r1.u32, sp);
  auto take = [&](std::uint32_t where) {
    ctx.r3.u64 = worker;
    ctx.r4.u64 = where;
    ctx.r5.u64 = group;
    ctx.lr = 0x82963664;
    wos_skip_delay = true;
    __imp__sub_829633A0(ctx, base);
    wos_skip_delay = false;
    return (ctx.r3.u32 & 0xFFu) != 0;
  };
  // Waits after a look that found nothing to take. If there are jobs in the
  // queues this thread takes from, it may not take them, or not yet: the game's
  // conditions for that are partly times, so it looks again soon. (The count of
  // all queued jobs has those in the other workers' own queues too.)
  auto wait = [&] {
    auto queued = [&](std::uint32_t queues, std::uint32_t k) { return rd32(base, queues + kQueueCounts + 4 * k) != 0; };
    const bool files = !once && rd32(base, worker + kWorkerKind) == 4;
    const std::uint32_t own = worker + kWorkerQueues;
    const bool shorts = !files && (queued(kJobs, 0) || queued(kJobs, 1)), longs = queued(kJobs, 2);
    const bool mine = shorts || longs || queued(own, 0) || queued(own, 1) || queued(own, 2);
    // This one may have been called for it: somebody else, then.
    if (shorts) g_jobs.pass_on(kShort);
    if (longs) g_jobs.pass_on(kLong);
    const auto most = std::chrono::milliseconds(mine ? 1 : once ? 4 : 20);
    const std::uint32_t what = (files ? kLong : kLong | kShort) | (mine || once ? kFinished : 0);
    t_jobs_seen = g_jobs.wait(t_jobs_seen, most, what, worker);
  };
  for (;;) {
    if (!once) {
      if (!rd8(base, kQuit)) wait();
      if (rd8(base, kQuit)) break;
    }
    wr32(base, worker + kWorkerTaken, 0);
    if (rd32(base, worker + kWorkerBatch) == 1) {
      while (take(jobs)) run_job(ctx, base, jobs);
    } else {
      for (;;) {
        const std::uint32_t batch = rd32(base, worker + kWorkerBatch);
        std::uint32_t n = 0;
        while (std::int32_t(n) < std::int32_t(batch) && take(jobs + n * kJobBytes)) ++n;
        wr32(base, worker + kWorkerTaken, n);
        if (!n) break;
        for (std::uint32_t k = 0; k < n; ++k) run_job(ctx, base, jobs + k * kJobBytes);
      }
    }
    if (once) {
      wait();
      break;
    }
  }
  ctx.r3.u64 = 1;
  ctx.r1.u32 = sp;
}

// ---- Fences ---------------------------------------------------------------
// Direct3D numbers its fences; the GPU writes the last one it passed where
// the device says (+10896), and +10908 is the last one handed out.
std::atomic<std::uint32_t> wos_fence_word{0};
namespace {
struct FenceWait {
  std::uint32_t device, fence;
  WosBell* bell;
};
thread_local FenceWait* t_fence = nullptr;
std::mutex g_fence_lock;
std::vector<FenceWait*> g_fence_waits;

bool passed(const std::uint8_t* base, const FenceWait& w) {
  const std::uint32_t last = rd32(base, w.device + 10908), done = rd32(base, rd32(base, w.device + 10896));
  return last - w.fence >= last - done;
}
}  // namespace

void wos_fence_written(std::uint8_t* base) {
  std::lock_guard<std::mutex> lock(g_fence_lock);
  for (FenceWait* w : g_fence_waits)
    if (passed(base, *w)) w->bell->ring();
}

// Whether it is too early for a video's next picture. The video player asks in
// a loop with nothing else in it.
extern "C" PPC_FUNC(__imp__sub_82BDEE60);
PPC_FUNC(sub_82BDEE60) {
  const bool in_loop = ctx.lr == 0x825E10B8u;
  __imp__sub_82BDEE60(ctx, base);
  if (in_loop && ctx.r3.u32) wos_sleep(std::chrono::microseconds(500));
}

// Opens a video. A button pressed skips it, and the one that asked for the video
// may still be down: loading took long enough on the console, not here. The
// buttons' last known state then starts as "down".
extern "C" PPC_FUNC(__imp__sub_825E0BF8);
PPC_FUNC(sub_825E0BF8) {
  __imp__sub_825E0BF8(ctx, base);
  for (const std::uint32_t at : {0x82DBE778u, 0x82DBE77Cu, 0x82DBE780u}) wr32(base, at, 0x3F800000u);
}

// Waits for a fence (device, fence, why, ...).
extern "C" PPC_FUNC(__imp__sub_82ABA260);
PPC_FUNC(sub_82ABA260) {
  FenceWait mine{ctx.r3.u32, ctx.r4.u32, nullptr};
  FenceWait* const before = t_fence;
  t_fence = &mine;
  __imp__sub_82ABA260(ctx, base);
  t_fence = before;
}

// One step of Direct3D's waits for the GPU (what it keeps between them): on the
// console it spins with db16cyc, which the recompiler drops.
extern "C" PPC_FUNC(__imp__sub_82AC0C10);
PPC_FUNC(sub_82AC0C10) {
  if (t_fence && rd32(base, ctx.r3.u32) == t_fence->device) {
    thread_local WosBell bell;
    std::unique_lock<std::mutex> lock(g_fence_lock);
    t_fence->bell = &bell;
    g_fence_waits.push_back(t_fence);
    wos_fence_word.store(rd32(base, t_fence->device + 10896), std::memory_order_seq_cst);
    // The GPU thread may have written the fence before it saw that word: give
    // the write time to arrive, then look.
    for (int k = 0; k < 16; ++k) __builtin_ia32_pause();
    if (!passed(base, *t_fence)) bell.wait(lock, std::chrono::milliseconds(3));
    g_fence_waits.erase(std::find(g_fence_waits.begin(), g_fence_waits.end(), t_fence));
    if (g_fence_waits.empty()) wos_fence_word.store(0, std::memory_order_relaxed);
  } else {
    wos_idle_yield();
  }
  __imp__sub_82AC0C10(ctx, base);
}
