// SPDX-License-Identifier: Apache-2.0
#include <cx/app/async_capture.hpp>
#include <cx/async/cancel.hpp>

#include <cassert>
#include <chrono>
#include <future>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;

cx::app::ProcessCommand self_command(const char *executable,
                                     std::initializer_list<std::string> args) {
    cx::app::ProcessCommand command;
    command.executable = cx::Text(std::string(executable));
    for (const auto &arg : args) command.argv.emplace_back(arg);
    return command;
}

bool ready(std::future_status status) {
    return status == std::future_status::ready;
}

int child_mode(int argc, char **argv) {
    if (argc < 2) return 90;
    const std::string mode = argv[1];
    if (mode == "--child-echo") {
        if (argc != 3) return 91;
        std::fwrite(argv[2], 1, std::char_traits<char>::length(argv[2]), stdout);
        return 0;
    }
    if (mode == "--child-bounded") {
        if (argc != 2) return 92;
        const std::string out(64, 'O');
        const std::string err(48, 'E');
        std::fwrite(out.data(), 1, out.size(), stdout);
        std::fwrite(err.data(), 1, err.size(), stderr);
        return 7;
    }
    return 93;
}

void test_utf8_spaced_argv(const char *self) {
    const std::string payload = "Grüße from a spaced argument";
    auto result = cx::app::run_capture(
        self_command(self, {"--child-echo", payload}));
    assert(result);
    assert(result->status.exited());
    assert(result->status.value == 0);
    assert(result->stdout_bytes.size() == payload.size());
    assert(result->stderr_bytes.size() == 0);
}

void test_bounded_streams(const char *self) {
    cx::app::CaptureOptions options;
    options.max_stdout_bytes = 11;
    options.max_stderr_bytes = 9;
    auto result = cx::app::run_capture(
        self_command(self, {"--child-bounded"}), options);
    assert(result);
    assert(result->status.exited());
    assert(result->status.value == 7);
    assert(result->stdout_bytes.size() == options.max_stdout_bytes);
    assert(result->stderr_bytes.size() == options.max_stderr_bytes);
    assert(result->stdout_truncated);
    assert(result->stderr_truncated);
}

void test_queued_job_cancellation(const char *self) {
    auto created = cx::async::Executor::create(1, 2);
    assert(created);
    auto executor = std::move(*created);

    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    auto blocker = executor->try_submit([&](std::stop_token) {
        started.set_value();
        release_future.wait();
    });
    assert(blocker);
    started.get_future().wait();

    cx::async::StopSource cancellation;
    auto capture = cx::app::try_submit_capture(
        *executor, self_command(self, {"--child-bounded"}), cancellation.token());
    assert(capture);
    cancellation.request_stop();
    release.set_value();

    blocker->get();
    auto result = capture->get();
    assert(!result);
    assert(cx::app::is_capture_cancelled(result.error()));
    assert(executor->shutdown());
}

void test_owned_command_and_executor_closure(const char *self) {
    auto created = cx::async::Executor::create(1, 2);
    assert(created);
    auto executor = std::move(*created);

    std::promise<void> started;
    std::promise<void> release;
    auto release_future = release.get_future().share();
    auto blocker = executor->try_submit([&](std::stop_token) {
        started.set_value();
        release_future.wait();
    });
    assert(blocker);
    started.get_future().wait();

    cx::app::CaptureSubmitResult submitted = [&] {
        auto command = self_command(self, {"--child-echo", "owned UTF-8: café"});
        return cx::app::try_submit_capture(*executor, std::move(command));
    }();
    assert(submitted);
    release.set_value();
    blocker->get();
    auto result = submitted->get();
    assert(result);
    assert(result->status.exited());
    assert(result->status.value == 0);
    assert(result->stdout_bytes.size() == std::string("owned UTF-8: café").size());

    assert(executor->shutdown());
    auto after_close = cx::app::try_submit_capture(
        *executor, self_command(self, {"--child-echo", "late"}));
    assert(!after_close);
    assert(after_close.error() == cx::async::ExecutorError::closed);
}

} // namespace

int main(int argc, char **argv) {
    if (argc > 1 && std::string(argv[1]).rfind("--child-", 0) == 0)
        return child_mode(argc, argv);

    assert(argc > 0);
    test_utf8_spaced_argv(argv[0]);
    test_bounded_streams(argv[0]);
    test_queued_job_cancellation(argv[0]);
    test_owned_command_and_executor_closure(argv[0]);
    return 0;
}
