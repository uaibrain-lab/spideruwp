#include "recovery_plan.h"
#include <cstdint>
#include <cstdio>
using namespace uwp_files;
int main() {
  const RecoverySnapshot good{6ULL * 1024 * 1024 * 1024, 1024, 1024, true,true,true,true};
  auto check = [](bool ok) { if (!ok) { std::fputs("recovery regression failed\n", stderr); return false; } return true; };
  if (!check(plan_recovery(good) == RecoveryAction::resume)) return 1;
  auto s=good; s.staged_size=s.declared_total; s.durable_offset=s.declared_total;
  if (!check(plan_recovery(s) == RecoveryAction::verify_complete)) return 2;
  s=good; s.staged_size=0; s.durable_offset=0;
  if (!check(plan_recovery(s) == RecoveryAction::discard_empty)) return 3;
  s=good; s.staged_size=2048;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 4;
  s=good; s.durable_offset=2048;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 5;
  s=good; s.file_contained=false;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 6;
  s=good; s.metadata_authenticated=false;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 7;
  s=good; s.exclusive_handle=false;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 8;
  s=good; s.declared_total=0;
  if (!check(plan_recovery(s) == RecoveryAction::quarantine)) return 9;
  std::puts("RECOVERY_PLAN_TEST_OK");
}
