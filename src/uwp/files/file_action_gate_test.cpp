#include "file_action_gate.h"
#include <cstdio>
#include <cstdlib>
using namespace files_ui;
#define CHECK(x) do { if(!(x)) { std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x); std::abort(); } } while(0)
int main() {
 CHECK(safe_relative("Games/Web of Shadows/default.xex"));
 for(auto s: {"","../secret","a/../b","a//b","/root","C:/windows","a\\b","a/.","a/","a/b.","a/with?mark","CON","con.txt","PRN.log","nul","aux.bin","COM1","lPt9.txt","folder/CON","folder/NUL.txt","CONIN$","CONOUT$"}) CHECK(!safe_relative(s));
 CHECK(safe_relative("console.txt")); CHECK(safe_relative("computer.dat")); CHECK(safe_relative("folder/COM10"));
 CHECK(permitted({Action::create_directory,"new-folder",""}));
 CHECK(!permitted({Action::create_directory,"new-folder","",false,false,true}));
 CHECK(permitted({Action::copy,"a","b"}));
 CHECK(!permitted({Action::copy,"a","A"}));
 CHECK(!permitted({Action::copy,"a","b",false,false,true}));
 CHECK(!permitted({Action::move,"a","b"}));
 CHECK(permitted({Action::move,"a","b",true}));
 CHECK(!permitted({Action::erase,"a",""}));
 CHECK(permitted({Action::erase,"a","",true}));
 CHECK(!permitted({Action::erase,"a","",true,true}));
 CHECK(!permitted({Action::move,"folder","folder/child",true,false,false,true}));
 CHECK(!permitted({Action::move,"Folder","folder/child",true,false,false,true}));
 CHECK(permitted({Action::move,"folder","folder2",true,false,false,true}));
 std::puts("FILE_ACTION_GATE_OK");
}
