// SPDX-License-Identifier: MIT
#include "upload_recovery_policy.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
using namespace uwp_files;
static void check(bool condition) { if (!condition) std::abort(); }
int main() {
  const std::uint64_t total = (std::uint64_t{5} << 30) + 13;
  auto ok = reconcile_upload(total, total - 1, total - 1, true, true);
  check(ok.resume && !ok.discard && ok.offset == total - 1);
  auto quarantined = reconcile_upload(total, total - 1, total - 1, true, true, true);
  check(!quarantined.resume && quarantined.discard && quarantined.offset == 0);
  check(reconcile_upload(total, total - 1, total, true, true).discard);
  check(reconcile_upload(total, total - 1, total - 2, true, true).discard);
  check(reconcile_upload(total, total + 1, total + 1, true, true).discard);
  check(reconcile_upload(total, 0, 0, false, true).discard);
  check(reconcile_upload(total, 0, 0, true, false).discard);
  check(reconcile_upload(0, 0, 0, true, true).discard);
  std::puts("UPLOAD_RECOVERY_QUARANTINE_OK");
}
