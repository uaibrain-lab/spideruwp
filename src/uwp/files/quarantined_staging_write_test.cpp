// SPDX-License-Identifier: MIT
#include "quarantined_staging_write.h"
#include <vector>
#include <cstdlib>
#include <cstdio>
#define CHECK(x) do { if(!(x)) std::abort(); } while(0)
struct Storage {
 std::vector<unsigned char> bytes;
 bool fail=false, rollback_fail=false;
 bool size(std::uint64_t& n) { n=bytes.size(); return true; }
 bool append_durable(std::uint64_t offset, const void* p, std::uint32_t n) {
   if(offset!=bytes.size()) return false;
   if(fail) { bytes.push_back(1); return false; }
   auto b=static_cast<const unsigned char*>(p); bytes.insert(bytes.end(),b,b+n); return true;
 }
 bool rollback_durable(std::uint64_t n) { if(rollback_fail || n>bytes.size()) return false; bytes.resize(static_cast<std::size_t>(n)); return true; }
};
int main() {
 using namespace uwp_files;
 Storage s; ChunkAdmission c{}; c.offset=0; c.length=8; c.total=8;
 std::uint64_t offset=999; MarkerState marker=MarkerState::absent; int persist_calls=0, read_calls=0;
 auto status=[&] { return marker; };
 auto persist=[&] { ++persist_calls; marker=MarkerState::present; return true; };
 auto reader=[&](unsigned char* p,std::size_t n)->std::size_t { ++read_calls; for(std::size_t i=0;i<n;++i)p[i]=42; return n; };
 auto no=[] {return false;};
 CHECK(write_quarantined_staging_chunk(s,c,0,status,persist,reader,no,offset)==TransactionResult::committed);
 CHECK(offset==8 && persist_calls==0);
 s.bytes.clear(); offset=123; marker=MarkerState::present;
 CHECK(write_quarantined_staging_chunk(s,c,0,status,persist,reader,no,offset)==TransactionResult::rejected);
 CHECK(offset==0 && read_calls==1);
 marker=MarkerState::error;
 CHECK(write_quarantined_staging_chunk(s,c,0,status,persist,reader,no,offset)==TransactionResult::rejected);
 CHECK(read_calls==1);
 marker=MarkerState::absent; s.fail=true; s.rollback_fail=true;
 CHECK(write_quarantined_staging_chunk(s,c,0,status,persist,reader,no,offset)==TransactionResult::rollback_failed);
 CHECK(offset==0 && marker==MarkerState::present && persist_calls==1);
 CHECK(write_quarantined_staging_chunk(s,c,0,status,persist,reader,no,offset)==TransactionResult::rejected);
 marker=MarkerState::absent; s.bytes.clear(); persist_calls=0;
 auto fail_persist=[&] { ++persist_calls; return false; };
 CHECK(write_quarantined_staging_chunk(s,c,0,status,fail_persist,reader,no,offset)==TransactionResult::rollback_failed);
 CHECK(offset==0 && persist_calls==1);
 std::puts("QUARANTINED_STAGING_WRITE_OK");
}
