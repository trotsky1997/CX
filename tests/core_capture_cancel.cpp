// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>
#include <cx/core/owned_text.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <stop_token>
#include <string_view>
#include <thread>

namespace {

int capture_cancel_child_mode(std::string_view mode) {
    using namespace std::chrono_literals;

    if (mode == "capture-child-sleep") {
        for (;;) {
            std::this_thread::sleep_for(1h);
        }
    }
    if (mode == "capture-child-output-then-sleep") {
        constexpr char out[] = "partial stdout";
        constexpr char err[] = "partial stderr";
        std::fwrite(out, 1, sizeof(out) - 1, stdout);
        std::fflush(stdout);
        std::fwrite(err, 1, sizeof(err) - 1, stderr);
        std::fflush(stderr);
        for (;;) {
            std::this_thread::sleep_for(1h);
        }
    }
    return -1;
}

cx::app::ProcessCommand self_command(const char *executable, const char *mode) {
    cx::app::ProcessCommand command;
    command.executable = cx::Text(executable);
    command.argv.emplace_back(mode);
    return command;
}

[[nodiscard]] bool contains(const cx::Buffer &buffer, std::string_view expected) {
    const auto *data = reinterpret_cast<const char *>(buffer.data());
    return buffer.size() >= expected.size() &&
           std::string_view(data, buffer.size()).find(expected) != std::string_view::npos;
}

[[nodiscard]] bool capture_cancel_cases(const char *executable) {
    using namespace std::chrono_literals;

    const auto sleep_child = self_command(executable, "capture-child-sleep");
    const auto output_sleep_child = self_command(executable, "capture-child-output-then-sleep");

    cx::app::CaptureOptions expired;
    expired.deadline = std::chrono::steady_clock::now() - 1ms;
    auto deadline_result = cx::app::run_capture(sleep_child, expired);
    if (!deadline_result || !deadline_result->cancelled || deadline_result->status.exited())
        return false;

    std::stop_source source;
    source.request_stop();
    cx::app::CaptureOptions stopped;
    stopped.stop_token = source.get_token();
    auto stop_result = cx::app::run_capture(sleep_child, stopped);
    if (!stop_result || !stop_result->cancelled || stop_result->status.exited())
        return false;

    cx::app::CaptureOptions partial;
    partial.deadline = std::chrono::steady_clock::now() + 150ms;
    auto partial_result = cx::app::run_capture(output_sleep_child, partial);
    if (!partial_result || !partial_result->cancelled || partial_result->status.exited())
        return false;
    if (!contains(partial_result->stdout_bytes, "partial stdout") ||
        !contains(partial_result->stderr_bytes, "partial stderr"))
        return false;

    cx::app::CaptureOptions capped;
    capped.max_stdout_bytes = 3;
    capped.max_stderr_bytes = 4;
    capped.deadline = std::chrono::steady_clock::now() + 150ms;
    auto capped_result = cx::app::run_capture(output_sleep_child, capped);
    return capped_result && capped_result->cancelled && !capped_result->status.exited() &&
           capped_result->stdout_bytes.size() <= 3 &&
           capped_result->stderr_bytes.size() <= 4 &&
           capped_result->stdout_truncated && capped_result->stderr_truncated;
}

} // namespace

int main(int argc, char **argv) {
    if (argc == 2) {
        const int child_result = capture_cancel_child_mode(argv[1]);
        if (child_result >= 0)
            return child_result;
    }

    if (argc != 1 || argv == nullptr || argv[0] == nullptr ||
        !capture_cancel_cases(argv[0])) {
        return EXIT_FAILURE;
    }
    return EXIT_SUCCESS;
}
