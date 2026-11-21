// SPDX-License-Identifier: MIT
#include "../src/uwp/files/lan_token_codec.h"
#include <cstdio>
#include <cstdlib>
using uwp_files::LanTokenCodec;
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
int main() {
  LanTokenCodec::Token token{};
  for (unsigned i=0;i<token.size();++i) token[i]=static_cast<unsigned char>(i);
  auto encoded=LanTokenCodec::encode(token);
  CHECK(encoded.size()==64 && encoded.substr(0,8)=="00010203");
  LanTokenCodec::Token decoded{};
  CHECK(LanTokenCodec::decode(encoded,decoded) && decoded==token);
  for (auto invalid : {std::string(63,'0'),std::string(65,'0'),std::string(64,'g'),std::string(64,'A'),std::string(64,'/')}) {
    decoded.fill(0xff);
    CHECK(!LanTokenCodec::decode(invalid,decoded));
    CHECK(decoded==LanTokenCodec::Token{});
  }
#ifndef _WIN32
  decoded.fill(0xff);
  CHECK(!LanTokenCodec::generate(decoded));
  CHECK(decoded==LanTokenCodec::Token{});
#endif
  std::puts("LAN_TOKEN_CODEC_OK");
}
