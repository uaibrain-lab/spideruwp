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
// views of one pagefile-backed section (MapViewOfFile3); the rest is committed.
#include "guest_memory.h"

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
#define WOS_VIRTUAL_ALLOC2(p, a, s, t, prot) VirtualAlloc2FromApp((p), (a), (s), (t), (prot), nullptr, 0)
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
  // Everything else: committed read/write memory in the remaining placeholders.
  const std::uint64_t pieces[3][2] = {{0, kViews[0]},
                                      {kViews[0] + kPhysicalSize, kViews[1] - (kViews[0] + kPhysicalSize)},
                                      {kViews[1] + kPhysicalSize, size - (kViews[1] + kPhysicalSize)}};
  for (const auto& p : pieces) {
    if (!p[1]) continue;
    if (!WOS_VIRTUAL_ALLOC2(nullptr, base + p[0], p[1], MEM_RESERVE | MEM_COMMIT | MEM_REPLACE_PLACEHOLDER,
                            PAGE_READWRITE)) {
      std::fprintf(stderr, "VirtualAlloc2 commit failed: %lu\n", GetLastError());
      return nullptr;
    }
  }
  return base;
}

bool wos_protect_guest(std::uint8_t* at, std::uint64_t size, bool accessible) {
  DWORD old = 0;
  return VirtualProtect(at, size, accessible ? PAGE_READWRITE : PAGE_NOACCESS, &old) != 0;
}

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

#endif
