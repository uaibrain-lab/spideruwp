// SPDX-License-Identifier: MIT
// The guest address space: one reservation of `size` bytes (4 GiB of guest
// memory plus XenonRecomp's function table after it), read/write, zero filled.
//
// On the console 0xA0000000 (64 KB pages) and 0xC0000000 (16 MB pages) both map
// the same 512 MB of physical memory, and the game's Direct3D code reaches one
// buffer through both. Both windows are views of one shared mapping, so a write
// through either is seen in both.
//
// Linux: an anonymous MAP_NORESERVE mapping (pages are committed when touched)
// and a memfd mapped over the two windows. Windows (desktop and UWP): a
// placeholder reservation (VirtualAlloc2), split at the two windows, which take
// views of one pagefile-backed section (MapViewOfFile3); the rest is reserved,
// and committed 1 MB at a time when first touched (a vectored exception
// handler): an app on Xbox may not commit the whole 4 GB.
#include "guest_memory.h"

#include <algorithm>
#include <atomic>
#include <cstdio>

#if defined(_WIN32)
#if !defined(_WIN32_WINNT) || _WIN32_WINNT < 0x0A00
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00  // VirtualAlloc2 and MapViewOfFile3: Windows 10 1803 and later
#endif
#if !defined(NTDDI_VERSION) || NTDDI_VERSION < 0x0A000005
#undef NTDDI_VERSION
#define NTDDI_VERSION 0x0A000005
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
// UWP apps (including on Xbox) use the FromApp versions, desktop the plain ones.
#if defined(WINAPI_FAMILY) && WINAPI_FAMILY == WINAPI_FAMILY_APP
#if defined(__MINGW32__)
// Apps may call it (the Windows SDK says so); mingw's header hides it from them.
extern "C" WINBASEAPI PVOID WINAPI AddVectoredExceptionHandler(ULONG, PVECTORED_EXCEPTION_HANDLER);
#endif
#define WOS_VIRTUAL_ALLOC2(p, a, s, t, prot) VirtualAlloc2FromApp((p), (a), (s), (t), (prot), nullptr, 0)
#define WOS_VIRTUAL_COMMIT(p, s) (VirtualAllocFromApp((p), (s), MEM_COMMIT, PAGE_READWRITE) != nullptr)
#define WOS_VIRTUAL_PROTECT(p, s, prot, old) VirtualProtectFromApp((p), (s), (prot), (old))
#define WOS_MAP_VIEW3(h, a, s, t, prot) MapViewOfFile3FromApp((h), nullptr, (a), 0, (s), (t), (prot), nullptr, 0)
#define WOS_CREATE_MAPPING(size) \
  CreateFileMappingFromApp(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, (size), nullptr)
#else
// Desktop: looked up in kernelbase.dll, so no import library is needed for
// them (onecore.lib with MSVC; mingw has none).
namespace {
using VirtualAlloc2Fn = PVOID(WINAPI*)(HANDLE, PVOID, SIZE_T, ULONG, ULONG, MEM_EXTENDED_PARAMETER*, ULONG);
using MapViewOfFile3Fn = PVOID(WINAPI*)(HANDLE, HANDLE, PVOID, ULONG64, SIZE_T, ULONG, ULONG,
                                        MEM_EXTENDED_PARAMETER*, ULONG);
template <typename Fn>
Fn kernelbase(const char* name) {
  HMODULE m = GetModuleHandleW(L"kernelbase.dll");
  if (!m) m = LoadLibraryW(L"kernelbase.dll");
  return m ? reinterpret_cast<Fn>(reinterpret_cast<void*>(GetProcAddress(m, name))) : nullptr;
}
PVOID virtual_alloc2(PVOID at, SIZE_T size, ULONG type, ULONG prot) {
  static const auto fn = kernelbase<VirtualAlloc2Fn>("VirtualAlloc2");
  if (!fn) {
    SetLastError(ERROR_PROC_NOT_FOUND);  // Windows older than 10 version 1803
    return nullptr;
  }
  return fn(nullptr, at, size, type, prot, nullptr, 0);
}
PVOID map_view3(HANDLE h, PVOID at, SIZE_T size, ULONG type, ULONG prot) {
  static const auto fn = kernelbase<MapViewOfFile3Fn>("MapViewOfFile3");
  if (!fn) {
    SetLastError(ERROR_PROC_NOT_FOUND);
    return nullptr;
  }
  return fn(h, nullptr, at, 0, size, type, prot, nullptr, 0);
}
}  // namespace
#define WOS_VIRTUAL_COMMIT(p, s) (VirtualAlloc((p), (s), MEM_COMMIT, PAGE_READWRITE) != nullptr)
#define WOS_VIRTUAL_PROTECT(p, s, prot, old) VirtualProtect((p), (s), (prot), (old))
#define WOS_VIRTUAL_ALLOC2(p, a, s, t, prot) virtual_alloc2((a), (s), (t), (prot))
#define WOS_MAP_VIEW3(h, a, s, t, prot) map_view3((h), (a), (s), (t), (prot))
#define WOS_CREATE_MAPPING(size) \
  CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, DWORD((size) >> 32), DWORD(size), nullptr)
