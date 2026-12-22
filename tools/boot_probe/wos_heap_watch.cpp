// SPDX-License-Identifier: MIT
// WOS_HEAP_WATCH=1: follows the game's sound heap (sub_82A78340 allocates,
// sub_82A78440 frees; r3 is the heap index) to find a block used after it was
// freed. Reports double frees as they happen, and on an indirect call to
// garbage names the freed blocks the registers point into (debugging).
#include "ppc_recomp_shared.h"

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <iterator>
#include <mutex>
#include <string>

extern "C" PPC_FUNC(__imp__sub_82A78340);
extern "C" PPC_FUNC(__imp__sub_82A78440);
extern "C" PPC_FUNC(__imp__sub_82A1C1B8);
extern "C" PPC_FUNC(__imp__sub_82A28D80);
extern "C" PPC_FUNC(__imp__sub_82A28B28);
extern "C" PPC_FUNC(__imp__sub_82A4C938);

#ifdef WOS_STORE_WATCH
extern "C" std::uint8_t wos_store_watch_bits[];
static std::uint8_t* wos_store_watch_base = nullptr;
#endif
namespace {
struct Block {
  std::uint32_t size = 0, heap = 0, caller = 0;
  std::uint64_t seq = 0;
};
std::mutex g_m;
std::map<std::uint32_t, Block> g_live, g_freed;
std::uint64_t g_seq = 0;
// Every allocation and free, in order (a ring of the last 1 << 18).
struct Op {
  std::uint64_t seq = 0;
  std::uint32_t ptr = 0, size = 0, caller = 0, caller2 = 0;
  bool free = false;
};
Op g_ops[1 << 18];
std::uint32_t caller_of_caller(const PPCContext& ctx, std::uint8_t* base) {
  // The back chain of the current frame: the caller's saved LR at -8 from its stack pointer.
  std::uint32_t sp, next, lr;
  sp = ctx.r1.u32;
  std::memcpy(&next, base + sp, 4);
  next = __builtin_bswap32(next);
  if (next <= sp || next - sp > 0x100000u) return 0;
  std::memcpy(&lr, base + next - 8, 4);
  return __builtin_bswap32(lr);
}
void record(bool is_free, std::uint32_t ptr, std::uint32_t size, std::uint32_t caller, std::uint32_t caller2) {
  Op& o = g_ops[g_seq & ((1u << 18) - 1)];
  o.seq = g_seq;
  o.ptr = ptr;
  o.size = size;
  o.caller = caller;
  o.caller2 = caller2;
  o.free = is_free;
}
const bool g_on = std::getenv("WOS_HEAP_WATCH") != nullptr;
// Voices (408 or 504 bytes, built by sub_82A4C938) hold 4 slots at +224, 16 apart,
// which the constructor clears and which point at objects or are 0. The first
// check that finds a slot holding a small number names the window in which
// something wrote over the voice.
std::map<std::uint32_t, std::uint64_t> g_voices;  // voice -> seq of its last good check
unsigned g_bad_reports = 0;
std::map<std::uint32_t, unsigned> g_states;  // shuffle state +16 word -> writes logged
std::uint64_t g_checks = 0;
void check_voices(std::uint8_t* base, const char* where, std::uint32_t lr) {
  ++g_checks;
  for (auto& v : g_voices) {
    if (v.second == ~0ull) continue;
    for (unsigned i = 0; i < 4; ++i) {
      std::uint32_t w;
      std::memcpy(&w, base + v.first + 224 + 16 * i, 4);
      w = __builtin_bswap32(w);
      if (w == 0 || w >= 0x40000000u) continue;
      if (g_bad_reports < 6) {
        ++g_bad_reports;
        std::fprintf(stderr, "[heap] BAD SLOT: voice %08X slot %u (at %08X) holds %08X; seen good at seq %llu, now seq %llu at %s (lr %08X)\n",
                     v.first, i, v.first + 224 + 16 * i, w, (unsigned long long)v.second, (unsigned long long)g_seq,
                     where, lr);
        for (std::uint64_t q = v.second; q <= g_seq && q < v.second + 400; ++q) {
          const Op& o = g_ops[q & ((1u << 18) - 1)];
          if (o.seq != q) continue;
          std::fprintf(stderr, "[heap]   seq %llu %s %08X size %u by %08X (from %08X)%s\n", (unsigned long long)q,
                       o.free ? "free " : "alloc", o.ptr, o.size, o.caller, o.caller2,
                       (o.ptr < v.first + 504 && v.first < o.ptr + o.size) ? "  <- overlaps the voice" : "");
        }
      }
      v.second = ~0ull;  // reported: not checked again
      goto next;
    }
    v.second = g_seq;
  next:;
  }
}
}  // namespace

