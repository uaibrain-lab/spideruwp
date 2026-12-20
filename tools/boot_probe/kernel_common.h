// SPDX-License-Identifier: MIT
// Shared helpers for the boot probe's clean-room kernel (kernel_*.cpp).
#pragma once
#include "ppc_recomp_shared.h"
#include "wos_import_log.h"

#include <cstdint>
#include <cstring>

#define WOS_IMPORT(name) PPC_FUNC(__imp__##name)

namespace wos_kernel {

inline std::uint8_t rd8(const std::uint8_t* base, std::uint32_t a) { return base[a]; }
inline std::uint16_t rd16(const std::uint8_t* base, std::uint32_t a) {
  std::uint16_t v;
  std::memcpy(&v, base + a, 2);
  return __builtin_bswap16(v);
}
inline std::uint32_t rd32(const std::uint8_t* base, std::uint32_t a) {
  std::uint32_t v;
  std::memcpy(&v, base + a, 4);
  return __builtin_bswap32(v);
}
inline std::uint64_t rd64(const std::uint8_t* base, std::uint32_t a) {
  std::uint64_t v;
  std::memcpy(&v, base + a, 8);
  return __builtin_bswap64(v);
}
inline void wr8(std::uint8_t* base, std::uint32_t a, std::uint8_t v) { base[a] = v; }
inline void wr16(std::uint8_t* base, std::uint32_t a, std::uint16_t v) {
  v = __builtin_bswap16(v);
  std::memcpy(base + a, &v, 2);
}
inline void wr32(std::uint8_t* base, std::uint32_t a, std::uint32_t v) {
  v = __builtin_bswap32(v);
  std::memcpy(base + a, &v, 4);
}
inline void wr64(std::uint8_t* base, std::uint32_t a, std::uint64_t v) {
  v = __builtin_bswap64(v);
  std::memcpy(base + a, &v, 8);
}

// Thread-safe bump allocator over the probe's guest heap (zeroed memory).
// Returns 0 when exhausted.
std::uint32_t guest_alloc(std::uint32_t size, std::uint32_t align = 16);

constexpr std::uint32_t kStatusSuccess = 0x00000000u;
constexpr std::uint32_t kStatusTimeout = 0x00000102u;
constexpr std::uint32_t kStatusAbandoned = 0x00000080u;
constexpr std::uint32_t kStatusUnsuccessful = 0xC0000001u;
constexpr std::uint32_t kStatusInvalidHandle = 0xC0000008u;
constexpr std::uint32_t kStatusInvalidParameter = 0xC000000Du;
constexpr std::uint32_t kStatusEndOfFile = 0xC0000011u;
constexpr std::uint32_t kStatusNoMemory = 0xC0000017u;
constexpr std::uint32_t kStatusObjectNameNotFound = 0xC0000034u;
constexpr std::uint32_t kStatusObjectPathNotFound = 0xC000003Au;
constexpr std::uint32_t kStatusNotImplemented = 0xC0000002u;

}  // namespace wos_kernel
