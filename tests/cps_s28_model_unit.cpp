// SPDX-License-Identifier: Apache-2.0
#include "cps.hpp"
#include <cassert>
#include <fstream>
#include <iostream>
using namespace cx;
using namespace cx::cps;
int main(int argc,char**argv){
    assert(argc==2);
    auto dir=Path(argv[1]);assert(fs::create_directory(dir));
    auto source=dir/"Model.cps";
    Json base=Json::parse(R"({"name":"Model","cps_version":"0.15","version":"2.1","compat_version":"2.0","default_components":["core"],"platform":{"isa":"x86_64","cpp_runtime_vendor":null},"components":{"core":{"type":"interface","includes":["@prefix@/include"],"configurations":{"Debug":{"definitions":{"cpp":{"DEBUG":"1"}}},"Release":{"includes":null}}},"future":{"type":"future"}}})");
    base["prefix"]=dir.generic_string();
    auto write=[](const Path& p,const string& data){std::ofstream f(p,std::ios::binary);f<<data;assert(f.good());};
    auto m=parse_package(base,source);assert(m&&m->name=="Model"&&m->work.components==2&&m->work.ignored_components==1&&m->work.configurations==2);
    assert(m->components.size()==1&&m->raw.at("components").size()==2&&!m->platform.contains("cpp_runtime_vendor"));
    assert(m->components.at("core").at("configurations").at("Release").at("includes").is_null());
    assert(m->work.descriptor_files==0&&m->work.json_nodes>0&&m->work.max_json_depth>1);
    auto copy=base;copy.erase("cps_version");auto out=export_package(copy);assert(out&&*out==base);
    for(auto key:{"prefix","cps_path"}){auto invalid=base;invalid[key]="@prefix@/lib";assert(!parse_package(invalid,source));}
    auto invalid=base;invalid["cps_version"]="0.999";assert(!parse_package(invalid,source));
    invalid=base;invalid["name"]="bad/name";assert(!parse_package(invalid,source));
    invalid=base;invalid["components"]["extra"]=Json::parse(R"({"type":"interface","includes":{"cpp":["@prefix@/include"],"c":42}})");
    assert(!parse_package(invalid,source)&&!export_package(invalid));
    invalid=base;invalid["components"]["archive"]=Json::parse(R"({"type":"archive","location":"@prefix@/lib/a.a","configurations":{"Release":{"location":null}}})");
    assert(!parse_package(invalid,source));
    invalid=base;invalid["components"]["core"]["location"]="@prefix@/../escape";assert(!parse_package(invalid,source));
    invalid=base;invalid["default_components"]={"future"};assert(!parse_package(invalid,source));
    Limits small;small.max_nodes=4;assert(!parse_package(base,source,small));
    write(source,base.dump());auto loaded=load_package(source);assert(loaded&&loaded->work.descriptor_files==1&&loaded->work.descriptor_bytes==base.dump().size()&&loaded->work.directory_entries==1);
    auto supp=dir/"Model@Debug.cps";Json appendix=Json::parse(R"({"name":"Model","configuration":"Debug","components":{"core":{"compile_features":["cxx_std_23"]}}})");
    write(supp,appendix.dump());loaded=load_package(source);assert(loaded&&loaded->work.descriptor_files==2&&loaded->work.descriptor_bytes==base.dump().size()+appendix.dump().size()&&loaded->work.directory_entries==2);
    assert(loaded->components.at("core").at("configurations").at("Debug").contains("compile_features"));
    appendix["name"]="Other";write(supp,appendix.dump());assert(!load_package(source));
    const auto duplicate=dir/"duplicate.json";write(duplicate,"{\"name\":\"A\",\"name\":\"B\"}");
    auto repeated=load_document(duplicate);assert(!repeated&&repeated.error().message.find("duplicate JSON")!=string::npos);
    const auto deep=dir/"deep.json";write(deep,string(65,'[')+"0"+string(65,']'));
    assert(!load_document(deep));
    Limits budget;budget.max_directory_entries=1;assert(!load_package(source,budget));
    std::cout<<"CPS S28 MODEL direct cases PASS\\n";
}
