// SPDX-License-Identifier: MIT
#pragma once
// Marker lives under a trusted private AppContainer directory. Caller must
// validate every parent component and serialize operations per upload.
#ifdef _WIN32
#include <windows.h>
#include <string>
namespace uwp_files {
enum class QuarantineStatus { present, absent, error };
inline QuarantineStatus read_quarantine_marker(const std::wstring& trusted_path) noexcept {
  if (trusted_path.empty()) return QuarantineStatus::error;
  // Open once, without sharing deletion or writes: inspect the same object
  // whose contents we read, avoiding path-attribute TOCTOU.
  // Inspect the final directory entry itself, not a reparse target. Without
  // OPEN_REPARSE_POINT, a symlink to a valid 'Q' file could be trusted.
  CREATEFILE2_EXTENDED_PARAMETERS params{};
  params.dwSize = sizeof(params);
  params.dwFileFlags = FILE_FLAG_OPEN_REPARSE_POINT;
  HANDLE h = CreateFile2(trusted_path.c_str(), GENERIC_READ, FILE_SHARE_READ,
                         OPEN_EXISTING, &params);
  if (h == INVALID_HANDLE_VALUE) {
    // Only a genuinely absent final component is safe. Access denied,
    // sharing violations and missing parents must fail closed.
    return GetLastError() == ERROR_FILE_NOT_FOUND ? QuarantineStatus::absent
                                                   : QuarantineStatus::error;
  }
  FILE_ATTRIBUTE_TAG_INFO tag{};
  FILE_STANDARD_INFO standard{};
  const bool safe = GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) &&
                    (tag.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0 &&
                    GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard)) &&
                    !standard.Directory && standard.EndOfFile.QuadPart == 1;
  char value = 0; DWORD count = 0;
  const bool valid = safe && ReadFile(h, &value, 1, &count, nullptr) &&
                     count == 1 && value == 'Q';
  CloseHandle(h);
  return valid ? QuarantineStatus::present : QuarantineStatus::error;
}
inline bool persist_quarantine_marker(const std::wstring& trusted_path) noexcept {
  if (trusted_path.empty()) return false;
  HANDLE h = CreateFile2(trusted_path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, CREATE_NEW, nullptr);
  if (h == INVALID_HANDLE_VALUE)
    return read_quarantine_marker(trusted_path) == QuarantineStatus::present;
  char value = 'Q'; DWORD written = 0;
  bool ok = WriteFile(h, &value, 1, &written, nullptr) && written == 1 &&
            FlushFileBuffers(h);
  // Verify the exact newly created object, not a path that could be replaced.
  FILE_ATTRIBUTE_TAG_INFO tag{};
  FILE_STANDARD_INFO standard{};
  LARGE_INTEGER zero{};
  char check = 0;
  DWORD read = 0;
  ok = ok && GetFileInformationByHandleEx(h, FileAttributeTagInfo, &tag, sizeof(tag)) &&
       (tag.FileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) == 0 &&
       GetFileInformationByHandleEx(h, FileStandardInfo, &standard, sizeof(standard)) &&
       !standard.Directory && standard.EndOfFile.QuadPart == 1 &&
       SetFilePointerEx(h, zero, nullptr, FILE_BEGIN) &&
       ReadFile(h, &check, 1, &read, nullptr) && read == 1 && check == 'Q';
  CloseHandle(h);
  // Leave partial or invalid markers in place: recovery must fail closed.
  return ok;
}
inline bool recovery_permitted_by_marker(QuarantineStatus status) noexcept {
  return status == QuarantineStatus::absent;
}
} // namespace uwp_files
#endif
