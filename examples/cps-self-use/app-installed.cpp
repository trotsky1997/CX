// SPDX-License-Identifier: Apache-2.0
#include <cx/app.hpp>

#include <chrono>
#include <filesystem>
#include <iomanip>
#include <iostream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace {
constexpr int child_exit_status = 23;

std::string buffer_text(const cx::Buffer &buffer) {
    std::string result;
    result.reserve(buffer.bytes().size());
    for (const auto byte : buffer.bytes())
        result.push_back(static_cast<char>(std::to_integer<unsigned char>(byte)));
    return result;
}

int child_main(int argc, char **argv) {
    std::cout << "local payload\n";
    for (int i = 1; i < argc; ++i)
        std::cout << "argv[" << i << "] = " << std::quoted(argv[i]) << '\n';
    std::cerr << "child stderr\n";
    return child_exit_status;
}
} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string_view(argv[1]) == "--child")
        return child_main(argc, argv);

    if (argc < 1 || !argv[0] || !*argv[0]) {
        std::cerr << "Missing executable path\n";
        return 1;
    }

    std::error_code path_error;
    const auto executable = std::filesystem::absolute(std::filesystem::path(argv[0]), path_error);
    if (path_error) {
        std::cerr << "Cannot resolve executable path: " << path_error.message() << '\n';
        return 1;
    }
    const auto utf8_path = executable.u8string();
    auto executable_text = cx::Text::from_utf8(std::string_view(
        reinterpret_cast<const char *>(utf8_path.data()), utf8_path.size()));
    if (!executable_text) {
        std::cerr << "Executable path is not valid UTF-8\n";
        return 1;
    }

    cx::app::ProcessCommand command;
    command.executable = std::move(*executable_text);
    for (const auto arg : {"--child", "two words", ""}) {
        auto text = cx::Text::from_utf8(std::string_view(arg));
        if (!text) {
            std::cerr << "Invalid UTF-8 argument\n";
            return 1;
        }
        command.argv.push_back(std::move(*text));
    }

    cx::app::CaptureOptions options;
    options.deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    options.max_stdout_bytes = 4096;
    options.max_stderr_bytes = 4096;
    auto captured = cx::app::run_capture(command, options);
    if (!captured) {
        std::cerr << "Capture failed at stage " << static_cast<int>(captured.error().stage())
                  << ": " << captured.error().native_error().message() << '\n';
        return 1;
    }

    const auto &result = *captured;
    const auto stdout_text = buffer_text(result.stdout_bytes);
    const auto stderr_text = buffer_text(result.stderr_bytes);
    std::cout << "stdout:\n" << stdout_text << "stderr:\n" << stderr_text;
    std::cout << (result.status.exited() ? "exit code " : "signal ") << result.status.value
              << ", cancelled=" << std::boolalpha << result.cancelled
              << ", stdout truncated=" << result.stdout_truncated
              << ", stderr truncated=" << result.stderr_truncated << '\n';

    return result.status.exited() && result.status.value == child_exit_status &&
                   !result.cancelled && !result.stdout_truncated && !result.stderr_truncated &&
                   stdout_text.find("local payload") != std::string::npos &&
                   stdout_text.find("argv[2] = \"two words\"") != std::string::npos &&
                   stdout_text.find("argv[3] = \"\"") != std::string::npos &&
                   stderr_text.find("child stderr") != std::string::npos
               ? 0
               : 1;
}
