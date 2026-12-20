#include "staging_file.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL " << __LINE__ << "\n"; std::abort(); } } while (false)
int main() {
  namespace fs = std::filesystem;
  const fs::path root = fs::temp_directory_path() / "uwp_staging_test_fixture";
  fs::create_directories(root);
  const fs::path stage = root / "test.part";
  std::error_code stale;
  fs::remove(stage, stale);
  uwp_files::UploadSession session(u"fixture.bin", 6);
  {
    uwp_files::StagingFile writer(session, stage);
    CHECK(writer.status() == uwp_files::StageError::ok);
    CHECK(writer.append(0, "abc", 3) == uwp_files::StageError::ok);
    CHECK(writer.append(0, "abc", 3) == uwp_files::StageError::invalid_chunk);
    CHECK(writer.complete() == uwp_files::StageError::incomplete);
    CHECK(writer.append(3, "def", 3) == uwp_files::StageError::ok);
    CHECK(writer.complete() == uwp_files::StageError::ok);
  }
  std::string contents;
  {
    // Scoped: Windows cannot delete a file that is still open, and an
    // uncaught filesystem_error there aborts with 0xC0000409.
    std::ifstream in(stage, std::ios::binary);
    contents.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  CHECK(contents == "abcdef");
  uwp_files::UploadSession second(u"fixture.bin", 6);
  uwp_files::StagingFile collision(second, stage);
  CHECK(collision.status() == uwp_files::StageError::unsafe_stage);
  std::error_code ec;
  CHECK(fs::remove(stage, ec) && !ec);
  CHECK(fs::remove(root, ec) && !ec);
  std::cout << "STAGING_FILE_TEST_OK\n";
}
