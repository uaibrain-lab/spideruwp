// SPDX-License-Identifier: MIT
// Null GPU for the boot probe: enough of the Xenos command processor and
// video imports for the game's renderer to keep running without drawing.
//
// - CP_RB_WPTR (0x7FC80714) writes are caught through PPC_MM_STORE_U32
//   (wos_mmio.h) and wake a GPU thread. It walks the PM4 packets between the
//   read and write pointers (pm4.h): register writes go to a register file,
//   memory writes and event fences are executed (the game waits on those),
//   waits are polled, indirect buffers are followed, draws are counted and
//   skipped. The read pointer is written back where the game asked.
// - VdSetGraphicsInterruptCallback: a host thread calls the game's callback
//   at 60 Hz with source 0 (vertical blank).
// - Video mode imports report 1280x720, 60 Hz, widescreen, HD.
// Written from public descriptions of the Xbox 360 GPU interface; no
// Microsoft or game code.
#include "wos_sleep.h"
#include "wos_waits.h"
#include "kernel_common.h"
#include "wos_mmio.h"

#include <atomic>
#include <chrono>
#include <map>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <thread>

using namespace wos_kernel;

namespace {

constexpr std::uint32_t kGpuRegBase = 0x7FC80000u, kGpuRegEnd = 0x7FD00000u;
constexpr std::uint32_t kCpRbWptr = kGpuRegBase + 0x1C5u * 4u;
// Display controller vertical-blank status (register 0x1951). The vblank
// handler only retires pending swaps, and so frees the GPU's wait on them,
// when bit 0 is set; the game reads it with a plain load.
constexpr std::uint32_t kD1ModeVblankStatus = kGpuRegBase + 0x1951u * 4u;
// The probe maps guest memory flat: MmGetPhysicalAddress is the identity, so a
// "physical" address handed to the GPU is also the address the CPU uses.
// Addresses below 512 MiB that the game derived itself are reached through
// the 0xA0000000 alias where the probe's physical allocations live.
constexpr std::uint32_t kPhysicalAlias = 0xA0000000u;

std::mutex g_gpu;
std::uint32_t g_ring_phys = 0, g_ring_bytes = 0;
std::uint32_t g_rptr_writeback = 0;  // physical
std::atomic<std::uint64_t> g_wptr_writes{0};
std::atomic<std::uint32_t> g_last_wptr{0};
std::atomic<std::uint64_t> g_vblanks{0};
std::atomic<std::uint32_t> g_callback{0}, g_callback_ctx{0};
std::atomic<bool> g_vsync_started{false};
std::uint8_t* g_base = nullptr;

std::uint32_t virt_of_phys(std::uint32_t p) { return p < 0x20000000u ? (kPhysicalAlias | p) : p; }

void vsync_thread() {
  PPCContext ctx{};
  ctx.fpscr.loadFromHost();
  const std::uint32_t stack = guest_alloc(0x40000u, 0x1000u);
  const std::uint32_t pcr = guest_alloc(0x1000u, 0x1000u);
  wos_kernel_init_pcr(pcr, "vsync");
  auto next = std::chrono::steady_clock::now();
  // WOS_VBLANK_HZ changes the vertical blank rate (60 by default), to test pacing.
  const char* hz_env = std::getenv("WOS_VBLANK_HZ");
  const double hz = hz_env && std::atof(hz_env) > 0 ? std::atof(hz_env) : 60.0;
  const auto period = std::chrono::microseconds(static_cast<long long>(1e6 / hz));
  for (;;) {
    next += period;
    wos_sleep_until(next);
    const std::uint32_t cb = g_callback.load();
    if (!cb) continue;
    PPCFunc* fn = PPC_LOOKUP_FUNC(g_base, cb);
    if (!fn) continue;
    ctx.r1.u64 = stack + 0x40000u - 0x100;
    ctx.r13.u64 = pcr;
    wr32(g_base, kD1ModeVblankStatus, rd32(g_base, kD1ModeVblankStatus) | 1u);
    wos_pm4_write_reg(0x1951u, rd32(g_base, kD1ModeVblankStatus));
    wr8(g_base, pcr + 0x10C, 0);  // vblank interrupts are taken on CPU 0
    ctx.r3.u64 = 0;  // interrupt source: vertical blank
    ctx.r4.u64 = g_callback_ctx.load();
    wos_kernel_interrupt_enter(0);
    fn(ctx, g_base);
    wos_kernel_interrupt_leave(0);
    wos_pm4_look_again();
    g_vblanks.fetch_add(1);
  }
}

}  // namespace

