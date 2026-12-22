// SPDX-License-Identifier: MIT
#include "host_files.h"

#include <filesystem>

#if defined(_WIN32) && defined(WINAPI_FAMILY)
#include <windows.h>
#if WINAPI_FAMILY == WINAPI_FAMILY_APP
#define WOS_FROM_APP 1
#include <fcntl.h>
#include <io.h>
#if defined(__MINGW32__)
extern "C" {
HANDLE WINAPI CreateFileFromAppW(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
HANDLE WINAPI FindFirstFileExFromAppW(LPCWSTR, FINDEX_INFO_LEVELS, LPVOID, FINDEX_SEARCH_OPS, LPVOID, DWORD);
}
#else
#include <fileapifromapp.h>
#endif
#endif
#endif

#if defined(WOS_FROM_APP)
namespace {
std::wstring wide(const std::string& s) {
  std::wstring w(std::size_t(MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), int(w.size()));
  for (wchar_t& c : w)
    if (c == L'/') c = L'\\';
  return w;
}
std::string narrow(const wchar_t* w) {
  const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
  std::string s(std::size_t(n > 0 ? n - 1 : 0), '\0');
  if (n > 1) WideCharToMultiByte(CP_UTF8, 0, w, -1, s.data(), n, nullptr, nullptr);
  return s;
}
}  // namespace

bool wos_host_list(const std::string& folder, std::vector<WosHostEntry>& out) {
  out.clear();
  std::wstring pattern = wide(folder);
  if (!pattern.empty() && pattern.back() != L'\\') pattern += L'\\';
  pattern += L'*';
  WIN32_FIND_DATAW d{};
  const HANDLE h = FindFirstFileExFromAppW(pattern.c_str(), FindExInfoBasic, &d, FindExSearchNameMatch, nullptr,
                                           FIND_FIRST_EX_LARGE_FETCH);
  if (h == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
  do {
    const std::wstring_view n = d.cFileName;
    if (n == L"." || n == L"..") continue;
    out.push_back({narrow(d.cFileName), (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0,
                   (std::uint64_t(d.nFileSizeHigh) << 32) | d.nFileSizeLow});
  } while (FindNextFileW(h, &d));
  FindClose(h);
  return true;
}

std::FILE* wos_host_open(const std::string& path) {
  const HANDLE h = CreateFileFromAppW(wide(path).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return nullptr;
  const int fd = _open_osfhandle(reinterpret_cast<intptr_t>(h), _O_RDONLY | _O_BINARY);
  if (fd < 0) {
    CloseHandle(h);
    return nullptr;
  }
  return _fdopen(fd, "rb");
}
#else
bool wos_host_list(const std::string& folder, std::vector<WosHostEntry>& out) {
  out.clear();
  std::error_code ec;
  for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code each;
    WosHostEntry e;
    e.name = it->path().filename().string();
    e.directory = it->is_directory(each);
    if (!e.directory) e.size = std::uint64_t(it->file_size(each));
    if (!each) out.push_back(std::move(e));
  }
  return !ec;
}
std::FILE* wos_host_open(const std::string& path) { return std::fopen(path.c_str(), "rb"); }
#endif