#endif
#endif

namespace {
constexpr std::uint64_t kPhysicalSize = 0x20000000ull;
constexpr std::uint64_t kViews[2] = {0xA0000000ull, 0xC0000000ull};
}  // namespace

#if defined(_WIN32)

namespace {
constexpr std::uint32_t kGroupBytes = kWosWatchPages * 4096u;
constexpr std::uint32_t kGroups = std::uint32_t(kPhysicalSize / kGroupBytes);
std::uint8_t* g_space = nullptr;
std::uint64_t g_space_size = 0;
std::atomic<std::uint8_t> g_watched[kGroups];
std::atomic_flag g_watch_lock[256];  // by group: protection and flag change together

struct GroupLock {
  std::atomic_flag& f;
  explicit GroupLock(std::uint32_t group) : f(g_watch_lock[group & 255u]) {
    while (f.test_and_set(std::memory_order_acquire)) YieldProcessor();
  }
  ~GroupLock() { f.clear(std::memory_order_release); }
};

bool protect_group(std::uint32_t group, DWORD protection) {
  bool ok = true;
  for (const std::uint64_t v : kViews) {
    DWORD old = 0;
    ok = WOS_VIRTUAL_PROTECT(g_space + v + std::uint64_t(group) * kGroupBytes, kGroupBytes, protection, &old) && ok;
  }
  return ok;
}

// Commits the 1 MB around a first touch. False when the page is not the
// guest's to have (WOS_GUARD_NULL) or there is no memory left.
bool commit_at(std::uint64_t at) {
  constexpr std::uint64_t kStep = 1u << 20;
  MEMORY_BASIC_INFORMATION info{};
  if (!VirtualQuery(g_space + at, &info, sizeof info)) return false;
  if (info.State == MEM_COMMIT) return info.Protect == PAGE_READWRITE;  // another thread was first
  // The rest of the step, as far as it is still untouched and in this piece.
  const std::uint64_t page = at & ~std::uint64_t(4095);
  const std::uint64_t from = std::max(at & ~(kStep - 1), std::uint64_t(static_cast<std::uint8_t*>(info.AllocationBase) - g_space));
  const std::uint64_t to = std::min((at & ~(kStep - 1)) + kStep, g_space_size);
  const std::uint64_t left = page + info.RegionSize;
  // Committing pages that are committed already leaves them as they are, but
  // a guarded page would lose its protection: look before going back.
  MEMORY_BASIC_INFORMATION before{};
  if (from < page && VirtualQuery(g_space + from, &before, sizeof before) && before.State == MEM_RESERVE &&
      before.RegionSize >= page - from)
    return WOS_VIRTUAL_COMMIT(g_space + from, std::min(to, left) - from);
  return WOS_VIRTUAL_COMMIT(g_space + page, std::min(to, left) - page);
}

LONG CALLBACK on_fault(EXCEPTION_POINTERS* e) {
  const auto& r = *e->ExceptionRecord;
  if (r.ExceptionCode != EXCEPTION_ACCESS_VIOLATION || r.NumberParameters < 2) return EXCEPTION_CONTINUE_SEARCH;
  const std::uint64_t at = r.ExceptionInformation[1] - reinterpret_cast<std::uint64_t>(g_space);
  if (at >= g_space_size) return EXCEPTION_CONTINUE_SEARCH;
  for (const std::uint64_t v : kViews) {
    if (at < v || at >= v + kPhysicalSize) continue;
    if (r.ExceptionInformation[0] != 1) return EXCEPTION_CONTINUE_SEARCH;
    const std::uint32_t group = std::uint32_t((at - v) / kGroupBytes);
    GroupLock lock(group);
    // Not watched any more: another thread's write got here first, try again.
    if (g_watched[group].load(std::memory_order_relaxed)) {
      if (!protect_group(group, PAGE_READWRITE)) return EXCEPTION_CONTINUE_SEARCH;
      g_watched[group].store(0, std::memory_order_release);
    }
    return EXCEPTION_CONTINUE_EXECUTION;
  }
  return commit_at(at) ? EXCEPTION_CONTINUE_EXECUTION : EXCEPTION_CONTINUE_SEARCH;
}
}  // namespace

