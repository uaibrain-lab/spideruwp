// SPDX-License-Identifier: MIT
// Clean-room file system imports for the boot probe. Guest paths such as
// "game:\data\x.pak", "d:\x" or "\Device\Cdrom0\x" are mapped, read only,
// onto the folder named by the WOS_GAME_DIR environment variable (the
// operator's own extracted disc, outside Git). Every path the game asks for
// is logged, found or not, so the probe shows which game files are needed.
#include "kernel_common.h"

#include <dirent.h>
#include <sys/stat.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using namespace wos_kernel;

namespace {

struct OpenFile {
  FILE* fp = nullptr;      // null for directories
  std::string host;
  std::uint64_t size = 0;
  std::uint64_t pos = 0;
  bool directory = false;
};

std::mutex g_f;
std::map<std::uint32_t, OpenFile> g_files;
std::uint32_t g_next = 0x80000000u;  // distinct from object handles
std::vector<std::string> g_paths;    // first requests, for the report
std::map<std::string, std::pair<std::uint64_t, std::uint64_t>> g_reads;  // host -> reads, bytes

std::string ansi_string(const std::uint8_t* base, std::uint32_t pstr) {
  if (!pstr) return {};
  const std::uint16_t len = rd16(base, pstr);
  const std::uint32_t buf = rd32(base, pstr + 4);
  if (!buf) return {};
  return std::string(reinterpret_cast<const char*>(base + buf), len);
}

// OBJECT_ATTRIBUTES: +0 RootDirectory, +4 ANSI_STRING* ObjectName, +8 Attributes
std::string object_name(const std::uint8_t* base, std::uint32_t pattr) {
  return pattr ? ansi_string(base, rd32(base, pattr + 4)) : std::string();
}

void note_path(const std::string& guest, bool found) {
  std::lock_guard<std::mutex> lock(g_f);
  if (g_paths.size() < 64) g_paths.push_back((found ? "found   " : "missing ") + guest);
}

// Strip a device prefix and resolve each component case-insensitively.
bool resolve(const std::string& guest, std::string* host) {
  const char* root = std::getenv("WOS_GAME_DIR");
  if (!root || !*root) return false;
  std::string p = guest;
  for (auto& c : p) if (c == '\\') c = '/';
  static const char* prefixes[] = {"game:/", "d:/", "/device/cdrom0/", "/device/harddisk0/partition1/",
                                   "cache:/", "/??/game:/", "/??/d:/"};
  std::string lower = p;
  for (auto& c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (const char* pre : prefixes) {
    const std::string sp(pre);
    if (lower.rfind(sp, 0) == 0) {
      p = p.substr(sp.size());
      break;
    }
  }
  std::string cur = root;
  std::size_t i = 0;
  while (i <= p.size()) {
    const std::size_t j = p.find('/', i);
    const std::string part = p.substr(i, j == std::string::npos ? std::string::npos : j - i);
    i = j == std::string::npos ? p.size() + 1 : j + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") return false;
    DIR* d = opendir(cur.c_str());
    if (!d) return false;
    std::string match;
    while (dirent* e = readdir(d)) {
      if (strcasecmp(e->d_name, part.c_str()) == 0) {
        match = e->d_name;
        break;
      }
    }
    closedir(d);
    if (match.empty()) return false;
    cur += "/" + match;
  }
  *host = cur;
  return true;
}

void io_status(std::uint8_t* base, std::uint32_t piosb, std::uint32_t status, std::uint32_t info) {
  if (!piosb) return;
  wr32(base, piosb, status);
  wr32(base, piosb + 4, info);
}

std::uint32_t open_path(std::uint8_t* base, std::uint32_t phandle, std::uint32_t pattr,
                        std::uint32_t piosb) {
  const std::string guest = object_name(base, pattr);
  std::string host;
  const bool found = resolve(guest, &host);
  note_path(guest, found);
  if (!found) {
    io_status(base, piosb, kStatusObjectNameNotFound, 0);
    return kStatusObjectNameNotFound;
  }
  struct stat st {};
  if (stat(host.c_str(), &st) != 0) return kStatusObjectNameNotFound;
  OpenFile f;
  f.host = host;
  f.directory = S_ISDIR(st.st_mode);
  f.size = static_cast<std::uint64_t>(st.st_size);
  if (!f.directory) {
    f.fp = std::fopen(host.c_str(), "rb");  // read only: never writes game data
    if (!f.fp) return kStatusObjectNameNotFound;
  }
  std::uint32_t h;
  {
    std::lock_guard<std::mutex> lock(g_f);
    h = g_next;
    g_next += 4;
    g_files[h] = f;
  }
  wr32(base, phandle, h);
  io_status(base, piosb, kStatusSuccess, 1 /* FILE_OPENED */);
  return kStatusSuccess;
}

}  // namespace

bool wos_kernel_close_file(std::uint32_t handle) {
  std::lock_guard<std::mutex> lock(g_f);
  auto it = g_files.find(handle);
  if (it == g_files.end()) return false;
  if (it->second.fp) std::fclose(it->second.fp);
  g_files.erase(it);
  return true;
}

void wos_kernel_report_files() {
  // Called from the probe's signal handler: never block on the lock.
  std::unique_lock<std::mutex> lock(g_f, std::try_to_lock);
  if (!lock.owns_lock()) {
    std::fprintf(stderr, "files requested: (busy)\n");
    return;
  }
  std::fprintf(stderr, "files requested (%s):\n",
               std::getenv("WOS_GAME_DIR") ? "WOS_GAME_DIR set" : "WOS_GAME_DIR not set");
  for (const auto& p : g_paths) std::fprintf(stderr, "  %s\n", p.c_str());
  for (const auto& [host, r] : g_reads) {
    const auto slash = host.rfind('/');
    std::fprintf(stderr, "  read %s: %llu calls, %llu bytes\n",
                 host.substr(slash == std::string::npos ? 0 : slash + 1).c_str(),
                 static_cast<unsigned long long>(r.first), static_cast<unsigned long long>(r.second));
  }
}

// NtCreateFile(HANDLE*, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, ...)
WOS_IMPORT(NtCreateFile) {
  wos_kernel_trace("NtCreateFile");
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32);
}
// NtOpenFile(HANDLE*, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, share, options)
WOS_IMPORT(NtOpenFile) {
  wos_kernel_trace("NtOpenFile");
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32);
}