PPC_FUNC(sub_82A78340) {
  const std::uint32_t heap = ctx.r3.u32, size = ctx.r4.u32, caller = std::uint32_t(ctx.lr);
  __imp__sub_82A78340(ctx, base);
  if (!g_on || !ctx.r3.u32) return;
  std::lock_guard<std::mutex> lock(g_m);
  const std::uint32_t p = ctx.r3.u32;
  // A new block must not overlap a live one: the first overlap is where the heap went wrong.
  {
    static unsigned reported = 0;
    auto next = g_live.lower_bound(p);
    auto check = [&](std::map<std::uint32_t, Block>::iterator it) {
      if (it == g_live.end() || reported >= 20) return;
      const bool overlap = it->first < p + size && p < it->first + it->second.size;
      if (!overlap) return;
      ++reported;
      std::fprintf(stderr, "[heap] OVERLAP: new %08X size %u (heap %u, by %08X / %08X) over live %08X size %u (heap %u, by %08X at seq %llu)\n",
                   p, size, heap, caller, caller_of_caller(ctx, base), it->first, it->second.size, it->second.heap,
                   it->second.caller, (unsigned long long)it->second.seq);
    };
    check(next);
    if (next != g_live.begin()) check(std::prev(next));
  }
  g_freed.erase(p);
  g_live[p] = Block{size, heap, caller, ++g_seq};
  record(false, ctx.r3.u32, size, caller, caller_of_caller(ctx, base));
  check_voices(base, "alloc", caller);
}

PPC_FUNC(sub_82A78440) {
  if (g_on && ctx.r4.u32) {
    std::lock_guard<std::mutex> lock(g_m);
    const std::uint32_t p = ctx.r4.u32, caller = std::uint32_t(ctx.lr);
    auto f = g_freed.find(p);
    if (f != g_freed.end())
      std::fprintf(stderr, "[heap] double free of %08X by %08X (freed before by %08X, seq %llu)\n", p, caller,
                   f->second.caller, (unsigned long long)f->second.seq);
    Block b;
    auto l = g_live.find(p);
    if (l != g_live.end()) {
      b = l->second;
      g_live.erase(l);
    }
    b.caller = caller;
    b.seq = ++g_seq;
    g_freed[p] = b;
    record(true, p, b.size, caller, caller_of_caller(ctx, base));
    check_voices(base, "free", caller);
    // Every voice built inside the freed block stops being watched.
    const std::uint32_t end = p + (b.size ? b.size : 1u);
    for (auto it = g_voices.lower_bound(p); it != g_voices.end() && it->first < end;) {
#ifdef WOS_STORE_WATCH
      for (unsigned i = 0; i < 5; ++i) {
        const std::uint32_t o = (i == 4 ? it->first : it->first + 224 + 16 * i) - 0xB5000000u;
        if (o < 0x1000000u) wos_store_watch_bits[o >> 5] &= std::uint8_t(~(1u << ((o >> 2) & 7)));
      }
#endif
      it = g_voices.erase(it);
    }
  }
  __imp__sub_82A78440(ctx, base);
}

