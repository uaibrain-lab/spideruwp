// SPDX-License-Identifier: MIT
// Minimal Xenos (Xbox 360 GPU) PM4 command interpreter, host only and
// game-agnostic. It executes what a game waits on (register writes, memory
// writes, event fences, conditional writes, waits, interrupts, indirect
// buffers) and counts and skips everything else, so a renderer can make
// progress without a real GPU. Written from public PM4 packet descriptions
// (AMD R6xx-family command processor docs, as used by Xenos); no Microsoft or
// game code.
//
// Memory is reached through callbacks so it can be unit tested on plain
// buffers. GPU addresses carry an endian mode in their low two bits.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <vector>
#ifdef __AVX2__
#include <immintrin.h>
#endif

namespace wos_pm4 {

enum Opcode : std::uint32_t {
  kNop = 0x10, kRegRmw = 0x21, kDrawIndx = 0x22, kSetConstant = 0x2D,
  kDrawIndx2 = 0x36, kIndirectBufferPfd = 0x37, kWaitRegMem = 0x3C,
  kMemWrite = 0x3D, kIndirectBuffer = 0x3F, kCondWrite = 0x45, kEventWrite = 0x46,
  kMeInit = 0x48, kInterrupt = 0x54, kEventWriteShd = 0x58, kEventWriteCfl = 0x59, kEventWriteExt = 0x5A,
  kEventWriteZpd = 0x5B, kXeSwap = 0x64,
  // Constant and state loads.
  kImLoad = 0x27, kImLoadImmediate = 0x2B, kLoadAluConstant = 0x2F,
  kInvalidateState = 0x3B, kSetConstant2 = 0x55, kSetShaderConstants = 0x56,
  kSetBinMaskLo = 0x60, kSetBinMaskHi = 0x61, kSetBinSelectLo = 0x62, kSetBinSelectHi = 0x63,
};

// Register file offsets of the constant banks that SET_CONSTANT and
// LOAD_ALU_CONSTANT address by type.
inline std::uint32_t constant_base(std::uint32_t type) {
  switch (type) {
    case 0: return 0x4000;  // ALU (float4) constants
    case 1: return 0x4800;  // fetch constants (textures, vertex buffers)
    case 2: return 0x4900;  // bool constants
    case 3: return 0x4908;  // loop constants
    case 4: return 0x2000;  // context registers
    default: return 0;
  }
}
constexpr std::uint32_t kFetchConstantBase = 0x4800;  // 32 fetch slots x 6 dwords

// Endian modes in the low two bits of a GPU address.
inline std::uint32_t gpu_swap(std::uint32_t v, std::uint32_t mode) {
  switch (mode & 3u) {
    case 1: return ((v & 0x00FF00FFu) << 8) | ((v >> 8) & 0x00FF00FFu);  // 8in16
    case 2:                                                                 // 8in32
      return (v << 24) | ((v & 0xFF00u) << 8) | ((v >> 8) & 0xFF00u) | (v >> 24);
    case 3: return (v << 16) | (v >> 16);                                   // 16in32
    default: return v;
  }
}

// Command processor registers with side effects.
enum Register : std::uint32_t {
  kScratchUmsk = 0x01DC,  // bit i: SCRATCH_REG<i> writes are mirrored to memory
  kScratchAddr = 0x01DD,  // GPU address of the mirror (8 dwords)
  kScratchReg0 = 0x0578,  // SCRATCH_REG0..7: D3D's fence counters
};

constexpr int kMaxIbDepth = 64;

struct Stats {
  std::uint64_t packets = 0, type0 = 0, mem_writes = 0, fences = 0, waits = 0,
                wait_timeouts = 0, draws = 0, swaps = 0, interrupts = 0,
                indirect = 0, unknown = 0, bad = 0, scratch_writebacks = 0,
                constant_loads = 0, shader_loads = 0, predicated_skips = 0, extents = 0, ib_too_deep = 0, max_ib_depth = 0, partial_waits = 0;
  std::array<std::uint64_t, 128> unknown_ops{};  // type-3 opcodes counted as unknown
  std::array<std::uint64_t, 128> predicated_ops{};  // type-3 opcodes skipped by predication
  // The last wait that gave up: what it polled and what it wanted.
  std::uint32_t timeout_info = 0, timeout_poll = 0, timeout_ref = 0, timeout_mask = 0,
                timeout_value = 0;
  // The wait in progress, if any (for a watchdog on another thread).
  volatile std::uint32_t waiting = 0, wait_poll = 0, wait_ref = 0, wait_value = 0;
};

class Machine {
 public:
  // read_be32: dword of a command buffer at a CPU-visible guest address.
  // load_raw32 / store_raw32: raw 32-bit memory access (host byte order of the
  // bytes in guest memory) at a GPU address with the endian bits cleared.
  std::function<std::uint32_t(std::uint32_t)> read_be32;
  std::function<std::uint32_t(std::uint32_t)> load_raw32;
  std::function<void(std::uint32_t, std::uint32_t)> store_raw32;
  std::function<void(std::uint32_t, std::uint32_t)> interrupt;  // source, cpu
  std::function<void(std::uint32_t, std::uint32_t, int)> on_ib;     // address, dwords, depth (debugging)
  std::function<void(std::uint32_t, std::uint32_t, int)> on_fence;  // address, value, depth (debugging)
  std::uint32_t ib_stack[8] = {};  // the indirect buffer running at each depth (debugging)
  std::uint32_t ib_size[8] = {};
  std::function<void(std::uint64_t, std::uint64_t, std::uint32_t, int)> on_pred_irq;  // debugging
  std::function<void(std::uint32_t, std::uint32_t, std::uint32_t)> on_gpu_write;  // gpu address, guest address, bytes (debugging)
  std::function<bool()> yield_wait;               // false = give up waiting
  std::function<std::uint32_t(std::uint32_t)> translate;  // GPU -> CPU address
  std::function<void()> on_draw;                             // after a draw's state is set
  std::function<void(std::uint32_t)> on_shader_load;          // 0 vertex, 1 pixel (after IM_LOAD*)
  std::function<void(std::uint32_t, std::uint32_t, std::uint32_t)> on_bins;  // SET_BIN_* op, value, header
  std::function<void(std::uint32_t, std::uint32_t, int)> on_packet;           // type-3 op, header, IB depth (tracing)
  std::function<void(std::uint32_t)> on_swap;                // front buffer GPU address

