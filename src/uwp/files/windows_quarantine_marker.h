// SPDX-License-Identifier: MIT
#pragma once
// Persistent, fail-closed quarantine marker for an already validated private
// AppContainer staging directory. Never pass a client-controlled path here.
#ifdef _WIN32
#include <windows.h>
#include <string>
namespace uwp_files {
enum class QuarantineStatus { present, absent, error };
inline QuarantineStatus read_quarantine_marker(const std::wstring& trusted_path) noexcept {
  if (trusted_path.empty()) return QuarantineStatus::error;
  WIN32_FILE_ATTRIBUTE_DATA info{};
  if (!GetFileAttributesExW(trusted_path.c_str(), GetFileExInfoStandard, &info)) {
    return GetLastError() == ERROR_FILE_NOT_FOUND ? QuarantineStatus::absent
                                                   : QuarantineStatus::error;
  }
  if ((info.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) != 0 ||
      info.nFileSizeHigh != 0 || info.nFileSizeLow != 1) return QuarantineStatus::error;
  HANDLE h = CreateFile2(trusted_path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                         OPEN_EXISTING, nullptr);
  if (h == INVALID_HANDLE_VALUE) return QuarantineStatus::error;
  FILE_ATTRIBUTE_TAG_INFO tag{};
  const bool safe = GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) &&
                    (tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
  char value = 0; DWORD count = 0;
  const bool valid = safe && ReadFile(h, &value, 1, &count, nullptr) && count == 1 && value == 'Q';
  CloseHandle(h);
  return valid ? QuarantineStatus::present : QuarantineStatus::error;
}
// Marker is created *before* reporting rollback failure to the caller.
// CREATE_NEW prevents overwriting a prior marker. Failure must block resume.
inline bool persist_quarantine_marker(const std::wstring& trusted_path) noexcept {
  if (trusted_path.empty()) return false;
  HANDLE h = CreateFile2(trusted_path.c_str(), GENERIC_WRITE, 0, CREATE_NEW, nullptr);
  if (h == INVALID_HANDLE_VALUE) return read_quarantine_marker(trusted_path) == QuarantineStatus::present;
  char value = 'Q'; DWORD written = 0;
  const bool ok = WriteFile(h, &value, 1, &written, nullptr) && written == 1 &&
                  FlushFileBuffers(h);
  CloseHandle(h);
  // An incomplete marker is deliberately left in place, blocking recovery.
  return ok;
}
inline bool recovery_permitted_by_marker(QuarantineStatus status) noexcept {
  return status == QuarantineStatus::absent;
}
} // namespace uwp_files
#endif
