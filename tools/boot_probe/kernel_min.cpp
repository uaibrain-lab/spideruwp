// SPDX-License-Identifier: MIT
// Minimal, clean-room implementations of the first Xbox 360 kernel imports the
// game reaches in wos_boot_probe (single thread, Linux host). Written from
// public calling conventions; no Microsoft or game code. Every function here
// is named WOS_IMPORT(Name) so gen_import_stubs.py skips its logging stub.
// This is a diagnostic kernel for boot research, not a runtime for the port.
#include "ppc_recomp_shared.h"
#include "wos_import_log.h"

#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#define WOS_IMPORT(name) PPC_FUNC(__imp__##name)

namespace {

std::uint32_t rd32(std::uint8_t* base, std::uint32_t a) {
  std::uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
void wr16(std::uint8_t* base, std::uint32_t a, std::uint16_t v) {
  v = __builtin_bswap16(v);
  std::memcpy(base + a, &v, 2);
}
void wr32(std::uint8_t* base, std::uint32_t a, std::uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
}
void wr64(std::uint8_t* base, std::uint32_t a, std::uint64_t v) {
  v = __builtin_bswap64(v);
  std::memcpy(base + a, &v, 8);
}

// Bump allocator for guest virtual memory, below the probe's stack.
constexpr std::uint32_t kHeapBase = 0x40000000u, kHeapEnd = 0x6F000000u;
std::uint32_t g_heap = kHeapBase;

constexpr std::uint32_t kStatusSuccess = 0, kStatusNoMemory = 0xC0000017u;
std::uint32_t g_tls[64];
unsigned g_tls_next = 0;

}  // namespace

// NTSTATUS NtAllocateVirtualMemory(void** base, size_t* size, u32 type, u32 protect, ...)
WOS_IMPORT(NtAllocateVirtualMemory) {
  wos_kernel_trace("NtAllocateVirtualMemory");
  const std::uint32_t pbase = ctx.r3.u32, psize = ctx.r4.u32;
  const std::uint32_t want = rd32(base, pbase);
  std::uint32_t size = (rd32(base, psize) + 0xFFFFu) & ~0xFFFFu;
  if (want != 0) {  // fixed address: memory is already mapped and zeroed
    ctx.r3.u64 = kStatusSuccess;
    return;
  }
  if (size == 0 || size > kHeapEnd - g_heap) {
    ctx.r3.u64 = kStatusNoMemory;
    return;
  }
  wr32(base, pbase, g_heap);
  wr32(base, psize, size);
  g_heap += size;
  ctx.r3.u64 = kStatusSuccess;
}

WOS_IMPORT(NtFreeVirtualMemory) {
  wos_kernel_trace("NtFreeVirtualMemory");
  ctx.r3.u64 = kStatusSuccess;  // bump allocator: never reused
}

// u32 KeGetCurrentProcessType(void): 1 = title process.
WOS_IMPORT(KeGetCurrentProcessType) {
  wos_kernel_trace("KeGetCurrentProcessType");
  ctx.r3.u64 = 1;
}

// Single-threaded probe: critical sections are no-ops.
WOS_IMPORT(RtlInitializeCriticalSection) { (void)base; ctx.r3.u64 = 0; }
WOS_IMPORT(RtlInitializeCriticalSectionAndSpinCount) { (void)base; ctx.r3.u64 = 0; }
WOS_IMPORT(RtlEnterCriticalSection) { (void)base; (void)ctx; }
WOS_IMPORT(RtlLeaveCriticalSection) { (void)base; (void)ctx; }

// void RtlInitAnsiString(ANSI_STRING* dst, const char* src)
WOS_IMPORT(RtlInitAnsiString) {
  const std::uint32_t dst = ctx.r3.u32, src = ctx.r4.u32;
  const std::size_t len = src ? std::strlen(reinterpret_cast<char*>(base + src)) : 0;
  wr16(base, dst, static_cast<std::uint16_t>(len));
  wr16(base, dst + 2, static_cast<std::uint16_t>(src ? len + 1 : 0));
  wr32(base, dst + 4, src);
}

// u32 KeTlsAlloc(void); BOOL KeTlsSetValue(u32, u32); u32 KeTlsGetValue(u32)
WOS_IMPORT(KeTlsAlloc) {
  wos_kernel_trace("KeTlsAlloc");
  (void)base;
  ctx.r3.u64 = g_tls_next < 64 ? g_tls_next++ : 0xFFFFFFFFu;
}
WOS_IMPORT(KeTlsSetValue) {
  (void)base;
  const auto i = ctx.r3.u32;
  if (i < 64) g_tls[i] = ctx.r4.u32;
  ctx.r3.u64 = i < 64;
}
WOS_IMPORT(KeTlsGetValue) {
  (void)base;
  const auto i = ctx.r3.u32;
  ctx.r3.u64 = i < 64 ? g_tls[i] : 0;
}

// void KeQuerySystemTime(LARGE_INTEGER*): 100 ns ticks since 1601-01-01.
WOS_IMPORT(KeQuerySystemTime) {
  const auto now = std::chrono::system_clock::now().time_since_epoch();
  const auto ticks = std::chrono::duration_cast<std::chrono::nanoseconds>(now).count() / 100;
  wr64(base, ctx.r3.u32, static_cast<std::uint64_t>(ticks) + 116444736000000000ull);
}

// BOOL XexCheckExecutablePrivilege(u32 privilege): no privileges granted.
WOS_IMPORT(XexCheckExecutablePrivilege) { (void)base; ctx.r3.u64 = 0; }

// Fatal paths: stop the probe and say where the game gave up.
WOS_IMPORT(KeBugCheck) {
  (void)base;
  wos_kernel_fatal("KeBugCheck", ctx.r3.u32, ctx.lr);
}
WOS_IMPORT(KeBugCheckEx) {
  (void)base;
  wos_kernel_fatal("KeBugCheckEx", ctx.r3.u32, ctx.lr);
}
WOS_IMPORT(HalReturnToFirmware) {
  (void)base;
  wos_kernel_fatal("HalReturnToFirmware", ctx.r3.u32, ctx.lr);
}

namespace {
// Physical allocations live in their own bump region (the console maps
// physical memory high; exact placement does not matter to the probe).
constexpr std::uint32_t kPhysBase = 0xA0000000u, kPhysEnd = 0xBF000000u;
std::uint32_t g_phys = kPhysBase;
}  // namespace

// void* MmAllocatePhysicalMemoryEx(u32 flags, u32 size, u32 protect,
//                                  u32 min_addr, u32 max_addr, u32 alignment)
WOS_IMPORT(MmAllocatePhysicalMemoryEx) {
  wos_kernel_trace("MmAllocatePhysicalMemoryEx");
  (void)base;
  const std::uint32_t size = (ctx.r4.u32 + 0xFFFu) & ~0xFFFu;
  std::uint32_t align = ctx.r8.u32 ? ctx.r8.u32 : 0x1000u;
  if (align & (align - 1)) align = 0x1000u;
  const std::uint32_t at = (g_phys + align - 1) & ~(align - 1);
  if (size == 0 || at < g_phys || size > kPhysEnd - at) {
    ctx.r3.u64 = 0;
    return;
  }
  g_phys = at + size;
  ctx.r3.u64 = at;
}

// NTSTATUS MmQueryStatistics(MM_STATISTICS*): u32 Length, then page counts.
// Values describe a 512 MiB console with most memory free for the title.
WOS_IMPORT(MmQueryStatistics) {
  wos_kernel_trace("MmQueryStatistics");
  const std::uint32_t p = ctx.r3.u32;
  const std::uint32_t fields[] = {
      131072,      // TotalPhysicalPages
      8192,        // KernelPages
      98304,       // TitleAvailablePages
      0x20000000u, // TitleTotalVirtualMemoryBytes
      0x01000000u, // TitleReservedVirtualMemoryBytes
      16384,       // TitlePhysicalPages
      1024,        // TitlePoolPages
      256,         // TitleStackPages
      4096,        // TitleImagePages
      2048,        // TitleHeapPages
      2048,        // TitleVirtualPages
      256,         // TitlePageTablePages
      1024,        // TitleCachePages
      16384,       // SystemAvailablePages
      4096,        // SystemTotalVirtualMemoryBytes / pages (approximate)
  };
  for (std::size_t i = 0; i < sizeof fields / sizeof fields[0]; ++i)
    wr32(base, p + 4 + 4 * static_cast<std::uint32_t>(i), fields[i]);
  ctx.r3.u64 = kStatusSuccess;
}