  std::array<std::uint32_t, 0x10000> regs{};
  // Registers written since take_dirty() (only while track_dirty is set): the
  // frame recorder diffs these instead of the whole register file per draw.
  // The list belongs to the command processor's thread; CPU threads, which
  // write a few registers too (MMIO), leave theirs in outside_ (a lock per
  // register written took a third of the thread's time).
  bool track_dirty = false;
  std::unique_ptr<std::mutex> dirty_lock = std::make_unique<std::mutex>();
  std::vector<std::uint32_t> dirty;
  std::array<std::uint8_t, 0x10000> dirty_flag{};
  void take_dirty(std::vector<std::uint32_t>& out) {
    out.clear();
    out.swap(dirty);
    for (std::uint32_t r : out) dirty_flag[r] = 0;
    if (outside_any->load(std::memory_order_acquire)) {
      std::lock_guard<std::mutex> lock(*dirty_lock);
      out.insert(out.end(), outside_.begin(), outside_.end());
      outside_.clear();
      outside_any->store(false, std::memory_order_release);
    }
  }
  std::vector<std::uint32_t> outside_;
  std::unique_ptr<std::atomic<bool>> outside_any = std::make_unique<std::atomic<bool>>(false);
  // write_reg() for any thread but the command processor's.
  void write_reg_outside(std::uint32_t reg, std::uint32_t value) {
    reg &= 0xFFFFu;
    regs[reg] = value;
    mirror_scratch(reg, value);
    if (track_dirty) {
      std::lock_guard<std::mutex> lock(*dirty_lock);
      outside_.push_back(reg);
      outside_any->store(true, std::memory_order_release);
    }
  }
  Stats stats;

