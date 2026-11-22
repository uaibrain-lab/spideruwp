#include "http_path_gate.h"
#include <cstdlib>
#include <cstdio>
using namespace uwp_files;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d\n",__LINE__); std::abort(); } } while(0)
int main() {
  std::u16string out;
  CHECK(validate_http_file_path("WebOfShadows/assets/file.bin",out)==HttpPathError::ok);
  CHECK(out==u"WebOfShadows/assets/file.bin");
  CHECK(validate_http_file_path("GTAIV/content/data.bin",out)==HttpPathError::ok);
  CHECK(validate_http_file_path("../escape",out)==HttpPathError::invalid_path);
  CHECK(validate_http_file_path("a//b",out)==HttpPathError::invalid_path);
  CHECK(validate_http_file_path("a/%2e%2e/b",out)==HttpPathError::malformed);
  CHECK(validate_http_file_path("a%252fb",out)==HttpPathError::malformed);
  CHECK(validate_http_file_path("a\\b",out)==HttpPathError::malformed);
  CHECK(validate_http_file_path("a?x=1",out)==HttpPathError::malformed);
  CHECK(validate_http_file_path("a#fragment",out)==HttpPathError::malformed);
  CHECK(validate_http_file_path("/root",out)==HttpPathError::invalid_path);
  CHECK(validate_http_file_path("a\xC3\xA9",out)==HttpPathError::malformed);
  CHECK(out.empty());
  std::puts("HTTP_PATH_GATE_TEST_OK");
}
