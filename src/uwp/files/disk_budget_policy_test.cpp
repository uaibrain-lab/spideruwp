#include "disk_budget_policy.h"
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  using namespace uwp_files;
  CHECK(compute_disk_budget({1000, 0, 100, 10}).new_upload_capacity == 900);
  CHECK(compute_disk_budget({1000, 100, 300, 10}).new_upload_capacity == 700);
  CHECK(compute_disk_budget({101, 0, 0, 1}).new_upload_capacity == 99);
  CHECK(compute_disk_budget({0, 0, 0, 0}).new_upload_capacity == 0);
  CHECK(compute_disk_budget({100, 0, 0, 100}).new_upload_capacity == 0);
  CHECK(!compute_disk_budget({100, 0, 0, 101}).valid);
  constexpr auto max = std::numeric_limits<std::uint64_t>::max();
  CHECK(compute_disk_budget({max, max, 0, 0}).new_upload_capacity == max);
  CHECK(compute_disk_budget({max, 0, 0, 100}).new_upload_capacity == 0);
  CHECK(compute_disk_budget({7ULL << 30, 0, 1ULL << 30, 10}).new_upload_capacity > (5ULL << 30));
  std::cout << "DISK_BUDGET_POLICY_OK\n";
}
