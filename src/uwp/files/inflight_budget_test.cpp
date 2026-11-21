#include "inflight_budget.h"
#include <cstdint>
#include <cstdlib>
#include <thread>
#include <vector>
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  xbox_files::InflightBudget b(1024);
  CHECK(!b.acquire(1, 0));
  CHECK(b.acquire(1, 800));
  CHECK(!b.acquire(1, 1));
  CHECK(!b.acquire(2, 225));
  CHECK(b.acquire(2, 224));
  CHECK(b.used() == 1024);
  CHECK(b.release(1));
  CHECK(!b.release(1));
  CHECK(b.used() == 224);
  CHECK(b.release(2));
  xbox_files::InflightBudget concurrent(64);
  std::vector<std::thread> workers;
  for (std::uint64_t i=0;i<128;++i)
    workers.emplace_back([&concurrent,i] { concurrent.acquire(i, 1); });
  for (auto& w : workers) w.join();
  CHECK(concurrent.used() <= 64);
  for (std::uint64_t i=0;i<128;++i) concurrent.release(i);
  CHECK(concurrent.used() == 0);
}
