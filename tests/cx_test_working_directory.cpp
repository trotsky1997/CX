// SPDX-License-Identifier: Apache-2.0
#include "../src/cx_test_runner.hpp"
#include "../src/child.hpp"
#include <cassert>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
using namespace cx;
namespace {
Json config(const Json& value) {
    return {{"kind","test"},{"testRunner",{{"kind","cx-test"},{"workingDirectory",value}}}};
}
template<class Check> void rejects(Check check) {
    bool rejected=false;
    try { check(); } catch(const internal::Failure& e) { rejected=e.code=="test-runner"; }
    assert(rejected);
}
struct Fixture {
    Path root;
    Fixture() {
        auto name=(fs::temp_directory_path()/"cx-test-cwd-XXXXXX").string();
        auto* made=::mkdtemp(name.data());
        assert(made); root=made;
    }
    ~Fixture() { std::error_code ec; fs::remove_all(root,ec); }
};
}
int main(int argc,char** argv) {
    if(argc==2) {
        string value;
        std::ifstream input("fixture.txt");
        assert(input >> value);
        assert(value==argv[1]);
        std::cout<<"actual-child-read:"<<value<<'\n';
        return 0;
    }
    Fixture fixture;
    auto parent=fs::current_path();
    fs::create_directories(fixture.root/"cases/left");
    fs::create_directories(fixture.root/"cases/right");
    for(const auto& [path,value]:std::vector<std::pair<Path,string>>{
            {fixture.root,"root"},{fixture.root/"cases/left","left"},{fixture.root/"cases/right","right"}}) {
        std::ofstream(path/"fixture.txt")<<value;
    }
    const auto selected=cx_test_target(config("cases/left"));
    Options options;
    assert(cx_test_working_directory(selected,fixture.root,options)==fixture.root/"cases/left");
    assert(cx_test_working_directory(CxTestTarget{},fixture.root,options)==fixture.root);
    assert(cx_test_working_directory(cx_test_target(config(".")),fixture.root,options)==fixture.root);
    int actual_launches=0;
    for(const auto& [target,expected]:std::vector<std::pair<CxTestTarget,string>>{
        {selected,"left"},{cx_test_target(config("cases/right")),"right"},{CxTestTarget{},"root"}}) {
        auto child=child::run(fs::absolute(argv[0]),{expected},cx_test_working_directory(target,fixture.root,options),true,-1,nullptr);
        assert(child.status==0 && child.out=="actual-child-read:"+expected+"\n" && child.err.empty());
        assert(fs::current_path()==parent);
        ++actual_launches; std::cout<<child.out;
    }
    for(const Json& invalid:{Json(""),Json("/tmp"),Json("../other"),Json("a/./b"),Json("a//b"),
                             Json("a/"),Json("a\\b"),Json(42)})
        rejects([&]{ (void)cx_test_target(config(invalid)); });
    rejects([&]{ (void)cx_test_working_directory(cx_test_target(config("missing")),fixture.root,options); });
    rejects([&]{ (void)cx_test_working_directory(cx_test_target(config("fixture.txt")),fixture.root,options); });
    fs::create_directory_symlink(fixture.root/"cases/left",fixture.root/"alias");
    rejects([&]{ (void)cx_test_working_directory(cx_test_target(config("alias")),fixture.root,options); });
    options.isolated=true;
    rejects([&]{ (void)cx_test_working_directory(selected,fixture.root,options); });
    options.isolated=false; options.target_root="cross";
    rejects([&]{ (void)cx_test_working_directory(selected,fixture.root,options); });
    assert(actual_launches==3 && fs::current_path()==parent);
    std::cout<<"actual-launches=3 parent-cwd-preserved invalid/config-or-directory-or-mode=13\n";
}
