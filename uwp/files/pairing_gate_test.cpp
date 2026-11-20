#include "pairing_gate.h"
#include <cstdlib>
#include <iostream>
#define CHECK(x) do { if (!(x)) { std::cerr << "FAIL line " << __LINE__ << '\n'; std::abort(); } } while (false)
using namespace uwp_files;
constexpr const char* token = "0123456789abcdef0123456789abcdef";
int main() {
  PairingGate gate("ABC123", token, 100, 1000);
  CHECK(!gate.authorize(token, 101));
  CHECK(gate.pair("BAD999", 101) == PairingResult::invalid);
  CHECK(gate.failed_attempts() == 1);
  CHECK(gate.pair("ABC123", 102) == PairingResult::ok);
  CHECK(gate.paired());
  CHECK(gate.failed_attempts() == 1);
  CHECK(gate.pair("ABC123", 103) == PairingResult::locked);
  CHECK(!gate.authorize("0123456789abcdef0123456789abcdee", 103));
  CHECK(gate.authorize(token, 103));
  CHECK(!gate.authorize(token, 1100));
  CHECK(!gate.paired());
  PairingGate lock("123456", token, 0, 300);
  for (int i = 0; i < 5; ++i) CHECK(lock.pair("654321", 10) == PairingResult::invalid);
  CHECK(lock.pair("123456", 10) == PairingResult::locked);
  PairingGate rollback("123456", token, 100, 300);
  CHECK(rollback.pair("123456", 99) == PairingResult::expired);
  PairingGate invalid("123456", "weak", 0, 100);
  CHECK(invalid.pair("123456", 1) == PairingResult::not_started);
  PairingGate manual("123456", token, 0, 100);
  CHECK(manual.pair("123456", 1) == PairingResult::ok);
  manual.revoke();
  CHECK(!manual.authorize(token, 2));
  std::cout << "PAIRING_GATE_TEST_OK\n";
}
