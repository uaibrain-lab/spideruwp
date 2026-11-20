// SPDX-License-Identifier: MIT
// Strict preflight for one sequential PUT upload chunk. No socket or authentication.
#pragma once
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string_view>
#include "upload_range.h"
namespace uwp_files {
enum class HttpUploadError { ok, malformed, unsupported, duplicate, number, range };
struct HttpUploadInfo { std::uint64_t length=0, offset=0, total=0; };
inline bool http_decimal(std::string_view s, std::uint64_t& n) noexcept {
  if(s.empty()||s.size()>20)return false;
  std::uint64_t v=0;
  for(char c:s){if(c<'0'||c>'9')return false;unsigned d=static_cast<unsigned>(c-'0');
    if(v>(std::numeric_limits<std::uint64_t>::max()-d)/10)return false;
    v=v*10+d;
  }
  n=v;return true;
}
inline bool http_key(std::string_view a,std::string_view b) noexcept {
  if(a.size()!=b.size())return false;
  for(std::size_t i=0;i<a.size();++i){char c=a[i];if(c>='A'&&c<='Z')c=static_cast<char>(c+32);if(c!=b[i])return false;}
  return true;
}
inline HttpUploadError http_upload_preflight(std::string_view raw,std::uint64_t committed,HttpUploadInfo& out) noexcept {
  if(raw.size()>8192||raw.size()<4||raw.substr(raw.size()-4)!="\r\n\r\n")return HttpUploadError::malformed;
  auto first=raw.find("\r\n");
  if(first==std::string_view::npos||raw.substr(0,first)!="PUT /upload HTTP/1.1")return HttpUploadError::unsupported;
  HttpUploadInfo tmp{};unsigned seen=0;bool host_seen=false, auth_seen=false, connection_seen=false;
  for(std::size_t pos=first+2;pos<raw.size()-2;){
    auto end=raw.find("\r\n",pos);if(end==std::string_view::npos)return HttpUploadError::malformed;
    if(end==pos){if(end!=raw.size()-2)return HttpUploadError::malformed;break;}
    auto line=raw.substr(pos,end-pos);pos=end+2;
    if(line.empty()||line[0]==' '||line[0]=='\t')return HttpUploadError::malformed;
    auto colon=line.find(':');if(colon==std::string_view::npos||colon==0)return HttpUploadError::malformed;
    auto key=line.substr(0,colon),val=line.substr(colon+1);
    if(!val.empty()&&val.front()==' ')val.remove_prefix(1);
    if(val.empty()||val.back()==' ')return HttpUploadError::malformed;
    for(unsigned char c:line)if(c<32||c>126)return HttpUploadError::malformed;
    unsigned bit=0;std::uint64_t* target=nullptr;
    if(http_key(key,"content-length")){bit=1;target=&tmp.length;}
    else if(http_key(key,"x-upload-offset")){bit=2;target=&tmp.offset;}
    else if(http_key(key,"x-upload-total")){bit=4;target=&tmp.total;}
    else if(http_key(key,"host")){if(host_seen)return HttpUploadError::duplicate;host_seen=true;continue;}
    else if(http_key(key,"authorization")){if(auth_seen)return HttpUploadError::duplicate;auth_seen=true;continue;}
    else if(http_key(key,"connection")){if(connection_seen)return HttpUploadError::duplicate;connection_seen=true;continue;}
    else return HttpUploadError::unsupported;
    if(seen&bit)return HttpUploadError::duplicate;
    seen|=bit;if(!http_decimal(val,*target))return HttpUploadError::number;
  }
  if(seen!=7||!host_seen)return HttpUploadError::malformed;
  if(validate_chunk({tmp.offset,tmp.length,tmp.total,committed})!=ChunkError::ok)return HttpUploadError::range;
  out=tmp;return HttpUploadError::ok;
}
} // namespace uwp_files