// The sound command queue (sub_82A1C1B8: r3 queue, r4 message, r5 size): the
// last messages sent, to find the ones that name an object a fault ran into.
namespace {
struct Msg {
  std::uint64_t seq = 0;
  std::uint32_t caller = 0, size = 0, words[8] = {};
};
Msg g_msgs[8192];
std::uint64_t g_msg_seq = 0;
}  // namespace

PPC_FUNC(sub_82A1C1B8) {
  if (g_on) {
    std::lock_guard<std::mutex> lock(g_m);
    check_voices(base, "message", std::uint32_t(ctx.lr));
    Msg& m = g_msgs[g_msg_seq % 8192];
    m.seq = ++g_msg_seq;
    m.caller = std::uint32_t(ctx.lr);
    m.size = ctx.r5.u32;
    for (std::uint32_t k = 0; k < 8 && 4 * k < m.size; ++k) {
      std::uint32_t w;
      std::memcpy(&w, base + ctx.r4.u32 + 4 * k, 4);
      m.words[k] = __builtin_bswap32(w);
    }
  }
  __imp__sub_82A1C1B8(ctx, base);
}

// Voice events (sub_82A28D80: r3 voice, r4 type; type 4 frees the voice when
// sub_82A28B28 drains them): who posts them, and from which thread.
namespace {
thread_local unsigned t_events = 0;
std::map<std::pair<std::uint32_t, std::uint32_t>, std::uint64_t> g_event_sites;  // (caller, r13) -> count
}  // namespace
PPC_FUNC(sub_82A28D80) {
  if (g_on) {
    std::lock_guard<std::mutex> lock(g_m);
    ++g_event_sites[{std::uint32_t(ctx.lr) | (ctx.r4.u32 << 28), ctx.r13.u32}];
    check_voices(base, "event", std::uint32_t(ctx.lr));
    if (ctx.r4.u32 == 4) {
      static std::map<std::uint32_t, std::pair<std::uint64_t, std::uint32_t>> posted;  // voice -> (seq, caller2)
      const std::uint32_t v = ctx.r3.u32, c2 = caller_of_caller(ctx, base);
      auto l = g_live.find(v);
      const std::uint64_t born = l == g_live.end() ? 0 : l->second.seq;
      auto p = posted.find(v);
      if (l == g_live.end() && t_events++ < 40)
        std::fprintf(stderr, "[heap] event 4 for voice %08X that is not live, from %08X / %08X\n", v,
                     std::uint32_t(ctx.lr), c2);
      else if (p != posted.end() && p->second.first > born && t_events++ < 40)
        std::fprintf(stderr, "[heap] second event 4 for voice %08X (born seq %llu): now from %08X / %08X, first from %08X at seq %llu\n",
                     v, (unsigned long long)born, std::uint32_t(ctx.lr), c2, p->second.second,
                     (unsigned long long)p->second.first);
      posted[v] = {++g_seq, c2};
    }
  }
  __imp__sub_82A28D80(ctx, base);
}
PPC_FUNC(sub_82A28B28) {
  if (g_on) {
    std::lock_guard<std::mutex> lock(g_m);
    ++g_event_sites[{0xD0000000u | std::uint32_t(ctx.lr & 0x0FFFFFFF), ctx.r13.u32}];
    check_voices(base, "drain", std::uint32_t(ctx.lr));
  }
  __imp__sub_82A28B28(ctx, base);
}

