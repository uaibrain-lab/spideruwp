#include "volume_budget_probe.h"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "failed: " #x << '\n'; std::exit(1); } } while (false)
int main() {
  namespace fs = std::filesystem;
  const auto root = fs::temp_directory_path();
  const auto ok = uwp_files::probe_volume_budget(root, 0, 0);
  CHECK(ok.valid);
  CHECK(ok.upload_capacity == ok.available_bytes);
  const auto reserved = uwp_files::probe_volume_budget(root, UINT64_MAX, 10);
  CHECK(reserved.valid && reserved.upload_capacity == 0);
  CHECK(!uwp_files::probe_volume_budget(root, 0, 101).valid);
  CHECK(!uwp_files::probe_volume_budget({}, 0, 0).valid);
  CHECK(!uwp_files::probe_volume_budget(root / "__missing_volume_probe_82734__", 0, 0).valid);
  std::cout << "VOLUME_BUDGET_PROBE_OK\n";
}
