// SPDX-License-Identifier: MIT
#include "concurrent_upload_budget.h"
#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL line " << __LINE__ << "\n"; std::abort(); } } while (false)
int main() {
  using uwp_files::ConcurrentUploadBudget;
  constexpr std::uint64_t GiB = 1024ULL * 1024 * 1024;
  ConcurrentUploadBudget budget(12 * GiB);
  auto first = budget.acquire(6 * GiB);
  CHECK(first && first.bytes() == 6 * GiB);
  CHECK(!budget.acquire(7 * GiB));
  CHECK(!budget.acquire(0));
  CHECK(!budget.set_capacity(5 * GiB));
  CHECK(budget.set_capacity(8 * GiB));
  auto second = budget.acquire(2 * GiB);
  CHECK(second && budget.reserved() == 8 * GiB);
  first.reset();
  CHECK(budget.reserved() == 2 * GiB);
  second.reset();
  CHECK(budget.reserved() == 0);
  ConcurrentUploadBudget huge(std::numeric_limits<std::uint64_t>::max());
  auto maxLease = huge.acquire(std::numeric_limits<std::uint64_t>::max());
  CHECK(maxLease && !huge.acquire(1));
  maxLease.reset();
  {
    ConcurrentUploadBudget shared(1);
    std::atomic<int> successes{0};
    std::vector<std::thread> threads;
    for (int i = 0; i < 12; ++i) threads.emplace_back([&] {
      for (int j = 0; j < 2000; ++j) {
        auto lease = shared.acquire(1);
        if (lease) { ++successes; CHECK(shared.reserved() <= 1); }
      }
    });
    for (auto& t : threads) t.join();
    CHECK(shared.reserved() == 0);
    CHECK(successes > 0);
  }
  ConcurrentUploadBudget::Lease surviving;
  {
    ConcurrentUploadBudget temporary(99);
    surviving = temporary.acquire(99);
  }
  CHECK(surviving && surviving.bytes() == 99);
  surviving.reset(); // safe after owner destruction
  std::cout << "CONCURRENT_UPLOAD_BUDGET_OK\n";
}
