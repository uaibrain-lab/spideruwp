// SPDX-License-Identifier: MIT
// Saved content: the game's saves are folders of the operator's save folder
// (wos_save_root), one per save, with the game's files and "@content", the
// XCONTENT_DATA the game described it with. Written from public descriptions
// of the Xbox 360 interfaces; no Microsoft or game code.
//
// A console may lose power in the middle of a save. A save that replaces
// another is written to "@new <name>" and takes its place only when the game
// closes it, so one complete save always exists.
#include "host_files.h"
#include "kernel_common.h"
#include "save_mounts.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using namespace wos_kernel;
namespace fs = std::filesystem;

namespace {
constexpr std::uint32_t kErrorSuccess = 0, kErrorFileNotFound = 2, kErrorPathNotFound = 3, kErrorAccessDenied = 5,
                        kErrorNoMoreFiles = 18, kErrorInvalidParameter = 87, kErrorAlreadyExists = 183,
                        kErrorIoPending = 997, kErrorNotConnected = 0x48F, kErrorFunctionFailed = 1627;
// XCONTENT_DATA: +0 device, +4 type, +8 display name (128 UTF-16), +0x108 file name (42).
constexpr std::uint32_t kContentSize = 0x134, kFileNameAt = 0x108, kFileNameSize = 42;
using Content = std::array<std::uint8_t, kContentSize>;

struct Save {
  std::string name;
  bool replaces = false;  // written beside the old one
};
std::mutex g_m;
std::map<std::string, Save> g_open;  // by root name
struct Enumeration {
  std::vector<Content> items;
  std::size_t next = 0;
};
std::map<std::uint32_t, Enumeration> g_enumerations;

fs::path current(const std::string& name) { return wos_save_root() / name; }
fs::path fresh(const std::string& name) { return wos_save_root() / ("@new " + name); }
fs::path old(const std::string& name) { return wos_save_root() / ("@old " + name); }

bool there_is(const fs::path& p) {
  std::error_code ec;
  return fs::exists(p, ec);
}

// Puts a finished new save in the place of the old one.
bool replace(const std::string& name) {
  std::error_code ec;
  fs::remove_all(old(name), ec);
  if (there_is(current(name))) {
    fs::rename(current(name), old(name), ec);
    if (ec) return false;
  }
  fs::rename(fresh(name), current(name), ec);
  if (ec) return false;
  fs::remove_all(old(name), ec);
  return true;
}

// Undoes an interruption: with the old save set aside, the new one was complete.
void recover(const std::string& name) {
  std::error_code ec;
  if (there_is(current(name))) return;
  if (there_is(old(name))) fs::rename(there_is(fresh(name)) ? fresh(name) : old(name), current(name), ec);
}

bool write_content(const fs::path& folder, const std::uint8_t* data) {
  std::FILE* f = wos_save_open(folder / "@content", true);
  if (!f) return false;
  const bool ok = std::fwrite(data, 1, kContentSize, f) == kContentSize;
  wos_save_sync(f);
  return std::fclose(f) == 0 && ok;
}

bool read_content(const fs::path& folder, Content& out) {
  std::FILE* f = wos_save_open(folder / "@content", false);
  if (!f) return false;
  const bool ok = std::fread(out.data(), 1, out.size(), f) == out.size();
  std::fclose(f);
  return ok;
}

std::string file_name(const std::uint8_t* data) {
  const char* n = reinterpret_cast<const char*>(data + kFileNameAt);
  return std::string(n, std::find(n, n + kFileNameSize, '\0'));
}

std::string root_name(const std::uint8_t* base, std::uint32_t p) {
  std::string s;
  for (std::uint32_t i = 0; p && i < 32 && base[p + i]; ++i)
    s += static_cast<char>(std::tolower(static_cast<unsigned char>(base[p + i])));
  if (!s.empty() && s.back() == ':') s.pop_back();
  return s;
}

std::uint32_t be32(const std::uint8_t* p) { return p[0] << 24 | p[1] << 16 | p[2] << 8 | p[3]; }

// Completes a call at once: through its XOVERLAPPED when it has one. A failed
// overlapped call reports "function failed" and the cause as extended error.
std::uint32_t finish(std::uint8_t* base, std::uint32_t ov, std::uint32_t error, std::uint32_t length) {
  if (!ov) return error;
  wr32(base, ov + 4, length);
  wr32(base, ov + 24, error ? 0x80070000u | error : 0);
  wr32(base, ov + 0, error && error != kErrorNoMoreFiles ? kErrorFunctionFailed : error);
  if (const std::uint32_t event = rd32(base, ov + 12)) wos_kernel_signal_handle(event);
  return kErrorIoPending;
}

std::uint32_t open_content(const std::string& root, const std::uint8_t* data, std::uint32_t mode, std::uint32_t* did) {
  const std::string name = file_name(data);
  if (root.empty() || !wos_save_name_ok(name) || mode < 1 || mode > 5) return kErrorInvalidParameter;
  const fs::path saves = wos_save_root();
  if (saves.empty()) return kErrorNotConnected;
  std::error_code ec;
  fs::create_directories(saves, ec);
  recover(name);
  const bool there = there_is(current(name));
  // 1 new, 2 always new, 3 existing, 4 existing or new, 5 empty an existing one
  if (there && mode == 1) return kErrorAlreadyExists;
  if (!there && (mode == 3 || mode == 5)) return kErrorPathNotFound;
  if (g_open.count(root)) return kErrorAlreadyExists;
  for (const auto& [r, s] : g_open)
    if (s.name == name) return kErrorAccessDenied;
  Save save{name, false};
  fs::path folder = current(name);
  if (!there || mode == 2 || mode == 5) {
    save.replaces = true;
    folder = fresh(name);
    fs::remove_all(folder, ec);
    if (!fs::create_directory(folder, ec) || !write_content(folder, data)) return kErrorAccessDenied;
  }
  wos_save_mount(root, folder);
  g_open[root] = save;
  *did = there ? 2 : 1;  // XCONTENT_OPENED_EXISTING, XCONTENT_CREATED_NEW
  return kErrorSuccess;
}
}  // namespace

