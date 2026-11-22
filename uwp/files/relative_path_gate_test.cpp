#include "relative_path_gate.h"
#include <cstdio>
#include <cstdlib>
#include <string>
using namespace uwp_files;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::abort(); } } while (0)
int main() {
  CHECK(validate_relative_path(u"WebOfShadows/data.bin") == RelativePathError::ok);
  CHECK(validate_relative_path(u"GTAIV/content/data.bin") == RelativePathError::ok);
  CHECK(validate_relative_path(u"") == RelativePathError::empty);
  CHECK(validate_relative_path(u"/file") == RelativePathError::ambiguous_separator);
  CHECK(validate_relative_path(u"folder/") == RelativePathError::ambiguous_separator);
  CHECK(validate_relative_path(u"folder//file") == RelativePathError::ambiguous_separator);
  CHECK(validate_relative_path(u"../escape") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(u"a/./b") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(u"a\\b") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(u"C:/data") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(u"CON.txt") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(u"a/file. ") == RelativePathError::invalid_component);
  CHECK(validate_relative_path(std::u16string(2049,u'a')) == RelativePathError::too_long);
  std::u16string deep = u"a";
  for (int i=0;i<16;++i) deep += u"/a";
  CHECK(validate_relative_path(deep) == RelativePathError::too_deep);
  std::puts("RELATIVE_PATH_GATE_TEST_OK");
}
