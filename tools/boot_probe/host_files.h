// SPDX-License-Identifier: MIT
// Reading the host's files. A UWP app may only reach a USB drive through the
// "FromApp" functions, which the C and C++ libraries do not use.
// Paths: UTF-8 in the app, the system's code page elsewhere on Windows.
#pragma once
#include <cstdint>
#include <cstdio>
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
