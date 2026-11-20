// SPDX-License-Identifier: MIT
#pragma once
// WindowsStore-compatible staging primitive. The caller MUST provide a
// previously validated, app-owned staging directory; this class does not
// establish directory containment or protect against parent reparse races.
#if !defined(_WIN32)
#error "Windows-only handle-backed staging"
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "verify_open_stage.h"
#include <array>
#include <cstdint>
#include <string>
#include <limits>

namespace lan_upload {
class DurableStage final {
 public:
  DurableStage() = default;
  ~DurableStage() { close(); }
  DurableStage(const DurableStage&) = delete;
  DurableStage& operator=(const DurableStage&) = delete;
  bool create_new(const std::wstring& trusted_absolute_path) noexcept {
    if (handle_ != INVALID_HANDLE_VALUE || started_ || trusted_absolute_path.empty()) return false;
    CREATEFILE2_EXTENDED_PARAMETERS p{};
    p.dwSize = sizeof(p);
    p.dwFileAttributes = FILE_ATTRIBUTE_NORMAL;
    p.dwFileFlags = FILE_FLAG_OPEN_REPARSE_POINT;
    p.dwSecurityQosFlags = SECURITY_ANONYMOUS;
    HANDLE h = CreateFile2(trusted_absolute_path.c_str(), GENERIC_READ | GENERIC_WRITE,
                           0, CREATE_NEW, &p);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILE_ATTRIBUTE_TAG_INFO tag{};
    if (!GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) ||
        (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (tag.FileAttributes & FILE_ATTRIBUTE_DIRECTORY)) {
      CloseHandle(h);
      return false;
    }
    handle_ = h;
    started_ = true;
    return true;
  }
  bool append(std::uint64_t offset, const void* data, std::uint32_t length) noexcept {
    if (handle_ == INVALID_HANDLE_VALUE || poisoned_ || !data || !length || length > 4u*1024u*1024u ||
        offset != committed_ || offset > static_cast<std::uint64_t>(INT64_MAX) - length) return false;
    LARGE_INTEGER end{};
    if (!GetFileSizeEx(handle_, &end) || end.QuadPart < 0 ||
        static_cast<std::uint64_t>(end.QuadPart) != committed_) return fail();
    // No FILE_FLAG_OVERLAPPED: WriteFile uses the handle's current file pointer.
    LARGE_INTEGER at{};
    at.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFilePointerEx(handle_, at, nullptr, FILE_BEGIN)) return fail();
    DWORD written = 0;
    if (!WriteFile(handle_, data, length, &written, nullptr) || written != length) return fail();
    if (!FlushFileBuffers(handle_)) return fail();
    committed_ += length;
    return true;
  }
  std::uint64_t committed() const noexcept { return committed_; }
  bool poisoned() const noexcept { return poisoned_; }
  // Becomes true only after SHA-256 verification of the same locked handle and
  // a successful final flush/close. This is NOT proof of destination containment.
  bool verified_for_promotion() const noexcept {
    return verified_ && !poisoned_ && handle_ == INVALID_HANDLE_VALUE;
  }
  // A successful close is NOT upload promotion: the caller must still verify
  // SHA-256 and atomically publish from a trusted app-owned staging directory.
  // Never accept a caller-provided total without an authenticated manifest.
  bool flush_and_close(std::uint64_t expected_total) noexcept {
    if (handle_ == INVALID_HANDLE_VALUE || poisoned_) return false;
    if (committed_ != expected_total) return false; // may receive more chunks
    LARGE_INTEGER actual{};
    if (!GetFileSizeEx(handle_, &actual) || actual.QuadPart < 0 ||
        static_cast<std::uint64_t>(actual.QuadPart) != committed_) return fail();
    if (!FlushFileBuffers(handle_)) return fail();
    // A failed CloseHandle must never be reported as durable completion.
    HANDLE h = handle_;
    handle_ = INVALID_HANDLE_VALUE;
    if (!CloseHandle(h)) { poisoned_ = true; return false; }
    return true;
  }
  // Hash the *same* exclusively opened file that accepted the uploads.
  // No pathname re-open or client-provided "hash verified" boolean is trusted.
  // A digest mismatch/read error poisons the stage; never promote its path.
  // expected_total/digest MUST come from an authenticated server-side manifest.
  bool verify_and_close(std::uint64_t expected_total,
                        const std::array<std::uint8_t, 32>& expected_sha256) noexcept {
    if (handle_ == INVALID_HANDLE_VALUE || poisoned_ || !expected_total ||
        committed_ != expected_total) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(handle_, &size) || size.QuadPart < 0 ||
        static_cast<std::uint64_t>(size.QuadPart) != expected_total) return fail();
    LARGE_INTEGER beginning{};
    if (!SetFilePointerEx(handle_, beginning, nullptr, FILE_BEGIN)) return fail();
    struct HandleReader {
      HANDLE handle;
      std::int64_t read(std::uint8_t* buffer, std::size_t capacity) noexcept {
        if (capacity > 64u * 1024u) return -1;
        DWORD received = 0;
        if (!ReadFile(handle, buffer, static_cast<DWORD>(capacity), &received, nullptr))
          return -1;
        return static_cast<std::int64_t>(received);
      }
    };
    HandleReader reader{handle_};
    if (uwp_files::verify_open_stage(reader, expected_total, expected_sha256) !=
        uwp_files::OpenStageVerifyError::ok) return fail();
    if (!FlushFileBuffers(handle_)) return fail();
    HANDLE h = handle_;
    handle_ = INVALID_HANDLE_VALUE;
    if (!CloseHandle(h)) { poisoned_ = true; return false; }
    verified_ = true;
    return true;
  }
  void close() noexcept {
    if (handle_ != INVALID_HANDLE_VALUE) { CloseHandle(handle_); handle_ = INVALID_HANDLE_VALUE; }
  }
 private:
  bool fail() noexcept { poisoned_ = true; close(); return false; }
  HANDLE handle_ = INVALID_HANDLE_VALUE;
  std::uint64_t committed_ = 0;
  bool started_ = false;
  bool poisoned_ = false;
  bool verified_ = false;
};
} // namespace lan_upload
