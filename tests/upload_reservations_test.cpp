#include "../src/uwp/files/upload_reservations.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
#include <vector>
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
  using namespace uwp_files;
  SpaceSnapshot s{1000,0,1000,0,100,true};
  UploadReservations budget(900);
  CHECK(budget.acquire(1,450,s)==SpaceDecision::allow);
  CHECK(budget.acquire(1,1,s)==SpaceDecision::invalid_request);
  CHECK(budget.acquire(2,451,s)==SpaceDecision::quota_exceeded);
  CHECK(budget.acquire(2,450,s)==SpaceDecision::allow);
  CHECK(budget.reserved()==900);
  CHECK(!budget.confirm_durable(99,1));
  CHECK(!budget.confirm_durable(1,0));
  CHECK(!budget.confirm_durable(1,451));
  CHECK(budget.confirm_durable(1,200));
  CHECK(budget.reserved()==700);
  CHECK(!budget.confirm_durable(1,251));
  CHECK(budget.confirm_durable(1,250));
  CHECK(budget.reserved()==450);
  CHECK(!budget.confirm_durable(1,1));
  CHECK(budget.acquire(1,1,s)==SpaceDecision::invalid_request);

  std::uint64_t outstanding = 999;
  CHECK(budget.remaining_for(1,outstanding) && outstanding==0);
  CHECK(budget.remaining_for(2,outstanding) && outstanding==450);
  CHECK(!budget.remaining_for(999,outstanding) && outstanding==450);
  CHECK(budget.cancel(2,outstanding) && outstanding==450);
  CHECK(!budget.cancel(2,outstanding));
  CHECK(budget.reserved()==0);
  CHECK(budget.release(1));
  CHECK(!budget.release(1));
  CHECK(budget.acquire(3,450,s)==SpaceDecision::allow);
  CHECK(!budget.release(2) && budget.release(3));
  UploadReservations parallel(100);
  SpaceSnapshot tight{100,0,100,0,0,true};
  std::atomic<int> accepted{0};
  std::vector<std::thread> threads;
  for (int i=1;i<=16;++i) threads.emplace_back([&,i]{
    if (parallel.acquire(i,10,tight)==SpaceDecision::allow) ++accepted;
  });
  for (auto& t:threads) t.join();
  CHECK(accepted==10 && parallel.reserved()==100);
  for(int i=1;i<=16;++i) parallel.release(i);
  CHECK(parallel.reserved()==0);
  SpaceSnapshot unknown{0,0,100,0,0,false};
  CHECK(parallel.acquire(30,1,unknown)==SpaceDecision::unknown_space);
  std::cout << "UPLOAD_RESERVATIONS_TEST_OK\n";
}
