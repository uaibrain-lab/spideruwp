// SPDX-License-Identifier: MIT
#include "sha256_stream.h"
#include <array>
#include <cstdio>
#include <cstring>
#include <string>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) std::abort(); } while(0)
static std::string hex(const std::array<std::uint8_t,32>& v) {
  const char* digits="0123456789abcdef"; std::string s;
  for (auto b:v) {s+=digits[b>>4];s+=digits[b&15];} return s;
}
int main() {
  std::array<std::uint8_t,32> out{};
  uwp_files::Sha256Stream empty;
  CHECK(empty.finish(out));
  CHECK(hex(out)=="e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
  CHECK(!empty.finish(out)); CHECK(!empty.update("x",1));
  uwp_files::Sha256Stream abc;
  CHECK(abc.update("a",1)); CHECK(abc.update("bc",2)); CHECK(abc.finish(out));
  CHECK(hex(out)=="ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  uwp_files::Sha256Stream million;
  char buf[1000]; std::memset(buf,'a',sizeof(buf));
  for(int i=0;i<1000;++i) CHECK(million.update(buf,sizeof(buf)));
  CHECK(million.finish(out));
  CHECK(hex(out)=="cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");
  uwp_files::Sha256Stream invalid; CHECK(!invalid.update(nullptr,1));
  std::puts("SHA256_STREAM_TEST_OK");
}
