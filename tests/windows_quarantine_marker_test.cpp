// SPDX-License-Identifier: MIT
#include "../src/uwp/files/windows_quarantine_marker.h"
#ifdef _WIN32
#include <windows.h>
#include <string>
int main() {
  using namespace uwp_files;
  wchar_t dir[MAX_PATH]{};
  if (!GetTempPathW(MAX_PATH, dir)) return 1;
  std::wstring path = std::wstring(dir) + L"uwp_quarantine_test_" + std::to_wstring(GetCurrentProcessId()) + L".marker";
  DeleteFileW(path.c_str());
  if (read_quarantine_marker(path) != QuarantineStatus::absent) return 2;
  if (!persist_quarantine_marker(path)) return 3;
  if (read_quarantine_marker(path) != QuarantineStatus::present) return 4;
  if (recovery_permitted_by_marker(read_quarantine_marker(path))) return 5;
  if (!persist_quarantine_marker(path)) return 6;
  DeleteFileW(path.c_str());
  return 0;
}
#else
int main() { return 0; }
#endif
