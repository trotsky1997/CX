// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "cxdbg.hpp"

#include <functional>
#include <thread>

namespace cx::debug::gpui_session {

struct SessionLimits {
    std::size_t output_bytes{256U<<10};
    std::size_t events{256};
    std::size_t event_text_bytes{4096};
};
struct SessionEvent {
    std::uint64_t sequence{};
    Event event;
    bool text_truncated{};
};

// One UI/session thread owns the actual Engine and the one child it launches.
// Constructing/configuring the model never starts a process. An injected
// factory is invoked only by the explicit start operation.
class LocalDebugSession {
public:
    using Factory=std::function<std::unique_ptr<Engine>()>;
    explicit LocalDebugSession(Factory={},SessionLimits={});
    ~LocalDebugSession();
    LocalDebugSession(const LocalDebugSession&)=delete;
    LocalDebugSession& operator=(const LocalDebugSession&)=delete;

    bool configure(LaunchOptions);
    bool start();
    bool pause();
    bool resume();
    bool step();
    bool stop();
    // A zero-wait Engine poll, intended for the host's normal UI event loop.
    bool poll();
    [[nodiscard]] bool configured() const noexcept { return configured_; }
    [[nodiscard]] bool active() const noexcept { return state_==State::running || state_==State::stopped; }
    [[nodiscard]] bool can_start() const noexcept { return configured_ && bool(factory_) && !active() && !stop_requested_; }
    [[nodiscard]] bool can_pause() const noexcept { return state_==State::running && !pause_requested_ && !stop_requested_; }
    [[nodiscard]] bool can_resume() const noexcept { return state_==State::stopped && !stop_requested_; }
    [[nodiscard]] bool can_step() const;
    [[nodiscard]] bool can_stop() const noexcept { return active() && !stop_requested_; }
    [[nodiscard]] State state() const noexcept { return state_; }
    [[nodiscard]] bool pause_requested() const noexcept { return pause_requested_; }
    [[nodiscard]] bool stop_requested() const noexcept { return stop_requested_; }
    [[nodiscard]] std::uint64_t process_id() const noexcept { return process_; }
    [[nodiscard]] std::uint64_t stopped_thread() const noexcept { return stopped_thread_; }
    [[nodiscard]] bool all_threads_controlled() const noexcept { return all_threads_; }
    [[nodiscard]] const LaunchOptions& options() const noexcept { return options_; }
    [[nodiscard]] const std::optional<int>& exit_code() const noexcept { return exit_code_; }
    [[nodiscard]] const std::string& error() const noexcept { return error_; }
    [[nodiscard]] const std::string& output() const noexcept { return output_; }
    [[nodiscard]] const std::string& last_output_channel() const noexcept { return last_channel_; }
    [[nodiscard]] const std::vector<Thread>& threads() const noexcept { return threads_; }
    [[nodiscard]] const std::vector<SessionEvent>& events() const noexcept { return events_; }
    [[nodiscard]] std::size_t dropped_events() const noexcept { return dropped_events_; }
    [[nodiscard]] std::size_t dropped_output_bytes() const noexcept { return dropped_output_; }
    [[nodiscard]] std::uint64_t revision() const noexcept { return revision_; }
    [[nodiscard]] std::string status() const;
private:
    void require_owner() const;
    bool fail(std::string);
    void changed() noexcept;
    void refresh_engine();
    void append_event(Event);
    void append_output(const Event&);
    Factory factory_;
    SessionLimits limits_;
    std::thread::id owner_;
    std::unique_ptr<Engine> engine_;
    LaunchOptions options_;
    bool configured_{},pause_requested_{},stop_requested_{},all_threads_{};
    State state_{State::idle};
    std::uint64_t process_{},stopped_thread_{},sequence_{},revision_{1};
    std::optional<int> exit_code_;
    std::string error_,output_,last_channel_;
    std::vector<Thread> threads_;
    std::vector<SessionEvent> events_;
    std::size_t dropped_events_{},dropped_output_{};
};

[[nodiscard]] std::string path_text(const std::filesystem::path&);

} // namespace cx::debug::gpui_session
