// SPDX-License-Identifier: MIT
#include "safe_filename.h"
#include "relative_path_gate.h"
#include <iostream>
#include <string_view>
using namespace uwp_files;
int main() {
  const std::u16string_view blocked[] = {
    u"CONIN$", u"conout$", u"CONIN$.txt", u"conout$.log",
    u"COM\u00B9", u"COM\u00B2.txt", u"COM\u00B3",
    u"LPT\u00B9", u"LPT\u00B2.bin", u"LPT\u00B3"
  };
  for (auto name : blocked) {
    if (validate_name(name) != NameError::reserved_device ||
        validate_relative_path(name) != RelativePathError::invalid_component) {
      std::cerr << "reserved device name accepted\n";
      return 1;
    }
  }
  if (validate_relative_path(u"media/CONOUT$.bin") != RelativePathError::invalid_component ||
      validate_relative_path(u"assets/LPT\u00B2.bin") != RelativePathError::invalid_component ||
      validate_name(u"CONTENT.BIN") != NameError::ok ||
      validate_relative_path(u"assets/CONTENT.BIN") != RelativePathError::ok) {
    std::cerr << "relative path regression\n";
    return 1;
  }
  const std::u16string_view spoofed[] = {
    u"photo\u202Egnp.exe", u"movie\u202A.mp4", u"data\u2066.bin",
    u"image\u2069.png", u"file\u200F.txt", u"file\u061C.txt"
  };
  for (auto name : spoofed) {
    if (validate_name(name) != NameError::forbidden_character ||
        validate_relative_path(name) != RelativePathError::invalid_component) {
      std::cerr << "bidi filename spoofing accepted\n";
      return 1;
    }
  }
  if (validate_name(u"video_legit.mp4") != NameError::ok) return 1;
  std::cout << "WIN32_DEVICE_ALIAS_TEST_OK\n";
  return 0;
}
