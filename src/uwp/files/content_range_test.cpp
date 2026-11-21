#include "content_range.h"
#include <cstdlib>
#include <iostream>
#include <string_view>
#define CHECK(x) do { if (!(x)) { std::cerr << "CHECK failed: " #x << '\n'; std::abort(); } } while (false)
int main() {
  using namespace uwp_files;
  ContentRange r{7,8,9};
  CHECK(parse_content_range("bytes 0-4194303/5368709121", r));
  CHECK(accept_content_range(r, 0, 5368709121ULL, 4194304));
  CHECK(!accept_content_range(r, 1, 5368709121ULL, 4194304));
  CHECK(!accept_content_range(r, 0, 5368709121ULL, 4194303));
  CHECK(!accept_content_range(r, 0, 5368709121ULL, 4194305));
  CHECK(!accept_content_range(r, 0, 5368709120ULL, 4194304));
  for (auto bad : {"bytes */100", "bytes 0-0/*", "bytes 0-0/0", "bytes 2-1/3",
                   "bytes 0-3/3", "bytes 0-0/1 ", "bytes 00-0/1, bytes 1-1/2",
                   "Bytes 0-0/1", "bytes +0-0/1", "bytes 0-0/18446744073709551616",
                   "bytes 18446744073709551616-0/1", "bytes 0--1/2", "bytes 0-0/1\r\n"}) {
    CHECK(!parse_content_range(bad, r));
  }
  CHECK(parse_content_range("bytes 18446744073709551614-18446744073709551614/18446744073709551615", r));
  CHECK(accept_content_range(r, r.first, r.total, 1));
  CHECK(parse_content_range("bytes 0-0/1", r));
  CHECK(accept_content_range(r, 0, 1, 1));
  std::cout << "CONTENT_RANGE_TEST_OK\n";
}