// u32 XamContentCreateEx(u32 user, char* root, XCONTENT_DATA*, u32 flags,
//     u32* disposition, u32* license, u32 cache_size, u64 content_size, XOVERLAPPED*)
WOS_IMPORT(XamContentCreateEx) {
  wos_kernel_trace("XamContentCreateEx");
  const std::uint32_t pdisposition = ctx.r7.u32, plicense = ctx.r8.u32, ov = rd32(base, ctx.r1.u32 + 0x54);
  const std::string root = root_name(base, ctx.r4.u32);
  std::uint32_t did = 0, error;
  {
    std::lock_guard<std::mutex> lock(g_m);
    error = open_content(root, base + ctx.r5.u32, ctx.r6.u32 & 0xF, &did);
  }
  std::fprintf(stderr, "[xam] save \"%s\" as %s: mode %u, %s (%u)\n", file_name(base + ctx.r5.u32).c_str(), root.c_str(),
               ctx.r6.u32 & 0xF, error ? "failed" : did == 1 ? "created" : "opened", error);
  if (!error) {
    if (pdisposition) wr32(base, pdisposition, did);
    if (plicense) wr32(base, plicense, 0);
  }
  ctx.r3.u64 = finish(base, ov, error, did);
}

// u32 XamContentClose(char* root, XOVERLAPPED*)
WOS_IMPORT(XamContentClose) {
  wos_kernel_trace("XamContentClose");
  const std::string root = root_name(base, ctx.r3.u32);
  std::uint32_t error = kErrorSuccess;
  {
    std::lock_guard<std::mutex> lock(g_m);
    bool wrote = false;
    const auto it = g_open.find(root);
    if (it == g_open.end() || !wos_save_unmount(root, &wrote)) {
      error = kErrorFileNotFound;
    } else {
      const Save save = it->second;
      g_open.erase(it);
      if (save.replaces) {
        // Without a complete write the previous save stays.
        if (!wrote || !replace(save.name)) {
          std::error_code ec;
          recover(save.name);
          fs::remove_all(fresh(save.name), ec);
          if (wrote) error = kErrorAccessDenied;
        }
        std::fprintf(stderr, "[xam] save \"%s\" %s\n", save.name.c_str(),
                     error ? "could not be stored" : wrote ? "stored" : "had nothing written: left as it was");
      }
    }
  }
  ctx.r3.u64 = finish(base, ctx.r4.u32, error, 0);
}

// u32 XamContentGetCreator(u32 user, XCONTENT_DATA*, BOOL* is_creator, u64* xuid, XOVERLAPPED*)
WOS_IMPORT(XamContentGetCreator) {
  const std::string name = file_name(base + ctx.r4.u32);
  std::uint32_t error = kErrorSuccess;
  {
    std::lock_guard<std::mutex> lock(g_m);
    if (!wos_save_name_ok(name) || wos_save_root().empty()) {
      error = kErrorInvalidParameter;
    } else {
      recover(name);
      if (!there_is(current(name))) error = kErrorPathNotFound;
    }
  }
  // Only this machine's profile saves here, so it made every save there is.
  if (ctx.r5.u32) wr32(base, ctx.r5.u32, error ? 0 : 1);
  if (ctx.r6.u32) wr64(base, ctx.r6.u32, error ? 0 : 0xE000000000000001ull);
  ctx.r3.u64 = finish(base, ctx.r7.u32, error, 0);
}

// u32 XamContentGetDeviceState(u32 device, XOVERLAPPED*)
WOS_IMPORT(XamContentGetDeviceState) {
  ctx.r3.u64 = finish(base, ctx.r4.u32, ctx.r3.u32 == 1 ? kErrorSuccess : kErrorNotConnected, 0);
}

