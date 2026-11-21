// SPDX-License-Identifier: MIT
#include "win_staging_handle.h"
#ifdef _WIN32
#include <cstdio>
int main() {
  using uwp_files::WinStagingHandle;
  WinStagingHandle invalid(INVALID_HANDLE_VALUE);
  std::uint64_t n = 123;
  if (invalid.valid() || invalid.regular_file() || invalid.size(n) ||
      invalid.append_durable(0, "a", 1) || invalid.rollback_durable(0)) return 1;
  // No host filesystem writes: the UWP authorized-root test needs WindowsStore CI.
  std::puts("WIN_STAGING_HANDLE_INVALID_TEST_OK");
  return 0;
}
#else
#include <cstdio>
int main() { std::puts("WIN_STAGING_HANDLE_WINDOWS_ONLY_SKIP"); return 0; }
#endif
