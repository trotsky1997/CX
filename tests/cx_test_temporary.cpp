// SPDX-License-Identifier: Apache-2.0
#include <cx/test/temporary.hpp>
#include <cx/test/report.hpp>
#include <cassert>
#include <fstream>
#include <iostream>
#include <map>
#include <set>

#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <system_error>
#include <utility>

namespace {

// CX_TEST_TEMP_PARENT may name an existing test-owned directory. Otherwise
// use the OS temporary directory as the parent of our owned resources.
cx::Path test_parent(cx::test::Context& context) {
    std::filesystem::path native;
    if (const char* configured = std::getenv("CX_TEST_TEMP_PARENT")) {
        auto path = cx::Path::from_utf8(configured);
        context.require(static_cast<bool>(path), "valid CX_TEST_TEMP_PARENT");
        return std::move(*path);
    }
    std::error_code ec;
    native = std::filesystem::temp_directory_path(ec);
    context.require(!ec, "OS temporary directory is available");
    auto path = cx::Path::native(std::move(native));
    context.require(static_cast<bool>(path), "valid OS temporary directory path");
    return std::move(*path);
}

bool entry_exists(const cx::Path& path) {
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(path.native(), ec);
    return !ec && status.type() != std::filesystem::file_type::not_found;
}

enum class Scenario {
    normal,
    setup_failure,
    setup_nonfatal_failure,
    setup_skip,
    body_failure,
    body_skip,
    teardown_failure,
    invalid_directory_prefix,
    invalid_file_prefix
};

struct Observations {
    cx::Path directory;
    cx::Path first;
    cx::Path second;
    bool setup_entered = false;
    bool body_entered = false;
    bool teardown_entered = false;
    bool teardown_had_resources = false;
    bool teardown_had_directory = false;
    bool teardown_had_first = false;
};

class ProbeFixture final : public cx::test::TemporaryFixture {
    Scenario scenario_;
    std::shared_ptr<Observations> observed_;

    void on_setup(cx::test::Context& context) override {
        observed_->setup_entered = true;
        observed_->directory = directory();
        auto& first = make_file(context, "first");
        observed_->first = first.path();
        auto& second = make_file(context, scenario_ == Scenario::invalid_file_prefix ? "bad/name" : "second");
        observed_->second = second.path();
        if (scenario_ == Scenario::setup_failure)
            throw std::runtime_error("setup failure");
        if (scenario_ == Scenario::setup_nonfatal_failure)
            context.fail("setup assertion failure");
        if (scenario_ == Scenario::setup_skip)
            context.skip("setup skip");
    }

public:
    ProbeFixture(cx::Path parent, Scenario scenario, std::shared_ptr<Observations> observed)
        : TemporaryFixture(std::move(parent), scenario == Scenario::invalid_directory_prefix ? "bad/name" : "probe"),
          scenario_(scenario), observed_(std::move(observed)) {}

    void body(cx::test::Context& context) override {
        observed_->body_entered = true;
        context.check(entry_exists(observed_->directory), "directory exists during body");
        context.check(entry_exists(observed_->first), "first file exists during body");
        context.check(entry_exists(observed_->second), "second file exists during body");
        context.check(observed_->first != observed_->second, "files have distinct paths");
        if (scenario_ == Scenario::body_failure)
            throw std::runtime_error("body failure");
        if (scenario_ == Scenario::body_skip)
            context.skip("body skip");
    }

    void on_teardown(cx::test::Context&) override {
        observed_->teardown_entered = true;
        observed_->teardown_had_directory = entry_exists(directory());
        observed_->teardown_had_first = entry_exists(observed_->first);
        observed_->teardown_had_resources = observed_->teardown_had_directory &&
            observed_->teardown_had_first && entry_exists(observed_->second);
        if (scenario_ == Scenario::teardown_failure)
            throw std::runtime_error("teardown failure");
    }
};

void exercise(cx::test::Context& context, Scenario scenario, cx::test::Status expected) {
    auto parent = test_parent(context);
    auto observed = std::make_shared<Observations>();
    cx::test::Registry registry;
    const bool registered = registry.add({
        {"temporary", "probe", cx::test::stable_id("temporary", "probe"), cx::test::SourceLocation::current(), {}},
        [parent, scenario, observed]() -> std::unique_ptr<cx::test::Fixture> {
            return std::make_unique<ProbeFixture>(parent, scenario, observed);
        }
    });
    context.require(registered, "probe registered");
    const auto result = cx::test::run(registry);
    context.require(result.tests.size() == 1, "one probe result");
    context.check(result.tests.front().status == expected, "expected probe status");

    if (!observed->directory.empty())
        context.check(!entry_exists(observed->directory), "directory removed");
    if (!observed->first.empty())
        context.check(!entry_exists(observed->first), "first file removed");
    if (!observed->second.empty())
        context.check(!entry_exists(observed->second), "second file removed");
    const bool acquired_directory = scenario != Scenario::invalid_directory_prefix;
    context.check(observed->setup_entered == acquired_directory, "setup hook requires acquired directory");
    context.check(observed->teardown_entered == acquired_directory, "teardown hook matches entered setup");
    context.check(observed->teardown_had_directory == acquired_directory, "directory available in teardown");
    context.check(observed->teardown_had_first == acquired_directory, "first acquired file available in teardown");
    const bool body_expected = scenario == Scenario::normal || scenario == Scenario::body_failure ||
        scenario == Scenario::body_skip || scenario == Scenario::teardown_failure;
    context.check(observed->body_entered == body_expected, "body suppressed after setup failure or skip");
    if (acquired_directory && scenario != Scenario::invalid_file_prefix)
        context.check(observed->teardown_had_resources, "resources available in teardown");
}

} // namespace