// GPU registers seen by the CPU through MMIO share one register file with
// the command processor, so a value the CP wrote (a scratch fence, an
// interrupt status) reads back the same, and a CPU write reaches the CP.
namespace {
std::mutex g_mmio_m;
std::map<std::uint32_t, std::uint64_t> g_mmio_loads, g_mmio_stores;  // register -> count
}  // namespace

std::uint32_t wos_mmio_load32(std::uint8_t* base, std::uint32_t address) {
  if (address < kGpuRegBase || address >= kGpuRegEnd) return rd32(base, address);
  const std::uint32_t reg = (address - kGpuRegBase) / 4u;
  {
    std::lock_guard<std::mutex> lock(g_mmio_m);
    ++g_mmio_loads[reg];
  }
  return wos_pm4_read_reg(reg);
}

void wos_mmio_store32(std::uint8_t* base, std::uint32_t address, std::uint32_t value) {
  wr32(base, address, value);
  if (address < kGpuRegBase || address >= kGpuRegEnd) return;
  const std::uint32_t reg = (address - kGpuRegBase) / 4u;
  {
    std::lock_guard<std::mutex> lock(g_mmio_m);
    ++g_mmio_stores[reg];
  }
  if (address != kCpRbWptr) {
    wos_pm4_write_reg(reg, value);
    wos_pm4_look_again();
  }
  if (address == kCpRbWptr) {
    g_wptr_writes.fetch_add(1);
    g_last_wptr = value;
    wos_pm4_kick(value);
  }
}

void wos_gpu_report() {
  std::fprintf(stderr,
               "gpu: ring 0x%08X (%u bytes), rptr writeback 0x%08X, wptr writes %llu, "
               "vblank callbacks %llu (callback 0x%08X)\n",
               g_ring_phys, g_ring_bytes, g_rptr_writeback,
               static_cast<unsigned long long>(g_wptr_writes.load()),
               static_cast<unsigned long long>(g_vblanks.load()), g_callback.load());
  std::fprintf(stderr, "gpu: last wptr %u\n", g_last_wptr.load());
  {
    std::lock_guard<std::mutex> lock(g_mmio_m);
    std::fprintf(stderr, "gpu: mmio register loads:");
    for (const auto& [reg, n] : g_mmio_loads) std::fprintf(stderr, " 0x%04X x%llu", reg, (unsigned long long)n);
    std::fprintf(stderr, "\ngpu: mmio register stores:");
    for (const auto& [reg, n] : g_mmio_stores) std::fprintf(stderr, " 0x%04X x%llu", reg, (unsigned long long)n);
    std::fprintf(stderr, "\n");
  }
  wos_pm4_report();
}

void wos_gpu_set_base(std::uint8_t* base) {
  g_base = base;
  wos_pm4_set_base(base);
}

