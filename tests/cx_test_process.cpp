// SPDX-License-Identifier: Apache-2.0
#include <cx/test/process.hpp>
#include <cx/test/report.hpp>
#include <cx/fs/temporary.hpp>
#include <cassert>
#include <fstream>
#include <filesystem>
#include <cx/core/owned_text.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <stop_token>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace {

std::string self_executable;
constexpr char output_bytes[] = {'o', '\0', 'k', '\n'};
constexpr char error_bytes[] = {'e', 'r', 'r', '\n'};

int child_main(std::string_view mode) {
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY);
    _setmode(_fileno(stderr), _O_BINARY);
#endif
    if (mode == "output") {
        if (std::fwrite(output_bytes, 1, sizeof(output_bytes), stdout) != sizeof(output_bytes) ||
            std::fwrite(error_bytes, 1, sizeof(error_bytes), stderr) != sizeof(error_bytes))
            return 2;
        return 7;
    }
    if(mode=="cwd") {
        std::ifstream input("fixture.txt"); std::string data; std::getline(input,data);
        if(data!="owned fixture") return 3;
        std::cout<<data; std::cerr<<"cwd-ok"; return 7;
    }
    if(mode=="ready-sleep") {
        std::cout<<"ready"<<std::flush;
        std::ofstream marker("started.txt"); marker<<"started"; marker.close();
        std::this_thread::sleep_for(std::chrono::seconds(5));
        return 0;
    }
    if (mode == "sleep") {
        for (;;)
            std::this_thread::sleep_for(std::chrono::hours(1));
    }
    return 2;
}

cx::app::ProcessCommand child_command(const char* mode) {
    cx::app::ProcessCommand command;
    auto executable = cx::Text::from_utf8(self_executable);
    auto child = cx::Text::from_utf8("--child");
    auto argument = cx::Text::from_utf8(mode);
    if (!executable || !child || !argument)
        throw std::runtime_error("test child arguments are not UTF-8");
    command.executable = std::move(*executable);
    command.argv.emplace_back(std::move(*child));
    command.argv.emplace_back(std::move(*argument));
    return command;
}

CX_TEST("process", "captures bytes and nonzero exit") {
    auto result = cx::test::capture_process(child_command("output"));
    CX_REQUIRE(result.has_value());
    cx::test::ProcessExpectation expected;
    expected.exit_code = 7;
    expected.stdout_bytes = std::string_view(output_bytes, sizeof(output_bytes));
    expected.stderr_bytes = std::string_view(error_bytes, sizeof(error_bytes));
    CX_CHECK(cx::test::check_process(cx_test_context, result, expected));
    CX_CHECK(!result->stdout_truncated);
    CX_CHECK(!result->stderr_truncated);
}

CX_TEST("process", "bounds each stream independently") {
    cx::app::CaptureOptions options;
    options.max_stdout_bytes = 2;
    options.max_stderr_bytes = 1;
    auto result = cx::test::capture_process(child_command("output"), options);
    CX_REQUIRE(result.has_value());
    CX_CHECK(result->status.exited());
    CX_CHECK(result->status.value == 7);
    CX_CHECK(!result->cancelled);
    CX_CHECK(result->stdout_bytes.size() == 2);
    CX_CHECK(result->stderr_bytes.size() == 1);
    CX_CHECK(result->stdout_truncated);
    CX_CHECK(result->stderr_truncated);
}

CX_TEST("process", "assertions reject truncated retained prefix") {
    cx::test::Registry local;
    CX_REQUIRE(local.add_function("process", "truncated", [](cx::test::Context& context) {
        cx::app::CaptureOptions options;
        options.max_stdout_bytes = 2;
        options.max_stderr_bytes = sizeof(error_bytes);
        auto result = cx::test::capture_process(child_command("output"), options);
        context.require(result.has_value(), "capture succeeded");
        cx::test::ProcessExpectation expected;
        expected.exit_code = 7;
        expected.stdout_bytes = std::string_view(output_bytes, 2);
        expected.stderr_bytes = std::string_view(error_bytes, sizeof(error_bytes));
        // Even if the retained prefix matches, it is not the entire stream.
        (void)cx::test::check_process(context, result, expected,
                                     {"process-fixture.cpp", "truncated", 12, 4});
    }));
    const auto result = cx::test::run(local);
    CX_REQUIRE(result.failed == 1 && result.tests.size() == 1);
    const auto& events = result.tests.front().events;
    CX_REQUIRE(events.size() == 6);
    unsigned failed = 0;
    for (const auto& event : events) {
        if (event.passed) continue;
        ++failed;
        CX_CHECK(event.expression == "process stdout matches");
        CX_CHECK(event.message == "stdout was truncated");
        CX_CHECK(event.source.file == "process-fixture.cpp" &&
                 event.source.line == 12 && event.source.column == 4);
    }
    CX_CHECK(failed == 1);
}

CX_TEST("process", "expired deadline cancels child") {
    cx::app::CaptureOptions options;
    options.deadline = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    auto result = cx::test::capture_process(child_command("sleep"), options);
    CX_REQUIRE(result.has_value());
    CX_CHECK(result->cancelled);
    CX_CHECK(!result->status.exited());
}

