#include "upload_quota.h"
#include <cstdint>
#include <iostream>
#define CHECK(x) do { if (!(x)) return __LINE__; } while (false)
int main() {
 using uwp_files::UploadQuota;
 UploadQuota q(6ULL*1024*1024*1024);
 CHECK(!q.reserve(0));
 CHECK(q.reserve(5ULL*1024*1024*1024));
 CHECK(!q.reserve(2ULL*1024*1024*1024));
 CHECK(!q.set_capacity(1));
 CHECK(q.release(1024));
 CHECK(!q.release(6ULL*1024*1024*1024));
 CHECK(q.reserve(1024));
 CHECK(q.release(5ULL*1024*1024*1024));
 CHECK(q.reserved()==0);
 CHECK(q.set_capacity(UINT64_MAX));
 CHECK(q.reserve(UINT64_MAX));
 CHECK(!q.reserve(1));
 CHECK(q.release(UINT64_MAX));
 CHECK(q.reserved()==0);
 std::cout << "UPLOAD_QUOTA_OK\n";
}
