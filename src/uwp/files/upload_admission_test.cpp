// SPDX-License-Identifier: MIT
#include "upload_admission.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <string>
#define CHECK(x) do { if (!(x)) { std::cerr << "CHECK failed: " #x << "\n"; std::abort(); } } while (false)
int main() {
  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path();
  uwp_files::UploadAdmission good(root, 0, 0);
  auto a = good.acquire(1024);
  CHECK(static_cast<bool>(a));
  CHECK(good.reserved() == 1024);
  auto b = good.acquire(2048);
  CHECK(static_cast<bool>(b));
  CHECK(good.reserved() == 3072);
  b.reset();
  CHECK(good.reserved() == 1024);
  a.reset();
  CHECK(good.reserved() == 0);
  CHECK(!good.acquire(0));
  CHECK(!good.acquire(UINT64_MAX));
  uwp_files::UploadAdmission no_space(root, UINT64_MAX, 0);
  CHECK(!no_space.acquire(1));
  uwp_files::UploadAdmission invalid(root, 0, 101);
  CHECK(!invalid.acquire(1));
  uwp_files::UploadAdmission absent(root / "uwp_files_nonexistent_admission_98441", 0, 0);
  CHECK(!absent.acquire(1));
  std::cout << "UPLOAD_ADMISSION_OK\n";
}