// Called on a fault: which freed blocks do these values point into?
void wos_heap_watch_report(const std::uint32_t* values, int n) {
  if (!g_on) return;
  std::lock_guard<std::mutex> lock(g_m);
  std::fprintf(stderr, "[heap] %zu live, %zu freed blocks; seq %llu\n", g_live.size(), g_freed.size(),
               (unsigned long long)g_seq);
  for (const auto& e : g_event_sites)
    std::fprintf(stderr, "[heap] %s %08X type %u from thread r13 %08X: %llu\n",
                 (e.first.first >> 28) == 0xD ? "drain from" : "event from",
                 (e.first.first & 0x0FFFFFFFu) | 0x80000000u, (e.first.first >> 28) == 0xD ? 0u : e.first.first >> 28,
                 e.first.second, (unsigned long long)e.second);
  // The heap history of the blocks the main object registers point into.
  for (int i : {3, 25, 30, 31}) {
    const std::uint32_t v = values[i];
    if (v < 0x40000000u) continue;
    unsigned shown = 0;
    for (std::uint64_t q = g_seq; q > 0 && q + (1u << 18) > g_seq && shown < 8; --q) {
      const Op& o = g_ops[q & ((1u << 18) - 1)];
      if (o.seq != q || v < o.ptr || v - o.ptr >= (o.size ? o.size : 0x40u)) continue;
      ++shown;
      std::fprintf(stderr, "[heap] r%d %08X: %s %08X size %u at seq %llu by %08X (from %08X)\n", i, v,
                   o.free ? "free" : "alloc", o.ptr, o.size, (unsigned long long)o.seq, o.caller, o.caller2);
    }
  }
  // Messages naming a register's value (objects, r3/r4/r28-r31 most often).
  for (int i : {3, 4, 9, 10, 11, 24, 27, 28, 29, 30, 31}) {
    const std::uint32_t v = values[i];
    if (v < 0x40000000u) continue;
    unsigned shown = 0;
    for (std::uint64_t q = g_msg_seq; q > 0 && q + 8192 > g_msg_seq && shown < 6; --q) {
      const Msg& m = g_msgs[q % 8192];
      bool hit = false;
      for (std::uint32_t k = 0; k < 8 && 4 * k < m.size; ++k)
        if (m.words[k] == v || (m.words[k] <= v && v - m.words[k] < 0x100u)) hit = true;
      if (!hit) continue;
      ++shown;
      std::fprintf(stderr, "[heap] r%d %08X in message %llu (of %llu) from %08X:", i, v, (unsigned long long)m.seq,
                   (unsigned long long)g_msg_seq, m.caller);
      for (std::uint32_t k = 0; k < 8 && 4 * k < m.size; ++k) std::fprintf(stderr, " %08X", m.words[k]);
      std::fprintf(stderr, "\n");
    }
  }
  for (int i = 0; i < n; ++i) {
    const std::uint32_t v = values[i];
    auto f = g_freed.upper_bound(v);
    if (f != g_freed.begin()) {
      --f;
      if (v - f->first < (f->second.size ? f->second.size : 0x100u))
        std::fprintf(stderr, "[heap] r%d %08X is in FREED block %08X (size %u, freed by %08X at seq %llu)\n", i, v,
                     f->first, f->second.size, f->second.caller, (unsigned long long)f->second.seq);
    }
    auto l = g_live.upper_bound(v);
    if (l != g_live.begin()) {
      --l;
      if (v - l->first < l->second.size)
        std::fprintf(stderr, "[heap] r%d %08X is in live block %08X (size %u, allocated by %08X at seq %llu)\n", i,
                     v, l->first, l->second.size, l->second.caller, (unsigned long long)l->second.seq);
    }
  }
}

