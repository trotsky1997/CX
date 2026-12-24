#pragma once
// SPDX-License-Identifier: Apache-2.0
#ifndef CX_APP_BUILDING_MODULE
#include <cx/core/path.hpp>
#include <cx/core/result.hpp>
#include <cx/core/owned_text.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <system_error>
#include <vector>
#endif

namespace cx::app {

struct ProcessEnvironmentEntry {
    Text name;
    Text value;
};

struct ProcessCommand {
    Text executable;
    std::vector<Text> argv;
    std::optional<Path> cwd;
    // Omitted inherits the parent environment; an engaged vector is complete.
    std::optional<std::vector<ProcessEnvironmentEntry>> environment;
};

enum class ProcessTermination : std::uint8_t { exited, signaled };

struct ProcessStatus {
    ProcessTermination termination;
    int value; // exit code, or POSIX signal number
    [[nodiscard]] constexpr bool exited() const noexcept {
        return termination == ProcessTermination::exited;
    }
};

enum class ProcessStage : std::uint8_t { validate, spawn, wait, reap };

class ProcessError {
    ProcessStage stage_;
    std::error_code native_error_;
  public:
    ProcessError(ProcessStage stage, std::error_code error = {}) noexcept
        : stage_(stage), native_error_(error) {}
    [[nodiscard]] ProcessStage stage() const noexcept { return stage_; }
    [[nodiscard]] const std::error_code &native_error() const noexcept { return native_error_; }
};

namespace detail {
[[nodiscard]] Result<ProcessStatus, ProcessError> process_run_native(const ProcessCommand &);
}

// Runs synchronously with inherited streams and the specified child environment. No shell is used.
[[nodiscard]] inline Result<ProcessStatus, ProcessError> run(const ProcessCommand &command) {
    if (command.executable.empty() ||
        command.executable.utf8().find('\0') != std::string_view::npos)
        return std::unexpected(ProcessError(ProcessStage::validate));
    for (const auto &arg : command.argv)
        if (arg.utf8().find('\0') != std::string_view::npos)
            return std::unexpected(ProcessError(ProcessStage::validate));
    return detail::process_run_native(command);
}

} // namespace cx::app
