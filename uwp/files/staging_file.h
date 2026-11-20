// SPDX-License-Identifier: MIT
// Portable staging-file prototype. NOT a secure Xbox AppContainer filesystem adapter.
#pragma once
#include "upload_session.h"
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
namespace uwp_files {
enum class StageError { ok, invalid_session, unsafe_stage, open_failed, invalid_chunk, write_failed, incomplete };
class StagingFile final {
 public:
  StagingFile(UploadSession& session, const std::filesystem::path& staging_path)
      : session_(session), path_(staging_path) {
    if (session.status() != SessionError::ok) { status_ = StageError::invalid_session; return; }
    std::error_code ec;
    // This is a prototype, not an atomic exclusive open. The production adapter
    // must use platform handles with no-follow and directory containment checks.
    if (std::filesystem::symlink_status(path_, ec).type() != std::filesystem::file_type::not_found) {
      status_ = StageError::unsafe_stage; return;
    }
    file_.open(path_, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!file_) status_ = StageError::open_failed;
  }
  StagingFile(const StagingFile&) = delete;
  StagingFile& operator=(const StagingFile&) = delete;
  StageError status() const noexcept { return status_; }
  StageError append(std::uint64_t offset, const char* data, std::uint64_t size) {
    if (status_ != StageError::ok) return status_;
    if (!data || session_.check(offset, size) != ChunkError::ok) return StageError::invalid_chunk;
    file_.seekp(static_cast<std::streamoff>(offset), std::ios::beg);
    file_.write(data, static_cast<std::streamsize>(size));
    file_.flush();
    if (!file_) { status_ = StageError::write_failed; return status_; }
    // flush() is NOT fsync/FlushFileBuffers; no crash-durability guarantee.
    if (session_.commit(offset, size) != SessionError::ok) {
      status_ = StageError::write_failed; return status_;
    }
    return StageError::ok;
  }
  StageError complete() {
    if (status_ != StageError::ok) return status_;
    if (session_.committed() != session_.total()) return StageError::incomplete;
    file_.close();
    if (session_.finalize() != SessionError::ok) return StageError::incomplete;
    return StageError::ok;
  }
 private:
  UploadSession& session_;
  std::filesystem::path path_;
  std::ofstream file_;
  StageError status_ = StageError::ok;
};
} // namespace uwp_files