// The voice base constructor (r3 is the voice): every voice kind passes here.
PPC_FUNC(sub_82A4C938) {
  const std::uint32_t v = ctx.r3.u32;
  __imp__sub_82A4C938(ctx, base);
  if (!g_on) return;
  std::lock_guard<std::mutex> lock(g_m);
  {
    static unsigned odd = 0;
    auto l = g_live.upper_bound(v);
    const bool in_block = l != g_live.begin() && v - std::prev(l)->first < std::prev(l)->second.size;
    if ((!in_block || std::prev(l)->first != v) && odd++ < 10)
      std::fprintf(stderr, "[heap] voice %08X built %s (lr %08X)\n", v,
                   in_block ? "inside a block, not at its start" : "outside any live sound-heap block",
                   std::uint32_t(ctx.lr));
  }
  g_voices[v] = g_seq;
#ifdef WOS_STORE_WATCH
  for (unsigned i = 0; i < 5; ++i) {
    const std::uint32_t o = (i == 4 ? v : v + 224 + 16 * i) - 0xB5000000u;
    if (o < 0x1000000u) wos_store_watch_bits[o >> 5] |= std::uint8_t(1u << ((o >> 2) & 7));
  }
#endif
}

#ifdef WOS_STORE_WATCH
extern "C" std::uint8_t wos_store_watch_bits[0x1000000 / 32] = {};
// A store hit a watched voice slot: name the writer if the value is not a pointer.
extern "C" __attribute__((noinline)) void wos_store_watch_hit(std::uint32_t ea, std::uint32_t width, std::uint64_t value,
                                                              std::uint32_t lr, std::uint32_t r13) {
  // The vtable word: a few legitimate writes to learn the values, then only
  // writes that put a code address or a small number there.
  bool vt = false;
  {
    std::lock_guard<std::mutex> lock(g_m);
    vt = g_voices.count(ea) != 0;
  }
  {
    std::lock_guard<std::mutex> lock(g_m);
    auto st = g_states.find(ea & ~3u);
    if (st != g_states.end()) {
      if (st->second++ < 40) {
        std::uint32_t before;
        std::memcpy(&before, wos_store_watch_base + (ea & ~3u), 4);
        std::fprintf(stderr, "[store] exclusion bits word %08X (%u-byte write at %08X): %08X then %llX by host pc %llX (hit fn %llX), guest lr %08X, r13 %08X\n",
                     ea & ~3u, width, ea, __builtin_bswap32(before), (unsigned long long)value,
                     (unsigned long long)reinterpret_cast<std::uintptr_t>(__builtin_return_address(0)),
                     (unsigned long long)reinterpret_cast<std::uintptr_t>(&wos_store_watch_hit), lr, r13);
      }
      return;
    }
  }
  if (vt) {
    static std::atomic<unsigned> learned{0};
    const bool odd = width != 4 || value < 0x40000000u || (value >= 0x822C0000u && value < 0x82C00000u);
    if (!odd && learned.fetch_add(1) >= 6) return;
  } else if (width == 4 && (value == 0 || value >= 0x40000000u)) {
    return;
  }
  static std::atomic<unsigned> shown{0};
  if (shown.fetch_add(1) >= 40) return;
  const auto pc = reinterpret_cast<std::uintptr_t>(__builtin_return_address(0));
  std::fprintf(stderr, "[store] %u-byte write of %llX at %08X (%s) by host pc %llX (hit fn %llX), guest lr %08X, r13 %08X, heap seq %llu\n",
               width, (unsigned long long)value, ea, vt ? "a voice vtable" : "a voice slot", (unsigned long long)pc,
               (unsigned long long)reinterpret_cast<std::uintptr_t>(&wos_store_watch_hit), lr, r13,
               (unsigned long long)g_seq);
}
#endif

