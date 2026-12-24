// SPDX-License-Identifier: Apache-2.0
// Native instruction step-in test for an explicitly owned cxdbg child.
#include "../src/cxdbg.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx::debug;

void require(bool value, const char* message) {
    if (!value) throw std::runtime_error(message);
}

void operation(bool value, const std::string& error) {
    if (!value) throw std::runtime_error(error);
}

Event wait_for(Engine& engine, EventKind kind, std::chrono::steady_clock::time_point deadline) {
    while (std::chrono::steady_clock::now() < deadline) {
        std::string error;
        const auto events = engine.poll(std::chrono::milliseconds(20), error);
        if (!error.empty()) throw std::runtime_error(error);
        for (const auto& event : events) {
            if (event.kind == EventKind::exited && kind != EventKind::exited)
                throw std::runtime_error("owned child exited before the expected stop");
            if (event.kind == kind) return event;
        }
    }
    throw std::runtime_error("owned child did not produce the expected event before the deadline");
}

int run_step_in(const std::filesystem::path& program) {
    auto engine = make_local_engine();
    if (!engine || !engine->supports_step()) return 77;

    LaunchOptions options;
    options.program = program;
    options.directory = program.parent_path();
    options.stop_on_entry = true;

    std::string error;
    operation(engine->launch(options, error), error);

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    const auto entry = wait_for(*engine, EventKind::stopped, deadline);
    require(entry.thread != 0, "entry stop must identify the owned child thread");
    require(entry.reason == "entry", "child must initially stop on entry");

    if (!engine->supports_step()) return 77;
    operation(engine->step(entry.thread, error), error);
    const auto stepped = wait_for(*engine, EventKind::stopped, deadline);
    require(stepped.thread == entry.thread, "instruction step must stop the stepped thread");
    require(stepped.reason == "step", "instruction step must report a step stop");

    operation(engine->step(stepped.thread, error), error);
    const auto second = wait_for(*engine, EventKind::stopped, deadline);
    require(second.thread == stepped.thread && second.reason == "step", "a second instruction step completes");
    operation(engine->resume(second.thread, error), error);
    (void)wait_for(*engine, EventKind::exited, deadline);
    require(engine->state() == State::exited, "owned child must exit after resume");
    return 0;
}
}

int main(int argc, char** argv) {
    if (argc != 2) {
        std::cerr << "usage: cxdbg-native-single-step EXPLICIT_CXDBG_CHILD\n";
        return 2;
    }
    try {
        const auto program = std::filesystem::absolute(std::filesystem::path(argv[1])).lexically_normal();
        return run_step_in(program);
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