// NtReadFile(HANDLE, event, apc, apc_ctx, IO_STATUS_BLOCK*, buffer, length,
//            LARGE_INTEGER* offset). Reads complete synchronously; the event of
// an overlapped read is signaled so waiters see the completion.
namespace {
void read_file(PPCContext& ctx, std::uint8_t* base);
}
WOS_IMPORT(NtReadFile) {
  const std::uint32_t event = ctx.r4.u32, apc = ctx.r5.u32, apc_ctx = ctx.r6.u32;
  const std::uint32_t iosb = ctx.r7.u32;
  read_file(ctx, base);
  if (event) wos_kernel_signal_handle(event);
  // ReadFileEx-style completion: run apc(apc_ctx, iosb, 0) at the next
  // alertable wait. The routine pointer's low bit is a flag, not an address bit.
  if (apc & ~1u) wos_kernel_queue_apc(apc & ~1u, apc_ctx, iosb, 0);
}
namespace {
void read_file(PPCContext& ctx, std::uint8_t* base) {
  std::lock_guard<std::mutex> lock(g_f);
  auto it = g_files.find(ctx.r3.u32);
  if (it == g_files.end() || !it->second.fp) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  OpenFile& f = it->second;
  if (ctx.r10.u32) f.pos = rd64(base, ctx.r10.u32);
  const std::uint32_t piosb = ctx.r7.u32, buf = ctx.r8.u32, len = ctx.r9.u32;
  if (f.pos >= f.size) {
    io_status(base, piosb, kStatusEndOfFile, 0);
    ctx.r3.u64 = kStatusEndOfFile;
    return;
  }
  std::fseek(f.fp, static_cast<long>(f.pos), SEEK_SET);
  const std::size_t got = std::fread(base + buf, 1, len, f.fp);
  f.pos += got;
  auto& r = g_reads[f.host];
  ++r.first;
  r.second += got;
  io_status(base, piosb, kStatusSuccess, static_cast<std::uint32_t>(got));
  ctx.r3.u64 = kStatusSuccess;
}
}  // namespace

