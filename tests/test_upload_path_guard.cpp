#include "../src/uwp/files/upload_path_guard.h"
#include <cstdio>
#include <string>
int main() {
  const char* good[] = {"game/default.xex", "data/sub_dir/part-0001.bin", "A_1/file.name"};
  const char* bad[] = {"", "/root", "../secret", "a/../b", "a//b", "a/./b", "a\\b",
    "C:/drive", "a:%2f", "CON", "nul.txt", "folder/COM1.bin", "file.", "file ",
    "a?b", "a%2fb", "a\nfile", "a/", "a//"};
  for (const auto* p : good) if (!lan_upload::safe_relative_path(p)) {
    std::fprintf(stderr, "good rejected: %s\n", p); return 1;
  }
  for (const auto* p : bad) if (lan_upload::safe_relative_path(p)) {
    std::fprintf(stderr, "bad accepted: %s\n", p); return 2;
  }
  if (lan_upload::safe_relative_path(std::string(1025, 'a'))) return 3;
  if (lan_upload::safe_relative_path(std::string(256, 'a'))) return 4;
  std::puts("UPLOAD_PATH_GUARD_OK");
}
