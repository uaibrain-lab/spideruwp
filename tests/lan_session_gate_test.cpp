// SPDX-License-Identifier: MIT
#include "../src/uwp/files/lan_session_gate.h"
#include <cstdlib>
#include <iostream>
int main() {
  using namespace uwp_files;
  LanSessionGate gate;
  LanSessionGate::Token good{}, bad{};
  good[0]=1; bad[0]=2;
  auto check=[](bool ok){ if(!ok) std::abort(); };
  check(!gate.authorize(good, 100));
  check(!gate.establish({},100,1000));
  check(!gate.establish(good,100,3600001));
  check(gate.establish(good,100,1000));
  check(gate.authorize(good,100));
  check(!gate.authorize(bad,101));
  check(gate.authorize(good,1099));
  check(!gate.authorize(good,1100));
  check(!gate.authorize(good,1050));
  check(gate.establish(good,200,100));
  check(!gate.authorize(good,199));
  check(!gate.authorize(good,201));
  check(gate.establish(good,200,100));
  gate.revoke();
  check(!gate.authorize(good,201));
  check(!gate.establish(good,UINT64_MAX,1));
  std::cout << "LAN_SESSION_GATE_OK\n";
}
