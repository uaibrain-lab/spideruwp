// SPDX-License-Identifier: MIT
#pragma once
// Marker lives under a trusted private AppContainer directory. Caller must
// validate every parent component and serialize operations per upload.
#ifdef _WIN32
#include <windows.h>
#include <string>
namespace uwp_files {
enum class QuarantineStatus { present, absent, error };
// Validate each existing ancestor before marker access. This is a fail-closed
// preflight, not an atomic containment guarantee: callers must hold a private
// AppContainer root and serialize writers; directory replacement still needs
// handle-relative operations before exposing a LAN listener.
// Reject ambiguous Win32 path syntax before any filesystem access. This is
// lexical hardening only, not a replacement for handle-relative containment.
inline bool quarantine_path_lexically_safe(const std::wstring& path) noexcept {
  if (path.size() < 4 || path[1] != L':' ||
      !((path[0] >= L'A' && path[0] <= L'Z') ||
        (path[0] >= L'a' && path[0] <= L'z')) ||
      (path[2] != L'\\\\' && path[2] != L'/')) return false;
  size_t begin = 3;
  while (begin < path.size()) {
    const size_t end = path.find_first_of(L"\\\\/", begin);
    const size_t stop = end == std::wstring::npos ? path.size() : end;
    if (stop == begin) return false;
    const std::wstring part = path.substr(begin, stop - begin);
    if (part == L"." || part == L".." || part.back() == L'.' ||
        part.back() == L' ' || part.find(L':') != std::wstring::npos) return false;
    for (wchar_t c : part) if (c < 32 || c == L'"' || c == L'<' ||
                              c == L'>' || c == L'|' || c == L'*' || c == L'?') return false;
    if (end == std::wstring::npos) return true;
    begin = end + 1;
  }
  return false;
}
inline bool quarantine_parent_preflight(const std::wstring& path) noexcept {
  if (!quarantine_path_lexically_safe(path)) return false;
  const auto slash = path.find_last_of(L"\\/");
  if (slash == std::wstring::npos || slash == 0) return false;
  const std::wstring parent = path.substr(0, slash);
  if (parent.size() < 3 || parent[1] != L':' ||
      (parent[2] != L'\\' && parent[2] != L'/')) return false;
  CREATEFILE2_EXTENDED_PARAMETERS params{};
  params.dwSize = sizeof(params);
  params.dwFileFlags = FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT;
  for (size_t end = 3; end <= parent.size();) {
    const size_t next = parent.find_first_of(L"\\/", end);
    const std::wstring component = parent.substr(0, next);
    HANDLE h = CreateFile2(component.c_str(), FILE_READ_ATTRIBUTES,
                           FILE_SHARE_READ, OPEN_EXISTING, &params);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILE_ATTRIBUTE_TAG_INFO info{};
    const bool ok = GetFileInformationByHandleEx(
        h, FileAttributeTagInfo, &info, sizeof(info)) &&
        (info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
        (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
    CloseHandle(h);
    if (!ok) return false;
    if (next == std::wstring::npos) break;
    end = next + 1;
  }
  return true;
}

inline QuarantineStatus read_quarantine_marker(const std::wstring& trusted_path) noexcept {
  if (trusted_path.empty() || !quarantine_parent_preflight(trusted_path)) return QuarantineStatus::error;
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
  if (trusted_path.empty() || !quarantine_parent_preflight(trusted_path)) return false;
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
