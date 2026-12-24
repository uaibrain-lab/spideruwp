// SPDX-License-Identifier: MIT
// Waits that are told when to look again. The game looks over and over at what
// it waits for (a job, a fence, a vertical blank); a thread that sleeps between
// two looks wakes some 1,500 times a second for nothing, and each time costs
// tens of microseconds of the kernel's work and some of the GPU's power.
#pragma once
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <condition_variable>
#endif

// One thread's wake-up. On Windows an event, not a condition variable: that one
// spins for a while before it sleeps, and these waits are so many and so short
// that it spun half the time.
class WosBell {
 public:
#if defined(_WIN32)
  WosBell() : event_(CreateEventExW(nullptr, nullptr, 0, EVENT_ALL_ACCESS)),
              timer_(CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* high resolution */, TIMER_ALL_ACCESS)) {}
  ~WosBell() {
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
  WosBell() = default;
  void ring() { cv_.notify_one(); }
  void wait(std::unique_lock<std::mutex>& lock, std::chrono::nanoseconds t) { cv_.wait_for(lock, t); }

 private:
  std::condition_variable cv_;
#endif
  WosBell(const WosBell&) = delete;
  WosBell& operator=(const WosBell&) = delete;
};

// A state somebody changes and others wait for. A waiter notes now(), looks at
// the state, and waits for a change since then: one that came between the look
// and the wait is not lost.
class WosWaitPoint {
 public:
  std::uint32_t now() const { return changes_.load(std::memory_order_seq_cst); }
  // The state changed in the way(s) `kinds` (bits): everyone who waits for one.
  void tell(std::uint32_t kinds = 1) {
    if (change()) each([&](Sleeper& s) { if (s.kinds & kinds) call(s); });
  }
  // The same, for a change that only one of them can use.
  void tell_one(std::uint32_t kinds) {
    if (change()) pass_on(kinds);
  }
  // Only the waiter that calls itself `name` can use it.
  void tell_to(std::uint32_t name) {
    if (change()) each([&](Sleeper& s) { if (s.name == name) call(s); });
  }
  // Calls one more waiter: who was told cannot use the change after all. The
  // one that waits for the fewest kinds of things, of those not called yet.
  void pass_on(std::uint32_t kinds) {
    Sleeper* best = nullptr;
    each([&](Sleeper& s) {
      if ((s.kinds & kinds) && !s.called && (!best || s.kinds < best->kinds)) best = &s;
    }, [&] { if (best) call(*best); });
  }
  // Waits for a change of `kinds` after `seen`, for `most` at the longest.
  // Returns now(), for the look that follows.
  std::uint32_t wait(std::uint32_t seen, std::chrono::nanoseconds most, std::uint32_t kinds = 1, std::uint32_t name = 0) {
    std::unique_lock<std::mutex> lock(lock_);
    waiting_.fetch_add(1, std::memory_order_seq_cst);
    if (now() == seen) {
      thread_local Sleeper self;
      self.kinds = kinds;
      self.name = name;
      self.called = false;
      sleepers_.push_back(&self);
      self.bell.wait(lock, most);
      sleepers_.erase(std::find(sleepers_.begin(), sleepers_.end(), &self));
    }
    waiting_.fetch_sub(1, std::memory_order_seq_cst);
    return now();
  }

 private:
  struct Sleeper {
    WosBell bell;
    std::uint32_t kinds = 0, name = 0;
    bool called = false;
  };
  // Whether somebody sleeps who may have to be told.
  bool change() {
    changes_.fetch_add(1, std::memory_order_seq_cst);
    return waiting_.load(std::memory_order_seq_cst) != 0;
  }
  static void call(Sleeper& s) {
    if (s.called) return;
    s.called = true;
    s.bell.ring();
  }
  template <typename Each>
  void each(Each f) { each(f, [] {}); }
  template <typename Each, typename Then>
  void each(Each f, Then then) {
    std::lock_guard<std::mutex> lock(lock_);
    for (Sleeper* s : sleepers_) f(*s);
    then();
  }
  std::atomic<std::uint32_t> changes_{1}, waiting_{0};
  std::mutex lock_;
  std::vector<Sleeper*> sleepers_;
};

// game_waits.cpp ------------------------------------------------------------

// Set while the game's delays of 0 are of no use, because the thread waits for
// what it needs in a moment.
extern thread_local bool wos_skip_delay;
// A yield from a loop that waits for something nobody tells about.
void wos_idle_yield();
// The GPU thread wrote to guest memory: somebody may wait for that fence.
extern std::atomic<std::uint32_t> wos_fence_word;  // physical address waited for; 0: none
void wos_fence_written(std::uint8_t* base);
inline void wos_gpu_wrote(std::uint8_t* base, std::uint32_t address) {
  const std::uint32_t word = wos_fence_word.load(std::memory_order_relaxed);
  if (word && !((word ^ address) & 0x1FFFFFFFu)) wos_fence_written(base);
}
// The CPU changed something the GPU thread may wait for (pm4_runner.cpp).
void wos_pm4_look_again();
