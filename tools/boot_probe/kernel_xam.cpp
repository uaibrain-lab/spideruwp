// SPDX-License-Identifier: MIT
// Profile and XMA imports for the boot probe. The probe plays a console with
// one local (offline) profile signed in on controller 0 and no saved title
// settings, which is what a fresh console with a new profile shows a game.
// XMA contexts are plain zeroed blocks: nothing decodes audio. Written from
// public descriptions of the Xbox 360 interfaces; no Microsoft or game code.
#include "kernel_common.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <cstdlib>
#include <vector>
#include <chrono>
#include <thread>

using namespace wos_kernel;

namespace {
constexpr std::uint32_t kErrorSuccess = 0, kErrorInsufficientBuffer = 122, kErrorIoPending = 997;
constexpr std::uint32_t kErrorNoSuchUser = 0x525;
constexpr std::uint64_t kOfflineXuid = 0xE000000000000001ull;  // offline XUIDs start with 0xE
constexpr std::uint32_t kSettingSize = 40;  // XUSER_PROFILE_SETTING

// Arguments past the eighth are on the caller's stack.
std::uint32_t stack_arg(const std::uint8_t* base, const PPCContext& ctx, unsigned index) {
  return rd32(base, ctx.r1.u32 + 0x54 + (index - 8) * 8);
}

// Fills an XOVERLAPPED as completed with `result` and signals its event.
void complete_overlapped(std::uint8_t* base, std::uint32_t ov, std::uint32_t result, std::uint32_t length) {
  wr32(base, ov + 0, result);
  wr32(base, ov + 4, length);
  wr32(base, ov + 24, 0);  // extended error
  if (const std::uint32_t event = rd32(base, ov + 12)) wos_kernel_signal_handle(event);
}
}  // namespace

// u32 XamUserGetSigninState(u32 user): 1 = signed in locally.
WOS_IMPORT(XamUserGetSigninState) {
  (void)base;
  ctx.r3.u64 = ctx.r3.u32 == 0 ? 1 : 0;
}

