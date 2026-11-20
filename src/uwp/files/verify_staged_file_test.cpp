// SPDX-License-Identifier: MIT
#include "verify_staged_file.h"
#include <cstdio>
#include <fstream>
#include <iostream>
#include <string>
int main() {
  using namespace uwp_files;
  const std::string path = "verify_staged_file_fixture.tmp";
  const std::string payload = "abc";
  std::array<std::uint8_t,32> expected{};
  Sha256Stream h;
  if (!h.update(payload.data(),payload.size()) || !h.finish(expected)) return 1;
  { std::ofstream out(path, std::ios::binary | std::ios::trunc); out << payload; if (!out) return 2; }
  auto check = [&](FileHashError want, std::uint64_t size, const std::array<std::uint8_t,32>& digest) {
    return verify_staged_file(path,size,digest)==want;
  };
  bool ok = check(FileHashError::ok,3,expected)
    && check(FileHashError::size_mismatch,2,expected)
    && check(FileHashError::size_mismatch,4,expected)
    && check(FileHashError::invalid_expected_size,0,expected)
    && check(FileHashError::size_mismatch,UINT64_MAX,expected);
  auto bad = expected; bad[0] ^= 1;
  ok = ok && check(FileHashError::digest_mismatch,3,bad);
  std::remove(path.c_str());
  ok = ok && verify_staged_file(path,3,expected)==FileHashError::open_failed;
  if (!ok) return 3;
  std::cout << "VERIFY_STAGED_FILE_OK\n";
}