// u32 XamContentCreateEnumerator(u32 user, u32 device, u32 type, u32 flags,
//     u32 items_per_call, u32* buffer_size, HANDLE* handle)
WOS_IMPORT(XamContentCreateEnumerator) {
  const std::uint32_t type = ctx.r5.u32, items = ctx.r7.u32, psize = ctx.r8.u32, phandle = ctx.r9.u32;
  Enumeration e;
  const std::uint32_t h = 0xE0000000u | (guest_alloc(4u, 4u) >> 2);
  std::lock_guard<std::mutex> lock(g_m);
  std::vector<std::string> names;
  std::error_code ec;
  if (const fs::path saves = wos_save_root(); !saves.empty())
    for (fs::directory_iterator it(saves, ec), end; !ec && it != end; it.increment(ec)) {
      std::string n = it->path().filename().string();
      if (n.rfind("@old ", 0) == 0) n = n.substr(5);
      if (wos_save_name_ok(n) && std::find(names.begin(), names.end(), n) == names.end()) names.push_back(n);
    }
  std::sort(names.begin(), names.end());
  for (const auto& n : names) {
    recover(n);
    Content c;
    if (read_content(current(n), c) && file_name(c.data()) == n && be32(c.data() + 4) == type) e.items.push_back(c);
  }
  std::fprintf(stderr, "[xam] %zu save%s found\n", e.items.size(), e.items.size() == 1 ? "" : "s");
  g_enumerations[h] = std::move(e);
  if (psize) wr32(base, psize, (items ? items : 1u) * kContentSize);
  if (phandle) wr32(base, phandle, h);
  ctx.r3.u64 = kErrorSuccess;
}

// u32 XamEnumerate(HANDLE, u32 flags, void* buffer, u32 size, u32* returned, XOVERLAPPED*)
WOS_IMPORT(XamEnumerate) {
  const std::uint32_t buffer = ctx.r5.u32, room = ctx.r6.u32 / kContentSize, preturned = ctx.r7.u32;
  std::uint32_t count = 0;
  {
    std::lock_guard<std::mutex> lock(g_m);
    const auto it = g_enumerations.find(ctx.r3.u32);
    if (it != g_enumerations.end())
      for (Enumeration& e = it->second; buffer && count < room && e.next < e.items.size(); ++count)
        std::memcpy(base + buffer + count * kContentSize, e.items[e.next++].data(), kContentSize);
  }
  if (preturned) wr32(base, preturned, count);
  ctx.r3.u64 = finish(base, ctx.r8.u32, count ? kErrorSuccess : kErrorNoMoreFiles, count);
}

// RtlTimeToTimeFields(LARGE_INTEGER* time, TIME_FIELDS*): the date shown for a save.
WOS_IMPORT(RtlTimeToTimeFields) {
  const std::uint64_t ms = rd64(base, ctx.r3.u32) / 10000;
  const std::uint32_t out = ctx.r4.u32;
  const std::uint64_t days = ms / 86400000, in_day = ms % 86400000;
  // Days since 1601-01-01, the start of a 400-year cycle, to a date.
  const std::chrono::sys_days day = std::chrono::sys_days(std::chrono::year(1601) / 1 / 1) +
                                    std::chrono::days(static_cast<int>(days));
  const std::chrono::year_month_day date(day);
  const std::uint64_t v[8] = {std::uint64_t(int(date.year())), unsigned(date.month()), unsigned(date.day()),
                              in_day / 3600000, in_day / 60000 % 60, in_day / 1000 % 60, in_day % 1000,
                              (days + 1) % 7};
  for (std::uint32_t i = 0; i < 8; ++i) wr16(base, out + 2 * i, static_cast<std::uint16_t>(v[i]));
}

// BOOLEAN RtlTimeFieldsToTime(TIME_FIELDS*, LARGE_INTEGER* time)
WOS_IMPORT(RtlTimeFieldsToTime) {
  std::uint16_t v[7];
  for (std::uint32_t i = 0; i < 7; ++i) v[i] = rd16(base, ctx.r3.u32 + 2 * i);
  const std::chrono::year_month_day date{std::chrono::year(v[0]), std::chrono::month(v[1]), std::chrono::day(v[2])};
  if (!date.ok() || v[0] < 1601 || v[3] > 23 || v[4] > 59 || v[5] > 59 || v[6] > 999) {
    ctx.r3.u64 = 0;
    return;
  }
  const auto days = (std::chrono::sys_days(date) - std::chrono::sys_days(std::chrono::year(1601) / 1 / 1)).count();
  const std::uint64_t ms = ((std::uint64_t(days) * 24 + v[3]) * 60 + v[4]) * 60000 + v[5] * 1000 + v[6];
  wr64(base, ctx.r4.u32, ms * 10000);
  ctx.r3.u64 = 1;
}
