// SPDX-License-Identifier: Apache-2.0
#include <cx/model.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <iterator>
using namespace cx::model;
struct Member {
    std::string manifest, installed_path;
    std::map<std::string,std::string> includes;
    static constexpr auto cx_fields() {return fields(field<&Member::manifest>("manifest"),
        field<&Member::installed_path>("installedPath"),field<&Member::includes>("includePaths"));}
};
struct Workspace {
    std::string format;
    std::map<std::string,Member> packages;
    static constexpr auto cx_fields() {return fields(field<&Workspace::format>("format"),field<&Workspace::packages>("packages"));}
};
int main(int argc,char** argv) {
    assert(argc==2); std::ifstream f(argv[1],std::ios::binary);assert(f);
    std::string source((std::istreambuf_iterator<char>(f)),{});
    const options policy{.extra_fields=extra::ignore};
    auto workspace=validate_json<Workspace>(source,policy);assert(workspace);
    source.clear(); const auto& model=workspace->packages.at("cx-model");
    assert(model.manifest=="packages/cx-model/cx.toml" && model.includes.size()==1 && model.includes.at("support")=="include");
    auto wire=dump_json(*workspace);assert(wire);auto restored=validate_json<Workspace>(*wire);assert(restored);
    assert(restored->packages.at("cx-model").installed_path==model.installed_path);
    auto input=cx::json::parse(*wire);assert(input);
    auto& table=input->as<cx::json::object>().at("packages").as<cx::json::object>();
    table.at("cx-model").as<cx::json::object>()["manifest"]=false;
    table.at("cx-core").as<cx::json::object>()["installedPath"]=cx::json::array{"secret-value"};
    auto bad=validate<Workspace>(*input);assert(!bad && bad.error().errors.size()==2);
    assert((bad.error().errors.front().loc==location{std::string("packages"),std::string("cx-core"),std::string("installedPath")}));
    assert((bad.error().errors.back().loc==location{std::string("packages"),std::string("cx-model"),std::string("manifest")}));
    assert(bad.error().json().find("secret-value")==std::string::npos);
    auto capped=validate_json<Workspace>(cx::json::stringify(*input),{.max_errors=1});assert(!capped && capped.error().truncated && capped.error().errors.size()==1);
    auto zero=validate_json<Workspace>(cx::json::stringify(*input),{.max_errors=0});
    assert(!zero && zero.error().truncated && zero.error().errors.empty());
    std::cout<<"zero_budget="<<zero.error().errors.size()<<" real_members="<<restored->packages.size()<<" model="<<model.installed_path<<" includes="<<model.includes.size()
             <<" independent_errors="<<bad.error().errors.size()<<" capped="<<capped.error().errors.size()<<" truncated=1\n";
}
