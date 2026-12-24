// SPDX-License-Identifier: Apache-2.0
#include "cxdbg_gpui_session.hpp"
#include "cx/core/text.hpp"

#include <algorithm>
#include <stdexcept>

namespace cx::debug::gpui_session {
namespace {
bool local_path(const std::filesystem::path& path) {
    const auto text=path_text(path);
    return path.is_absolute() && cx::TextView::check(text).has_value() && text.find('\0')==std::string::npos &&
        !text.starts_with("//") && !text.starts_with("\\\\");
}
std::size_t trailing_boundary(std::string_view text,std::size_t begin) {
    while(begin<text.size() && (static_cast<unsigned char>(text[begin])&0xc0)==0x80) ++begin;
    return begin;
}
void bounded_text(std::string& text,std::size_t limit,bool& truncated) {
    if(text.size()<=limit) return;
    auto end=limit;
    while(end && (static_cast<unsigned char>(text[end])&0xc0)==0x80) --end;
    text.resize(end); truncated=true;
}
std::uint64_t owned_thread(const std::vector<Thread>& threads,std::uint64_t stopped) {
    const auto found=std::find_if(threads.begin(),threads.end(),[&](const Thread& thread) { return thread.id==stopped; });
    return found!=threads.end()?found->id:threads.empty()?0:threads.front().id;
}
}
std::string path_text(const std::filesystem::path& path) {
    const auto bytes=path.u8string();
    return std::string(reinterpret_cast<const char*>(bytes.data()),bytes.size());
}
LocalDebugSession::LocalDebugSession(Factory factory,SessionLimits limits)
    :factory_(std::move(factory)),limits_(limits),owner_(std::this_thread::get_id()) {
    if(!limits_.output_bytes || limits_.output_bytes>(1U<<20) || !limits_.events || limits_.events>4096 ||
       !limits_.event_text_bytes || limits_.event_text_bytes>65536)
        throw std::invalid_argument("debug UI session requires bounded output and event storage");
}
LocalDebugSession::~LocalDebugSession()=default;
void LocalDebugSession::require_owner() const {
    if(owner_!=std::this_thread::get_id()) throw std::logic_error("debug session must run on its owning UI thread");
}
void LocalDebugSession::changed() noexcept { if(++revision_==0) ++revision_; }
bool LocalDebugSession::fail(std::string error) {
    error_=error.empty()?"Native debug operation was rejected":std::move(error);
    changed(); return false;
}
bool LocalDebugSession::configure(LaunchOptions options) {
    require_owner();
    if(active() || stop_requested_) return fail("Stop the owned program before replacing its launch configuration");
    try {
        if(options.directory.empty()) options.directory=options.program.parent_path();
        options.program=options.program.lexically_normal(); options.directory=options.directory.lexically_normal();
        if(!local_path(options.program) || !local_path(options.directory))
            return fail("Choose an absolute local executable and working directory");
        if(options.arguments.size()>256 || options.environment.size()>256)
            return fail("Launch arguments or environment exceed the UI configuration bound");
        std::size_t bytes=path_text(options.program).size()+path_text(options.directory).size();
        if(bytes>(1U<<20)) return fail("Launch paths exceed the UI configuration bound");
        const auto accept=[&](std::string_view text) {
            if(text.size()>65536 || text.find('\0')!=std::string_view::npos || !cx::TextView::check(text)) return false;
            if(bytes>(1U<<20)-text.size()) return false;
            bytes+=text.size(); return true;
        };
        for(const auto& argument:options.arguments) if(!accept(argument)) return fail("Launch argument requires bounded UTF-8 without NUL");
        for(const auto& [key,value]:options.environment)
            if(key.empty() || key.find('=')!=std::string::npos || !accept(key) || !accept(value))
                return fail("Launch environment requires a name and bounded UTF-8 value");
        options_=std::move(options); configured_=true; error_.clear(); changed(); return true;
    } catch(const std::exception& error) { return fail(error.what()); }
}
void LocalDebugSession::refresh_engine() {
    if(!engine_) return;
    state_=engine_->state(); process_=engine_->process_id();
    all_threads_=engine_->all_threads_controlled(); threads_=engine_->threads();
    if(state_==State::stopped) pause_requested_=false;
    if(state_==State::exited) { pause_requested_=false; stop_requested_=false; }
}
bool LocalDebugSession::start() {
    require_owner();
    if(!configured_) return fail("No local launch configuration is selected");
    if(!factory_) return fail("Native debug engine provider is not installed");
    if(active() || stop_requested_) return fail("This session already owns an active program");
    try {
        engine_.reset();
        state_=State::idle; process_=0; stopped_thread_=0; all_threads_=false; threads_.clear();
        exit_code_.reset(); pause_requested_=false; stop_requested_=false;
        engine_=factory_();
        if(!engine_) return fail("Native debugging is unavailable on this platform");
        std::string error;
        if(!engine_->launch(options_,error)) { refresh_engine(); return fail(std::move(error)); }
        error_.clear(); output_.clear(); last_channel_.clear(); events_.clear();
        exit_code_.reset(); stopped_thread_=0; dropped_events_=0; dropped_output_=0;
        pause_requested_=false; stop_requested_=false;
        refresh_engine(); changed(); return true;
    } catch(const std::exception& error) { if(engine_) refresh_engine(); return fail(error.what()); }
}
bool LocalDebugSession::pause() {
    require_owner();
    if(!engine_ || !can_pause()) return fail("The owned program is not available for a pause request");
    std::string error;
    if(!engine_->pause(error)) { refresh_engine(); return fail(std::move(error)); }
    pause_requested_=true; error_.clear(); refresh_engine(); changed(); return true;
}
bool LocalDebugSession::resume() {
    require_owner();
    if(!engine_ || !can_resume()) return fail("Continue requires a stopped owned program");
    const auto thread=owned_thread(engine_->threads(),stopped_thread_);
    if(!thread) return fail("The native engine has no stopped owned thread to continue");
    std::string error;
    if(!engine_->resume(thread,error)) { refresh_engine(); return fail(std::move(error)); }
    pause_requested_=false; error_.clear(); refresh_engine(); changed(); return true;
}
bool LocalDebugSession::can_step() const {
    return engine_ && can_resume() && engine_->supports_step() && stopped_thread_ &&
        owned_thread(engine_->threads(),stopped_thread_)==stopped_thread_ &&
        std::any_of(threads_.begin(),threads_.end(),[&](const Thread& thread) { return thread.id==stopped_thread_; });
}
bool LocalDebugSession::step() {
    require_owner();
    if(!engine_ || !can_resume()) return fail("Step requires a stopped owned program");
    if(!engine_->supports_step()) return fail("Native instruction stepping is unavailable on this backend");
    const auto threads=engine_->threads();
    const auto stopped=std::find_if(threads.begin(),threads.end(),[&](const Thread& thread) { return thread.id==stopped_thread_; });
    if(!stopped_thread_ || stopped==threads.end()) return fail("The native engine has no stopped owned thread to step");
    std::string error;
    if(!engine_->step(stopped->id,error)) { refresh_engine(); return fail(std::move(error)); }
    pause_requested_=false; error_.clear(); refresh_engine(); changed(); return true;
}
bool LocalDebugSession::stop() {
    require_owner();
    if(!engine_ || !can_stop()) return fail("There is no active owned program to stop");
    std::string error;
    if(!engine_->terminate(error)) { refresh_engine(); return fail(std::move(error)); }
    stop_requested_=true; pause_requested_=false; error_.clear();
    refresh_engine(); changed(); return true;
}
void LocalDebugSession::append_output(const Event& event) {
    if(!cx::TextView::check(event.message)) { error_="Native engine returned non-UTF-8 output"; return; }
    output_+=event.message; last_channel_=event.reason;
    if(output_.size()>limits_.output_bytes) {
        const auto remove=trailing_boundary(output_,output_.size()-limits_.output_bytes);
        output_.erase(0,remove); dropped_output_+=remove;
    }
}
void LocalDebugSession::append_event(Event event) {
    bool truncated=false;
    bounded_text(event.reason,limits_.event_text_bytes,truncated);
    bounded_text(event.message,limits_.event_text_bytes,truncated);
    if(event.module) {
        bounded_text(event.module->id,limits_.event_text_bytes,truncated);
        bounded_text(event.module->name,limits_.event_text_bytes,truncated);
        bounded_text(event.module->path,limits_.event_text_bytes,truncated);
    }
    if(events_.size()==limits_.events) { events_.erase(events_.begin()); ++dropped_events_; }
    if(++sequence_==0) ++sequence_;
    events_.push_back({sequence_,std::move(event),truncated});
}
bool LocalDebugSession::poll() {
    require_owner();
    if(!engine_) return false;
    const auto previous_state=state_; const auto previous_process=process_;
    std::string error;
    const auto events=engine_->poll(std::chrono::milliseconds(0),error);
    for(const auto& event:events) {
        if(event.kind==EventKind::output) append_output(event);
        if(event.kind==EventKind::stopped) { stopped_thread_=event.thread; pause_requested_=false; }
        if(event.kind==EventKind::exited) exit_code_=event.exit_code;
        append_event(event);
    }
    if(!events.empty() || engine_->state()!=state_ || engine_->process_id()!=process_) refresh_engine();
    if(state_==State::exited && previous_state!=State::exited && !exit_code_ && error.empty())
        error="Native engine exited without an exit-code event";
    const bool error_changed=!error.empty() && error_!=error;
    if(!error.empty()) error_=std::move(error);
    if(events.empty() && !error_changed && previous_state==state_ && previous_process==process_) return false;
    changed(); return true;
}
std::string LocalDebugSession::status() const {
    std::string value;
    if(!configured_) value="No launch configured";
    else switch(state_) {
    case State::idle: value="Ready"; break;
    case State::running: value="Running"; break;
    case State::stopped: value="Stopped"; break;
    case State::exited: value="Exited"; break;
    }
    if(stop_requested_) value+=" (stop requested)";
    else if(pause_requested_) value+=" (pause requested)";
    if(exit_code_) value+="; exit code "+std::to_string(*exit_code_);
    if(!error_.empty()) value+="; "+error_;
    return value;
}

} // namespace cx::debug::gpui_session
