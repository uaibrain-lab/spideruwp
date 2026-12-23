// SPDX-License-Identifier: MIT
// The console's XMA decoder, in software. The game drives it through the XDK's
// playback library, which is part of its own code: contexts of 64 bytes in
// shared memory, and "kick" and "clear" registers with one bit per context.
// Those register writes are found by overriding the three library functions
// that make them. A kick decodes at once, on the caller's thread, until the
// output buffer is full or the input runs out, so a context never changes
// behind the game's back and the library's waits end immediately.
// Written from public descriptions of XMA2 and of the hardware's context
// layout; frames are decoded by tools/audio/wos_xma_codec.c (WOS_XMA). Without
// it every frame is silence of the right length.
#include "kernel_common.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#if defined(WOS_XMA)
#include "../audio/wos_xma_codec.h"
#endif

using namespace wos_kernel;
std::uint32_t wos_gpu_virt(std::uint32_t gpu_address);

namespace {

constexpr std::uint32_t kContexts = 320, kContextBytes = 64;
constexpr std::uint32_t kPacketBytes = 2048, kPacketBits = kPacketBytes * 8, kHeaderBits = 32;
constexpr std::uint32_t kFrameSamples = 512, kSubframeSamples = 128, kSubframes = 4;
constexpr std::uint32_t kLengthBits = 15, kNoFrame = 0x7FFF;
constexpr std::uint32_t kContextArrayRegister = 0x7FEA1800u;  // little-endian, as every APU register

// One field of a context: dword, lowest bit, width.
struct Field {
  int word, bit, width;
};
constexpr Field kPackets[2] = {{0, 0, 12}, {1, 0, 12}};
constexpr Field kValid[2] = {{0, 20, 1}, {0, 21, 1}};
constexpr Field kLoopCount{0, 12, 8}, kOutBlocks{0, 22, 5}, kOutWrite{0, 27, 5};
constexpr Field kLoopSubframeEnd{1, 14, 3}, kLoopSubframeSkip{1, 17, 3};
constexpr Field kSampleRate{1, 27, 2}, kStereo{1, 29, 1}, kOutValid{1, 31, 1};
constexpr Field kReadOffset{2, 0, 26}, kLoopStart{3, 0, 26}, kLoopEnd{4, 0, 26}, kCurrent{4, 31, 1};
constexpr Field kOutRead{9, 0, 5};
constexpr int kInputPointer[2] = {5, 6}, kOutputPointer = 7;

struct Context {
  std::uint32_t w[16];
  std::uint32_t get(Field f) const { return (w[f.word] >> f.bit) & ((1u << f.width) - 1); }
  void set(Field f, std::uint32_t v) {
    const std::uint32_t mask = ((1u << f.width) - 1) << f.bit;
    w[f.word] = (w[f.word] & ~mask) | ((v << f.bit) & mask);
  }
};

struct Decoder {
  std::mutex lock;
#if defined(WOS_XMA)
  WosXma* codec = nullptr;
#endif
  std::uint32_t channels = 0, rate = 0;
  float pcm[2][kFrameSamples] = {};
  std::uint32_t next = 0, end = 0;  // subframes of pcm not handed over yet
  std::uint32_t skip = 0;           // subframes to drop from the next frame (loop start)
  std::uint32_t carry = 0;          // packets of the next buffer that belong to other streams
  std::uint32_t starved = 0;        // kicks that waited for the rest of a frame
};

std::array<Decoder, kContexts> g_decoders;
std::uint32_t g_array = 0;  // guest address of the contexts
std::mutex g_array_lock;
std::vector<bool> g_used(kContexts);
std::atomic<std::uint64_t> g_kicks{0}, g_frames{0}, g_broken{0}, g_dropped{0};

std::uint32_t context_array(std::uint8_t* base) {
  std::lock_guard<std::mutex> lock(g_array_lock);
  if (!g_array) {
    g_array = guest_alloc(kContexts * kContextBytes, 4096u);
    std::memset(base + g_array, 0, kContexts * kContextBytes);
    const std::uint32_t physical = g_array & 0x1FFFFFFFu;
    std::memcpy(base + kContextArrayRegister, &physical, 4);
  }
  return g_array;
}

// The compressed input as the context describes it.
struct Input {
  const std::uint8_t* data[2] = {};
  std::uint32_t packets[2] = {};
  bool valid[2] = {};
};
struct Place {
  int buffer = 0;
  std::uint32_t packet = 0, bit = 0;  // bit within the packet, header included
};

std::uint32_t packet_header(const Input& in, const Place& at) {
  const std::uint8_t* p = in.data[at.buffer] + std::size_t(at.packet) * kPacketBytes;
  return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) | (std::uint32_t(p[2]) << 8) | p[3];
}
std::uint32_t first_frame(std::uint32_t header) { return (header >> 11) & 0x7FFFu; }