std::uint32_t wos_gpu_virt(std::uint32_t gpu_address) { return virt_of_phys(gpu_address); }
void wos_gpu_ring(std::uint32_t* base_virt, std::uint32_t* size_bytes, std::uint32_t* rptr_wb) {
  std::lock_guard<std::mutex> lock(g_gpu);
  *base_virt = g_ring_phys ? virt_of_phys(g_ring_phys) : 0;
  *size_bytes = g_ring_bytes;
  *rptr_wb = g_rptr_writeback ? virt_of_phys(g_rptr_writeback) : 0;
}
// The graphics interrupt handler runs once per CPU in the packet's mask and
// clears that CPU's bit (PCR+0x10C, the current processor number) in the
// pending mask the GPU waits on, so it must see the right CPU number.
void wos_gpu_interrupt(std::uint32_t source, std::uint32_t cpu) {
  const std::uint32_t cb = g_callback.load();
  if (!cb || !g_base) return;
  PPCFunc* fn = PPC_LOOKUP_FUNC(g_base, cb);
  if (!fn) return;
  thread_local PPCContext ctx{};
  thread_local std::uint32_t stack = 0, pcr = 0;
  if (!stack) {
    ctx.fpscr.loadFromHost();
    stack = guest_alloc(0x40000u, 0x1000u);
    pcr = guest_alloc(0x1000u, 0x1000u);
    wos_kernel_init_pcr(pcr, "gpu");
  }
  ctx.r1.u64 = stack + 0x40000u - 0x100;
  ctx.r13.u64 = pcr;
  wr8(g_base, pcr + 0x10C, static_cast<std::uint8_t>(cpu));
  ctx.r3.u64 = source;
  ctx.r4.u64 = g_callback_ctx.load();
  wos_kernel_interrupt_enter(cpu);
  fn(ctx, g_base);
  wos_kernel_interrupt_leave(cpu);
}

// u32 MmGetPhysicalAddress(void* address)
WOS_IMPORT(MmGetPhysicalAddress) {
  (void)base;
  // Identity: the heap the game allocates from (0x40000000+) would lose its
  // high bits if masked, and the GPU writes would land somewhere else.
  ctx.r3.u64 = ctx.r3.u32;
}

// void VdInitializeRingBuffer(u32 physical_address, u32 log2_size_in_qwords)
WOS_IMPORT(VdInitializeRingBuffer) {
  wos_kernel_trace("VdInitializeRingBuffer");
  (void)base;
  std::lock_guard<std::mutex> lock(g_gpu);
  g_ring_phys = ctx.r3.u32;  // identity-mapped guest address
  g_ring_bytes = ctx.r4.u32 < 26 ? (8u << ctx.r4.u32) : 0;
}

// void VdEnableRingBufferRPtrWriteBack(u32 physical_address, u32 log2_block)
WOS_IMPORT(VdEnableRingBufferRPtrWriteBack) {
  wos_kernel_trace("VdEnableRingBufferRPtrWriteBack");
  std::lock_guard<std::mutex> lock(g_gpu);
  g_rptr_writeback = ctx.r3.u32;
  wr32(base, virt_of_phys(g_rptr_writeback), 0);
}

// void VdSetGraphicsInterruptCallback(callback, context)
WOS_IMPORT(VdSetGraphicsInterruptCallback) {
  wos_kernel_trace("VdSetGraphicsInterruptCallback");
  (void)base;
  g_callback = ctx.r3.u32;
  g_callback_ctx = ctx.r4.u32;
  bool expected = false;
  if (ctx.r3.u32 && g_vsync_started.compare_exchange_strong(expected, true))
    std::thread(vsync_thread).detach();
}

namespace {
// X_VIDEO_MODE: width, height, interlaced, widescreen, hi_def, refresh (float),
// video standard, then three fields left as the console usually reports.
void write_video_mode(std::uint8_t* base, std::uint32_t p) {
  const float hz = 60.0f;
  std::uint32_t hz_bits;
  std::memcpy(&hz_bits, &hz, 4);
  const std::uint32_t fields[] = {1280, 720, 0, 1, 1, hz_bits, 1, 0x4A, 0x01};
  for (std::uint32_t i = 0; i < 9; ++i) wr32(base, p + 4 * i, fields[i]);
}
}  // namespace

