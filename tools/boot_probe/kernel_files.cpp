// SPDX-License-Identifier: MIT
// Clean-room file system imports for the boot probe. Guest paths such as
// "game:\data\x.pak", "d:\x" or "\Device\Cdrom0\x" are mapped, read only,
// onto the folder named by the WOS_GAME_DIR environment variable (the
// operator's own extracted disc, outside Git). Every path the game asks for
// is logged, found or not, so the probe shows which game files are needed.
#include "kernel_common.h"

#include <atomic>

#include <algorithm>

#include <filesystem>
#include <system_error>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <mutex>
#include <string>
#include <vector>

using namespace wos_kernel;

namespace {

// Host file system helpers (std::filesystem, so the same code runs on Windows).
bool same_name(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}
struct HostStat {
  bool directory = false;
  std::uint64_t size = 0;
};
bool host_stat(const std::string& path, HostStat* st) {
  std::error_code ec;
  const auto status = std::filesystem::status(path, ec);
  if (ec || !std::filesystem::exists(status)) return false;
  st->directory = std::filesystem::is_directory(status);
  st->size = st->directory ? 0 : std::uint64_t(std::filesystem::file_size(path, ec));
  return !ec;
}

struct OpenFile {
  FILE* fp = nullptr;      // null for directories
  std::string guest;       // the game's path, for opens relative to this one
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
// First reads and furthest byte read per file: which parts a file really needs.
struct ReadTrace {
  std::vector<std::pair<std::uint64_t, std::uint32_t>> first;  // offset, length
  std::uint64_t furthest = 0;
};
std::map<std::string, ReadTrace> g_trace;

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
    std::string match;
    std::error_code ec;
    for (const auto& e : std::filesystem::directory_iterator(cur, ec)) {
      const std::string name = e.path().filename().string();
      if (same_name(name, part)) {
        match = name;
        break;
      }
    }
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

// With WOS_TRACE_ODD_OPENS set, a file name with bytes outside printable
// ASCII is printed in hex with the guest call chain (back chain at 0(r1),
// saved LR at -8 from each caller frame), to find who builds it.
// Case-insensitive substring search (strcasestr is not on Windows).
bool contains_nocase(const std::string& hay, const char* needle) {
  std::string h = hay, n = needle;
  for (auto& c : h) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  for (auto& c : n) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return h.find(n) != std::string::npos;
}

void trace_odd_open(const std::uint8_t* base, const PPCContext& ctx, const std::string& name) {
  static const bool on = std::getenv("WOS_TRACE_ODD_OPENS") != nullptr;
  static const char* match = std::getenv("WOS_TRACE_OPEN");  // also trace names containing this
  bool odd = name.empty();
  for (unsigned char c : name) odd |= c < 0x20 || c > 0x7E;
  const bool hit = match && *match && contains_nocase(name, match);
  if (!(on && odd) && !hit) return;
  static std::atomic<int> left{8};
  if (left.fetch_sub(1) <= 0) return;
  std::string hex;
  char b[8];
  for (unsigned char c : name) {
    std::snprintf(b, sizeof b, "%02X ", c);
    hex += b;
  }
  std::fprintf(stderr, "[files] open name (%zu bytes): %s| lr 0x%08X chain", name.size(), hex.c_str(),
               static_cast<std::uint32_t>(ctx.lr));
  if (name.size() >= 4) {  // the first four bytes may be a pointer to the real text
    const std::uint32_t p = (std::uint32_t(std::uint8_t(name[0])) << 24) |
                            (std::uint32_t(std::uint8_t(name[1])) << 16) |
                            (std::uint32_t(std::uint8_t(name[2])) << 8) | std::uint8_t(name[3]);
    if (p >= 0x40000000u && p < 0xA0000000u) {
      std::string t;
      for (std::uint32_t i = 0; i < 80; ++i) {
        const char c = static_cast<char>(base[p + i]);
        if (!c) break;
        t += (c >= 0x20 && c < 0x7F) ? c : '?';
      }
      std::fprintf(stderr, " [*0x%08X = \"%s\"]", p, t.c_str());
    }
  }
  std::uint32_t sp = ctx.r1.u32;
  for (int i = 0; i < 14 && sp; ++i) {
    const std::uint32_t next = rd32(base, sp);
    if (!next || next <= sp) break;
    std::fprintf(stderr, " 0x%08X", rd32(base, next - 8));
    sp = next;
  }
  std::fprintf(stderr, "\n");
}

std::uint32_t open_path(std::uint8_t* base, std::uint32_t phandle, std::uint32_t pattr,
                        std::uint32_t piosb) {
  std::string guest = object_name(base, pattr);
  // OBJECT_ATTRIBUTES.RootDirectory: the name is relative to an open directory.
  // 0xFFFFFFFD and the like are pseudo handles for the object namespace root.
  const std::uint32_t root = pattr ? rd32(base, pattr) : 0;
  if (root && root < 0xFFFFFF00u) {
    std::lock_guard<std::mutex> lock(g_f);
    auto it = g_files.find(root);
    if (it != g_files.end() && it->second.directory) {
      std::string dir = it->second.guest;
      if (!dir.empty() && dir.back() != '\\') dir += '\\';
      guest = dir + guest;
    } else {
      char tag[32];
      std::snprintf(tag, sizeof tag, "<root 0x%08X>\\", root);
      guest = tag + guest;
    }
  }
  std::string host;
  const bool found = resolve(guest, &host);
  note_path(guest, found);
  if (!found) {
    io_status(base, piosb, kStatusObjectNameNotFound, 0);
    return kStatusObjectNameNotFound;
  }
  HostStat st;
  if (!host_stat(host, &st)) return kStatusObjectNameNotFound;
  OpenFile f;
  f.guest = guest;
  f.host = host;
  f.directory = st.directory;
  f.size = st.size;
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
    std::fprintf(stderr, "  read %s: %llu calls, %llu bytes",
                 host.substr(slash == std::string::npos ? 0 : slash + 1).c_str(),
                 static_cast<unsigned long long>(r.first), static_cast<unsigned long long>(r.second));
    const ReadTrace& t = g_trace[host];
    std::fprintf(stderr, ", furthest byte %llu, first reads:", static_cast<unsigned long long>(t.furthest));
    for (const auto& [off, n] : t.first)
      std::fprintf(stderr, " %llu+%u", static_cast<unsigned long long>(off), n);
    std::fprintf(stderr, "\n");
  }
}

// NtCreateFile(HANDLE*, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, ...)
WOS_IMPORT(NtCreateFile) {
  wos_kernel_trace("NtCreateFile");
  trace_odd_open(base, ctx, object_name(base, ctx.r5.u32));
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32);
}
// NtOpenFile(HANDLE*, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, share, options)
WOS_IMPORT(NtOpenFile) {
  wos_kernel_trace("NtOpenFile");
  trace_odd_open(base, ctx, object_name(base, ctx.r5.u32));
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32);
}