  // Shader microcode bound by the last IM_LOAD / IM_LOAD_IMMEDIATE of each type
  // (0 vertex, 1 pixel). `address` is the GPU address of the microcode, 0 when it
  // came inline; `start` is the instruction memory offset, `dwords` its size.
  struct ShaderBinding {
    std::uint32_t address = 0, start = 0, dwords = 0;
    std::vector<std::uint32_t> inline_code;  // IM_LOAD_IMMEDIATE only
    std::uint64_t serial = 0;                // bumps on every load
  };
  ShaderBinding shader[2];
  // The draw being issued when on_draw runs (VGT_DRAW_INITIATOR and index source).
  struct DrawCall {
    std::uint32_t initiator = 0;    // prim type 5:0, source 7:6, 32-bit index bit 11, count 31:16
    std::uint32_t index_base = 0;   // GPU address (DMA source only)
    std::uint32_t index_size = 0;   // raw size dword: count bits 23:0, endian 31:30
    std::uint32_t immediate = 0;    // inline index dwords (immediate source)
  };
  DrawCall draw;
  // SET_BIN_MASK / SET_BIN_SELECT (predicated tiling); all bins until set.
  std::uint64_t bin_mask = ~0ull, bin_select = ~0ull;
  bool honor_predication = true;
  // Predicated interrupts and waits run only in the bins they are meant for: the
  // D3D callback that a frame ends with (scratch write, interrupt, wait for the
  // CPU) runs once, in the first screen tile. Running it in all 3 tiles made
  // the CPU queue the same frame 3 times; the copies rewrote an old fence and
  // the game waited forever in the level load after New Game.
  bool predicate_interrupts = true;
  std::uint32_t swap_counter = 0;

  // Executes the packets of a linear buffer of `dwords` at CPU address `at`.
  void execute(std::uint32_t at, std::uint32_t dwords, int depth = 0) {
    std::uint32_t i = 0;
    if (host_memory) {  // the same without a call per dword, and register runs in bulk
      while (i < dwords) {
        const std::uint8_t* from = host_memory + at + 4 * std::size_t(i);
        const std::uint32_t left = dwords - i;
        const std::uint32_t used = packet(HostRead{from, left}, left, depth);
        if (used == 0) {
          ++stats.bad;
          return;
        }
        i += used;
      }
      return;
    }
    while (i < dwords) {
      const std::uint32_t used = packet(
          [&](std::uint32_t k) { return k < dwords - i ? read_be32(at + 4 * (i + k)) : 0u; },
          dwords - i, depth);
      if (used == 0) {  // malformed: stop this buffer
        ++stats.bad;
        return;
      }
      i += used;
    }
  }