// NtQueryInformationFile(HANDLE, IO_STATUS_BLOCK*, info, length, class)
WOS_IMPORT(NtQueryInformationFile) {
  std::lock_guard<std::mutex> lock(g_f);
  auto it = g_files.find(ctx.r3.u32);
  const std::uint32_t piosb = ctx.r4.u32, info = ctx.r5.u32, cls = ctx.r7.u32;
  if (it == g_files.end()) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  const OpenFile& f = it->second;
  switch (cls) {
    case 5:  // FileStandardInformation
      wr64(base, info, (f.size + 0xFFF) & ~0xFFFull);
      wr64(base, info + 8, f.size);
      wr32(base, info + 16, 1);
      wr8(base, info + 20, 0);
      wr8(base, info + 21, f.directory ? 1 : 0);
      io_status(base, piosb, kStatusSuccess, 24);
      break;
    case 14:  // FilePositionInformation
      wr64(base, info, f.pos);
      io_status(base, piosb, kStatusSuccess, 8);
      break;
    case 34:  // FileNetworkOpenInformation
      for (std::uint32_t o = 0; o < 32; o += 8) wr64(base, info + o, 0);
      wr64(base, info + 32, (f.size + 0xFFF) & ~0xFFFull);
      wr64(base, info + 40, f.size);
      wr32(base, info + 48, f.directory ? 0x10 : 0x80);
      io_status(base, piosb, kStatusSuccess, 56);
      break;
    default:
      std::fprintf(stderr, "[kernel] NtQueryInformationFile class %u not implemented\n", cls);
      ctx.r3.u64 = kStatusNotImplemented;
      return;
  }
  ctx.r3.u64 = kStatusSuccess;
}

// NtSetInformationFile(HANDLE, IO_STATUS_BLOCK*, info, length, class)
WOS_IMPORT(NtSetInformationFile) {
  std::lock_guard<std::mutex> lock(g_f);
  auto it = g_files.find(ctx.r3.u32);
  if (it == g_files.end()) {
    ctx.r3.u64 = kStatusInvalidHandle;
    return;
  }
  if (ctx.r7.u32 == 14) {  // FilePositionInformation
    it->second.pos = rd64(base, ctx.r5.u32);
    io_status(base, ctx.r4.u32, kStatusSuccess, 0);
    ctx.r3.u64 = kStatusSuccess;
    return;
  }
  ctx.r3.u64 = kStatusNotImplemented;
}

// NtQueryFullAttributesFile(OBJECT_ATTRIBUTES*, FILE_NETWORK_OPEN_INFORMATION*)
WOS_IMPORT(NtQueryFullAttributesFile) {
  const std::string guest = object_name(base, ctx.r3.u32);
  std::string host;
  struct stat st {};
  const bool found = resolve(guest, &host) && stat(host.c_str(), &st) == 0;
  note_path(guest, found);
  if (!found) {
    ctx.r3.u64 = kStatusObjectNameNotFound;
    return;
  }
  const std::uint32_t info = ctx.r4.u32;
  for (std::uint32_t o = 0; o < 32; o += 8) wr64(base, info + o, 0);
  wr64(base, info + 32, (static_cast<std::uint64_t>(st.st_size) + 0xFFF) & ~0xFFFull);
  wr64(base, info + 40, static_cast<std::uint64_t>(st.st_size));
  wr32(base, info + 48, S_ISDIR(st.st_mode) ? 0x10 : 0x80);
  ctx.r3.u64 = kStatusSuccess;
}