// The sound "pick a variation" code (sub_82A3BEA8: r3 sound bank, r4 the
// sound's shuffle state) marks the picked variation in a bitset with
// sub_82A56940(state, index). An index past the variation count writes past
// the bitset into whatever follows it: name those calls.
extern "C" PPC_FUNC(__imp__sub_82A3BEA8);
extern "C" PPC_FUNC(__imp__sub_82A56940);
namespace {
thread_local std::uint32_t t_pick_bank = 0, t_pick_state = 0;
std::uint32_t rd32(std::uint8_t* base, std::uint32_t a) {
  std::uint32_t w;
  std::memcpy(&w, base + a, 4);
  return __builtin_bswap32(w);
}
std::uint16_t rd16(std::uint8_t* base, std::uint32_t a) {
  std::uint16_t w;
  std::memcpy(&w, base + a, 2);
  return __builtin_bswap16(w);
}
}  // namespace
extern "C" PPC_FUNC(__imp__sub_82B24B80);
extern "C" PPC_FUNC(__imp__sub_82A56AB0);
namespace {
thread_local std::uint32_t t_rand[8], t_nrand = 0, t_inpick = 0;
thread_local std::uint32_t t_avail[64], t_navail = 0;
std::string pick_state(std::uint8_t* base, std::uint32_t st, std::uint32_t bank) {
  char buf[512];
  int n = std::snprintf(buf, sizeof buf, "+12 %u +16 %d +20 %u +22 %u bits %02X recent:", rd32(base, st + 12),
                        (int)rd32(base, st + 16), rd16(base, st + 20), rd16(base, st + 22), base[rd32(base, st + 56)]);
  for (std::uint32_t node = rd32(base, st + 24), k = 0; node && k < 6 && n < 400; node = rd32(base, node), ++k)
    n += std::snprintf(buf + n, sizeof buf - n, " %u", rd16(base, node + 4));
  (void)bank;
  return buf;
}
}  // namespace
PPC_FUNC(sub_82B24B80) {
  __imp__sub_82B24B80(ctx, base);
  if (t_inpick && t_nrand < 8) t_rand[t_nrand++] = ctx.r3.u32;
}
PPC_FUNC(sub_82A56AB0) {
  const std::uint32_t id = ctx.r4.u32 & 0xFFFF;
  __imp__sub_82A56AB0(ctx, base);
  if (t_inpick && t_navail < 64) t_avail[t_navail++] = (id << 8) | (ctx.r3.u32 & 0xFF);
}
PPC_FUNC(sub_82A3BEA8) {
  const std::uint32_t bank = t_pick_bank, state = t_pick_state;
  const std::uint32_t st0 = ctx.r4.u32, bank0 = ctx.r3.u32;
  std::string before;
  if (g_on) before = pick_state(base, st0, bank0);
  ++t_inpick;
  t_nrand = 0;
  t_navail = 0;
  t_pick_bank = ctx.r3.u32;
  t_pick_state = ctx.r4.u32;
#ifdef WOS_STORE_WATCH
  if (g_on) {
    std::lock_guard<std::mutex> lock(g_m);
    wos_store_watch_base = base;
    // The exclusion bitset (state +60) of each shuffle state, by its word.
    const std::uint32_t a = rd32(base, ctx.r4.u32 + 60) & ~3u, o = a - 0xB5000000u;
    if (o < 0x1000000u && g_states.emplace(a, 0).second) {
      wos_store_watch_bits[o >> 5] |= std::uint8_t(1u << ((o >> 2) & 7));
      static unsigned shown = 0;
      auto l = g_live.upper_bound(ctx.r4.u32);
      if (shown++ < 12 && l != g_live.begin()) {
        --l;
        std::fprintf(stderr, "[pick] new state %08X (+56 %08X +60 %08X) in block %08X size %u allocated by %08X at seq %llu\n",
                     ctx.r4.u32, rd32(base, ctx.r4.u32 + 56), rd32(base, ctx.r4.u32 + 60), l->first, l->second.size,
                     l->second.caller, (unsigned long long)l->second.seq);
      }
    }
  }
#endif
  __imp__sub_82A3BEA8(ctx, base);
  --t_inpick;
  if (g_on) {
    const std::uint32_t obj = rd32(base, bank0 + 176), t0 = rd32(base, obj + 8), t1 = rd32(base, obj + 12);
    const std::uint32_t n = (t1 - t0) / 8;
    bool bad = (int)rd32(base, st0 + 16) < 0;
    for (std::uint32_t node = rd32(base, st0 + 24), k = 0; node && k < 6; node = rd32(base, node), ++k)
      if (rd16(base, node + 4) >= n) bad = true;
    static std::atomic<unsigned> shown{0};
    if (bad && shown.fetch_add(1) < 6) {
      std::fprintf(stderr, "[pick] went wrong: state %08X (%u entries) returned %08X\n[pick]   before: %s\n[pick]   after:  %s\n[pick]   rand:",
                   st0, n, ctx.r3.u32, before.c_str(), pick_state(base, st0, bank0).c_str());
      for (std::uint32_t k = 0; k < t_nrand; ++k) std::fprintf(stderr, " %u", t_rand[k]);
      std::fprintf(stderr, "\n[pick]   recent checks (id:result):");
      for (std::uint32_t k = 0; k < t_navail; ++k) std::fprintf(stderr, " %u:%u", t_avail[k] >> 8, t_avail[k] & 0xFF);
      std::fprintf(stderr, "\n");
    }
  }
  t_pick_bank = bank;
  t_pick_state = state;
}
PPC_FUNC(sub_82A56940) {
  if (g_on) {
    const std::uint32_t st = ctx.r3.u32, idx = ctx.r4.u32 & 0xFFFF;
    const std::uint32_t count = rd32(base, st + 12);
    if (idx >= count) {
      static std::atomic<unsigned> shown{0};
      if (shown.fetch_add(1) < 10) {
        std::fprintf(stderr, "[pick] index %u past the variation count %u: state %08X (+12 %u, +16 %u, +20 %u, +22 %u, +24 %08X, +36 %u, bits %08X), caller %08X, r13 %08X\n",
                     idx, count, st, rd32(base, st + 12), rd32(base, st + 16), rd16(base, st + 20), rd16(base, st + 22),
                     rd32(base, st + 24), rd32(base, st + 36), rd32(base, st + 56), std::uint32_t(ctx.lr), ctx.r13.u32);
        if (t_pick_bank && t_pick_state == st) {
          const std::uint32_t b = t_pick_bank, obj = rd32(base, b + 176), vt = rd32(base, obj);
          std::fprintf(stderr, "[pick]   bank %08X: +2288 %08X, +2272 %u, +2292 %02X; checker %08X vtable %08X, [12] %08X, [44] %08X\n",
                       b, rd32(base, b + 2288), rd16(base, b + 2272), base[b + 2292], obj, vt, rd32(base, vt + 12),
                       rd32(base, vt + 44));
          const std::uint32_t t0 = rd32(base, obj + 8), t1 = rd32(base, obj + 12);
          const std::uint32_t n = (t1 - t0) / 8;
          std::uint32_t sum = 0;
          for (std::uint32_t k = 0; k < n && k < 100000; ++k) sum += base[t0 + 8 * k + 4];
          std::fprintf(stderr, "[pick]   table %08X..%08X: %u entries, weight sum %u; first entries:", t0, t1, n, sum);
          for (std::uint32_t k = 0; k < n && k < 12; ++k)
            std::fprintf(stderr, " %08X:%08X", rd32(base, t0 + 8 * k), rd32(base, t0 + 8 * k + 4));
          std::fprintf(stderr, "\n[pick]   state words:");
          for (std::uint32_t k = 0; k < 16; ++k) std::fprintf(stderr, " %08X", rd32(base, st + 4 * k));
          std::fprintf(stderr, "\n");
          for (std::uint32_t node = rd32(base, st + 24), k = 0; node && k < 8; node = rd32(base, node), ++k)
            std::fprintf(stderr, "[pick]   recent node %08X: id %u weight %u\n", node, rd16(base, node + 4),
                         rd16(base, node + 4) < n ? base[t0 + 8 * rd16(base, node + 4) + 4] : 999u);
        }
      }
    }
  }
  __imp__sub_82A56940(ctx, base);
}
