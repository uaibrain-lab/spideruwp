// SPDX-License-Identifier: MIT
// Force-included before the generated code (see CMakeLists.txt) so that the
// stores and loads XenonRecomp marks as MMIO go through the probe's GPU
// register model instead of plain guest memory.
#pragma once
#include <cstdint>
#include <x86intrin.h>

// mftb: the console's time base runs at 50 MHz (what KeQueryPerformanceFrequency
// reports), and the game measures vblank phases and timeouts with it. The
// recompiled code reads the host TSC, which runs dozens of times faster; give it
// a 50 MHz counter instead.
std::uint64_t wos_timebase();
#define __rdtsc() wos_timebase()

std::uint32_t wos_mmio_load32(std::uint8_t* base, std::uint32_t address);
void wos_mmio_store32(std::uint8_t* base, std::uint32_t address, std::uint32_t value);

#define PPC_MM_LOAD_U32(x) wos_mmio_load32(base, static_cast<std::uint32_t>(x))
#define PPC_MM_STORE_U32(x, y) \
  wos_mmio_store32(base, static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y))

// An indirect call (bctrl, function pointers, vtables) to a guest address that
// has no recompiled function would call a null host pointer. Name the target
// and the caller instead.
[[noreturn]] void wos_indirect_miss(std::uint32_t target, const void* ppc_context, std::uint8_t* base);
#define PPC_CALL_INDIRECT_FUNC(x)                                        \
  do {                                                                   \
    const std::uint32_t wos_target_ = static_cast<std::uint32_t>(x);     \
    if (wos_target_ < PPC_CODE_BASE ||                                   \
        wos_target_ >= PPC_CODE_BASE + PPC_CODE_SIZE)                    \
      wos_indirect_miss(wos_target_, &ctx, base);                        \
    auto* wos_func_ = PPC_LOOKUP_FUNC(base, wos_target_);                \
    if (!wos_func_) wos_indirect_miss(wos_target_, &ctx, base);          \
    wos_func_(ctx, base);                                                \
  } while (0)

// lwarx/ldarx and stwcx./stdcx. (rewritten by scripts/recompile_pipeline.py,
// strict_reservations): a conditional store succeeds only if no other
// conditional store hit the same doubleword since this thread's reserving
// load, as on PowerPC, and not merely when the value compares equal (ABA).
std::uint32_t wos_lwarx32(std::uint8_t* base, std::uint32_t ea);
std::uint64_t wos_lwarx64(std::uint8_t* base, std::uint32_t ea);
bool wos_stwcx32(std::uint8_t* base, std::uint32_t ea, std::int32_t expected, std::uint32_t value);
bool wos_stwcx64(std::uint8_t* base, std::uint32_t ea, std::int64_t expected, std::uint64_t value);
#define WOS_LWARX32(b, ea) wos_lwarx32((b), (ea))
#define WOS_LWARX64(b, ea) wos_lwarx64((b), (ea))
#define WOS_STWCX32(b, ea, expected, value) wos_stwcx32((b), (ea), (expected), static_cast<std::uint32_t>(value))
#define WOS_STWCX64(b, ea, expected, value) wos_stwcx64((b), (ea), (expected), static_cast<std::uint64_t>(value))
