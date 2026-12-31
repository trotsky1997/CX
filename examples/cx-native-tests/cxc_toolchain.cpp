// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>
#include <cx/test/process.hpp>
#include <cx/test/temporary.hpp>
#include <cx/test/unit.hpp>
#include <cx/test/runner_main.hpp>

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

cx::Path temporary_parent() {
    auto parent = cx::Path::native(fs::temp_directory_path());
    if (!parent) throw std::runtime_error("invalid native temporary directory");
    return std::move(*parent);
}
cx::Text checked_text(std::string_view input) {
    auto text = cx::Text::from_utf8(input);
    if (!text) throw std::runtime_error("invalid UTF-8 compiler argument");
    return std::move(*text);
}

fs::path compiler_path(cx::test::Context& context) {
    const char* value = std::getenv("CX_CXC_TEST_EXECUTABLE");
    if (!value || !*value) {
        context.skip("CX_CXC_TEST_EXECUTABLE is not set");
    }
    fs::path executable(value);
    context.require(executable.is_absolute(), "compiler path is absolute");
    std::error_code error;
    const bool regular = fs::is_regular_file(executable, error);
    context.require(!error && regular, "compiler path names a regular file");
    return executable;
}

// The fixture owns the directory. Remove only files explicitly created by
// the compiler invocation before TemporaryFixture removes the directory.
struct OwnedOutput {
    fs::path path;
    ~OwnedOutput() {
        std::error_code ignored;
        fs::remove(path, ignored);
    }
};

class CxcFixture : public cx::test::TemporaryFixture {
protected:
    fs::path executable_;

    void on_setup(cx::test::Context& context) override {
        executable_ = compiler_path(context);
    }

    void run_compiler(cx::test::Context& context,
                      std::vector<std::string> arguments) const {
        cx::app::ProcessCommand command;
        command.executable = checked_text(executable_.string());
        for (const auto& arg : arguments) command.argv.push_back(checked_text(arg));
        command.cwd = directory();

        cx::app::CaptureOptions options;
        options.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
        options.max_stdout_bytes = 65536;
        options.max_stderr_bytes = 65536;
        auto result = cx::test::capture_process(command, options);
        context.require(cx::test::check_process(context, result, cx::test::ProcessExpectation{}), "compiler process completed");
        std::cout << "compile-exit:" << result->status.value << ";cancelled:" << result->cancelled << ";";
    }

public:
    CxcFixture() : TemporaryFixture(temporary_parent(), "cx-cxc-toolchain") {}
};

CX_TEST_F(CxcFixture, "cxc", "version") {
    cx::app::ProcessCommand command;
    command.executable = checked_text(executable_.string());
    command.argv = {checked_text("--version")};
    command.cwd = directory();

    cx::app::CaptureOptions options;
    options.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    options.max_stdout_bytes = 65536;
    options.max_stderr_bytes = 65536;
    auto result = cx::test::capture_process(command, options);
    cx::test::check_process(cx_test_context, result, cx::test::ProcessExpectation{});
    if (result) {
        CX_CHECK(!result->stdout_bytes.empty() || !result->stderr_bytes.empty());
        std::cout << "version-exit:" << result->status.value << ";cancelled:" << result->cancelled << ";output-bytes:"
                  << result->stdout_bytes.size()+result->stderr_bytes.size() << ";";
    }
}

CX_TEST_F(CxcFixture, "cxc", "compile_owned_source") {
    auto& source = make_file(cx_test_context, "fixture");
    CX_CHECK(fs::is_regular_file(source.path().native()));
    // Give the compiler a conventional C++ source suffix. The additional
    // source and object are explicitly owned and removed before teardown.
    OwnedOutput cpp{directory().native() / "fixture.cpp"};
    OwnedOutput object{directory().native() / "fixture.obj"};
    {
        std::ofstream stream(cpp.path, std::ios::binary | std::ios::trunc);
        CX_REQUIRE(stream.is_open());
        stream << "int main() { return 0; }\n";
        stream.close();
        CX_REQUIRE(!stream.fail());
    }
    run_compiler(cx_test_context, {
#if defined(__STDC_HOSTED__) && !__STDC_HOSTED__
        // The self-built compiler has no host include search. This source uses no headers.
        "-ffreestanding", "-nostdinc",
#endif
        "-c", cpp.path.string(), "-o", object.path.string()});
    std::error_code error;
    const auto size = fs::file_size(object.path, error);
    CX_CHECK(!error && size > 0);
    std::cout << "object-bytes:" << size << ";";
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
