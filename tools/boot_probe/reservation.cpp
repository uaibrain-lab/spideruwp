// SPDX-License-Identifier: MIT
// PowerPC load-reserve / store-conditional for the recompiled code (see the
// declarations in wos_mmio.h). Each doubleword hashes to a version counter;
// a successful conditional store bumps it, and a conditional store succeeds
// only if the version is still the one its reserving load saw. That rejects
// the ABA interleavings a plain compare-and-swap lets through, which lose
// entries from lock-free lists.
#include <atomic>
#include <cstdint>
#include <cstring>
#include <x86intrin.h>

namespace {
constexpr std::uint32_t kBuckets = 1u << 16;
std::atomic<std::uint32_t> g_version[kBuckets];  // odd: a conditional store is in progress
thread_local std::uint32_t t_addr = 1;  // reserved doubleword; 1 = none
thread_local std::uint32_t t_version = 0;

std::uint32_t bucket(std::uint32_t ea) { return ((ea >> 3) ^ (ea >> 19)) & (kBuckets - 1); }

void reserve(std::uint32_t ea) {
  t_addr = ea & ~7u;
  const auto& version = g_version[bucket(ea)];
  while ((t_version = version.load(std::memory_order_acquire)) & 1) _mm_pause();
}

template <typename T>
bool store_conditional(std::uint8_t* base, std::uint32_t ea, T expected, T value) {
  if ((ea & ~7u) != t_addr) return false;
  t_addr = 1;
  auto& version = g_version[bucket(ea)];
  std::uint32_t seen = t_version;
  // Taken or changed by another store since the load: the reservation is lost.
  if (!version.compare_exchange_strong(seen, t_version + 1, std::memory_order_acquire)) return false;
  // (Plain stores by other threads do not go through here, hence the compare.)
  const bool ok = __atomic_compare_exchange_n(reinterpret_cast<T*>(base + ea), &expected, value, false,
                                              __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST);
  version.store(ok ? t_version + 2 : t_version, std::memory_order_release);
  return ok;
}
}  // namespace

std::uint32_t wos_lwarx32(std::uint8_t* base, std::uint32_t ea) {
  reserve(ea);
  return __atomic_load_n(reinterpret_cast<std::uint32_t*>(base + ea), __ATOMIC_SEQ_CST);
}
std::uint64_t wos_lwarx64(std::uint8_t* base, std::uint32_t ea) {
  reserve(ea);
  return __atomic_load_n(reinterpret_cast<std::uint64_t*>(base + ea), __ATOMIC_SEQ_CST);
}
bool wos_stwcx32(std::uint8_t* base, std::uint32_t ea, std::int32_t expected, std::uint32_t value) {
  return store_conditional<std::uint32_t>(base, ea, static_cast<std::uint32_t>(expected), value);
}
bool wos_stwcx64(std::uint8_t* base, std::uint32_t ea, std::int64_t expected, std::uint64_t value) {
  return store_conditional<std::uint64_t>(base, ea, static_cast<std::uint64_t>(expected), value);
}
