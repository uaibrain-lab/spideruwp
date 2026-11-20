#include "http_upload_preflight.h"
#include <cstdlib>
#include <iostream>
#include <string>
using namespace uwp_files;
static void check(bool x){if(!x)std::abort();}
int main(){
  const std::string valid="PUT /upload HTTP/1.1\r\nHost: xbox\r\nContent-Length: 4\r\nX-Upload-Offset: 0\r\nX-Upload-Total: 5368709120\r\n\r\n";
  HttpUploadInfo info{};
  check(http_upload_preflight(valid,0,info)==HttpUploadError::ok);
  check(info.total==5368709120ULL);
  check(http_upload_preflight(valid,1,info)==HttpUploadError::range);
  check(http_upload_preflight(valid+"x",0,info)==HttpUploadError::malformed);
  auto change=[](std::string s,std::string a,std::string b){auto p=s.find(a);check(p!=std::string::npos);s.replace(p,a.size(),b);return s;};
  check(http_upload_preflight(change(valid,"Content-Length: 4","Content-Length: -1"),0,info)==HttpUploadError::number);
  check(http_upload_preflight(change(valid,"Content-Length: 4","Content-Length: 4194305"),0,info)==HttpUploadError::range);
  check(http_upload_preflight(change(valid,"Content-Length: 4","Content-Length: 18446744073709551616"),0,info)==HttpUploadError::number);
  check(http_upload_preflight(change(valid,"Host: xbox","Transfer-Encoding: chunked"),0,info)==HttpUploadError::unsupported);
  check(http_upload_preflight(change(valid,"Host: xbox","Content-Length: 3"),0,info)==HttpUploadError::duplicate);
  check(http_upload_preflight(change(valid,"Host: xbox","\tHost: xbox"),0,info)==HttpUploadError::malformed);
  check(http_upload_preflight(change(valid,"PUT /upload HTTP/1.1","POST /upload HTTP/1.1"),0,info)==HttpUploadError::unsupported);
  check(http_upload_preflight(change(valid,"Host: xbox","Host: xbox\r\nHost: xbox"),0,info)==HttpUploadError::duplicate);
  check(http_upload_preflight(change(valid,"Host: xbox","Host: xbox\r\n\r\nInjected: yes"),0,info)==HttpUploadError::malformed);
  check(http_upload_preflight(change(valid,"Host: xbox","Authorization: Bearer token"),0,info)==HttpUploadError::malformed);
  check(http_upload_preflight(change(valid,"Host: xbox","Host: xbox\r\nAuthorization: a\r\nAuthorization: b"),0,info)==HttpUploadError::duplicate);
  std::cout<<"HTTP_UPLOAD_PREFLIGHT_OK\n";
}
