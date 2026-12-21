// SPDX-License-Identifier: MIT
// GPU thread for the boot probe: runs the PM4 interpreter (pm4.h) over the
// game's ring buffer whenever CP_RB_WPTR is written, then writes the read
// pointer back where the game asked (VdEnableRingBufferRPtrWriteBack).
#include "kernel_common.h"
#include "pm4.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdio>
#include <mutex>
#include <thread>

using namespace wos_kernel;

namespace {
std::mutex g_m;
std::condition_variable g_cv;
std::uint32_t g_wptr = 0;
bool g_pending = false;
bool g_started = false;
std::uint8_t* g_base = nullptr;
wos_pm4::Machine g_cp;
std::uint32_t g_rptr = 0;

void gpu_thread() {
  g_cp.read_be32 = [](std::uint32_t a) { return rd32(g_base, a); };
  g_cp.load_raw32 = [](std::uint32_t a) {
    std::uint32_t v;
    std::memcpy(&v, g_base + a, 4);
    return v;
  };
  g_cp.store_raw32 = [](std::uint32_t a, std::uint32_t v) { std::memcpy(g_base + a, &v, 4); };
  g_cp.translate = [](std::uint32_t a) { return wos_gpu_virt(a); };
  g_cp.interrupt = [](std::uint32_t source, std::uint32_t cpu) { wos_gpu_interrupt(source, cpu); };
  g_cp.yield_wait = [] {
    // A wait on memory the CPU has not written yet: give it up to ~2 s.
    thread_local unsigned spins = 0;
    std::this_thread::sleep_for(std::chrono::microseconds(100));
    if (++spins < 20000) return true;
    spins = 0;
    return false;
  };
  for (;;) {
    std::uint32_t wptr;
    {
      std::unique_lock<std::mutex> lock(g_m);
      g_cv.wait(lock, [] { return g_pending; });
      g_pending = false;
      wptr = g_wptr;
    }
    std::uint32_t ring, bytes, writeback;
    wos_gpu_ring(&ring, &bytes, &writeback);
    if (!ring || !bytes) continue;
    g_rptr = g_cp.execute_ring(ring, bytes / 4, g_rptr, wptr);
    if (writeback) wr32(g_base, writeback, g_rptr);
  }
}
}  // namespace

void wos_pm4_kick(unsigned wptr) {
  std::lock_guard<std::mutex> lock(g_m);
  if (!g_started) {
    g_started = true;
    std::thread(gpu_thread).detach();
  }
  g_wptr = wptr;
  g_pending = true;
  g_cv.notify_one();
}

void wos_pm4_set_base(unsigned char* base) { g_base = base; }

// CPU-side register access through MMIO. Writes take the CP's side effects
// (scratch mirror); the register file is shared with the GPU thread.
unsigned wos_pm4_read_reg(unsigned reg) { return g_cp.regs[reg & 0xFFFFu]; }
void wos_pm4_write_reg(unsigned reg, unsigned value) { g_cp.write_reg(reg, value); }

void wos_pm4_report() {
  const auto& s = g_cp.stats;
  std::fprintf(stderr,
               "pm4: packets %llu, reg writes %llu, mem writes %llu, fences %llu, waits %llu "
               "(timeouts %llu), draws %llu, swaps %llu, interrupts %llu, indirect %llu, "
               "unknown %llu, malformed %llu, rptr %u\n",
               (unsigned long long)s.packets, (unsigned long long)s.type0,
               (unsigned long long)s.mem_writes, (unsigned long long)s.fences,
               (unsigned long long)s.waits, (unsigned long long)s.wait_timeouts,
               (unsigned long long)s.draws, (unsigned long long)s.swaps,
               (unsigned long long)s.interrupts, (unsigned long long)s.indirect,
               (unsigned long long)s.unknown, (unsigned long long)s.bad, g_rptr);
  std::fprintf(stderr, "pm4: scratch writebacks %llu (umsk 0x%02X, addr 0x%08X, reg0..3 %u %u %u %u), unknown opcodes:",
               (unsigned long long)s.scratch_writebacks, g_cp.regs[wos_pm4::kScratchUmsk],
               g_cp.regs[wos_pm4::kScratchAddr], g_cp.regs[wos_pm4::kScratchReg0],
               g_cp.regs[wos_pm4::kScratchReg0 + 1], g_cp.regs[wos_pm4::kScratchReg0 + 2],
               g_cp.regs[wos_pm4::kScratchReg0 + 3]);
  for (std::size_t op = 0; op < s.unknown_ops.size(); ++op)
    if (s.unknown_ops[op]) std::fprintf(stderr, " 0x%02zX x%llu", op, (unsigned long long)s.unknown_ops[op]);
  std::fprintf(stderr, "\n");
  if (s.wait_timeouts)
    std::fprintf(stderr,
                 "pm4: last wait timeout: %s 0x%08X & 0x%08X func %u ref 0x%08X, saw 0x%08X\n",
                 (s.timeout_info & 0x10u) ? "memory" : "register", s.timeout_poll,
                 s.timeout_mask, s.timeout_info & 7u, s.timeout_ref, s.timeout_value);
}