CX_TEST("process", "requested stop cancels child") {
    std::stop_source stop;
    stop.request_stop();
    cx::app::CaptureOptions options;
    options.stop_token = stop.get_token();
    auto result = cx::test::capture_process(child_command("sleep"), options);
    CX_REQUIRE(result.has_value());
    CX_CHECK(result->cancelled);
    CX_CHECK(!result->status.exited());
}

CX_TEST("process", "invalid executable reports capture error") {
    cx::app::ProcessCommand command;
    auto result = cx::test::capture_process(command);
    CX_REQUIRE(!result.has_value());
    CX_CHECK(result.error().stage() == cx::app::CaptureStage::validate);
}

cx::test::RunResult actual_child_fixture(const cx::Path& parent) {
    using namespace cx::test;
    using namespace std::chrono_literals;
    const auto root=parent.native();
    const auto marker=root/"started.txt";
    assert(std::filesystem::is_regular_file(root/"fixture.txt"));
    auto command_for=[&](const char* mode){auto c=child_command(mode); c.cwd=parent; return c;};
    auto emit=[](const cx::app::CapturedProcess& cp){
        std::cout<<"cancelled="<<cp.cancelled<<";exited="<<cp.status.exited()<<";code="<<cp.status.value
                 <<";out-truncated="<<cp.stdout_truncated<<";err-truncated="<<cp.stderr_truncated<<";out:";
        for(auto b:cp.stdout_bytes.bytes()) std::cout<<static_cast<unsigned>(b)<<",";
        std::cout<<";err:";
        for(auto b:cp.stderr_bytes.bytes()) std::cout<<static_cast<unsigned>(b)<<",";
        std::cout<<";";
    };
    Registry tests;
    for(const char* name:{"cwd","truncated","deadline","stop"}){
        const std::string mode(name);
        assert(tests.add_function("Process",mode,[&,mode](Context& context){
            cx::app::CaptureOptions options;
            const SourceLocation source{"process_probe.cpp","actual",76,4};
            if(mode=="cwd"){
                auto result=capture_process(command_for("cwd"),options); assert(result);
                emit(*result);
                assert(check_process(context,result,{7,"owned fixture","cwd-ok"},source));
            } else if(mode=="truncated"){
                options.max_stdout_bytes=2; options.max_stderr_bytes=1;
                auto result=capture_process(command_for("output"),options); assert(result);
                emit(*result);
                assert(!check_process(context,result,{7,std::string_view(output_bytes,2),std::string_view(error_bytes,1)},source));
            } else {
                assert(!std::filesystem::exists(marker));
                std::stop_source stop;
                std::jthread requester;
                options.deadline=std::chrono::steady_clock::now()+ (mode=="deadline"?1s:4s);
                if(mode=="stop"){
                    options.stop_token=stop.get_token();
                    requester=std::jthread([&]{
                        const auto bound=std::chrono::steady_clock::now()+3s;
                        while(!std::filesystem::exists(marker) && std::chrono::steady_clock::now()<bound)
                            std::this_thread::sleep_for(5ms);
                        assert(std::filesystem::exists(marker));
                        stop.request_stop();
                    });
                }
                auto result=capture_process(command_for("ready-sleep"),options); assert(result);
                if(requester.joinable()) requester.join();
                emit(*result);
                assert(result->cancelled && !result->status.exited() && result->stdout_bytes.size()==5);
                assert(!check_process(context,result,{},source));
                assert(std::filesystem::remove(marker));
            }
        }));
    }
    RunOptions opts; opts.capture_output=true;
    auto result=Runner{}.run(tests,opts);
    assert(result.selected==4 && result.passed==1 && result.failed==3);
    assert(!std::filesystem::exists(marker));
    return result;
}
} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--child")
        return child_main(argv[2]);
    if (argc < 1 || !argv || !argv[0] || !*argv[0])
        return EXIT_FAILURE;
    self_executable = std::filesystem::absolute(argv[0]).string();
    if(argc==3 && std::string_view(argv[1])=="--process-probe"){
        auto root=cx::Path::from_utf8(argv[2]); assert(root);
        const auto result=actual_child_fixture(*root);
        std::cout<<cx::test::format_report(result,cx::test::ReportFormat::json);
        return result.exit_code();
    }
    auto base=cx::Path::native(std::filesystem::temp_directory_path()); assert(base);
    auto owned=cx::fs::TemporaryDirectory::create(*base,"cx-process-unit"); assert(owned);
    const auto input=owned->path().native()/"fixture.txt";
    {std::ofstream out(input); out<<"owned fixture";}
    (void)actual_child_fixture(owned->path());
    assert(std::filesystem::remove(input) && owned->remove());
    const auto result = cx::test::run();
    for (const auto& test : result.tests) if (test.status == cx::test::Status::failed)
        for (const auto& event : test.events) if (!event.passed)
            std::cerr << test.info.name << ": " << event.expression << " " << event.message << '\n';
    return result.exit_code();
}
