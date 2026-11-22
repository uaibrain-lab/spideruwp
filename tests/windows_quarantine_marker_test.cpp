// SPDX-License-Identifier: MIT
#include "../src/uwp/files/windows_quarantine_marker.h"
#ifdef _WIN32
#include <windows.h>
#include <string>
int main() {
  using namespace uwp_files;
  wchar_t dir[MAX_PATH]{};
  const DWORD n = GetTempPathW(MAX_PATH, dir);
  if (!n || n >= MAX_PATH) return 1;
  const std::wstring base = std::wstring(dir) + L"uwp_quarantine_test_" +
                            std::to_wstring(GetCurrentProcessId());
  const std::wstring path = base + L".marker";
  const std::wstring target = base + L".target";
  const std::wstring link = base + L".link";
  DeleteFileW(path.c_str());
  DeleteFileW(target.c_str());
  DeleteFileW(link.c_str());
  if (read_quarantine_marker(path) != QuarantineStatus::absent) return 2;
  if (!persist_quarantine_marker(path)) return 3;
  if (read_quarantine_marker(path) != QuarantineStatus::present) return 4;
  if (recovery_permitted_by_marker(read_quarantine_marker(path))) return 5;
  if (!persist_quarantine_marker(path)) return 6;
  // Existing marker with invalid contents must fail closed.
  HANDLE h = CreateFile2(path.c_str(), GENERIC_WRITE, 0, OPEN_EXISTING, nullptr);
  if (h == INVALID_HANDLE_VALUE) return 7;
  char bad = 'X'; DWORD written = 0;
  const bool changed = SetFilePointer(h, 0, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                       WriteFile(h, &bad, 1, &written, nullptr) && written == 1 &&
                       FlushFileBuffers(h);
  CloseHandle(h);
  if (!changed || read_quarantine_marker(path) != QuarantineStatus::error) return 8;
  if (persist_quarantine_marker(path)) return 9;
  // Oversized markers must not be accepted, even with a valid first byte.
  h = CreateFile2(path.c_str(), GENERIC_WRITE, 0, OPEN_EXISTING, nullptr);
  if (h == INVALID_HANDLE_VALUE) return 10;
  const char oversized[2] = {'Q', 'Q'};
  written = 0;
  const bool expanded = SetFilePointer(h, 0, nullptr, FILE_BEGIN) != INVALID_SET_FILE_POINTER &&
                        WriteFile(h, oversized, 2, &written, nullptr) && written == 2 &&
                        FlushFileBuffers(h);
  CloseHandle(h);
  if (!expanded || read_quarantine_marker(path) != QuarantineStatus::error) return 11;
  // A directory is not an absent final marker.
  if (!CreateDirectoryW(target.c_str(), nullptr)) return 12;
  if (read_quarantine_marker(target) != QuarantineStatus::error) return 13;
  RemoveDirectoryW(target.c_str());
  // Symlink creation may require Developer Mode / privilege. If supported,
  // ensure a link to a valid marker is rejected rather than followed.
  DeleteFileW(path.c_str());
  if (!persist_quarantine_marker(path)) return 14;
  if (CreateSymbolicLinkW(link.c_str(), path.c_str(), 0)) {
    if (read_quarantine_marker(link) != QuarantineStatus::error) return 15;
    DeleteFileW(link.c_str());
  }
  DeleteFileW(path.c_str());
  return 0;
}
#else
int main() { return 0; }
#endif
