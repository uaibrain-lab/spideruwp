#include "upload_quota_lease.h"
#include <cstdint>
#include <cstdio>
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
int main() {
  using namespace uwp_files;
  UploadQuota quota(7ULL * 1024 * 1024 * 1024);
  CHECK(!UploadQuotaLease::acquire(quota, 0));
  CHECK(!UploadQuotaLease::acquire(quota, UINT64_MAX));
  CHECK(quota.reserved() == 0);
  {
    auto first = UploadQuotaLease::acquire(quota, 6ULL * 1024 * 1024 * 1024);
    CHECK(first && first.bytes() == 6ULL * 1024 * 1024 * 1024);
    CHECK(!UploadQuotaLease::acquire(quota, 2ULL * 1024 * 1024 * 1024));
    auto second = std::move(first);
    CHECK(!first && second);
    CHECK(quota.reserved() == second.bytes());
    auto third = UploadQuotaLease::acquire(quota, 1ULL * 1024 * 1024 * 1024);
    CHECK(third);
    second = std::move(third);
    CHECK(!third && quota.reserved() == 1ULL * 1024 * 1024 * 1024);
    second.reset(); second.reset();
    CHECK(quota.reserved() == 0);
  }
  CHECK(quota.reserved() == 0);
  { auto a = UploadQuotaLease::acquire(quota, 42); CHECK(a); }
  CHECK(quota.reserved() == 0);
  std::puts("UPLOAD_QUOTA_LEASE_OK");
}
