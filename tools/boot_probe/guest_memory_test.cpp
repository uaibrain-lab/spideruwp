// SPDX-License-Identifier: MIT
// The guest space maps the two physical-memory windows onto one backing: a
// write through 0xA0000000 is read back through 0xC0000000 and the other way.
#include "guest_memory.h"

#include <cstdio>
#include <cstring>
#include <initializer_list>

int main() {
  const std::uint64_t size = 0x100000000ull + 0x10000ull;
  std::uint8_t* g = wos_map_guest_memory(size);
  if (!g) {
    std::puts("GUEST_MEMORY_FAILED: map");
    return 1;
  }
  const std::uint32_t value = 0x12345678u;
  std::memcpy(g + 0xA0001000ull, &value, 4);
  std::uint32_t seen = 0;
  std::memcpy(&seen, g + 0xC0001000ull, 4);
  std::uint32_t back = 0x9ABCDEF0u, seen2 = 0;
  std::memcpy(g + 0xDFFFF000ull, &back, 4);
  std::memcpy(&seen2, g + 0xBFFFF000ull, 4);
  std::uint32_t plain = 7, other = 0;  // ordinary memory is not aliased
  std::memcpy(g + 0x40000000ull, &plain, 4);
  std::memcpy(&other, g + 0x60000000ull, 4);
  if (seen != value || seen2 != back || other != 0 || g[0x82000000ull] != 0) {
    std::puts("GUEST_MEMORY_FAILED: aliasing");
    return 1;
  }
  if (wos_watch_start(g)) {  // a watched group: clean until a write through either window
    const std::uint32_t group = 0x1000u / 4096u / kWosWatchPages;
    if (!wos_watch_group(group) || !wos_watch_clean(group)) return std::puts("GUEST_MEMORY_FAILED: watch"), 1;
    std::memcpy(&seen, g + 0xC0001000ull, 4);
    if (seen != value || !wos_watch_clean(group)) return std::puts("GUEST_MEMORY_FAILED: watched read"), 1;
    *reinterpret_cast<volatile std::uint32_t*>(g + 0xC0001000ull) = 5;
    std::memcpy(&seen, g + 0xA0001000ull, 4);
    if (seen != 5 || wos_watch_clean(group)) return std::puts("GUEST_MEMORY_FAILED: watched write"), 1;
  }
  // First touches in any order around one step, and at the ends of the pieces.
  for (const std::uint64_t at : {0x50080000ull, 0x50001000ull, 0x500FFFFCull, 0x9FFFFFFCull, 0xE0000000ull, size - 4}) {
    *reinterpret_cast<volatile std::uint32_t*>(g + at) = 9;
    if (*reinterpret_cast<volatile std::uint32_t*>(g + at) != 9) return std::puts("GUEST_MEMORY_FAILED: touch"), 1;
  }
  std::puts("GUEST_MEMORY_OK");
  return 0;
}
