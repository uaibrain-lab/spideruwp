// SPDX-License-Identifier: MIT
// The guest address space on Linux and Windows (guest_memory.cpp).
#pragma once
#include <cstdint>

// Reserves and maps `size` bytes for the guest, with the two physical-memory
// windows (0xA0000000, 0xC0000000) sharing one 512 MB backing. nullptr on failure.
std::uint8_t* wos_map_guest_memory(std::uint64_t size);

// Makes [at, at + size) inaccessible or read/write again (page aligned).
bool wos_protect_guest(std::uint8_t* at, std::uint64_t size, bool accessible);

// Write watch on physical memory, so that whoever keeps a copy of a page learns
// that it changed without reading it again. A watched page is read-only in both
// windows; the first write to it, from any thread, marks its group of 16 pages
// changed and makes them writable again. Windows only: elsewhere
// wos_watch_start returns false.
// The operating system itself must not write to watched pages (a ReadFile
// straight into guest memory would fail): the kernel's file reads copy.
bool wos_watch_start(std::uint8_t* base);
constexpr std::uint32_t kWosWatchPages = 16;
// Watches a group (physical page number / 16). Read the pages after this, not before.
bool wos_watch_group(std::uint32_t group);
// Whether the group is watched and nobody has written to it since.
bool wos_watch_clean(std::uint32_t group);
