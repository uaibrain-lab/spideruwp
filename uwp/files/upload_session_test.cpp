// Portable C++17 state machine regression; no SDK or game files.
#include "upload_session.h"
#include <cstdio>
#include <cstdlib>
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"failure at line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
int main() {
 using namespace uwp_files;
 UploadSession invalid(u"../secret", 100);
 CHECK(invalid.status()==SessionError::invalid_name);
 UploadSession zero(u"file.bin",0);
 CHECK(zero.status()==SessionError::invalid_total);
 UploadSession oversized(u"file.bin", UploadSession::kMaxFileBytes+1);
 CHECK(oversized.status()==SessionError::invalid_total);
 UploadSession s(u"sample.bin", 6ULL*1024*1024*1024);
 CHECK(s.status()==SessionError::ok);
 CHECK(s.finalize()==SessionError::incomplete);
 CHECK(s.check(0, 4096)==ChunkError::ok);
 CHECK(s.check(4096, 1)==ChunkError::wrong_offset);
 CHECK(s.commit(4096,1)==SessionError::chunk_invalid);
 CHECK(s.committed()==0);
 CHECK(s.commit(0,4096)==SessionError::ok);
 CHECK(s.committed()==4096);
 CHECK(s.commit(0,4096)==SessionError::chunk_invalid);
 CHECK(s.commit(4096, kMaxChunkBytes+1)==SessionError::chunk_invalid);
 UploadSession small(u"ok.bin", 8);
 CHECK(small.commit(0,4)==SessionError::ok);
 CHECK(small.finalize()==SessionError::incomplete);
 CHECK(small.commit(4,4)==SessionError::ok);
 CHECK(small.finalize()==SessionError::ok);
 CHECK(small.finalized());
 CHECK(small.finalize()==SessionError::already_finalized);
 CHECK(small.commit(8,1)==SessionError::already_finalized);
}
