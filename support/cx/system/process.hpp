#pragma once
// SPDX-License-Identifier: Apache-2.0
#include <cx/core/byte_buffer.hpp>
#include <cx/system/environment.hpp>
#include <cxc/system.h>

namespace cx::system {

// Ordinary Native only. The explicit child is a single regular ELF leaf
// of a pinned local directory, with at most one caller-supplied argument.
// No PATH search, ambient environment or shell interpretation.
enum class ProcessStatus : int {
    invalid_input, native_failure, invalid_result, exited, signaled
};
enum class ProcessStage : int {
    validate, open_directory, run, close_directory, complete
};
struct ProcessResult {
    ProcessStatus status = ProcessStatus::invalid_input;
    ProcessStage stage = ProcessStage::validate;
    int native_error = 0;   // actual negative provider return, if any
    int close_error = 0;    // actual directory close result, if attempted
    int exit_code = -1;
    int term_signal = 0;
    unsigned int captured = 0; // provider observation, not partial output
};

namespace process_detail {
inline int bounded_length(const char* value) noexcept {
    if (!value) return -1;
    for (int i = 0; i <= 63; ++i)
        if (value[i] == '\0') return i;
    return -1;
}
inline bool leaf(const char* value, bool dot_allowed) noexcept {
    const int n = bounded_length(value);
    if (n <= 0) return false;
    if (n == 1 && value[0] == '.') return dot_allowed;
    if (n == 2 && value[0] == '.' && value[1] == '.') return false;
    for (int i = 0; i < n; ++i) {
        const char c = value[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.'))
            return false;
    }
    return true;
}
}

// Caller's path/argument strings must be valid readable bounded C strings.
// stdout and stderr are merged in one fixed-capacity byte result;
// failure leaves the caller's prior output unchanged. The provider owns
// wait/timeout/overflow cleanup of the actual child, not descendants.
[[nodiscard]] inline ProcessStatus run_task(
    const char* directory, const char* executable, const char* argument,
    const Environment& environment, ByteBuffer& output, ProcessResult& result) noexcept {
    result = ProcessResult{};
    if (!process_detail::leaf(directory, true) ||
        !process_detail::leaf(executable, false) ||
        (argument && process_detail::bounded_length(argument) < 0))
        return result.status;

    const int count = environment.count();
    if (count < 0 || count > 8) return result.status;
    char storage[512]{};
    const char* env[9]{};
    for (int i = 0; i < count; ++i) {
        char* entry = storage + 64 * i;
        if (!environment.try_entry(i, entry, 64)) return result.status;
        env[i] = entry;
    }
    const int capacity = output.capacity();
    if (capacity < 0 || capacity > 64) return result.status;
    result.stage = ProcessStage::open_directory;
    const int directory_fd = cx_sys_fs_open_dir(directory);
    if (directory_fd < 0) {
        result.status = ProcessStatus::native_failure;
        result.native_error = directory_fd;
        return result.status;
    }
    unsigned char raw[64]{};
    int exit_code = -1, signal = 0;
    unsigned int captured = 0;
    result.stage = ProcessStage::run;
    const int rc = cx_sys_run_task(directory_fd, executable, argument, env,
        static_cast<unsigned int>(count), raw, static_cast<unsigned int>(capacity),
        &exit_code, &signal, &captured);
    result.close_error = cx_sys_fs_close(directory_fd);
    result.captured = captured;
    if (rc < 0) {
        result.status = ProcessStatus::native_failure;
        result.native_error = rc;
        return result.status;
    }
    if (result.close_error < 0) {
        result.status = ProcessStatus::native_failure;
        result.stage = ProcessStage::close_directory;
        result.native_error = result.close_error;
        return result.status;
    }
    if (rc != 0 || result.close_error != 0 ||
        captured > static_cast<unsigned int>(capacity) ||
        !((signal == 0 && exit_code >= 0 && exit_code <= 255) ||
          (signal > 0 && signal <= 64 && exit_code == -1))) {
        result.status = ProcessStatus::invalid_result;
        return result.status;
    }
    ByteBuffer staged;
    for (unsigned int i = 0; i < captured; ++i)
        if (!staged.try_append(raw[i])) {
            result.status = ProcessStatus::invalid_result;
            return result.status;
        }
    if (!output.try_replace(staged)) {
        result.status = ProcessStatus::invalid_result;
        return result.status;
    }
    result.stage = ProcessStage::complete;
    result.exit_code = exit_code;
    result.term_signal = signal;
    result.status = signal == 0 ? ProcessStatus::exited : ProcessStatus::signaled;
    return result.status;
}
}
