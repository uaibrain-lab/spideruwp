// SPDX-License-Identifier: MIT
// Only in a build with WOS_PROFILE=generate (see CMakeLists.txt): writes the
// counters so far to LLVM_PROFILE_FILE each time the file named by
// WOS_PROFILE_WHEN appears, and deletes that file. The game never exits by itself.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <thread>

extern "C" int __llvm_profile_write_file(void);

static const bool g_started = [] {
  const char* when = std::getenv("WOS_PROFILE_WHEN");
  if (!when) return false;
  std::thread([when] {
    for (;;) {
      std::this_thread::sleep_for(std::chrono::milliseconds(500));
      std::FILE* f = std::fopen(when, "rb");
      if (!f) continue;
      std::fclose(f);
      std::fprintf(stderr, "[profile] written: %d\n", __llvm_profile_write_file());
      std::remove(when);
    }
  }).detach();
  return true;
}();
