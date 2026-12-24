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
#include <system_error>
#include <vector>

namespace {

namespace fs = std::filesystem;

fs::path temporary_parent() {
    return fs::temp_directory_path();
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
        command.executable = executable_;
        command.arguments = std::move(arguments);
        command.working_directory = directory();

        cx::app::CaptureOptions options;
        options.timeout = std::chrono::seconds(30);
        options.max_stdout_bytes = 65536;
        options.max_stderr_bytes = 65536;
        auto result = cx::test::capture_process(command, options);
        cx::test::check_process(context, result, cx::test::ProcessExpectation{});
    }

public:
    CxcFixture() : TemporaryFixture(temporary_parent(), "cx-cxc-toolchain") {}
};

CX_TEST_F(CxcFixture, cxc, version) {
    cx::app::ProcessCommand command;
    command.executable = executable_;
    command.arguments = {"--version"};
    command.working_directory = directory();

    cx::app::CaptureOptions options;
    options.timeout = std::chrono::seconds(30);
    options.max_stdout_bytes = 65536;
    options.max_stderr_bytes = 65536;
    auto result = cx::test::capture_process(command, options);
    cx::test::check_process(cx_test_context, result, cx::test::ProcessExpectation{});
    if (result) {
        CX_CHECK(!result->stdout_bytes.empty() || !result->stderr_bytes.empty());
    }
}

CX_TEST_F(CxcFixture, cxc, compile_owned_source) {
    auto& source = make_file(cx_test_context, "fixture");
    const fs::path source_path = source.path();
    // Give the compiler a conventional C++ source suffix. The additional
    // source and object are explicitly owned and removed before teardown.
    OwnedOutput cpp{directory() / "fixture.cpp"};
    OwnedOutput object{directory() / "fixture.obj"};
    {
        std::ofstream stream(cpp.path, std::ios::binary | std::ios::trunc);
        CX_REQUIRE(stream.is_open());
        stream << "int main() { return 0; }\n";
        stream.close();
        CX_REQUIRE(!stream.fail());
    }
    run_compiler(cx_test_context, {"-c", cpp.path.string(), "-o", object.path.string()});
    std::error_code error;
    const auto size = fs::file_size(object.path, error);
    CX_CHECK(!error && size > 0);
}

} // namespace

int main(int argc, char** argv) {
    return cx::test::run_main(cx::test::registry(), argc, argv, std::cout, std::cerr);
}
