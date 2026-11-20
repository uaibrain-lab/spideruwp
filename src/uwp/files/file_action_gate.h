#pragma once
#include <string_view>
namespace files_ui {
enum class Action { create_directory, copy, move, rename, erase };
struct Request {
 Action action; std::string_view source, destination;
 bool confirmation=false, source_is_root=false, destination_exists=false, source_is_directory=false;
};
inline char fold_ascii(char c) noexcept { return c>='A'&&c<='Z' ? static_cast<char>(c+('a'-'A')) : c; }
inline bool equal_windows(std::string_view a,std::string_view b) noexcept {
 if(a.size()!=b.size()) return false;
 for(std::size_t i=0;i<a.size();++i) if(fold_ascii(a[i])!=fold_ascii(b[i])) return false;
 return true;
}
inline bool reserved_component(std::string_view part) noexcept {
 auto stem=part.substr(0,part.find('.'));
 for(auto name:{"con","prn","aux","nul","conin$","conout$"}) if(equal_windows(stem,name)) return true;
 if(stem.size()==4 && (equal_windows(stem.substr(0,3),"com")||equal_windows(stem.substr(0,3),"lpt"))) {
  char n=stem[3]; if((n>='1'&&n<='9') || static_cast<unsigned char>(n)==0xb9 || static_cast<unsigned char>(n)==0xb2 || static_cast<unsigned char>(n)==0xb3) return true;
 }
 return false;
}
// Lexical preflight only: not a filesystem containment check. Windows is case-insensitive by default.
inline bool safe_relative(std::string_view p) noexcept {
 if(p.empty() || p.size()>1024 || p.front()=='/' || p.front()=='\\' || p.back()=='/') return false;
 std::size_t start=0;
 while(start<p.size()) {
  auto end=p.find('/',start); if(end==std::string_view::npos) end=p.size();
  auto part=p.substr(start,end-start);
  if(part.empty() || part=="." || part==".." || part.size()>255 || reserved_component(part)) return false;
  for(unsigned char c:part) if(c<32 || c==127 || c=='\\' || c==':' || c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|') return false;
  if(part.back()=='.' || part.back()==' ') return false;
  start=end+1;
 }
 return true;
}
inline bool permitted(const Request& r) noexcept {
 if(r.source_is_root || !safe_relative(r.source)) return false;
 if(r.action==Action::erase) return r.confirmation;
 if(r.action==Action::create_directory) return !r.destination_exists && r.destination.empty();
 if(!safe_relative(r.destination) || r.destination_exists || equal_windows(r.source,r.destination)) return false;
 if(r.source_is_directory && r.destination.size()>r.source.size() && r.destination[r.source.size()]=='/' && equal_windows(r.destination.substr(0,r.source.size()),r.source)) return false;
 return (r.action!=Action::move && r.action!=Action::rename) || r.confirmation;
}
}