// u32 XamUserGetXUID(u32 user, u32 type_mask, u64* xuid)
WOS_IMPORT(XamUserGetXUID) {
  if (ctx.r3.u32 != 0) {
    ctx.r3.u64 = kErrorNoSuchUser;
    return;
  }
  if (ctx.r5.u32) wr64(base, ctx.r5.u32, kOfflineXuid);
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XamUserGetName(u32 user, char* buffer, u32 length)
WOS_IMPORT(XamUserGetName) {
  const std::uint32_t buf = ctx.r4.u32, len = ctx.r5.u32;
  if (ctx.r3.u32 != 0) {
    ctx.r3.u64 = kErrorNoSuchUser;
    return;
  }
  static const char kName[] = "Player";
  if (buf && len) {
    const std::uint32_t n = std::min<std::uint32_t>(len - 1, sizeof kName - 1);
    std::memcpy(base + buf, kName, n);
    base[buf + n] = 0;
  }
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XamUserReadProfileSettings(u32 title, u32 user, u32 xuid_count, u64* xuids,
//     u32 setting_count, u32* setting_ids, u32* buffer_size, void* buffer,
//     XOVERLAPPED* overlapped). Every setting comes back with no stored value.
WOS_IMPORT(XamUserReadProfileSettings) {
  const std::uint32_t xuid_count = ctx.r5.u32, count = ctx.r7.u32, ids = ctx.r8.u32;
  const std::uint32_t psize = ctx.r9.u32, buf = ctx.r10.u32;
  const std::uint32_t ov = stack_arg(base, ctx, 8);
  const std::uint32_t users = xuid_count ? xuid_count : 1;
  const std::uint32_t needed = 8 + users * count * kSettingSize;
  if (!psize) {
    ctx.r3.u64 = 87;  // ERROR_INVALID_PARAMETER
    return;
  }
  if (!buf || rd32(base, psize) < needed) {
    wr32(base, psize, needed);
    ctx.r3.u64 = kErrorInsufficientBuffer;
    return;
  }
  const std::uint32_t settings = buf + 8;
  wr32(base, buf, users * count);
  wr32(base, buf + 4, settings);
  for (std::uint32_t u = 0; u < users; ++u) {
    for (std::uint32_t i = 0; i < count; ++i) {
      const std::uint32_t id = rd32(base, ids + i * 4);
      const std::uint32_t s = settings + (u * count + i) * kSettingSize;
      std::memset(base + s, 0, kSettingSize);
      const std::uint8_t type = static_cast<std::uint8_t>((id >> 28) & 0xF);
      wr32(base, s + 0, type == 6 ? 0 : 1);  // binary blobs: not set; others: default
      if (xuid_count) wr64(base, s + 8, rd64(base, ctx.r6.u32 + u * 8));
      else wr32(base, s + 8, ctx.r4.u32);
      wr32(base, s + 16, id);
      base[s + 24] = type;
    }
  }
  if (ov) {
    complete_overlapped(base, ov, kErrorSuccess, 0);
    ctx.r3.u64 = kErrorIoPending;
    return;
  }
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XMACreateContext(u32* context): a zeroed hardware context block.
WOS_IMPORT(XMACreateContext) {
  const std::uint32_t out = ctx.r3.u32;
  const std::uint32_t c = guest_alloc(64u, 64u);
  if (!c || !out) {
    ctx.r3.u64 = 0x8007000Eu;  // E_OUTOFMEMORY
    return;
  }
  std::memset(base + c, 0, 64);
  wr32(base, out, c);
  ctx.r3.u64 = 0;
  // WOS_XMA_WATCH=1: show what the game puts in its XMA contexts every 5 s.
  static const bool watch = std::getenv("WOS_XMA_WATCH") != nullptr;
  if (watch) {
    static std::mutex m;
    static std::vector<std::uint32_t> contexts;
    static bool started = false;
    std::lock_guard<std::mutex> lock(m);
    contexts.push_back(c);
    if (!started) {
      started = true;
      std::thread([base] {
        for (;;) {
          std::this_thread::sleep_for(std::chrono::seconds(5));
          std::lock_guard<std::mutex> lock(m);
          unsigned active = 0;
          for (std::uint32_t x : contexts) {
            bool any = false;
            for (int i = 0; i < 16; ++i) any |= rd32(base, x + 4 * i) != 0;
            if (!any) continue;
            if (++active > 6) continue;
            std::fprintf(stderr, "[xma] %08X:", x);
            for (int i = 0; i < 10; ++i) std::fprintf(stderr, " %08X", rd32(base, x + 4 * i));
            std::fprintf(stderr, "\n");
          }
          std::fprintf(stderr, "[xma] %zu contexts, %u in use\n", contexts.size(), active);
        }
      }).detach();
    }
  }
}

// void XMAReleaseContext(u32 context)
WOS_IMPORT(XMAReleaseContext) {
  (void)base;
  ctx.r3.u64 = 0;
}

// System UI. Nothing is drawn: each dialog completes at once as if the
// player answered it. The storage device selector picks the hard drive
// (device 1); a message box returns its focused button.
// u32 XamShowDeviceSelectorUI(u32 user, u32 content_type, u32 content_flags,
//     u64 bytes_requested, u32* device_id, XOVERLAPPED* overlapped)
WOS_IMPORT(XamShowDeviceSelectorUI) {
  const std::uint32_t pdevice = ctx.r7.u32, ov = ctx.r8.u32;
  if (pdevice) wr32(base, pdevice, 1);
  if (ov) {
    complete_overlapped(base, ov, kErrorSuccess, 0);
    ctx.r3.u64 = kErrorIoPending;
    return;
  }
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XamShowMessageBoxUI(u32 user, wchar* title, wchar* text, u32 buttons,
//     wchar** labels, u32 focus, u32 flags, MESSAGEBOX_RESULT* result,
//     XOVERLAPPED* overlapped)
WOS_IMPORT(XamShowMessageBoxUI) {
  const std::uint32_t count = ctx.r6.u32, focus = ctx.r8.u32, presult = ctx.r10.u32;
  const std::uint32_t ov = stack_arg(base, ctx, 8);
  const std::uint32_t text = ctx.r5.u32;
  std::string msg;
  for (std::uint32_t i = 0; text && i < 200; ++i) {
    const std::uint16_t c = static_cast<std::uint16_t>((base[text + 2 * i] << 8) | base[text + 2 * i + 1]);
    if (!c) break;
    msg += (c >= 0x20 && c < 0x7F) ? static_cast<char>(c) : '?';
  }
  std::fprintf(stderr, "[xam] message box (%u buttons, focus %u): %s\n", count, focus, msg.c_str());
  if (presult) wr32(base, presult, count ? std::min(focus, count - 1) : 0);
  if (ov) {
    complete_overlapped(base, ov, kErrorSuccess, 0);
    ctx.r3.u64 = kErrorIoPending;
    return;
  }
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XamAlloc(u32 flags, u32 size, void** out)
WOS_IMPORT(XamAlloc) {
  const std::uint32_t size = ctx.r4.u32, out = ctx.r5.u32;
  const std::uint32_t p = guest_alloc(size ? size : 1u, 16u);
  if (!p || !out) {
    ctx.r3.u64 = 0x8007000Eu;  // E_OUTOFMEMORY
    return;
  }
  std::memset(base + p, 0, size);
  wr32(base, out, p);
  ctx.r3.u64 = 0;
}

// Saved content: the hard drive is empty, so every enumeration ends at once.
// u32 XamContentGetDeviceData(u32 device, XDEVICE_DATA* data)
WOS_IMPORT(XamContentGetDeviceData) {
  const std::uint32_t device = ctx.r3.u32, data = ctx.r4.u32;
  if (device != 1) {
    ctx.r3.u64 = 0x48F;  // ERROR_DEVICE_NOT_CONNECTED
    return;
  }
  if (data) {
    std::memset(base + data, 0, 0x50);
    wr32(base, data + 0, device);
    wr32(base, data + 4, 1);                           // hard drive
    wr64(base, data + 8, 20ull * 1024 * 1024 * 1024);  // 20 GB
    wr64(base, data + 16, 16ull * 1024 * 1024 * 1024);
    static const char kName[] = "Hard Drive";
    for (std::uint32_t i = 0; kName[i]; ++i) base[data + 24 + 2 * i + 1] = static_cast<std::uint8_t>(kName[i]);
  }
  ctx.r3.u64 = 0;
}

// u32 XamContentCreateEnumerator(u32 user, u32 device, u32 type, u32 flags,
//     u32 items_per_call, u32* buffer_size, HANDLE* handle)
WOS_IMPORT(XamContentCreateEnumerator) {
  const std::uint32_t items = ctx.r7.u32, psize = ctx.r8.u32, phandle = ctx.r9.u32;
  if (psize) wr32(base, psize, (items ? items : 1u) * 0x134u);  // XCONTENT_DATA
  if (phandle) wr32(base, phandle, 0xE0000000u | (guest_alloc(4u, 4u) >> 2));
  ctx.r3.u64 = 0;
}

// u32 XamEnumerate(HANDLE, u32 flags, void* buffer, u32 size, u32* returned,
//     XOVERLAPPED* overlapped): nothing to enumerate.
WOS_IMPORT(XamEnumerate) {
  const std::uint32_t preturned = ctx.r7.u32, ov = ctx.r8.u32;
  constexpr std::uint32_t kErrorNoMoreFiles = 18;
  if (preturned) wr32(base, preturned, 0);
  if (ov) {
    complete_overlapped(base, ov, kErrorNoMoreFiles, 0);
    ctx.r3.u64 = kErrorIoPending;
    return;
  }
  ctx.r3.u64 = kErrorNoMoreFiles;
}

// Enumerator handles that a title builds for its own XMsg enumerations: a
// handle with a private block of extra_size bytes the title fills in.
namespace {
std::mutex g_enum_m;
std::map<std::uint32_t, std::uint32_t> g_enum_private;  // handle -> private block
std::uint32_t g_next_enum = 0xE1000000u;
}  // namespace

// u32 XamCreateEnumeratorHandle(u32 user, u32 app_id, u32 open_msg, u32 close_msg,
//     u32 extra_size, u32 item_count, u32 flags, HANDLE* out)
WOS_IMPORT(XamCreateEnumeratorHandle) {
  const std::uint32_t extra = ctx.r7.u32, out = ctx.r10.u32;
  const std::uint32_t block = guest_alloc(extra ? extra : 4u, 16u);
  if (!block || !out) {
    ctx.r3.u64 = 0x8007000Eu;
    return;
  }
  std::memset(base + block, 0, extra ? extra : 4u);
  std::lock_guard<std::mutex> lock(g_enum_m);
  const std::uint32_t h = g_next_enum += 4;
  g_enum_private[h] = block;
  wr32(base, out, h);
  ctx.r3.u64 = 0;
}

// u32 XamGetPrivateEnumStructureFromHandle(HANDLE, void** out)
WOS_IMPORT(XamGetPrivateEnumStructureFromHandle) {
  const std::uint32_t h = ctx.r3.u32, out = ctx.r4.u32;
  std::lock_guard<std::mutex> lock(g_enum_m);
  auto it = g_enum_private.find(h);
  if (it == g_enum_private.end() || !out) {
    ctx.r3.u64 = 6;  // ERROR_INVALID_HANDLE
    return;
  }
  wr32(base, out, it->second);
  ctx.r3.u64 = 0;
}