  // Guest memory as the CPU sees it, if it is one flat block: set by a host
  // for speed, equal in effect to read_be32 and load_raw32.
  const std::uint8_t* host_memory = nullptr;
  static std::uint32_t host_be32(const std::uint8_t* p) {
    std::uint32_t v;
    std::memcpy(&v, p, 4);
    return gpu_swap(v, 2);
  }
  struct HostRead {
    const std::uint8_t* from;
    std::uint32_t left;
    std::uint32_t operator()(std::uint32_t k) const { return k < left ? host_be32(from + 4 * std::size_t(k)) : 0u; }
  };
  template <typename Read>
  void write_run(std::uint32_t reg, std::uint32_t count, const Read& d, std::uint32_t first) {
    if constexpr (std::is_same_v<Read, HostRead>) {
      if (first + std::uint64_t(count) <= d.left && write_host_run(reg, d.from + 4 * std::size_t(first), count)) return;
    }
    for (std::uint32_t k = 0; k < count; ++k) write_reg(reg + k, d(first + k));
  }
  // Consecutive registers from big-endian memory. Values a register already has
  // are not noted as writes: D3D sets whole constant blocks for each draw.
  // False (nothing done) for the few ranges write_reg must see one by one.
  bool write_host_run(std::uint32_t reg, const std::uint8_t* from, std::uint32_t count) {
    if (reg + std::uint64_t(count) > regs.size() || (reg < kScratchReg0 + 8 && reg + count > kScratchReg0)) return false;
    std::uint32_t* to = regs.data() + reg;
    std::uint32_t k = 0;
#ifdef __AVX2__
    // Most of a block is as it was: pass over the equal part 8 at a time.
    const __m256i swap = _mm256_setr_epi8(3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12,
                                          3, 2, 1, 0, 7, 6, 5, 4, 11, 10, 9, 8, 15, 14, 13, 12);
    for (; k + 8 <= count; k += 8) {
      const __m256i v = _mm256_shuffle_epi8(
          _mm256_loadu_si256(reinterpret_cast<const __m256i*>(from + 4 * std::size_t(k))), swap);
      const __m256i differs = _mm256_xor_si256(v, _mm256_loadu_si256(reinterpret_cast<const __m256i*>(to + k)));
      if (_mm256_testz_si256(differs, differs)) continue;
      _mm256_storeu_si256(reinterpret_cast<__m256i*>(to + k), v);
      if (!track_dirty) continue;
      const int same = _mm256_movemask_epi8(_mm256_cmpeq_epi64(differs, _mm256_setzero_si256()));
      for (std::uint32_t half = 0; half < 2; ++half)  // noted by fours, as below
        if (((same >> (16 * half)) & 0xFFFF) != 0xFFFF)
          for (std::uint32_t r = reg + k + 4 * half, e = r + 4; r < e; ++r) note_dirty(r);
    }
#endif
    for (; k + 4 <= count; k += 4) {
      std::uint32_t v[4];
      std::memcpy(v, from + 4 * std::size_t(k), 16);
      for (auto& x : v) x = gpu_swap(x, 2);
      if (std::memcmp(v, to + k, 16) == 0) continue;
      std::memcpy(to + k, v, 16);
      if (track_dirty)
        for (std::uint32_t r = reg + k; r < reg + k + 4; ++r) note_dirty(r);
    }
    for (; k < count; ++k) {
      const std::uint32_t v = host_be32(from + 4 * std::size_t(k));
      if (v == to[k]) continue;
      to[k] = v;
      if (track_dirty) note_dirty(reg + k);
    }
    return true;
  }
  void note_dirty(std::uint32_t reg) {
    if (dirty_flag[reg]) return;
    dirty_flag[reg] = 1;
    dirty.push_back(reg);
  }

  // Dwords a packet occupies, header included, from its header alone.
  static std::uint32_t packet_dwords(std::uint32_t header) {
    switch (header >> 30) {
      case 0:  // type 0: register writes
      case 3:  // type 3: opcode packet
        return ((header >> 16) & 0x3FFFu) + 2;
      case 1:
        return 3;
      default:  // type 2: filler
        return 1;
    }
  }

  // Executes packets from a ring of `ring_dwords` between rptr and wptr.
  // Returns the new read pointer.
  std::uint32_t execute_ring(std::uint32_t ring_at, std::uint32_t ring_dwords,
                             std::uint32_t rptr, std::uint32_t wptr) {
    if (ring_dwords == 0) return wptr;
    rptr %= ring_dwords;
    wptr %= ring_dwords;
    while (rptr != wptr) {
      const std::uint32_t avail = (wptr + ring_dwords - rptr) % ring_dwords;
      const std::uint32_t start = rptr;
      // A packet the CPU has only partly published waits for the rest: the
      // command processor never reads past the write pointer, and a read
      // pointer written back beyond it makes the driver think the ring is
      // full and wait for space forever.
      if (packet_dwords(read_be32(ring_at + 4 * start)) > avail) {
        ++stats.partial_waits;
        return rptr;
      }
      const std::uint32_t used = packet(
          [&](std::uint32_t k) {
            return k < avail ? read_be32(ring_at + 4 * ((start + k) % ring_dwords)) : 0u;
          },
          avail, 0);
      if (used == 0) {
        ++stats.bad;
        return wptr;  // skip what we cannot parse rather than hang the game
      }
      rptr = (rptr + used) % ring_dwords;
    }
    return rptr;
  }

  // Every register write goes through here: the scratch registers are how
  // the CPU learns which command buffers the GPU has finished, through a
  // memory mirror the CP keeps when SCRATCH_UMSK enables it.
  void write_reg(std::uint32_t reg, std::uint32_t value) {
    reg &= 0xFFFFu;
    regs[reg] = value;
    if (track_dirty && !dirty_flag[reg]) {
      dirty_flag[reg] = 1;
      dirty.push_back(reg);
    }
    mirror_scratch(reg, value);
  }
  void mirror_scratch(std::uint32_t reg, std::uint32_t value) {
    if (reg >= kScratchReg0 && reg < kScratchReg0 + 8) {
      const std::uint32_t index = reg - kScratchReg0;
      if ((regs[kScratchUmsk] >> index) & 1u) {
        write_mem(((regs[kScratchAddr] & ~3u) + index * 4) | 2u, value);  // big-endian
        ++stats.scratch_writebacks;
      }
    }
  }

