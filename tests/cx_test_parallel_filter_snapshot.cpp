// SPDX-License-Identifier: Apache-2.0
#include <cx/test/parallel.hpp>
#include <atomic>
#include <cassert>
#include <string>
#include <vector>

using namespace cx::test;

template<class TestRunner>
void cancellation_during_selection(const TestRunner& runner) {
    Registry registry;
    std::atomic<int> ran{0};
    for (const auto* name : {"a","b","c"})
        assert(registry.add_function("selection", name, [&](Context&) { ++ran; }));

    std::stop_source pre;
    pre.request_stop();
    int filtered = 0;
    RunOptions options;
    options.stop = pre.get_token();
    options.filter = [&](const TestInfo&) { ++filtered; return true; };
    auto before = runner.run(registry, options);
    assert(before.cancelled && before.exit_code() == 2 && before.selected == 0);
    assert(before.tests.empty() && filtered == 0 && ran == 0);

    for (bool accepts : {false,true}) {
        std::stop_source during;
        filtered = 0;
        options.stop = during.get_token();
        options.filter = [&](const TestInfo&) {
            ++filtered;
            during.request_stop();
            return accepts;
        };
        const auto stopped = runner.run(registry, options);
        assert(stopped.cancelled && stopped.exit_code() == 2);
        assert(stopped.selected == (accepts ? 1u : 0u));
        assert(stopped.tests.empty() && filtered == 1 && ran == 0);
        assert(stopped.passed == 0 && stopped.failed == 0 && stopped.skipped == 0);
    }
    const auto normal = runner.run(registry, {});
    assert(normal.ok() && normal.selected == 3 && normal.passed == 3 && ran == 3);
}

int main() {
    cancellation_during_selection(Runner{});
    cancellation_during_selection(ParallelRunner(2));
    Registry registry;
    std::atomic<int> initial{0}, added{0};
    for (auto name : {"c", "a", "b"})
        assert(registry.add_function("parallel", name, [&](Context&) { ++initial; }));
    RunOptions options;
    options.repeat = 2;
    std::vector<std::string> filtered;
    options.filter = [&](const TestInfo& info) {
        if (filtered.empty()) {
            // The first caller-thread filter forces registry growth and a
            // possible storage reallocation before reading the current info.
            for (int i = 0; i < 16; ++i)
                assert(registry.add_function("later", std::to_string(i), [&](Context&) { ++added; }));
        }
        filtered.push_back(info.name);
        return info.suite == "parallel";
    };
    auto snapshot = ParallelRunner(2).run(registry, options);
    assert(snapshot.ok() && snapshot.selected == 3 && snapshot.passed == 6);
    assert((filtered == std::vector<std::string>{"a","b","c"}));
    assert(initial == 6 && added == 0);
    auto next = ParallelRunner(2).run(registry);
    assert(next.ok() && next.selected == 19 && next.passed == 19);
    assert(initial == 9 && added == 16);

    RunOptions duplicate;
    bool registered_duplicate = false;
    duplicate.filter = [&](const TestInfo&) {
        if (!registered_duplicate) {
            registered_duplicate = true;
            assert(!registry.add_function("parallel", "a", [](Context&) {}));
        }
        return false;
    };
    const auto current = ParallelRunner(2).run(registry, duplicate);
    assert(current.ok() && current.selected == 0);
    const auto rejected = ParallelRunner(2).run(registry);
    assert(rejected.exit_code() == 2 && !rejected.registration_issues.empty());
    assert(rejected.tests.empty() && initial == 9 && added == 16);
}
