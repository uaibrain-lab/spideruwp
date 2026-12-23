// SPDX-License-Identifier: MIT
// Clean-room file system imports for the boot probe. Guest paths such as
// "game:\data\x.pak", "d:\x" or "\Device\Cdrom0\x" are mapped, read only,
// onto the folder named by the WOS_GAME_DIR environment variable (the
// operator's own extracted disc, outside Git). Every path the game asks for
// is logged, found or not, so the probe shows which game files are needed.
// Only a save the game has opened (kernel_content.cpp) can be written to: its
// name, such as "save:", stands for one folder among the operator's saves.
#include "host_files.h"
#include "kernel_common.h"
#include "save_mounts.h"

#include <atomic>

#include <algorithm>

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

bool same_name(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i)
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) return false;
  return true;
}

// A folder's entries, read once: the game's files do not change while it runs,
// and listing a folder for each open is slow on a USB drive.
const std::vector<WosHostEntry>& host_folder(const std::string& path) {
  static std::mutex m;
  static std::map<std::string, std::vector<WosHostEntry>> known;
  std::lock_guard<std::mutex> lock(m);
  auto it = known.find(path);
  if (it == known.end()) {
    it = known.emplace(path, std::vector<WosHostEntry>()).first;
    wos_host_list(path, it->second);
  }
  return it->second;
}

struct OpenFile {
  FILE* fp = nullptr;      // null for directories
  std::string guest;       // the game's path, for opens relative to this one
  std::string host;
  std::uint64_t size = 0;
  std::uint64_t pos = 0;
  bool directory = false;
  std::string mount;       // the save it belongs to; empty for the game's files
  std::filesystem::path save_path;
  bool writable = false, wrote = false, remove = false;
};

struct Mount {
  std::filesystem::path folder;
  bool wrote = false, failed = false;
};

std::mutex g_f;
std::map<std::string, Mount> g_mounts;  // by lower-case root name, without the colon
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
bool resolve(const std::string& guest, std::string* host, WosHostEntry* found) {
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
  found->directory = true;
  std::size_t i = 0;
  while (i <= p.size()) {
    const std::size_t j = p.find('/', i);
    const std::string part = p.substr(i, j == std::string::npos ? std::string::npos : j - i);
    i = j == std::string::npos ? p.size() + 1 : j + 1;
    if (part.empty() || part == ".") continue;
    if (part == "..") return false;
    const auto& entries = host_folder(cur);
    const auto e = std::find_if(entries.begin(), entries.end(), [&](const WosHostEntry& x) { return same_name(x.name, part); });
    if (e == entries.end()) return false;
    *found = *e;
    cur += "/" + e->name;
  }
  *host = cur;
  return true;
}

// Whether a guest path names a file of an open save ("save:\\x"). Call with
// g_f held. A name that could leave the save's folder gives an empty path.
bool in_save(const std::string& guest, std::string* mount, std::filesystem::path* path) {
  std::string p = guest;
  for (auto& c : p) if (c == '\\') c = '/';
  if (p.rfind("/??/", 0) == 0) p = p.substr(4);
  const std::size_t colon = p.find(':');
  if (colon == std::string::npos) return false;
  std::string root = p.substr(0, colon);
  for (auto& c : root) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  const auto m = g_mounts.find(root);
  if (m == g_mounts.end()) return false;
  *mount = root;
  *path = m->second.folder;
  for (std::size_t i = colon + 1; i < p.size();) {
    const std::size_t j = std::min(p.find('/', i), p.size());
    const std::string part = p.substr(i, j - i);
    i = j + 1;
    if (part.empty()) continue;
    if (!wos_save_name_ok(part)) {
      path->clear();
      break;
    }
    *path /= part;
  }
  return true;
}

