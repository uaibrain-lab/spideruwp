#include "http_request_limits.h"
#include <cstdlib>
#include <cstdint>
#include <iostream>
#define CHECK(x) do { if (!(x)) std::abort(); } while (false)
int main() {
 using namespace uwp_files;
 std::uint64_t n = 99;
 CHECK(validate_upload_framing("4194304",false,false,n)==HttpFraming::ok && n==4194304);
 CHECK(validate_upload_framing("4194305",false,false,n)==HttpFraming::too_large);
 CHECK(validate_upload_framing("1",true,false,n)==HttpFraming::ambiguous);
 CHECK(validate_upload_framing("1",false,true,n)==HttpFraming::ambiguous);
 for (auto s : {"", "0", "-1", "+1", " 1", "1 ", "1,1", "1\r\n", "18446744073709551616"})
   CHECK(validate_upload_framing(s,false,false,n)==HttpFraming::invalid);
 CHECK(validate_upload_framing("0001",false,false,n)==HttpFraming::ok && n==1);
 CHECK(validate_upload_framing("1",false,false,n,0)==HttpFraming::too_large);
 std::cout << "HTTP_REQUEST_LIMITS_TEST_OK\n";
}