// Moves to the stream's next packet. False when it lies in a buffer the game
// has not given yet; `carry` is then how many packets into it.
bool next_packet(const Input& in, Place& at, std::uint32_t& carry) {
  const std::uint32_t skip = packet_header(in, at) & 0xFFu;
  carry = 0;
  if (skip != 0xFFu) {
    const std::uint32_t next = at.packet + 1 + skip;
    if (next < in.packets[at.buffer]) {
      at.packet = next;
      at.bit = kHeaderBits;
      return true;
    }
    carry = next - in.packets[at.buffer];
  }
  const int other = at.buffer ^ 1;
  if (!in.valid[other]) return false;
  at.buffer = other;
  at.packet = carry < in.packets[other] ? carry : 0;
  at.bit = kHeaderBits;
  return true;
}

// Appends `count` bits from `at` on, over packet ends, to `out` at bit `have`.
bool gather(const Input& in, Place& at, std::uint32_t count, std::uint8_t* out, std::uint32_t have) {
  std::uint32_t carry;
  while (count) {
    if (at.bit >= kPacketBits && !next_packet(in, at, carry)) return false;
    const std::uint8_t* p = in.data[at.buffer] + std::size_t(at.packet) * kPacketBytes;
    const std::uint32_t n = std::min({count, 8 - (at.bit & 7u), 8 - (have & 7u)});
    const std::uint32_t bits = (p[at.bit >> 3] >> (8 - (at.bit & 7u) - n)) & ((1u << n) - 1);
    std::uint8_t& o = out[have >> 3];
    if ((have & 7u) == 0) o = 0;
    o = std::uint8_t(o | (bits << (8 - (have & 7u) - n)));
    at.bit += n;
    have += n;
    count -= n;
  }
  return true;
}

void decode_bits(Decoder& d, std::uint32_t channels, std::uint32_t rate_id, const std::uint8_t* bits, std::uint32_t count) {
  static constexpr std::uint32_t kRates[4] = {24000, 32000, 44100, 48000};
  std::memset(d.pcm, 0, sizeof d.pcm);
  g_frames.fetch_add(1, std::memory_order_relaxed);
#if defined(WOS_XMA)
  if (!d.codec || d.channels != channels || d.rate != rate_id) {
    wos_xma_close(d.codec);
    d.codec = wos_xma_open(int(channels), int(kRates[rate_id]));
  }
  if (!d.codec || !wos_xma_frame(d.codec, bits, int(count), d.pcm[0], d.pcm[1])) {
    g_broken.fetch_add(1, std::memory_order_relaxed);
    std::memset(d.pcm, 0, sizeof d.pcm);
  }
#else
  (void)bits, (void)count, (void)kRates;
#endif
  d.channels = channels;
  d.rate = rate_id;
}

