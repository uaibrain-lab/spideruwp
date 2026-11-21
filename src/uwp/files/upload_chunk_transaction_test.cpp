// SPDX-License-Identifier: MIT
#include "upload_chunk_transaction.h"
#include <cstdint>
#include <cstddef>
#include <cstdlib>
#include <cstdio>
using namespace uwp_files;
static void check(bool value) { if (!value) std::abort(); }
int main() {
  const std::uint64_t offset = 5ull * 1024 * 1024 * 1024;
  const ChunkAdmission chunk{offset, 131073, offset + 131073};
  std::uint64_t next = 0;
  std::size_t reads = 0, writes = 0, rollbacks = 0;
  auto read = [&](unsigned char* dst, std::size_t n) -> std::size_t {
    ++reads; for (std::size_t i=0;i<n;++i) dst[i]=42; return n;
  };
  auto write = [&](const unsigned char* data, std::size_t n) {
    ++writes; for(std::size_t i=0;i<n;++i) if(data[i]!=42) return false;
    return true;
  };
  auto rollback = [&](std::uint64_t at) { ++rollbacks; return at==offset; };
  auto never = [] { return false; };
  check(transact_upload_chunk(chunk, offset, read, write, rollback, never, next)==TransactionResult::committed);
  check(next==offset+chunk.length && writes==3 && rollbacks==0);
  check(transact_upload_chunk(chunk, offset+1, read, write, rollback, never, next)==TransactionResult::rejected);
  check(next==offset+1 && rollbacks==0);
  auto short_read = [](unsigned char*, std::size_t n) { return n-1; };
  check(transact_upload_chunk(chunk, offset, short_read, write, rollback, never, next)==TransactionResult::read_failure);
  check(next==offset && rollbacks==1);
  auto bad_write = [](const unsigned char*, std::size_t) { return false; };
  check(transact_upload_chunk(chunk, offset, read, bad_write, rollback, never, next)==TransactionResult::write_failure);
  check(next==offset && rollbacks==2);
  std::size_t polls=0;
  check(transact_upload_chunk(chunk, offset, read, write, rollback, [&] {return ++polls==3;}, next)==TransactionResult::cancelled);
  check(next==offset && rollbacks==3);
  check(transact_upload_chunk(chunk, offset, read, bad_write, [](std::uint64_t){return false;}, never, next)==TransactionResult::rollback_failed);
  check(next==offset);
  std::puts("UPLOAD_CHUNK_TRANSACTION_OK");
}