CX_TEST("temporary fixture", "normal lifecycle") {
    exercise(cx_test_context, Scenario::normal, cx::test::Status::passed);
}

CX_TEST("temporary fixture", "setup exception cleans up") {
    exercise(cx_test_context, Scenario::setup_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "nonfatal setup failure cleans up after hook") {
    exercise(cx_test_context, Scenario::setup_nonfatal_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "setup skip cleans up") {
    exercise(cx_test_context, Scenario::setup_skip, cx::test::Status::skipped);
}

CX_TEST("temporary fixture", "body exception cleans up") {
    exercise(cx_test_context, Scenario::body_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "body skip cleans up") {
    exercise(cx_test_context, Scenario::body_skip, cx::test::Status::skipped);
}

CX_TEST("temporary fixture", "teardown exception cleans up") {
    exercise(cx_test_context, Scenario::teardown_failure, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "directory creation failure is reported") {
    exercise(cx_test_context, Scenario::invalid_directory_prefix, cx::test::Status::failed);
}

CX_TEST("temporary fixture", "file creation failure is reported") {
    exercise(cx_test_context, Scenario::invalid_file_prefix, cx::test::Status::failed);
}

namespace {
using namespace cx::test;
struct ActualPaths { std::filesystem::path dir,file; };
struct ActualFixture final : TemporaryFixture {
    std::string mode;
    ActualPaths& paths;
    ActualFixture(cx::Path parent,std::string value,ActualPaths& observed)
        : TemporaryFixture(std::move(parent),"actual"),mode(std::move(value)),paths(observed) {}
    void on_setup(Context& c) override {
        paths.dir=directory().native();
        auto& file=make_file(c,"owned");
        paths.file=file.path().native();
        const std::string payload="actual fixture bytes:"+mode;
        auto result=file.file().write_some(cx::Bytes{
            reinterpret_cast<const std::byte*>(payload.data()),payload.size()});
        c.require(result && *result==payload.size() && file.file().flush(),"CoreFS wrote fixture bytes");
        std::cout<<"directory="<<paths.dir.string()<<"\nfile="<<paths.file.string()<<"\n";
        if(mode=="setup-failure") throw std::runtime_error("actual setup failure");
    }
    void body(Context& c) override { c.check(std::filesystem::is_regular_file(paths.file),"owned file is present in body"); }
    void on_teardown(Context& c) override {
        std::ifstream stream(paths.file); std::string actual;
        std::getline(stream,actual);
        c.check(actual=="actual fixture bytes:"+mode,"owned file bytes available at teardown");
        if(mode=="cleanup-failure") {
            std::ofstream own_extra(paths.dir/"explicit-extra.txt"); own_extra<<"caller-owned extra";
            own_extra.close();
            c.check(std::filesystem::exists(paths.dir/"explicit-extra.txt"),"unregistered file intentionally retained");
        }
        if(mode=="teardown-failure") throw std::runtime_error("actual teardown failure");
    }
};
RunResult actual_run(cx::Path parent,bool leave_extra) {
    Registry tests;
    std::map<std::string,ActualPaths> paths;
    for(const char* name:{"success","setup-failure","teardown-failure","cleanup-failure"}){
        const std::string mode(name);
        auto& observed=paths[mode];
        assert(tests.add({{"ActualFS",mode,stable_id("ActualFS",mode),SourceLocation::current(),{}},
            [parent,mode,&observed]{return std::make_unique<ActualFixture>(parent,mode,observed);}}));
    }
    RunOptions options; options.capture_output=true;
    const auto actual=Runner{}.run(tests,options);
    assert(actual.selected==4 && actual.passed==1 && actual.failed==3);
    std::set<std::filesystem::path> distinct;
    for(const auto& [name,path]:paths){
        assert(distinct.insert(path.dir).second && !std::filesystem::exists(path.file));
        if(name=="cleanup-failure"){
            assert(std::filesystem::is_directory(path.dir));
            assert(std::filesystem::is_regular_file(path.dir/"explicit-extra.txt"));
            if(!leave_extra){
                assert(std::filesystem::remove(path.dir/"explicit-extra.txt"));
                assert(std::filesystem::remove(path.dir));
            }
        } else assert(!std::filesystem::exists(path.dir));
    }
    return actual;
}
}
int main(int argc,char** argv) {
    if(argc==2 && std::string_view(argv[1])=="--cleanup-probe"){
        const char* owned=std::getenv("CX_TEST_TEMP_PARENT");
        assert(owned);
        auto parent=cx::Path::from_utf8(owned); assert(parent);
        const auto actual=actual_run(*parent,true);
        std::cout<<cx::test::format_report(actual,cx::test::ReportFormat::json);
        return actual.exit_code();
    }
    auto parent=cx::Path::native(std::filesystem::temp_directory_path()); assert(parent);
    auto outer=cx::fs::TemporaryDirectory::create(*parent,"cx-fixture-unit"); assert(outer);
    (void)actual_run(outer->path(),false);
    assert(outer->remove());
    return cx::test::run().exit_code();
}
