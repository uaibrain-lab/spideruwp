// SPDX-License-Identifier: MIT
// The guest address space on Linux and Windows (guest_memory.cpp).
#pragma once
#include <cstdint>

// Reserves and maps `size` bytes for the guest, with the two physical-memory
// windows (0xA0000000, 0xC0000000) sharing one 512 MB backing. nullptr on failure.
std::uint8_t* wos_map_guest_memory(std::uint64_t size);

// Makes [at, at + size) inaccessible or read/write again (page aligned).
bool wos_protect_guest(std::uint8_t* at, std::uint64_t size, bool accessible);
