// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "cx.hpp"
#include <exception>

namespace cx::child {
struct Capture {
    string bytes;
    bool overflow = false;
    std::exception_ptr failure;
    static constexpr size_t limit = 16 * 1024 * 1024;

    // Drain both pipes even after reaching the cap. Blocking a writer here
    // could leave a compiler waiting for a reader while the driver waits for exit.
    void consume(const char *data, size_t n) noexcept {
        if (overflow || failure)
            return;
        if (n > limit - bytes.size()) {
            overflow = true;
            return;
        }
        try {
            bytes.append(data, n);
        } catch (...) {
            failure = std::current_exception();
        }
    }

    void check(const string &program, const char *name) const {
        if (failure)
            std::rethrow_exception(failure);
        if (overflow)
            fail("capture", program + ": " + name + " exceeded the 16 MiB limit per stream");
    }
};
using Environment = std::map<string, string>;
// extra overlays the inherited environment for this child only, on all native
// platforms. It never modifies the parent process environment.
internal::ProcessResult run(const Path &, const Strings &, const Path &, bool capture, int input,
                            const Environment *extra);
// Same process logging and capture semantics as run_process, with an owned
// child-only overlay. Values are not command-line arguments.
internal::ProcessResult run_logged(const Path&, const Strings&, const Path&, bool capture,
                                   const Environment& extra);
} // namespace cx::child
