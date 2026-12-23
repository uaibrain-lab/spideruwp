// SPDX-License-Identifier: MIT
// stderr through a pipe that a thread of its own empties into the log file: a
// busy disk then never holds up the threads that report (it did: with a slow SSD
// the render thread spent 80 % of its time in WriteFile, 10 frames per second).
#pragma once
#include <fcntl.h>
#include <io.h>

#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>
#include <vector>

#if defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP && defined(__MINGW32__)
extern "C" int __cdecl _pipe(int*, unsigned, int);  // the headers hide it from apps
#endif

namespace wos_play {
struct LogThread {
  std::atomic<int> read_end{-1};
  std::atomic<long long> written{0};
  std::atomic<bool> writing{false};
};
inline LogThread g_log_thread;

// Waits until the thread has nothing left to write, 2 s at most. Runs before the
// process ends in any way that runs exit handlers; std::_Exit callers call it.
inline void drain_log() {
  std::fflush(stderr);
  if (g_log_thread.read_end < 0) return;
  // Quiet for 60 ms means empty: the thread reads as soon as there is something.
  long long seen = -1;
  for (int i = 0, quiet = 0; i < 100 && quiet < 3; ++i) {
    const long long now = g_log_thread.written;
    quiet = now == seen && !g_log_thread.writing ? quiet + 1 : 0;
    seen = now;
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
  }
}

inline void start_log_thread() {
  int ends[2];
  const int err = _fileno(stderr);
  const int file = _dup(err);
  if (file < 0) return;
  if (_pipe(ends, 1 << 20, _O_BINARY | _O_NOINHERIT) != 0) {
    std::fprintf(stderr, "[log] no pipe: written directly\n");
    _close(file);
    return;
  }
  if (_dup2(ends[1], err) != 0) {
    _close(ends[0]);
    _close(ends[1]);
    _close(file);
    return;
  }
  _close(ends[1]);
  std::setvbuf(stderr, nullptr, _IONBF, 0);
  g_log_thread.read_end = ends[0];
  std::thread([in = ends[0], file] {
    std::vector<char> buffer(1 << 16);
    for (int n; (n = _read(in, buffer.data(), unsigned(buffer.size()))) > 0;) {
      g_log_thread.writing = true;
      for (int at = 0; at < n;) {
        const int w = _write(file, buffer.data() + at, unsigned(n - at));
        if (w <= 0) break;
        at += w;
      }
      g_log_thread.written += n;
      g_log_thread.writing = false;
    }
  }).detach();
}
}  // namespace wos_play
