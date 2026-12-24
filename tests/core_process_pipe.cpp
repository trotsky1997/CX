// SPDX-License-Identifier: Apache-2.0
#include <cx/app/capture.hpp>
#include <cx/app/pipe.hpp>
#include <cx/core/owned_text.hpp>

#include <array>
#include <cassert>
#include <cstddef>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace cx;
using namespace cx::app;

Text text(std::string_view value) {
    auto result = Text::from_utf8(value);
    assert(result);
    return std::move(*result);
}

ProcessCommand self_command(std::vector<Text> args) {
    // The future test target must provide its executable path to this test
    // process through CX_CORE_PROCESS_PIPE_EXE. The value remains an argv item;
    // no shell command string is constructed.
    const char *exe = std::getenv("CX_CORE_PROCESS_PIPE_EXE");
    assert(exe != nullptr && *exe != '\0');
    ProcessCommand command{ text(exe), {}, std::nullopt };
    command.argv = std::move(args);
    return command;
}

std::string_view bytes_as_text(const Buffer &buffer) {
    return {reinterpret_cast<const char *>(buffer.data()), buffer.size()};
}

int child_mode(std::string_view mode, std::string_view payload) {
    if (mode == "--cx-pipe-child-argv") {
        if (payload != "value with spaces / 雪")
            return 41;
        if (std::getenv("CX_PIPE_CHILD_SENTINEL") == nullptr)
            return 42;
        return 23;
    }
    if (mode == "--cx-pipe-child-output") {
        // Deliberately write in small pieces so the parent observes multiple
        // reads where the platform and scheduler permit it.
        for (const char *part : {"short", "-", "read", "\n"}) {
            const std::size_t length = std::strlen(part);
            const std::size_t written = std::fwrite(part, 1, length, stdout);
            if (written != length)
                return 43;
            std::fflush(stdout);
        }
        return 7;
    }
    return 44;
}

void test_pipe_close_and_eof() {
    auto made = make_pipe();
    assert(made);
    Pipe pipe = std::move(*made);
    const std::string payload = "first chunk";
    auto wrote = pipe.writer.write_some(Bytes(
        reinterpret_cast<const std::byte *>(payload.data()), payload.size()));
    assert(wrote && *wrote == payload.size());
    assert(pipe.writer.close());
    assert(pipe.writer.state() == PipeEndpointState::closed);

    std::array<std::byte, 64> buffer{};
    auto read = pipe.reader.read_some(MutableBytes(buffer));
    assert(read && read->size() == payload.size());
    assert(std::memcmp(buffer.data(), payload.data(), payload.size()) == 0);
    auto eof = pipe.reader.read_some(MutableBytes(buffer));
    assert(eof && eof->empty());

    assert(pipe.reader.close());
    assert(pipe.reader.state() == PipeEndpointState::closed);
    auto closed_read = pipe.reader.read_some(MutableBytes(buffer));
    assert(!closed_read && closed_read.error().kind() == PipeErrorKind::closed);
}

void test_run_argv_utf8_spaces_and_exit_status() {
    ProcessCommand command = self_command({
        text("--cx-pipe-child-argv"),
        text("value with spaces / 雪"),
    });
    auto result = run(command);
    assert(result);
    assert(result->exited());
    assert(result->value == 23);
}

void test_capture_partial_output_limit_and_nonzero_exit() {
    ProcessCommand command = self_command({
        text("--cx-pipe-child-output"),
        text("unused"),
    });
    CaptureOptions options;
    options.max_stdout_bytes = 8;
    options.max_stderr_bytes = 0;
    auto result = run_capture(command, options);
    assert(result);
    assert(result->status.exited());
    assert(result->status.value == 7);
    assert(bytes_as_text(result->stdout_bytes) == "short-re");
    assert(result->stdout_truncated);
    assert(result->stderr_bytes.empty());
    assert(!result->stderr_truncated);
}

void test_capture_zero_limit_still_reaps_child() {
    ProcessCommand command = self_command({
        text("--cx-pipe-child-output"),
        text("unused"),
    });
    CaptureOptions options;
    options.max_stdout_bytes = 0;
    options.max_stderr_bytes = 0;
    auto result = run_capture(command, options);
    assert(result);
    assert(result->status.exited() && result->status.value == 7);
    assert(result->stdout_bytes.empty());
    assert(result->stdout_truncated);
}

void test_invalid_nul_argument_rejected_before_spawn() {
    const std::string embedded_nul("bad\0arg", 7);
    ProcessCommand command = self_command({
        text("--cx-pipe-child-argv"),
        text("value with spaces / 雪"),
        text(embedded_nul),
    });
    auto result = run(command);
    assert(!result);
    assert(result.error().stage() == ProcessStage::validate);

    auto captured = run_capture(command);
    assert(!captured);
    assert(captured.error().stage() == CaptureStage::validate);
}

} // namespace

int main(int argc, char **argv) {
    if (argc >= 2 && argv[1] != nullptr &&
        (std::string_view(argv[1]) == "--cx-pipe-child-argv" ||
         std::string_view(argv[1]) == "--cx-pipe-child-output")) {
        const std::string_view mode(argv[1]);
        const std::string_view payload = argc >= 3 && argv[2] != nullptr ? argv[2] : "";
        return child_mode(mode, payload);
    }

    test_pipe_close_and_eof();
    test_run_argv_utf8_spaces_and_exit_status();
    test_capture_partial_output_limit_and_nonzero_exit();
    test_capture_zero_limit_still_reaps_child();
    test_invalid_nul_argument_rejected_before_spawn();
    return 0;
}
