// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/app/capture.hpp>
#include <cx/test/unit.hpp>

#include <optional>
#include <string_view>

namespace cx::test {

// All views refer to exact bytes, including embedded NULs. An engaged empty
// view expects an empty stream. Views need only live through the assertion.
struct ProcessExpectation {
    int exit_code = 0;
    std::optional<std::string_view> stdout_bytes;
    std::optional<std::string_view> stderr_bytes;
};

// Run only a caller-specified local test child. The command supplies the
// executable, argument list and working directory directly to CoreApp.
// Execution is synchronous and occurs only when this function is called.
[[nodiscard]] Result<app::CapturedProcess, app::CaptureError>
capture_process(const app::ProcessCommand& command, app::CaptureOptions options = {});

// Records independent, nonfatal checks for completion, exit status and any
// specified streams. A truncated stream cannot satisfy an exact expectation.
// The result remains owned by the caller and can be inspected afterward.
bool check_process(Context& context,
                   const Result<app::CapturedProcess, app::CaptureError>& result,
                   const ProcessExpectation& expected = {},
                   SourceLocation source = SourceLocation::current());

} // namespace cx::test