// Decodes the next frame of the input into d.pcm. False when there is none.
bool next_frame(std::uint8_t* base, Decoder& d, Context& c) {
  thread_local std::uint8_t bits[kPacketBytes * 2 + 128];
  for (;;) {
    int current = int(c.get(kCurrent));
    if (!c.get(kValid[current])) {
      if (!c.get(kValid[current ^ 1])) return false;
      current ^= 1;  // the game refilled the other one only
      c.set(kCurrent, std::uint32_t(current));
      c.set(kReadOffset, kHeaderBits);
    }
    Input in;
    for (int i = 0; i < 2; ++i) {
      in.valid[i] = c.get(kValid[i]) && c.w[kInputPointer[i]] && c.get(kPackets[i]);
      in.packets[i] = c.get(kPackets[i]);
      in.data[i] = base + wos_gpu_virt(c.w[kInputPointer[i]] & 0x1FFFFFFFu);
    }
    // Leaves the current buffer for good.
    auto finish = [&](std::uint32_t offset) {
      c.set(kValid[current], 0);
      c.set(kCurrent, std::uint32_t(current ^ 1));
      c.set(kReadOffset, offset);
      d.starved = 0;
    };
    const std::uint32_t offset = c.get(kReadOffset);
    Place at{current, offset / kPacketBits, offset % kPacketBits};
    if (at.bit <= kHeaderBits && at.packet == 0 && d.carry) {
      at.packet = d.carry < in.packets[current] ? d.carry : 0;
    }
    d.carry = 0;
    if (!in.valid[current] || at.packet >= in.packets[current]) {
      finish(kHeaderBits);
      continue;
    }
    auto go_to = [&](const Place& to) {
      const std::uint32_t o = to.packet * kPacketBits + to.bit;
      if (to.buffer != current) finish(o);
      else c.set(kReadOffset, o);
    };
    // To the first frame of the packet after `from`.
    auto go_to_next_packet = [&](Place from) {
      std::uint32_t carry = 0;
      if (!next_packet(in, from, carry)) {
        finish(kHeaderBits);
        d.carry = carry;
      } else {
        go_to(from);
      }
    };
    if (at.bit <= kHeaderBits) {  // the start of a packet: its first frame
      const std::uint32_t first = first_frame(packet_header(in, at));
      if (first + kHeaderBits >= kPacketBits) {
        go_to_next_packet(at);
        continue;
      }
      at.bit = kHeaderBits + first;
    }
    const Place start = at;
    const std::uint32_t begins = start.packet * kPacketBits + start.bit;
    bool whole = gather(in, at, kLengthBits, bits, 0);
    const std::uint32_t length = whole ? (std::uint32_t(bits[0]) << 7) | (bits[1] >> 1) : 0;
    if (whole && (length == kNoFrame || length <= kLengthBits)) {  // the rest of the packet is padding
      go_to_next_packet(start);
      continue;
    }
    whole = whole && gather(in, at, length - kLengthBits, bits, kLengthBits);
    if (!whole) {
      // The end of the frame is in a buffer the game has yet to give. One that
      // never comes (a cut sound) must not hold the voice for ever.
      if (++d.starved < 200) return false;
      g_dropped.fetch_add(1);
      finish(kHeaderBits);
      continue;
    }
    d.starved = 0;
    std::memset(bits + (length + 7) / 8, 0, 64);
    decode_bits(d, c.get(kStereo) ? 2 : 1, c.get(kSampleRate), bits, length);
    d.next = std::min(d.skip, kSubframes);
    d.end = kSubframes;
    d.skip = 0;
    const std::uint32_t loops = c.get(kLoopCount), loop_end = c.get(kLoopEnd);
    if (loops && loop_end && begins >= loop_end) {
      d.end = std::min(c.get(kLoopSubframeEnd) + 1, kSubframes);
      d.skip = c.get(kLoopSubframeSkip);
      if (loops != 255) c.set(kLoopCount, loops - 1);
      c.set(kReadOffset, std::max(c.get(kLoopStart), kHeaderBits));
    } else if ((bits[(length - 1) >> 3] >> (7 - ((length - 1) & 7u))) & 1u) {
      go_to(at);  // the last bit of a frame: another follows in this packet
    } else {
      go_to_next_packet(start);
    }
    return true;
  }
}

void kick(std::uint8_t* base, std::uint32_t index) {
  if (index >= kContexts || !g_array) return;
  g_kicks.fetch_add(1, std::memory_order_relaxed);
  Decoder& d = g_decoders[index];
  std::lock_guard<std::mutex> lock(d.lock);
  const std::uint32_t at = g_array + index * kContextBytes;
  Context c;
  for (int i = 0; i < 16; ++i) c.w[i] = rd32(base, at + 4 * i);
  if (!c.get(kOutValid) || !c.w[kOutputPointer]) return;
  const std::uint32_t blocks = c.get(kOutBlocks), read = c.get(kOutRead);
  std::uint32_t write = c.get(kOutWrite);
  if (!blocks || write >= blocks) return;
  std::uint8_t* out = base + wos_gpu_virt(c.w[kOutputPointer] & 0x1FFFFFFFu);
  std::uint32_t room = (read + blocks - write) % blocks;
  if (!room) room = blocks;  // valid and level: empty
  const std::uint32_t channels = c.get(kStereo) ? 2 : 1;  // also blocks of 256 bytes per subframe
  while (room >= channels) {
    while (d.next >= d.end)
      if (!next_frame(base, d, c)) goto done;
    for (std::uint32_t i = 0; i < kSubframeSamples * channels; ++i) {
      const float s = d.pcm[i % channels][d.next * kSubframeSamples + i / channels];
      const int v = std::clamp(int(s * 32767.0f), -32768, 32767);
      std::uint8_t* p = out + ((write * 256 + i * 2) % (blocks * 256));
      p[0] = std::uint8_t(v >> 8);
      p[1] = std::uint8_t(v);
    }
    ++d.next;
    write = (write + channels) % blocks;
    room -= channels;
  }
done:
  c.set(kOutWrite, write);
  if (!room) c.set(kOutValid, 0);  // full: the game reads and sets it again
  for (int i = 0; i < 5; ++i) wr32(base, at + 4 * i, c.w[i]);
}