std::uint8_t* wos_map_guest_memory(std::uint64_t size) {
  // One placeholder for the whole space, then split it so each physical window
  // is a placeholder of its own.
  auto* base = static_cast<std::uint8_t*>(
      WOS_VIRTUAL_ALLOC2(nullptr, nullptr, size, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS));
  if (!base) {
    std::fprintf(stderr, "VirtualAlloc2 reserve failed: %lu\n", GetLastError());
    return nullptr;
  }
  for (const std::uint64_t v : kViews)
    if (!VirtualFree(base + v, kPhysicalSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER)) {
      std::fprintf(stderr, "placeholder split failed: %lu\n", GetLastError());
      return nullptr;
    }
  HANDLE section = WOS_CREATE_MAPPING(kPhysicalSize);
  if (!section) {
    std::fprintf(stderr, "CreateFileMapping failed: %lu\n", GetLastError());
    return nullptr;
  }
  for (const std::uint64_t v : kViews)
    if (!WOS_MAP_VIEW3(section, base + v, kPhysicalSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE)) {
      std::fprintf(stderr, "MapViewOfFile3 failed: %lu\n", GetLastError());
      return nullptr;
    }
  CloseHandle(section);  // the views keep it alive
  // Everything else: reserved in the remaining placeholders, committed by on_fault.
  const std::uint64_t pieces[3][2] = {{0, kViews[0]},
                                      {kViews[0] + kPhysicalSize, kViews[1] - (kViews[0] + kPhysicalSize)},
                                      {kViews[1] + kPhysicalSize, size - (kViews[1] + kPhysicalSize)}};
  for (const auto& p : pieces) {
    if (!p[1]) continue;
    if (!WOS_VIRTUAL_ALLOC2(nullptr, base + p[0], p[1], MEM_RESERVE | MEM_REPLACE_PLACEHOLDER, PAGE_NOACCESS)) {
      std::fprintf(stderr, "VirtualAlloc2 piece failed: %lu\n", GetLastError());
      return nullptr;
    }
  }
  g_space = base;
  g_space_size = size;
  if (!AddVectoredExceptionHandler(1, on_fault)) {
    std::fprintf(stderr, "AddVectoredExceptionHandler failed: %lu\n", GetLastError());
    return nullptr;
  }
  return base;
}

bool wos_protect_guest(std::uint8_t* at, std::uint64_t size, bool accessible) {
  DWORD old = 0;
  if (!WOS_VIRTUAL_COMMIT(at, size)) return false;
  return WOS_VIRTUAL_PROTECT(at, size, accessible ? PAGE_READWRITE : PAGE_NOACCESS, &old) != 0;
}

bool wos_watch_start(std::uint8_t* base) { return base && base == g_space; }

bool wos_watch_group(std::uint32_t group) {
  if (!g_space || group >= kGroups) return false;
  GroupLock lock(group);
  if (g_watched[group].load(std::memory_order_relaxed)) return true;
  g_watched[group].store(1, std::memory_order_release);
  if (protect_group(group, PAGE_READONLY)) return true;
  protect_group(group, PAGE_READWRITE);
  g_watched[group].store(0, std::memory_order_release);
  return false;
}

bool wos_watch_clean(std::uint32_t group) { return g_watched[group].load(std::memory_order_acquire) != 0; }

#else

std::uint8_t* wos_map_guest_memory(std::uint64_t size) {
  void* mem = mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
  if (mem == MAP_FAILED) {
    std::perror("mmap");
    return nullptr;
  }
  auto* base = static_cast<std::uint8_t*>(mem);
  const int fd = static_cast<int>(syscall(SYS_memfd_create, "wos-physical", 0));
  if (fd < 0 || ftruncate(fd, off_t(kPhysicalSize)) != 0) {
    std::perror("memfd");
    return nullptr;
  }
  for (const std::uint64_t v : kViews)
    if (mmap(base + v, kPhysicalSize, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0) == MAP_FAILED) {
      std::perror("mmap physical view");
      return nullptr;
    }
  close(fd);
  return base;
}

bool wos_protect_guest(std::uint8_t* at, std::uint64_t size, bool accessible) {
  return mprotect(at, size, accessible ? (PROT_READ | PROT_WRITE) : PROT_NONE) == 0;
}

bool wos_watch_start(std::uint8_t*) { return false; }
bool wos_watch_group(std::uint32_t) { return false; }
bool wos_watch_clean(std::uint32_t) { return false; }

#endif
