// SPDX-License-Identifier: MIT
// The guest space maps the two physical-memory windows onto one backing: a
// write through 0xA0000000 is read back through 0xC0000000 and the other way.
#include "guest_memory.h"

#include <cstdio>
#include <cstring>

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
  std::puts("GUEST_MEMORY_OK");
  return 0;
}
