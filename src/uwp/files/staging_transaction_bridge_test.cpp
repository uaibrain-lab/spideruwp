// SPDX-License-Identifier: MIT
#include "staging_transaction_bridge.h"
#include <cstdio>
#include <cstdlib>
#include <vector>
#define CHECK(x) do { if (!(x)) std::abort(); } while (0)
struct FakeStorage {
 std::vector<unsigned char> data;
 bool fail_write=false, fail_rollback=false, lie_size=false, fake_rollback=false;
 bool size(std::uint64_t& n) { n=data.size(); if(lie_size && !data.empty()) --n; return true; }
 bool append_durable(std::uint64_t offset,const void* p,std::uint32_t n) {
   if(offset!=data.size()) return false;
   if(fail_write) { data.push_back(7); return false; }
   auto b=static_cast<const unsigned char*>(p); data.insert(data.end(),b,b+n); return true;
 }
 bool rollback_durable(std::uint64_t n) { if(fail_rollback || n>data.size()) return false; if (!fake_rollback) data.resize(static_cast<std::size_t>(n)); return true; }
};
int main(){
 FakeStorage s; std::uint64_t offset=999;
 uwp_files::ChunkAdmission chunk{}; chunk.offset=0; chunk.length=100000; chunk.total=100000;
 auto read=[](unsigned char* p,std::size_t n)->std::size_t { for(std::size_t i=0;i<n;i++) p[i]=42; return n; };
 auto no=[] {return false;};
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::committed);
 CHECK(offset==100000 && s.data.size()==100000 && s.data.back()==42);
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::rejected);
 s.data.clear(); s.fail_write=true;
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::write_failure);
 CHECK(s.data.empty() && offset==0);
 s.fail_rollback=true;
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::rollback_failed);
 CHECK(offset==0 && !s.data.empty());
 s.fail_write=false; s.fail_rollback=false; s.data.clear();
 s.lie_size=true;
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::write_failure);
 CHECK(s.data.empty() && offset==0);
 s.fail_rollback=true;
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::rollback_failed);
 CHECK(offset==0 && !s.data.empty());
 // A lying storage adapter must never make a failed write resumable.
 s.fail_write=true; s.fail_rollback=false; s.fake_rollback=true; s.lie_size=false; s.data.clear();
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::rollback_failed);
 CHECK(offset==0 && !s.data.empty());
 s.fake_rollback=false; s.fail_write=false; s.data.clear();
 // A post-commit size mismatch also requires a verified rollback.
 s.lie_size=true; s.fake_rollback=true;
 CHECK(uwp_files::write_staging_chunk(s,chunk,0,read,no,offset)==uwp_files::TransactionResult::rollback_failed);
 CHECK(offset==0 && !s.data.empty());
 std::puts("STAGING_TRANSACTION_BRIDGE_TEST_OK");
}
