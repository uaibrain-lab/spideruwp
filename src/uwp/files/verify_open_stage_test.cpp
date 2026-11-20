// SPDX-License-Identifier: MIT
#include "verify_open_stage.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <string>

namespace {
using uwp_files::OpenStageVerifyError;
using uwp_files::verify_open_stage;

struct File {
  std::FILE* fp = std::tmpfile();
  explicit File(const char* bytes) {
    if (!fp) std::abort();
    if (std::fwrite(bytes, 1, std::strlen(bytes), fp) != std::strlen(bytes)) std::abort();
    std::fflush(fp);
    std::rewind(fp);
  }
  ~File() { if (fp) std::fclose(fp); }
  File(const File&) = delete;
  File& operator=(const File&) = delete;
};
struct Reader {
  std::FILE* file;
  std::size_t max_bytes;
  std::int64_t read(std::uint8_t* dst, std::size_t cap) noexcept {
    const auto n = std::fread(dst, 1, std::min(cap, max_bytes), file);
    if (!n && std::ferror(file)) return -1;
    return static_cast<std::int64_t>(n);
  }
};
struct BadReader {
  int response;
  std::int64_t read(std::uint8_t*, std::size_t cap) noexcept {
    return response == 1 ? static_cast<std::int64_t>(cap + 1) : -1;
  }
};
constexpr std::array<std::uint8_t, 32> abc_hash{{
  0xba,0x78,0x16,0xbf,0x8f,0x01,0xcf,0xea,0x41,0x41,0x40,0xde,0x5d,0xae,0x22,0x23,
  0xb0,0x03,0x61,0xa3,0x96,0x17,0x7a,0x9c,0xb4,0x10,0xff,0x61,0xf2,0x00,0x15,0xad
}};
void require(bool value, int line) {
  if (!value) { std::fprintf(stderr, "VERIFY_OPEN_STAGE_TEST_FAIL line=%d\n", line); std::exit(1); }
}
#define REQUIRE(value) require((value), __LINE__)
}
int main() {
  {
    File file("abc"); Reader read{file.fp, 1};
    REQUIRE(verify_open_stage(read, 3, abc_hash) == OpenStageVerifyError::ok);
  }
  {
    File file("abx"); Reader read{file.fp, 65536};
    REQUIRE(verify_open_stage(read, 3, abc_hash) == OpenStageVerifyError::digest_mismatch);
  }
  {
    File file("abc"); Reader read{file.fp, 65536};
    REQUIRE(verify_open_stage(read, 4, abc_hash) == OpenStageVerifyError::truncated);
  }
  {
    File file("abc"); Reader read{file.fp, 65536};
    REQUIRE(verify_open_stage(read, 2, abc_hash) == OpenStageVerifyError::excess_bytes);
  }
  {
    File file("abc"); Reader read{file.fp, 65536};
    REQUIRE(verify_open_stage(read, 0, abc_hash) == OpenStageVerifyError::invalid_total);
  }
  {
    BadReader read{-1};
    REQUIRE(verify_open_stage(read, 3, abc_hash) == OpenStageVerifyError::read_failed);
  }
  {
    BadReader read{1};
    REQUIRE(verify_open_stage(read, 3, abc_hash) == OpenStageVerifyError::read_failed);
  }
  {
    File file("abc"); Reader read{file.fp, 65536};
    REQUIRE(verify_open_stage(read, 6ULL * 1024 * 1024 * 1024, abc_hash) == OpenStageVerifyError::truncated);
  }
  {
    // Real 200 KiB temp file crosses multiple 64 KiB read/hash boundaries.
    std::FILE* file = std::tmpfile();
    REQUIRE(file != nullptr);
    std::array<std::uint8_t, 200000> data{};
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = static_cast<std::uint8_t>(i % 251);
    REQUIRE(std::fwrite(data.data(), 1, data.size(), file) == data.size());
    REQUIRE(std::fflush(file) == 0);
    std::rewind(file);
    Reader reader{file, 4093};
    constexpr std::array<std::uint8_t, 32> expected{{
      0xe2,0x4b,0xc6,0x23,0x81,0xf1,0x22,0x4f,0xbb,0xb7,0x46,0x88,0x66,0x3f,0x8f,0x97,
      0x43,0xb9,0x68,0x0b,0x19,0x3e,0xdd,0x66,0x68,0x35,0xe9,0x7b,0x06,0xe7,0x30,0xeb
    }};
    REQUIRE(verify_open_stage(reader, data.size(), expected) == OpenStageVerifyError::ok);
    REQUIRE(std::fclose(file) == 0);
  }
  std::puts("VERIFY_OPEN_STAGE_TEST_OK");
}
