// SPDX-License-Identifier: MIT
// Transport-independent upload session. No networking, authentication or filesystem access.
// Caller must authenticate each request and durably persist each chunk before commit().
#pragma once
#include "upload_range.h"
#include "safe_filename.h"
#include <cstdint>
#include <string>
#include <string_view>
namespace uwp_files {
enum class SessionError { ok, invalid_name, invalid_total, chunk_invalid, incomplete, already_finalized };
class UploadSession final {
 public:
  static constexpr std::uint64_t kMaxFileBytes = 64ULL * 1024 * 1024 * 1024;
  UploadSession(std::u16string_view name, std::uint64_t total) : name_(name), total_(total) {
    if (validate_name(name) != NameError::ok) error_ = SessionError::invalid_name;
    else if (total == 0 || total > kMaxFileBytes) error_ = SessionError::invalid_total;
  }
  SessionError status() const noexcept { return error_; }
  std::uint64_t committed() const noexcept { return committed_; }
  std::uint64_t total() const noexcept { return total_; }
  std::u16string_view name() const noexcept { return name_; }
  bool finalized() const noexcept { return finalized_; }
  ChunkError check(std::uint64_t offset, std::uint64_t length) const noexcept {
    if (error_ != SessionError::ok || finalized_) return ChunkError::completed;
    return validate_chunk({offset, length, total_, committed_});
  }
  // Call ONLY after a successful durable write of exactly length bytes.
  SessionError commit(std::uint64_t offset, std::uint64_t length) noexcept {
    if (error_ != SessionError::ok) return error_;
    if (finalized_) return SessionError::already_finalized;
    if (check(offset, length) != ChunkError::ok) return SessionError::chunk_invalid;
    committed_ += length;
    return SessionError::ok;
  }
  SessionError finalize() noexcept {
    if (error_ != SessionError::ok) return error_;
    if (finalized_) return SessionError::already_finalized;
    if (committed_ != total_) return SessionError::incomplete;
    finalized_ = true;
    return SessionError::ok;
  }
 private:
  std::u16string name_;
  std::uint64_t total_ = 0;
  std::uint64_t committed_ = 0;
  SessionError error_ = SessionError::ok;
  bool finalized_ = false;
};
} // namespace uwp_files
