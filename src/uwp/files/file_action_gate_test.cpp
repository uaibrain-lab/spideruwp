#include "file_action_gate.h"
#include <cstdio>
#include <cstdlib>
using namespace files_ui;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
int main() {
 CHECK(safe_relative("Games/GTA IV/default.xex"));
 for(auto s: {"","../secret","a/../b","a//b","/root","C:/windows","a\\b","a/.","a/","a/b.","a/with?mark"}) CHECK(!safe_relative(s));
 CHECK(permitted({Action::create_directory,"new-folder",""}));
 CHECK(!permitted({Action::create_directory,"new-folder","",false,false,true}));
 CHECK(permitted({Action::copy,"a","b"}));
 CHECK(!permitted({Action::copy,"a","a"}));
 CHECK(!permitted({Action::copy,"a","b",false,false,true}));
 CHECK(!permitted({Action::move,"a","b"}));
 CHECK(permitted({Action::move,"a","b",true}));
 CHECK(!permitted({Action::erase,"a",""}));
 CHECK(permitted({Action::erase,"a","",true}));
 CHECK(!permitted({Action::erase,"a","",true,true}));
 CHECK(!permitted({Action::move,"folder","folder/child",true,false,false,true}));
 CHECK(permitted({Action::move,"folder","folder2",true,false,false,true}));
 std::puts("FILE_ACTION_GATE_OK");
}
