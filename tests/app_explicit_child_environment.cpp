// SPDX-License-Identifier: Apache-2.0
#include <cx/app/process.hpp>
#include <cx/app/capture.hpp>

#include <cassert>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace {
constexpr int child_exit_status = 23;
constexpr std::string_view child_output = "explicit environment OK";

cx::Text text(std::string_view value) {
    auto result = cx::Text::from_utf8(value);
    assert(result);
    return std::move(*result);
}

std::filesystem::path self_path() {
#ifdef _WIN32
    std::vector<wchar_t> buffer(256);
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(),
                                                static_cast<DWORD>(buffer.size()));
        assert(length != 0);
        if (length < buffer.size())
            return std::filesystem::path(std::wstring(buffer.data(), length));
        buffer.resize(buffer.size() * 2);
    }
#else
    std::error_code error;
    auto path = std::filesystem::read_symlink("/proc/self/exe", error);
    assert(!error && path.is_absolute());
    return path;
#endif
}

std::string buffer_text(const cx::Buffer &buffer) {
    std::string result;
    for (auto byte : buffer.bytes())
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}

bool env_equals(const char *name, std::string_view expected) {
    const char *value = std::getenv(name);
    return value && std::string_view(value) == expected;
}

int child_main(int argc, char **argv) {
    if (argc != 5 || std::string_view(argv[2]) != "two words" ||
        std::string_view(argv[3]) != "" || std::string_view(argv[4]) != "a\"b\\")
        return 1;
    if (!env_equals("CX_TEST_VALUE", "value with spaces=42") ||
        !env_equals("CX_TEST_OTHER", "second") || std::getenv("CX_TEST_UNSET") != nullptr)
        return 2;
    std::cout << child_output;
    return child_exit_status;
}
} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--child")
        return child_main(argc, argv);

    const auto path = self_path().u8string();
    cx::app::ProcessCommand command;
    command.executable = text(std::string_view(reinterpret_cast<const char *>(path.data()),
                                               path.size()));
    for (std::string_view arg : {"--child", "two words", "", "a\"b\\"})
        command.argv.push_back(text(arg));
    assert(!command.environment.has_value());
    command.environment = std::vector<cx::app::ProcessEnvironmentEntry>{
        {text("CX_TEST_VALUE"), text("value with spaces=42")},
        {text("CX_TEST_OTHER"), text("second")},
    };

    auto captured = cx::app::run_capture(command);
    assert(captured);
    assert(captured->status.exited() && captured->status.value == child_exit_status);
    assert(!captured->cancelled && !captured->stdout_truncated && !captured->stderr_truncated);
    assert(buffer_text(captured->stdout_bytes) == child_output);
    assert(buffer_text(captured->stderr_bytes).empty());

    auto status = cx::app::run(command);
    assert(status);
    assert(status->exited() && status->value == child_exit_status);

    auto invalid = command;
    invalid.environment->push_back({text("BAD=NAME"), text("value")});
    auto invalid_run = cx::app::run(invalid);
    assert(!invalid_run && invalid_run.error().stage() == cx::app::ProcessStage::validate);
    auto invalid_capture = cx::app::run_capture(invalid);
    assert(!invalid_capture && invalid_capture.error().stage() == cx::app::CaptureStage::validate);

    auto duplicate = command;
    duplicate.environment->push_back({text("CX_TEST_VALUE"), text("different")});
    auto duplicate_run = cx::app::run(duplicate);
    assert(!duplicate_run && duplicate_run.error().stage() == cx::app::ProcessStage::validate);
    auto duplicate_capture = cx::app::run_capture(duplicate);
    assert(!duplicate_capture && duplicate_capture.error().stage() == cx::app::CaptureStage::validate);
    return 0;
}
