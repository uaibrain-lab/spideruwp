// SPDX-License-Identifier: MIT
// Null audio driver for the boot probe. The game's sound engine runs off the
// render-driver callback: every audio frame (256 samples at 48 kHz, about
// 5.3 ms) the system calls the client's callback, and the client submits a
// frame with XAudioSubmitRenderDriverFrame. Without the callback the sound
// thread never drains its message queue and the loading screen never ends.
// Samples are accepted and dropped. Written from public descriptions of the
// Xbox 360 audio interface; no Microsoft or game code.
#include "wos_sleep.h"
#include "kernel_common.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>

using namespace wos_kernel;

namespace {

struct Client {
  std::uint32_t callback = 0;
  std::uint32_t arg_ptr = 0;  // guest dword holding the client's argument
  bool active = false;
};

std::mutex g_m;
std::vector<Client> g_clients;
std::atomic<std::uint64_t> g_callbacks{0}, g_frames{0}, g_started_calls{0}, g_missing{0};
std::atomic<bool> g_started{false};
std::uint8_t* g_base_audio = nullptr;

void audio_thread() {
  PPCContext ctx{};
  ctx.fpscr.loadFromHost();
  const std::uint32_t stack = guest_alloc(0x40000u, 0x1000u);
  const std::uint32_t pcr = guest_alloc(0x1000u, 0x1000u);
  wos_kernel_init_pcr(pcr, "audio");
  auto next = std::chrono::steady_clock::now();
  for (;;) {
    next += std::chrono::microseconds(5333);
    wos_sleep_until(next);
    std::vector<Client> clients;
    {
      std::lock_guard<std::mutex> lock(g_m);
      clients = g_clients;
    }
    for (const Client& c : clients) {
      if (!c.active) continue;
      PPCFunc* fn = PPC_LOOKUP_FUNC(g_base_audio, c.callback);
      if (!fn) {
        g_missing.fetch_add(1);
        continue;
      }
      g_started_calls.fetch_add(1);
      ctx.r1.u64 = stack + 0x40000u - 0x100;
      ctx.r13.u64 = pcr;
      ctx.r3.u64 = c.arg_ptr;
      fn(ctx, g_base_audio);
      g_callbacks.fetch_add(1);
    }
  }
}

}  // namespace

// DWORD XAudioRegisterRenderDriverClient(DWORD* callback /* {fn, arg} */,
//                                        DWORD* driver)
WOS_IMPORT(XAudioRegisterRenderDriverClient) {
  wos_kernel_trace("XAudioRegisterRenderDriverClient");
  const std::uint32_t cb = ctx.r3.u32, out = ctx.r4.u32;
  if (!cb || !out) {
    ctx.r3.u64 = 0x80070057u;  // E_INVALIDARG
    return;
  }
  Client c;
  c.callback = rd32(base, cb);
  c.arg_ptr = guest_alloc(4u, 4u);
  wr32(base, c.arg_ptr, rd32(base, cb + 4));
  c.active = true;
  std::uint32_t index;
  {
    std::lock_guard<std::mutex> lock(g_m);
    index = static_cast<std::uint32_t>(g_clients.size());
    g_clients.push_back(c);
  }
  wr32(base, out, 0x41550000u | (index & 0xFFFFu));
  g_base_audio = base;
  if (!g_started.exchange(true)) std::thread(audio_thread).detach();
  ctx.r3.u64 = 0;
}

// DWORD XAudioUnregisterRenderDriverClient(DWORD driver)
WOS_IMPORT(XAudioUnregisterRenderDriverClient) {
  (void)base;
  const std::uint32_t index = ctx.r3.u32 & 0xFFFFu;
  std::lock_guard<std::mutex> lock(g_m);
  if (index < g_clients.size()) g_clients[index].active = false;
  ctx.r3.u64 = 0;
}

// DWORD XAudioSubmitRenderDriverFrame(DWORD driver, float* samples)
WOS_IMPORT(XAudioSubmitRenderDriverFrame) {
  (void)base;
  g_frames.fetch_add(1);
  ctx.r3.u64 = 0;
}

// DWORD XAudioGetVoiceCategoryVolumeChangeMask(driver, DWORD* mask): no category
// changed. The game walks the categories set in the mask and calls their
// callbacks, so an unwritten mask (stack garbage) sends it through random
// callback slots.
WOS_IMPORT(XAudioGetVoiceCategoryVolumeChangeMask) {
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, 0);
  ctx.r3.u64 = 0;
}

// DWORD XAudioGetVoiceCategoryVolume(DWORD category, float* volume): full volume.
WOS_IMPORT(XAudioGetVoiceCategoryVolume) {
  if (ctx.r4.u32) wr32(base, ctx.r4.u32, 0x3F800000u);
  ctx.r3.u64 = 0;
}

// DWORD XAudioGetSpeakerConfig(DWORD* config): stereo.
WOS_IMPORT(XAudioGetSpeakerConfig) {
  if (ctx.r3.u32) wr32(base, ctx.r3.u32, 0x00010001u);
  ctx.r3.u64 = 0;
}

void wos_audio_report() {
  {
    std::lock_guard<std::mutex> lock(g_m);
    for (const Client& c : g_clients)
      std::fprintf(stderr, "audio: client callback 0x%08X arg 0x%08X%s\n", c.callback,
                   g_base_audio ? rd32(g_base_audio, c.arg_ptr) : 0, c.active ? "" : " (unregistered)");
  }
  std::fprintf(stderr, "audio: callbacks %llu (started %llu, unresolved %llu), frames submitted %llu\n",
               static_cast<unsigned long long>(g_callbacks.load()),
               static_cast<unsigned long long>(g_started_calls.load()),
               static_cast<unsigned long long>(g_missing.load()),
               static_cast<unsigned long long>(g_frames.load()));
}
