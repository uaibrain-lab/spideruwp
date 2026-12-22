// SPDX-License-Identifier: MIT
// Sleeps with sub-millisecond precision. std::this_thread::sleep_for rounds up
// to the Windows scheduler tick (1 to 15.6 ms), too coarse for vertical blanks
// and for waits between the game and the GPU thread.
#pragma once
#include <algorithm>
#include <chrono>
#include <thread>
#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

inline void wos_sleep(std::chrono::nanoseconds t) {
  if (t.count() <= 0) return;
#if defined(_WIN32)
  struct Timer {
    HANDLE h = CreateWaitableTimerExW(nullptr, nullptr, 0x2 /* high resolution */, TIMER_ALL_ACCESS);
    ~Timer() { if (h) CloseHandle(h); }
  };
  thread_local Timer timer;
  LARGE_INTEGER due;
  due.QuadPart = -std::max<long long>(1, t.count() / 100);
  if (timer.h && SetWaitableTimer(timer.h, &due, 0, nullptr, nullptr, FALSE)) {
    WaitForSingleObject(timer.h, INFINITE);
    return;
  }
#endif
  std::this_thread::sleep_for(t);
}

template <class Clock, class Duration>
void wos_sleep_until(std::chrono::time_point<Clock, Duration> at) {
  wos_sleep(std::chrono::duration_cast<std::chrono::nanoseconds>(at - Clock::now()));
}
