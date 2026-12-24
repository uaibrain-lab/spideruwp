// SPDX-License-Identifier: MIT
#include "host_files.h"

#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <sys/stat.h>
#include <sys/types.h>
#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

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
    try {
      e.name = it->path().filename().string();
    } catch (const std::exception&) {
      continue;  // Windows: a name with letters the PC's code page has not
    }
    e.directory = it->is_directory(each);
    if (!e.directory) e.size = std::uint64_t(it->file_size(each));
    if (!each) out.push_back(std::move(e));
  }
  return !ec;
}
std::FILE* wos_host_open(const std::string& path) { return std::fopen(path.c_str(), "rb"); }
#endif

#if defined(_WIN32)
std::filesystem::path wos_save_root() {
  if (const wchar_t* set = _wgetenv(L"WOS_SAVE_DIR"); set && *set) return set;
  if (const wchar_t* local = _wgetenv(L"LOCALAPPDATA"); local && *local)
    return std::filesystem::path(local) / "spideruwp" / "saves";
  return {};
}
std::FILE* wos_save_open(const std::filesystem::path& path, bool create) {
  return _wfopen(path.c_str(), create ? L"w+b" : L"r+b");
}
bool wos_save_resize(std::FILE* fp, std::uint64_t size) {
  return std::fflush(fp) == 0 && _chsize_s(_fileno(fp), static_cast<long long>(size)) == 0;
}
void wos_save_sync(std::FILE* fp) {
  if (std::fflush(fp) == 0) _commit(_fileno(fp));
}
#else
std::filesystem::path wos_save_root() {
  if (const char* set = std::getenv("WOS_SAVE_DIR"); set && *set) return set;
  if (const char* home = std::getenv("HOME"); home && *home)
    return std::filesystem::path(home) / ".local/share/spideruwp/saves";
  return {};
}
std::FILE* wos_save_open(const std::filesystem::path& path, bool create) {
  return std::fopen(path.c_str(), create ? "w+b" : "r+b");
}
bool wos_save_resize(std::FILE* fp, std::uint64_t size) {
  return std::fflush(fp) == 0 && ftruncate(fileno(fp), static_cast<off_t>(size)) == 0;
}
void wos_save_sync(std::FILE* fp) {
  if (std::fflush(fp) == 0) fsync(fileno(fp));
}
#endif

std::uint64_t wos_save_time(const std::filesystem::path& path) {
#if defined(_WIN32)
  struct _stat64 st{};
  if (_wstat64(path.c_str(), &st) != 0) return 0;
  const __time64_t t = st.st_mtime;
  std::tm local{};
  if (_localtime64_s(&local, &t) != 0) return 0;
  const long long shown = _mkgmtime64(&local);
#else
  struct stat st{};
  if (::stat(path.c_str(), &st) != 0) return 0;
  std::tm local{};
  if (!localtime_r(&st.st_mtime, &local)) return 0;
  const long long shown = timegm(&local);
#endif
  return static_cast<std::uint64_t>(shown + 11644473600ll) * 10000000ull;
}
