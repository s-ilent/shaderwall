#include "occlusion_policy.h"
#include "steam_policy.h"
#include <cassert>
#include <cmath>
#include <iostream>
#include <random>
using namespace swocclusion;
int main(){unsigned count=0;auto test=[&](bool b){assert(b);++count;};Rect area{0,0,100,100};
    test(fraction(area,{})==0);test(fraction(area,{{0,0,100,100}})==1);test(fraction(area,{{0,0,50,100},{50,0,100,100}})==1);
    test(fraction(area,{{0,0,50,100},{0,0,50,100}})==.5);test(fraction(area,{{0,0,60,100},{40,0,90,100}})==.9);
    test(fraction(area,{{-200,-200,25,200},{75,-200,200,200}})==.5);test(fraction({-100,-100,0,0},{{-100,-100,-50,0},{-50,-100,0,0}})==1);
    test(fraction(area,{{100,0,200,100},{0,100,100,200}})==0);test(fraction({0,0,0,100},{{0,0,100,100}})==0);test(!hidden(area,{{0,0,98,100}}));test(hidden(area,{{0,0,99,100}}));
    // Compare sweep against a brute-force pixel mask for many overlapping / clipped rectangles.
    std::mt19937 rng(12345);for(int i=0;i<500;++i){std::vector<Rect> r;for(unsigned j=0,n=static_cast<unsigned>(rng()%12);j<n;++j){int x=int(rng()%20)-5,y=int(rng()%20)-5;r.push_back({x,y,x+int(rng()%12),y+int(rng()%12)});}unsigned pixels=0;for(int y=0;y<10;++y)for(int x=0;x<10;++x){if(std::any_of(r.begin(),r.end(),[&](Rect a){return x>=a.left&&x<a.right&&y>=a.top&&y<a.bottom;}))++pixels;}test(std::abs(fraction({0,0,10,10},r)-double(pixels)/100)<1e-12);}
    using namespace swsteam;
    auto paths=library_paths(R"vdf("libraryfolders" { "0" { "path" "C:\\Steam" "apps" { "1" "12" }} "1" "D:\\Games" "label" "ignore" })vdf");test(paths.size()==2);test(paths[0]==R"(C:\Steam)");test(paths[1]==R"(D:\Games)");
    test(library_paths("//comment\nLibraryFolders { 0 { path \"E:/Games\" } }").at(0)=="E:/Games");test(library_paths("libraryfolders { 0 { path A path B } }").empty());test(library_paths("libraryfolders { 0 A } LIBRARYFOLDERS { 1 B }").empty());
    auto manifest=[](std::string id,std::string dir,std::string flags){return "\"AppState\" { \"appid\" \""+id+"\" \"installdir\" \""+dir+"\" \"StateFlags\" \""+flags+"\" }";};
    test(installed_dir(manifest("123","Game Name","4"),"123")=="Game Name");test(installed_dir(manifest("123","Game","6"),"123")=="Game");test(!installed_dir(manifest("123","Game","2"),"123"));test(!installed_dir(manifest("123","Game","4"),"124"));test(!installed_dir(manifest("228980","Steamworks Shared","4"),"228980"));
    for(auto d:{"..",".","../other","C:/test","a/b","a:b","a.","a ",""})test(!installed_dir(manifest("123",d,"4"),"123"));
    test(!installed_dir("AppState { appid 123 installdir A installdir B StateFlags 4 }","123"));test(!installed_dir("AppState { appid 123 installdir A }","123"));
    for(auto bad:{"{", "a {", "a \"unterminated", "a b }","a", "a { b }"}){bool rejected=false;try{(void)Parser(bad).parse();}catch(const std::runtime_error&){rejected=true;}test(rejected);}
    std::string nested;for(int i=0;i<20;++i)nested+="a {";for(int i=0;i<20;++i)nested+="}";bool rejected=false;try{(void)Parser(nested).parse();}catch(const std::runtime_error&){rejected=true;}test(rejected);
    auto same=[](std::wstring_view a,std::wstring_view b){return a==b;};test(under(L"D:\\Games\\Game",L"D:\\Games\\Game\\bin\\Game.exe",same));test(!under(L"D:\\Games\\Game",L"D:\\Games\\Game2\\Game.exe",same));test(!under(L"D:\\Games\\Game",L"D:\\Games\\Game",same));test(helper(L"UnityCrashHandler64.EXE"));test(helper(L"steamwebhelper.exe"));test(!helper(L"game.exe"));
    std::cout<<"PASS "<<count<<" coverage and Steam metadata assertions\n";
}
