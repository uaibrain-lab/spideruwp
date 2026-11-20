// Portable C++17 regression suite: no Xbox SDK and no game data required.
#include "safe_filename.h"
#include <cassert>
#include <string>
using uwp_files::validate_name;
using uwp_files::NameError;
int main() {
  assert(validate_name(u"test.bin") == NameError::ok);
  assert(validate_name(u"game data 01") == NameError::ok);
  assert(validate_name(u"") == NameError::empty);
  assert(validate_name(u".") == NameError::dot_segment);
  assert(validate_name(u"..") == NameError::dot_segment);
  assert(validate_name(u"../evil") == NameError::separator);
  assert(validate_name(u"foo\\bar") == NameError::separator);
  assert(validate_name(u"C:evil") == NameError::forbidden_character);
  assert(validate_name(u"bad?name") == NameError::forbidden_character);
  assert(validate_name(u"file.") == NameError::trailing_dot_or_space);
  assert(validate_name(u"file ") == NameError::trailing_dot_or_space);
  assert(validate_name(u"CON") == NameError::reserved_device);
  assert(validate_name(u"con.txt") == NameError::reserved_device);
  assert(validate_name(u"Lpt9.bin") == NameError::reserved_device);
  assert(validate_name(u"COM1") == NameError::reserved_device);
  assert(validate_name(u"COM0") == NameError::ok);
  assert(validate_name(std::u16string(256, u'a')) == NameError::too_long);
  assert(validate_name(u"\xD800") == NameError::forbidden_character);
}