// NtReadFile(HANDLE, event, apc, apc_ctx, IO_STATUS_BLOCK*, buffer, length,
//            LARGE_INTEGER* offset). Reads complete synchronously; the event of
// an overlapped read is signaled so waiters see the completion.
namespace {
// Reads up to `len` bytes at the request's offset (or the current position)
// into `out`; fills the IO_STATUS_BLOCK and returns the NTSTATUS.
std::uint32_t read_core(std::uint8_t* base, std::uint32_t handle, std::uint32_t piosb,
                        std::uint32_t poffset, std::uint32_t len, std::vector<std::uint8_t>& out) {
  std::lock_guard<std::mutex> lock(g_f);
  auto it = g_files.find(handle);
  if (it == g_files.end() || !it->second.fp) return kStatusInvalidHandle;
  OpenFile& f = it->second;
  if (poffset) f.pos = rd64(base, poffset);
  if (f.pos >= f.size) {
    io_status(base, piosb, kStatusEndOfFile, 0);
    return kStatusEndOfFile;
  }
  std::fseek(f.fp, static_cast<long>(f.pos), SEEK_SET);
  auto& tr = g_trace[f.host];
  static const std::size_t keep = [] {  // WOS_TRACE_READS=n keeps the first n reads per file
    const char* v = std::getenv("WOS_TRACE_READS");
    return v ? static_cast<std::size_t>(std::strtoul(v, nullptr, 10)) : std::size_t{8};
  }();
  if (tr.first.size() < keep) tr.first.emplace_back(f.pos, len);
  out.resize(len);
  const std::size_t got = std::fread(out.data(), 1, len, f.fp);
  out.resize(got);
  tr.furthest = std::max<std::uint64_t>(tr.furthest, f.pos + got);
  f.pos += got;
  auto& r = g_reads[f.host];
  ++r.first;
  r.second += got;
  io_status(base, piosb, kStatusSuccess, static_cast<std::uint32_t>(got));
  return kStatusSuccess;
}

void complete(std::uint8_t* base, std::uint32_t event, std::uint32_t apc, std::uint32_t apc_ctx,
              std::uint32_t iosb) {
  (void)base;
  if (event) wos_kernel_signal_handle(event);
  // ReadFileEx-style completion: run apc(apc_ctx, iosb, 0) at the next
  // alertable wait. The routine pointer's low bit is a flag, not an address bit.
  if (apc & ~1u) wos_kernel_queue_apc(apc & ~1u, apc_ctx, iosb, 0);
}
}  // namespace