 private:
  std::uint32_t read_mem(std::uint32_t gpu_address) {
    return gpu_swap(load_raw32(translate(gpu_address & ~3u)), gpu_address);
  }
  void write_mem(std::uint32_t gpu_address, std::uint32_t value) {
    if (on_gpu_write) on_gpu_write(gpu_address, translate(gpu_address & ~3u), 4);
    store_raw32(translate(gpu_address & ~3u), gpu_swap(value, gpu_address));
  }
  static bool compare(std::uint32_t func, std::uint32_t value, std::uint32_t ref) {
    switch (func & 7u) {
      case 0: return false;
      case 1: return value < ref;
      case 2: return value <= ref;
      case 3: return value == ref;
      case 4: return value != ref;
      case 5: return value >= ref;
      case 6: return value > ref;
      default: return true;
    }
  }

  template <typename Read>
  std::uint32_t packet(Read d, std::uint32_t avail, int depth) {
    const std::uint32_t h = d(0);
    ++stats.packets;
    switch (h >> 30) {
      case 0: {  // type 0: consecutive (or one) register writes
        const std::uint32_t reg = h & 0x7FFFu, one = (h >> 15) & 1u;
        const std::uint32_t count = ((h >> 16) & 0x3FFFu) + 1;
        if (count + 1 > avail) return 0;
        if (one)
          for (std::uint32_t k = 0; k < count; ++k) write_reg(reg, d(1 + k));
        else
          write_run(reg, count, d, 1);
        ++stats.type0;
        return count + 1;
      }
      case 1:  // type 1: two registers
        if (avail < 3) return 0;
        write_reg(h & 0x7FFu, d(1));
        write_reg((h >> 11) & 0x7FFu, d(2));
        return 3;
      case 2:  // type 2: filler
        return 1;
      default: break;
    }
    const std::uint32_t op = (h >> 8) & 0x7Fu;
    const std::uint32_t count = ((h >> 16) & 0x3FFFu) + 1;
    if (count + 1 > avail) return 0;
    // Predicated tiling: a type-3 packet with bit 0 set runs only when the
    // current bin select shares a bit with the bin mask (D3D replays a scene
    // once per screen tile, each tile's state predicated on its bin).
    // Rendering state, draws, interrupts and waits follow the bins. Memory
    // writes, fences, swaps and indirect buffers still always run: skipping
    // them too once exposed a crash during level loads (see docs/RENDER_PLAN.md).
    if (on_packet) on_packet(op, h, depth);
    const bool cpu_visible = (op == kInterrupt && !predicate_interrupts) || op == kMemWrite || op == kEventWriteShd || op == kEventWriteExt ||
                             (op == kWaitRegMem && !predicate_interrupts) || op == kCondWrite || op == kXeSwap || op == kIndirectBuffer ||
                             op == kIndirectBufferPfd;
    if (on_pred_irq && op == kInterrupt && (h & 1u)) on_pred_irq(bin_mask, bin_select, d(1), depth);
    if ((h & 1u) && honor_predication && !cpu_visible && (bin_mask & bin_select) == 0) {
      ++stats.predicated_skips;
      ++stats.predicated_ops[op];
      return count + 1;
    }
    switch (op) {
      case kMemWrite: {
        const std::uint32_t addr = d(1);
        for (std::uint32_t k = 1; k < count; ++k)
          write_mem(addr + 4 * (k - 1), d(1 + k));
        ++stats.mem_writes;
        break;
      }
      case kEventWriteShd: {  // initiator, address, value
        if (count < 3) break;
        const std::uint32_t initiator = d(1), addr = d(2);
        const std::uint32_t value = (initiator >> 31) ? swap_counter : d(3);
        if (on_fence) on_fence(addr, value, depth);
        write_mem(addr, value);
        ++stats.fences;
        break;
      }
      case kEventWriteExt: {  // initiator, address: screen extents (6 x u16)
        // D3D's predicated tiling reads the extents of each draw from the first
        // screen tile to pick the tiles (bins) the draw is replayed in. Report
        // every draw as covering the whole screen, so it runs in every tile.
        // The extents are 16-bit big-endian values in units of 8 pixels.
        if (count < 2) break;
        const std::uint32_t at = translate(d(2) & ~3u);
        if (on_gpu_write) on_gpu_write(d(2), at, 12);
        const std::uint16_t ext[6] = {0, 8192 >> 3, 0, 8192 >> 3, 0, 1};
        for (int k = 0; k < 3; ++k) {
          const std::uint16_t a = ext[2 * k], b = ext[2 * k + 1];
          store_raw32(at + 4u * static_cast<std::uint32_t>(k),
                      std::uint32_t(a >> 8) | (std::uint32_t(a & 0xFFu) << 8) | (std::uint32_t(b >> 8) << 16) |
                          (std::uint32_t(b & 0xFFu) << 24));
        }
        ++stats.extents;
        break;
      }
      case kCondWrite: {  // info, poll addr/reg, ref, mask, write addr/reg, data
        if (count < 6) break;
        const std::uint32_t info = d(1), poll = d(2), ref = d(3), mask = d(4);
        const std::uint32_t value = (info & 0x10u) ? read_mem(poll) : regs[poll & 0xFFFFu];
        if (compare(info, value & mask, ref)) {
          if (info & 0x100u) write_mem(d(5), d(6));
          else write_reg(d(5), d(6));
        }
        break;
      }
      case kWaitRegMem: {  // info, poll addr/reg, ref, mask, wait
        if (count < 5) break;
        const std::uint32_t info = d(1), poll = d(2), ref = d(3), mask = d(4);
        ++stats.waits;
        stats.wait_poll = poll;
        stats.wait_ref = ref;
        for (;;) {
          const std::uint32_t value =
              (info & 0x10u) ? read_mem(poll) : regs[poll & 0xFFFFu];
          stats.wait_value = value;
          if (compare(info, value & mask, ref)) break;
          stats.waiting = 1;
          if (!yield_wait || !yield_wait()) {
            ++stats.wait_timeouts;
            stats.timeout_info = info;
            stats.timeout_poll = poll;
            stats.timeout_ref = ref;
            stats.timeout_mask = mask;
            stats.timeout_value = value;
            break;
          }
        }
        stats.waiting = 0;
        break;
      }
      case kRegRmw: {  // info (reg in low 13 bits), and mask, or mask
        if (count < 3) break;
        const std::uint32_t reg = d(1) & 0x1FFFu;
        write_reg(reg, (regs[reg] & d(2)) | d(3));
        break;
      }
      case kInterrupt:
        // The payload is a mask of the CPUs (hardware threads 0..5) to
        // interrupt; the handler runs once per CPU, on that CPU.
        ++stats.interrupts;
        if (interrupt) {
          const std::uint32_t cpus = d(1) & 0x3Fu;
          for (std::uint32_t cpu = 0; cpu < 6; ++cpu)
            if (cpus & (1u << cpu)) interrupt(1, cpu);
        }
        break;
      case kIndirectBuffer:
      case kIndirectBufferPfd: {
        if (count < 2) break;
        // Real hardware nests two levels, but the driver also chains command
        // buffer segments (a segment ending in a jump to the next), which
        // shows up here as deeper nesting. Dropping those lost the fences
        // the CPU was waiting on.
        if (depth >= kMaxIbDepth) {
          ++stats.ib_too_deep;
          break;
        }
        if (static_cast<std::uint64_t>(depth + 1) > stats.max_ib_depth) stats.max_ib_depth = depth + 1;
        ++stats.indirect;
        if (on_ib) on_ib(d(1), d(2) & 0xFFFFFu, depth);
        if (depth < 8) { ib_stack[depth] = d(1); ib_size[depth] = d(2) & 0xFFFFFu; }
        execute(translate(d(1) & ~3u), d(2) & 0xFFFFFu, depth + 1);
        break;
      }
      case kXeSwap:
        ++stats.swaps;
        ++swap_counter;
        if (on_swap) on_swap(count >= 2 ? d(2) : 0);
        break;
      case kDrawIndx:
      case kDrawIndx2: {
        const bool two = op == kDrawIndx2;
        const std::uint32_t first = two ? 1u : 2u;  // DRAW_INDX starts with a viz query dword
        draw = DrawCall{};
        if (count >= first) draw.initiator = d(first);
        const std::uint32_t source = (draw.initiator >> 6) & 3u;
        if (!two && source == 0 && count >= 4) {
          draw.index_base = d(3);
          draw.index_size = d(4);
        } else if (source == 1 && count > first) {
          draw.immediate = count - first;
        }
        ++stats.draws;
        if (on_draw) on_draw();
        break;
      }
      case kImLoad: {  // address | type, start << 16 | size
        if (count < 2) break;
        auto& b = shader[d(1) & 1u];
        b.address = d(1) & ~3u;
        b.start = d(2) >> 16;
        b.dwords = d(2) & 0xFFFFu;
        b.inline_code.clear();
        ++b.serial;
        ++stats.shader_loads;
        if (on_shader_load) on_shader_load(d(1) & 1u);
        break;
      }
      case kImLoadImmediate: {  // type, start << 16 | size, microcode
        if (count < 2) break;
        auto& b = shader[d(1) & 1u];
        b.address = 0;
        b.start = d(2) >> 16;
        b.dwords = d(2) & 0xFFFFu;
        b.inline_code.clear();
        for (std::uint32_t k = 0; k < b.dwords && 3 + k <= count; ++k) b.inline_code.push_back(d(3 + k));
        ++b.serial;
        ++stats.shader_loads;
        if (on_shader_load) on_shader_load(d(1) & 1u);
        break;
      }
      case kSetConstant: {  // offset/type, values
        if (count < 2) break;
        const std::uint32_t ot = d(1);
        const std::uint32_t at = constant_base((ot >> 16) & 0xFFu) + (ot & 0x7FFu);
        write_run(at, count - 1, d, 2);
        break;
      }
      case kSetConstant2:
      case kSetShaderConstants: {  // register index, values
        if (count < 2) break;
        const std::uint32_t at = d(1) & 0xFFFFu;
        write_run(at, count - 1, d, 2);
        break;
      }
      case kLoadAluConstant: {  // address, offset/type, size in dwords
        if (count < 3) break;
        const std::uint32_t addr = d(1) & 0x3FFFFFFCu, ot = d(2), size = d(3) & 0xFFFu;
        const std::uint32_t at = constant_base((ot >> 16) & 0xFFu) + (ot & 0x7FFu);
        const std::uint32_t end = addr + 4 * size;
        if (!host_memory || (addr < 0x20000000u && end > 0x20000000u) ||
            !write_host_run(at, host_memory + translate(addr), size))
          for (std::uint32_t k = 0; k < size; ++k) write_reg(at + k, read_mem((addr + 4 * k) | 2u));
        ++stats.constant_loads;
        break;
      }
      case kNop: case kMeInit: case kEventWrite: case kEventWriteZpd:
      case kInvalidateState:
        break;
      case kSetBinMaskLo:
        bin_mask = (bin_mask & 0xFFFFFFFF00000000ull) | d(1);
        if (on_bins) on_bins(op, d(1), h);
        break;
      case kSetBinMaskHi:
        bin_mask = (bin_mask & 0xFFFFFFFFull) | (std::uint64_t(d(1)) << 32);
        if (on_bins) on_bins(op, d(1), h);
        break;
      case kSetBinSelectLo:
        bin_select = (bin_select & 0xFFFFFFFF00000000ull) | d(1);
        if (on_bins) on_bins(op, d(1), h);
        break;
      case kSetBinSelectHi:
        bin_select = (bin_select & 0xFFFFFFFFull) | (std::uint64_t(d(1)) << 32);
        if (on_bins) on_bins(op, d(1), h);
        break;
      default:
        ++stats.unknown;
        ++stats.unknown_ops[op];
        break;
    }
    return count + 1;
  }
};

}  // namespace wos_pm4
