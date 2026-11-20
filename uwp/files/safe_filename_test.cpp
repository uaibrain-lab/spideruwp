// Portable C++17 regression suite: no Xbox SDK and no game data required.
#include "safe_filename.h"
#include "upload_range.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "CHECK failed: %s at line %d\\n", #expr, __LINE__); std::abort(); } } while (false)
#include <string>
using uwp_files::validate_name;
using uwp_files::NameError;
int main() {
  CHECK(validate_name(u"test.bin") == NameError::ok);
  CHECK(validate_name(u"game data 01") == NameError::ok);
  CHECK(validate_name(u"") == NameError::empty);
  CHECK(validate_name(u".") == NameError::dot_segment);
  CHECK(validate_name(u"..") == NameError::dot_segment);
  CHECK(validate_name(u"../evil") == NameError::separator);
  CHECK(validate_name(u"foo\\bar") == NameError::separator);
  CHECK(validate_name(u"C:evil") == NameError::forbidden_character);
  CHECK(validate_name(u"bad?name") == NameError::forbidden_character);
  CHECK(validate_name(u"file.") == NameError::trailing_dot_or_space);
  CHECK(validate_name(u"file ") == NameError::trailing_dot_or_space);
  CHECK(validate_name(u"CON") == NameError::reserved_device);
  CHECK(validate_name(u"con.txt") == NameError::reserved_device);
  CHECK(validate_name(u"Lpt9.bin") == NameError::reserved_device);
  CHECK(validate_name(u"COM1") == NameError::reserved_device);
  CHECK(validate_name(u"COM0") == NameError::ok);
  CHECK(validate_name(std::u16string(256, u'a')) == NameError::too_long);
  CHECK(validate_name(u"\xD800") == NameError::forbidden_character);
  using uwp_files::ChunkError;
  using uwp_files::validate_chunk;
  using uwp_files::ChunkRequest;
  const std::uint64_t huge = 6ULL * 1024 * 1024 * 1024;
  CHECK(validate_chunk({0, 4096, huge, 0}) == ChunkError::ok);
  CHECK(validate_chunk({4096, 4096, huge, 4096}) == ChunkError::ok);
  CHECK(validate_chunk({0, 0, huge, 0}) == ChunkError::empty);
  CHECK(validate_chunk({0, 4194305, huge, 0}) == ChunkError::too_large);
  CHECK(validate_chunk({4096, 4096, huge, 0}) == ChunkError::wrong_offset);
  CHECK(validate_chunk({0, 4096, 1000, 0}) == ChunkError::beyond_total);
  CHECK(validate_chunk({0, 1, 100, 101}) == ChunkError::beyond_total);
  CHECK(validate_chunk({100, 1, 100, 100}) == ChunkError::completed);
  CHECK(validate_chunk({UINT64_MAX - 2, 4, UINT64_MAX, UINT64_MAX - 2}) == ChunkError::overflow);

}