void clear(std::uint32_t index) {
  if (index >= kContexts) return;
  Decoder& d = g_decoders[index];
  std::lock_guard<std::mutex> lock(d.lock);
  d.next = d.end = d.skip = d.carry = d.starved = 0;
#if defined(WOS_XMA)
  if (d.codec) wos_xma_reset(d.codec);
#endif
}

// The library's object: stream count, flags, and 96 bytes per stream (the
// context's index at +80).
template <typename F>
void each_context(std::uint8_t* base, std::uint32_t playback, F&& f) {
  const std::uint32_t count = rd32(base, playback), streams = rd32(base, playback + 8);
  for (std::uint32_t i = 0; i < count && i < kContexts; ++i) {
    const std::uint32_t at = streams + 96 * i + 80;
    f((std::uint32_t(base[at]) << 8) | base[at + 1]);
  }
}

}  // namespace

// XMACreateContext(u32* context)
WOS_IMPORT(XMACreateContext) {
  const std::uint32_t out = ctx.r3.u32, array = context_array(base);
  std::uint32_t index = 0;
  {
    std::lock_guard<std::mutex> lock(g_array_lock);
    while (index < kContexts && g_used[index]) ++index;
    if (index < kContexts) g_used[index] = true;
  }
  if (index == kContexts || !out) {
    ctx.r3.u64 = 0x8007000Eu;  // E_OUTOFMEMORY
    return;
  }
  std::memset(base + array + index * kContextBytes, 0, kContextBytes);
  clear(index);
  wr32(base, out, array + index * kContextBytes);
  ctx.r3.u64 = 0;
}

// XMAReleaseContext(u32 context)
WOS_IMPORT(XMAReleaseContext) {
  (void)base;
  std::lock_guard<std::mutex> lock(g_array_lock);
  const std::uint32_t index = (ctx.r3.u32 - g_array) / kContextBytes;
  if (g_array && index < kContexts) g_used[index] = false;
  ctx.r3.u64 = 0;
}

// The library reads where the contexts are, once.
extern "C" PPC_FUNC(__imp__sub_829F54B8);
PPC_FUNC(sub_829F54B8) {
  context_array(base);
  __imp__sub_829F54B8(ctx, base);
}
// Creates a playback object's contexts and clears them.
extern "C" PPC_FUNC(__imp__sub_829F6090);
PPC_FUNC(sub_829F6090) {
  const std::uint32_t playback = ctx.r3.u32;
  __imp__sub_829F6090(ctx, base);
  each_context(base, playback, [](std::uint32_t i) { clear(i); });
}
// Hands changed contexts to the hardware and kicks them.
extern "C" PPC_FUNC(__imp__sub_829F6408);
PPC_FUNC(sub_829F6408) {
  const std::uint32_t playback = ctx.r3.u32;
  __imp__sub_829F6408(ctx, base);
  // WOS_NO_XMA=1: contexts that never decode, as before there was a decoder (tests).
  static const bool off = std::getenv("WOS_NO_XMA") != nullptr;
  if (off) return;
  each_context(base, playback, [base](std::uint32_t i) { kick(base, i); });
}

void wos_xma_report() {
  std::fprintf(stderr, "[sound] xma: %llu kicks, %llu frames, %llu broken, %llu cut\n",
               (unsigned long long)g_kicks.load(), (unsigned long long)g_frames.load(),
               (unsigned long long)g_broken.load(), (unsigned long long)g_dropped.load());
}
