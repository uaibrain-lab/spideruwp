// SPDX-License-Identifier: MIT
#pragma once
// Server-side admission policy for an app-owned upload staging volume.
// Inputs MUST come from trusted filesystem queries and authenticated quotas,
// never from an HTTP client's claimed free-space value.
#include <cstdint>
#include <limits>
namespace uwp_files {
enum class SpaceDecision { allow, invalid_request, unknown_space, quota_exceeded, disk_full };
struct SpaceSnapshot {
  std::uint64_t available_bytes = 0;
  std::uint64_t reserved_bytes = 0;
  std::uint64_t quota_bytes = 0;
  std::uint64_t used_bytes = 0;
  std::uint64_t safety_margin_bytes = 0;
  bool disk_query_succeeded = false;
};
inline SpaceDecision admit_staged_upload(const SpaceSnapshot& s,
                                        std::uint64_t remaining_bytes) noexcept {
  if (!remaining_bytes) return SpaceDecision::invalid_request;
  if (!s.disk_query_succeeded) return SpaceDecision::unknown_space;
  // Subtractions avoid wraparound even at UINT64_MAX.
  if (s.used_bytes > s.quota_bytes ||
      s.reserved_bytes > s.quota_bytes - s.used_bytes ||
      remaining_bytes > s.quota_bytes - s.used_bytes - s.reserved_bytes)
    return SpaceDecision::quota_exceeded;
  if (s.safety_margin_bytes > s.available_bytes ||
      s.reserved_bytes > s.available_bytes - s.safety_margin_bytes ||
      remaining_bytes > s.available_bytes - s.safety_margin_bytes - s.reserved_bytes)
    return SpaceDecision::disk_full;
  return SpaceDecision::allow;
}
} // namespace uwp_files
