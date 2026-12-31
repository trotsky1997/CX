// SPDX-License-Identifier: Apache-2.0
#include "cli_directory_take.hpp"
using Strings=std::vector<std::string>;
using cx::cli::take_directory;
using cx::cli::Invalid;
static bool same(const Strings& a,const Strings& b){
    if(a.size()!=b.size())return false;
    for(std::size_t i=0;i<a.size();++i)if(a[i]!=b[i])return false;
    return true;
}
static bool directory_case(Strings argv,const char* expected,const Strings& rest){
    auto value=take_directory(argv);
    return value&&*value==expected&&same(argv,rest);
}
static bool stop_case(Strings argv){
    const Strings before=argv;
    return !take_directory(argv)&&same(argv,before);
}
static bool invalid_case(Strings argv,const char* expected,const Strings& rest){
    try{(void)take_directory(argv);}
    catch(const Invalid& e){return e.status==114&&e.message==expected&&same(argv,rest);}
    return false;
}
int main(){
    const Strings rest={"cx","--json","run","--","-C","x"};
    if(!directory_case({"cx","-C","dir","--json","run","--","-C","x"},"dir",rest)||
       !directory_case({"cx","--json","--directory=dir","run","--","-C","x"},"dir",rest)||
       !directory_case({"cx","-Cdir","--json","run","--","-C","x"},"dir",rest)||
       !directory_case({"cx","--directory","dir","--json","run","--","-C","x"},"dir",rest))return 1;
    if(!directory_case({"cx","--directory=--json","help"},"--json",{"cx","help"})||
       !directory_case({"cx","--json=invalid","-Cdir","check"},"dir",{"cx","--json=invalid","check"}))return 2;
    if(!stop_case({"cx","run","--cwd","-C"})||!stop_case({"cx","run","--","--directory=foo"})||
       !stop_case({"cx","--","-C","foo"})||!stop_case({"cx","--unknown","-C","foo"})||
       !stop_case({"cx","--manifest-path","foo","-C","dir"})||!stop_case({"cx"}))return 3;
    const char* missing="--directory expects 1 nonempty value (attach a path starting with '-')";
    if(!invalid_case({"cx","-C"},missing,{"cx","-C"})||
       !invalid_case({"cx","--directory","--json","help"},missing,{"cx","--directory","--json","help"})||
       !invalid_case({"cx","--directory="},"--directory expects 1 nonempty value",{"cx","--directory="})||
       !invalid_case({"cx","-C","foo","--json","--directory=bar"},"--directory may be specified only once",{"cx","--json","--directory=bar"}))return 4;
    std::optional<std::string> manifest;
    Strings mixed={"cx","--manifest-path","p.toml","--json","--directory","dir","run","--","-C"};
    auto val=take_directory(mixed,&manifest);
    if(!val||*val!="dir"||!manifest||*manifest!="p.toml"||!same(mixed,{"cx","--json","run","--","-C"}))return 5;
    manifest.reset();
    Strings manifest_only={"cx","--manifest-path=q.toml","build"};
    if(take_directory(manifest_only,&manifest)||!manifest||*manifest!="q.toml"||!same(manifest_only,{"cx","build"}))return 6;
    manifest.reset();
    Strings duplicate={"cx","--manifest-path=a.toml","--manifest-path=b.toml","build"};
    try{(void)take_directory(duplicate,&manifest);return 7;}
    catch(const Invalid& e){if(e.status!=114||e.message!="--manifest-path may be specified only once"||
        !manifest||*manifest!="a.toml"||!same(duplicate,{"cx","--manifest-path=b.toml","build"}))return 8;}
    manifest.reset();
    Strings missing_manifest={"cx","--manifest-path=","build"};
    try{(void)take_directory(missing_manifest,&manifest);return 9;}
    catch(const Invalid& e){if(e.status!=114||e.message!="--manifest-path expects 1 nonempty value"||
        manifest||!same(missing_manifest,{"cx","--manifest-path=","build"}))return 10;}
    const char raw[]={'-','C','a','\0',static_cast<char>(0x80),'z'};
    Strings counted={"cx",std::string(raw,6),"run"};
    auto owner=take_directory(counted);
    if(!owner||owner->size()!=4||owner->data()[0]!='a'||owner->data()[1]!='\0'||
       owner->data()[2]!=static_cast<char>(0x80)||owner->data()[3]!='z'||owner->c_str()[4]||
       !same(counted,{"cx","run"}))return 11;
    counted[1]="build";
    if(owner->data()[3]!='z'||owner->data()[1]!='\0')return 12;
    const char stop[]={'-','-','j','s','o','n','\0','!'};
    if(!stop_case({"cx",std::string(stop,7),"-Cdir","run"}))return 13;
    return 42;
}
