// SPDX-License-Identifier: Apache-2.0
#include "../src/gnu_module_batch.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
#include <nlohmann/json.hpp>
int main(int argc,char** argv){
 using namespace cx::gnu_batch;assert(argc==2||argc==3);
 fs::path cwd=fs::absolute(argv[1]);fs::create_directories(cwd/"gcm.cache");
 auto unit=[&](std::string name,std::string mod){return Unit{cwd/(name+".cppm"),cwd/("obj-"+name+".o"),cwd/"gcm.cache"/(mod+".gcm")};};
 auto a=unit("first","sample.a"),b=unit("second","sample.b");
 Args flags=argc==3?Args{"--backend=gcc","-std=c++23","-fmodules","-x","c++"}:Args{"-std=c++20","-fmodules-ts","-x","c++"};
 assert(!flags_ok({"-save-temps"})&&flags_ok(flags));
 assert(compile(cwd,flags,{a,a},[](const Args&){assert(false);return true;})==Result::single);
 assert(compile(cwd,flags,{a,b},[&](const Args& command){
     std::ofstream(cwd/"first.o")<<"partial";std::ofstream(a.bmi)<<"partial";
     assert(command.back()==b.source.string());return false;
 })==Result::retry_single);
 assert(!fs::exists(cwd/"first.o")&&!fs::exists(a.bmi));
 // The observer launches the actual compiler, exactly once, from this driver.
 auto result=compile(cwd,flags,{a,b},[&](const Args& command){
     std::cout<<nlohmann::json(command).dump()<<std::endl;
     std::string line;std::getline(std::cin,line);return line=="ok";
 });
 assert(result==Result::compiled);
}
