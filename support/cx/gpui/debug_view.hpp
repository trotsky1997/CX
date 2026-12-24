#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <utility>
#include <vector>

namespace cx::gpui::debug_view {

enum class SessionState { idle, running, stopped, exited, failed };
enum class ActionKind { launch, continue_session, pause, terminate };

struct Frame {
    std::string function;
    std::string file;
    std::uint32_t line{};
};

struct Thread {
    std::uint64_t id{};
    std::string name;
    bool stopped{};
};

struct ActionRequest {
    ActionKind kind{};
    std::uint64_t session_id{};
    std::string program;
};

// This is a presentation model only. It never launches or controls a process.
// Actions can be queued only for an explicitly selected, owned local session.
class Model {
public:
    void select_local_session(std::uint64_t id, bool owned) {
        selected_id_ = id;
        selected_owned_ = id != 0 && owned;
    }

    void clear_selection() noexcept {
        selected_id_ = 0;
        selected_owned_ = false;
    }

    bool has_selected_owned_local_session() const noexcept {
        return selected_id_ != 0 && selected_owned_;
    }

    std::uint64_t selected_session_id() const noexcept { return selected_id_; }

    void set_state(SessionState state) noexcept { state_ = state; }
    SessionState state() const noexcept { return state_; }

    void set_threads(std::vector<Thread> threads) { threads_ = std::move(threads); }
    const std::vector<Thread>& threads() const noexcept { return threads_; }

    void set_frame(Frame frame) { frame_ = std::move(frame); }
    const Frame& frame() const noexcept { return frame_; }

    void append_output(std::string line) { output_.push_back(std::move(line)); }
    const std::vector<std::string>& output() const noexcept { return output_; }

    bool request(ActionKind kind, std::string program = {}) {
        if (kind == ActionKind::launch) {
            if (program.empty()) return false;
            actions_.push_back({kind, 0, std::move(program)});
            return true;
        }
        if (!has_selected_owned_local_session()) return false;
        actions_.push_back({kind, selected_id_, {}});
        return true;
    }

    bool request_continue() { return request(ActionKind::continue_session); }
    bool request_pause() { return request(ActionKind::pause); }
    bool request_terminate() { return request(ActionKind::terminate); }
    bool request_launch(std::string program) {
        return request(ActionKind::launch, std::move(program));
    }

    bool has_actions() const noexcept { return !actions_.empty(); }
    const std::deque<ActionRequest>& actions() const noexcept { return actions_; }
    bool pop_action(ActionRequest& action) {
        if (actions_.empty()) return false;
        action = std::move(actions_.front());
        actions_.pop_front();
        return true;
    }

private:
    std::uint64_t selected_id_{};
    bool selected_owned_{};
    SessionState state_{SessionState::idle};
    std::vector<Thread> threads_;
    Frame frame_;
    std::vector<std::string> output_;
    std::deque<ActionRequest> actions_;
};

} // namespace cx::gpui::debug_view
