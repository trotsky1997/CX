// SPDX-License-Identifier: Apache-2.0
// Future native engine test: the sole argument explicitly names cxdbg_child.
// Written only; no child was built or launched for this change.
#include "../src/cxdbg.hpp"
#include <algorithm>
#include <functional>
#include <iostream>
#include <stdexcept>

namespace {
using namespace cx::debug;
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
void operation(bool value, const std::string& error) { if (!value) throw std::runtime_error(error); }
std::vector<Event> until(Engine& engine, const std::function<bool(const std::vector<Event>&)>& complete) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    std::vector<Event> observed;
    while (!complete(observed)) {
        if (std::chrono::steady_clock::now() >= end) throw std::runtime_error("owned fixture did not complete its expected event sequence");
        std::string error;
        auto events = engine.poll(std::chrono::milliseconds(20), error);
        if (!error.empty()) throw std::runtime_error(error);
        observed.insert(observed.end(), events.begin(), events.end());
    }
    return observed;
}
bool has(const std::vector<Event>& events, EventKind kind) {
    return std::any_of(events.begin(), events.end(), [&](const Event& event) { return event.kind == kind; });
}
const Event& first(const std::vector<Event>& events, EventKind kind) {
    for (const auto& event : events) if (event.kind == kind) return event;
    throw std::runtime_error("expected native event not found");
}
void short_program(const std::filesystem::path& program) {
    auto engine = make_local_engine();
    LaunchOptions options;
    options.program = program; options.directory = program.parent_path();
    options.arguments = {"two words", "quotes\"and\\path", "\xE4\xB8\xAD\xE6\x96\x87"};
    options.environment = {{"CXDBG_FIXTURE", "explicit"}};
    std::string error;
    operation(engine->launch(options, error), error);
    const auto started = until(*engine, [](const auto& events) { return has(events, EventKind::stopped); });
    require(has(started, EventKind::process) && has(started, EventKind::thread_started), "native process and thread events");
    const auto thread = first(started, EventKind::stopped).thread;
    const auto threads = engine->threads();
    require(thread != 0 && std::any_of(threads.begin(), threads.end(), [&](const Thread& value) { return value.id == thread; }), "reported stop uses owned thread");
    require(first(started, EventKind::stopped).reason == "entry", "initial stop does not claim a resolved source breakpoint");
    if (engine->supports_step()) {
        operation(engine->step(thread, error), error);
        const auto stepped = until(*engine, [](const auto& events) { return has(events, EventKind::stopped); });
        require(first(stepped, EventKind::stopped).reason == "step", "supported instruction step completes by event");
    }
    operation(engine->resume(thread, error), error);
    const auto exited = until(*engine, [](const auto& events) { return has(events, EventKind::exited); });
    std::string output, errors;
    for (const auto& event : exited) if (event.kind == EventKind::output) {
        if (event.reason == "stdout") output += event.message;
        if (event.reason == "stderr") errors += event.message;
    }
    require(output.find("child stdout") != std::string::npos && output.find("Content-Length: 999") != std::string::npos,
        "stdout remains captured data including frame-looking bytes");
    require(errors.find("child stderr \xF0\x9F\x98\x80") != std::string::npos && output.find("child stderr") == std::string::npos,
        "stderr is a distinct native stream");
    require(output.find("stdin:eof") != std::string::npos, "child cannot consume debugger protocol input");
    for (const auto& argument : options.arguments) require(output.find("argument:" + argument + "\n") != std::string::npos, "native argv quoting and UTF-8 survive");
    require(first(exited, EventKind::exited).exit_code == 0 && engine->state() == State::exited && engine->threads().empty(), "actual exit and released thread state");
}
void pause_and_terminate(const std::filesystem::path& program) {
    auto engine = make_local_engine();
    LaunchOptions options;
    options.program = program; options.directory = program.parent_path();
    options.arguments = {"--hold"}; options.stop_on_entry = false;
    std::string error;
    operation(engine->launch(options, error), error);
    until(*engine, [](const auto& events) { return has(events, EventKind::process); });
    operation(engine->pause(error), error);
    const auto stopped = until(*engine, [](const auto& events) { return has(events, EventKind::stopped); });
    require(first(stopped, EventKind::stopped).reason == "pause", "pause is reported after the owned program actually stops");
    operation(engine->terminate(error), error);
    const auto exited = until(*engine, [](const auto& events) { return has(events, EventKind::exited); });
    require(std::count_if(exited.begin(), exited.end(), [](const Event& event) { return event.kind == EventKind::exited; }) == 1,
        "terminate while stopped produces one owned exit");
    require(engine->state() == State::exited && engine->process_id() == 0, "no active child identity after termination");
}
}
int main(int argc, char** argv) {
#if !defined(_WIN32) && !defined(__linux__)
    (void)argc; (void)argv; return 77;
#else
    if (argc != 2) { std::cerr << "usage: cxdbg-native-unit EXPLICIT_CXDBG_CHILD\n"; return 2; }
    try {
        const auto program = std::filesystem::absolute(std::filesystem::path(argv[1])).lexically_normal();
        short_program(program); pause_and_terminate(program); return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
#endif
}
