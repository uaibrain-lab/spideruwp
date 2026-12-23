// SPDX-License-Identifier: MIT
// An open save: a root name the game chose ("save") standing for a host folder.
// kernel_content.cpp opens and closes saves, kernel_files.cpp serves their files.
#pragma once
#include <filesystem>
#include <string>

// Whether a name from the game can be a host file name inside the save folder.
bool wos_save_name_ok(const std::string& name);
void wos_save_mount(const std::string& root, const std::filesystem::path& folder);
// Closes the save's files; false when `root` is not mounted. `wrote`: the game
// wrote to it and every write reached the disk.
bool wos_save_unmount(const std::string& root, bool* wrote);