WOS_IMPORT(NtReadFile) {
  const std::uint32_t event = ctx.r4.u32, apc = ctx.r5.u32, apc_ctx = ctx.r6.u32;
  const std::uint32_t iosb = ctx.r7.u32, buf = ctx.r8.u32, len = ctx.r9.u32;
  std::vector<std::uint8_t> data;
  const std::uint32_t st = read_core(base, ctx.r3.u32, iosb, ctx.r10.u32, len, data);
  if (!data.empty()) std::memcpy(base + buf, data.data(), data.size());
  ctx.r3.u64 = st;
  if (st == kStatusInvalidHandle) return;
  complete(base, event, apc, apc_ctx, iosb);
}

// NtReadFileScatter(HANDLE, event, apc, apc_ctx, IO_STATUS_BLOCK*,
//                   u32* segments, length, LARGE_INTEGER* offset, key): like
// NtReadFile, but the destination is a list of 4 KB pages (one guest address
// per page). The game's sound streaming reads this way.
WOS_IMPORT(NtReadFileScatter) {
  const std::uint32_t event = ctx.r4.u32, apc = ctx.r5.u32, apc_ctx = ctx.r6.u32;
  const std::uint32_t iosb = ctx.r7.u32, segments = ctx.r8.u32, len = ctx.r9.u32;
  std::vector<std::uint8_t> data;
  const std::uint32_t st = read_core(base, ctx.r3.u32, iosb, ctx.r10.u32, len, data);
  for (std::size_t done = 0, page = 0; done < data.size(); done += 4096, ++page) {
    const std::uint32_t dst = rd32(base, segments + static_cast<std::uint32_t>(page) * 4);
    const std::size_t n = std::min<std::size_t>(4096, data.size() - done);
    if (dst) std::memcpy(base + dst, data.data() + done, n);
  }
  ctx.r3.u64 = st;
  if (st == kStatusInvalidHandle) return;
  complete(base, event, apc, apc_ctx, iosb);
}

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
  HostStat st;
  const bool found = resolve(guest, &host) && host_stat(host, &st);
  note_path(guest, found);
  if (!found) {
    ctx.r3.u64 = kStatusObjectNameNotFound;
    return;
  }
  const std::uint32_t info = ctx.r4.u32;
  for (std::uint32_t o = 0; o < 32; o += 8) wr64(base, info + o, 0);
  wr64(base, info + 32, (st.size + 0xFFF) & ~0xFFFull);
  wr64(base, info + 40, st.size);
  wr32(base, info + 48, st.directory ? 0x10 : 0x80);
  ctx.r3.u64 = kStatusSuccess;
}