WOS_IMPORT(XGetVideoMode) { write_video_mode(base, ctx.r3.u32); }
WOS_IMPORT(VdQueryVideoMode) { write_video_mode(base, ctx.r3.u32); }
WOS_IMPORT(VdQueryVideoFlags) {
  (void)base;
  ctx.r3.u64 = 0x3;  // widescreen | 1280 wide
}
// void VdGetCurrentDisplayGamma(u32* type, float* power)
WOS_IMPORT(VdGetCurrentDisplayGamma) {
  const float power = 2.22222233f;
  std::uint32_t bits;
  std::memcpy(&bits, &power, 4);
  wr32(base, ctx.r3.u32, 2);
  wr32(base, ctx.r4.u32, bits);
}
WOS_IMPORT(VdInitializeEngines) {
  (void)base;
  ctx.r3.u64 = 1;
}
WOS_IMPORT(VdSetSystemCommandBufferGpuIdentifierAddress) { (void)base; (void)ctx; }
WOS_IMPORT(VdCallGraphicsNotificationRoutines) {
  (void)base;
  ctx.r3.u64 = 0;
}
WOS_IMPORT(VdRetrainEDRAMWorker) {
  (void)base;
  ctx.r3.u64 = 0;
}
WOS_IMPORT(VdRetrainEDRAM) {
  (void)base;
  ctx.r3.u64 = 0;
}

// ---- Display and swap --------------------------------------------------
// The calls below are what the game makes when it presents its first frame.
// Layouts follow the public Xbox 360 SDK headers as documented by emulators;
// only the fields the game reads back are filled.

// void VdGetSystemCommandBuffer(u32* buffer, u32* value)
WOS_IMPORT(VdGetSystemCommandBuffer) {
  if (ctx.r3.u32) wr32(base, ctx.r3.u32, 0);
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, 0);
}

// void VdGetCurrentDisplayInformation(X_DISPLAY_INFO* info): 0x58 bytes.
WOS_IMPORT(VdGetCurrentDisplayInformation) {
  const std::uint32_t info = ctx.r3.u32;
  if (!info) return;
  std::memset(base + info, 0, 0x58);
  wr16(base, info + 0x00, 1280);  // front buffer width
  wr16(base, info + 0x02, 720);   // front buffer height
  wr16(base, info + 0x48, 1280);  // display width
  wr16(base, info + 0x4A, 720);   // display height
  const float hz = 60.0f;
  std::uint32_t bits;
  std::memcpy(&bits, &hz, 4);
  wr32(base, info + 0x4C, bits);  // refresh rate
  wr16(base, info + 0x56, 1280);  // actual display width
}

WOS_IMPORT(VdSetDisplayMode) {
  (void)base;
  ctx.r3.u64 = 0;
}
WOS_IMPORT(VdPersistDisplay) {
  (void)base;
  ctx.r3.u64 = 0;
}

// VdInitializeScalerCommandBuffer(9 scaler args, u32* dest, u32 count): the
// game copies the result into its command stream, so give it PM4 type-2
// fillers. Arguments past r10 sit at r1+0x54 + 8*(n-8).
WOS_IMPORT(VdInitializeScalerCommandBuffer) {
  const std::uint32_t dest = rd32(base, ctx.r1.u32 + 0x5C);   // 10th argument
  const std::uint32_t count = rd32(base, ctx.r1.u32 + 0x64);  // 11th argument
  if (dest && count && count < 0x1000)
    for (std::uint32_t i = 0; i < count; ++i) wr32(base, dest + i * 4, 0x80000000u);
  ctx.r3.u64 = (dest && count < 0x1000) ? count : 0;
}

// void VdSwap(u32* buffer, ...): the game reserves 64 dwords in its ring for
// the swap; the kernel writes a PM4_XE_SWAP packet there, which the GPU
// thread counts as a presented frame.
WOS_IMPORT(VdSwap) {
  const std::uint32_t buffer = ctx.r3.u32;
  if (buffer) {
    wr32(base, buffer, 0xC0000000u | (62u << 16) | (0x64u << 8));
    wr32(base, buffer + 4, 0x53574150u);  // 'SWAP'
    const std::uint32_t front = ctx.r7.u32 ? rd32(base, ctx.r7.u32) : 0;
    wr32(base, buffer + 8, front);
    for (std::uint32_t i = 3; i < 64; ++i) wr32(base, buffer + i * 4, 0);
  }
  ctx.r3.u64 = 0;
}
