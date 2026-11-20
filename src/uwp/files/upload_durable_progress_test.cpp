// SPDX-License-Identifier: MIT
#include "concurrent_upload_budget.h"
#include <cstdint>
#include <iostream>
#include <limits>
#include <cstdlib>

#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  uwp_files::ConcurrentUploadBudget budget(8ULL << 30);
  auto first = budget.acquire(6ULL << 30);
  CHECK(first && budget.reserved() == (6ULL << 30));
  CHECK(!first.release_written(0));
  CHECK(!first.release_written(7ULL << 30));
  CHECK(first.release_written(2ULL << 30));
  CHECK(first.bytes() == (4ULL << 30));
  CHECK(budget.reserved() == (4ULL << 30));
  auto second = budget.acquire(4ULL << 30);
  CHECK(second && budget.reserved() == (8ULL << 30));
  CHECK(first.release_written(4ULL << 30));
  CHECK(first.bytes() == 0 && budget.reserved() == (4ULL << 30));
  CHECK(!first.release_written(1));
  first.reset();
  second.reset();
  CHECK(budget.reserved() == 0);
  auto tiny = budget.acquire(1);
  CHECK(tiny && tiny.release_written(1));
  tiny.reset();
  CHECK(!tiny.release_written(1));
  CHECK(budget.reserved() == 0);
  std::cout << "UPLOAD_DURABLE_PROGRESS_OK\n";
}
