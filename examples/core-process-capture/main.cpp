// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>

#include <cstddef>
#include <iostream>
#include <optional>
#include <string_view>
#include <utility>

int main() {
    auto executable = cx::Text::from_utf8("tool");
    auto first = cx::Text::from_utf8("argument with spaces");
    auto second = cx::Text::from_utf8("café");
    if (!executable || !first || !second)
        return 2;

    cx::app::ProcessCommand command{
        std::move(*executable),
        {std::move(*first), std::move(*second)},
        std::nullopt,
    };

    cx::app::CaptureOptions options{};
    options.max_stdout_bytes = std::size_t{64} * 1024;
    options.max_stderr_bytes = std::size_t{16} * 1024;

    auto result = cx::app::run_capture(command, options);
    if (!result) {
        std::cerr << "Process capture failed at stage "
                  << static_cast<int>(result.error().stage()) << ": "
                  << result.error().native_error().message() << '\n';
        return 1;
    }

    if (result->status.termination == cx::app::ProcessTermination::signaled) {
        std::cout << "terminated by signal " << result->status.value << '\n';
    } else {
        std::cout << "exit code " << result->status.value << '\n';
    }

    std::cout << "stdout bytes: " << result->stdout_bytes.size()
              << (result->stdout_truncated ? " (truncated)" : "") << '\n';
    std::cout << "stderr bytes: " << result->stderr_bytes.size()
              << (result->stderr_truncated ? " (truncated)" : "") << '\n';

    const auto as_text = [](cx::Bytes bytes) noexcept {
        return std::string_view(reinterpret_cast<const char *>(bytes.data()), bytes.size());
    };
    if (!result->stdout_bytes.empty())
        std::cout << "--- stdout ---\n" << as_text(result->stdout_bytes.bytes()) << '\n';
    if (!result->stderr_bytes.empty())
        std::cout << "--- stderr ---\n" << as_text(result->stderr_bytes.bytes()) << '\n';
    return result->status.exited() ? result->status.value : 1;
}
