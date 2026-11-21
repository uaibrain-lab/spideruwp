// SPDX-License-Identifier: MIT
#include "../src/uwp/files/lan_pairing_gate.h"
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
using uwp_files::LanPairingGate;
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  LanPairingGate::Secret key{}, wrong{};
  key.fill(0xA5); wrong.fill(0x5A);
  LanPairingGate gate(2);
  CHECK(!gate.authenticate(key, 0));
  CHECK(!gate.arm(key, 0, 0));
  CHECK(!gate.arm(key, UINT64_MAX, 2));
  LanPairingGate::Secret zero{};
  CHECK(!gate.arm(zero, 100, 10));
  CHECK(!gate.arm(key, 100, 300001));
  CHECK(gate.arm(key, 100, 10));
  CHECK(!gate.authenticate(key, 99));
  CHECK(!gate.authenticate(key, 101));
  CHECK(gate.arm(key, 100, 10));
  CHECK(!gate.authenticate(wrong, 101));
  CHECK(!gate.authenticate(wrong, 102));
  CHECK(!gate.authenticate(key, 103));
  CHECK(gate.arm(key, 100, 10));
  CHECK(!gate.authenticate(key, 110));
  CHECK(gate.arm(key, 100, 10));
  CHECK(gate.authenticate(key, 109));
  CHECK(!gate.authenticate(key, 109));
  CHECK(gate.arm(key, 100, 10));
  gate.revoke();
  CHECK(!gate.authenticate(key, 101));
  CHECK(gate.arm(key, 100, 10));
  std::vector<std::thread> threads;
  int successes = 0;
  std::mutex count_mu;
  for (int i = 0; i < 12; ++i) threads.emplace_back([&] {
    if (gate.authenticate(key, 101)) {
      std::lock_guard<std::mutex> lock(count_mu);
      ++successes;
    }
  });
  for (auto& t : threads) t.join();
  CHECK(successes == 1);
  std::cout << "LAN_PAIRING_GATE_OK\n";
}
