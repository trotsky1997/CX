// SPDX-License-Identifier: Apache-2.0
#include <cx/test/event_listener.hpp>
#include <cx/test/jsonl_report.hpp>

#include <ostream>

namespace cx::test {

void notify_results(const RunResult& result, EventListener& listener) {
    for (const auto& test : result.tests) {
        listener.on_start(test.info, test.repetition);
        for (const auto& event : test.events) {
            if (event.kind == EventKind::exception ||
                (event.kind == EventKind::assertion && !event.passed)) {
                listener.on_failure(test.info, test.repetition, event);
            }
        }
        listener.on_end(test);
    }
}

RunResult run_with_listener(const Registry& registry, EventListener& listener,
                            const RunOptions& options) {
    RunOptions observed=options;
    observed.listener=&listener;
    return Runner{}.run(registry,observed);
}

void write_jsonl_report(std::ostream& out, const RunResult& result) {
    out << format_jsonl_report(result);
}

} // namespace cx::test
