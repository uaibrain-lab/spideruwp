#include "../src/uwp/files/upload_recovery_policy.h"
#include <cstdint>
#include <cstdio>
using uwp_files::reconcile_upload;
int main() {
  const std::uint64_t total = 6ULL * 1024 * 1024 * 1024;
  const auto good = reconcile_upload(total, 4096, 4096, true, true);
  if (!good.resume || good.discard || good.offset != 4096) return 1;
  if (!reconcile_upload(total, 0, 0, true, true).resume) return 2;
  if (!reconcile_upload(total, total, total, true, true).resume) return 3;
  if (!reconcile_upload(total, 4096, 8192, true, true).discard) return 4;
  if (!reconcile_upload(total, 8192, 4096, true, true).discard) return 5;
  if (!reconcile_upload(total, 4096, 4096, false, true).discard) return 6;
  if (!reconcile_upload(total, 4096, 4096, true, false).discard) return 7;
  if (!reconcile_upload(total, total + 1, total, true, true).discard) return 8;
  if (!reconcile_upload(0, 0, 0, true, true).discard) return 9;
  std::puts("UPLOAD_RECOVERY_POLICY_OK");
}
