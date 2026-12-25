// SPDX-License-Identifier: Apache-2.0
#include <cx/test/parallel.hpp>
#include <cx/test/event_listener.hpp>
#include <cassert>
#include <atomic>
#include <thread>
#include <vector>

using namespace cx::test;

class Listener final : public EventListener {
public:
    std::vector<std::string> events;
    const std::thread::id owner = std::this_thread::get_id();
    void on_start(const TestInfo& info, std::size_t repetition) override {
        assert(std::this_thread::get_id() == owner);
        events.push_back("start:" + info.name + ":" + std::to_string(repetition));
    }
    void on_failure(const TestInfo& info, std::size_t repetition, const Event&) override {
        assert(std::this_thread::get_id() == owner);
        events.push_back("failure:" + info.name + ":" + std::to_string(repetition));
    }
    void on_end(const TestResult& test) override {
        assert(std::this_thread::get_id() == owner);
        events.push_back("end:" + test.info.name + ":" + std::to_string(test.repetition));
    }
};

int main() {
    Registry registry;
    std::atomic<int> calls = 0;
    assert(registry.add_function("sample", "a", [&](Context&) { ++calls; }));
    assert(registry.add_function("sample", "b", [&](Context& context) { ++calls; context.fail("expected"); }));
    int filter_calls = 0;
    Listener listener;
    RunOptions options;
    options.repeat = 2;
    options.filter = [&](const TestInfo&) { ++filter_calls; return true; };
    options.listener = &listener;
    const auto rejected = ParallelRunner(2).run(registry, options);
    assert(rejected.exit_code() == 2 && rejected.error.find("live event listeners require the serial runner") != std::string::npos);
    assert(rejected.tests.empty() && rejected.selected == 0 && listener.events.empty());
    assert(calls == 0 && filter_calls == 0);

    options.listener = nullptr;
    const auto finished = ParallelRunner(2).run(registry, options);
    assert(finished.passed == 2 && finished.failed == 2 && calls == 4 && filter_calls == 2);
    assert(listener.events.empty());
    notify_results(finished, listener);
    assert((listener.events == std::vector<std::string>{
        "start:a:0", "end:a:0", "start:a:1", "end:a:1",
        "start:b:0", "failure:b:0", "end:b:0", "start:b:1", "failure:b:1", "end:b:1"}));

    Listener serial_listener;
    options.listener = &serial_listener;
    options.repeat = 1;
    const auto serial = Runner{}.run(registry, options);
    assert(serial.passed == 1 && serial.failed == 1 && calls == 6);
    assert((serial_listener.events == std::vector<std::string>{
        "start:a:0", "end:a:0", "start:b:0", "failure:b:0", "end:b:0"}));
}
