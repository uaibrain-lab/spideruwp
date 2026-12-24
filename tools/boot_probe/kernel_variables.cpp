// SPDX-License-Identifier: MIT
// The variables the console's kernel exports. A program imports them as
// addresses, which the loader writes over the ordinals in its import table.
// Left as they are, each ordinal is read as an address in the middle of the
// game's own memory: zero until something is loaded there, then anything. (The
// clock stood still, which hung the game on the first video without sound; and
// Direct3D kept its device pointer in memory that was not its own.)
#include "kernel_common.h"
#include "wos_mmio.h"

#include <cstdio>
#include <cstring>

using namespace wos_kernel;

namespace {

enum Ordinal : std::uint32_t {
  kExThreadObjectType = 0x1B,
  kKeDebugMonitorData = 0x59,
  kKeTimeStampBundle = 0xAD,
  kXboxHardwareInfo = 0x156,
  kXboxKrnlVersion = 0x158,
  kXexExecutableModuleHandle = 0x193,
  kExLoadedCommandLine = 0x1AE,
  kVdGlobalDevice = 0x1BE,
  kVdGpuClockInMHz = 0x1C0,
  kVdHSIOCalibrationLock = 0x1C1,
  kKeCertMonitorData = 0x266,
};

std::uint32_t g_time = 0;  // KeTimeStampBundle

// The variable's address, or 0. All start as zeros: no debug or certification
// monitor, no Direct3D device yet, no module to ask for header fields.
std::uint32_t make_variable(std::uint8_t* base, std::uint32_t ordinal) {
  switch (ordinal) {
    case kKeTimeStampBundle:  // interrupt time, system time (100 ns), milliseconds since start
      return g_time = guest_alloc(24, 16);
    case kVdGpuClockInMHz: {
      const std::uint32_t at = guest_alloc(4);
      wr32(base, at, 500);
      return at;
    }
    case kXboxKrnlVersion: {  // major, minor, build, revision
      const std::uint32_t at = guest_alloc(8);
      wr16(base, at, 2);
      wr16(base, at + 4, 17559);
      return at;
    }
    case kXboxHardwareInfo: {  // flags (0x20: there is a hard disk), processors
      const std::uint32_t at = guest_alloc(16);
      wr32(base, at, 0x20);
      wr8(base, at + 4, 6);
      return at;
    }
    case kVdHSIOCalibrationLock:
      return guest_alloc(28);  // a critical section
    case kExThreadObjectType:
      return guest_alloc(28);  // only its address is used
    case kExLoadedCommandLine:  // text, empty
    case kKeDebugMonitorData:
    case kKeCertMonitorData:
    case kXexExecutableModuleHandle:
    case kVdGlobalDevice:
      return guest_alloc(16);
  }
  return 0;
}

}  // namespace

// The import libraries (optional header 0x000103FF) are plain text in the file:
// sizes, the libraries' names, then for each library a 40-byte header and the
// address of every import. The image keeps a variable's ordinal at its address,
// little-endian after the loader's pass, with zero above it; so does the entry
// a function is called through, which nothing reads: calls go to its stub.
void wos_kernel_set_variables(const std::uint8_t* xex, std::size_t size, std::uint8_t* base) {
  auto be = [&](std::size_t at) { return at + 4 <= size ? rd32(xex, std::uint32_t(at)) : 0u; };
  std::size_t at = 0;
  for (std::uint32_t i = 0, n = be(0x14); i < n && i < 256; ++i)
    if (be(0x18 + 8 * i) == 0x000103FFu) at = be(0x1C + 8 * i);
  if (!at) return;
  const std::uint32_t text = be(at + 4), libraries = be(at + 8);
  const char* names = reinterpret_cast<const char*>(xex + at + 12);
  if (text > size || at + 12 + text > size) return;
  int kernel = -1;  // the kernel's place in the list of names
  for (std::uint32_t i = 0, p = 0; i < libraries && p < text; ++i) {
    const std::size_t length = strnlen(names + p, text - p);
    if (length == 12 && std::memcmp(names + p, "xboxkrnl.exe", 12) == 0) kernel = int(i);
    p = (p + std::uint32_t(length) + 1 + 3) & ~3u;
  }
  unsigned found = 0;
  std::size_t lib = at + 12 + text;
  for (std::uint32_t i = 0; i < libraries && lib + 40 <= size; ++i) {
    const std::uint32_t last = be(lib + 36), imports = last & 0xFFFFu;  // name, count
    if (int(last >> 16 & 0xFFu) == kernel)
      for (std::uint32_t k = 0; k < imports; ++k) {
        const std::uint32_t slot = be(lib + 40 + 4 * std::size_t(k));
        if (slot < PPC_IMAGE_BASE || slot >= PPC_IMAGE_BASE + PPC_IMAGE_SIZE) continue;
        if (const std::uint32_t v = make_variable(base, __builtin_bswap32(rd32(base, slot)))) {
          wr32(base, slot, v);
          ++found;
        }
      }
    lib += 40 + 4 * std::size_t(imports);
  }
  std::fprintf(stderr, "%u kernel variables\n", found);
}

// The game's GetTickCount, the only reader of the kernel's clock: the clock is
// brought up to date when it is read.
PPC_FUNC(sub_82B16E78) {
  const std::uint64_t now = wos_timebase();  // 50 MHz
  const std::uint32_t ms = std::uint32_t(now / 50000u);
  if (g_time) {
    wr64(base, g_time, now / 5u);
    wr32(base, g_time + 16, ms);
  }
  ctx.r3.u64 = ms;
}