// Closes a file; call with g_f held.
void close_locked(OpenFile& f) {
  if (f.fp) {
    if (f.wrote) wos_save_sync(f.fp);
    std::fclose(f.fp);
    f.fp = nullptr;
  }
  if (f.remove && !f.mount.empty()) {
    std::error_code ec;
    std::filesystem::remove(f.save_path, ec);
  }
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

constexpr std::uint32_t kStatusAccessDenied = 0xC0000022u, kStatusNameCollision = 0xC0000035u;
enum : std::uint32_t { kSupersede = 0, kOpen = 1, kCreate = 2, kOpenIf = 3, kOverwrite = 4, kOverwriteIf = 5 };
constexpr std::uint32_t kOptionDirectory = 1;

// Opens or creates a file of a save.
std::uint32_t open_save(std::uint8_t* base, std::uint32_t phandle, std::uint32_t piosb, OpenFile f,
                        std::uint32_t disposition, std::uint32_t options) {
  std::error_code ec;
  const bool there = !f.save_path.empty() && std::filesystem::exists(f.save_path, ec);
  const auto fail = [&](std::uint32_t status) {
    io_status(base, piosb, status, 0);
    return status;
  };
  if (f.save_path.empty() || (!there && (disposition == kOpen || disposition == kOverwrite)))
    return fail(kStatusObjectNameNotFound);
  if (there && disposition == kCreate) return fail(kStatusNameCollision);
  f.directory = there ? std::filesystem::is_directory(f.save_path, ec) : (options & kOptionDirectory) != 0;
  std::uint32_t info = 1;  // FILE_OPENED
  if (f.directory) {
    if (!there) {
      if (!std::filesystem::create_directory(f.save_path, ec)) return fail(kStatusAccessDenied);
      info = 2;
    }
  } else {
    const bool empty = !there || (disposition != kOpen && disposition != kOpenIf);
    f.fp = wos_save_open(f.save_path, empty);
    if (!f.fp) return fail(kStatusAccessDenied);
    f.writable = true;
    f.size = empty ? 0 : static_cast<std::uint64_t>(std::filesystem::file_size(f.save_path, ec));
    if (ec) {
      std::fclose(f.fp);
      return fail(kStatusAccessDenied);
    }
    info = !there ? 2 : empty ? 3 : 1;  // FILE_CREATED, FILE_OVERWRITTEN, FILE_OPENED
  }
  std::lock_guard<std::mutex> lock(g_f);
  const std::uint32_t h = g_next;
  g_next += 4;
  g_files[h] = f;
  wr32(base, phandle, h);
  io_status(base, piosb, kStatusSuccess, info);
  return kStatusSuccess;
}

std::uint32_t open_path(std::uint8_t* base, std::uint32_t phandle, std::uint32_t pattr,
                        std::uint32_t piosb, std::uint32_t disposition, std::uint32_t options) {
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
  {
    OpenFile f;
    f.guest = guest;
    std::unique_lock<std::mutex> lock(g_f);
    if (in_save(guest, &f.mount, &f.save_path)) {
      lock.unlock();
      return open_save(base, phandle, piosb, f, disposition, options);
    }
  }
  std::string host;
  WosHostEntry st;
  const bool found = resolve(guest, &host, &st);
  note_path(guest, found);
  if (!found) {
    io_status(base, piosb, kStatusObjectNameNotFound, 0);
    return kStatusObjectNameNotFound;
  }
  OpenFile f;
  f.guest = guest;
  f.host = host;
  f.directory = st.directory;
  f.size = st.size;
  if (!f.directory) {
    f.fp = wos_host_open(host);  // read only: never writes game data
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
  close_locked(it->second);
  g_files.erase(it);
  return true;
}

bool wos_save_name_ok(const std::string& name) {
  if (name.empty() || name.size() > 64 || name == "." || name == ".." || name.back() == ' ' || name.back() == '.')
    return false;
  if (name[0] == '@') return false;  // ours
  for (const unsigned char c : name)
    if (c < 0x20 || c > 0x7E || std::strchr("<>:\"/\\|?*", c)) return false;
  return true;
}

void wos_save_mount(const std::string& root, const std::filesystem::path& folder) {
  std::lock_guard<std::mutex> lock(g_f);
  g_mounts[root] = {folder, false, false};
}

bool wos_save_unmount(const std::string& root, bool* wrote) {
  std::lock_guard<std::mutex> lock(g_f);
  const auto m = g_mounts.find(root);
  if (m == g_mounts.end()) return false;
  for (auto& [handle, f] : g_files)
    if (f.mount == root) close_locked(f);
  *wrote = m->second.wrote && !m->second.failed;
  g_mounts.erase(m);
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
  const std::uint32_t options = rd32(base, ctx.r1.u32 + 0x54);  // the ninth argument
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32, ctx.r10.u32, options);
}
// NtOpenFile(HANDLE*, access, OBJECT_ATTRIBUTES*, IO_STATUS_BLOCK*, share, options)
WOS_IMPORT(NtOpenFile) {
  wos_kernel_trace("NtOpenFile");
  trace_odd_open(base, ctx, object_name(base, ctx.r5.u32));
  ctx.r3.u64 = open_path(base, ctx.r3.u32, ctx.r5.u32, ctx.r6.u32, kOpen, ctx.r8.u32);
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

// NtWriteFile(HANDLE, event, apc, apc_ctx, IO_STATUS_BLOCK*, buffer, length,
//             LARGE_INTEGER* offset): only to an open save.
WOS_IMPORT(NtWriteFile) {
  wos_kernel_trace("NtWriteFile");
  const std::uint32_t event = ctx.r4.u32, apc = ctx.r5.u32, apc_ctx = ctx.r6.u32;
  const std::uint32_t iosb = ctx.r7.u32, buf = ctx.r8.u32, len = ctx.r9.u32, poffset = ctx.r10.u32;
  {
    std::lock_guard<std::mutex> lock(g_f);
    const auto it = g_files.find(ctx.r3.u32);
    if (it == g_files.end()) {
      ctx.r3.u64 = kStatusInvalidHandle;
      return;
    }
    OpenFile& f = it->second;
    if (!f.writable || !f.fp) {
      io_status(base, iosb, kStatusAccessDenied, 0);
      ctx.r3.u64 = kStatusAccessDenied;
      return;
    }
    if (poffset) {
      const std::uint64_t at = rd64(base, poffset);
      f.pos = at == ~0ull ? f.size : at;  // -1: at the end
    }
    std::size_t put = 0;
    if (std::fseek(f.fp, static_cast<long>(f.pos), SEEK_SET) == 0) put = std::fwrite(base + buf, 1, len, f.fp);
    const bool ok = put == len && std::fflush(f.fp) == 0;
    f.pos += put;
    f.size = std::max(f.size, f.pos);
    f.wrote = true;
    if (const auto m = g_mounts.find(f.mount); m != g_mounts.end()) {
      m->second.wrote = true;
      m->second.failed |= !ok;
    }
    const std::uint32_t status = ok ? kStatusSuccess : 0xC000007Fu;  // STATUS_DISK_FULL
    io_status(base, iosb, status, static_cast<std::uint32_t>(put));
    ctx.r3.u64 = status;
    if (!ok) return;
  }
  complete(base, event, apc, apc_ctx, iosb);
}

// NtFlushBuffersFile(HANDLE, IO_STATUS_BLOCK*)
WOS_IMPORT(NtFlushBuffersFile) {
  wos_kernel_trace("NtFlushBuffersFile");
  std::lock_guard<std::mutex> lock(g_f);
  const auto it = g_files.find(ctx.r3.u32);
  if (it != g_files.end() && it->second.writable && it->second.fp) wos_save_sync(it->second.fp);
  io_status(base, ctx.r4.u32, kStatusSuccess, 0);
  ctx.r3.u64 = kStatusSuccess;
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
      for (std::uint32_t o = 0; o < 32; o += 8)
        wr64(base, info + o, f.mount.empty() ? 0 : wos_save_time(f.save_path));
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
  OpenFile& f = it->second;
  if (!f.mount.empty()) {
    std::uint32_t status = kStatusSuccess;
    switch (ctx.r7.u32) {
      case 4:   // FileBasicInformation: times and attributes, which the host keeps
      case 19:  // FileAllocationInformation: only a hint here
        break;
      case 13:  // FileDispositionInformation
        f.remove = rd8(base, ctx.r5.u32) != 0;
        break;
      case 20: {  // FileEndOfFileInformation
        const std::uint64_t size = rd64(base, ctx.r5.u32);
        if (f.fp && wos_save_resize(f.fp, size)) {
          f.size = size;
          f.wrote = true;
        } else {
          status = kStatusAccessDenied;
        }
        break;
      }
      default:
        std::fprintf(stderr, "[kernel] NtSetInformationFile class %u not implemented\n", ctx.r7.u32);
        status = kStatusNotImplemented;
    }
    io_status(base, ctx.r4.u32, status, 0);
    ctx.r3.u64 = status;
    return;
  }
  ctx.r3.u64 = kStatusNotImplemented;
}

// NtQueryFullAttributesFile(OBJECT_ATTRIBUTES*, FILE_NETWORK_OPEN_INFORMATION*)
WOS_IMPORT(NtQueryFullAttributesFile) {
  const std::string guest = object_name(base, ctx.r3.u32);
  std::string host;
  WosHostEntry st;
  bool found = false, save = false;
  std::uint64_t time = 0;
  {
    std::string mount;
    std::filesystem::path path;
    std::lock_guard<std::mutex> lock(g_f);
    save = in_save(guest, &mount, &path);
    if (save && !path.empty()) {
      std::error_code ec;
      found = std::filesystem::exists(path, ec);
      st.directory = found && std::filesystem::is_directory(path, ec);
      if (found && !st.directory) st.size = static_cast<std::uint64_t>(std::filesystem::file_size(path, ec));
      time = wos_save_time(path);
    }
  }
  if (!save) found = resolve(guest, &host, &st);
  note_path(guest, found);
  if (!found) {
    ctx.r3.u64 = kStatusObjectNameNotFound;
    return;
  }
  const std::uint32_t info = ctx.r4.u32;
  for (std::uint32_t o = 0; o < 32; o += 8) wr64(base, info + o, time);
  wr64(base, info + 32, (st.size + 0xFFF) & ~0xFFFull);
  wr64(base, info + 40, st.size);
  wr32(base, info + 48, st.directory ? 0x10 : 0x80);
  ctx.r3.u64 = kStatusSuccess;
}
