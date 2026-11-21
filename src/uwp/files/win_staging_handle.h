// SPDX-License-Identifier: MIT
#pragma once
// Windows/UWP staging writer for an ALREADY OPEN, exclusively owned file HANDLE.
// The caller must establish AppContainer-authorized root containment, reject
// reparse points, and hold exclusive ownership for the entire upload lifetime.
// Never pass a client-supplied path directly to this adapter.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstdint>
#include <limits>
namespace uwp_files {
class WinStagingHandle {
 public:
  explicit WinStagingHandle(HANDLE h) noexcept : h_(h) {}
  WinStagingHandle(const WinStagingHandle&) = delete;
  WinStagingHandle& operator=(const WinStagingHandle&) = delete;
  bool valid() const noexcept { return h_ != nullptr && h_ != INVALID_HANDLE_VALUE; }
  // Fail closed for directory/reparse handles. The owning caller must also
  // verify the entire directory chain at open time.
  bool regular_file() const noexcept {
    if (!valid()) return false;
    FILE_ATTRIBUTE_TAG_INFO info{};
    if (!GetFileInformationByHandleEx(h_, FileAttributeTagInfo, &info, sizeof(info))) return false;
    return (info.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0;
  }
  bool size(std::uint64_t& result) const noexcept {
    if (!regular_file()) return false;
    LARGE_INTEGER n{};
    if (!GetFileSizeEx(h_, &n) || n.QuadPart < 0) return false;
    result = static_cast<std::uint64_t>(n.QuadPart);
    return true;
  }
  // Writes at exact expected EOF; reports success only after FlushFileBuffers.
  // On failure the caller MUST invoke rollback(expected) and quarantine if it fails.
  bool append_durable(std::uint64_t expected, const void* data, std::uint32_t count) noexcept {
    if (!regular_file() || !data || count == 0 ||
        expected > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max()) ||
        count > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max()) - expected)
      return false;
    std::uint64_t actual = 0;
    if (!size(actual) || actual != expected) return false;
    LARGE_INTEGER position{};
    position.QuadPart = static_cast<LONGLONG>(expected);
    if (!SetFilePointerEx(h_, position, nullptr, FILE_BEGIN)) return false;
    DWORD written = 0;
    if (!WriteFile(h_, data, count, &written, nullptr) || written != count) return false;
    return FlushFileBuffers(h_) != 0;
  }
  bool rollback_durable(std::uint64_t offset) noexcept {
    if (!regular_file() || offset > static_cast<std::uint64_t>(std::numeric_limits<LONGLONG>::max()))
      return false;
    std::uint64_t actual = 0;
    if (!size(actual) || actual < offset) return false;
    FILE_END_OF_FILE_INFO end{};
    end.EndOfFile.QuadPart = static_cast<LONGLONG>(offset);
    if (!SetFileInformationByHandle(h_, FileEndOfFileInfo, &end, sizeof(end))) return false;
    return FlushFileBuffers(h_) != 0;
  }
 private:
  HANDLE h_; // Borrowed: caller owns closing handle; never close it here.
};
} // namespace uwp_files
#endif
