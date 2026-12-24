#pragma once

#include "../src/cxdbg_gpui_session.hpp"

#include <cassert>

namespace cxdbg_gpui_fixture {
using namespace cx::debug;
struct Batch { std::vector<Event> events; State state; std::string error; };
struct Probe {
    unsigned factories{},destructions{},launches{},pauses{},resumes{},terminations{},polls{};
    bool launch_fails{},pause_fails{},resume_fails{},stop_fails{};
    State state{State::idle};
    LaunchOptions launched;
    std::uint64_t resumed_thread{};
    std::vector<Thread> threads{{77,"owned-main"}};
    std::vector<Batch> batches;
};
class FixtureEngine final : public Engine {
public:
    explicit FixtureEngine(std::shared_ptr<Probe> probe):probe_(std::move(probe)) {}
    ~FixtureEngine() override { ++probe_->destructions; }
    bool launch(const LaunchOptions& options,std::string& error) override {
        ++probe_->launches; probe_->launched=options;
        if(probe_->launch_fails) { probe_->state=State::idle; error="Launch failed"; return false; }
        probe_->state=State::running; return true;
    }
    bool resume(std::uint64_t thread,std::string& error) override {
        ++probe_->resumes; probe_->resumed_thread=thread;
        if(probe_->resume_fails) { error="Continue failed"; return false; }
        assert(probe_->state==State::stopped && thread==77);
        probe_->state=State::running; return true;
    }
    bool pause(std::string& error) override {
        ++probe_->pauses;
        if(probe_->pause_fails) { error="Pause failed"; return false; }
        assert(probe_->state==State::running); return true;
    }
    bool step(std::uint64_t,std::string& error) override { error="Not a supported step backend"; return false; }
    bool terminate(std::string& error) override {
        ++probe_->terminations;
        if(probe_->stop_fails) { error="Stop failed"; return false; }
        probe_->state=State::running; return true;
    }
    std::vector<Event> poll(std::chrono::milliseconds wait,std::string& error) override {
        assert(wait.count()==0); ++probe_->polls;
        if(probe_->batches.empty()) return {};
        auto batch=std::move(probe_->batches.front()); probe_->batches.erase(probe_->batches.begin());
        probe_->state=batch.state; error=std::move(batch.error); return std::move(batch.events);
    }
    State state() const noexcept override { return probe_->state; }
    std::vector<Thread> threads() const override { return probe_->threads; }
    std::uint64_t process_id() const noexcept override { return probe_->state==State::idle?0:1001; }
    bool supports_step() const noexcept override { return false; }
    bool all_threads_controlled() const noexcept override { return true; }
private:
    std::shared_ptr<Probe> probe_;
};
inline gpui_session::LocalDebugSession::Factory factory(std::shared_ptr<Probe> probe) {
    return [probe] { ++probe->factories; return std::make_unique<FixtureEngine>(probe); };
}
inline LaunchOptions options() {
    LaunchOptions options;
#ifdef _WIN32
    options.program="C:/fixture/owned.exe"; options.directory="C:/fixture";
#else
    options.program="/fixture/owned"; options.directory="/fixture";
#endif
    options.arguments={"first argument","second"}; options.environment={{"MODE","fixture"}};
    options.stop_on_entry=true; return options;
}
inline Event stopped() {
    Event event; event.kind=EventKind::stopped; event.process=1001; event.thread=77;
    event.reason="entry"; event.message="Owned child stopped at entry"; return event;
}
inline Event output(std::string text,std::string channel="stdout") {
    Event event; event.kind=EventKind::output; event.process=1001;
    event.reason=std::move(channel); event.message=std::move(text); return event;
}
inline Event exited(int code) {
    Event event; event.kind=EventKind::exited; event.process=1001; event.exit_code=code; return event;
}
} // namespace cxdbg_gpui_fixture
