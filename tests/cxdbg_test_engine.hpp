// SPDX-License-Identifier: Apache-2.0
#pragma once
#include "../src/cxdap_transport.hpp"
#include <deque>
#include <algorithm>
#include <functional>
#include <stdexcept>

namespace cx::debug::test {
inline void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
class EngineFixture final : public Engine {
public:
    State current = State::idle;
    LaunchOptions launched;
    bool instruction = true, all_threads = false;
    bool stack = false;
    bool module_support = false, exception_support = false, launch_failure = false;
    std::optional<ExceptionStop> native_exception;
    mutable unsigned exception_requests = 0;
    Module main_image;
    StackTrace stack_value;
    unsigned stack_requests = 0;
    unsigned launches = 0, resumes = 0, pauses = 0, steps = 0, terminations = 0, polls = 0;
    std::deque<std::vector<Event>> pending;
    bool launch(const LaunchOptions& options, std::string& error) override {
        ++launches; launched = options;
        if (launch_failure) { error = "fixture startup failed"; return false; }
        native_exception.reset();
        main_image = {u8(options.program), u8(options.program.filename()), u8(options.program)};
        current = options.stop_on_entry ? State::stopped : State::running;
        std::vector<Event> events{{EventKind::process, 42, 7, 0, "launch", "fixture"},
                                  {EventKind::thread_started, 42, 7, 0, "started", "main"}};
        if (module_support) { Event loaded{EventKind::module_loaded, 42, 7, 0, {}, {}}; loaded.module = main_image; events.push_back(std::move(loaded)); }
        events.push_back({options.stop_on_entry ? EventKind::stopped : EventKind::continued, 42, 7, 0,
                          options.stop_on_entry ? "entry" : "continued", {}});
        pending.push_back(std::move(events)); return true;
    }
    bool resume(std::uint64_t thread, std::string& error) override {
        if (thread != 7 || current != State::stopped) { error = "not the stopped fixture thread"; return false; }
        ++resumes; native_exception.reset(); current = State::running; return true;
    }
    bool pause(std::string& error) override {
        if (current != State::running) { error = "fixture is not running"; return false; }
        ++pauses; native_exception.reset(); current = State::stopped;
        pending.push_back({{EventKind::stopped, 42, 7, 0, "pause", "actual fixture pause"}}); return true;
    }
    bool step(std::uint64_t thread, std::string& error) override {
        if (!instruction || thread != 7 || current != State::stopped) { error = "fixture cannot step"; return false; }
        ++steps; native_exception.reset();
        pending.push_back({{EventKind::stopped, 42, 7, 0, "step", "one instruction"}}); return true;
    }
    bool terminate(std::string& error) override {
        if (current == State::idle || current == State::exited) { error = "fixture has no active program"; return false; }
        ++terminations; current = State::exited; native_exception.reset();
        std::vector<Event> events{{EventKind::thread_exited, 42, 7, 0, "exited", {}}};
        if (module_support) { Event unloaded{EventKind::module_unloaded, 42, 7, 0, {}, {}}; unloaded.module = main_image; events.push_back(std::move(unloaded)); }
        events.push_back({EventKind::exited, 42, 7, 0, "exited", {}});
        pending.push_back(std::move(events)); return true;
    }
    std::vector<Event> poll(std::chrono::milliseconds, std::string&) override {
        ++polls;
        if (pending.empty()) return {};
        auto result = std::move(pending.front()); pending.pop_front();
        for (const auto& event : result) if (event.kind == EventKind::exited) current = State::exited;
        return result;
    }
    State state() const noexcept override { return current; }
    std::vector<Thread> threads() const override {
        return current == State::running || current == State::stopped ? std::vector<Thread>{{7, "main"}} : std::vector<Thread>{};
    }
    std::uint64_t process_id() const noexcept override { return current == State::idle || current == State::exited ? 0 : 42; }
    bool supports_step() const noexcept override { return instruction; }
    bool all_threads_controlled() const noexcept override { return all_threads; }
    bool supports_stack() const noexcept override { return stack; }
    bool supports_modules() const noexcept override { return module_support; }
    std::vector<Module> modules() const override {
        return module_support && (current == State::running || current == State::stopped) ? std::vector<Module>{main_image} : std::vector<Module>{};
    }
    bool supports_exception_info() const noexcept override { return exception_support; }
    std::optional<ExceptionStop> exception_info(std::uint64_t thread) const override {
        ++exception_requests;
        return exception_support && current == State::stopped && thread == 7 ? native_exception : std::nullopt;
    }
    StackTrace stack_trace(std::uint64_t thread, std::size_t limit) override {
        ++stack_requests;
        if(!stack || current!=State::stopped || thread!=7 || !limit || limit>256) {
            StackTrace unavailable; unavailable.reason="Fixture requires its stopped owned stack thread"; return unavailable;
        }
        auto trace=stack_value;
        if(trace.frames.size()>limit) { trace.frames.resize(limit); trace.partial=true; trace.reason="Fixture frame limit"; }
        return trace;
    }
};
class InputFixture final : public DebugInput {
public:
    struct Chunk { InputState state; std::string bytes; std::function<void()> action; };
    std::deque<Chunk> chunks;
    InputState read(char* destination, std::size_t capacity, std::size_t& size,
                    std::chrono::milliseconds, string&) override {
        size = 0;
        if (chunks.empty()) return InputState::closed;
        auto& next = chunks.front();
        if (next.action) { auto action = std::move(next.action); action(); }
        const auto state = next.state;
        if (state == InputState::data) {
            size = std::min(capacity, next.bytes.size());
            std::copy_n(next.bytes.data(), size, destination);
            next.bytes.erase(0, size);
            if (!next.bytes.empty()) return state;
        }
        chunks.pop_front(); return state;
    }
};
inline Json request(std::int64_t sequence, const string& command, Json arguments = Json::object()) {
    return {{"seq", sequence}, {"type", "request"}, {"command", command}, {"arguments", std::move(arguments)}};
}
inline const Json& response(const std::vector<Json>& messages) {
    for (const auto& message : messages) if (message.value("type", string{}) == "response") return message;
    throw std::runtime_error("response not found");
}
inline const Json& event(const std::vector<Json>& messages, const string& name) {
    for (const auto& message : messages)
        if (message.value("type", string{}) == "event" && message.value("event", string{}) == name) return message;
    throw std::runtime_error("event not found");
}
}
