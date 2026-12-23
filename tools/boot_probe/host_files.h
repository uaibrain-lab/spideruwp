// SPDX-License-Identifier: MIT
// Reading the host's files. A UWP app may only reach a USB drive through the
// "FromApp" functions, which the C and C++ libraries do not use.
// Paths: UTF-8 in the app, the system's code page elsewhere on Windows.
#pragma once
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

struct WosHostEntry {
  std::string name;
  bool directory = false;
  std::uint64_t size = 0;
};
// The entries of a folder; false when it cannot be read.
bool wos_host_list(const std::string& folder, std::vector<WosHostEntry>& out);
// Opens a file for reading.
std::FILE* wos_host_open(const std::string& path);

// The folder for the game's saves, which is written to: WOS_SAVE_DIR, or
// spideruwp/saves in the user's local application data. Empty when neither is known.
std::filesystem::path wos_save_root();
std::FILE* wos_save_open(const std::filesystem::path& path, bool create);  // create: new or emptied
bool wos_save_resize(std::FILE* fp, std::uint64_t size);
void wos_save_sync(std::FILE* fp);  // to the disk, not only to the system
// The last change of a file, as the game shows it: local time, in 100 ns since 1601.
std::uint64_t wos_save_time(const std::filesystem::path& path);
