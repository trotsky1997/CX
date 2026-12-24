// SPDX-License-Identifier: Apache-2.0
#pragma once

#include <cx/test/unit.hpp>
#include <iosfwd>

namespace cx::test {

// Serial Runner sends start before construction, and failure/end after each
// invocation's output capture closes, before beginning the next invocation.
// References are valid only for the duration of the callback.
class EventListener {
public:
    virtual ~EventListener() = default;
    virtual void on_start(const TestInfo&, std::size_t repetition) = 0;
    virtual void on_failure(const TestInfo&, std::size_t repetition, const Event&) = 0;
    virtual void on_end(const TestResult&) = 0;
};

// Replays failed assertions and exceptions between start and end. Skip events
// and successful assertions remain available through TestResult::events.
void notify_results(const RunResult&, EventListener&);

// Runs exactly once with the supplied options and returns the original result.
// Listener exceptions are reported through the ordinary runner result.
[[nodiscard]] RunResult run_with_listener(const Registry&, EventListener&,
                                          const RunOptions& = {});

// Writes the complete JSONL report to the caller-owned stream. Stream errors
// follow the stream's exception settings. No standard stream is selected implicitly.
void write_jsonl_report(std::ostream&, const RunResult&);

} // namespace cx::test
