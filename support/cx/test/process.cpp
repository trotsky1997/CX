// SPDX-License-Identifier: Apache-2.0
#include <cx/test/process.hpp>

#include <string>
#include <utility>

namespace cx::test {
namespace {

bool bytes_equal(const Buffer& actual, std::string_view expected) {
    if (actual.size() != expected.size())
        return false;
    if (expected.empty())
        return true;
    const auto bytes = actual.bytes();
    return std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()) == expected;
}

std::string capture_error_message(const app::CaptureError& error) {
    const char* stage = "unknown";
    switch (error.stage()) {
    case app::CaptureStage::validate: stage = "validate"; break;
    case app::CaptureStage::pipe: stage = "pipe"; break;
    case app::CaptureStage::spawn: stage = "spawn"; break;
    case app::CaptureStage::capture: stage = "capture"; break;
    case app::CaptureStage::wait: stage = "wait"; break;
    case app::CaptureStage::reap: stage = "reap"; break;
    }
    std::string message = "process capture failed at ";
    message += stage;
    if (error.native_error()) {
        message += ": ";
        message += error.native_error().message();
    }
    return message;
}

} // namespace

Result<app::CapturedProcess, app::CaptureError>
capture_process(const app::ProcessCommand& command, app::CaptureOptions options) {
    return app::run_capture(command, std::move(options));
}

bool check_process(Context& context,
                   const Result<app::CapturedProcess, app::CaptureError>& result,
                   const ProcessExpectation& expected, SourceLocation source) {
    if (!result) {
        context.check(false, "process capture succeeded", std::move(source),
                      capture_error_message(result.error()));
        return false;
    }
    const auto& process = *result;
    if (!context.check(!process.cancelled, "process completed without cancellation", source,
                       process.cancelled ? "process was cancelled or its deadline expired" : ""))
        return false;

    bool ok = context.check(process.status.exited(), "process exited normally", source,
                            process.status.exited() ? "" :
                            "signal " + std::to_string(process.status.value));
    if (process.status.exited()) {
        const bool exit_ok = context.check(process.status.value == expected.exit_code,
            "process exit code matches", source,
            "expected " + std::to_string(expected.exit_code) + ", got " +
            std::to_string(process.status.value));
        ok = exit_ok && ok;
    }
    if (expected.stdout_bytes) {
        const bool out_ok = context.check(!process.stdout_truncated &&
            bytes_equal(process.stdout_bytes, *expected.stdout_bytes),
            "process stdout matches", source,
            process.stdout_truncated ? "stdout was truncated" : "stdout differs from expected bytes");
        ok = out_ok && ok;
    }
    if (expected.stderr_bytes) {
        const bool err_ok = context.check(!process.stderr_truncated &&
            bytes_equal(process.stderr_bytes, *expected.stderr_bytes),
            "process stderr matches", source,
            process.stderr_truncated ? "stderr was truncated" : "stderr differs from expected bytes");
        ok = err_ok && ok;
    }
    return ok;
}

} // namespace cx::test
