// SPDX-License-Identifier: MIT
// Audio driver. The game's sound engine runs off the render-driver callback:
// every audio frame (256 samples at 48 kHz, about 5.3 ms) the system calls the
// client's callback, and the client submits a frame of six channels with
// XAudioSubmitRenderDriverFrame. Without the callback the sound thread never
// drains its message queue and the loading screen never ends.
// On Windows and Xbox the frames, mixed to stereo, go to XAudio2, whose queue
// sets the pace. Without a sound device (or with WOS_NO_SOUND=1) a timer does and
// they are dropped. WOS_SOUND_DUMP=file.raw writes them too: float stereo, 48 kHz.
// Written from public descriptions of the Xbox 360 audio interface; no
// Microsoft or game code.
#include "wos_sleep.h"
#include "kernel_common.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <thread>
#include <vector>
#include <cstdlib>
#include <cstring>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <xaudio2.h>
#endif

using namespace wos_kernel;
void wos_xma_report();

namespace {

struct Client {
  std::uint32_t callback = 0;
  std::uint32_t arg_ptr = 0;  // guest dword holding the client's argument
  bool active = false;
#if defined(_WIN32)
  IXAudio2SourceVoice* voice = nullptr;
#endif
  std::uint64_t submitted = 0;
};

constexpr std::uint32_t kFrameSamples = 256;
constexpr unsigned kQueued = 6;    // frames ahead of the device: 32 ms
constexpr unsigned kBuffers = 16;  // of each voice, used in turn; more than are ever queued

std::mutex g_m;
std::vector<Client> g_clients;
std::atomic<std::uint64_t> g_callbacks{0}, g_frames{0}, g_started_calls{0}, g_missing{0};
std::atomic<bool> g_started{false};
std::uint8_t* g_base_audio = nullptr;

#if defined(_WIN32)
IXAudio2* g_xaudio = nullptr;
HANDLE g_played = nullptr;  // a buffer ended

struct VoiceEvents : IXAudio2VoiceCallback {
  void STDMETHODCALLTYPE OnVoiceProcessingPassStart(UINT32) override {}
  void STDMETHODCALLTYPE OnVoiceProcessingPassEnd() override {}
  void STDMETHODCALLTYPE OnStreamEnd() override {}
  void STDMETHODCALLTYPE OnBufferStart(void*) override {}
  void STDMETHODCALLTYPE OnBufferEnd(void*) override { SetEvent(g_played); }
  void STDMETHODCALLTYPE OnLoopEnd(void*) override {}
  void STDMETHODCALLTYPE OnVoiceError(void*, HRESULT) override {}
} g_voice_events;

bool open_device() {
  if (std::getenv("WOS_NO_SOUND")) return false;
  CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  g_played = CreateEventW(nullptr, FALSE, FALSE, nullptr);
  IXAudio2MasteringVoice* master = nullptr;
  HRESULT hr = XAudio2Create(&g_xaudio, 0, XAUDIO2_DEFAULT_PROCESSOR);
  if (SUCCEEDED(hr)) hr = g_xaudio->CreateMasteringVoice(&master, 2, 48000, 0, nullptr, nullptr, AudioCategory_GameMedia);
  if (FAILED(hr)) {
    std::fprintf(stderr, "[sound] no device (0x%08lX): the game goes on without sound\n", static_cast<unsigned long>(hr));
    g_xaudio = nullptr;
    return false;
  }
  return true;
}

IXAudio2SourceVoice* open_voice() {
  WAVEFORMATEX f{};
  f.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
  f.nChannels = 2;
  f.nSamplesPerSec = 48000;
  f.wBitsPerSample = 32;
  f.nBlockAlign = 8;
  f.nAvgBytesPerSec = 48000 * 8;
  IXAudio2SourceVoice* v = nullptr;
  if (FAILED(g_xaudio->CreateSourceVoice(&v, &f, 0, 1.0f, &g_voice_events, nullptr, nullptr))) return nullptr;
  v->Start(0, 0);
  return v;
}
#endif

void audio_thread() {
  PPCContext ctx{};
  ctx.fpscr.loadFromHost();
  const std::uint32_t stack = guest_alloc(0x40000u, 0x1000u);
  const std::uint32_t pcr = guest_alloc(0x1000u, 0x1000u);
  wos_kernel_init_pcr(pcr, "audio");
  bool device = false;
#if defined(_WIN32)
  device = open_device();
  SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
  auto report = std::chrono::steady_clock::now() + std::chrono::seconds(20);
#endif
  auto next = std::chrono::steady_clock::now();
  std::uint64_t late = 0;
  for (;;) {
    bool called = false;
    std::vector<Client> clients;
    {
      std::lock_guard<std::mutex> lock(g_m);
#if defined(_WIN32)
      if (device)
        for (Client& c : g_clients)
          if (c.active && !c.voice) c.voice = open_voice();
#endif
      clients = g_clients;
    }
    for (const Client& c : clients) {
      if (!c.active) continue;
#if defined(_WIN32)
      if (c.voice) {
        XAUDIO2_VOICE_STATE state{};
        c.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (state.BuffersQueued >= kQueued) continue;
        if (state.BuffersQueued == 0 && c.submitted) ++late;
      }
#endif
      PPCFunc* fn = PPC_LOOKUP_FUNC(g_base_audio, c.callback);
      if (!fn) {
        g_missing.fetch_add(1);
        continue;
      }
      g_started_calls.fetch_add(1);
      ctx.r1.u64 = stack + 0x40000u - 0x100;
      ctx.r13.u64 = pcr;
      ctx.r3.u64 = c.arg_ptr;
      const std::uint64_t before = g_frames.load();
      fn(ctx, g_base_audio);
      g_callbacks.fetch_add(1);
      called = called || g_frames.load() != before;
    }
#if defined(_WIN32)
    if (device) {
      if (std::chrono::steady_clock::now() >= report) {
        report += std::chrono::seconds(20);
        std::fprintf(stderr, "[sound] %llu frames played, %llu times out of sound\n",
                     static_cast<unsigned long long>(g_frames.load()), static_cast<unsigned long long>(late));
        wos_xma_report();
      }
      if (called) continue;  // fill the queue
      WaitForSingleObject(g_played, 5);
      continue;
    }
#endif
    next += std::chrono::microseconds(5333);
    wos_sleep_until(next);
  }
}

// One frame: six channels one after another, 256 big-endian floats each (front
// left, front right, centre, low, back left, back right), to stereo.
void play_frame(std::uint8_t* base, std::uint32_t index, std::uint32_t samples) {
  static const char* dump = std::getenv("WOS_SOUND_DUMP");
  float out[kFrameSamples * 2];
  auto at = [&](std::uint32_t channel, std::uint32_t i) {
    const std::uint32_t v = rd32(base, samples + 4 * (channel * kFrameSamples + i));
    float f;
    std::memcpy(&f, &v, 4);
    return f;
  };
  for (std::uint32_t i = 0; i < kFrameSamples; ++i) {
    const float both = 0.7071f * at(2, i) + 0.5f * at(3, i);
    out[2 * i] = at(0, i) + both + 0.7071f * at(4, i);
    out[2 * i + 1] = at(1, i) + both + 0.7071f * at(5, i);
  }
  if (dump) {
    static std::FILE* f = std::fopen(dump, "wb");
    if (f) std::fwrite(out, 1, sizeof out, f);
  }
#if defined(_WIN32)
  std::lock_guard<std::mutex> lock(g_m);
  if (index >= g_clients.size() || !g_clients[index].voice) return;
  Client& c = g_clients[index];
  static std::vector<std::vector<float>> buffers;  // per client: kBuffers frames
  if (buffers.size() <= index) buffers.resize(index + 1);
  if (buffers[index].empty()) buffers[index].resize(std::size_t(kBuffers) * kFrameSamples * 2);
  XAUDIO2_VOICE_STATE state{};
  c.voice->GetState(&state, XAUDIO2_VOICE_NOSAMPLESPLAYED);
  if (state.BuffersQueued >= kBuffers - 1) return;
  float* to = buffers[index].data() + (c.submitted++ % kBuffers) * kFrameSamples * 2;
  std::memcpy(to, out, sizeof out);
  XAUDIO2_BUFFER b{};
  b.AudioBytes = sizeof out;
  b.pAudioData = reinterpret_cast<const BYTE*>(to);
  c.voice->SubmitSourceBuffer(&b, nullptr);
#endif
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
  if (ctx.r4.u32) play_frame(base, ctx.r3.u32 & 0xFFFFu, ctx.r4.u32);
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
