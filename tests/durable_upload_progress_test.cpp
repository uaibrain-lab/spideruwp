// SPDX-License-Identifier: MIT
#include "../src/uwp/files/durable_upload_progress.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using namespace uwp_files;
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  constexpr std::uint64_t total = 6ULL * 1024 * 1024 * 1024;
  ConcurrentUploadBudget budget(total);
  {
    DurableUploadProgress p(budget.acquire(total), total);
    CHECK(p.valid() && !p.complete());
    CHECK(!p.acknowledge_durable(1, 1));
    CHECK(!p.acknowledge_durable(0, 0));
    CHECK(!p.acknowledge_durable(0, total + 1));
    CHECK(p.acknowledge_durable(0, 4ULL * 1024 * 1024));
    CHECK(p.durable() == 4ULL * 1024 * 1024);
    CHECK(budget.reserved() == total - p.durable());
    CHECK(!p.acknowledge_durable(0, 1));
    CHECK(p.acknowledge_durable(p.durable(), total - p.durable()));
    CHECK(p.complete() && budget.reserved() == 0);
    CHECK(!p.acknowledge_durable(total, 1));
  }
  CHECK(budget.reserved() == 0);
  {
    DurableUploadProgress p(budget.acquire(total), total);
    CHECK(p.acknowledge_durable(0, 123));
  }
  CHECK(budget.reserved() == 0);
  DurableUploadProgress invalid(budget.acquire(1), total);
  CHECK(!invalid.valid() && !invalid.acknowledge_durable(0, 1));
  std::puts("DURABLE_UPLOAD_PROGRESS_OK");
}
