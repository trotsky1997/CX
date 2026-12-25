// SPDX-License-Identifier: Apache-2.0
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <stdexcept>
#include <utility>
import cx.test.fs;

namespace {
using namespace cx::test;
struct Observation {
    std::filesystem::path dir,file;
    std::string phases;
};
class Example final : public TemporaryFixture {
    std::string mode_;
    Observation& seen_;
    void on_setup(Context& c) override {
        seen_.phases+="S";
        seen_.dir=directory().native();
        auto& owned=make_file(c,"payload");
        seen_.file=owned.path().native();
        const std::string payload="fixture-data:"+mode_;
        auto wrote=owned.file().write_some(cx::Bytes{
            reinterpret_cast<const std::byte*>(payload.data()),payload.size()});
        c.require(wrote && *wrote==payload.size() && owned.file().flush(),"native owned file wrote bytes");
        if(mode_=="setup-failure") throw std::runtime_error("fixture setup failure");
    }
    void on_teardown(Context& c) override {
        seen_.phases+="T";
        std::ifstream in(seen_.file); std::string value;
        std::getline(in,value);
        c.check(value=="fixture-data:"+mode_,"owned file retained to teardown");
        if(mode_=="teardown-failure") throw std::runtime_error("fixture teardown failure");
    }
public:
    Example(cx::Path p,std::string mode,Observation& seen)
        : TemporaryFixture(std::move(p),"module-fixture"),mode_(std::move(mode)),seen_(seen) {}
    void body(Context& c) override {
        seen_.phases+="B";
        c.check(std::filesystem::is_regular_file(seen_.file),"body observes owned file");
    }
};
}
int main(int argc,char** argv) {
    using namespace cx::test;
    Registry registry;
    if(!registry.add_function("module-fs","isolated_temporary_fixtures",[](Context& c){
        auto tmp=cx::Path::native(std::filesystem::temp_directory_path());
        c.require(bool(tmp),"actual temporary parent");
        auto owner=cx::fs::TemporaryDirectory::create(*tmp,"cx-module-parent");
        c.require(bool(owner),"own temporary parent");
        Registry local; std::map<std::string,Observation> observations;
        for(const std::string mode: {"success","setup-failure","teardown-failure"}) {
            auto& observed=observations[mode];
            auto parent=owner->path();
            c.require(local.add({{"owned",mode,stable_id("owned",mode),SourceLocation::current(),{}},
               [parent,mode,&observed]{return std::make_unique<Example>(parent,mode,observed);}}),"registered fixture");
        }
        const auto result=Runner{}.run(local);
        c.check(result.selected==3 && result.passed==1 && result.failed==2,"actual mixed fixture outcomes");
        std::set<std::filesystem::path> unique;
        for(const auto& [mode,value]:observations){
            c.check(value.phases==(mode=="setup-failure"?"ST":"SBT"),"step order");
            c.check(unique.insert(value.dir).second,"fresh fixture directory");
            c.check(value.file.parent_path()==value.dir,"file belongs to its directory");
            c.check(!std::filesystem::exists(value.file) && !std::filesystem::exists(value.dir),"owned resources removed");
            std::cout<<mode<<"|"<<value.phases<<"|"<<value.dir.string()<<"|"<<value.file.string()<<"\n";
        }
        c.check(std::filesystem::is_empty(owner->path().native()),"parent contains no children");
        c.check(bool(owner->remove()),"remove owned parent");
        std::cout<<format_report(result,ReportFormat::json);
    })) return 2;
    return run_main(registry,argc,argv,std::cout,std::cerr);
}
