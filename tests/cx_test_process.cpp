// SPDX-License-Identifier: Apache-2.0
#include <cx/test/process.hpp>
#include <cx/core/owned_text.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stop_token>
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
    if (mode == "sleep") {
        for (;;)
            std::this_thread::sleep_for(std::chrono::hours(1));
    }
    return 2;
}

cx::app::ProcessCommand child_command(const char* mode) {
    cx::app::ProcessCommand command;
    command.executable = cx::Text(self_executable);
    command.argv.emplace_back("--child");
    command.argv.emplace_back(mode);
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

} // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string_view(argv[1]) == "--child")
        return child_main(argv[2]);
    if (argc < 1 || !argv || !argv[0] || !*argv[0])
        return EXIT_FAILURE;
    self_executable = argv[0];
    return cx::test::run().exit_code();
}
